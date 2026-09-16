#pragma once
#include "CoreMinimal.h"
#include "livingcity/world/Excavation.h"

// D-048 A1 S5: the voxel field of a planet's excavations. Everything here is value data and
// pure functions so that the mesh job runs on a worker (R10): a column's snapshot of primitives,
// the lattice of one level-17 column, the density D(p) = min(Hs(dir) - |p|, min_i(dist(p, seg_i)
// - r_i)) with positive meaning solid, the chunk and wall digests, and the mesh result.

namespace VoyagerExcavation
{
    constexpr int32 ColumnLevel = 17;
    constexpr int32 LatticeCells = 32;                // lateral cells per column and layers per chunk
    constexpr double CoverageMarginCm = 150.0;         // M: a column is covered within this of a primitive
    constexpr int32 MaxComponentTriangles = 8000;      // S0: one install stays under 0.8 ms
    constexpr int32 MaxChunkLayerBelow = -330, MaxChunkLayerAbove = 253;

    /** The cube-sphere addressing the terrain patches use, in one place (VoyagerWorld.cpp shares it). */
    FVector CubeDirection(int32 Face, double U, double V);
    bool FaceUV(const FVector& Direction, int32 Face, double& U, double& V);
    int32 DominantFace(const FVector& Direction);
    uint64 PatchKey(int32 Planet, int32 Face, int32 Level, int32 X, int32 Y);
    int32 PatchPlanet(uint64 K); int32 PatchFace(uint64 K); int32 PatchLevel(uint64 K); int32 PatchX(uint64 K); int32 PatchY(uint64 K);
    /** The level-17 column of a direction. */
    uint64 ColumnOf(int32 Planet, const FVector& Direction);
    /** The radial layer thickness T = R >> 21 in centimetres. */
    int32 LayerCm(int32 PlanetRadiusCm);
    /** The chunk key: the column plus the 32-layer band index kc and an octant part. */
    uint64 ChunkKey(uint64 Column, int32 Band, int32 Part);
    uint64 ChunkColumn(uint64 ChunkKey); int32 ChunkBand(uint64 ChunkKey); int32 ChunkPart(uint64 ChunkKey);

    /** The immutable primitives a job sees for one column: those whose bounding spheres, inflated
     * by M, meet the column's prism. Sorted by packed fields so digests are stable. */
    struct FColumnSnapshot
    {
        int32 System = 0, Planet = 0;
        uint64 Column = 0;
        TArray<lc::ExcavationPrimitive> Primitives;
        uint64 Digest = 0;                             // of the sorted packed primitives; 0 when none
    };

    /** One meshed chunk part, a value struct like FVoyagerPatchMesh. */
    struct FVoyagerVoxelChunkMesh
    {
        uint64 Key = 0;
        uint64 ContentDigest = 0;
        FVector Origin = FVector::ZeroVector;          // the column's L17 patch origin, world space
        TArray<FVector> Vertices;                      // relative to Origin
        TArray<FVector> Normals;
        TArray<FVector2D> UVs;
        TArray<int32> Indices;
    };
    /** A column build: every chunk part with content, and the wall digests for seals. */
    struct FVoyagerColumnBuild
    {
        uint64 Column = 0;
        uint64 SnapshotDigest = 0;
        int32 LowestBand = 0, HighestBand = 0;
        TArray<FVoyagerVoxelChunkMesh> Chunks;
        uint64 WallDigests[4] = {0, 0, 0, 0};          // -X, +X, -Y, +Y in the column's (u, v) frame
        double WorkerMs = 0;
        int32 Samples = 0, TerrainCalls = 0;
    };

    /** Worker-safe. Surveys the column's surface band and every band a primitive touches, samples
     * the density on a 35^3 lattice with a one-sample apron per band, and meshes each band into
     * at most eight octant parts. Bands with no crossing produce nothing. */
    FVoyagerColumnBuild BuildColumn(const FColumnSnapshot& Snapshot, bool bAttributes);

    /** Coverage (INV-2): the level-17 columns of the planet that a primitive's bounding sphere,
     * inflated by M, can touch. Conservative: may name columns it does not reach. */
    void CoveredColumns(int32 Planet, const lc::ExcavationPrimitive& P, TSet<uint64>& Out);

    /** The snapshot of one column from a planet's primitives. */
    void SnapshotColumn(int32 System, int32 Planet, uint64 Column, const TArray<lc::ExcavationPrimitive>& PlanetPrimitives, FColumnSnapshot& Out);

    /** Density at a planet-relative point under a snapshot (Hs from the analytic terrain). */
    double Density(int32 System, int32 Planet, const FVector& PlanetRelative, const TArray<lc::ExcavationPrimitive>& Primitives);

    /** The digest of a wall between two columns' presented snapshots: FNV over the sorted packed
     * primitives whose bounds meet the wall's plane region inflated by M. */
    uint64 WallDigest(int32 Planet, uint64 Column, int32 Wall, const TArray<lc::ExcavationPrimitive>& Primitives);
}
