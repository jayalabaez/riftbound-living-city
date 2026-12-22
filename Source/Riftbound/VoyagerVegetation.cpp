#include "VoyagerVegetation.h"
#include "Async/Async.h"
#include "VoyagerExcavation.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerMetropolis.h"
#include "VoyagerDestruction.h"
#include "Components/CapsuleComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "RiftVisual.h"
#include "livingcity/world/Breakage.h"
#include "livingcity/world/Excavation.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/BodyInstance.h"

namespace
{
    // Keep the first ten indices stable for saved placement and falling-tree visuals.
    enum ENatureMesh : int32 { Broadleaf,Conifer,DryShrub,Grass,Fern,Boulder,WoodOak,WoodFir,Hazel,Meadow,
                               Sunrose,SpireAloe,SnowTuft,EmberPod,VioletParasol,MeshCount };
    bool IsTree(int32 Mesh){return Mesh==Broadleaf||Mesh==Conifer||Mesh==WoodOak||Mesh==WoodFir;}
    bool IsFlora(int32 Mesh){return Mesh>=Sunrose&&Mesh<=VioletParasol;}
    bool IsGroundCover(int32 Mesh){return Mesh==Grass||Mesh==Fern||Mesh==Meadow||IsFlora(Mesh);}
    bool SupportsWoodland(int32 Biome){return Biome==0||Biome==2||Biome==4;}
    // The five climate families rotate through every system. Fructification
    // follows the same swaths, exposure and alpine limits as the ground cover.
    // Clumps of herbs keep one flowering centre with grass around the base.
    struct FFloraHabitat
    {
        int32 Mesh;
        double Scattered,InPatch,WindBend;
    };
    constexpr FFloraHabitat FloraHabitats[]={
        {Sunrose,      .018,.26,1.65},
        {SpireAloe,    .150,.68, .28},
        {SnowTuft,     .070,.50, .84},
        {EmberPod,     .280,.78, .52},
        {VioletParasol,.085,.58, .43}
    };
    static_assert(UE_ARRAY_COUNT(FloraHabitats)==MeshCount-Sunrose);
    double FloraSuitability(int32 Biome,double Shelter,double Alpine,double Swath)
    {
        const double Patch=FMath::SmoothStep(-.18,.27,Swath);
        switch(Biome)
        {
        case 0:return Patch*(1.-.75*Shelter);        // sunlit glades
        case 1:return .2+.8*(1.-Shelter);          // exposed slopes
        case 2:return Patch*(.45+.55*Alpine);      // windswept treeline
        case 3:return .25+.75*Shelter;             // sheltered ash basins
        default:return Patch*(.3+.7*Shelter);      // humid woodland
        }
    }
    FLinearColor FloraTint(uint32 Seed)
    {
        const uint32 Hue=Voyager::Hash(Seed^0x722bb7d5u);
        const float Warmth=float(Hue&255)/255.f;
        const float Green=float((Hue>>8)&255)/255.f;
        return FLinearColor(.82f+Warmth*.39f,.85f+Green*.27f,1.18f-Warmth*.37f);
    }
    constexpr int32 CanopyLevel=13, GroundLevel=15;
    constexpr int32 DistantLevel=11, MaxDistantCells=44, MaxDistantSamples=50;
    constexpr int32 MaxGroveCandidates=384, FirstGroveId=128;
    constexpr int32 Subcells=1<<(CanopyLevel-DistantLevel);
    static_assert(Subcells*Subcells*MaxDistantSamples*MaxDistantCells<=36000);
    constexpr int32 CanopyFadeStart=43000, CanopyFadeEnd=69000;
    constexpr int32 DistantFadeStart=153000, DistantFadeEnd=210000;
    constexpr int32 MaxCanopyCells=96, MaxGroundCells=64;
    constexpr int32 MaxGroundInstancesPerCell=768;
    constexpr float ViewUpdateSeconds=.12f;
    constexpr float BatchSeconds=.030f;
    constexpr double GearApproachHeight=2400., GearApproachSpeed=1800.;
    constexpr int32 MaxTreesPerView=64, MaxPlayerViews=4;
    constexpr double CanopyRange=65000., GroundRange=11000., TrunkRange=6500.;
    constexpr double CanopyAltitude=85000., GroundAltitude=11000.;
    // Keep roots above wave crests, and leave a beach between the surf and the forest.
    constexpr double BeachClearance=160.,TreeClearance=720.;
    constexpr uint64 CoordinateMask=(1ull<<18)-1;
    /** Canopy placement ids carry their cell in the high bits (GeneratePlacements). */
    constexpr int32 CanopyIdShift=9;
    /** Hides an instance in place: the engine draws nothing at this scale. */
    const FTransform HiddenInstanceTransform(FQuat::Identity,FVector::ZeroVector,FVector(.001));
    FLinearColor CanopyTint(int32 Biome,int32 Mesh)
    {
        static const FLinearColor LeafTints[]={FLinearColor(1,1,1),FLinearColor(.94f,.78f,.42f),FLinearColor(.72f,.85f,.80f),FLinearColor(.48f,.33f,.20f),FLinearColor(.88f,.69f,1.f)};
        static const FLinearColor RockTints[]={FLinearColor(.78f,.87f,.77f),FLinearColor(.93f,.75f,.54f),FLinearColor(.88f,.94f,1.02f),FLinearColor(.45f,.39f,.35f),FLinearColor(.80f,.69f,.91f)};
        FLinearColor Color=Mesh==Boulder?RockTints[Biome]:LeafTints[Biome];
        if(Mesh==DryShrub)Color*=FLinearColor(.83f,.64f,.34f);
        if(Mesh==Conifer||Mesh==WoodFir)Color*=FLinearColor(.90f,1.02f,.83f);
        return Color;
    }
    lc::BreakKind BreakKindOf(int32 Mesh)
    {
        return IsTree(Mesh)?lc::BreakKind::Tree:Mesh==Boulder?lc::BreakKind::Boulder:lc::BreakKind::Shrub;
    }
    bool IsKeyedBreakable(int32 Mesh,bool bGround){return !bGround&&(IsTree(Mesh)||Mesh==Boulder||Mesh==DryShrub||Mesh==Hazel);}
    /** The trunk's physical proxy, shared with BuildTrunk: height and radius in centimetres. */
    void TrunkProxy(const FVoyagerNaturePlacement& P,float& Height,float& Radius)
    {
        const bool bRock=P.Mesh==Boulder;
        Height=(bRock?180.f:P.Mesh==Conifer?760.f:P.Mesh==WoodFir?840.f:P.Mesh==WoodOak?530.f:P.Mesh==Hazel?130.f:P.Mesh==DryShrub?150.f:470.f)*float(P.Scale.Z);
        const float RawRadius=(bRock?105.f:P.Mesh==Conifer?24.f:P.Mesh==WoodFir?25.f:P.Mesh==WoodOak?35.f:P.Mesh==Hazel?54.f:P.Mesh==DryShrub?60.f:27.f)*float(FMath::Max(P.Scale.X,P.Scale.Y));
        Radius=FMath::Min(RawRadius,Height*.5f);
    }
    /** Where a stored placement tests for carved ground: 50 cm under the analytic surface for a
     * base placement, 12 cm for a satellite tuft, the probes GeneratePlacements uses. Relative is
     * the stored position from the planet centre, which sits 14 cm (boulders) or 2 cm (everything
     * else) under that surface. A cell built after an edit therefore leaves out exactly what the
     * edit hid in place (D-067). */
    FVector CarveProbe(const FVector& Relative,int32 Mesh,bool bSatellite)
    {
        const double Length=Relative.Size();if(Length<1.)return Relative;
        const double Surface=Length+(!bSatellite&&Mesh==Boulder?14.:2.);
        return Relative*((Surface-(bSatellite?12.:50.))/Length);
    }
    /** A felled trunk lies along its heading from where the tree stood, its axis a little over the
     * ground; it stays while the ground under its middle holds (D-067). World is the trunk's
     * world transform; the probe is planet-relative, 40 cm into that ground. */
    FVector FallenTrunkProbe(const FTransform& World,int32 Mesh,const FVector& PlanetCentre)
    {
        FVoyagerNaturePlacement P;P.Mesh=Mesh;P.Scale=World.GetScale3D();
        float Height=0,Radius=0;TrunkProxy(P,Height,Radius);
        const FVector Middle=World.GetLocation()+World.GetRotation().GetAxisZ()*(Height*.5);
        const FVector Up=(Middle-PlanetCentre).GetSafeNormal();
        return Middle-PlanetCentre-Up*(Radius*.9+40.);
    }
    bool InsideAny(const TArray<lc::ExcavationPrimitive>& Cuts,const FVector& P)
    {
        return lc::ExcavationCarved(std::span<const lc::ExcavationPrimitive>(Cuts.GetData(),Cuts.Num()),
            lc::i32(FMath::RoundToInt64(P.X)),lc::i32(FMath::RoundToInt64(P.Y)),lc::i32(FMath::RoundToInt64(P.Z)));
    }
    /** A scorch disc within 10 cm of a cut draws nothing: a planar mark cannot follow a crater. */
    bool ScorchMeetsCut(const FVector& Relative,double Radius,const TArray<lc::ExcavationPrimitive>& Cuts)
    {
        for(const auto& Cut:Cuts)
        {
            const FVector A(Cut.ax,Cut.ay,Cut.az),B=A+FVector(Cut.dx,Cut.dy,Cut.dz);
            if(FMath::PointDistToSegment(Relative,A,B)<Cut.radiusCm+Radius+10)return true;
        }
        return false;
    }

    uint64 CellKey(int32 Planet,int32 Face,int32 Level,int32 X,int32 Y)
    { return uint64(Y)|(uint64(X)<<18)|(uint64(Level)<<36)|(uint64(Face)<<41)|(uint64(Planet)<<44); }
    int32 PlanetOf(uint64 K) { return int32((K>>44)&7); }
    int32 FaceOf(uint64 K) { return int32((K>>41)&7); }
    int32 LevelOf(uint64 K) { return int32((K>>36)&31); }
    int32 XOf(uint64 K) { return int32((K>>18)&CoordinateMask); }
    int32 YOf(uint64 K) { return int32(K&CoordinateMask); }
    FVector CubeDirection(int32 Face,double U,double V)
    {
        switch(Face)
        {
        case 0:return FVector(1,U,V).GetSafeNormal();
        case 1:return FVector(-1,-U,V).GetSafeNormal();
        case 2:return FVector(-U,1,V).GetSafeNormal();
        case 3:return FVector(U,-1,V).GetSafeNormal();
        case 4:return FVector(U,V,1).GetSafeNormal();
        default:return FVector(U,-V,-1).GetSafeNormal();
        }
    }
    int32 DominantFace(FVector D)
    {
        const FVector A=D.GetAbs();
        if(A.X>=A.Y&&A.X>=A.Z)return D.X>=0?0:1;
        if(A.Y>=A.Z)return D.Y>=0?2:3;
        return D.Z>=0?4:5;
    }
    void FaceUV(FVector D,int32 F,double& U,double& V)
    {
        double Axis=1;
        switch(F)
        {
        case 0:Axis=D.X;U=D.Y;V=D.Z;break;
        case 1:Axis=-D.X;U=-D.Y;V=D.Z;break;
        case 2:Axis=D.Y;U=-D.X;V=D.Z;break;
        case 3:Axis=-D.Y;U=D.X;V=D.Z;break;
        case 4:Axis=D.Z;U=D.X;V=D.Y;break;
        default:Axis=-D.Z;U=D.X;V=-D.Y;break;
        }
        U/=FMath::Max(Axis,1.e-12);V/=FMath::Max(Axis,1.e-12);
    }
    FVector CellDirection(uint64 K)
    {
        const double Span=2./double(1<<LevelOf(K));
        return CubeDirection(FaceOf(K),-1.+(XOf(K)+.5)*Span,-1.+(YOf(K)+.5)*Span);
    }
    bool ViewMoved(const TArray<FVector>& Current,const TArray<FVector>& Previous,double Threshold)
    {
        if(Current.Num()!=Previous.Num())return true;
        for(int32 I=0;I<Current.Num();++I)
            if(FVector::DistSquared(Current[I],Previous[I])>Threshold*Threshold)return true;
        return false;
    }

    // The old scatter owns slots 0..127. The second, denser layer has its
    // own random stream per slot. Flight samples those very same trees without
    // evaluating each one. This function reads only immutable seed geometry.
    void SampleGrove(int32 System,uint64 K,bool bDistant,TArray<FVoyagerNaturePlacement>& Out)
    {
        const int32 Planet=PlanetOf(K),Biome=Voyager::Biome(System,Planet);
        if(!SupportsWoodland(Biome))return;
        const int32 Face=FaceOf(K);
        constexpr double Span=2./(1<<CanopyLevel);
        const double Radius=Voyager::PlanetRadius(System,Planet);
        const double U0=-1.+XOf(K)*Span,V0=-1.+YOf(K)*Span;
        const FVector A=CubeDirection(Face,U0,V0)*Radius;
        const double Area=FVector::CrossProduct(CubeDirection(Face,U0+Span,V0)*Radius-A,
            CubeDirection(Face,U0,V0+Span)*Radius-A).Size();
        const int32 Side=FMath::Clamp(FMath::RoundToInt(FMath::Sqrt(Area)/850.),3,19);
        static_assert(19*19<=MaxGroveCandidates && FirstGroveId+MaxGroveCandidates<=(1<<CanopyIdShift));
        const int32 Count=Side*Side, Samples=bDistant?FMath::Min(MaxDistantSamples,Count):Count;
        const uint32 PlanetSeed=uint32(Voyager::PlanetSeed(System,Planet));
        const uint32 Seed=Voyager::Hash(PlanetSeed^uint32(K)^uint32(K>>32)^0x846e6d35u);
        const uint32 Climate=Voyager::Hash(PlanetSeed^0x1491c32bu);
        const FVector Offset(double(Climate%77),double(Climate%41),double(Climate%103));
        const FVector Centre=Voyager::PlanetCenter(System,Planet);
        const FVector Landing=FVector(2100.,900.,Radius).GetSafeNormal();
        const bool Wet=Voyager::HasOcean(System,Planet);
        for(int32 J=0;J<Samples;++J)
        {
            // Stratified thinning breaks up repeated lines in oblique views.
            const int32 Start=J*Count/Samples,End=(J+1)*Count/Samples;
            const int32 I=Start+int32(Voyager::Hash(Seed+uint32(J))%uint32(End-Start));
            FRandomStream R(int32(Voyager::Hash(Seed^uint32(I)*0x9e3779b9u)));
            const double U=U0+Span*(double(I%Side)+R.FRandRange(.17f,.83f))/Side;
            const double V=V0+Span*(double(I/Side)+R.FRandRange(.17f,.83f))/Side;
            const FVector Up=CubeDirection(Face,U,V);
            const double North=FVector::Dist(Up,FVector::UpVector)*Radius;
            if(North<3500.||FVector::DistSquared(Up,Landing)<FMath::Square(1800./Radius))continue;
            const double Habitat=FMath::PerlinNoise3D(Up*(Radius/140000.)+Offset);
            const double Patch=FMath::PerlinNoise3D(Up*(Radius/9300.)+Offset);
            const double Shelter=FMath::SmoothStep(-.24,.32,Patch+.26*Habitat);
            const double Density=.07+.85*Shelter;
            if(R.FRand()>Density*FMath::SmoothStep(3500.,6800.,North))continue;
            if(AVoyagerSettlement::IsWithinSite(System,Planet,Up,1200.))continue;
            const double Height=Voyager::TerrainHeight(System,Planet,Up);
            if(Wet&&Height<Voyager::SeaLevel+TreeClearance)continue;
            const double Alpine=FMath::SmoothStep(Biome==2?52000.:97000.,Biome==2?121000.:202000.,Height);
            if(R.FRand()>=1.-Alpine)continue;
            const bool Shrub=Biome!=2&&R.FRand()<.24-.13*Shelter;
            if(bDistant&&Shrub)continue;
            const FQuat Tangent=Voyager::TangentRotation(Up).Quaternion();
            const FVector Position=Centre+Up*(Radius+Height);
            const FVector PX=Voyager::SurfacePoint(System,Planet,Up+Tangent.GetAxisX()*(200./Radius));
            const FVector PY=Voyager::SurfacePoint(System,Planet,Up+Tangent.GetAxisY()*(200./Radius));
            const FVector Normal=FVector::CrossProduct(PX-Position,PY-Position).GetSafeNormal(UE_SMALL_NUMBER,Up);
            if(FVector::DotProduct(Normal,Up)<(Shrub?.75:.86))continue;
            const double Cold=FMath::PerlinNoise3D(Up*(Radius/26500.)-Offset)+Alpine*.42;
            const bool Fir=Biome==2||(Biome==0&&Cold+R.FRandRange(-.22f,.22f)>.13);
            const double Age=R.FRand();
            const double Size=Shrub?R.FRandRange(.64f,1.54f):(.55+.95*FMath::Sqrt(Age))*(.81+.44*Shelter)*(1.-.37*Alpine);
            FVoyagerNaturePlacement& P=Out.Emplace_GetRef();
            P.Id=(K<<CanopyIdShift)|uint64(FirstGroveId+I);
            P.Mesh=Shrub?Hazel:Fir?WoodFir:WoodOak;
            P.Position=Position-Up*2.;
            P.Rotation=(Shrub?Voyager::TangentRotation(Normal).Quaternion():Tangent)*FRotator(0,R.FRandRange(0.f,360.f),0).Quaternion();
            P.Scale=FVector(R.FRandRange(.88f,1.22f),R.FRandRange(.88f,1.22f),1.)*Size;
        }
    }

    /** Build candidates on the actual cube faces, including across their seams. */
    void NearbyCells(int32 System,FVector View,int32 Level,double Range,TMap<uint64,double>& Out)
    {
        const int32 Planet=Voyager::NearestPlanet(System,View);
        const double Radius=Voyager::PlanetRadius(System,Planet);
        const FVector Up=Voyager::SurfaceNormal(System,Planet,View);
        const bool Home=Voyager::IsCityPlanet(System,Planet);
        const double CellSpan=2.*Radius/(1<<Level);
        if(Home&&VoyagerMetropolis::Local(Up).Size()+Range+CellSpan<VoyagerMetropolis::CivicReserve)return;
        const int32 Face=DominantFace(Up),Count=1<<Level;
        double U=0,V=0;FaceUV(Up,Face,U,V);
        const double Span=2./Count;
        const int32 CX=FMath::Clamp(FMath::FloorToInt((U+1.)*.5*Count),0,Count-1);
        const int32 CY=FMath::Clamp(FMath::FloorToInt((V+1.)*.5*Count),0,Count-1);
        // A normalized cube face is narrowest at its corners. This conservative
        // radius also covers cells remapped across either adjacent face.
        const int32 Reach=FMath::Clamp(FMath::CeilToInt(Range/(Radius*Span*.42))+2,1,16);
        // Test horizontal reach first. The cell centre may be across a ridge
        // even when a corner touches the player. Sampling the field for every
        // discarded candidate adds hundreds of expensive height calls in flight.
        const double RadiusSquared=Radius*Radius;
        for(int32 Y=-Reach;Y<=Reach;++Y)for(int32 X=-Reach;X<=Reach;++X)
        {
            const FVector D=CubeDirection(Face,-1.+(CX+X+.5)*Span,-1.+(CY+Y+.5)*Span);
            const int32 F=DominantFace(D);double DU=0,DV=0;FaceUV(D,F,DU,DV);
            const int32 DX=FMath::Clamp(FMath::FloorToInt((DU+1.)*.5*Count),0,Count-1);
            const int32 DY=FMath::Clamp(FMath::FloorToInt((DV+1.)*.5*Count),0,Count-1);
            const uint64 K=CellKey(Planet,F,Level,DX,DY);
            const FVector CellUp=CellDirection(K);
            const double Distance=FVector::DistSquared(Up,CellUp)*RadiusSquared;
            // Include a cell's full extent to avoid a moving circular cutout in
            // deterministic placements near the streaming boundary.
            if(Distance>FMath::Square(Range+Radius*Span*.8))continue;
            if(Home&&VoyagerMetropolis::Local(CellUp).Size()+CellSpan<VoyagerMetropolis::CivicReserve)continue;
            if(double* Existing=Out.Find(K))*Existing=FMath::Min(*Existing,Distance);
            else Out.Add(K,Distance);
        }
    }
    TArray<uint64> OrderedKeys(const TMap<uint64,double>& Distances,int32 Limit)
    {
        TArray<uint64> Keys;Distances.GetKeys(Keys);
        Keys.Sort([&Distances](uint64 A,uint64 B)
        {const double DA=Distances.FindChecked(A),DB=Distances.FindChecked(B);return DA==DB?A<B:DA<DB;});
        if(Keys.Num()>Limit)Keys.SetNum(Limit);
        return Keys;
    }
}

AVoyagerVegetation::AVoyagerVegetation()
{
    // Distribute the old 120 ms burst across short service intervals.
    // Spatial queries still run at the original cadence.
    PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=BatchSeconds;
    bReplicates=false;SetReplicateMovement(false);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("NaturalVegetationRoot")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
    Tags.Add(TEXT("VoyagerNaturalVegetation"));
}
bool AVoyagerVegetation::IsBrokenPlacement(int32 Planet,const FVoyagerNaturePlacement& Placement) const
{
    const auto* Breakage=AVoyagerBreakage::Find(GetWorld());if(!Breakage)return false;
    return Breakage->IsBroken(BuiltSystem,Planet,uint8(BreakKindOf(Placement.Mesh)),Placement.Id);
}
bool AVoyagerVegetation::MakeTarget(const FVoyagerNaturePlacement& P,int32 Planet,FVoyagerBreakTarget& Out) const
{
    float Height=0,Radius=0;TrunkProxy(P,Height,Radius);
    const FVector Up=P.Rotation.GetAxisZ();
    Out=FVoyagerBreakTarget();
    Out.Planet=Planet;Out.Kind=uint8(BreakKindOf(P.Mesh));Out.Key=P.Id;Out.Rotation=P.Rotation;Out.Up=Up;
    // Existing network visuals 7..9 are primitives, independent of the local mesh index.
    Out.VisualMesh=P.Mesh==WoodOak?uint8(EVoyagerDebrisVisual::WoodOak):
        P.Mesh==WoodFir?uint8(EVoyagerDebrisVisual::WoodFir):
        P.Mesh==Hazel?uint8(EVoyagerDebrisVisual::Hazel):uint8(P.Mesh+1);
    Out.VisualScale=P.Scale;
    if(P.Mesh==Boulder)
    {
        // A boulder is a rock roughly as wide as its collision capsule; it shatters into stone.
        const float Extent=Radius*2.f;
        Out.Position=P.Position+Up*(Height*.5);Out.SizeCm=FVector(Extent,Extent,Height);Out.ThresholdSizeCm=FMath::RoundToInt(FMath::Max(Extent,Height));
        static const FLinearColor RockTints[]={FLinearColor(.44f,.45f,.42f),FLinearColor(.55f,.42f,.30f),FLinearColor(.50f,.53f,.56f),FLinearColor(.30f,.26f,.24f),FLinearColor(.46f,.40f,.52f)};
        Out.Tint=RockTints[FMath::Clamp(Voyager::Biome(BuiltSystem,Planet),0,4)];
        Out.Material=uint8(EVoyagerDebrisMaterial::Concrete);Out.VisualMesh=0;Out.Pieces=5;return true;
    }
    // Trees and shrubs topple as one body: a box the trunk's size carrying the whole mesh, whose
    // origin is at the base, half a height below the box centre.
    Out.Position=P.Position+Up*(Height*.5);Out.SizeCm=FVector(Radius*2.f,Radius*2.f,Height);Out.ThresholdSizeCm=FMath::RoundToInt(Height);
    Out.Tint=FLinearColor(.34f,.24f,.14f);Out.Material=uint8(EVoyagerDebrisMaterial::Wood);Out.VisualOffsetCm=-Height*.5f;Out.bTopple=true;
    return true;
}

void AVoyagerVegetation::BeginPlay()
{
    if(auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld())){Store->OnExcavationChanged.AddUObject(this,&AVoyagerVegetation::InvalidateRegion);bBoundExcavation=true;}
    Super::BeginPlay();
    if(GetNetMode()!=NM_DedicatedServer)LoadNatureMeshes();
    Evaluate(true);
}

void AVoyagerVegetation::LoadNatureMeshes()
{
    if(bLoadedMeshes)return;
    bLoadedMeshes=true;
    static const TCHAR* Names[]={TEXT("SM_Broadleaf"),TEXT("SM_Conifer"),TEXT("SM_DryShrub"),TEXT("SM_Grass"),TEXT("SM_Fern"),TEXT("SM_Boulder"),
        TEXT("SM_WoodOak"),TEXT("SM_WoodFir"),TEXT("SM_Hazel"),TEXT("SM_Meadow"),
        TEXT("SM_Sunrose"),TEXT("SM_SpireAloe"),TEXT("SM_SnowTuft"),TEXT("SM_EmberPod"),TEXT("SM_VioletParasol")};
    static_assert(UE_ARRAY_COUNT(Names)==MeshCount);
    NatureMeshes.SetNum(MeshCount);
    int32 Loaded=0;
    for(int32 I=0;I<MeshCount;++I)
    {
        const TCHAR* Folder=IsFlora(I)?TEXT("Flora"):I>=Hazel?TEXT("Understory"):I>=WoodOak?TEXT("Woodland"):TEXT("Meshes");
        NatureMeshes[I]=LoadObject<UStaticMesh>(nullptr,*FString::Printf(TEXT("/Game/Nature/%s/%s.%s"),Folder,Names[I],Names[I]));
        if(NatureMeshes[I])++Loaded;
        else UE_LOG(LogTemp,Warning,TEXT("VOYAGER NATURE missing mesh %s; this species will be skipped"),Names[I]);
    }
    for(int32 Species:{WoodOak,WoodFir})
    {
        const FString Far=FString(Names[Species])+TEXT("Far");
        FarMeshes.Add(LoadObject<UStaticMesh>(nullptr,*FString::Printf(TEXT("/Game/Nature/Woodland/%s.%s"),*Far,*Far)));
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER NATURE assets=%d/%d cells_max=%d trunk_bodies_per_view=%d"),Loaded,MeshCount,MaxCanopyCells+MaxGroundCells,MaxTreesPerView);
}

void AVoyagerVegetation::RefreshNow() { Evaluate(true); }

void AVoyagerVegetation::Evaluate(bool bForce)
{
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    if(BuiltSystem!=State->SystemSeed)
    {ClearAll();BuiltSystem=State->SystemSeed;bForce=true;}
    if(State->bWormholeTransit)
    {
        // A walking crew member has already stopped moving. Let Tick use its
        // normal retirement limits throughout transit, even on the client.
        WantedCellKeys.Reset();WantedTrunks.Reset();DesiredCells.Reset();DesiredTrunks.Reset();
        LastRenderViews.Reset();LastCollisionViews.Reset();LastFlightViews.Reset();
        if(!WantedDistant.IsEmpty())EvaluateDistant({});
        return;
    }
    if(State->bTransitioning)return;
    TArray<FVector> RenderViews,CollisionViews,FlightViews;
    const bool bAuthorityWorld=GetNetMode()!=NM_Client;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        const auto* PC=It->Get();const APawn* Pawn=PC?PC->GetPawn():nullptr;
        if(!Pawn)continue;
        const FVector Position=Pawn->GetActorLocation();
        const int32 Planet=Voyager::NearestPlanet(BuiltSystem,Position);
        const double Altitude=Voyager::SurfaceAltitude(BuiltSystem,Planet,Position);
        if(Altitude>DistantFadeEnd||Altitude< -41000.)continue;
        if(Altitude>=0.&&PC->IsLocalController()&&!Cast<ACharacter>(Pawn)&&GetNetMode()!=NM_DedicatedServer&&
           FlightViews.Num()<MaxPlayerViews&&SupportsWoodland(Voyager::Biome(BuiltSystem,Planet)))
        {
            const FVector Up=Voyager::SurfaceNormal(BuiltSystem,Planet,Position);
            const FVector Lead=FVector::VectorPlaneProject(Pawn->GetVelocity(),Up);
            FlightViews.Add(Position+(Lead*1.25).GetClampedToMaxSize(38000.));
        }
        if(Altitude>CanopyAltitude)continue;
        const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld());
        const double Lower=Store&&Store->IsCarvedAuthoritative(BuiltSystem,Planet,Position-Voyager::PlanetCenter(BuiltSystem,Planet))?-41000.0:-2000.0;
        if(Altitude<Lower)continue;
        if(PC->IsLocalController()&&GetNetMode()!=NM_DedicatedServer&&RenderViews.Num()<MaxPlayerViews)
        {
            // Lead the existing bounded stream by at most one grass cell on
            // foot-level passes and one canopy cell on faster overflights.
            // Movement and collision always use the actual observer.
            const FVector Up=Voyager::SurfaceNormal(BuiltSystem,Planet,Position);
            const FVector Ahead=FVector::VectorPlaneProject(Pawn->GetVelocity(),Up);
            const double Lead=Cast<ACharacter>(Pawn)?0.:(Altitude<GroundAltitude?3300.:14500.);
            RenderViews.Add(Position+(Ahead*.56).GetClampedToMaxSize(Lead));
        }
        // Warm nearby trunk and boulder bodies as the pilot slows to land.
        // The ordinary hull and exit sweeps can then see the same obstacles
        // as the explorer, without building an entire ring on disembarkation.
        const bool bLanding=Altitude<GearApproachHeight&&Altitude>=0.&&
            Pawn->GetVelocity().SizeSquared()<FMath::Square(GearApproachSpeed);
        if((bAuthorityWorld||PC->IsLocalController())&&(Cast<ACharacter>(Pawn)||bLanding)&&CollisionViews.Num()<MaxPlayerViews)
            CollisionViews.Add(Position);
    }
    if(bForce||ViewMoved(FlightViews,LastFlightViews,9500.))
    {EvaluateDistant(FlightViews);LastFlightViews=FlightViews;}
    if(bForce||ViewMoved(RenderViews,LastRenderViews,1800.))
    {EvaluateDecoration(RenderViews);LastRenderViews=RenderViews;}
    if(bForce||ViewMoved(CollisionViews,LastCollisionViews,700.))
    {EvaluateCollision(CollisionViews);LastCollisionViews=CollisionViews;}
    PruneCache();
}

void AVoyagerVegetation::EvaluateDistant(const TArray<FVector>& Views)
{
    TMap<uint64,double> Distances;
    for(const FVector& View:Views)NearbyCells(BuiltSystem,View,DistantLevel,DistantFadeEnd,Distances);
    DesiredDistant=OrderedKeys(Distances,MaxDistantCells);
    WantedDistant.Reset();
    for(uint64 K:DesiredDistant)WantedDistant.Add(K);
    for(auto& Pair:DistantCells)
    {
        const bool Visible=WantedDistant.Contains(Pair.Key);
        if(Visible==Pair.Value.bVisible)continue;
        // On landing, leave distant silhouettes in place for their bounded
        // retirement. Reboarding can reuse the surviving batches directly.
        if(Views.IsEmpty())continue;
        Pair.Value.bVisible=Visible;
        for(auto& C:Pair.Value.Components)if(IsValid(C))C->SetVisibility(Visible);
    }
}

void AVoyagerVegetation::RemoveDistant(uint64 K)
{
    if(auto* Cell=DistantCells.Find(K))
        for(auto& C:Cell->Components)
            if(IsValid(C)){RemoveInstanceComponent(C);C->DestroyComponent();}
    DistantCells.Remove(K);
}

void AVoyagerVegetation::ClearDistant()
{
    LastFlightViews.Reset();WantedDistant.Reset();DesiredDistant.Reset();
    // Jobs own plain values only. Dropping the futures discards old-system
    // results without waiting for the worker or retaining the actor.
    DistantJobs.Reset();
    TArray<uint64> Keys;DistantCells.GetKeys(Keys);
    for(uint64 K:Keys)RemoveDistant(K);
}

int32 AVoyagerVegetation::ActiveDistantTreeCount() const
{
    int32 Total=0;
    for(const auto& Pair:DistantCells)if(Pair.Value.bVisible)Total+=Pair.Value.Trees;
    return Total;
}

void AVoyagerVegetation::StreamDistant()
{
    if(DesiredDistant.IsEmpty()&&DistantCells.IsEmpty()&&DistantJobs.IsEmpty())return;
    TRACE_CPUPROFILER_EVENT_SCOPE(VoyagerDistantCanopy);
    TArray<uint64,TInlineAllocator<1>> Retire;
    for(const auto& Pair:DistantCells)
        if(!WantedDistant.Contains(Pair.Key)){Retire.Add(Pair.Key);break;}
    for(uint64 K:Retire)RemoveDistant(K);

    int32 Installed=0;
    for(auto It=DistantJobs.CreateIterator();It;++It)
    {
        if(!It.Value().IsReady())continue;
        if(WantedDistant.Contains(It.Key()))
        {
            if(Installed>=1||DistantCells.Num()>=MaxDistantCells)continue;
            InstallDistant(It.Key(),It.Value().Get());++Installed;
        }
        It.RemoveCurrent();
    }
    for(uint64 K:DesiredDistant)
    {
        if(DistantJobs.Num()>=4)break;
        if(DistantCells.Contains(K)||DistantJobs.Contains(K))continue;
        DistantJobs.Add(K,Async(EAsyncExecution::ThreadPool,[K,System=BuiltSystem]()
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(VoyagerSampleDistantGrove);
            TArray<FVoyagerNaturePlacement> Samples;
            Samples.Reserve(Subcells*Subcells*MaxDistantSamples);
            for(int32 Y=0;Y<Subcells;++Y)for(int32 X=0;X<Subcells;++X)
            {
                const uint64 Child=CellKey(PlanetOf(K),FaceOf(K),CanopyLevel,XOf(K)*Subcells+X,YOf(K)*Subcells+Y);
                SampleGrove(System,Child,true,Samples);
            }
            return Samples;
        }));
    }
}

void AVoyagerVegetation::InstallDistant(uint64 K,const TArray<FVoyagerNaturePlacement>& Samples)
{
    // Only the game thread reads the live delta records and touches components.
    auto& Cell=DistantCells.Add(K);
    if(Samples.IsEmpty())return;
    const int32 Planet=PlanetOf(K),Biome=Voyager::Biome(BuiltSystem,Planet);
    const FVector Centre=Voyager::PlanetCenter(BuiltSystem,Planet);
    const FVector Origin=Voyager::SurfacePoint(BuiltSystem,Planet,CellDirection(K));
    const auto* Cuts=UVoyagerExcavationSubsystem::Find(GetWorld());
    const auto* Breakage=AVoyagerBreakage::Find(GetWorld());
    TArray<FTransform> Batch[2];
    TArray<uint64> Ids[2];
    TArray<FVector> Positions[2];
    for(const auto& Tree:Samples)
    {
        if(Breakage&&Breakage->IsBroken(BuiltSystem,Planet,uint8(lc::BreakKind::Tree),Tree.Id))continue;
        if(Cuts&&Cuts->IsCarvedAuthoritative(BuiltSystem,Planet,CarveProbe(Tree.Position-Centre,Tree.Mesh,false)))continue;
        const int32 Index=Tree.Mesh==WoodFir?1:0;
        // Broaden the silhouette to represent neighbouring crowns omitted by thinning.
        Batch[Index].Emplace(Tree.Rotation,Tree.Position-Origin,Tree.Scale*FVector(1.85,1.85,1.12));
        Ids[Index].Add(Tree.Id);Positions[Index].Add(Tree.Position);
    }
    for(int32 Index=0;Index<2;++Index)
    {
        if(Batch[Index].IsEmpty()||!FarMeshes.IsValidIndex(Index)||!FarMeshes[Index])continue;
        auto* C=NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
        AddInstanceComponent(C);C->SetupAttachment(GetRootComponent());
        C->ComponentTags.Add(TEXT("DistantCanopy"));
        C->SetRelativeLocation(Origin);C->SetMobility(EComponentMobility::Static);
        C->SetStaticMesh(FarMeshes[Index]);
        if(Biome!=0)
        {
            const int32 Variant=-1-Biome*2-Index;
            if(!MaterialVariants.Contains(Variant))
                if(auto* Base=FarMeshes[Index]->GetMaterial(0))
                {
                    auto* Material=UMaterialInstanceDynamic::Create(Base,this);
                    Material->SetVectorParameterValue(TEXT("Tint"),CanopyTint(Biome,Index==1?WoodFir:WoodOak));
                    MaterialVariants.Add(Variant,Material);
                }
            if(auto* Material=MaterialVariants.Find(Variant))C->SetMaterial(0,Material->Get());
        }
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetGenerateOverlapEvents(false);
        C->SetCanEverAffectNavigation(false);C->SetCastShadow(false);
        C->SetCullDistances(DistantFadeStart,DistantFadeEnd);
        C->bAutoRebuildTreeOnInstanceChanges=false;C->RegisterComponent();
        C->AddInstances(Batch[Index],false,false,false);C->BuildTreeIfOutdated(true,true);
        Cell.Components.Add(C);Cell.Trees+=Batch[Index].Num();
        Cell.InstanceIds.Add(MoveTemp(Ids[Index]));Cell.InstancePositions.Add(MoveTemp(Positions[Index]));
    }
}

void AVoyagerVegetation::EvaluateDecoration(const TArray<FVector>& Views)
{
    TMap<uint64,double> Canopy,Ground;
    for(FVector View:Views)
    {
        NearbyCells(BuiltSystem,View,CanopyLevel,CanopyRange,Canopy);
        const int32 Planet=Voyager::NearestPlanet(BuiltSystem,View);
        if(Voyager::SurfaceAltitude(BuiltSystem,Planet,View)<GroundAltitude)
            NearbyCells(BuiltSystem,View,GroundLevel,GroundRange,Ground);
    }
    const TArray<uint64> Far=OrderedKeys(Canopy,MaxCanopyCells),Near=OrderedKeys(Ground,MaxGroundCells);
    DesiredCells.Reset();
    // Interleave the queues so nearby ground cover never waits behind an entire
    // horizon of tree cells after landing.
    for(int32 I=0;I<FMath::Max(Far.Num(),Near.Num());++I)
    {if(Near.IsValidIndex(I))DesiredCells.Add(Near[I]);if(Far.IsValidIndex(I))DesiredCells.Add(Far[I]);}
    WantedCellKeys.Reset();for(uint64 K:DesiredCells)WantedCellKeys.Add(K);
    for(auto& Pair:Cells)
    {
        const bool bVisible=WantedCellKeys.Contains(Pair.Key);
        if(Pair.Value.bVisible==bVisible)continue;
        Pair.Value.bVisible=bVisible;
        for(UHierarchicalInstancedStaticMeshComponent* Component:Pair.Value.Components)
            if(IsValid(Component))Component->SetVisibility(bVisible);
    }
}

TArray<FVoyagerNaturePlacement> AVoyagerVegetation::GeneratePlacements(uint64 K) const
{
    TArray<FVoyagerNaturePlacement> Result;
    const bool bGround=LevelOf(K)==GroundLevel;
    const int32 Planet=PlanetOf(K),Face=FaceOf(K),Biome=Voyager::Biome(BuiltSystem,Planet);
    const double Radius=Voyager::PlanetRadius(BuiltSystem,Planet),Span=2./double(1<<LevelOf(K));
    const double U0=-1.+XOf(K)*Span,V0=-1.+YOf(K)*Span;
    const FVector A=CubeDirection(Face,U0,V0)*Radius,B=CubeDirection(Face,U0+Span,V0)*Radius,C=CubeDirection(Face,U0,V0+Span)*Radius;
    const double Area=FVector::CrossProduct(B-A,C-A).Size();
    const int32 Candidates=FMath::Clamp(FMath::RoundToInt(Area/(bGround?40000.:1800000.)),bGround?24:8,bGround?384:128);
    const int32 Side=FMath::CeilToInt(FMath::Sqrt(double(Candidates)));
    const uint32 Seed=Voyager::Hash(uint32(Voyager::PlanetSeed(BuiltSystem,Planet))^uint32(K)^uint32(K>>32)^0x3854b61du);
    FRandomStream Random{int32(Seed)};
    const uint32 ClimateSeed=Voyager::Hash(uint32(Voyager::PlanetSeed(BuiltSystem,Planet))^0x1491c32bu);
    const FVector ClimateOffset(double(ClimateSeed%77),double(ClimateSeed%41),double(ClimateSeed%103));
    const auto& Flora=FloraHabitats[Biome];
    const double Stature=.80+.40*double((ClimateSeed>>9)&255)/255.;
    const bool Wet=Voyager::HasOcean(BuiltSystem,Planet);
    const FVector Vent=Biome==3?Voyager::SummitDirection(BuiltSystem,Planet):FVector::ZeroVector;
    const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld());
    Result.Reserve(bGround?Candidates:Candidates+MaxGroveCandidates/2);
    for(int32 I=0;I<Candidates;++I)
    {
        const double U=U0+Span*(double(I%Side)+Random.FRandRange(.08f,.92f))/Side;
        const double V=V0+Span*(double(I/Side)+Random.FRandRange(.08f,.92f))/Side;
        const FVector Up=CubeDirection(Face,U,V);
        const double NorthDistance=(Up-FVector::UpVector).Size()*Radius;
        const double Clearing=bGround?1200.:3500.;
        if(NorthDistance<Clearing)continue;
        const double Feather=bGround?800.:2000.;
        if(NorthDistance<Clearing+Feather&&Random.FRand()>(NorthDistance-Clearing)/Feather)continue;
        if(AVoyagerSettlement::IsWithinSite(BuiltSystem,Planet,Up,1200.))continue;
        if((Up-FVector(2100.,900.,Radius).GetSafeNormal()).Size()*Radius<(bGround?750.:1800.))continue;
        const double Height=Voyager::TerrainHeight(BuiltSystem,Planet,Up);
        // Low basins on the two original ocean climates used to skip the rest
        // of this candidate before drawing a species. Preserve the sequence
        // on adjacent dry land by giving the new shore its own random stream.
        const bool Shore=(Biome==0||Biome==4)&&Height<-25000.;
        FRandomStream ShoreRandom(int32(Voyager::Hash(Seed^uint32(I)*0xd31f1737u)));
        FRandomStream& Pick=Shore?ShoreRandom:Random;
        const double Habitat=.5+.5*FMath::PerlinNoise3D(Up*(Radius/140000.)+ClimateOffset);
        int32 Mesh=Boulder;
        const float Roll=Pick.FRand();
        if(bGround)
        {
            if(Biome==3&&Roll>.08f)continue;
            if(Biome==1&&Roll>.27f)continue;
            if(Biome==2&&Roll>.43f)continue;
            if(Pick.FRand()>FMath::Clamp(Habitat+.36,.2,.97))continue;
            Mesh=((Biome==0||Biome==4)&&Pick.FRand()<(Biome==4?.23f:.09f))?Fern:Grass;
            if(Biome==1&&Pick.FRand()<.12f)Mesh=DryShrub;
        }
        else
        {
            if(Pick.FRand()>FMath::Clamp(Habitat+.27,.20,.95))continue;
            switch(Biome)
            {
            case 0:Mesh=Roll<.61f?Broadleaf:Roll<.77f?Conifer:Roll<.88f?DryShrub:Boulder;break;
            case 1:Mesh=Roll<.48f?DryShrub:Boulder;break;
            case 2:Mesh=Roll<.65f?Conifer:Roll<.90f?Boulder:DryShrub;break;
            case 3:Mesh=Roll<.12f?DryShrub:Boulder;break;
            default:Mesh=Roll<.56f?Broadleaf:Roll<.78f?DryShrub:Boulder;break;
            }
        }
        const float Size=Pick.FRandRange(.65f,1.45f);
        const float Yaw=Pick.FRandRange(0.f,360.f);
        FVoyagerNaturePlacement Placement;
        // Near placements reserve two low bits for satellite grass clumps.
        // Coarse obstacle identities are unchanged; their level13 encoding has
        // bit45 set, whereas the level15 near encoding cannot set that bit.
        Placement.Id=bGround?(K<<11)|(uint64(I)<<2):(K<<9)|uint64(I);
        Placement.Mesh=Mesh;
        Placement.Scale=FVector(Size*Pick.FRandRange(.88f,1.13f),Size*Pick.FRandRange(.88f,1.13f),Size);
        if(Mesh==Boulder)Placement.Scale*=Pick.FRandRange(.42f,1.45f);
        if(Mesh==DryShrub&&bGround)Placement.Scale*=.55;
        // Consume the original stream before filtering. An excavation or a
        // change in slope must never reshuffle the next tree's location.
        const bool Tree=IsTree(Mesh);
        if(Wet&&Height<Voyager::SeaLevel+(Tree?TreeClearance:BeachClearance))continue;
        if(Biome==3&&FVector::DistSquared(Up,Vent)<FMath::Square(40000./Radius))continue;
        if(Store&&Store->IsCarvedAuthoritative(BuiltSystem,Planet,Up*(Radius+Height-50.)))continue;
        const FQuat Tangent=Voyager::TangentRotation(Up).Quaternion();
        const FVector Position=Voyager::PlanetCenter(BuiltSystem,Planet)+Up*(Radius+Height);
        const FVector PX=Voyager::SurfacePoint(BuiltSystem,Planet,Up+Tangent.GetAxisX()*(200./Radius));
        const FVector PY=Voyager::SurfacePoint(BuiltSystem,Planet,Up+Tangent.GetAxisY()*(200./Radius));
        const FVector Normal=FVector::CrossProduct(PX-Position,PY-Position).GetSafeNormal(UE_SMALL_NUMBER,Up);
        const double Slope=FVector::DotProduct(Normal,Up);
        if(Slope<(Tree?.84:Mesh==Boulder?.62:.74))continue;
        // Shared three-dimensional patches continue across cube-face joins.
        // Below the timberline sheltered stands are tall, separated by glades.
        // Above it vegetation gives way to weathered outcrops.
        const double Patch=FMath::PerlinNoise3D(Up*(Radius/9300.)+ClimateOffset);
        const double Shelter=FMath::SmoothStep(-.24,.32,Patch+.52*(Habitat-.5));
        const double Alpine=FMath::SmoothStep(Biome==2?52000.:97000.,Biome==2?121000.:202000.,Height);
        const double Chance=double(Voyager::Hash(Seed^uint32(I)*0x9e3779b9u))/4294967296.;
        if(Tree)
        {
            const double Density=FMath::Lerp(1.,.31+.69*Shelter,FMath::SmoothStep(20000.,46000.,NorthDistance));
            if(Chance>Density*(1.-Alpine))continue;
            Placement.Scale*=(.93+.61*Shelter)*(1.-.39*Alpine);
            // Retain scattered weathered conifers between the fuller firs.
            if(Mesh==Conifer&&Voyager::Hash(Seed+I)%5!=0)Placement.Mesh=WoodFir;
        }
        else if(Mesh==Boulder)
        {
            // Erosion exposes spines of basalt and broken granite. Scale
            // stays on the placement, shared by trunk collision and debris.
            const double Vein=1.-FMath::SmoothStep(.02,.18,FMath::Abs(Patch));
            const double Exposure=FMath::Max(Alpine,FMath::SmoothStep(.06,.29,1.-Slope));
            const double Weathering=Vein*(Biome==3?1.:.2+.8*Exposure);
            Placement.Scale.X*=1.+Weathering*.58;
            Placement.Scale.Y*=1.+Weathering*.75;
            Placement.Scale.Z*=1.+Weathering*(Biome==3?2.1:1.12);
        }
        else
        {
            if(Chance>1.-Alpine*.91)continue;
            Placement.Scale*=.79+.55*Shelter;
            if(!bGround&&Mesh==DryShrub&&(Biome==0||Biome==4)&&Shelter>.25)
                Placement.Mesh=Hazel;
            if(bGround&&Mesh==Grass)
            {
                const bool Woodland=SupportsWoodland(Biome);
                const double Swath=Woodland?FMath::PerlinNoise3D(Up*(Radius/1250.)-ClimateOffset):0.;
                if(Woodland)
                {
                    if(Swath+.36*(Chance-.5)>.015)Placement.Mesh=Meadow;
                    Placement.Scale*=FVector(1.28,1.28,.87+.36*Shelter);
                }
                // Separate draw preserves all previous positions and IDs. This
                // changes presentation only and leaves the collision stream alone.
                const double Draw=double(Voyager::Hash(Seed+uint32(I)*0x7ff21u+0xc189f17bu))/4294967296.;
                const double Suitability=FloraSuitability(Biome,Shelter,Alpine,Swath);
                if(Draw<FMath::Lerp(Flora.Scattered,Flora.InPatch,Suitability)&&NatureMeshes.IsValidIndex(Flora.Mesh)&&NatureMeshes[Flora.Mesh])
                {
                    Placement.Mesh=Flora.Mesh;
                    Placement.Scale*=FVector(.81,.81,Stature);
                }
            }
        }
        // Trees remain radial, low vegetation follows the sampled ground normal.
        Placement.Rotation=(Tree?Tangent:Voyager::TangentRotation(Normal).Quaternion())*FRotator(0,Yaw,0).Quaternion();
        Placement.Position=Position-Up*(Mesh==Boulder?14.:2.);
        Result.Add(Placement);
    }
    if(!bGround)
    {
        const int32 BaseCount=Result.Num();
        SampleGrove(BuiltSystem,K,false,Result);
        if(Store)
        {
            const FVector Centre=Voyager::PlanetCenter(BuiltSystem,Planet);
            for(int32 I=Result.Num()-1;I>=BaseCount;--I)
                if(Store->IsCarvedAuthoritative(BuiltSystem,Planet,CarveProbe(Result[I].Position-Centre,Result[I].Mesh,false)))
                    Result.RemoveAtSwap(I,1,EAllowShrinking::No);
        }
    }
    if(bGround&&Wet&&!Result.IsEmpty())
    {
        // Photographed clumps read as isolated tufts at two-metre spacing. Keep
        // the stable base distribution and fill its neighbourhood with up to
        // three varied satellites, rather than increasing the streaming radius.
        // Each round visits every base before adding another satellite, and the
        // hard per-cell cap bounds a fully populated 64-cell meadow at 49,152.
        const int32 BaseCount=Result.Num();
        Result.Reserve(MaxGroundInstancesPerCell);
        for(int32 Round=1;Round<=3&&Result.Num()<MaxGroundInstancesPerCell;++Round)
            for(int32 Index=0;Index<BaseCount&&Result.Num()<MaxGroundInstancesPerCell;++Index)
            {
                const FVoyagerNaturePlacement Base=Result[Index];
                if(Base.Mesh!=Grass&&Base.Mesh!=Meadow&&!IsFlora(Base.Mesh))continue;
                FRandomStream ClusterRandom(int32(Voyager::Hash(Seed^uint32(Base.Id)^uint32(Base.Id>>32)^uint32(Round*7307))));
                const double Angle=(Round-1)*UE_TWO_PI/3.+ClusterRandom.FRandRange(-.55f,.55f);
                const double Reach=ClusterRandom.FRandRange(42.f,85.f);
                const FVector Offset=(Base.Rotation.GetAxisX()*FMath::Cos(Angle)+Base.Rotation.GetAxisY()*FMath::Sin(Angle))*Reach;
                const FVector Up=Voyager::SurfaceNormal(BuiltSystem,Planet,Base.Position+Offset);
                if((Up-FVector::UpVector).Size()*Radius<1200.)continue;
                if(AVoyagerSettlement::IsWithinSite(BuiltSystem,Planet,Up,1200.))continue;
                if((Up-FVector(2100.,900.,Radius).GetSafeNormal()).Size()*Radius<750.)continue;
                const double Height=Voyager::TerrainHeight(BuiltSystem,Planet,Up);
                if(Height<Voyager::SeaLevel+BeachClearance)continue;
                FVoyagerNaturePlacement Satellite=Base;
                Satellite.Id=Base.Id|uint64(Round);
                Satellite.Position=Voyager::PlanetCenter(BuiltSystem,Planet)+Up*(Radius+Height-2.);
                if(Store&&Store->IsCarvedAuthoritative(BuiltSystem,Planet,Up*(Radius+Height-12.)))continue;
                if(IsFlora(Base.Mesh))
                {
                    Satellite.Mesh=Grass;
                    Satellite.Scale/=FVector(.81,.81,Stature);
                }
                Satellite.Rotation=Base.Rotation*FRotator(0,ClusterRandom.FRandRange(-95.f,95.f),0).Quaternion();
                Satellite.Scale*=ClusterRandom.FRandRange(.68f,1.13f);
                if(SupportsWoodland(Biome)&&ClusterRandom.FRand()<.17f)
                    Satellite.Mesh=Base.Mesh==Meadow?Grass:Meadow;
                Result.Add(Satellite);
            }
    }
    return Result;
}

const TArray<FVoyagerNaturePlacement>& AVoyagerVegetation::CoarsePlacements(uint64 Key)
{
    if(const auto* Cached=CoarseCache.Find(Key))return *Cached;
    return CoarseCache.Add(Key,GeneratePlacements(Key));
}

void AVoyagerVegetation::BuildCell(uint64 Key)
{
    if(Cells.Contains(Key)||Cells.Num()>=MaxCanopyCells+MaxGroundCells||GetNetMode()==NM_DedicatedServer)return;
    const bool bGround=LevelOf(Key)==GroundLevel;
    TArray<FVoyagerNaturePlacement> Ground;
    if(bGround)Ground=GeneratePlacements(Key);
    const auto& Placements=bGround?Ground:CoarsePlacements(Key);
    const int32 Planet=PlanetOf(Key);
    const FVector Origin=Voyager::SurfacePoint(BuiltSystem,Planet,CellDirection(Key));
    FVoyagerVegetationCell& Cell=Cells.Add(Key);Cell.Serial=++CellSerial;
    TArray<FTransform> Batches[MeshCount];TArray<uint64> Ids[MeshCount];TArray<FVector> Positions[MeshCount];
    const auto* Breakage=AVoyagerBreakage::Find(GetWorld());
    const FVector PlanetCentre=Voyager::PlanetCenter(BuiltSystem,Planet);
    TArray<uint64> Felled;
    for(const auto& Placement:Placements)
    {
        if(!NatureMeshes.IsValidIndex(Placement.Mesh)||!NatureMeshes[Placement.Mesh])continue;
        // What is broken is never drawn again; a felled tree lies where it stood instead.
        if(Breakage)
        {
            if(IsKeyedBreakable(Placement.Mesh,bGround)&&Breakage->IsBroken(BuiltSystem,Planet,uint8(BreakKindOf(Placement.Mesh)),Placement.Id))
            {if(IsTree(Placement.Mesh))Felled.Add(Placement.Id);++Cell.Hidden;continue;}
            if(bGround&&Breakage->IsScorched(BuiltSystem,Planet,Placement.Position-PlanetCentre)){++Cell.Hidden;continue;}
        }
        Batches[Placement.Mesh].Emplace(Placement.Rotation,Placement.Position-Origin,Placement.Scale);
        Ids[Placement.Mesh].Add(Placement.Id);Positions[Placement.Mesh].Add(Placement.Position);
        ++Cell.Instances;
        if(IsTree(Placement.Mesh))++Cell.Trees;
        if(IsGroundCover(Placement.Mesh))++Cell.Grass;
        if(IsFlora(Placement.Mesh))++Cell.Flora;
    }
    for(int32 Mesh=0;Mesh<MeshCount;++Mesh)
    {
        if(Batches[Mesh].IsEmpty())continue;
        Cell.InstanceIds.Add(MoveTemp(Ids[Mesh]));Cell.InstancePositions.Add(MoveTemp(Positions[Mesh]));
        auto* Instances=NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
        AddInstanceComponent(Instances);Instances->SetupAttachment(GetRootComponent());
        Instances->SetRelativeLocation(Origin);Instances->SetMobility(EComponentMobility::Static);
        Instances->SetStaticMesh(NatureMeshes[Mesh]);
        const int32 Biome=Voyager::Biome(BuiltSystem,PlanetOf(Key));
        // Reuse one material per species/climate and leaf representation. The
        // tree's last LOD has its own baked canopy atlas in section slot 2.
        if(Biome!=0||Mesh==Boulder||IsFlora(Mesh))
        {
            const bool bTree=IsTree(Mesh);
            const int32 FirstSlot=bTree||Mesh==DryShrub||Mesh==Hazel?1:0;
            for(int32 Slot=FirstSlot;Slot<=(bTree?2:FirstSlot);++Slot)
            {
                const int32 VariantKey=(Biome*MeshCount+Mesh)*2+(Slot-FirstSlot);
                if(!MaterialVariants.Contains(VariantKey))
                {
                    UMaterialInterface* Base=NatureMeshes[Mesh]->GetMaterial(Slot);
                    if(!Base)continue;
                    const FLinearColor Color=IsFlora(Mesh)?FloraTint(Voyager::PlanetSeed(BuiltSystem,Planet)):CanopyTint(Biome,Mesh);
                    auto* Material=UMaterialInstanceDynamic::Create(Base,this);
                    if(IsFlora(Mesh))Material->SetScalarParameterValue(TEXT("Bend"),float(FloraHabitats[Biome].WindBend));
                    Material->SetVectorParameterValue(TEXT("Tint"),Color);MaterialVariants.Add(VariantKey,Material);
                }
                if(auto* Material=MaterialVariants.Find(VariantKey))Instances->SetMaterial(Slot,Material->Get());
            }
        }
        Instances->SetCollisionEnabled(ECollisionEnabled::NoCollision);Instances->SetGenerateOverlapEvents(false);
        Instances->SetCanEverAffectNavigation(false);Instances->SetCastShadow(!bGround);
        if(bGround)Instances->SetCullDistances(6500,11000);
        else if(IsTree(Mesh))Instances->SetCullDistances(CanopyFadeStart,CanopyFadeEnd);
        else Instances->SetCullDistances(26000,48000);
        if(bGround||IsTree(Mesh))Instances->SetLODDistanceScale(bGround?.71f:.76f);
        Instances->bAutoRebuildTreeOnInstanceChanges=false;
        Instances->RegisterComponent();
        Instances->AddInstances(Batches[Mesh],false,false,false);
        Instances->BuildTreeIfOutdated(true,true);
        Cell.Components.Add(Instances);
    }
    // Felled trunks: at once for trees broken before this cell existed, after the debris
    // lifetime for one broken while its falling body is still in the air.
    for(const uint64 Id:Felled)
    {
        if(const double* Due=FallenDue.Find(Id);Due&&*Due>GetWorld()->GetTimeSeconds())continue;
        LayFallenTrunk(Id);
    }
    if(!bGround&&Breakage)
    {
        TArray<lc::Scorch> PlanetScorches;Breakage->GetScorches(BuiltSystem,Planet,PlanetScorches);
        const double Span=2./double(1<<LevelOf(Key)),Reach=Voyager::PlanetRadius(BuiltSystem,Planet)*Span*.8+lc::BreakageMaxScorchRadiusCm;
        for(const lc::Scorch& S:PlanetScorches)
        {
            const FVector Centre=PlanetCentre+FVector(S.x,S.y,S.z);
            if(FVector::DistSquared(Centre,Origin)<=Reach*Reach)AddScorchMark(Key,Centre,S.radiusCm);
        }
    }
}
void AVoyagerVegetation::HideInstance(uint64 Key)
{
    const uint64 NearKey=Key>>CanopyIdShift;
    const uint64 FarKey=CellKey(PlanetOf(NearKey),FaceOf(NearKey),DistantLevel,XOf(NearKey)/Subcells,YOf(NearKey)/Subcells);
    auto Hide=[this,Key](FVoyagerVegetationCell* Cell,bool Distant)
    {
        if(!Cell)return;
        for(int32 Component=0;Component<Cell->Components.Num()&&Component<Cell->InstanceIds.Num();++Component)
        {
            const int32 Index=Cell->InstanceIds[Component].IndexOfByKey(Key);if(Index==INDEX_NONE)continue;
            if(auto* Mesh=Cell->Components[Component].Get())
            {
                FTransform Current;
                if(Mesh->GetInstanceTransform(Index,Current,false)&&Current.GetScale3D().X<.01)return;
                Mesh->UpdateInstanceTransform(Index,HiddenInstanceTransform,false,true,true);++Cell->Hidden;
                Mesh->BuildTreeIfOutdated(true,true);
                if(Distant||IsTree(NatureMeshes.IndexOfByKey(Mesh->GetStaticMesh())))--Cell->Trees;
            }
            return;
        }
    };
    Hide(Cells.Find(NearKey),false);
    Hide(DistantCells.Find(FarKey),true);
}
void AVoyagerVegetation::LayFallenTrunk(uint64 Key)
{
    const uint64 CellKey=Key>>CanopyIdShift;
    FVoyagerVegetationCell* Cell=Cells.Find(CellKey);if(!Cell||Cell->Fallen.Contains(Key)||GetNetMode()==NM_DedicatedServer)return;
    const FVoyagerNaturePlacement* Placement=nullptr;
    for(const auto& Candidate:CoarsePlacements(CellKey))if(Candidate.Id==Key){Placement=&Candidate;break;}
    if(!Placement||!IsTree(Placement->Mesh)||!NatureMeshes.IsValidIndex(Placement->Mesh)||!NatureMeshes[Placement->Mesh])return;
    // Lying along a heading the key decides, base where the tree stood, trunk on the ground.
    float Height=0,Radius=0;TrunkProxy(*Placement,Height,Radius);
    const FVector Up=Placement->Rotation.GetAxisZ();
    const double Heading=double(Voyager::Hash(uint32(Key)^uint32(Key>>32)^0x71f2a3c5u)%3600)*.1;
    const FQuat Frame=Voyager::TangentRotation(Up,Placement->Rotation.GetAxisX()).Quaternion()*FRotator(0,float(Heading),0).Quaternion();
    const FTransform Lying(Frame*FQuat(FVector(0,1,0),UE_HALF_PI),Placement->Position+Up*(Radius*.9),Placement->Scale);
    const int32 Planet=PlanetOf(CellKey);
    // D-067: a trunk whose middle would lie over dug-out ground went down with it.
    if(const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))
        if(Store->IsCarvedAuthoritative(BuiltSystem,Planet,FallenTrunkProbe(Lying,Placement->Mesh,Voyager::PlanetCenter(BuiltSystem,Planet))))
        {FallenDue.Remove(Key);return;}
    if(Cell->FallenTrunks.Num()<MeshCount)Cell->FallenTrunks.SetNum(MeshCount);
    const FVector Origin=Voyager::SurfacePoint(BuiltSystem,Planet,CellDirection(CellKey));
    UHierarchicalInstancedStaticMeshComponent* Trunks=Cell->FallenTrunks[Placement->Mesh];
    if(!Trunks)
    {
        Trunks=NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
        AddInstanceComponent(Trunks);Trunks->SetupAttachment(GetRootComponent());
        Trunks->SetRelativeLocation(Origin);Trunks->SetMobility(EComponentMobility::Static);
        Trunks->SetStaticMesh(NatureMeshes[Placement->Mesh]);
        const int32 VariantKey=(Voyager::Biome(BuiltSystem,Planet)*MeshCount+Placement->Mesh)*2;
        for(int32 Index=0;Index<2;++Index)
            if(auto* Material=MaterialVariants.Find(VariantKey+Index))Trunks->SetMaterial(1+Index,Material->Get());
        Trunks->SetCollisionEnabled(ECollisionEnabled::NoCollision);Trunks->SetGenerateOverlapEvents(false);
        Trunks->SetCanEverAffectNavigation(false);Trunks->SetCastShadow(true);Trunks->SetCullDistances(44000,75000);
        Trunks->bAutoRebuildTreeOnInstanceChanges=false;Trunks->RegisterComponent();
        Cell->FallenTrunks[Placement->Mesh]=Trunks;
    }
    Trunks->AddInstance(FTransform(Lying.GetRotation(),Lying.GetLocation()-Origin,Lying.GetScale3D()),false);
    Trunks->BuildTreeIfOutdated(true,true);
    Cell->Fallen.Add(Key);Laid.Add(Key);FallenDue.Remove(Key);
}
void AVoyagerVegetation::LayFallenTrunksNow()
{
    TArray<uint64> Keys;FallenDue.GetKeys(Keys);
    for(const uint64 Key:Keys){FallenDue.Remove(Key);LayFallenTrunk(Key);}
}
void AVoyagerVegetation::AddScorchMark(uint64 CanopyKey,const FVector& Centre,double Radius)
{
    FVoyagerVegetationCell* Cell=Cells.Find(CanopyKey);if(!Cell||GetNetMode()==NM_DedicatedServer)return;
    const int32 Planet=PlanetOf(CanopyKey);
    const FVector Origin=Voyager::SurfacePoint(BuiltSystem,Planet,CellDirection(CanopyKey));
    // Legacy scorch discs are only valid on intact ground. A record that meets a cut
    // keeps its authoritative burn/vegetation state but draws no overlay: a planar mark
    // cannot follow the crater walls, and smaller discs leave artificial black polka dots.
    const FVector Up=Voyager::SurfaceNormal(BuiltSystem,Planet,Centre);
    const FVector Ground=Voyager::SurfacePoint(BuiltSystem,Planet,Up,3.);
    const FVector Relative=Ground-Voyager::PlanetCenter(BuiltSystem,Planet);
    if(const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))
    {
        TArray<lc::ExcavationPrimitive> Cuts;
        Store->GatherNearby(BuiltSystem,Planet,FBox(Relative-FVector(Radius+10),Relative+FVector(Radius+10)),Cuts);
        if(ScorchMeetsCut(Relative,Radius,Cuts))return;
    }
    if(!Cell->ScorchMarks)
    {
        auto* Marks=NewObject<UInstancedStaticMeshComponent>(this);
        AddInstanceComponent(Marks);Marks->SetupAttachment(GetRootComponent());
        Marks->SetRelativeLocation(Origin);Marks->SetMobility(EComponentMobility::Static);
        Marks->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));
        auto* Material=RiftVisual::Material(this,FLinearColor(.040f,.034f,.028f));Material->SetScalarParameterValue(TEXT("Roughness"),.95f);
        Marks->SetMaterial(0,Material);Marks->SetCollisionEnabled(ECollisionEnabled::NoCollision);Marks->SetGenerateOverlapEvents(false);
        Marks->SetCanEverAffectNavigation(false);Marks->SetCastShadow(false);Marks->SetCullDistances(30000,45000);
        Marks->ComponentTags.Add(TEXT("ExcavationScorch"));Marks->RegisterComponent();Cell->ScorchMarks=Marks;
    }
    const double Diameter=Radius*2./100.;
    Cell->ScorchMarks->AddInstance(FTransform(Voyager::TangentRotation(Up).Quaternion(),Ground-Origin,FVector(Diameter,Diameter,.035)),false);

}
void AVoyagerVegetation::PresentBroken(int32 Planet,uint8 Kind,uint64 Key,bool bFresh)
{
    if(Kind>=uint8(lc::BreakKindCount)||Kind==uint8(lc::BreakKind::Fixture)||Kind==uint8(lc::BreakKind::Landmark))return;
    if(PlanetOf(Key>>CanopyIdShift)!=Planet)return;
    HideInstance(Key);RemoveTrunk(Key);WantedTrunks.Remove(Key);
    if(Kind!=uint8(lc::BreakKind::Tree)||Laid.Contains(Key))return;
    if(bFresh)FallenDue.Add(Key,GetWorld()->GetTimeSeconds()+AVoyagerDestruction::DebrisLifetimeSeconds());
    else LayFallenTrunk(Key);
}
void AVoyagerVegetation::PresentScorch(int32 Planet,const FVector& Centre,double Radius,bool bFresh)
{
    const double RadiusSq=Radius*Radius;
    for(auto& Pair:Cells)
    {
        if(PlanetOf(Pair.Key)!=Planet)continue;
        auto& Cell=Pair.Value;
        if(LevelOf(Pair.Key)==CanopyLevel)
        {
            const FVector Origin=Voyager::SurfacePoint(BuiltSystem,Planet,CellDirection(Pair.Key));
            const double Span=2./double(1<<CanopyLevel),Reach=Voyager::PlanetRadius(BuiltSystem,Planet)*Span*.8+Radius;
            if(FVector::DistSquared(Centre,Origin)<=Reach*Reach)AddScorchMark(Pair.Key,Centre,Radius);
            continue;
        }
        // Only ground cells the scorch can reach are scanned instance by instance.
        {
            const FVector Origin=Voyager::SurfacePoint(BuiltSystem,Planet,CellDirection(Pair.Key));
            const double Span=2./double(1<<GroundLevel),Reach=Voyager::PlanetRadius(BuiltSystem,Planet)*Span*.75+Radius;
            if(FVector::DistSquared(Centre,Origin)>Reach*Reach)continue;
        }
        for(int32 Component=0;Component<Cell.Components.Num()&&Component<Cell.InstancePositions.Num();++Component)
        {
            auto* Mesh=Cell.Components[Component].Get();if(!Mesh)continue;
            bool bChanged=false;
            const TArray<FVector>& Positions=Cell.InstancePositions[Component];
            for(int32 Index=0;Index<Positions.Num();++Index)
            {
                if(FVector::DistSquared(Positions[Index],Centre)>RadiusSq)continue;
                FTransform Current;
                if(Mesh->GetInstanceTransform(Index,Current,false)&&Current.GetScale3D().X<.01)continue;
                Mesh->UpdateInstanceTransform(Index,HiddenInstanceTransform,false,false,true);++Cell.Hidden;bChanged=true;
                const int32 Species=NatureMeshes.IndexOfByKey(Mesh->GetStaticMesh());
                if(IsGroundCover(Species))--Cell.Grass;
                if(IsFlora(Species))--Cell.Flora;
            }
            if(bChanged){Mesh->MarkRenderStateDirty();Mesh->BuildTreeIfOutdated(true,true);}
        }
    }
}
void AVoyagerVegetation::CollectBreakables(int32 Planet,const FVector& Centre,double Reach,TArray<FVoyagerBreakTarget>& Out)
{
    if(BuiltSystem<1||Voyager::NearestPlanet(BuiltSystem,Centre)!=Planet)return;
    const auto* Breakage=AVoyagerBreakage::Find(GetWorld());
    TMap<uint64,double> Nearby;NearbyCells(BuiltSystem,Centre,CanopyLevel,Reach+1200.,Nearby);
    for(const auto& Pair:Nearby)
        for(const auto& Placement:CoarsePlacements(Pair.Key))
        {
            if(!IsKeyedBreakable(Placement.Mesh,false))continue;
            float Height=0,Radius=0;TrunkProxy(Placement,Height,Radius);
            if(FVector::DistSquared(Placement.Position,Centre)>FMath::Square(Reach+Height))continue;
            if(Breakage&&Breakage->IsBroken(BuiltSystem,Planet,uint8(BreakKindOf(Placement.Mesh)),Placement.Id))continue;
            FVoyagerBreakTarget Target;if(MakeTarget(Placement,Planet,Target))Out.Add(Target);
        }
}
bool AVoyagerVegetation::ResolveBreakableHit(const FHitResult& Hit,FVoyagerBreakTarget& Out)
{
    if(Hit.GetActor()!=this)return false;
    for(const auto& Pair:TrunkBodies)
    {
        if(Pair.Value.Get()!=Hit.GetComponent())continue;
        const FVoyagerNaturePlacement* Placement=WantedTrunks.Find(Pair.Key);
        if(!Placement)return false;
        const int32 Planet=PlanetOf(Pair.Key>>CanopyIdShift);
        return !IsBrokenPlacement(Planet,*Placement)&&MakeTarget(*Placement,Planet,Out);
    }
    return false;
}
bool AVoyagerVegetation::FindNearestBreakable(uint8 Kind,const FVector& From,double Range,FVoyagerBreakTarget& Out)
{
    if(BuiltSystem<1)return false;
    const int32 Planet=Voyager::NearestPlanet(BuiltSystem,From);
    const auto* Breakage=AVoyagerBreakage::Find(GetWorld());
    TMap<uint64,double> Nearby;NearbyCells(BuiltSystem,From,CanopyLevel,Range,Nearby);
    double Best=Range*Range;bool bFound=false;
    for(const auto& Pair:Nearby)
        for(const auto& Placement:CoarsePlacements(Pair.Key))
        {
            if(!IsKeyedBreakable(Placement.Mesh,false)||uint8(BreakKindOf(Placement.Mesh))!=Kind)continue;
            const double Distance=FVector::DistSquared(Placement.Position,From);
            if(Distance>=Best||(Breakage&&Breakage->IsBroken(BuiltSystem,Planet,Kind,Placement.Id)))continue;
            FVoyagerBreakTarget Target;if(!MakeTarget(Placement,Planet,Target))continue;
            Best=Distance;Out=Target;bFound=true;
        }
    return bFound;
}
bool AVoyagerVegetation::IsInstanceHidden(uint64 Key) const
{
    const FVoyagerVegetationCell* Cell=Cells.Find(Key>>CanopyIdShift);if(!Cell)return false;
    for(int32 Component=0;Component<Cell->Components.Num()&&Component<Cell->InstanceIds.Num();++Component)
    {
        const int32 Index=Cell->InstanceIds[Component].IndexOfByKey(Key);if(Index==INDEX_NONE)continue;
        FTransform Current;const auto* Mesh=Cell->Components[Component].Get();
        return Mesh&&Mesh->GetInstanceTransform(Index,Current,false)&&Current.GetScale3D().X<.01;
    }
    // Not drawn at all: it was already broken when the cell was built.
    return true;
}
int32 AVoyagerVegetation::CountGroundCoverWithin(const FVector& Centre,double Radius,bool bHiddenOnly) const
{
    int32 Count=0;const double RadiusSq=Radius*Radius;
    for(const auto& Pair:Cells)
    {
        if(LevelOf(Pair.Key)!=GroundLevel)continue;
        const auto& Cell=Pair.Value;
        for(int32 Component=0;Component<Cell.Components.Num()&&Component<Cell.InstancePositions.Num();++Component)
        {
            const auto* Mesh=Cell.Components[Component].Get();if(!Mesh)continue;
            for(int32 Index=0;Index<Cell.InstancePositions[Component].Num();++Index)
            {
                if(FVector::DistSquared(Cell.InstancePositions[Component][Index],Centre)>RadiusSq)continue;
                FTransform Current;const bool bInstanceHidden=Mesh->GetInstanceTransform(Index,Current,false)&&Current.GetScale3D().X<.01;
                if(!bHiddenOnly||bInstanceHidden)++Count;
            }
        }
    }
    return Count;
}
int32 AVoyagerVegetation::CountStandingInstances(const FVector& Centre,double Radius,bool bInside) const
{
    int32 Count=0;const double RadiusSq=Radius*Radius;
    for(const auto& Pair:Cells)
    {
        const auto& Cell=Pair.Value;
        for(int32 Component=0;Component<Cell.Components.Num()&&Component<Cell.InstancePositions.Num();++Component)
        {
            const auto* Mesh=Cell.Components[Component].Get();if(!Mesh)continue;
            const TArray<FVector>& Positions=Cell.InstancePositions[Component];
            for(int32 Index=0;Index<Positions.Num();++Index)
            {
                if((FVector::DistSquared(Positions[Index],Centre)<=RadiusSq)!=bInside)continue;
                FTransform Current;
                if(Mesh->GetInstanceTransform(Index,Current,false)&&Current.GetScale3D().X>=.01)++Count;
            }
        }
    }
    return Count;
}
void AVoyagerVegetation::GetCellSerials(TMap<uint64,int32>& Out) const
{
    Out.Reset();for(const auto& Pair:Cells)Out.Add(Pair.Key,Pair.Value.Serial);
}
int32 AVoyagerVegetation::HiddenInstanceCount() const{int32 Total=0;for(const auto& Pair:Cells)Total+=Pair.Value.Hidden;return Total;}
int32 AVoyagerVegetation::FallenTrunkCount() const{int32 Total=0;for(const auto& Pair:Cells)Total+=Pair.Value.Fallen.Num();return Total;}
int32 AVoyagerVegetation::ScorchMarkCount() const{int32 Total=0;for(const auto& Pair:Cells)if(Pair.Value.ScorchMarks)Total+=Pair.Value.ScorchMarks->GetInstanceCount();return Total;}

void AVoyagerVegetation::EvaluateCollision(const TArray<FVector>& Views)
{
    WantedTrunks.Reset();DesiredTrunks.Reset();CollisionCellKeys.Reset();
    TMap<uint64,double> GlobalDistance;
    const auto* Breakage=AVoyagerBreakage::Find(GetWorld());
    for(FVector View:Views)
    {
        TMap<uint64,double> Nearby;NearbyCells(BuiltSystem,View,CanopyLevel,TrunkRange,Nearby);
        TMap<uint64,double> TreeDistance;
        TMap<uint64,FVoyagerNaturePlacement> Samples;
        for(const auto& Pair:Nearby)
        {
            CollisionCellKeys.Add(Pair.Key);
            const int32 Planet=PlanetOf(Pair.Key);
            for(const auto& Placement:CoarsePlacements(Pair.Key))
            {
                if(!IsTree(Placement.Mesh)&&Placement.Mesh!=Boulder)continue;
                const double Distance=FVector::DistSquared(View,Placement.Position);
                if(Distance>TrunkRange*TrunkRange)continue;
                if(Breakage&&Breakage->IsBroken(BuiltSystem,Planet,uint8(BreakKindOf(Placement.Mesh)),Placement.Id))continue;
                TreeDistance.Add(Placement.Id,Distance);Samples.Add(Placement.Id,Placement);
            }
        }
        const TArray<uint64> Nearest=OrderedKeys(TreeDistance,MaxTreesPerView);
        for(uint64 Id:Nearest)
        {
            WantedTrunks.Add(Id,Samples.FindChecked(Id));
            const double Distance=TreeDistance.FindChecked(Id);
            if(double* Existing=GlobalDistance.Find(Id))*Existing=FMath::Min(*Existing,Distance);
            else GlobalDistance.Add(Id,Distance);
        }
    }
    DesiredTrunks=OrderedKeys(GlobalDistance,MaxTreesPerView*MaxPlayerViews);
    for(auto& Pair:TrunkBodies)
        if(IsValid(Pair.Value))
        {
            const ECollisionEnabled::Type Enabled=WantedTrunks.Contains(Pair.Key)?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision;
            if(Pair.Value->GetCollisionEnabled()!=Enabled)Pair.Value->SetCollisionEnabled(Enabled);
        }
}

void AVoyagerVegetation::BuildTrunk(uint64 Id)
{
    if(TrunkBodies.Contains(Id)||TrunkBodies.Num()>=MaxTreesPerView*MaxPlayerViews)return;
    const auto* Placement=WantedTrunks.Find(Id);if(!Placement)return;
    // Dedicated servers do not load appearance assets. Every peer uses the
    // same small physical obstacle, independent of the visual mesh's active LOD.
    float Height=0,Radius=0;TrunkProxy(*Placement,Height,Radius);
    auto* Capsule=NewObject<UCapsuleComponent>(this);
    AddInstanceComponent(Capsule);Capsule->SetupAttachment(GetRootComponent());
    Capsule->SetMobility(EComponentMobility::Static);
    Capsule->InitCapsuleSize(Radius,Height*.5f);
    Capsule->SetRelativeLocationAndRotation(Placement->Position+Placement->Rotation.GetAxisZ()*Height*.5,Placement->Rotation);
    Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);Capsule->SetCollisionObjectType(ECC_WorldStatic);
    // Pawns walk into trunks, and shots and bolts hit them: a trunk is something to break and
    // something to hide behind.
    Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);Capsule->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    Capsule->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    Capsule->SetGenerateOverlapEvents(false);Capsule->SetCanEverAffectNavigation(false);
    Capsule->CanCharacterStepUpOn=ECB_No;
    Capsule->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Unwalkable,0.f));
    Capsule->SetHiddenInGame(true);Capsule->RegisterComponent();TrunkBodies.Add(Id,Capsule);
}

void AVoyagerVegetation::InvalidateRegion(int32 System,int32 Planet,const FBox& Bounds)
{
    if(System!=BuiltSystem)return;
    if(!Bounds.IsValid||Planet==INDEX_NONE)
    {
        // A whole-record change (a restore or a system's arrival): every cache and cell is rebuilt
        // against the records by the amortised queue, and the next pass re-evaluates both sets.
        CoarseCache.Reset();ClearDistant();
        TArray<uint64> Keys;Cells.GetKeys(Keys);
        for(uint64 Key:Keys){RemoveCell(Key);++Invalidated;++RecordRebuilds;}
        LastRenderViews.Reset();LastCollisionViews.Reset();
        return;
    }
    // D-067: an edit updates the scatter where it stands. Dropping every cell the edit met made
    // trees, rocks and grass for a hundred metres around each dig or blast vanish and stream back
    // over a second or two. Now only what stood on ground the edit carved away goes, with its
    // trunk body, its felled trunk and any scorch disc the cut meets. The probes are the ones
    // GeneratePlacements tests, so a cell built later agrees with one updated here.
    const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld());if(!Store)return;
    // Every probe whose state the edit can have changed lies inside its bounds, and every
    // primitive that can contain such a probe meets them.
    const FBox Changed=Bounds.ExpandBy(2.0);
    TArray<lc::ExcavationPrimitive> Cuts;Store->GatherNearby(System,Planet,Changed,Cuts);
    if(Cuts.IsEmpty())return;
    const FVector PlanetCentre=Voyager::PlanetCenter(System,Planet);
    const double PlanetRadius=Voyager::PlanetRadius(System,Planet);
    auto Lost=[&](const FVector& Probe){return Changed.IsInsideOrOn(Probe)&&InsideAny(Cuts,Probe);};
    // A cell's placements lie within three quarters of its span of its centre; satellites and
    // felled trunks reach a few metres further.
    auto Reaches=[&](uint64 Key)
    {
        if(PlanetOf(Key)!=Planet)return false;
        const FVector Origin=Voyager::SurfacePoint(System,Planet,CellDirection(Key))-PlanetCentre;
        return Changed.ExpandBy(PlanetRadius*2.0/double(1<<LevelOf(Key))*.75+1500.0).IsInsideOrOn(Origin);
    };
    // The high-altitude silhouettes use the same root probe as their near counterparts.
    for(auto& Pair:DistantCells)
    {
        if(!Reaches(Pair.Key))continue;
        auto& Cell=Pair.Value;
        for(int32 Component=0;Component<Cell.Components.Num();++Component)
        {
            auto* Mesh=Cell.Components[Component].Get();if(!Mesh)continue;
            const auto& Positions=Cell.InstancePositions[Component];
            bool ChangedBatch=false;
            for(int32 I=0;I<Positions.Num();++I)
            {
                if(!Lost(CarveProbe(Positions[I]-PlanetCentre,WoodOak,false)))continue;
                FTransform Current;
                if(Mesh->GetInstanceTransform(I,Current,false)&&Current.GetScale3D().X<.01)continue;
                Mesh->UpdateInstanceTransform(I,HiddenInstanceTransform,false,false,true);
                --Cell.Trees;ChangedBatch=true;
            }
            if(ChangedBatch){Mesh->MarkRenderStateDirty();Mesh->BuildTreeIfOutdated(true,true);}
        }
    }
    // Obstacles: a carved placement leaves the cache with its trunk body and any pending trunk.
    TArray<uint64> Gone;
    for(auto& Pair:CoarseCache)
        if(Reaches(Pair.Key))
            Pair.Value.RemoveAll([&](const FVoyagerNaturePlacement& P)
            {
                if(!Lost(CarveProbe(P.Position-PlanetCentre,P.Mesh,false)))return false;
                Gone.Add(P.Id);return true;
            });
    for(const auto& Pair:WantedTrunks)
        if(PlanetOf(Pair.Key>>CanopyIdShift)==Planet&&Lost(CarveProbe(Pair.Value.Position-PlanetCentre,Pair.Value.Mesh,false)))Gone.AddUnique(Pair.Key);
    for(const uint64 Id:Gone){RemoveTrunk(Id);WantedTrunks.Remove(Id);DesiredTrunks.Remove(Id);FallenDue.Remove(Id);}
    for(auto& Pair:Cells)
    {
        if(!Reaches(Pair.Key))continue;
        FVoyagerVegetationCell& Cell=Pair.Value;++Invalidated;
        const bool bGround=LevelOf(Pair.Key)==GroundLevel;
        for(int32 Component=0;Component<Cell.Components.Num()&&Component<Cell.InstancePositions.Num()&&Component<Cell.InstanceIds.Num();++Component)
        {
            auto* Mesh=Cell.Components[Component].Get();if(!Mesh)continue;
            const int32 Species=NatureMeshes.IndexOfByKey(Mesh->GetStaticMesh());
            const TArray<FVector>& Positions=Cell.InstancePositions[Component];
            const TArray<uint64>& Ids=Cell.InstanceIds[Component];
            bool bChanged=false;
            for(int32 Index=0;Index<Positions.Num();++Index)
            {
                // Ground-cell ids keep two low bits for satellite tufts (GeneratePlacements).
                const bool bSatellite=bGround&&Ids.IsValidIndex(Index)&&(Ids[Index]&3)!=0;
                if(!Lost(CarveProbe(Positions[Index]-PlanetCentre,Species,bSatellite)))continue;
                FTransform Current;
                if(Mesh->GetInstanceTransform(Index,Current,false)&&Current.GetScale3D().X<.01)continue;
                Mesh->UpdateInstanceTransform(Index,HiddenInstanceTransform,false,false,true);
                ++Cell.Hidden;++CarvedHidden;bChanged=true;
                if(IsTree(Species))--Cell.Trees;
                else if(IsGroundCover(Species))--Cell.Grass;
                if(IsFlora(Species))--Cell.Flora;
            }
            if(bChanged){Mesh->MarkRenderStateDirty();Mesh->BuildTreeIfOutdated(true,true);}
        }
        for(int32 Species=0;Species<Cell.FallenTrunks.Num();++Species)
        {
            auto* Trunks=Cell.FallenTrunks[Species].Get();if(!Trunks)continue;
            bool bChanged=false;
            for(int32 Index=0;Index<Trunks->GetInstanceCount();++Index)
            {
                FTransform World;
                if(!Trunks->GetInstanceTransform(Index,World,true)||World.GetScale3D().X<.01)continue;
                if(!Lost(FallenTrunkProbe(World,Species,PlanetCentre)))continue;
                Trunks->UpdateInstanceTransform(Index,HiddenInstanceTransform,false,false,true);++CarvedHidden;bChanged=true;
            }
            if(bChanged){Trunks->MarkRenderStateDirty();Trunks->BuildTreeIfOutdated(true,true);}
        }
    }
    // Scorch discs are few and a large one can meet a cut from a cell the test above skips.
    for(auto& Pair:Cells)
    {
        UInstancedStaticMeshComponent* Marks=Pair.Value.ScorchMarks.Get();
        if(PlanetOf(Pair.Key)!=Planet||!IsValid(Marks))continue;
        for(int32 Index=Marks->GetInstanceCount()-1;Index>=0;--Index)
        {
            FTransform World;if(!Marks->GetInstanceTransform(Index,World,true))continue;
            const FVector Relative=World.GetLocation()-PlanetCentre;const double Radius=World.GetScale3D().X*50.;
            if(Changed.ExpandBy(Radius+10.).IsInsideOrOn(Relative)&&ScorchMeetsCut(Relative,Radius,Cuts))Marks->RemoveInstance(Index);
        }
    }
}
void AVoyagerVegetation::RemoveCell(uint64 Key)
{
    if(auto* Cell=Cells.Find(Key))
    {
        for(UHierarchicalInstancedStaticMeshComponent* Component:Cell->Components)
            if(IsValid(Component)){RemoveInstanceComponent(Component);Component->DestroyComponent();}
        for(UHierarchicalInstancedStaticMeshComponent* Component:Cell->FallenTrunks)
            if(IsValid(Component)){RemoveInstanceComponent(Component);Component->DestroyComponent();}
        if(IsValid(Cell->ScorchMarks)){RemoveInstanceComponent(Cell->ScorchMarks);Cell->ScorchMarks->DestroyComponent();}
        // A laid trunk leaves with its cell and is laid again when the cell returns.
        for(const uint64 Id:Cell->Fallen)Laid.Remove(Id);
    }
    Cells.Remove(Key);
}
void AVoyagerVegetation::RemoveTrunk(uint64 Id)
{
    if(auto* Found=TrunkBodies.Find(Id))if(IsValid(Found->Get()))
    {RemoveInstanceComponent(Found->Get());(*Found)->DestroyComponent();}
    TrunkBodies.Remove(Id);
}
void AVoyagerVegetation::ClearAll()
{
    ClearDistant();
    TArray<uint64> Keys;Cells.GetKeys(Keys);for(uint64 K:Keys)RemoveCell(K);
    TrunkBodies.GetKeys(Keys);for(uint64 K:Keys)RemoveTrunk(K);
    MaterialVariants.Reset(); // Colours are keyed by the current system's planet seeds.
    CoarseCache.Reset();WantedTrunks.Reset();DesiredCells.Reset();DesiredTrunks.Reset();WantedCellKeys.Reset();CollisionCellKeys.Reset();
    FallenDue.Reset();Laid.Reset();
    LastRenderViews.Reset();LastCollisionViews.Reset();
}
void AVoyagerVegetation::PruneCache()
{
    TSet<uint64> Keep=CollisionCellKeys;
    for(uint64 Key:DesiredCells)if(LevelOf(Key)==CanopyLevel)Keep.Add(Key);
    TArray<uint64> Keys;CoarseCache.GetKeys(Keys);
    for(uint64 K:Keys)if(!Keep.Contains(K))CoarseCache.Remove(K);
}

void AVoyagerVegetation::Tick(float DeltaSeconds)
{
    static const bool Measure=FParse::Param(FCommandLine::Get(),TEXT("VoyagerWildAudit"));
    static const bool FlightAudit=FParse::Param(FCommandLine::Get(),TEXT("WildForestFlight"));
    const double Begin=Measure?FPlatformTime::Seconds():0.;
    Super::Tick(DeltaSeconds);
    ViewCountdown-=DeltaSeconds;
    if(ViewCountdown<=0.f)
    {
        Evaluate(false);
        ViewCountdown=FMath::Max(0.f,ViewCountdown+ViewUpdateSeconds);
    }
    const double FarStart=Measure?FPlatformTime::Seconds():0.;
    StreamDistant();
    const double FarEnd=Measure?FPlatformTime::Seconds():0.;
    // Retirement is amortized too: a continuous climb out of the atmosphere
    // must not destroy hundreds of HISM components in one frame. Visibility and
    // collision were already disabled when the desired set changed. Re-check
    // that set here, because a cell can become wanted again before retirement.
    TArray<uint64,TInlineAllocator<160>> Retiring;Cells.GetKeys(Retiring);
    int32 Removed=0;
    for(uint64 Key:Retiring)if(!WantedCellKeys.Contains(Key))
    {RemoveCell(Key);if(++Removed>=2)break;}
    TrunkBodies.GetKeys(Retiring);Removed=0;
    for(uint64 Id:Retiring)if(!WantedTrunks.Contains(Id))
    {RemoveTrunk(Id);if(++Removed>=6)break;}
    // A low pass can cross more than sixteen grass and canopy cells per
    // second. Service a single cell per batch, nearest first, without
    // reducing the density, mesh detail or radii.
    for(uint64 Key:DesiredCells)if(!Cells.Contains(Key))
    {BuildCell(Key);break;}
    int32 Created=0;
    for(uint64 Id:DesiredTrunks)if(!TrunkBodies.Contains(Id))
    {BuildTrunk(Id);if(++Created>=3)break;}
    if(!FallenDue.IsEmpty())
    {
        const double Now=GetWorld()->GetTimeSeconds();
        TArray<uint64> Due;for(const auto& Pair:FallenDue)if(Pair.Value<=Now)Due.Add(Pair.Key);
        for(const uint64 Id:Due){FallenDue.Remove(Id);LayFallenTrunk(Id);}
    }
    if(Measure&&(!FlightAudit||FPlatformTime::Seconds()-Begin>.001))
    {
        const double TotalMs=(FPlatformTime::Seconds()-Begin)*1000.;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER FOREST CPU tick_ms=%.4f distant_ms=%.4f local_cells=%d flight_cells=%d jobs=%d"),
            TotalMs,(FarEnd-FarStart)*1000.,Cells.Num(),DistantCells.Num(),DistantJobs.Num());
    }
}
void AVoyagerVegetation::EndPlay(const EEndPlayReason::Type Reason)
{ClearAll();Super::EndPlay(Reason);}
int32 AVoyagerVegetation::ActiveInstanceCount() const
{int32 Total=0;for(const auto& Pair:Cells)Total+=Pair.Value.Instances;return Total;}
int32 AVoyagerVegetation::ActiveTreeCount() const
{int32 Total=0;for(const auto& Pair:Cells)Total+=Pair.Value.Trees;return Total;}
int32 AVoyagerVegetation::ActiveGrassCount() const
{int32 Total=0;for(const auto& Pair:Cells)Total+=Pair.Value.Grass;return Total;}
int32 AVoyagerVegetation::ActiveFloraCount() const
{int32 Total=0;for(const auto& Pair:Cells)if(Pair.Value.bVisible)Total+=Pair.Value.Flora;return Total;}
