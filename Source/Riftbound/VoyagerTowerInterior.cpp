#include "VoyagerTowerInterior.h"
#include "VoyagerTowerPlan.h"
#include "VoyagerUrbanLayout.h"
#include "VoyagerMetropolis.h"
#include "VoyagerEcumenopolis.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
    enum EInteriorMesh : int32 { MeshStructure=0, MeshGlass, MeshFixture, MeshCount };
    /** The clear opening a player walks through, at the street door and at every room. */
    constexpr double EntranceWidthCm=420.0;
    constexpr double SlabCm=20.0;
    constexpr double GlassInsetCm=14.0;

    /** The fine cell and block a world position stands on. */
    bool BlockAt(int32 System,const FVector& World,uint64& OutCell,int32& OutBlock)
    {
        const FVector Up=Voyager::SurfaceNormal(System,Voyager::HomePlanet,World);
        int32 Face=0;double U=0,V=0;VoyagerUrban::Address(Up,Face,U,V);
        const int32 Count=1<<VoyagerUrban::FineLevel;
        const double FX=(U+1)*.5*Count,FY=(V+1)*.5*Count;
        const int32 CX=FMath::Clamp(FMath::FloorToInt(FX),0,Count-1),CY=FMath::Clamp(FMath::FloorToInt(FY),0,Count-1);
        OutCell=VoyagerUrban::Key(Face,VoyagerUrban::FineLevel,CX,CY);
        const int32 BX=FMath::Clamp(FMath::FloorToInt((FX-CX)*VoyagerUrban::Blocks),0,VoyagerUrban::Blocks-1);
        const int32 BY=FMath::Clamp(FMath::FloorToInt((FY-CY)*VoyagerUrban::Blocks),0,VoyagerUrban::Blocks-1);
        OutBlock=BY*VoyagerUrban::Blocks+BX;
        return true;
    }
    /** The canonical cell and block of the neighbour (DX,DY) blocks away, reprojected so a
     * cube edge or a face change resolves to one address, exactly as the streamer does. */
    bool NeighbourBlock(int32 System,const FVector& World,int32 DX,int32 DY,uint64& OutCell,int32& OutBlock,FVector& OutUp)
    {
        const FVector Up=Voyager::SurfaceNormal(System,Voyager::HomePlanet,World);
        int32 Face=0;double U=0,V=0;VoyagerUrban::Address(Up,Face,U,V);
        const int32 Count=1<<VoyagerUrban::FineLevel;
        const double FX=(U+1)*.5*Count,FY=(V+1)*.5*Count;
        const int32 CX=FMath::FloorToInt(FX),CY=FMath::FloorToInt(FY);
        const int32 BX=FMath::FloorToInt((FX-CX)*VoyagerUrban::Blocks),BY=FMath::FloorToInt((FY-CY)*VoyagerUrban::Blocks);
        const double Step=2.0/(double(Count)*VoyagerUrban::Blocks);
        const double NU=-1.0+(CX+(BX+DX+.5)/double(VoyagerUrban::Blocks))*2.0/Count;
        const double NV=-1.0+(CY+(BY+DY+.5)/double(VoyagerUrban::Blocks))*2.0/Count;
        (void)Step;
        const FVector Direction=VoyagerUrban::Direction(Face,NU,NV);
        if(Direction.IsNearlyZero())return false;
        int32 NFace=0;double A=0,B=0;VoyagerUrban::Address(Direction,NFace,A,B);
        const double AX=(A+1)*.5*Count,AY=(B+1)*.5*Count;
        const int32 NCX=FMath::Clamp(FMath::FloorToInt(AX),0,Count-1),NCY=FMath::Clamp(FMath::FloorToInt(AY),0,Count-1);
        OutCell=VoyagerUrban::Key(NFace,VoyagerUrban::FineLevel,NCX,NCY);
        const int32 NBX=FMath::Clamp(FMath::FloorToInt((AX-NCX)*VoyagerUrban::Blocks),0,VoyagerUrban::Blocks-1);
        const int32 NBY=FMath::Clamp(FMath::FloorToInt((AY-NCY)*VoyagerUrban::Blocks),0,VoyagerUrban::Blocks-1);
        OutBlock=NBY*VoyagerUrban::Blocks+NBX;
        OutUp=VoyagerUrban::CellDirection(OutCell,(NBX+.5)/double(VoyagerUrban::Blocks),(NBY+.5)/double(VoyagerUrban::Blocks));
        return true;
    }
    double BlockSpanCm(int32 System)
    {
        return Voyager::PlanetRadius(System,Voyager::HomePlanet)*2.0/double(1<<VoyagerUrban::FineLevel)/VoyagerUrban::Blocks;
    }
    uint32 TowerSeed(uint64 Cell,int32 Block)
    {
        return VoyagerUrban::BuildingSeed(Cell,Block%VoyagerUrban::Blocks,Block/VoyagerUrban::Blocks);
    }
}

AVoyagerTowerInterior::AVoyagerTowerInterior()
{
    PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.25f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("TowerRoot")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
}
AVoyagerTowerInterior* AVoyagerTowerInterior::Find(const UWorld* World)
{if(World)for(TActorIterator<AVoyagerTowerInterior> It(World);It;++It)return *It;return nullptr;}
int32 AVoyagerTowerInterior::InstanceCount() const
{int32 N=0;for(const auto& T:Towers)for(UInstancedStaticMeshComponent* M:T.Meshes)if(M)N+=M->GetInstanceCount();return N;}
int32 AVoyagerTowerInterior::BuiltStoreyCount() const
{int32 N=0;for(const auto& T:Towers)N+=T.StoreyCount;return N;}

void AVoyagerTowerInterior::Release(int32 Index)
{
    if(!Towers.IsValidIndex(Index))return;
    FVoyagerPromotedTower& Tower=Towers[Index];
    // The massing comes back before the interior goes, so there is never a frame with a
    // hole in the skyline where a tower used to be.
    if(auto* Skyline=AVoyagerEcumenopolis::Find(GetWorld()))Skyline->SetBlockHidden(Tower.Cell,Tower.Block,false);
    for(UInstancedStaticMeshComponent* Mesh:Tower.Meshes)if(Mesh){RemoveInstanceComponent(Mesh);Mesh->DestroyComponent();}
    Towers.RemoveAt(Index);
}
void AVoyagerTowerInterior::EndPlay(const EEndPlayReason::Type Reason)
{for(int32 I=Towers.Num()-1;I>=0;--I)Release(I);Super::EndPlay(Reason);}

void AVoyagerTowerInterior::Build(FVoyagerPromotedTower& Tower)
{
    using namespace VoyagerTower;
    for(UInstancedStaticMeshComponent* Mesh:Tower.Meshes)if(Mesh){RemoveInstanceComponent(Mesh);Mesh->DestroyComponent();}
    Tower.Meshes.Reset();

    static const FLinearColor Tints[MeshCount]={
        FLinearColor(.47f,.48f,.47f),FLinearColor(.13f,.22f,.24f),FLinearColor(.10f,.11f,.12f)};
    for(int32 I=0;I<MeshCount;++I)
    {
        auto* Mesh=NewObject<UInstancedStaticMeshComponent>(this);AddInstanceComponent(Mesh);
        Mesh->SetupAttachment(GetRootComponent());Mesh->SetRelativeLocation(Tower.Origin);
        Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
        UMaterialInterface* Base=LoadObject<UMaterialInterface>(nullptr,I==MeshGlass
            ?TEXT("/Game/Materials/M_VoyagerGlass.M_VoyagerGlass")
            :TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior"));
        if(Base&&I!=MeshGlass)
        {
            auto* Material=UMaterialInstanceDynamic::Create(Base,this);
            Material->SetVectorParameterValue(TEXT("Tint"),Tints[I]);
            Material->SetScalarParameterValue(TEXT("SurfaceType"),I==MeshFixture?2.f:0.f);
            Material->SetScalarParameterValue(TEXT("BumpStrength"),.10f);
            Mesh->SetMaterial(0,Material);
        }
        else if(Base)Mesh->SetMaterial(0,Base);
        else Mesh->SetMaterial(0,RiftVisual::Material(this,Tints[I]));
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));Mesh->SetCollisionObjectType(ECC_WorldStatic);
        // Glass is walked into, not through, so it collides like everything else.
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Mesh->SetGenerateOverlapEvents(false);Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(I!=MeshGlass);Mesh->SetCullDistances(0,60000);
        Tower.Meshes.Add(Mesh);
    }

    const FTowerPlan Plan=PlanFor(TowerSeed(Tower.Cell,Tower.Block),BlockSpanCm(BuiltSystem)*.5,SkylineHeightCm);
    Tower.Storeys=Plan.Storeys;
    const FQuat Q=Voyager::TangentRotation(Tower.Up).Quaternion();
    const FVector Base=Voyager::SurfacePoint(BuiltSystem,Voyager::HomePlanet,Tower.Up);
    auto Box=[&](int32 Which,FVector Local,FVector Size,double Yaw)
    {
        if(Size.X<=1||Size.Y<=1||Size.Z<=1)return;
        const FQuat Rotation=Yaw==0.0?Q:Q*FQuat(FVector::UpVector,Yaw);
        Tower.Meshes[Which]->AddInstance(FTransform(Rotation,Base+Q.RotateVector(Local)-Tower.Origin,Size/100.));
    };
    /** A wall with a clear opening in the middle of it, as two segments. */
    auto Opening=[&](int32 Which,FVector Local,FVector Size,double Yaw,bool bAlongX,double GapCm)
    {
        const double Run=bAlongX?Size.X:Size.Y;
        if(Run<=GapCm+40){Box(Which,Local,Size,Yaw);return;}
        const double Leaf=(Run-GapCm)*.5,Offset=(GapCm+Leaf)*.5;
        for(int32 Side:{-1,1})
        {
            FVector Part=Local,Extent=Size;
            (bAlongX?Part.X:Part.Y)+=Side*Offset;
            (bAlongX?Extent.X:Extent.Y)=Leaf;
            Box(Which,Part,Extent,Yaw);
        }
    };

    const int32 Last=FMath::Min(Tower.FirstStorey+Tower.StoreyCount,Plan.Storeys);

    // The exterior massing for this block is about to be hidden, so whatever the storey
    // window does not build has to be stood back up as solid fabric. Without this a
    // promoted tower is a floating slice with sky above and below it. One box per segment
    // range outside the window, using that segment's own plate, so the caps meet the built
    // storeys exactly and the silhouette is the one the player saw from the street.
    auto Cap=[&](int32 FromStorey,int32 ToStorey)
    {
        if(FromStorey>=ToStorey)return;
        for(int32 I=0;I<Plan.SegmentCount;++I)
        {
            const FSegment& Seg=Plan.Segments[I];
            const int32 Low=FMath::Max(FromStorey,Seg.FirstStorey);
            const int32 High=FMath::Min(ToStorey,Seg.FirstStorey+Seg.Storeys);
            if(Low>=High)continue;
            const double Z0=FloorHeightCm(Plan,Low),Z1=FloorHeightCm(Plan,High);
            Box(MeshStructure,FVector(0,0,(Z0+Z1)*.5),FVector(Seg.HalfWidthCm*2,Seg.HalfDepthCm*2,Z1-Z0),Seg.YawRadians);
        }
    };
    Cap(0,Tower.FirstStorey);
    Cap(Last,Plan.Storeys);
    // The crown is never enterable, so it is always fabric.
    if(Plan.CrownHeightCm>0)
    {
        const FSegment& Top=Plan.Segments[Plan.SegmentCount-1];
        const double Roof=BuiltHeightCm(Plan);
        Box(MeshStructure,FVector(0,0,Roof+Plan.CrownHeightCm*.5),
            FVector(Top.HalfWidthCm*.9,Top.HalfDepthCm*.9,Plan.CrownHeightCm),Top.YawRadians);
    }

    for(int32 Storey=Tower.FirstStorey;Storey<Last;++Storey)
    {
        double HalfW=0,HalfD=0,Yaw=0;PlateAt(Plan,Storey,HalfW,HalfD,Yaw);
        const double Z=FloorHeightCm(Plan,Storey),Height=StoreyHeightCm(Plan,Storey);
        const double Middle=Z+Height*.5;
        const FCore Core=CoreAt(Plan,Storey);
        double CorridorW=0,CorridorD=0;CorridorAt(Plan,Storey,CorridorW,CorridorD);

        // Floor slab.
        Box(MeshStructure,FVector(0,0,Z-SlabCm*.5),FVector(HalfW*2,HalfD*2,SlabCm),Yaw);
        // Perimeter: a solid band top and bottom with a glazed strip between, and the
        // street door punched through the entrance face on the ground storey.
        for(int32 Axis=0;Axis<2;++Axis)for(int32 Side:{-1,1})
        {
            const bool bAcross=Axis==0;
            const int32 FaceIndex=Axis*2+(Side>0?1:0);
            const double Along=bAcross?HalfD*2:HalfW*2;
            const FVector Wall=bAcross?FVector(Side*HalfW,0,0):FVector(0,Side*HalfD,0);
            const FVector Thick=bAcross?FVector(VoyagerTower::WallCm,Along,0):FVector(Along,VoyagerTower::WallCm,0);
            const bool bDoor=Storey==0&&FaceIndex==Plan.EntranceSide;
            const bool bGlazed=Glazed(ProgrammeAt(Plan,Storey));
            if(bDoor)
            {
                Opening(MeshStructure,Wall+FVector(0,0,Z+Height*.5),FVector(Thick.X,Thick.Y,Height),Yaw,!bAcross,EntranceWidthCm);
                Box(MeshStructure,Wall+FVector(0,0,Z+Height-40),FVector(Thick.X,Thick.Y,80),Yaw);
            }
            else Box(MeshStructure,Wall+FVector(0,0,Middle),FVector(Thick.X,Thick.Y,Height),Yaw);
            if(bGlazed&&!bDoor)
            {
                const FVector Pane=bAcross?FVector(Side*(HalfW-GlassInsetCm),0,Z+Height*.58)
                    :FVector(0,Side*(HalfD-GlassInsetCm),Z+Height*.58);
                Box(MeshGlass,Pane,bAcross?FVector(8,Along-70,Height*.46):FVector(Along-70,8,Height*.46),Yaw);
            }
        }
        // The core, with a doorway onto the corridor on its -Y face.
        for(int32 Axis=0;Axis<2;++Axis)for(int32 Side:{-1,1})
        {
            const bool bAcross=Axis==0;
            const FVector Wall=bAcross?FVector(Side*Core.HalfWidthCm,0,Middle):FVector(0,Side*Core.HalfDepthCm,Middle);
            const FVector Size=bAcross?FVector(VoyagerTower::WallCm,Core.HalfDepthCm*2,Height)
                :FVector(Core.HalfWidthCm*2,VoyagerTower::WallCm,Height);
            if(!bAcross&&Side<0)Opening(MeshFixture,Wall,Size,Yaw,true,EntranceWidthCm*.8);
            else Box(MeshFixture,Wall,Size,Yaw);
        }
        // One stair flight and its landing, inside the core, reaching the storey above.
        if(Storey+1<Plan.Storeys)
        {
            const double Run=Core.StairHalfDepthCm*1.7;
            const FVector Low=FVector(Core.StairHalfWidthCm*.4,-Run*.5,Z);
            const FVector High=FVector(Core.StairHalfWidthCm*.4,Run*.5,Z+Height);
            const FVector Delta=High-Low;
            const FQuat Ramp=FRotationMatrix::MakeFromXZ(Q.RotateVector(Delta).GetSafeNormal(),Q.GetAxisZ()).ToQuat();
            const FVector Mid=Base+Q.RotateVector((Low+High)*.5);
            Tower.Meshes[MeshFixture]->AddInstance(FTransform(Ramp,Mid-Tower.Origin,
                FVector(Delta.Size()+20,Core.StairHalfWidthCm*1.3,18)/100.));
            Box(MeshFixture,FVector(-Core.StairHalfWidthCm*.6,Run*.5,Z+Height-9),
                FVector(Core.StairHalfWidthCm*1.1,Core.StairHalfDepthCm*.5,18),Yaw);
        }
        // Rooms: a partition between neighbours and a corridor wall with a doorway.
        FRoom Rooms[MaxRoomsPerStorey];
        const int32 Count=StoreyLayout(Plan,Storey,Rooms,MaxRoomsPerStorey);
        for(int32 Index=0;Index<Count;++Index)
        {
            const FRoom& Room=Rooms[Index];
            const double Sign=Room.CentreYCm>0?1.0:-1.0;
            // The wall onto the corridor, with this room's door in it.
            Opening(MeshStructure,FVector(Room.CentreXCm,Sign*CorridorD,Middle),
                FVector(Room.HalfWidthCm*2+VoyagerTower::WallCm,VoyagerTower::WallCm,Height),Yaw,true,VoyagerTower::DoorWidthCm);
            // The partition on its outward side; the last room in a row meets the facade.
            Box(MeshStructure,FVector(Room.CentreXCm+Room.HalfWidthCm+VoyagerTower::WallCm*.5,Room.CentreYCm,Middle),
                FVector(VoyagerTower::WallCm,Room.HalfDepthCm*2,Height),Yaw);
        }
    }
    for(UInstancedStaticMeshComponent* Mesh:Tower.Meshes)Mesh->RegisterComponent();
    if(auto* Skyline=AVoyagerEcumenopolis::Find(GetWorld()))Skyline->SetBlockHidden(Tower.Cell,Tower.Block,true);
}

void AVoyagerTowerInterior::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(BuiltSystem!=State->SystemSeed){for(int32 I=Towers.Num()-1;I>=0;--I)Release(I);BuiltSystem=State->SystemSeed;}
    if(BuiltSystem!=Voyager::HomeSystem)return;
    auto* Skyline=AVoyagerEcumenopolis::Find(GetWorld());if(!Skyline)return;

    // Candidates: the block each player stands on and its immediate neighbours.
    struct FCandidate { uint64 Cell; int32 Block; FVector Up; double Distance; int32 Storey; };
    TArray<FCandidate,TInlineAllocator<32>> Candidates;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        APawn* Pawn=It->Get()?It->Get()->GetPawn():nullptr;if(!Pawn)continue;
        const FVector At=Pawn->GetActorLocation();
        if(Voyager::NearestPlanet(BuiltSystem,At)!=Voyager::HomePlanet)continue;
        if(Voyager::SurfaceAltitude(BuiltSystem,Voyager::HomePlanet,At)>VoyagerTower::SkylineHeightCm*1.3)continue;
        for(int32 DY=-1;DY<=1;++DY)for(int32 DX=-1;DX<=1;++DX)
        {
            uint64 Cell=0;int32 Block=INDEX_NONE;FVector Up=FVector::UpVector;
            if(!NeighbourBlock(BuiltSystem,At,DX,DY,Cell,Block,Up))continue;
            if(VoyagerMetropolis::Reserved(Up,BlockSpanCm(BuiltSystem)*.8)||AVoyagerSettlement::IsWithinSite(BuiltSystem,Voyager::HomePlanet,Up,18000))continue;
            const FVector Ground=Voyager::SurfacePoint(BuiltSystem,Voyager::HomePlanet,Up);
            const double Rise=FVector::DotProduct(At-Ground,Up);
            const double Distance=(At-Ground-Up*Rise).Size();
            if(Distance>DemoteRangeCm)continue;
            const auto Plan=VoyagerTower::PlanFor(TowerSeed(Cell,Block),BlockSpanCm(BuiltSystem)*.5,VoyagerTower::SkylineHeightCm);
            const int32 Storey=VoyagerTower::StoreyAtHeight(Plan,Rise);
            bool bSeen=false;
            for(FCandidate& Existing:Candidates)
                if(Existing.Cell==Cell&&Existing.Block==Block)
                {bSeen=true;Existing.Distance=FMath::Min(Existing.Distance,Distance);break;}
            if(!bSeen&&Candidates.Num()<32)Candidates.Add({Cell,Block,Up,Distance,Storey});
        }
    }
    Candidates.Sort([](const FCandidate& A,const FCandidate& B){return A.Distance<B.Distance;});

    // Demote anything that fell out of range, or whose cell stopped streaming.
    for(int32 I=Towers.Num()-1;I>=0;--I)
    {
        const FVoyagerPromotedTower& Tower=Towers[I];
        bool bKeep=Skyline->IsCellBuilt(Tower.Cell);
        if(bKeep)
        {
            bKeep=false;
            for(const FCandidate& Candidate:Candidates)
                if(Candidate.Cell==Tower.Cell&&Candidate.Block==Tower.Block){bKeep=true;break;}
        }
        if(!bKeep)Release(I);
    }
    // Promote the nearest, one a tick, so a street corner never costs a frame.
    for(const FCandidate& Candidate:Candidates)
    {
        if(Towers.Num()>=MaxPromoted)break;
        if(Candidate.Distance>PromoteRangeCm)break;
        if(!Skyline->IsCellBuilt(Candidate.Cell))continue;
        bool bStanding=false;
        for(const FVoyagerPromotedTower& Tower:Towers)
            if(Tower.Cell==Candidate.Cell&&Tower.Block==Candidate.Block){bStanding=true;break;}
        if(bStanding)continue;
        FVoyagerPromotedTower Tower;
        Tower.Cell=Candidate.Cell;Tower.Block=Candidate.Block;Tower.Up=Candidate.Up;
        Tower.Origin=Voyager::SurfacePoint(BuiltSystem,Voyager::HomePlanet,Candidate.Up);
        Tower.FirstStorey=FMath::Max(0,Candidate.Storey-WindowSlack);
        Tower.StoreyCount=StoreyWindow;
        Build(Towers.Add_GetRef(MoveTemp(Tower)));
        break;
    }
    // Slide a standing tower's window as the player climbs, and only when it has drifted.
    for(FVoyagerPromotedTower& Tower:Towers)
    {
        int32 Storey=0;bool bFound=false;
        for(const FCandidate& Candidate:Candidates)
            if(Candidate.Cell==Tower.Cell&&Candidate.Block==Tower.Block){Storey=Candidate.Storey;bFound=true;break;}
        if(!bFound)continue;
        const int32 Wanted=FMath::Clamp(Storey-WindowSlack,0,FMath::Max(0,Tower.Storeys-1));
        if(FMath::Abs(Wanted-Tower.FirstStorey)<WindowSlack)continue;
        Tower.FirstStorey=Wanted;Build(Tower);
        break;
    }
}
