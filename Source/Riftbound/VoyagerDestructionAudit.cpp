#include "VoyagerDestruction.h"
#include "livingcity/destruct/BuildingStructure.h"
#include "VoyagerRuinGround.h"
#include "VoyagerCityPlan.h"
#include "VoyagerSettlement.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerCityLife.h"
#include "VoyagerData.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UnrealClient.h"

namespace VoyagerDestructionAudit
{
struct FRun
{
    TWeakObjectPtr<UWorld> World;
    TWeakObjectPtr<AVoyagerSettlement> City;
    TWeakObjectPtr<AVoyagerDemolitionCharge> Charge;
    TStrongObjectPtr<UVoyagerSave> Saved;
    TStrongObjectPtr<UVoyagerSave> Retained;
    double PreviousFrame=0,PeakWallFrameMs=0;
    int32 WallFrames=0,WallOver50=0;
    double PeakCollapseMs=0;
    int32 CollapseFrames=0,CollapseOver50=0;
    TStrongObjectPtr<UVoyagerSave> SupportSaved;
    TMap<TWeakObjectPtr<AVoyagerDebris>,FVector> DebrisPositions;
    TMap<TWeakObjectPtr<AVoyagerDebris>,FVector> PoolPositions;
    TMap<TWeakObjectPtr<AVoyagerDebris>,uint16> ObservedPieceSerials;
    FVoyagerBuildingInfo Building,Other,SupportBuilding;
    FHitResult GlassHit,WallHit;
    double Started=0,StageStarted=0,NextPoll=0;
    int32 Stage=0,Checks=0,Before=0,OtherBefore=0,AfterGlass=0,AfterOpening=0,AfterPartial=0,AfterFull=0,System=1;
    int32 SupportBefore=0,SupportPartial=0,RecycledPoseChecks=0,CollapseFloor=0;
    // D-066: bodies dropped on the ruin's top slab, with the serial each had, and that slab's height.
    TArray<TPair<TWeakObjectPtr<AVoyagerDebris>,uint16>> TestPieces;
    double RuinCap=0;
    int32 BlastFragments=0;
    bool bFragmentsChecked=false,bLoggedMoving=false;
    bool Finished=false;
};
TUniquePtr<FRun> Run;
void Pass(const TCHAR* Name){++Run->Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT PASS %s"),Name);}
void Fail(const TCHAR* Name){Run->Finished=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT FAIL stage=%d %s"),Run->Stage,Name);FPlatformMisc::RequestExit(false);}
void Next(double Now,int32 Stage){Run->Stage=Stage;Run->StageStarted=Now;}
void LogView(const TCHAR* Name,UWorld* World)
{
    auto* PC=World->GetFirstPlayerController();APawn* Pawn=PC?PC->GetPawn():nullptr;const auto* State=World->GetGameState<AVoyagerState>();
    if(!Pawn||!State)return;
    const FVector L=Pawn->GetActorLocation(),Up=Voyager::SurfaceNormal(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,L),L);
    const FVector View=PC->GetControlRotation().Vector();
    UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT VIEW capture=%s altitude_cm=%.1f view_dot_up=%.3f speed=%.1f"),Name,
        Voyager::SurfaceAltitude(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,L),L),FVector::DotProduct(View,Up),Pawn->GetVelocity().Size());
}
void Capture(const TCHAR* Name)
{
    if(Run&&Run->World.IsValid())LogView(Name,Run->World.Get());
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerDestructionCapture")))return;
    FString Folder;if(!FParse::Value(FCommandLine::Get(),TEXT("VoyagerDestructionOutput="),Folder))Folder=FPaths::ProjectSavedDir()/TEXT("VoyagerDestructionAudit");
    IFileManager::Get().MakeDirectory(*Folder,true);FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),true,false);
}
/** Where on the -X facade a trace lands: a fraction of the depth, snapped to the nearest real
 * window inside the glazed band, plus an unsnapped offset. The -X facade faces the capture
 * camera, so every opening the audit makes is in its screenshots. */
double FacadeAlong(const FVoyagerBuildingInfo& B,double Height,double Fraction=.17,double OffsetCm=0)
{
    // Inside the glazed band, aim at the nearest real window: facades have solid piers
    // between openings, and a pier is not the window this trace is meant to find.
    double Along=B.Depth*Fraction;
    const double InStorey=FMath::Fmod(Height,B.FloorHeight);
    if(InStorey>122&&InStorey<308)
    {
        const bool bShopFloor=Height<B.FloorHeight&&B.Facade==int32(VoyagerCityPlan::EFacade::Shopfront);
        Along=VoyagerCityPlan::NearestWindowCentreCm(VoyagerCityPlan::EFacade(B.Facade),B.Depth,Along,bShopFloor);
    }
    return Along+OffsetCm;
}
bool TraceWall(UWorld* World,const FVoyagerBuildingInfo& B,double Height,FHitResult& Hit,double Fraction=.17,double OffsetCm=0)
{
    const FVector At=B.Floor+B.Right*FacadeAlong(B,Height,Fraction,OffsetCm)+B.Up*Height;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerDestructionTrace),false);
    // Query actual building collision. Dynamic fragments and pedestrians must
    // not conceal whether the original wall still exists, and nor may a rubble heap.
    for(TActorIterator<AActor> It(World);It;++It)
    {
        if(!Cast<AVoyagerSettlement>(*It)){Query.AddIgnoredActor(*It);continue;}
        TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(*It);
        for(UInstancedStaticMeshComponent* Mesh:Meshes)if(Mesh->GetName().Contains(TEXT("Rubble")))Query.AddIgnoredComponent(Mesh);
    }
    return World->LineTraceSingleByChannel(Hit,At-B.Forward*(B.Width*.5+500),At-B.Forward*(B.Width*.5-110),ECC_Visibility,Query);
}
bool Resolved(const FHitResult& Hit,int32 Building)
{
    int32 S=0,P=0,C=0,B=0;return Run->City.IsValid()&&Run->City->ResolveBuildingHit(Hit,S,P,C,B)&&S==Run->System&&P==0&&C==0&&B==Building;
}
int32 BreachCount(const FVoyagerBuildingDamage* Entry){return Entry?Entry->Breaches.Num()/lc::StructureBreachFields:0;}
void LogCost(const TCHAR* Event,const AVoyagerDestruction* Damage,const AVoyagerSettlement* City,double MaxPresentMs=-1)
{
    const auto& Stats=City->LastPresentStats();
    UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT COST event=%s present_ms=%.3f max_present_ms=%.3f emit_ms=%.3f chunks=%d collapse_bodies=%d fragments=%d visible_pieces=%d measure_ms=%.3f create_ms=%.3f created=%d rebuild_ms=%.3f rebuilt=%d clear_ms=%.3f piece_loop_ms=%.3f"),
        Event,Damage->LastPresentMilliseconds(),MaxPresentMs<0?Damage->LastPresentMilliseconds():MaxPresentMs,Damage->LastEmitMilliseconds(),
        Damage->LastFragmentChunks(),Damage->LastCollapseBodies(),City->FragmentCount(0,0,0),City->VisiblePieceCount(0,0,0),
        Stats.MeasureMs,Stats.CreateMs,Stats.Created,Stats.RebuildMs,Stats.PiecesRebuilt,Stats.ClearMs,Stats.PieceLoopMs);
}
bool CheckDebrisMaterials(UWorld* World,bool NeedConcrete)
{
    int32 Glass=0,Concrete=0;
    float MaximumGlassMass=0,MinimumConcreteMass=MAX_flt;
    for(TActorIterator<AVoyagerDebris> It(World);It;++It)
    {
        auto* Body=It->Body.Get();if(!Body||!Body->IsSimulatingPhysics())continue;
        const auto* Material=Body->BodyInstance.GetSimplePhysicalMaterial();
        if(!Material||!FMath::IsFinite(Body->GetMass())||Body->GetMass()<=0)return false;
        if(FMath::IsNearlyEqual(Material->Density,2.5f,.01f))
        {
            if(!FMath::IsNearlyEqual(Material->Friction,.35f,.01f)||!FMath::IsNearlyEqual(Material->Restitution,.18f,.01f)||
                Body->GetMass()>1.6f||!FMath::IsNearlyEqual(Body->GetLinearDamping(),.6f,.01f))return false;
            ++Glass;MaximumGlassMass=FMath::Max(MaximumGlassMass,Body->GetMass());
        }
        else if(FMath::IsNearlyEqual(Material->Density,2.3f,.01f))
        {
            if(!FMath::IsNearlyEqual(Material->Friction,.8f,.01f)||!FMath::IsNearlyEqual(Material->Restitution,.08f,.01f)||
                Body->GetMass()<8.f||!FMath::IsNearlyEqual(Body->GetLinearDamping(),.28f,.01f))return false;
            ++Concrete;MinimumConcreteMass=FMath::Min(MinimumConcreteMass,Body->GetMass());
        }
        // Trees and street fixtures near the city break under the same blasts (D-050).
        else if(FMath::IsNearlyEqual(Material->Density,.62f,.01f)||FMath::IsNearlyEqual(Material->Density,2.7f,.01f)){}
        else return false;
        if(Body->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Ignore||Body->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Ignore)return false;
    }
    return Glass>0&&(!NeedConcrete||(Concrete>0&&MinimumConcreteMass>MaximumGlassMass));
}
bool ObserveReplicatedRecycling(UWorld* World)
{
    // Observe real replicated fields immediately after actor ticks, not the
    // quarter-second scenario poll. Calling OnRep manually would hide a broken
    // wire path, and waiting until interpolation finishes would hide a bad snap.
    const auto* SerialProperty=FindFProperty<FUInt16Property>(AVoyagerDebris::StaticClass(),TEXT("PieceSerial"));
    const auto* PositionProperty=FindFProperty<FStructProperty>(AVoyagerDebris::StaticClass(),TEXT("Position"));
    const auto* RotationProperty=FindFProperty<FStructProperty>(AVoyagerDebris::StaticClass(),TEXT("Rotation"));
    if(!SerialProperty||!PositionProperty||!RotationProperty)return false;
    for(TActorIterator<AVoyagerDebris> It(World);It;++It)
    {
        const uint16 Serial=SerialProperty->GetPropertyValue_InContainer(*It);
        const auto* Prior=Run->ObservedPieceSerials.Find(*It);
        if(Prior&&*Prior>0&&*Prior!=Serial)
        {
            const auto* Position=PositionProperty->ContainerPtrToValuePtr<FVector>(*It);
            const auto* Rotation=RotationProperty->ContainerPtrToValuePtr<FQuat>(*It);
            if(!Position||!Rotation||FVector::DistSquared(It->GetActorLocation(),*Position)>1.0||
                It->GetActorQuat().AngularDistance(*Rotation)>.001)
            {UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT RECYCLE SNAP error_cm=%.3f old_serial=%u new_serial=%u"),
                Position?FVector::Dist(It->GetActorLocation(),*Position):-1.,uint32(*Prior),uint32(Serial));return false;}
            ++Run->RecycledPoseChecks;
        }
        Run->ObservedPieceSerials.Add(*It,Serial);
    }
    return true;
}
/** How far above static geometry a resting fragment's underside, or a frozen body's lowest
 * corner, may be before it counts as lying in the air. */
constexpr double FragmentToleranceCm=15.0,DebrisToleranceCm=20.0,RubbleToleranceCm=10.0;
/** Static geometry under a point: a line from 40 cm above it to Tolerance below it. */
bool GroundUnder(UWorld* World,const FVector& At,const FVector& Up,double Tolerance,const FCollisionQueryParams& Query)
{
    FHitResult Hit;
    return World->LineTraceSingleByObjectType(Hit,At+Up*40.,At-Up*Tolerance,FCollisionObjectQueryParams(ECC_WorldStatic),Query);
}
/** Logs what is still in flight, when fragments take too long to settle. */
void LogMoving(UWorld* World,const FVector& Near)
{
    for(TActorIterator<AVoyagerRubbleBurst> It(World);It;++It)
    {
        if(FVector::DistSquared(It->GetActorLocation(),Near)>=FMath::Square(8000.))continue;
        TArray<FString> Lines;It->DescribeMoving(Lines,8);
        for(const FString& Line:Lines)UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT FRAGMENT STILL MOVING %s"),*Line);
    }
}
int32 ShowersNear(UWorld* World,const FVector& Near,int32* Moving=nullptr)
{
    int32 Count=0;if(Moving)*Moving=0;
    for(TActorIterator<AVoyagerRubbleBurst> It(World);It;++It)
        if(FVector::DistSquared(It->GetActorLocation(),Near)<FMath::Square(8000.)){++Count;if(Moving)*Moving+=It->MovingCount();}
    return Count;
}
/** Every resting fragment of the showers near a building lies on static geometry: under its
 * centre, or under one of four points its own thickness out, within tolerance of its underside. */
bool FragmentsRest(UWorld* World,const FVector& Near,const TCHAR* Event)
{
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerAuditFragmentSupport),false);
    int32 Showers=0,Resting=0,Floating=0,Traces=0;
    for(TActorIterator<AVoyagerRubbleBurst> It(World);It;++It)
    {
        if(FVector::DistSquared(It->GetActorLocation(),Near)>=FMath::Square(8000.))continue;
        ++Showers;Traces+=It->SupportTraces();
        TArray<FVector> Points;TArray<float> Heights;It->GetRestingFragments(Points,Heights);
        const FQuat Frame=It->GetActorQuat();const FVector Up=Frame.GetAxisZ(),AX=Frame.GetAxisX(),AY=Frame.GetAxisY();
        for(int32 I=0;I<Points.Num();++I)
        {
            ++Resting;const FVector Bottom=Points[I]-Up*Heights[I];bool bHeld=false;
            for(const FVector2D Offset:{FVector2D(0,0),FVector2D(1,0),FVector2D(-1,0),FVector2D(0,1),FVector2D(0,-1)})
                if(GroundUnder(World,Bottom+(AX*Offset.X+AY*Offset.Y)*(2.*Heights[I]),Up,FragmentToleranceCm,Query)){bHeld=true;break;}
            if(bHeld)continue;
            if(++Floating<=6)UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT FRAGMENT IN THE AIR event=%s at=%s rest_cm=%.1f"),Event,*Points[I].ToString(),Heights[I]);
        }
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT FRAGMENTS event=%s showers=%d resting=%d floating=%d landing_traces=%d"),Event,Showers,Resting,Floating,Traces);
    return Showers>0&&Resting>0&&Floating==0;
}
/** Every frozen body lies on static geometry: some point of a 5 x 5 grid over its lowest face,
 * the face turned most nearly down, has something within tolerance under it, or the body itself
 * touches static geometry. A slab lying over a holed floor rests on the rims between the holes,
 * and one jammed tilted into a hole rests on its rim, which a grid under one face can miss; a
 * body in the air touches nothing. Returns false when any body neither. */
bool FrozenDebrisRests(UWorld* World,const FVoyagerBuildingInfo& Near,int32& Frozen)
{
    const auto* State=World->GetGameState<AVoyagerState>();if(!State)return false;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerAuditDebrisSupport),false);
    int32 Floating=0;Frozen=0;
    for(TActorIterator<AVoyagerDebris> It(World);It;++It)
    {
        if(!It->IsFrozen()||!It->Body)continue;
        ++Frozen;
        const FVector At=It->GetActorLocation();
        const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,At),At);
        // The body is the engine's unit cube, scaled: its faces are fifty units out.
        const FTransform Pose=It->Body->GetComponentTransform();
        const FQuat Turn=Pose.GetRotation();const FVector Half=Pose.GetScale3D().GetAbs()*50.;
        const FVector Axes[3]={Turn.GetAxisX(),Turn.GetAxisY(),Turn.GetAxisZ()};
        int32 Down=0;for(int32 A=1;A<3;++A)if(FMath::Abs(FVector::DotProduct(Axes[A],Up))>FMath::Abs(FVector::DotProduct(Axes[Down],Up)))Down=A;
        const double Sign=FVector::DotProduct(Axes[Down],Up)>0.?-1.:1.;
        const int32 U=(Down+1)%3,V=(Down+2)%3;
        const FVector Face=At+Axes[Down]*(Sign*Half[Down]);
        bool bHeld=World->OverlapAnyTestByObjectType(At,Turn,FCollisionObjectQueryParams(ECC_WorldStatic),
            FCollisionShape::MakeBox(Half+FVector(3.)),Query);
        for(int32 IU=0;IU<5&&!bHeld;++IU)for(int32 IV=0;IV<5&&!bHeld;++IV)
            bHeld=GroundUnder(World,Face+Axes[U]*(Half[U]*(IU*.5-1.))+Axes[V]*(Half[V]*(IV*.5-1.)),Up,DebrisToleranceCm,Query);
        if(bHeld)continue;
        if(++Floating<=8)
        {
            FHitResult Below;const bool bAny=World->LineTraceSingleByObjectType(Below,At,At-Up*20000.,FCollisionObjectQueryParams(ECC_WorldStatic),Query);
            const FVector Local=Near.Rotation.UnrotateVector(At-Near.Floor);
            UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT FROZEN BODY IN THE AIR local=%s size=%s ground_below_cm=%.0f"),
                *Local.ToCompactString(),*(Half*2.).ToCompactString(),bAny?FVector::Dist(At,Below.ImpactPoint):-1.);
        }
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT FROZEN DEBRIS frozen=%d floating=%d"),Frozen,Floating);
    return Floating==0;
}
/** Every box of a building's heap rests on the ground, the ruin, the apron or another box: some
 * point of a 13 x 13 grid over its underside lies within tolerance of one. */
bool RubbleRests(UWorld* World,AVoyagerSettlement* City,int32 Building,const FVector& Up,int32& Boxes,const FVoyagerBuildingInfo* Info=nullptr)
{
    TArray<FTransform> Heap;Boxes=0;
    if(!City->GetRubbleBoxes(0,0,Building,Heap)||Heap.IsEmpty())return false;
    Boxes=Heap.Num();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerAuditRubbleSupport),false);
    // Traces find the ground and the ruin; the heap's own boxes are tested as boxes, below.
    TInlineComponentArray<UInstancedStaticMeshComponent*> Meshes(City);
    for(UInstancedStaticMeshComponent* Mesh:Meshes)if(Mesh->GetName().Contains(TEXT("Rubble")))Query.AddIgnoredComponent(Mesh);
    int32 Floating=0;
    for(int32 I=0;I<Heap.Num();++I)
    {
        bool bHeld=false;
        for(int32 U=0;U<13&&!bHeld;++U)for(int32 V=0;V<13&&!bHeld;++V)
        {
            const FVector Point=Heap[I].TransformPosition(FVector(-50.+U*100./12.,-50.+V*100./12.,-50.));
            if(GroundUnder(World,Point,Up,RubbleToleranceCm,Query)){bHeld=true;break;}
            const FVector Probe=Point-Up*(RubbleToleranceCm*.5);
            for(int32 J=0;J<Heap.Num()&&!bHeld;++J)
            {
                if(J==I)continue;
                const FVector Local=Heap[J].GetRotation().UnrotateVector(Probe-Heap[J].GetLocation());
                const FVector Half=Heap[J].GetScale3D()*50.+FVector(RubbleToleranceCm*.5);
                bHeld=FMath::Abs(Local.X)<=Half.X&&FMath::Abs(Local.Y)<=Half.Y&&FMath::Abs(Local.Z)<=Half.Z;
            }
        }
        if(bHeld)continue;
        if(++Floating<=6)
        {
            FHitResult Below;const FVector At=Heap[I].GetLocation();
            const bool bAny=World->LineTraceSingleByObjectType(Below,At,At-Up*20000.,FCollisionObjectQueryParams(ECC_WorldStatic),Query);
            UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT RUBBLE BOX IN THE AIR at=%s size=%s tilt_cos=%.3f ground_below_cm=%.0f"),
                *At.ToCompactString(),*(Heap[I].GetScale3D()*100.).ToCompactString(),FVector::DotProduct(Heap[I].GetRotation().GetAxisZ(),Up),
                bAny?FVector::Dist(At,Below.ImpactPoint):-1.);
            if(Info)
            {
                // Where it is on the plot, what the placement rule believed lay under it, and what does.
                const auto* State=World->GetGameState<AVoyagerState>();
                FVoyagerRuinGround Rule;Rule.Init(State?State->SystemSeed:1,0,Info->Floor,Info->Rotation,Info->Width*.5,Info->Depth*.5,Info->FloorHeight,0,3000.);
                const FVector Local=Info->Rotation.UnrotateVector(At-Info->Floor);
                UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT RUBBLE BOX local=%s inside=%d apron=%d rule_cm=%.1f real_cm=%.1f"),*Local.ToCompactString(),
                    Rule.IsInside(Local.X,Local.Y)?1:0,Rule.IsOnApron(Local.X,Local.Y)?1:0,Rule.Below(Local.X,Local.Y,1.e9),
                    bAny?FVector::DotProduct(Below.ImpactPoint-Info->Floor,Info->Up):-1.e9);
                for(int32 J=0;J<Heap.Num();++J)
                {
                    if(J==I)continue;
                    const FVector Other=Info->Rotation.UnrotateVector(Heap[J].GetLocation()-Info->Floor);
                    if(FVector2D::Distance(FVector2D(Other.X,Other.Y),FVector2D(Local.X,Local.Y))>200.)continue;
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT RUBBLE BOX neighbour local=%s size=%s rotation=%s"),*Other.ToCompactString(),
                        *(Heap[J].GetScale3D()*100.).ToCompactString(),*(Info->Rotation.Inverse()*Heap[J].GetRotation()).Rotator().ToCompactString());
                }
                UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT RUBBLE BOX self rotation=%s"),*(Info->Rotation.Inverse()*Heap[I].GetRotation()).Rotator().ToCompactString());
            }
        }
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT RUBBLE HEAP boxes=%d floating=%d"),Boxes,Floating);
    return Floating==0;
}
/** Test bodies still representing what the audit dropped (same serial), and how many are frozen. */
void TestPieceState(int32& Tracked,int32& Frozen)
{
    Tracked=Frozen=0;
    const auto* SerialProperty=FindFProperty<FUInt16Property>(AVoyagerDebris::StaticClass(),TEXT("PieceSerial"));if(!SerialProperty)return;
    for(const auto& Piece:Run->TestPieces)
    {
        AVoyagerDebris* Body=Piece.Key.Get();
        if(!Body||!Body->IsPieceActive()||SerialProperty->GetPropertyValue_InContainer(Body)!=Piece.Value)continue;
        ++Tracked;if(Body->IsFrozen())++Frozen;
    }
}
/** Three concrete blocks let go just above the ruin's top slab, where rubble lands in play. */
bool DropTestPieces(UWorld* World,AVoyagerDestruction* Damage,const FVoyagerBuildingInfo& B)
{
    const auto* SerialProperty=FindFProperty<FUInt16Property>(AVoyagerDebris::StaticClass(),TEXT("PieceSerial"));if(!SerialProperty)return false;
    Run->RuinCap=AVoyagerDestruction::SurvivingFloors(Damage->FindDamage(Run->System,0,0,0),B.FloorCount)*B.FloorHeight;
    Run->TestPieces.Reset();
    for(const FVector2D Spot:{FVector2D(0,0),FVector2D(.25,0),FVector2D(0,.25)})
    {
        const FVector At=B.Floor+B.Forward*(B.Width*Spot.X)+B.Right*(B.Depth*Spot.Y)+B.Up*(Run->RuinCap+45.);
        FVoyagerDebrisSpec Spec;Spec.World=FTransform(B.Rotation,At,FVector(.6,.6,.4));Spec.System=Run->System;Spec.Planet=0;
        Spec.AngularDegrees=FVector::ZeroVector;
        if(!Damage->EmitBody(Spec))return false;
        AVoyagerDebris* Found=nullptr;
        for(TActorIterator<AVoyagerDebris> It(World);It;++It)if(It->IsPieceActive()&&FVector::DistSquared(It->GetActorLocation(),At)<1.){Found=*It;break;}
        if(!Found)return false;
        Run->TestPieces.Emplace(Found,SerialProperty->GetPropertyValue_InContainer(Found));
    }
    return true;
}
void PlaceCamera(AVoyagerCharacter* Pawn)
{
    const auto& B=Run->Building;const FVector Candidate=B.Floor-B.Forward*(B.Width*.5+5200.f);
    const FVector Up=Voyager::SurfaceNormal(Run->System,0,Candidate);
    const FVector Position=Voyager::SurfacePoint(Run->System,0,Up,115.f);
    Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-Up);
    Pawn->SetActorLocationAndRotation(Position,Voyager::TangentRotation(Up,B.Floor-Position),false,nullptr,ETeleportType::TeleportPhysics);
    Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    Pawn->GetController()->SetControlRotation((B.Floor+B.Up*(B.Height*.43)-Pawn->GetPawnViewLocation()).Rotation());
}
/** A charge just outside one front corner of a storey of the support building. */
FVector CornerCharge(const FVoyagerBuildingInfo& B,int32 Side,double Height)
{
    return B.Floor+B.Forward*(Side*(B.Width*.5+50))-B.Right*(B.Depth*.5+50)+B.Up*Height;
}
void Tick(UWorld* World,ELevelTick Type,float Delta)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerDestructionAudit"))||!World||!World->IsGameWorld())return;
    auto PC=Cast<AVoyagerController>(World->GetFirstPlayerController());auto Pawn=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;
    auto State=World->GetGameState<AVoyagerState>();auto Damage=AVoyagerDestruction::Find(World);
    if(!PC||!PC->IsLocalController()||!Pawn||!State||!Damage||World->GetTimeSeconds()<8.f)return;
    if(!Run){Run=MakeUnique<FRun>();Run->World=World;Run->Started=Run->StageStarted=FPlatformTime::Seconds();Run->System=State->SystemSeed;}
    if(Run->Finished||Run->World.Get()!=World)return;
    const double Now=FPlatformTime::Seconds(),Elapsed=Now-Run->StageStarted;
    // Measure whole frames after the real wall shot, including deferred saves.
    // Stage 5 ends before the next synthetic burst or screenshot.
    if(Run->Stage==5 && Run->PreviousFrame>0)
    {
        const double Ms=(Now-Run->PreviousFrame)*1000.;
        Run->PeakWallFrameMs=FMath::Max(Run->PeakWallFrameMs,Ms);
        ++Run->WallFrames;
        if(Ms>50.)++Run->WallOver50;
    }
    // The first second includes the collapse and save, ending before capture.
    if((Run->Stage==8 || Run->Stage==9) && Elapsed<=1.0 && Run->PreviousFrame>0)
    {
        const double Ms=(Now-Run->PreviousFrame)*1000.;
        Run->PeakCollapseMs=FMath::Max(Run->PeakCollapseMs,Ms);
        ++Run->CollapseFrames;
        if(Ms>50.)++Run->CollapseOver50;
    }
    Run->PreviousFrame=Now;
    if(Now-Run->Started>150){Fail(TEXT("TIMEOUT"));return;}
    if(World->GetNetMode()==NM_Client&&!ObserveReplicatedRecycling(World))
    {Fail(TEXT("REMOTE_RECYCLED_FRAGMENT_DID_NOT_SNAP"));return;}
    if(Now<Run->NextPoll)return;Run->NextPoll=Now+.4;
    if(!Run->City.IsValid())for(TActorIterator<AVoyagerSettlement> It(World);It;++It)if(It->VisiblePieceCount(0,0,0)>0){Run->City=*It;break;}
    auto City=Run->City.Get();if(!City)return;
    const FVoyagerBuildingDamage* Entry=Damage->FindDamage(Run->System,0,0,0);
    const auto& B=Run->Building;
    if(World->GetNetMode()==NM_Client)
    {
        if(Run->Stage==0)
        {
            if(Entry)return;
            if(!AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,0,Run->Building)||!AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,10,Run->SupportBuilding))
            {Fail(TEXT("REMOTE_BUILDING_INFO"));return;}
            Run->Before=City->VisiblePieceCount(0,0,0);Run->OtherBefore=City->VisiblePieceCount(0,0,1);
            Run->SupportBefore=City->VisiblePieceCount(0,0,10);
            if(Run->Before<=0||Run->OtherBefore<=0)return;
            Pass(TEXT("REMOTE_INTACT_BUILDING"));Next(Now,1);
        }
        else if(Run->Stage==1&&BreachCount(Entry)>=1&&Entry->BrokenGlassFloors==0&&City->FragmentCount(0,0,0)>0&&City->VisiblePieceCount(0,0,0)<Run->Before)
        {Pass(TEXT("REMOTE_LOCAL_GLASS_BREAK"));Next(Now,2);}
        else if(Run->Stage==2&&BreachCount(Entry)>=2&&AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)==B.FloorCount&&City->FragmentCount(0,0,0)>0)
        {Run->AfterOpening=City->VisiblePieceCount(0,0,0);Pass(TEXT("REMOTE_SHOT_OPENING_KEEPS_FLOORS"));Next(Now,3);}
        else if(Run->Stage==3&&Entry&&AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)<B.FloorCount&&City->VisiblePieceCount(0,0,0)<Run->AfterOpening)
        {Run->AfterPartial=City->VisiblePieceCount(0,0,0);Pass(TEXT("REMOTE_WALL_LOSS_COLLAPSE"));Next(Now,4);}
        else if(Run->Stage==4&&Entry&&Entry->Integrity==450&&AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)==0&&City->VisiblePieceCount(0,0,0)<=Run->AfterPartial)
        {
            if(City->VisiblePieceCount(0,0,1)!=Run->OtherBefore){Fail(TEXT("REMOTE_UNRELATED_BUILDING"));return;}
            if(Damage->DamageBuilding(Run->System,0,0,1,200,Pawn->GetActorLocation(),PC)||Damage->FindDamage(Run->System,0,0,1))
            {Fail(TEXT("REMOTE_DESTRUCTION_MUTATION"));return;}
            int32 Fragments=0;for(TActorIterator<AVoyagerDebris> It(World);It;++It)
            {
                if(!It->Body||It->Body->IsSimulatingPhysics()||It->Body->GetCollisionEnabled()!=ECollisionEnabled::NoCollision)
                {Fail(TEXT("REMOTE_DEBRIS_SIMULATES_OR_COLLIDES"));return;}
                ++Fragments;
            }
            if(Fragments<1){Fail(TEXT("REMOTE_DEBRIS_MISSING"));return;}
            Pass(TEXT("REMOTE_FULL_COLLAPSE"));Pass(TEXT("REMOTE_DESTRUCTION_AUTHORITY_GUARD"));Pass(TEXT("REMOTE_DEBRIS_PRESENT"));
            Pass(TEXT("REMOTE_DEBRIS_IS_PRESENTATION_ONLY"));
            Next(Now,5);
        }
        else if(Run->Stage==5)
        {
            const auto* Local=Damage->FindDamage(Run->System,0,0,10);const auto& S=Run->SupportBuilding;
            if(!Local||Local->Integrity!=600||Local->CollapsedFromFloor!=1||Run->RecycledPoseChecks<12)return;
            if(Local->SupportDamage.Num()!=72||Local->SupportDamage[4]<18000||Local->SupportDamage[6]<18000||Local->SupportDamage[7]<18000||BreachCount(Local)!=3)
            {Fail(TEXT("REMOTE_SUPPORT_DELTA_CONTENTS"));return;}
            Run->SupportPartial=City->VisiblePieceCount(0,0,10);FHitResult Hit;
            if(Run->SupportPartial>=Run->SupportBefore||TraceWall(World,S,S.FloorHeight+60,Hit))return;
            Pass(TEXT("REMOTE_RECYCLED_FRAGMENTS_SNAP_TO_REPLICATED_POSES"));
            Pass(TEXT("REMOTE_SUPPORT_DELTAS_AND_PARTIAL_COLLAPSE"));Next(Now,6);
        }
        else if(Run->Stage==6)
        {
            const auto* Local=Damage->FindDamage(Run->System,0,0,10);const auto& S=Run->SupportBuilding;
            if(!Local||Local->Integrity!=100||Local->CollapsedFromFloor!=0)return;
            if(Local->SupportDamage.Num()!=72||Local->SupportDamage[0]<18000||Local->SupportDamage[1]<18000)
            {Fail(TEXT("REMOTE_GROUND_SUPPORT_DELTAS"));return;}
            FHitResult Hit;if(City->VisiblePieceCount(0,0,10)>=Run->SupportPartial||TraceWall(World,S,60,Hit))return;
            if(Damage->BlastBuilding(Run->System,0,0,10,100,S.Floor,2000,PC)||Local->Integrity!=100)
            {Fail(TEXT("REMOTE_LOCAL_SUPPORT_MUTATION"));return;}
            Pass(TEXT("REMOTE_SUPPORT_LOSS_REMOVES_GROUND_STOREY"));Pass(TEXT("REMOTE_LOCAL_SUPPORT_AUTHORITY_GUARD"));
            Run->Finished=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT CLIENT COMPLETE PASS recycled_poses=%d"),Run->RecycledPoseChecks);FPlatformMisc::RequestExit(false);
        }
        return;
    }
    const double TopWall=(B.FloorCount-1)*B.FloorHeight+60;
    switch(Run->Stage)
    {
    case 0:
        if(!AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,0,Run->Building)||!AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,1,Run->Other)||Run->Building.FloorCount<3)
        {Fail(TEXT("BUILDING_LAYOUT"));return;}
        if(Entry){Fail(TEXT("DIRTY_AUDIT_WORLD"));return;}
        Run->Before=City->VisiblePieceCount(0,0,0);Run->OtherBefore=City->VisiblePieceCount(0,0,1);
        if(Run->Before<20||Run->OtherBefore<20)return;
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerLargeArchive")))
        {
            // Mirror a long expedition without ever reading the player's own slot.
            auto* Life=AVoyagerCityLife::Find(World);
            if(!Life||!Life->IsReady())return;
            auto* Base=NewObject<UVoyagerSave>();
            Life->SaveTo(Base);
            if(Base->CityArchives.Num()!=(Run->System==Voyager::HomeSystem?16:15)){Fail(TEXT("ARCHIVE_FIXTURE"));return;}
            Run->Retained.Reset(NewObject<UVoyagerSave>());
            int64 Chars=0;
            for(int32 I=0;Chars<65000000 && I<600;++I)
            {
                auto& Copy=Run->Retained->CityArchives.Add_GetRef(Base->CityArchives[I%15]);
                Copy.System=Run->System+1+I/15;
                Chars+=Copy.PackedState.Len();
            }
            if(Chars<65000000){Fail(TEXT("ARCHIVE_SIZE"));return;}
            Run->Retained->CityResidentLocations=Base->CityResidentLocations;
            Run->Retained->WrittenSchema=9;
            TArray<uint8> Legacy;
            const double Begin=FPlatformTime::Seconds();
            if(!UGameplayStatics::SaveGameToMemory(Run->Retained.Get(),Legacy)){Fail(TEXT("ARCHIVE_BASELINE"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION LEGACY bytes=%d serialize_gt_ms=%.3f"),Legacy.Num(),(FPlatformTime::Seconds()-Begin)*1000.);
            auto* Loaded=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromMemory(Legacy));
            if(!Loaded||Loaded->CityArchives.Num()!=Run->Retained->CityArchives.Num()){Fail(TEXT("ARCHIVE_IMPORT"));return;}
            Life->RestoreFrom(Loaded);
        }
        PlaceCamera(Pawn);Pass(TEXT("INTACT_BUILDINGS_READY"));Next(Now,1);return;
    case 1:
        if(Elapsed<1.2)return;Capture(TEXT("Intact"));Next(Now,2);return;
    case 2:
    {
        if(Elapsed<(World->GetNetMode()==NM_ListenServer?12.0:1.2))return;
        if(Damage->DamageBuilding(Run->System,0,0,0,-1,B.Floor,nullptr)||Damage->DamageBuilding(Run->System,0,0,60,100,B.Floor,nullptr)||
            Damage->DamageBuilding(Run->System,0,0,0,80,B.Floor+B.Forward*(B.Width*.5+1500),nullptr)||Damage->FindDamage(Run->System,0,0,0))
        {Fail(TEXT("INVALID_DAMAGE"));return;}Pass(TEXT("INVALID_BUILDING_DAMAGE_REJECTED"));
        if(!TraceWall(World,B,215,Run->GlassHit)||!Resolved(Run->GlassHit,0)||!Run->GlassHit.GetComponent()->ComponentHasTag(TEXT("VoyagerGlass")))
        {Fail(TEXT("REAL_GLASS_TRACE"));return;}Pass(TEXT("REAL_TRACE_RESOLVES_WINDOW"));
        if(!TraceWall(World,B,TopWall,Run->WallHit)||!Resolved(Run->WallHit,0)||Run->WallHit.GetComponent()->ComponentHasTag(TEXT("VoyagerGlass")))
        {Fail(TEXT("REAL_UPPER_WALL_TRACE"));return;}Pass(TEXT("REAL_TRACE_RESOLVES_UPPER_WALL"));
        if(!Damage->DamageHit(Run->GlassHit,34,nullptr)){Fail(TEXT("GLASS_DAMAGE_PATH"));return;}
        LogCost(TEXT("glass_hit"),Damage,City);
        // The city's first damage also lists and measures that building's pieces and creates its first
        // fragment component; it too must fit the frame's 5.6 ms spike headroom.
        if(Damage->LastPresentMilliseconds()+Damage->LastEmitMilliseconds()>5.6){Fail(TEXT("FIRST_HIT_COST"));return;}
        Pass(TEXT("FIRST_HIT_IN_A_CITY_WITHIN_FRAME_HEADROOM"));
        if(Damage->LastFragmentChunks()<1){Fail(TEXT("GLASS_SHARDS_FROM_PANE"));return;}Pass(TEXT("GLASS_SHARDS_COME_FROM_THE_BROKEN_PANE"));
        for(TActorIterator<AVoyagerDebris> It(World);It;++It)if(It->Body&&It->Body->IsSimulatingPhysics())Run->DebrisPositions.Add(*It,It->GetActorLocation());
        if(Run->DebrisPositions.IsEmpty()){Fail(TEXT("NATIVE_CHAOS_BODY"));return;}Pass(TEXT("NATIVE_CHAOS_BODIES_SIMULATE"));
        if(!CheckDebrisMaterials(World,false)){Fail(TEXT("GLASS_MASS_AND_CONTACT"));return;}
        Pass(TEXT("GLASS_NATIVE_MASS_FRICTION_AND_DAMPING"));Next(Now,3);return;
    }
    case 3:
    {
        if(Elapsed<1.2)return;
        Run->AfterGlass=City->VisiblePieceCount(0,0,0);
        if(!Entry||Entry->Integrity!=1200||Entry->BrokenGlassFloors!=0||BreachCount(Entry)!=1||!Entry->SupportDamage.IsEmpty()||
            AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)!=B.FloorCount||Run->AfterGlass>=Run->Before||City->FragmentCount(0,0,0)<1)
        {Fail(TEXT("GLASS_PRESENTATION"));return;}
        FHitResult Hit;if(TraceWall(World,B,215,Hit)){Fail(TEXT("GLASS_COLLISION_REMAINS"));return;}
        // A different pane of the same storey, and the same wall, still stands.
        double OtherFraction=-.30;
        if(FMath::Abs(FacadeAlong(B,215,OtherFraction)-FacadeAlong(B,215))<400)OtherFraction=.45;
        if(!TraceWall(World,B,215,Hit,OtherFraction)||!Hit.GetComponent()->ComponentHasTag(TEXT("VoyagerGlass"))||!Resolved(Hit,0))
        {Fail(TEXT("GLASS_BREAK_NOT_LOCAL"));return;}
        // Firing into the broken pane again widens that break rather than doing nothing.
        if(!Damage->DamageBuilding(Run->System,0,0,0,34,Run->GlassHit.ImpactPoint,nullptr,true)){Fail(TEXT("REPEATED_WINDOW_DAMAGE"));return;}
        Entry=Damage->FindDamage(Run->System,0,0,0);
        if(BreachCount(Entry)!=1||(Entry->Breaches[3]&0x7fff)!=134){Fail(TEXT("REPEATED_WINDOW_WIDENING"));return;}
        Pass(TEXT("LOCAL_GLASS_BREAK_REMOVES_PANE_COLLISION"));Pass(TEXT("LOCAL_GLASS_BREAK_KEEPS_OTHER_PANES"));Pass(TEXT("REPEATED_GLASS_HIT_WIDENS_THE_BREAK"));
        bool Moved=false;for(const auto& Pair:Run->DebrisPositions)if(Pair.Key.IsValid()&&FVector::DistSquared(Pair.Key->GetActorLocation(),Pair.Value)>25.f){Moved=true;break;}
        if(!Moved){Fail(TEXT("CHAOS_DEBRIS_STATIC"));return;}Pass(TEXT("CHAOS_DEBRIS_ACTUALLY_MOVES"));
        Capture(TEXT("GlassBroken"));Next(Now,4);return;
    }
    case 4:
        if(Elapsed<1.2)return;
        // One real weapon shot at the top storey's wall.
        if(!Damage->DamageHit(Run->WallHit,80,nullptr)){Fail(TEXT("STRUCTURE_DAMAGE_PATH"));return;}
        LogCost(TEXT("wall_shot"),Damage,City);
        if(Damage->LastFragmentChunks()<1||Damage->LastCollapseBodies()!=0){Fail(TEXT("WALL_CHUNKS_FROM_OPENING"));return;}
        Pass(TEXT("WALL_CHUNKS_BREAK_FROM_THE_OPENING"));
        if(!CheckDebrisMaterials(World,true)){Fail(TEXT("CONCRETE_MASS_AND_CONTACT"));return;}
        Pass(TEXT("MATERIAL_AWARE_CHAOS_RESPONSE_AND_MASS"));
        Next(Now,5);return;
    case 5:
    {
        if(Elapsed<1.2)return;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION WALL FRAMES count=%d peak_ms=%.3f over_50ms=%d"),Run->WallFrames,Run->PeakWallFrameMs,Run->WallOver50);
        Run->AfterOpening=City->VisiblePieceCount(0,0,0);FHitResult Hit;
        if(!Entry||Entry->Integrity!=1200||BreachCount(Entry)!=2||!Entry->SupportDamage.IsEmpty()||
            AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)!=B.FloorCount||Run->AfterOpening>=Run->AfterGlass)
        {Fail(TEXT("SHOT_OPENING"));return;}
        Pass(TEXT("SHOT_OPENS_A_LOCAL_HOLE_WITHOUT_REMOVING_FLOORS"));
        if(TraceWall(World,B,TopWall,Hit)){Fail(TEXT("SHOT_OPENING_COLLISION_REMAINS"));return;}
        Pass(TEXT("SHOT_OPENING_REMOVES_LOCAL_COLLISION"));
        if(!TraceWall(World,B,TopWall,Hit,.17,90)||!Resolved(Hit,0)){Fail(TEXT("OPENING_RIM_FRAGMENTS"));return;}
        Pass(TEXT("OPENING_RIM_KEEPS_COLLISION_AND_RESOLVES_TO_BUILDING"));
        if(City->VisiblePieceCount(0,0,1)!=Run->OtherBefore||!TraceWall(World,Run->Other,60,Hit)||!Resolved(Hit,1))
        {Fail(TEXT("UNRELATED_BUILDING_CHANGED"));return;}Pass(TEXT("OTHER_BUILDING_REMAINS_INTACT"));
        Next(Now,6);return;
    }
    case 6:
    {
        if(Elapsed<1.2)return;
        // Repeated fire at one spot widens that opening up to its reviewed limit.
        const FVector Point=Run->WallHit.ImpactPoint;int32 Widened=0;double MaxPresent=0;
        for(int32 Shot=0;Shot<24;++Shot)if(Damage->DamageBuilding(Run->System,0,0,0,80,Point,nullptr)){++Widened;MaxPresent=FMath::Max(MaxPresent,Damage->LastPresentMilliseconds());}
        LogCost(TEXT("widening_shots"),Damage,City,MaxPresent);
        Entry=Damage->FindDamage(Run->System,0,0,0);FHitResult Hit;
        if(!Entry||BreachCount(Entry)!=2||Widened!=16||(Entry->Breaches[lc::StructureBreachFields+3]&0x7fff)!=260||
            AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)!=B.FloorCount)
        {UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT widened=%d breaches=%d"),Widened,BreachCount(Entry));Fail(TEXT("WIDENING_OPENING"));return;}
        Pass(TEXT("REPEATED_FIRE_WIDENS_ONE_OPENING_TO_ITS_LIMIT"));
        Next(Now,60);return;
    }
    case 60:
    {
        if(Elapsed<1.2)return;FHitResult Hit;
        if(TraceWall(World,B,TopWall,Hit,.17,180)){Fail(TEXT("WIDENED_OPENING_COLLISION"));return;}
        Pass(TEXT("WIDENED_OPENING_CLEARS_COLLISION"));
        // The capture resolves at the end of this frame; open the next storey on a later one.
        Capture(TEXT("WallOpening"));Next(Now,7);return;
    }
    case 7:
    {
        if(Elapsed<.4)return;
        // Open the storey below the top one face by face. It must fail from lost wall area
        // alone, and only that storey and those above it may fall.
        Run->CollapseFloor=B.FloorCount-2;
        const double Low=Run->CollapseFloor*B.FloorHeight+120,High=Run->CollapseFloor*B.FloorHeight+360;
        TArray<FVector> Points;
        for(double Y=-B.Depth*.5+150;Y<=B.Depth*.5-100;Y+=300)for(double Z:{Low,High})Points.Add(B.Floor-B.Forward*(B.Width*.5+20)+B.Right*Y+B.Up*Z);
        for(double X=-B.Width*.5+150;X<=B.Width*.5-100;X+=300)for(double Z:{Low,High})Points.Add(B.Floor+B.Right*(B.Depth*.5+20)+B.Forward*X+B.Up*Z);
        int32 Opened=0,CollapseBodies=0;double MaxPresent=0;
        for(const FVector& Point:Points)
        {
            if(!Damage->DamageBuilding(Run->System,0,0,0,1200,Point,nullptr))continue;
            ++Opened;MaxPresent=FMath::Max(MaxPresent,Damage->LastPresentMilliseconds());
            Entry=Damage->FindDamage(Run->System,0,0,0);
            if(AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)<B.FloorCount){CollapseBodies=Damage->LastCollapseBodies();break;}
        }
        Entry=Damage->FindDamage(Run->System,0,0,0);LogCost(TEXT("wall_loss_collapse"),Damage,City,MaxPresent);
        const int32 Standing=AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount);
        const int32 Fragments=Damage->LastFragmentShower();
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT WALL LOSS opened=%d standing=%d expected=%d collapse_bodies=%d fragments=%d debris=%d active=%d"),
            Opened,Standing,Run->CollapseFloor,CollapseBodies,Fragments,Damage->DebrisCount(),Damage->ActiveDebrisCount());
        if(!Entry||Standing!=Run->CollapseFloor||!Entry->SupportDamage.IsEmpty()||Entry->Integrity!=1200)
        {Fail(TEXT("WALL_LOSS_COLLAPSE"));return;}
        Pass(TEXT("WALL_LOSS_COLLAPSES_ONLY_THE_OPENED_STOREY_AND_ABOVE"));
        if(CollapseBodies<8||Damage->DebrisCount()>AVoyagerDestruction::MaxDebrisBodies()){Fail(TEXT("COLLAPSE_SECTIONS"));return;}
        Pass(TEXT("FALLEN_STOREYS_BECOME_BOUNDED_CHAOS_SECTIONS"));
        // The cheap tier rides along with the bodies: instances, no collision, no authority.
        if(Fragments<=0){Fail(TEXT("COLLAPSE_FRAGMENT_SHOWER"));return;}
        Pass(TEXT("COLLAPSE_ALSO_THROWS_A_COSMETIC_FRAGMENT_SHOWER"));
        // The pool warms a few bodies a tick from world start, so how full it is by this step
        // depends on how long the earlier steps took. Report it rather than gate on it; the
        // bound itself is gated at DEBRIS_BOUND below, once the pool has certainly filled.
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT POOL pooled=%d active=%d cap=%d"),
            Damage->DebrisCount(),Damage->ActiveDebrisCount(),AVoyagerDestruction::MaxDebrisBodies());
        Next(Now,8);return;
    }
    case 8:
    {
        if(Elapsed<1.0)return;
        if(Elapsed<2.4){if(Elapsed<1.4)Capture(TEXT("Collapse"));return;}
        Run->AfterPartial=City->VisiblePieceCount(0,0,0);FHitResult Hit;
        if(Run->AfterPartial>=Run->AfterOpening){Fail(TEXT("PARTIAL_COLLAPSE_PIECES"));return;}
        if(TraceWall(World,B,TopWall,Hit)){Fail(TEXT("REMOVED_UPPER_WALL_COLLISION"));return;}
        if(!TraceWall(World,B,60,Hit)||!Resolved(Hit,0)){Fail(TEXT("LOWER_STOREY_COLLISION"));return;}
        Pass(TEXT("COLLAPSED_UPPER_STOREY_HAS_NO_COLLISION"));Pass(TEXT("STANDING_STOREYS_KEEP_COLLISION"));
        // D-066: blocks dropped on the ruin's top slab must rest there, freeze on it, and fall when
        // the rest of the building goes from under them.
        if(!DropTestPieces(World,Damage,B)){Fail(TEXT("TEST_PIECES_ON_RUIN"));return;}
        Next(Now,80);return;
    }
    case 80:
    {
        if(!Run->bFragmentsChecked)
        {
            // D-066: the collapse's fragments settle within seconds, and every one lies on something.
            int32 Moving=0;
            if(ShowersNear(World,B.Floor,&Moving)<1){Fail(TEXT("COLLAPSE_FRAGMENTS_MISSING"));return;}
            if(Moving>0)
            {
                // Fragments normally settle within about three seconds; say what is still flying.
                if(Elapsed>3.0&&!Run->bLoggedMoving){Run->bLoggedMoving=true;LogMoving(World,B.Floor);}
                if(Elapsed>10.0){LogMoving(World,B.Floor);Fail(TEXT("COLLAPSE_FRAGMENTS_NEVER_SETTLE"));}
                return;
            }
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT FRAGMENTS SETTLED event=collapse after_s=%.1f"),Elapsed+2.4);
            if(!FragmentsRest(World,B.Floor,TEXT("collapse"))){Fail(TEXT("COLLAPSE_FRAGMENTS_REST_IN_THE_AIR"));return;}
            Pass(TEXT("COLLAPSE_FRAGMENTS_REST_ON_SURFACES"));Run->bFragmentsChecked=true;
            // The settled fragments on camera; the ground blast waits for a later poll.
            Capture(TEXT("FragmentsSettled"));return;
        }
        // The dropped blocks freeze once they have lain still on the slab for a moment.
        int32 Tracked=0,Frozen=0;TestPieceState(Tracked,Frozen);
        if(Tracked<1){Fail(TEXT("TEST_PIECES_RECYCLED"));return;}
        if(Frozen<Tracked){if(Elapsed>12.0)Fail(TEXT("TEST_PIECES_NEVER_FREEZE"));return;}
        int32 FrozenBodies=0;
        if(!FrozenDebrisRests(World,B,FrozenBodies)||FrozenBodies<Tracked){Fail(TEXT("FROZEN_DEBRIS_IN_THE_AIR"));return;}
        Pass(TEXT("RESTING_DEBRIS_IS_SUPPORTED"));
        // A charge at the ground-floor structural core loads all four regions.
        // A single facade charge correctly leaves redundant supports standing.
        if(!Damage->BlastBuilding(Run->System,0,0,0,750,B.Floor+B.Up*120,2200,nullptr))
        {Fail(TEXT("GROUND_BLAST"));return;}
        LogCost(TEXT("ground_blast_collapse"),Damage,City);
        // Their slab has just gone: they simulate again in the same frame, not when they time out.
        TestPieceState(Tracked,Frozen);
        if(Tracked<1||Frozen>0){UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT test_pieces=%d frozen=%d"),Tracked,Frozen);Fail(TEXT("FROZEN_DEBRIS_STAYS_WHEN_ITS_SUPPORT_FALLS"));return;}
        Pass(TEXT("FROZEN_DEBRIS_WAKES_WHEN_ITS_SUPPORT_FALLS"));
        Next(Now,9);return;
    }
    case 9:
    {
        if(Elapsed<3.0)return;
        Run->AfterFull=City->VisiblePieceCount(0,0,0);
        if(!Entry||Entry->Integrity!=450||AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)!=0||Run->AfterFull<=0||Run->AfterFull>=Run->AfterPartial)
        {Fail(TEXT("FINAL_COLLAPSE"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION COLLAPSE FRAMES count=%d peak_ms=%.3f over_50ms=%d"),Run->CollapseFrames,Run->PeakCollapseMs,Run->CollapseOver50);
        Pass(TEXT("GROUND_BLAST_BRINGS_DOWN_THE_REST"));Pass(TEXT("FULL_COLLAPSE_PERSISTS_FOUNDATION"));
        // The fallen storeys leave a lasting heap with collision where the building stood (D-050).
        City->PresentRubbleNow();
        if(City->RubbleInstanceCount(0,0,0)<12){Fail(TEXT("RUBBLE_PILE_MISSING"));return;}
        {
            // The heap is seeded, so a single line may pass between boxes; the footprint must hold
            // rubble collision somewhere, and only the settlement's own components are queried.
            FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerRubbleOverlap),false,Pawn);
            for(TActorIterator<AActor> It(World);It;++It)if(!Cast<AVoyagerSettlement>(*It))Query.AddIgnoredActor(*It);
            TArray<FOverlapResult> Overlaps;bool bRubble=false;
            World->OverlapMultiByChannel(Overlaps,B.Floor+B.Up*160,B.Rotation,ECC_Visibility,FCollisionShape::MakeBox(FVector(B.Width*.5,B.Depth*.5,150)),Query);
            for(const FOverlapResult& Overlap:Overlaps)if(Overlap.GetComponent()&&Overlap.GetComponent()->GetName().Contains(TEXT("Rubble"))){bRubble=true;break;}
            if(!bRubble){UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT rubble overlaps=%d instances=%d"),Overlaps.Num(),City->RubbleInstanceCount(0,0,0));Fail(TEXT("RUBBLE_PILE_COLLISION"));return;}
        }
        Pass(TEXT("COLLAPSE_LEAVES_A_RUBBLE_PILE_WITH_COLLISION"));
        {
            // D-066: the heap is stacked, not scattered through the air above the plot.
            int32 Boxes=0;
            if(!RubbleRests(World,City,0,B.Up,Boxes,&B)){Fail(TEXT("RUBBLE_HEAP_BOXES_IN_THE_AIR"));return;}
            Pass(TEXT("RUBBLE_HEAP_BOXES_REST_ON_SUPPORT"));
            // The blocks that lay on the ruin's top slab came down with it.
            const auto* SerialProperty=FindFProperty<FUInt16Property>(AVoyagerDebris::StaticClass(),TEXT("PieceSerial"));
            int32 Tracked=0;
            for(const auto& Piece:Run->TestPieces)
            {
                AVoyagerDebris* Body=Piece.Key.Get();
                if(!SerialProperty||!Body||!Body->IsPieceActive()||SerialProperty->GetPropertyValue_InContainer(Body)!=Piece.Value)continue;
                ++Tracked;const double Height=FVector::DotProduct(Body->GetActorLocation()-B.Floor,B.Up);
                if(Height>Run->RuinCap-150.)
                {UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT test piece height_cm=%.1f ruin_cap_cm=%.1f"),Height,Run->RuinCap);Fail(TEXT("WOKEN_DEBRIS_STAYS_UP"));return;}
            }
            if(Tracked<1){Fail(TEXT("TEST_PIECES_RECYCLED_BEFORE_LANDING"));return;}
            Pass(TEXT("WOKEN_DEBRIS_FALLS_WITH_THE_RUIN"));
        }
        Capture(TEXT("Rubble"));
        Next(Now,10);return;
    }
    case 10:
    {
        // Screenshot requests resolve at end of frame. Keep the visual record of
        // real collapse separate from the synthetic airborne pool stress fixture.
        if(Elapsed<.4)return;
        Damage->EmitDebris(B.Floor+B.Up*(B.Height+1200),B.Up,Run->System,0,AVoyagerDestruction::MaxDebrisBodies()+104);
        if(Damage->DebrisCount()!=AVoyagerDestruction::MaxDebrisBodies()){Fail(TEXT("DEBRIS_BOUND"));return;}
        Run->PoolPositions.Reset();for(TActorIterator<AVoyagerDebris> It(World);It;++It)Run->PoolPositions.Add(*It,It->GetActorLocation());
        Next(Now,11);return;
    }
    case 11:
    {
        // Hold the full pool across several server updates so a peer can observe
        // its original serials and then the actual replicated reuse event.
        if(Elapsed<1.2)return;
        // Reuse is counted by each body's replicated generation, not by how far it moved:
        // overlapping stress bodies can already have been thrown near the recycling point.
        const auto* SerialProperty=FindFProperty<FUInt16Property>(AVoyagerDebris::StaticClass(),TEXT("PieceSerial"));
        if(!SerialProperty){Fail(TEXT("DEBRIS_SERIAL_PROPERTY"));return;}
        TMap<TWeakObjectPtr<AVoyagerDebris>,uint16> Serials;
        for(TActorIterator<AVoyagerDebris> It(World);It;++It)
        {
            if(!Run->PoolPositions.Contains(*It)){Fail(TEXT("DEBRIS_POOL_CHANGED_DURING_HOLD"));return;}
            Serials.Add(*It,SerialProperty->GetPropertyValue_InContainer(*It));
        }
        Damage->EmitDebris(B.Floor,B.Up,Run->System,0,12);
        if(Damage->DebrisCount()!=AVoyagerDestruction::MaxDebrisBodies()){Fail(TEXT("DEBRIS_BOUND_EXCEEDED"));return;}Pass(TEXT("DEBRIS_HARD_LIMIT"));
        int32 Reused=0,Existing=0;
        for(TActorIterator<AVoyagerDebris> It(World);It;++It)
        {
            const auto* Old=Serials.Find(*It);if(!Old){Fail(TEXT("DEBRIS_POOL_ALLOCATES_AT_CAP"));return;}
            ++Existing;if(SerialProperty->GetPropertyValue_InContainer(*It)!=*Old)++Reused;
        }
        if(Existing!=AVoyagerDestruction::MaxDebrisBodies()||Reused!=12)
        {UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT pool existing=%d reused=%d"),Existing,Reused);Fail(TEXT("DEBRIS_POOL_DOES_NOT_RECYCLE"));return;}
        Pass(TEXT("CHAOS_POOL_REUSES_BODIES_WITHOUT_ACTOR_GROWTH"));
        PC->ServerSave();Next(Now,12);return;
    }
    case 12:
    {
        if(Elapsed<1.2)return;
        Run->Saved.Reset(Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Destruction"),0)));
        if(!Run->Saved.IsValid()){Fail(TEXT("DAMAGE_SAVE_MISSING"));return;}
        if(Run->Retained.IsValid())
        {
            const auto& Expected=Run->Retained->CityArchives;
            const auto& Seen=Run->Saved->CityArchives;
            if(Run->Saved->bInvalidCityPayload||Seen.Num()!=Expected.Num()+15){Fail(TEXT("ARCHIVE_COUNT"));return;}
            for(int32 I=0;I<Expected.Num();++I)
                if(Seen[I].System!=Expected[I].System || Seen[I].Planet!=Expected[I].Planet ||
                    Seen[I].Site!=Expected[I].Site || Seen[I].PackedState!=Expected[I].PackedState)
                {Fail(TEXT("ARCHIVE_MISMATCH"));return;}
            Pass(TEXT("LARGE_ARCHIVE_DAMAGE_ROUND_TRIP"));
        }
        int32 Matching=0;
        for(const auto& D:Run->Saved->BuildingDamage)
            if(D.Matches(Run->System,0,0,0)&&D.Integrity==450&&D.CollapsedFromFloor==0&&Entry&&D.Breaches==Entry->Breaches&&!D.Breaches.IsEmpty())++Matching;
        // The marker must come back from the file itself, not from the class default.
        if(Matching!=1||Run->Saved->WrittenSchema!=UVoyagerSave::CurrentSchema||Run->Saved->Schema()<AVoyagerDestruction::LocalOpeningSaveVersion)
        {Fail(TEXT("DAMAGE_SAVE_CONTENTS"));return;}
        Pass(TEXT("BUILDING_DAMAGE_AND_OPENINGS_WRITTEN_TO_DISK"));
        auto Empty=NewObject<UVoyagerSave>();Damage->RestoreFrom(Empty);Next(Now,13);return;
    }
    case 13:
    {
        if(Elapsed<1.2)return;FHitResult Hit;
        if(Damage->FindDamage(Run->System,0,0,0)||City->VisiblePieceCount(0,0,0)!=Run->Before||City->FragmentCount(0,0,0)!=0||
            !TraceWall(World,B,TopWall,Hit)||!Resolved(Hit,0)||!TraceWall(World,B,215,Hit)||!Hit.GetComponent()->ComponentHasTag(TEXT("VoyagerGlass")))
        {Fail(TEXT("RESTORE_CLEARS_OLD_STATE"));return;}Pass(TEXT("CLEAN_RESTORE_REBUILDS_INTACT_COLLISION"));
        Damage->RestoreFrom(Run->Saved.Get());Next(Now,14);return;
    }
    case 14:
    {
        if(Elapsed<1.2)return;FHitResult Hit;
        Entry=Damage->FindDamage(Run->System,0,0,0);
        auto RoundTrip=NewObject<UVoyagerSave>();Damage->SaveTo(RoundTrip);
        if(!Entry||Entry->Integrity!=450||BreachCount(Entry)<1||RoundTrip->BuildingDamage.Num()!=Run->Saved->BuildingDamage.Num()||
            City->VisiblePieceCount(0,0,0)!=Run->AfterFull||TraceWall(World,B,TopWall,Hit))
        {Fail(TEXT("DISK_DAMAGE_RESTORE"));return;}Pass(TEXT("DISK_RESTORE_REAPPLIES_DAMAGE_AND_COLLISION"));
        auto PS=PC->GetPlayerState<AVoyagerPlayerState>();
        if(!PS){Fail(TEXT("CHARGE_PLAYER_STATE"));return;}
        const int32 BeforeCharges=PS->ItemCount(EVoyagerItem::DemolitionCharge);
        if(!PS->AddItem(EVoyagerItem::DemolitionCharge,1)){Fail(TEXT("CHARGE_FIXTURE_INVENTORY"));return;}
        const auto& O=Run->Other;
        const FVector Candidate=O.Floor+O.Forward*(O.Width*.5+850)+O.Right*(O.Depth*.17);
        const FVector Up=Voyager::SurfaceNormal(Run->System,0,Candidate);
        const FVector At=Voyager::SurfacePoint(Run->System,0,Up,115);
        Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-Up);
        Pawn->SetActorLocationAndRotation(At,Voyager::TangentRotation(Up,-O.Forward),false,nullptr,ETeleportType::TeleportPhysics);
        Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
        PC->SetControlRotation((O.Floor+O.Forward*(O.Width*.5)+O.Right*(O.Depth*.17)+O.Up*395-Pawn->GetPawnViewLocation()).Rotation());
        PC->ServerSurvivalAction(7);
        for(TActorIterator<AVoyagerDemolitionCharge> It(World);It;++It)if(It->GetOwner()==PC){Run->Charge=*It;break;}
        if(!Run->Charge.IsValid()||PS->ItemCount(EVoyagerItem::DemolitionCharge)!=BeforeCharges||Damage->FindDamage(Run->System,0,0,1))
        {Fail(TEXT("NORMAL_CHARGE_PLACEMENT"));return;}
        Pass(TEXT("BACKPACK_ACTION_PLACES_AND_CONSUMES_CHARGE"));
        PlaceCamera(Pawn);Next(Now,15);return;
    }
    case 15:
        if(Elapsed<1.0)return;
        if(!Run->Charge.IsValid()||Damage->FindDamage(Run->System,0,0,1)){Fail(TEXT("CHARGE_FUSE_TOO_SHORT"));return;}
        Pass(TEXT("ARMED_CHARGE_OBSERVES_FUSE"));Next(Now,16);return;
    case 16:
    {
        if(Elapsed<2.8)return;
        const auto Blasted=Damage->FindDamage(Run->System,0,0,1);
        // A contact charge may bring the whole building down, which releases every opening.
        const bool bStillStanding=Blasted&&AVoyagerDestruction::SurvivingFloors(Blasted,Run->Other.FloorCount)>0;
        if(Run->Charge.IsValid()||!Blasted||Blasted->Integrity!=450.f||(bStillStanding&&BreachCount(Blasted)<1)||Blasted->SupportDamage.IsEmpty()||Damage->DebrisCount()>AVoyagerDestruction::MaxDebrisBodies())
        {Fail(TEXT("TIMED_CHARGE_STRUCTURAL_DAMAGE"));return;}
        Pass(TEXT("TIMED_CHARGE_EXPLODES_AND_DAMAGES_REAL_BUILDING"));
        Next(Now,17);return;
    }
    case 17:
    {
        if(!AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,10,Run->SupportBuilding)||
            Run->SupportBuilding.FloorCount<3||Damage->FindDamage(Run->System,0,0,10))
        {Fail(TEXT("LOCAL_SUPPORT_FIXTURE"));return;}
        Run->SupportBefore=City->VisiblePieceCount(0,0,10);
        if(Run->SupportBefore<20){Fail(TEXT("LOCAL_SUPPORT_GEOMETRY"));return;}
        const auto& S=Run->SupportBuilding;
        if(!Damage->DamageBuilding(Run->System,0,0,10,34,S.Floor+S.Up*215,nullptr,true)||
            !Damage->BlastBuilding(Run->System,0,0,10,300,CornerCharge(S,-1,S.FloorHeight+60),1800,nullptr))
        {Fail(TEXT("FIRST_LOCAL_SUPPORT"));return;}
        // D-066: that blast opened the wall a storey up without a collapse, which is where the old
        // shower left all its masonry in the air at the height of the opening.
        Run->BlastFragments=Damage->LastFragmentShower();
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT BLAST SHOWER fragments=%d camera_distance_m=%.1f"),Run->BlastFragments,
            FVector::Dist(Pawn->GetActorLocation(),S.Floor)*.01);
        const auto* First=Damage->FindDamage(Run->System,0,0,10);
        if(!First||First->Integrity!=900||First->SupportDamage.Num()!=72||First->SupportDamage[4]<18000||First->SupportDamage[5]>=18000||
            AVoyagerDestruction::SurvivingFloors(First,S.FloorCount)!=S.FloorCount)
        {Fail(TEXT("SINGLE_SUPPORT_REDUNDANCY"));return;}
        Pass(TEXT("ONE_FAILED_SUPPORT_RETAINS_STOREYS"));
        if(!Damage->BlastBuilding(Run->System,0,0,10,300,S.Floor+S.Right*(S.Depth*.5+50)+S.Up*(S.FloorHeight+60),1800,nullptr))
        {Fail(TEXT("REAR_PAIR_OF_SUPPORTS"));return;}
        Next(Now,18);return;
    }
    case 18:
    {
        if(Elapsed<1.2)return;
        const auto& S=Run->SupportBuilding;const auto* Local=Damage->FindDamage(Run->System,0,0,10);
        if(!Local||Local->Integrity!=600||Local->SupportDamage.Num()!=72||Local->CollapsedFromFloor!=1||BreachCount(Local)!=3||
            Local->SupportDamage[4]<18000||Local->SupportDamage[6]<18000||Local->SupportDamage[7]<18000||
            AVoyagerDestruction::SurvivingFloors(Local,S.FloorCount)!=1||City->VisiblePieceCount(0,0,10)>=Run->SupportBefore)
        {Fail(TEXT("REGIONAL_SUPPORT_COLLAPSE"));return;}
        FHitResult Hit;
        if(TraceWall(World,S,S.FloorHeight+60,Hit)||!TraceWall(World,S,60,Hit))
        {Fail(TEXT("SUPPORT_COLLAPSE_COLLISION"));return;}
        Pass(TEXT("LOCAL_SUPPORT_LOSS_COLLAPSES_ONLY_UPPER_STOREYS"));
        Pass(TEXT("SUPPORT_COLLAPSE_UPDATES_REAL_COLLISION"));
        Next(Now,180);return;
    }
    case 180:
    {
        // D-066: the blast's masonry and the partial collapse's fragments all come to rest on
        // something: the apron, the ground, the ruin's top slab.
        int32 Moving=0;const int32 Showers=ShowersNear(World,Run->SupportBuilding.Floor,&Moving);
        if(Run->BlastFragments<=0||Showers<2)
        {UE_LOG(LogTemp,Error,TEXT("VOYAGER DESTRUCTION AUDIT blast_fragments=%d showers=%d"),Run->BlastFragments,Showers);Fail(TEXT("BLAST_FRAGMENTS_MISSING"));return;}
        if(Moving>0){if(Elapsed>10.0){LogMoving(World,Run->SupportBuilding.Floor);Fail(TEXT("BLAST_FRAGMENTS_NEVER_SETTLE"));}return;}
        if(!FragmentsRest(World,Run->SupportBuilding.Floor,TEXT("blast_and_partial_collapse"))){Fail(TEXT("BLAST_FRAGMENTS_REST_IN_THE_AIR"));return;}
        Pass(TEXT("BLAST_FRAGMENTS_REST_ON_SURFACES"));
        PC->ServerSave();Next(Now,19);return;
    }
    case 19:
    {
        if(Elapsed<1.2)return;
        Run->SupportSaved.Reset(Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Destruction"),0)));
        const auto* Saved=Run->SupportSaved.IsValid()?Run->SupportSaved->BuildingDamage.FindByPredicate([&](const auto& D){return D.Matches(Run->System,0,0,10);}):nullptr;
        if(!Saved||Saved->Integrity!=600||Saved->BrokenGlassFloors!=0||Saved->SupportDamage.Num()!=72||Saved->CollapsedFromFloor!=1||BreachCount(Saved)!=3)
        {Fail(TEXT("SUPPORT_DISK_SAVE"));return;}
        Pass(TEXT("SUPPORT_DELTAS_SAVED_TO_DISK"));
        auto Invalid=NewObject<UVoyagerSave>();Invalid->BuildingDamage=Run->SupportSaved->BuildingDamage;
        for(auto& D:Invalid->BuildingDamage)if(D.Matches(Run->System,0,0,10))D.SupportDamage.SetNum(71);
        Damage->RestoreFrom(Invalid);
        if(Damage->FindDamage(Run->System,0,0,10)||!Damage->FindDamage(Run->System,0,0,0))
        {Fail(TEXT("INVALID_SUPPORT_SAVE_ACCEPTED"));return;}
        Pass(TEXT("MALFORMED_SUPPORT_DELTA_REJECTED"));
        auto BadOpening=NewObject<UVoyagerSave>();BadOpening->BuildingDamage=Run->SupportSaved->BuildingDamage;
        for(auto& D:BadOpening->BuildingDamage)if(D.Matches(Run->System,0,0,10))D.Breaches.SetNum(D.Breaches.Num()-1);
        Damage->RestoreFrom(BadOpening);
        if(Damage->FindDamage(Run->System,0,0,10)||!Damage->FindDamage(Run->System,0,0,0))
        {Fail(TEXT("INVALID_OPENING_SAVE_ACCEPTED"));return;}
        Pass(TEXT("MALFORMED_OPENING_DELTA_REJECTED"));
        // A schema 5 file: no schema marker and no openings. Aggregate integrity then removed a third of the building.
        FVoyagerBuildingDamage Old;Old.System=Run->System;Old.Building=10;Old.Integrity=600;Old.BrokenGlassFloors=4u;
        auto Legacy=NewObject<UVoyagerSave>();Legacy->BuildingDamage.Add(Old);
        Damage->RestoreFrom(Legacy);const auto* OldRestored=Damage->FindDamage(Run->System,0,0,10);
        const int32 LegacyFloors=FMath::Max(1,Run->SupportBuilding.FloorCount*2/3);
        if(!OldRestored||!OldRestored->SupportDamage.IsEmpty()||!OldRestored->Breaches.IsEmpty()||OldRestored->Integrity!=600||OldRestored->BrokenGlassFloors!=4u||
            OldRestored->CollapsedFromFloor!=LegacyFloors||AVoyagerDestruction::SurvivingFloors(OldRestored,Run->SupportBuilding.FloorCount)!=LegacyFloors)
        {Fail(TEXT("LEGACY_SUPPORT_MIGRATION"));return;}
        Pass(TEXT("LEGACY_INTEGRITY_AND_GLASS_SAVE_PRESERVED"));
        auto CurrentSchema=NewObject<UVoyagerSave>();CurrentSchema->WrittenSchema=UVoyagerSave::CurrentSchema;CurrentSchema->BuildingDamage.Add(Old);
        Damage->RestoreFrom(CurrentSchema);const auto* Unfolded=Damage->FindDamage(Run->System,0,0,10);
        if(!Unfolded||AVoyagerDestruction::SurvivingFloors(Unfolded,Run->SupportBuilding.FloorCount)!=Run->SupportBuilding.FloorCount)
        {Fail(TEXT("CURRENT_SCHEMA_INTEGRITY_COLLAPSE"));return;}
        Pass(TEXT("CURRENT_SCHEMA_INTEGRITY_DOES_NOT_REMOVE_STOREYS"));
        {
            // A file from before the schema marker, written by schema 6: blasts loaded supports, the
            // fall released every opening and integrity reads empty. Its storeys must not be folded away.
            const int32 Floors=Run->SupportBuilding.FloorCount;
            FVoyagerBuildingDamage Blasted=Old;Blasted.Integrity=0;Blasted.BrokenGlassFloors=0;Blasted.CollapsedFromFloor=Floors-1;
            Blasted.SupportDamage.Init(5000,72);
            auto Unmarked=NewObject<UVoyagerSave>();Unmarked->BuildingDamage.Add(Blasted);
            Damage->RestoreFrom(Unmarked);const auto* Kept=Damage->FindDamage(Run->System,0,0,10);
            if(!Kept||Kept->SupportDamage.Num()!=72||AVoyagerDestruction::SurvivingFloors(Kept,Floors)!=Floors-1)
            {Fail(TEXT("UNMARKED_SUPPORT_RECORD_LOST_STOREYS"));return;}
            Pass(TEXT("UNMARKED_SUPPORT_RECORD_KEEPS_ITS_STOREYS"));
        }
        Damage->RestoreFrom(Run->SupportSaved.Get());Next(Now,20);return;
    }
    case 20:
    {
        if(Elapsed<1.2)return;
        const auto* Restored=Damage->FindDamage(Run->System,0,0,10);FHitResult Hit;
        if(!Restored||Restored->Integrity!=600||Restored->SupportDamage.Num()!=72||BreachCount(Restored)!=3||
            Restored->SupportDamage[4]<18000||Restored->SupportDamage[6]<18000||Restored->SupportDamage[7]<18000||Restored->CollapsedFromFloor!=1||
            AVoyagerDestruction::SurvivingFloors(Restored,Run->SupportBuilding.FloorCount)!=1||
            TraceWall(World,Run->SupportBuilding,Run->SupportBuilding.FloorHeight+60,Hit))
        {Fail(TEXT("SUPPORT_DISK_RESTORE"));return;}
        Pass(TEXT("SUPPORT_DISK_RESTORE_RETAINS_COLLAPSE_AND_OPENINGS"));
        const auto& S=Run->SupportBuilding;
        if(!Damage->BlastBuilding(Run->System,0,0,10,250,S.Floor-S.Right*(S.Depth*.5+50)+S.Up*60,1800,nullptr)||
            !Damage->BlastBuilding(Run->System,0,0,10,250,S.Floor+S.Right*(S.Depth*.5+50)+S.Up*60,1800,nullptr))
        {Fail(TEXT("GROUND_SUPPORT_IMPACTS"));return;}
        const auto* Ground=Damage->FindDamage(Run->System,0,0,10);
        if(!Ground||Ground->Integrity!=100||AVoyagerDestruction::SurvivingFloors(Ground,S.FloorCount)!=0)
        {Fail(TEXT("POSITIVE_INTEGRITY_TOTAL_COLLAPSE"));return;}
        Pass(TEXT("GROUND_SUPPORT_LOSS_COLLAPSES_WITH_POSITIVE_INTEGRITY"));
        Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-S.Up);
        Pawn->SetActorLocationAndRotation(S.InteriorPoint+S.Up*110,Voyager::TangentRotation(S.Up,S.Forward),false,nullptr,ETeleportType::TeleportPhysics);
        Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
        Next(Now,21);return;
    }
    case 21:
    {
        if(Elapsed<1.2)return;
        auto* Life=AVoyagerCityLife::Find(World);if(!Life){Fail(TEXT("COLLAPSED_SERVICE_HOST"));return;}
        const auto Before=Life->BuildView(PC);
        if(!Before.bAvailable||!Before.bAtCity||!Before.bOnFoot||Before.CurrentBuilding!=10)
        {if(Elapsed>5.0)Fail(TEXT("COLLAPSED_SERVICE_LOCATION"));return;}
        auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();if(!PS){Fail(TEXT("COLLAPSED_SERVICE_PLAYER"));return;}
        const int32 Minerals=PS->Minerals;PC->Notice.Reset();
        Life->HandleAction(PC,uint8(EVoyagerCityAction::BuyGood),0);
        const auto After=Life->BuildView(PC);
        if(!PC->Notice.Contains(TEXT("This building has collapsed"))||PS->Minerals!=Minerals||After.CreditsMinor!=Before.CreditsMinor)
        {Fail(TEXT("COLLAPSED_BUILDING_SERVICE_ACCEPTED"));return;}
        Pass(TEXT("POSITIVE_INTEGRITY_RUINS_REFUSE_CITY_SERVICES"));
        PlaceCamera(Pawn);Damage->RestoreFrom(Run->SupportSaved.Get());Next(Now,22);return;
    }
    case 22:
    {
        if(Elapsed<1.2)return;
        const auto& S=Run->SupportBuilding;
        const auto* Before=Damage->FindDamage(Run->System,0,0,10);
        if(!Before||Before->Integrity!=600||AVoyagerDestruction::SurvivingFloors(Before,S.FloorCount)!=1)
        {Fail(TEXT("ABOVE_RUIN_BLAST_FIXTURE"));return;}
        const uint16 GroundLoad=Before->SupportDamage.IsValidIndex(2)?Before->SupportDamage[2]:0;
        Damage->Explode(S.Floor+S.Up*(S.FloorHeight+500),nullptr);
        // Every storey falls, so every opening is released along with it.
        const auto* Blasted=Damage->FindDamage(Run->System,0,0,10);
        if(!Blasted||Blasted->Integrity!=0||!Blasted->SupportDamage.IsValidIndex(2)||Blasted->SupportDamage[2]<=GroundLoad||BreachCount(Blasted)!=0||
            AVoyagerDestruction::SurvivingFloors(Blasted,S.FloorCount)!=0||Damage->DebrisCount()>AVoyagerDestruction::MaxDebrisBodies())
        {Fail(TEXT("ABOVE_RUIN_BLAST_MISSES_REMAINING_STRUCTURE"));return;}
        Pass(TEXT("BLAST_ABOVE_RUIN_DAMAGES_REMAINING_SUPPORT"));
        Run->Finished=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER DESTRUCTION AUDIT COMPLETE PASS checks=%d seconds=%.2f"),Run->Checks,Now-Run->Started);FPlatformMisc::RequestExit(false);return;
    }
    }
}
struct FHook{FHook(){FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}} Hook;
}
