#include "VoyagerEcumenopolis.h"
#include "VoyagerUrbanLayout.h"
#include "VoyagerMetropolis.h"
#include "VoyagerTowerPlan.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

AVoyagerEcumenopolis::AVoyagerEcumenopolis()
{
    PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.15f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("UrbanRoot")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
}
void AVoyagerEcumenopolis::Remove(uint64 K)
{
    if(auto* Cell=Cells.Find(K))for(UInstancedStaticMeshComponent* Mesh:Cell->Meshes)if(Mesh){RemoveInstanceComponent(Mesh);Mesh->DestroyComponent();}
    Cells.Remove(K);
}
void AVoyagerEcumenopolis::EndPlay(const EEndPlayReason::Type Reason)
{TArray<uint64> Keys;Cells.GetKeys(Keys);for(uint64 K:Keys)Remove(K);Super::EndPlay(Reason);}
AVoyagerEcumenopolis* AVoyagerEcumenopolis::Find(const UWorld* World)
{if(World)for(TActorIterator<AVoyagerEcumenopolis> It(World);It;++It)return *It;return nullptr;}
void AVoyagerEcumenopolis::GetBuiltCells(TArray<uint64>& Out) const
{Out.Reset();Cells.GetKeys(Out);}
bool AVoyagerEcumenopolis::SetBlockHidden(uint64 CellKey,int32 Block,bool bHideBlock)
{
    FVoyagerUrbanCell* Cell=Cells.Find(CellKey);
    if(!Cell||Block<0||Block>=BlocksPerCell||Cell->BlockFirstPart.Num()!=BlocksPerCell+1)return false;
    if(Cell->BlockHidden.IsValidIndex(Block)&&(Cell->BlockHidden[Block]!=0)==bHideBlock)return true;
    for(int32 I=Cell->BlockFirstPart[Block];I<Cell->BlockFirstPart[Block+1];++I)
    {
        const FVoyagerUrbanPart& Part=Cell->Parts[I];
        if(!Cell->Meshes.IsValidIndex(Part.Mesh))continue;
        UInstancedStaticMeshComponent* Mesh=Cell->Meshes[Part.Mesh];
        if(!Mesh||!Mesh->IsValidInstance(Part.Instance))continue;
        FTransform Transform;
        if(!Mesh->GetInstanceTransform(Part.Instance,Transform,false))continue;
        // Shrink rather than remove: instance indices stay stable, which is what every
        // record that points at one depends on.
        Transform.SetScale3D(bHideBlock?FVector(1.e-4):FVector(Part.OriginalScale));
        Mesh->UpdateInstanceTransform(Part.Instance,Transform,false,false,true);
    }
    for(UInstancedStaticMeshComponent* Mesh:Cell->Meshes)if(Mesh)Mesh->MarkRenderStateDirty();
    if(Cell->BlockHidden.IsValidIndex(Block))Cell->BlockHidden[Block]=bHideBlock?1:0;
    return true;
}
int32 AVoyagerEcumenopolis::InstanceCount() const
{int32 N=0;for(const auto& C:Cells)for(UInstancedStaticMeshComponent* M:C.Value.Meshes)if(M)N+=M->GetInstanceCount();return N;}
void AVoyagerEcumenopolis::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);const auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(BuiltSystem!=State->SystemSeed){TArray<uint64> Keys;Cells.GetKeys(Keys);for(uint64 K:Keys)Remove(K);BuiltSystem=State->SystemSeed;}
    if(BuiltSystem!=Voyager::HomeSystem)return;
    TMap<uint64,double> Fine,Coarse;TArray<FVector> Views;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
        if(auto* PC=It->Get())if(APawn* Pawn=PC->GetPawn())if(Views.Num()<4&&Voyager::NearestPlanet(BuiltSystem,Pawn->GetActorLocation())==Voyager::HomePlanet)Views.Add(Pawn->GetActorLocation());
    for(FVector View:Views)
    {
        const double Altitude=Voyager::SurfaceAltitude(BuiltSystem,0,View);if(Altitude>3000000)continue;
        const FVector Up=Voyager::SurfaceNormal(BuiltSystem,0,View);
        for(int32 Level:{VoyagerUrban::FineLevel,VoyagerUrban::CoarseLevel})
        {
            if(Level==VoyagerUrban::FineLevel&&Altitude>180000)continue;
            int32 Face;double U,V;VoyagerUrban::Address(Up,Face,U,V);
            const int32 Count=1<<Level,CX=FMath::FloorToInt((U+1)*.5f*Count),CY=FMath::FloorToInt((V+1)*.5f*Count);
            auto& Candidates=Level==VoyagerUrban::FineLevel?Fine:Coarse;
            for(int32 Y=-2;Y<=2;++Y)for(int32 X=-2;X<=2;++X)
            {
                // Reproject over the cube edge, retaining one canonical address.
                const FVector D=VoyagerUrban::Direction(Face,-1+(CX+X+.5f)*2.0f/Count,-1+(CY+Y+.5f)*2.0f/Count);
                int32 F;double A,B;VoyagerUrban::Address(D,F,A,B);
                const uint64 K=VoyagerUrban::Key(F,Level,FMath::Clamp(FMath::FloorToInt((A+1)*.5f*Count),0,Count-1),FMath::Clamp(FMath::FloorToInt((B+1)*.5f*Count),0,Count-1));
                const double Distance=FVector::DistSquared(View,Voyager::SurfacePoint(BuiltSystem,0,VoyagerUrban::CellDirection(K)));
                if(auto* Existing=Candidates.Find(K))*Existing=FMath::Min(*Existing,Distance);else Candidates.Add(K,Distance);
            }
        }
    }
    TArray<uint64> Wanted;
    auto Append=[&](const TMap<uint64,double>& Candidates,int32 Limit)
    {TArray<uint64> Order;Candidates.GetKeys(Order);Order.Sort([&](uint64 A,uint64 B){return Candidates[A]==Candidates[B]?A<B:Candidates[A]<Candidates[B];});if(Order.Num()>Limit)Order.SetNum(Limit);Wanted.Append(Order);};
    Append(Fine,VoyagerUrban::MaxFineCells);Append(Coarse,VoyagerUrban::MaxCoarseCells);
    TArray<uint64> Existing;Cells.GetKeys(Existing);for(uint64 K:Existing)if(!Wanted.Contains(K))Remove(K);
    int32 Built=0;for(uint64 K:Wanted)if(!Cells.Contains(K)){Build(K);if(++Built>=2)break;}
}
namespace
{
    /** Instanced components a cell owns. Fine cells build all of them; coarse cells are
     * horizon impostors and build only the four structural ones. */
    enum EUrbanMesh : int32 { MeshCube=0, MeshCylinder, MeshCone, MeshSphere, MeshDark, MeshNeonCool, MeshNeonWarm, MeshCount };
    constexpr int32 CoarseMeshCount=4;
    /** Shared floor-height band for exterior massing and promoted interiors. */
    constexpr double TowerMaxHeightCm=VoyagerTower::SkylineHeightCm;
    /** Dressing is bounded per tower so a dense cell cannot blow the instance budget.
     * Measured by Scripts/TowerPlanHarness/tower_budget.cpp: at 8 this is about 12.5
     * instances a fine tower and roughly 28,000 across the whole streamed skyline. */
    constexpr int32 MaxDressingParts=8;
}
void AVoyagerEcumenopolis::Build(uint64 K)
{
    const bool Fine=VoyagerUrban::Level(K)==VoyagerUrban::FineLevel;
    FVoyagerUrbanCell Cell;Cell.Origin=Voyager::SurfacePoint(BuiltSystem,0,VoyagerUrban::CellDirection(K));
    static const TCHAR* Shapes[MeshCount]={TEXT("Cube"),TEXT("Cylinder"),TEXT("Cone"),TEXT("Sphere"),TEXT("Cube"),TEXT("Cube"),TEXT("Cube")};
    // Grounded materials, cyberpunk density (D-056): concrete, steel and glass carry the
    // massing; only the sign and strip components are emissive, and they are fine-cell only.
    static const FLinearColor Tints[MeshCount]={
        FLinearColor(.28f,.29f,.28f),FLinearColor(.19f,.27f,.30f),FLinearColor(.24f,.25f,.26f),FLinearColor(.22f,.24f,.27f),
        FLinearColor(.085f,.09f,.10f),FLinearColor(.16f,.86f,.78f),FLinearColor(1.f,.52f,.20f)};
    const int32 MeshTotal=Fine?int32(MeshCount):CoarseMeshCount;
    for(int32 I=0;I<MeshTotal;++I)
    {
        auto* M=NewObject<UInstancedStaticMeshComponent>(this);AddInstanceComponent(M);M->SetupAttachment(GetRootComponent());M->SetRelativeLocation(Cell.Origin);
        M->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,*FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"),Shapes[I],Shapes[I])));
        const bool bNeon=I==MeshNeonCool||I==MeshNeonWarm;
        UMaterialInstanceDynamic* Mat=nullptr;
        if(bNeon)Mat=RiftVisual::Material(this,Tints[I],true);
        else
        {
            auto* Base=LoadObject<UMaterialInterface>(nullptr,Fine?TEXT("/Game/Materials/M_VoyagerArchitecture.M_VoyagerArchitecture"):TEXT("/Game/Urban/M_UrbanSkyline.M_UrbanSkyline"));
            Mat=Base?UMaterialInstanceDynamic::Create(Base,this):RiftVisual::Material(this,Tints[I]);
            Mat->SetVectorParameterValue(TEXT("Tint"),Tints[I]);
            // Lit windows are what reads as a city at night; plant and structure stay dark.
            Mat->SetScalarParameterValue(TEXT("WindowGlow"),I==MeshDark?0.f:Fine?.22f:.14f);
            const FVector Center=Voyager::PlanetCenter(BuiltSystem,0);
            Mat->SetVectorParameterValue(TEXT("PlanetCenter"),FLinearColor(float(Center.X),float(Center.Y),float(Center.Z)));
            Mat->SetScalarParameterValue(TEXT("PlanetRadius"),float(Voyager::PlanetRadius(BuiltSystem,0)));
        }
        M->SetMaterial(0,Mat);
        M->SetMobility(EComponentMobility::Static);M->SetCollisionProfileName(TEXT("BlockAll"));M->SetCollisionObjectType(ECC_WorldStatic);
        // Only the structural meshes of a close cell are solid; dressing and neon never are.
        const bool bSolid=Fine&&I<CoarseMeshCount;
        M->SetCollisionEnabled(bSolid?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);
        M->SetGenerateOverlapEvents(false);M->SetCanEverAffectNavigation(false);
        M->SetCullDistances(Fine?220000:700000,Fine?290000:2400000);M->SetCastShadow(Fine&&!bNeon);Cell.Meshes.Add(M);
    }
    const double Span=Voyager::PlanetRadius(BuiltSystem,0)*2.0f/(1<<VoyagerUrban::Level(K))/VoyagerUrban::Blocks;
    Cell.BlockFirstPart.Reserve(BlocksPerCell+1);
    Cell.BlockHidden.SetNumZeroed(BlocksPerCell);
    for(int32 Y=0;Y<8;++Y)for(int32 X=0;X<8;++X)
    {
        // Block index is the emission order, so parts stay grouped by block.
        Cell.BlockFirstPart.Add(Cell.Parts.Num());
        const FVector Up=VoyagerUrban::CellDirection(K,(X+.5f)/8.,(Y+.5f)/8.);
        // Existing detailed cities, their approaches, and the original north-pole pad
        // have precedence over skyline geometry. Never bury an entrance or ship.
        if(VoyagerMetropolis::Reserved(Up,Span*.8)||AVoyagerSettlement::IsWithinSite(BuiltSystem,0,Up,18000)||FVector::Dist(Up,FVector::UpVector)*Voyager::PlanetRadius(BuiltSystem,0)<15000)continue;
        // From here on every Part() belongs to this block.
        const FVector Floor=Voyager::SurfacePoint(BuiltSystem,0,Up);
        const uint32 Seed=VoyagerUrban::BuildingSeed(K,X,Y);
        const VoyagerTower::FTowerPlan Plan=VoyagerTower::PlanFor(Seed,Span*.5,TowerMaxHeightCm);
        const FQuat Q=Voyager::TangentRotation(Up).Quaternion();
        auto Part=[&](int32 Shape,FVector Offset,FVector Size,double Yaw=0.0)
        {
            if(Shape>=Cell.Meshes.Num())return;
            const FQuat R=Yaw==0.0?Q:Q*FQuat(FVector::UpVector,Yaw);
            const FVector Scale=Size/100.;
            const int32 Instance=Cell.Meshes[Shape]->AddInstance(FTransform(R,Floor+Q.RotateVector(Offset)-Cell.Origin,Scale));
            FVoyagerUrbanPart Record;Record.Mesh=Shape;Record.Instance=Instance;Record.OriginalScale=FVector3f(Scale);
            Cell.Parts.Add(Record);
        };
        if(!Fine)
        {
            // Sparse district silhouettes retain human-scale footprints. Aggregating
            // a whole district into a few wide boxes made the horizon look gigantic.
            // Nine single-mesh proxies are bounded by the existing coarse-cell cap.
            const double FineSpan=Voyager::PlanetRadius(BuiltSystem,0)*2./(1<<VoyagerUrban::FineLevel)/VoyagerUrban::Blocks;
            for(int32 SY=0;SY<3;++SY)for(int32 SX=0;SX<3;++SX)
            {
                const uint32 S=Voyager::Hash(Seed^uint32(SX+SY*3+1)*104729u);
                const auto Sample=VoyagerTower::PlanFor(S,FineSpan*.5,TowerMaxHeightCm);
                const double Width=FineSpan*(.70+(S%7)*.04);
                const double H=VoyagerTower::BuiltHeightCm(Sample)+Sample.CrownHeightCm;
                Part((S%4)==0?MeshCylinder:MeshCube,FVector((SX-1)*Span*.30,(SY-1)*Span*.30,H*.5),FVector(Width,Width*.85,H));
            }
            continue;
        }
        const bool bRound=Plan.Footprint==VoyagerTower::EFootprint::Round||Plan.Footprint==VoyagerTower::EFootprint::Twin;
        const int32 ShaftShape=bRound?MeshCylinder:MeshCube;

        // Podium: the wide base the street actually meets.
        const VoyagerTower::FSegment& Podium=Plan.Segments[0];
        const double PodiumTop=VoyagerTower::FloorHeightCm(Plan,Podium.Storeys);
        Part(MeshCube,FVector(0,0,PodiumTop*.5),FVector(Podium.HalfWidthCm*2,Podium.HalfDepthCm*2,PodiumTop));

        // The shaft, segment by segment. Each one is a setback and may twist.
        for(int32 I=1;I<Plan.SegmentCount;++I)
        {
            const VoyagerTower::FSegment& Seg=Plan.Segments[I];
            const double Z0=VoyagerTower::FloorHeightCm(Plan,Seg.FirstStorey);
            const double Z1=VoyagerTower::FloorHeightCm(Plan,Seg.FirstStorey+Seg.Storeys);
            const double Height=Z1-Z0,Middle=(Z0+Z1)*.5;
            if(Plan.Footprint==VoyagerTower::EFootprint::Twin)
            {
                // Paired shafts on one podium, the silhouette that reads at distance.
                for(int32 Side:{-1,1})
                    Part(MeshCylinder,FVector(Side*Seg.HalfWidthCm*.52,0,Middle),
                        FVector(Seg.HalfWidthCm*.9,Seg.HalfDepthCm*.9,Height),Seg.YawRadians);
            }
            else if(Plan.Footprint==VoyagerTower::EFootprint::Cross)
            {
                Part(MeshCube,FVector(0,0,Middle),FVector(Seg.HalfWidthCm*2,Seg.HalfDepthCm*.9,Height),Seg.YawRadians);
                Part(MeshCube,FVector(0,0,Middle),FVector(Seg.HalfWidthCm*.9,Seg.HalfDepthCm*2,Height),Seg.YawRadians);
            }
            else
            {
                Part(ShaftShape,FVector(0,0,Middle),FVector(Seg.HalfWidthCm*2,Seg.HalfDepthCm*2,Height),Seg.YawRadians);
                // A chamfered shaft wears a second, rotated box: an octagonal silhouette
                // out of one primitive rather than a bespoke mesh. Detail, not silhouette,
                // so the horizon impostors go without it.
                if(Fine&&Plan.Footprint==VoyagerTower::EFootprint::Chamfered)
                    Part(MeshCube,FVector(0,0,Middle),FVector(Seg.HalfWidthCm*1.5,Seg.HalfDepthCm*1.5,Height*.998),Seg.YawRadians+.785);
            }
        }

        // The crown, on the top slab.
        const VoyagerTower::FSegment& Top=Plan.Segments[Plan.SegmentCount-1];
        const double Roof=VoyagerTower::BuiltHeightCm(Plan),Crown=Plan.CrownHeightCm;
        const double TopW=Top.HalfWidthCm,TopD=Top.HalfDepthCm;
        switch(Plan.Crown)
        {
        case VoyagerTower::ECrown::Mast:
            Part(MeshCylinder,FVector(0,0,Roof+Crown*.5),FVector(TopW*.17,TopD*.17,Crown));
            if(Fine)Part(MeshNeonWarm,FVector(0,0,Roof+Crown),FVector(TopW*.22,TopD*.22,TopW*.22));
            break;
        case VoyagerTower::ECrown::Dome:
            Part(MeshSphere,FVector(0,0,Roof),FVector(TopW*1.9,TopD*1.9,Crown*2));break;
        case VoyagerTower::ECrown::Blade:
            Part(MeshCube,FVector(0,0,Roof+Crown*.5),FVector(TopW*.34,TopD*1.94,Crown));break;
        case VoyagerTower::ECrown::Terrace:
            Part(MeshCube,FVector(0,0,Roof+Crown*.5),FVector(TopW*1.94,TopD*1.94,Crown));break;
        case VoyagerTower::ECrown::Cluster:
            for(int32 I=0;I<3;++I)
            {
                const double Angle=I*2.094;
                Part(MeshCone,FVector(FMath::Cos(Angle)*TopW*.5,FMath::Sin(Angle)*TopD*.5,Roof+Crown*.5),
                    FVector(TopW*.4,TopD*.4,Crown*(1.0-I*.22)));
            }
            break;
        default: break;
        }

        // Coarse districts stop here: they are horizon impostors and carry no dressing.
        if(!Fine)continue;

        int32 Dressing=0;
        auto Dress=[&](int32 Shape,FVector Offset,FVector Size,double Yaw=0.0)
        {if(Dressing++<MaxDressingParts)Part(Shape,Offset,Size,Yaw);};

        // A lit band where the podium meets the shaft: the street-level glow of a dense city.
        Dress(MeshNeonCool,FVector(0,0,PodiumTop+18),FVector(Podium.HalfWidthCm*2.04,Podium.HalfDepthCm*2.04,26));
        // Rooftop plant on the podium and on the tower: ducts, risers, cooling.
        Dress(MeshDark,FVector(Podium.HalfWidthCm*.42,Podium.HalfDepthCm*.34,PodiumTop+130),
            FVector(Podium.HalfWidthCm*.7,Podium.HalfDepthCm*.5,250));
        Dress(MeshDark,FVector(0,0,Roof+160),FVector(TopW*1.1,TopD*.85,310));

        // Plant floors read as blank louvred bands breaking the glass up.
        if(Plan.PlantStride>0)
            for(int32 Storey=Plan.PlantStride;Storey<Plan.Storeys;Storey+=Plan.PlantStride)
            {
                if(VoyagerTower::ProgrammeAt(Plan,Storey)!=VoyagerTower::EProgramme::Plant)continue;
                double HalfW=0,HalfD=0,Yaw=0;VoyagerTower::PlateAt(Plan,Storey,HalfW,HalfD,Yaw);
                const double Z=VoyagerTower::FloorHeightCm(Plan,Storey);
                Dress(MeshDark,FVector(0,0,Z+VoyagerTower::StoreyCm*.5),FVector(HalfW*2.05,HalfD*2.05,VoyagerTower::StoreyCm*.92),Yaw);
            }

        // Balcony stacks on habitation segments: one banded slab per segment reads as a
        // stack of balconies at street distance without an instance per storey.
        for(int32 I=1;I<Plan.SegmentCount;++I)
        {
            const VoyagerTower::FSegment& Seg=Plan.Segments[I];
            if(!Seg.bBalconies)continue;
            const double Z0=VoyagerTower::FloorHeightCm(Plan,Seg.FirstStorey);
            const double Z1=VoyagerTower::FloorHeightCm(Plan,Seg.FirstStorey+Seg.Storeys);
            for(int32 Side:{-1,1})
                Dress(MeshDark,FVector(0,Side*(Seg.HalfDepthCm+34),(Z0+Z1)*.5),
                    FVector(Seg.HalfWidthCm*1.86,58,(Z1-Z0)*.96),Seg.YawRadians);
        }

        // Sign blades on the entrance face, the one piece of real neon. Cool and warm
        // alternate so a street is not one colour.
        const double SignFace=Plan.EntranceSide<2?Podium.HalfWidthCm:Podium.HalfDepthCm;
        for(int32 I=0;I<Plan.SignCount;++I)
        {
            const uint32 SignSeed=VoyagerTower::Stream(Seed,200u+uint32(I));
            const double Z=VoyagerTower::Range(SignSeed,PodiumTop*.35,FMath::Min(Roof*.72,PodiumTop+9000.0));
            const double Length=VoyagerTower::Range(VoyagerTower::Stream(SignSeed,1),320.0,900.0);
            const int32 Neon=(I&1)?MeshNeonWarm:MeshNeonCool;
            const bool bAcross=Plan.EntranceSide<2;
            const double Sign=(Plan.EntranceSide&1)?1.0:-1.0;
            Dress(Neon,bAcross?FVector(Sign*(SignFace+40),0,Z):FVector(0,Sign*(SignFace+40),Z),
                bAcross?FVector(26,Length,Length*.34):FVector(Length,26,Length*.34));
        }

        // A skybridge reaching toward the next block. Only some towers carry one, and it
        // stops short of the neighbour: this is fabric, not a walkable route.
        if(Plan.bSkybridge)
        {
            double HalfW=0,HalfD=0,Yaw=0;VoyagerTower::PlateAt(Plan,Plan.SkybridgeStorey,HalfW,HalfD,Yaw);
            const double Z=VoyagerTower::FloorHeightCm(Plan,Plan.SkybridgeStorey);
            Dress(MeshDark,FVector(HalfW+Span*.22,0,Z+VoyagerTower::StoreyCm*.5),
                FVector(Span*.44,260,VoyagerTower::StoreyCm*.72));
        }
    }
    Cell.BlockFirstPart.Add(Cell.Parts.Num());
    if(Fine)BuildBoulevard(K,Cell);
    for(UInstancedStaticMeshComponent* M:Cell.Meshes)M->RegisterComponent();Cells.Add(K,MoveTemp(Cell));
}


void AVoyagerEcumenopolis::BuildBoulevard(uint64 Key,FVoyagerUrbanCell& Cell)
{
    using namespace VoyagerMetropolis;
    UInstancedStaticMeshComponent *Road=nullptr,*Walk=nullptr,*Soil=nullptr,*Trees=nullptr;
    auto Mesh=[&](UInstancedStaticMeshComponent*& Out,const TCHAR* Asset,FLinearColor Tint,bool Solid)
    {
        if(Out)return;
        Out=NewObject<UInstancedStaticMeshComponent>(this);AddInstanceComponent(Out);Out->SetupAttachment(GetRootComponent());Out->SetRelativeLocation(Cell.Origin);
        Out->ComponentTags.Add(TEXT("UrbanInfrastructure"));
        Out->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,Asset));
        if(Out->GetStaticMesh()&&Tint.A>0)Out->SetMaterial(0,RiftVisual::Material(this,Tint));
        Out->SetMobility(EComponentMobility::Static);Out->SetCollisionProfileName(TEXT("BlockAll"));
        Out->SetCollisionEnabled(Solid?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);
        Out->SetCanEverAffectNavigation(false);Out->SetGenerateOverlapEvents(false);Out->SetCullDistances(220000,290000);
        Cell.Meshes.Add(Out);
    };
    auto Add=[&](UInstancedStaticMeshComponent* M,FVector At,FQuat Q,FVector Size)
    {M->AddInstance(FTransform(Q,At-Cell.Origin,Size/100.));};
    for(int32 I=0;I<RingSegments;++I)
    {
        const double A=I*UE_TWO_PI/RingSegments,B=(I+1)*UE_TWO_PI/RingSegments,Mid=(A+B)*.5;
        const FVector Up=Direction(Ring(Mid));if(VoyagerMetropolis::Cell(Up)!=Key)continue;
        Mesh(Road,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.055f,.064f,.073f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        auto Strip=[&](double Offset,double Width,double Height,UInstancedStaticMeshComponent* M)
        {
            const FVector Start=Voyager::SurfacePoint(BuiltSystem,0,Direction(Ring(A,Offset)),Height);
            const FVector End=Voyager::SurfacePoint(BuiltSystem,0,Direction(Ring(B,Offset)),Height);
            Add(M,(Start+End)*.5,FRotationMatrix::MakeFromXZ(End-Start,Up).ToQuat(),FVector(FVector::Dist(Start,End)+8,Width,12));
        };
        Strip(0,RoadHalfWidth*2,10,Road);
        for(int32 Side:{-1,1})Strip(Side*(RoadHalfWidth+Pavement*.5),Pavement,20,Walk);
        Strip(0,12,17,Walk);
    }
    for(int32 Branch=0;Branch<4;++Branch)for(int32 Segment=0;Segment<40;++Segment)
    {
        const FVector2D A=Connector(Branch,Segment/40.),B=Connector(Branch,(Segment+1)/40.);
        const FVector Up=Direction((A+B)*.5);if(VoyagerMetropolis::Cell(Up)!=Key)continue;
        Mesh(Road,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.055f,.064f,.073f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        const FVector Start=Voyager::SurfacePoint(BuiltSystem,0,Direction(A),10),End=Voyager::SurfacePoint(BuiltSystem,0,Direction(B),10);
        const FQuat Q=FRotationMatrix::MakeFromXZ(End-Start,Up).ToQuat();const FVector Centre=(Start+End)*.5;
        const double Length=FVector::Dist(Start,End)+8;
        Add(Road,Centre,Q,FVector(Length,RoadHalfWidth*2,12));
        for(int32 Side:{-1,1})Add(Walk,Centre+Q.GetAxisY()*(Side*(RoadHalfWidth+Pavement*.5))+Up*10,Q,FVector(Length,Pavement,12));
        Add(Walk,Centre+Up*7,Q,FVector(Length,12,2));
    }
    for(int32 LinkIndex=0;LinkIndex<LinkCount;++LinkIndex)for(int32 Segment=0;Segment<LinkSegments;++Segment)
    {
        const FVector2D A=LinkPoint(LinkIndex,double(Segment)/LinkSegments),B=LinkPoint(LinkIndex,double(Segment+1)/LinkSegments);
        const FVector Up=Direction((A+B)*.5);if(VoyagerMetropolis::Cell(Up)!=Key)continue;
        Mesh(Road,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.055f,.064f,.073f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        const FVector Start=Voyager::SurfacePoint(BuiltSystem,0,Direction(A),10),End=Voyager::SurfacePoint(BuiltSystem,0,Direction(B),10);
        const FQuat Q=FRotationMatrix::MakeFromXZ(End-Start,Up).ToQuat();const FVector Centre=(Start+End)*.5;
        const double Length=FVector::Dist(Start,End)+12;
        Add(Road,Centre,Q,FVector(Length,RoadHalfWidth*2,12));
        for(int32 Side:{-1,1})Add(Walk,Centre+Q.GetAxisY()*(Side*(RoadHalfWidth+Pavement*.5))+Up*8,Q,FVector(Length,Pavement,12));
        Add(Walk,Centre+Up*7,Q,FVector(Length*.6,12,2));
    }
    for(int32 I=0;I<ParkCount;++I)
    {
        const FVector2D P=Park(I);const FVector Up=Direction(P);if(VoyagerMetropolis::Cell(Up)!=Key)continue;
        Mesh(Soil,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"),FLinearColor(.10f,.17f,.075f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        Mesh(Trees,TEXT("/Game/Nature/Meshes/SM_Broadleaf.SM_Broadleaf"),FLinearColor(0,0,0,0),false);
        const FVector Ground=Voyager::SurfacePoint(BuiltSystem,0,Up,5);const FQuat Q=Voyager::TangentRotation(Up).Quaternion();
        Add(Soil,Ground,Q,FVector(ParkRadius*2,ParkRadius*2,10));
        Add(Walk,Ground+Up*9,Q,FVector(ParkRadius*2,320,12));
        Add(Walk,Ground+Up*9,Q,FVector(320,ParkRadius*2,12));
        // Deterministic tree clusters leave the two walking paths and park entrance clear.
        for(int32 J=0;J<24;++J)
        {
            const uint32 Seed=Voyager::Hash(uint32(I*101+J)*7717u);
            const double A=(J+.5)*UE_TWO_PI/24.,Radius=ParkRadius*(.48+(Seed%33)*.01);
            const FVector Offset(FMath::Cos(A)*Radius,FMath::Sin(A)*Radius,0);
            if(FMath::Abs(Offset.X)<420||FMath::Abs(Offset.Y)<420)continue;
            const double Scale=.7+(Seed%40)*.01;
            Add(Trees,Ground+Q.RotateVector(Offset),Q*FQuat(FVector::UpVector,A),FVector(100*Scale));
        }
        for(int32 Side:{-1,1})for(int32 J=0;J<3;++J)
        {
            const FVector At=Ground+Q.RotateVector(FVector((J-1)*1100,Side*700,50));
            Add(Walk,At,Q,FVector(240,70,20));
            for(int32 Leg:{-1,1})Add(Walk,At+Q.RotateVector(FVector(Leg*85,0,-25)),Q,FVector(20,50,40));
        }
    }
}
