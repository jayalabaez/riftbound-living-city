#include "VoyagerExcavationField.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "VoyagerData.h"
#include "VoyagerExcavationMesher.h"
#include <algorithm>
#include <vector>

namespace VoyagerExcavation
{
    // ---------------------------------------------------------------- cube-sphere addressing
    FVector CubeDirection(int32 Face, double U, double V)
    {
        switch (Face)
        {
        case 0: return FVector(1, U, V).GetSafeNormal();
        case 1: return FVector(-1, -U, V).GetSafeNormal();
        case 2: return FVector(-U, 1, V).GetSafeNormal();
        case 3: return FVector(U, -1, V).GetSafeNormal();
        case 4: return FVector(U, V, 1).GetSafeNormal();
        default: return FVector(U, -V, -1).GetSafeNormal();
        }
    }
    bool FaceUV(const FVector& Direction, int32 Face, double& U, double& V)
    {
        double D = 0;
        switch (Face)
        {
        case 0: D = Direction.X; U = Direction.Y; V = Direction.Z; break;
        case 1: D = -Direction.X; U = -Direction.Y; V = Direction.Z; break;
        case 2: D = Direction.Y; U = -Direction.X; V = Direction.Z; break;
        case 3: D = -Direction.Y; U = Direction.X; V = Direction.Z; break;
        case 4: D = Direction.Z; U = Direction.X; V = Direction.Y; break;
        default: D = -Direction.Z; U = Direction.X; V = -Direction.Y; break;
        }
        if (D <= 1.e-10) return false;
        U /= D; V /= D; return true;
    }
    int32 DominantFace(const FVector& Direction)
    {
        const FVector A = Direction.GetAbs();
        if (A.X >= A.Y && A.X >= A.Z) return Direction.X >= 0 ? 0 : 1;
        if (A.Y >= A.Z) return Direction.Y >= 0 ? 2 : 3;
        return Direction.Z >= 0 ? 4 : 5;
    }
    uint64 PatchKey(int32 Planet, int32 Face, int32 Level, int32 X, int32 Y)
    {
        return uint64(Y) | (uint64(X) << 18) | (uint64(Level) << 36) | (uint64(Face) << 41) | (uint64(Planet) << 44);
    }
    int32 PatchPlanet(uint64 K) { return int32((K >> 44) & 7); }
    int32 PatchFace(uint64 K) { return int32((K >> 41) & 7); }
    int32 PatchLevel(uint64 K) { return int32((K >> 36) & 31); }
    int32 PatchX(uint64 K) { return int32((K >> 18) & ((1ull << 18) - 1)); }
    int32 PatchY(uint64 K) { return int32(K & ((1ull << 18) - 1)); }
    uint64 ColumnOf(int32 Planet, const FVector& Direction)
    {
        const int32 Face = DominantFace(Direction);
        double U = 0, V = 0;
        if (!FaceUV(Direction, Face, U, V)) return 0;
        const int32 N = 1 << ColumnLevel;
        const int32 X = FMath::Clamp(int32(FMath::Floor((U + 1.0) * .5 * N)), 0, N - 1);
        const int32 Y = FMath::Clamp(int32(FMath::Floor((V + 1.0) * .5 * N)), 0, N - 1);
        return PatchKey(Planet, Face, ColumnLevel, X, Y);
    }
    int32 LayerCm(int32 PlanetRadiusCm) { return FMath::Max(1, PlanetRadiusCm >> 21); }
    uint64 ChunkKey(uint64 Column, int32 Band, int32 Part)
    {
        // bit 63 tag, planet 60-62, face 57-59, X 40-56, Y 23-39, band + 2048 in 11-22, part 0-2
        return (1ull << 63) | (uint64(PatchPlanet(Column)) << 60) | (uint64(PatchFace(Column)) << 57) |
            (uint64(PatchX(Column) & 0x1FFFF) << 40) | (uint64(PatchY(Column) & 0x1FFFF) << 23) |
            (uint64((Band + 2048) & 0xFFF) << 11) | uint64(Part & 7);
    }
    uint64 ChunkColumn(uint64 K)
    {
        return PatchKey(int32((K >> 60) & 7), int32((K >> 57) & 7), ColumnLevel, int32((K >> 40) & 0x1FFFF), int32((K >> 23) & 0x1FFFF));
    }
    int32 ChunkBand(uint64 K) { return int32((K >> 11) & 0xFFF) - 2048; }
    int32 ChunkPart(uint64 K) { return int32(K & 7); }

    namespace
    {
        uint64 Fnv(uint64 Hash, uint64 Value)
        {
            for (int32 I = 0; I < 8; ++I) { Hash ^= (Value >> (I * 8)) & 0xFFu; Hash *= 1099511628211ull; }
            return Hash;
        }
        constexpr uint64 FnvBasis = 1469598103934665603ull;
        uint64 PrimitivesDigest(const TArray<lc::ExcavationPrimitive>& Sorted)
        {
            if (Sorted.IsEmpty()) return 0;
            uint64 Hash = FnvBasis;
            for (const lc::ExcavationPrimitive& P : Sorted)
            {
                lc::i32 Fields[5]; lc::PackExcavationPrimitive(P, Fields);
                for (lc::i32 F : Fields) Hash = Fnv(Hash, uint64(uint32(F)));
            }
            return Hash;
        }
        bool PackedLess(const lc::ExcavationPrimitive& A, const lc::ExcavationPrimitive& B)
        {
            lc::i32 FA[5], FB[5]; lc::PackExcavationPrimitive(A, FA); lc::PackExcavationPrimitive(B, FB);
            for (int32 I = 0; I < 5; ++I) if (FA[I] != FB[I]) return FA[I] < FB[I];
            return false;
        }
        /** The depth of a direction along a face's axis; a direction belongs to a face only when
         * its depth is the largest component, at least 1/sqrt(3). */
        double FaceDepth(const FVector& Direction, int32 Face)
        {
            switch (Face)
            {
            case 0: return Direction.X; case 1: return -Direction.X; case 2: return Direction.Y;
            case 3: return -Direction.Y; case 4: return Direction.Z; default: return -Direction.Z;
            }
        }
        /** The conservative bounding sphere of a capsule, inflated by M. */
        void InflatedSphere(const lc::ExcavationPrimitive& P, FVector& Centre, double& Radius)
        {
            Centre = FVector(double(P.ax) + P.dx * .5, double(P.ay) + P.dy * .5, double(P.az) + P.dz * .5);
            Radius = FMath::Sqrt(double(P.dx) * P.dx + double(P.dy) * P.dy + double(P.dz) * P.dz) * .5 + double(P.radiusCm) + CoverageMarginCm;
        }
        /** The column's (u, v) extent on its face. */
        void ColumnRange(uint64 Column, double& U0, double& U1, double& V0, double& V1)
        {
            const double N = double(1 << ColumnLevel), Span = 2.0 / N;
            U0 = -1.0 + PatchX(Column) * Span; U1 = U0 + Span;
            V0 = -1.0 + PatchY(Column) * Span; V1 = V0 + Span;
        }
        /** Does a sphere (planet-relative) meet a column's radial prism? Tests the sphere's
         * direction cone against the column's (u, v) rectangle on the column's face. Conservative. */
        bool SphereMeetsColumn(uint64 Column, const FVector& Centre, double Radius)
        {
            const double Length = Centre.Size();
            if (Length <= Radius) return true;                       // contains the planet centre
            const int32 Face = PatchFace(Column);
            double U0, U1, V0, V1; ColumnRange(Column, U0, U1, V0, V1);
            // The half-angle of the cone the sphere subtends, widened to a (u, v) margin on the
            // gnomonic plane at this face: du <= tan(angle) / cos^2 (angle to the face centre).
            const double Sine = FMath::Clamp(Radius / Length, 0.0, 1.0);
            const double Tangent = Sine / FMath::Sqrt(FMath::Max(1e-12, 1.0 - Sine * Sine));
            double U = 0, V = 0;
            // A sphere whose centre is not well inside this face's territory (depth 0.5 against
            // the 0.577 a column needs) cannot reach the face's columns unless it is planet-sized.
            if (FaceDepth(Centre / Length, Face) < .5 || !FaceUV(Centre / Length, Face, U, V)) return Radius > Length * .7;
            const double Widen = Tangent * (1.0 + U * U + V * V) * 1.05 + 1e-9;
            return U + Widen >= U0 && U - Widen <= U1 && V + Widen >= V0 && V - Widen <= V1;
        }
        double SegmentDistance(const FVector& P, const lc::ExcavationPrimitive& Prim)
        {
            const FVector A(Prim.ax, Prim.ay, Prim.az), D(Prim.dx, Prim.dy, Prim.dz);
            const double DD = D.SizeSquared();
            double T = DD > 0 ? FMath::Clamp(FVector::DotProduct(P - A, D) / DD, 0.0, 1.0) : 0.0;
            return FVector::Dist(P, A + D * T);
        }
    }

    void CoveredColumns(int32 Planet, const lc::ExcavationPrimitive& P, TSet<uint64>& Out)
    {
        FVector Centre; double Radius; InflatedSphere(P, Centre, Radius);
        const double Length = Centre.Size();
        if (Length <= Radius) return;                                // degenerate; never happens above the floor
        const int32 N = 1 << ColumnLevel;
        // Every face the sphere can face: walk its bounding box's corners into each face's (u, v).
        for (int32 Face = 0; Face < 6; ++Face)
        {
            // Every corner of the sphere's box must lie well inside the face's territory; a
            // grazing face would project the box to the whole face and mean nothing.
            double UMin = 2, UMax = -2, VMin = 2, VMax = -2; bool bAll = true;
            for (int32 Corner = 0; Corner < 8 && bAll; ++Corner)
            {
                const FVector C = Centre + FVector((Corner & 1) ? Radius : -Radius, (Corner & 2) ? Radius : -Radius, (Corner & 4) ? Radius : -Radius);
                const FVector Dir = C.GetSafeNormal();
                double U = 0, V = 0;
                if (FaceDepth(Dir, Face) < .5 || !FaceUV(Dir, Face, U, V)) { bAll = false; break; }
                UMin = FMath::Min(UMin, U); UMax = FMath::Max(UMax, U); VMin = FMath::Min(VMin, V); VMax = FMath::Max(VMax, V);
            }
            if (!bAll) continue;
            // A box corner set is not the box's full projection; widen by the corner spread.
            const double Widen = FMath::Max(UMax - UMin, VMax - VMin) * .25 + 1e-9;
            UMin = FMath::Clamp(UMin - Widen, -1.0, 1.0); UMax = FMath::Clamp(UMax + Widen, -1.0, 1.0);
            VMin = FMath::Clamp(VMin - Widen, -1.0, 1.0); VMax = FMath::Clamp(VMax + Widen, -1.0, 1.0);
            if (UMin > UMax || VMin > VMax) continue;
            const int32 X0 = FMath::Clamp(int32(FMath::Floor((UMin + 1.0) * .5 * N)), 0, N - 1), X1 = FMath::Clamp(int32(FMath::Floor((UMax + 1.0) * .5 * N)), 0, N - 1);
            const int32 Y0 = FMath::Clamp(int32(FMath::Floor((VMin + 1.0) * .5 * N)), 0, N - 1), Y1 = FMath::Clamp(int32(FMath::Floor((VMax + 1.0) * .5 * N)), 0, N - 1);
            if (int64(X1 - X0 + 1) * int64(Y1 - Y0 + 1) > 4096) continue;   // never for A1 sizes; a guard, in 64 bits
            for (int32 X = X0; X <= X1; ++X) for (int32 Y = Y0; Y <= Y1; ++Y)
            {
                const uint64 Column = PatchKey(Planet, Face, ColumnLevel, X, Y);
                if (SphereMeetsColumn(Column, Centre, Radius)) Out.Add(Column);
            }
        }
    }

    void SnapshotColumn(int32 System, int32 Planet, uint64 Column, const TArray<lc::ExcavationPrimitive>& PlanetPrimitives, FColumnSnapshot& Out)
    {
        Out = FColumnSnapshot();
        Out.System = System; Out.Planet = Planet; Out.Column = Column;
        for (const lc::ExcavationPrimitive& P : PlanetPrimitives)
        {
            FVector Centre; double Radius; InflatedSphere(P, Centre, Radius);
            if (SphereMeetsColumn(Column, Centre, Radius)) Out.Primitives.Add(P);
        }
        Out.Primitives.Sort(PackedLess);
        Out.Digest = PrimitivesDigest(Out.Primitives);
    }

    double Density(int32 System, int32 Planet, const FVector& P, const TArray<lc::ExcavationPrimitive>& Primitives)
    {
        const double Length = P.Size();
        if (Length < 1.0) return 1.0e9;
        const FVector Dir = P / Length;
        double D = Voyager::PlanetRadius(System, Planet) + Voyager::TerrainHeight(System, Planet, Dir) - Length;
        for (const lc::ExcavationPrimitive& Prim : Primitives) D = FMath::Min(D, SegmentDistance(P, Prim) - double(Prim.radiusCm));
        return D;
    }

    uint64 WallDigest(int32 Planet, uint64 Column, int32 Wall, const TArray<lc::ExcavationPrimitive>& Primitives)
    {
        // The wall's plane region: the column's edge in (u, v), inflated by M in the tangent plane,
        // across the full radial range. A primitive counts when its inflated sphere meets that slab.
        const int32 Face = PatchFace(Column);
        double U0, U1, V0, V1; ColumnRange(Column, U0, U1, V0, V1);
        TArray<lc::ExcavationPrimitive> Touching;
        for (const lc::ExcavationPrimitive& P : Primitives)
        {
            FVector Centre; double Radius; InflatedSphere(P, Centre, Radius);
            const double Length = Centre.Size(); if (Length <= Radius) { Touching.Add(P); continue; }
            double U = 0, V = 0; if (FaceDepth(Centre / Length, Face) < .5 || !FaceUV(Centre / Length, Face, U, V)) continue;
            const double Sine = FMath::Clamp(Radius / Length, 0.0, 1.0);
            const double Widen = (Sine / FMath::Sqrt(FMath::Max(1e-12, 1.0 - Sine * Sine))) * (1.0 + U * U + V * V) * 1.05 + 1e-9;
            bool bMeets = false;
            switch (Wall)
            {
            case 0: bMeets = FMath::Abs(U - U0) <= Widen && V + Widen >= V0 && V - Widen <= V1; break;
            case 1: bMeets = FMath::Abs(U - U1) <= Widen && V + Widen >= V0 && V - Widen <= V1; break;
            case 2: bMeets = FMath::Abs(V - V0) <= Widen && U + Widen >= U0 && U - Widen <= U1; break;
            default: bMeets = FMath::Abs(V - V1) <= Widen && U + Widen >= U0 && U - Widen <= U1; break;
            }
            if (bMeets) Touching.Add(P);
        }
        Touching.Sort(PackedLess);
        return PrimitivesDigest(Touching);
    }

    FVoyagerColumnBuild BuildColumn(const FColumnSnapshot& Snapshot, bool bAttributes)
    {
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Job);
        const double Started = FPlatformTime::Seconds();
        FVoyagerColumnBuild Build; Build.Column = Snapshot.Column; Build.SnapshotDigest = Snapshot.Digest;
        const int32 System = Snapshot.System, Planet = Snapshot.Planet;
        const int32 Face = PatchFace(Snapshot.Column);
        const int32 PlanetRadiusCm = int32(Voyager::PlanetRadius(System, Planet));
        const double R = double(PlanetRadiusCm);
        const int32 T = LayerCm(PlanetRadiusCm);
        const double BandCm = double(LatticeCells * T);
        double U0, U1, V0, V1; ColumnRange(Snapshot.Column, U0, U1, V0, V1);
        const double Span = U1 - U0;
        const FVector Centre = Voyager::PlanetCenter(System, Planet);
        // Lateral samples with the one-sample apron: 35 x 35 directions and their surface radii.
        constexpr int32 S = LatticeCells + 3;
        std::vector<FVector> Dirs(size_t(S) * S);
        std::vector<double> Hs(size_t(S) * S);
        double HsMin = 1e18, HsMax = -1e18;
        for (int32 J = -1; J <= LatticeCells + 1; ++J)
            for (int32 I = -1; I <= LatticeCells + 1; ++I)
            {
                const FVector Dir = CubeDirection(Face, U0 + Span * I / LatticeCells, V0 + Span * J / LatticeCells);
                const size_t Index = size_t(J + 1) * S + size_t(I + 1);
                Dirs[Index] = Dir; Hs[Index] = R + Voyager::TerrainHeight(System, Planet, Dir); ++Build.TerrainCalls;
                if (I >= 0 && I <= LatticeCells && J >= 0 && J <= LatticeCells) { HsMin = FMath::Min(HsMin, Hs[Index]); HsMax = FMath::Max(HsMax, Hs[Index]); }
            }
        // The bands with a possible crossing: the surface band(s) and every band a primitive touches.
        TSet<int32> Bands;
        const int32 SurfaceLow = int32(FMath::Floor((HsMin - R) / BandCm)) - 1, SurfaceHigh = int32(FMath::Floor((HsMax - R) / BandCm)) + 1;
        for (int32 B = SurfaceLow; B <= SurfaceHigh; ++B) Bands.Add(B);
        for (const lc::ExcavationPrimitive& P : Snapshot.Primitives)
        {
            FVector C; double Rad; InflatedSphere(P, C, Rad);
            const double Length = C.Size();
            const int32 Low = int32(FMath::Floor((Length - Rad - R) / BandCm)) - 1, High = int32(FMath::Floor((Length + Rad - R) / BandCm)) + 1;
            for (int32 B = FMath::Max(Low, MaxChunkLayerBelow); B <= FMath::Min(High, MaxChunkLayerAbove); ++B) Bands.Add(B);
        }
        TArray<int32> Ordered = Bands.Array(); Ordered.Sort();
        Build.LowestBand = Ordered.Num() ? Ordered[0] : 0; Build.HighestBand = Ordered.Num() ? Ordered.Last() : 0;
        const FVector Origin = Voyager::SurfacePoint(System, Planet, CubeDirection(Face, (U0 + U1) * .5, (V0 + V1) * .5));
        // Prefilter primitives once per band by their radial extent.
        VoyagerMesher::FLattice L; L.NX = L.NY = L.NZ = LatticeCells;
        std::vector<double> Positions(L.Samples() * 3), Densities(L.Samples());
        for (int32 Band : Ordered)
        {
            const double RadiusBase = R + Band * BandCm;
            TArray<const lc::ExcavationPrimitive*> Near;
            for (const lc::ExcavationPrimitive& P : Snapshot.Primitives)
            {
                FVector C; double Rad; InflatedSphere(P, C, Rad);
                const double Length = C.Size();
                if (Length + Rad >= RadiusBase - 2 * T && Length - Rad <= RadiusBase + BandCm + 2 * T) Near.Add(&P);
            }
            bool bAnySolid = false, bAnyAir = false;
            for (int32 K = -1; K <= LatticeCells + 1; ++K)
            {
                const double Radius = RadiusBase + K * T;
                for (int32 J = -1; J <= LatticeCells + 1; ++J)
                    for (int32 I = -1; I <= LatticeCells + 1; ++I)
                    {
                        const size_t Lateral = size_t(J + 1) * S + size_t(I + 1);
                        const FVector P = Dirs[Lateral] * Radius;
                        double D = Hs[Lateral] - Radius;
                        for (const lc::ExcavationPrimitive* Prim : Near) D = FMath::Min(D, SegmentDistance(P, *Prim) - double(Prim->radiusCm));
                        const size_t N = L.Index(I, J, K);
                        Positions[N * 3] = P.X + Centre.X - Origin.X; Positions[N * 3 + 1] = P.Y + Centre.Y - Origin.Y; Positions[N * 3 + 2] = P.Z + Centre.Z - Origin.Z;
                        Densities[N] = D; ++Build.Samples;
                        if (I >= 0 && I <= LatticeCells && J >= 0 && J <= LatticeCells && K >= 0 && K <= LatticeCells) { if (D > 0) bAnySolid = true; else bAnyAir = true; }
                    }
            }
            if (!bAnySolid || !bAnyAir) continue;
            std::vector<VoyagerMesher::FChunkMesh> Parts;
            VoyagerMesher::MeshChunkParts(L, Positions, Densities, MaxComponentTriangles, Parts, bAttributes);
            // The band's content digest: the primitives near it plus the band; equal content means
            // the presented chunk can stay.
            uint64 Digest = Fnv(FnvBasis, uint64(uint32(Band)));
            for (const lc::ExcavationPrimitive* Prim : Near) { lc::i32 F[5]; lc::PackExcavationPrimitive(*Prim, F); for (lc::i32 V : F) Digest = Fnv(Digest, uint64(uint32(V))); }
            for (int32 PartIndex = 0; PartIndex < int32(Parts.size()); ++PartIndex)
            {
                const VoyagerMesher::FChunkMesh& M = Parts[size_t(PartIndex)];
                if (M.TriangleCount() == 0) continue;
                FVoyagerVoxelChunkMesh Chunk; Chunk.Key = ChunkKey(Snapshot.Column, Band, PartIndex); Chunk.ContentDigest = Digest; Chunk.Origin = Origin;
                Chunk.Vertices.Reserve(int32(M.VertexCount())); Chunk.Indices.Reserve(int32(M.Indices.size()));
                for (size_t V = 0; V < M.VertexCount(); ++V)
                {
                    Chunk.Vertices.Add(FVector(M.Positions[V * 3], M.Positions[V * 3 + 1], M.Positions[V * 3 + 2]));
                    if (bAttributes)
                    {
                        Chunk.Normals.Add(FVector(M.Normals[V * 3], M.Normals[V * 3 + 1], M.Normals[V * 3 + 2]));
                        Chunk.UVs.Add(FVector2D(M.UVs[V * 2], M.UVs[V * 2 + 1]));
                    }
                }
                for (uint32_t Index : M.Indices) Chunk.Indices.Add(int32(Index));
                Build.Chunks.Add(MoveTemp(Chunk));
            }
        }
        for (int32 Wall = 0; Wall < 4; ++Wall) Build.WallDigests[Wall] = WallDigest(Planet, Snapshot.Column, Wall, Snapshot.Primitives);
        Build.WorkerMs = (FPlatformTime::Seconds() - Started) * 1000.0;
        return Build;
    }
}
