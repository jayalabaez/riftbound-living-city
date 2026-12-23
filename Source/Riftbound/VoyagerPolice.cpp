#include "VoyagerPolice.h"
#include "VoyagerVolley.h"
#include "VoyagerGuardKit.h"
#include "VoyagerHumanMesh.h"
#include "VoyagerBleed.h"
#include "Algo/Reverse.h"
#include "VoyagerWorld.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerData.h"
#include "RiftVisual.h"
#include "Animation/AnimationAsset.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/TextRenderComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "DrawDebugHelpers.h"

AVoyagerPoliceUnit::AVoyagerPoliceUnit()
{
    PrimaryActorTick.bCanEverTick=true;bReplicates=true;bAlwaysRelevant=true;SetReplicateMovement(false);SetNetUpdateFrequency(15);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("PoliceRoot")));
    Collision=CreateDefaultSubobject<USphereComponent>(TEXT("PoliceHitBody"));Collision->SetupAttachment(GetRootComponent());Collision->InitSphereRadius(85);Collision->SetRelativeLocation(FVector(0,0,90));
    Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);Collision->SetCollisionObjectType(ECC_Pawn);Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
    Collision->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);Collision->SetGenerateOverlapEvents(false);
    VisualRoot=CreateDefaultSubobject<USceneComponent>(TEXT("PolicePresentation"));VisualRoot->SetupAttachment(GetRootComponent());VisualRoot->SetAbsolute(true,true,false);
    Tags.Add(TEXT("VoyagerPolice"));
}
void AVoyagerPoliceUnit::BeginPlay()
{Super::BeginPlay();Pose.Location=GetActorLocation();Pose.Rotation=GetActorRotation();VisualRoot->SetWorldLocationAndRotation(Pose.Location,Pose.Rotation);BuildVisuals();}
void AVoyagerPoliceUnit::Assign(AController* Target,bool Vehicle,int32 Slot)
{
    SuspectController=Target;bVehicle=Vehicle;SlotIndex=Slot;Health=bDrone?80.f:Vehicle?250.f:float(VoyagerTrauma::OfficerHealth());
    if(auto State=GetWorld()->GetGameState<AVoyagerState>())
    {
        Planet=Voyager::NearestPlanet(State->SystemSeed,GetActorLocation());double Best=TNumericLimits<double>::Max();
        for(int32 S=0;S<Voyager::CitySiteCount(State->SystemSeed,Planet);++S){const double Distance=FVector::DistSquared(GetActorLocation(),Voyager::SurfacePoint(State->SystemSeed,Planet,AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet,S)));if(Distance<Best){Best=Distance;Site=S;}}
    }
    if(auto Law=AVoyagerLaw::Find(GetWorld()))NextShot=Law->WarningTime()+Slot*.35f;
    BuildVisuals();ForceNetUpdate();
    if(auto PC=Cast<AVoyagerController>(Target))PC->Notify(bDrone?TEXT("SECURITY DRONE INBOUND / Find solid cover."):Vehicle?TEXT("SECURITY CRUISER INBOUND / Evade the pursuit."):TEXT("ARMED OFFICERS: Take cover and break line of sight."));
}
void AVoyagerPoliceUnit::AssignDrone(AController* Target,int32 Slot)
{bDrone=true;Assign(Target,false,Slot);}
void AVoyagerPoliceUnit::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerPoliceUnit,SlotIndex);DOREPLIFETIME(AVoyagerPoliceUnit,bVehicle);DOREPLIFETIME(AVoyagerPoliceUnit,bDrone);DOREPLIFETIME(AVoyagerPoliceUnit,Health);DOREPLIFETIME(AVoyagerPoliceUnit,Trauma);DOREPLIFETIME(AVoyagerPoliceUnit,Tactics);DOREPLIFETIME(AVoyagerPoliceUnit,bMoving);DOREPLIFETIME(AVoyagerPoliceUnit,Pose);}
void AVoyagerPoliceUnit::OnRep_Kind(){BuildVisuals();}
void AVoyagerPoliceUnit::OnRep_Pose(){if(!HasAuthority())SetActorLocationAndRotation(Pose.Location,Pose.Rotation,false);}
void AVoyagerPoliceUnit::BuildVisuals()
{
    Collision->SetSphereRadius(bDrone?70.f:bVehicle?220.f:85.f);Collision->SetRelativeLocation(FVector(0,0,bDrone?0:bVehicle?60:90));
    if(GetNetMode()==NM_DedicatedServer)return;
    const int32 Kind=bDrone?2:bVehicle?1:3+int32(VoyagerArsenal::Weapon(this));
    // SpawnActor calls BeginPlay before Assign. Reassigning a suspect or receiving
    // both replicated kind flags must retain the existing presentation components.
    if(BuiltVisualKind==Kind)return;
    TArray<USceneComponent*> Old;VisualRoot->GetChildrenComponents(true,Old);
    for(int32 I=Old.Num()-1;I>=0;--I){RemoveInstanceComponent(Old[I]);Old[I]->DestroyComponent();}
    Body=nullptr;BuiltVisualKind=Kind;
    auto Part=[&](const TCHAR* Name,const TCHAR* Shape,FVector At,FVector Scale,FLinearColor Color,bool Glow=false)
    {
        // DestroyComponent defers render-resource cleanup. A later kind change
        // needs a fresh UObject name instead of synchronously overwriting it.
        auto* Component=RiftVisual::Mesh(this,VisualRoot,MakeUniqueObjectName(this,UStaticMeshComponent::StaticClass(),FName(Name)),Shape,At,Scale,Color,Glow);
        Component->ComponentTags.Add(FName(Name));AddInstanceComponent(Component);return Component;
    };
    const FLinearColor Armor(.045f,.07f,.09f);
    if(bVehicle||bDrone)
    {
        auto Mesh=LoadObject<UStaticMesh>(nullptr,bDrone?TEXT("/Game/Security/SM_SentinelDrone.SM_SentinelDrone"):TEXT("/Game/Security/SM_VesperCruiser.SM_VesperCruiser"));
        if(Mesh)
        {
            auto Model=NewObject<UStaticMeshComponent>(this);Model->SetupAttachment(VisualRoot);Model->SetStaticMesh(Mesh);
            Model->SetCollisionEnabled(ECollisionEnabled::NoCollision);Model->RegisterComponent();AddInstanceComponent(Model);
            Model->ComponentTags.Add(bDrone?TEXT("SentinelDroneModel"):TEXT("VesperCruiserModel"));
        }
        else UE_LOG(LogTemp,Error,TEXT("VOYAGER SECURITY MISSING MODEL drone=%d"),bDrone);
        if(!bDrone)
        {
            auto Label=NewObject<UTextRenderComponent>(this);Label->SetupAttachment(VisualRoot);Label->SetText(FText::FromString(TEXT("SECURITY")));
            Label->SetRelativeLocation(FVector(0,-107,57));Label->SetRelativeRotation(FRotator(0,-90,0));Label->SetWorldSize(18);Label->SetHorizontalAlignment(EHTA_Center);
            Label->SetTextRenderColor(FColor(220,230,239));Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);Label->RegisterComponent();AddInstanceComponent(Label);
        }
    }
    else
    {
        auto Mesh=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuard.CitizenGuard"));
        if(Mesh)
        {
            Body=NewObject<UVoyagerHumanMesh>(this,MakeUniqueObjectName(this,USkeletalMeshComponent::StaticClass(),TEXT("SecurityOfficer")));
            Body->ComponentTags.Add(TEXT("SecurityOfficer"));Body->SetupAttachment(VisualRoot);Body->SetSkeletalMeshAsset(Mesh);
            Body->SetRelativeRotation(FRotator(0,-90,0));Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);Body->RegisterComponent();AddInstanceComponent(Body);
            IdleClip=LoadObject<UAnimationAsset>(nullptr,TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuardA_CitizenGuard_Idle.CitizenGuardA_CitizenGuard_Idle"));
            RunClip=LoadObject<UAnimationAsset>(nullptr,TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuardA_CitizenGuard_Run.CitizenGuardA_CitizenGuard_Run"));
            AimClip=LoadObject<UAnimationAsset>(nullptr,TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuardA_CitizenGuard_Aim.CitizenGuardA_CitizenGuard_Aim"));
            DeathClip=LoadObject<UAnimationAsset>(nullptr,TEXT("/Game/Characters/Import/Guard/CitizenGuard/SkeletalMeshes/CitizenGuardA_CitizenGuard_Death.CitizenGuardA_CitizenGuard_Death"));
            if(!AimClip)AimClip=IdleClip;
            if(IdleClip)Body->PlayAnimation(IdleClip,true);
        }
        UStaticMeshComponent* Gear[]={
            Part(TEXT("BodyArmor"),TEXT("Cube"),FVector(2,0,119),FVector(.23f,.39f,.41f),Armor),
            Part(TEXT("Badge"),TEXT("Cube"),FVector(15,-9,132),FVector(.018f,.07f,.085f),FLinearColor(.65f,.69f,.34f))};
        // Bind the vest and badge in the reference pose.
        static const FName Chest(TEXT("spine02"));
        const USkeletalMesh* BodyMesh=Body?Body->GetSkeletalMeshAsset():nullptr;
        const int32 ChestBone=BodyMesh?BodyMesh->GetRefSkeleton().FindBoneIndex(Chest):INDEX_NONE;
        if(ChestBone!=INDEX_NONE)
        {
            const FReferenceSkeleton& Skeleton=BodyMesh->GetRefSkeleton();
            FTransform ChestInBody=FTransform::Identity;
            for(int32 Bone=ChestBone;Bone!=INDEX_NONE;Bone=Skeleton.GetParentIndex(Bone))
                ChestInBody=ChestInBody*Skeleton.GetRefBonePose()[Bone];
            const FTransform BodyInRoot=Body->GetRelativeTransform();
            USceneComponent* Equipment[]={Gear[0],Gear[1]};
            for(USceneComponent* Piece:Equipment)
            {
                if(!Piece)continue;
                const FTransform InChest=Piece->GetRelativeTransform()*BodyInRoot.Inverse()*ChestInBody.Inverse();
                Piece->AttachToComponent(Body,FAttachmentTransformRules::KeepRelativeTransform,Chest);
                Piece->SetRelativeTransform(InChest);
            }
        }
        if(Body)VoyagerGuardKit::Build(Body,TEXT("VoyagerOfficerCarbine"));
    }
}
bool AVoyagerPoliceUnit::HasClearSight(const AActor* Observer,const APawn* Target,float Range)
{
    if(!Observer||!Target)return false;
    const FVector Eye=Observer->GetActorLocation()+Observer->GetActorUpVector()*(Cast<AVoyagerPoliceUnit>(Observer)&&Cast<AVoyagerPoliceUnit>(Observer)->IsDrone()?0.f:150.f);
    if(FVector::DistSquared(Eye,Target->GetPawnViewLocation())>FMath::Square(double(Range)))return false;
    return AVoyagerLaw::HasSightline(Observer->GetWorld(),Eye,Target,Observer);
}
bool AVoyagerPoliceUnit::CanSee(APawn* Target) const { return HasClearSight(this,Target,bDrone?18000.f:bVehicle?35000.f:26000.f); }
void AVoyagerPoliceUnit::MoveToward(const FVector& Target,float D)
{
    auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,Planet,GetActorLocation());
    FVector Aim=Target;
    if(Age>=NextRoute)
    {
        NextRoute=Age+2;StreetPath.Reset();PathCursor=0;
        const FVector SitePoint=Voyager::SurfacePoint(State->SystemSeed,Planet,AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet,Site));
        if(FVector::DistSquared(SitePoint,Target)<FMath::Square(125000.))
        {
            const double Clearance=bVehicle?110.:10.;
            if(Voyager::IsCityPlanet(State->SystemSeed,Planet))
            {
                using namespace VoyagerTerraces;
                const auto Pole=AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet,Site);
                const auto Basis=Voyager::TangentRotation(Pole).Quaternion();
                const auto ToNode=[&](FVector P)
                {
                    const FVector2D Local(Basis.UnrotateVector(P-SitePoint));
                    const double A=FMath::Atan2(Local.Y,Local.X);
                    int32 Best=0;
                    for(int32 I=1;I<Rings;++I)
                        if(FMath::Abs(Local.Size()-Radius(I,A,Site))<FMath::Abs(Local.Size()-Radius(Best,A,Site)))Best=I;
                    return Node(Best,FMath::RoundToInt(A/Step));
                };
                const int32 Begin=ToNode(GetActorLocation()),End=ToNode(Target);
                int32 Parent[Rings*Samples];
                for(auto& Value:Parent)Value=INDEX_NONE;
                TArray<int32,TInlineAllocator<Rings*Samples>> Queue;
                Parent[Begin]=Begin;Queue.Add(Begin);
                for(int32 I=0;I<Queue.Num()&&Parent[End]==INDEX_NONE;++I)
                {
                    TArray<int32,TInlineAllocator<4>> Adjacent;
                    Links(Queue[I],Adjacent);
                    for(int32 J:Adjacent)if(Parent[J]==INDEX_NONE){Parent[J]=Queue[I];Queue.Add(J);}
                }
                if(Parent[End]!=INDEX_NONE)
                {
                    for(int32 J=End;;J=Parent[J])
                    {
                        const auto P=Point(J/Samples,J%Samples*Step,0.,Site);
                        const auto Dir=Pole+Basis.RotateVector(FVector(P,0))/Voyager::PlanetRadius(State->SystemSeed,Planet);
                        StreetPath.Add(Voyager::SurfacePoint(State->SystemSeed,Planet,Dir,Clearance+20.));
                        if(J==Begin)break;
                    }
                    Algo::Reverse(StreetPath);
                }
            }
            else
            {
            auto NodePoint=[&](int32 Node,FVector& Out){return AVoyagerSettlement::GetStreetNode(State->SystemSeed,Planet,Site,Node,Out,Clearance);};
            auto Nearest=[&](FVector At)
            {
                int32 Best=0;double Distance=TNumericLimits<double>::Max();
                for(int32 Node=0;Node<AVoyagerSettlement::StreetNodeCount();++Node)
                {
                    FVector Point;
                    if(!AVoyagerSettlement::GetStreetNode(State->SystemSeed,Planet,Site,Node,Point))continue;
                    const double Dist=FVector::DistSquared(Point,At);
                    if(Dist<Distance){Distance=Dist;Best=Node;}
                }
                return Best;
            };
            int32 CurrentX=0,CurrentY=0,EndX=0,EndY=0;
            AVoyagerSettlement::StreetNodeAxes(Nearest(GetActorLocation()),CurrentX,CurrentY);
            AVoyagerSettlement::StreetNodeAxes(Nearest(Target),EndX,EndY);
            auto Push=[&](){FVector Point;if(NodePoint(AVoyagerSettlement::StreetNodeAt(CurrentX,CurrentY),Point))StreetPath.Add(Point);};
            Push();
            while(CurrentX!=EndX){CurrentX+=CurrentX<EndX?1:-1;Push();}
            while(CurrentY!=EndY){CurrentY+=CurrentY<EndY?1:-1;Push();}
            }
            const int32 Building=AVoyagerSettlement::FindBuildingAt(State->SystemSeed,Planet,Site,Target);FVoyagerBuildingInfo Info;
            if(Building>=0&&AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,Planet,Site,Building,Info))
            {
                StreetPath.Add(Info.DoorOutside+Info.Up*(bVehicle?110:10));
                if(!bVehicle){StreetPath.Add(Info.DoorThreshold+Info.Up*10);StreetPath.Add(Info.DoorInside+Info.Up*10);StreetPath.Add(Target-Up*90);}
            }
            else StreetPath.Add(Target);
        }
    }
    if(StreetPath.IsValidIndex(PathCursor))
    {
        if(FVector::DistSquared(GetActorLocation(),StreetPath[PathCursor])<FMath::Square(bVehicle?350.:110.))++PathCursor;
        if(StreetPath.IsValidIndex(PathCursor))Aim=StreetPath[PathCursor];
    }
    const FVector Delta=FVector::VectorPlaneProject(Aim-GetActorLocation(),Up);
    const float Speed=bVehicle?1900.f:420.f*Trauma.GaitScale(this);
    const FVector Step=Delta.GetSafeNormal()*FMath::Min(Delta.Size(),double(Speed*FMath::Min(D,.1f)));
    FVector Next=GetActorLocation()+Step;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PoliceStreetMotion),false,this);
    for(TActorIterator<AVoyagerPoliceUnit> It(GetWorld());It;++It)Query.AddIgnoredActor(*It);
    if(auto C=SuspectController.Get())if(C->GetPawn())Query.AddIgnoredActor(C->GetPawn());
    const double Clearance=bVehicle?125.:90.;FHitResult Hit;
    if(GetWorld()->SweepSingleByChannel(Hit,GetActorLocation()+Up*Clearance,Next+Up*Clearance,GetActorQuat(),ECC_Visibility,FCollisionShape::MakeSphere(bVehicle?100.f:24.f),Query))Next=GetActorLocation();
    // Trace real floors before falling back to the radial terrain field; stairs and interiors remain grounded.
    FHitResult Ground;
    if(GetWorld()->LineTraceSingleByChannel(Ground,Next+Up*(bVehicle?200.:120.),Next-Up*1200,ECC_Visibility,Query)&&FVector::DotProduct(Ground.ImpactNormal,Up)>.5)
        Next=Ground.ImpactPoint+Up*(bVehicle?110.:8.);
    else
    {
        // D-048 A1 S6: the presented ground, so officers stop at rims and tunnel mouths.
        FVector Below;AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld());
        if(Terrain&&Terrain->ExcavationGroundBelow(Planet,Next+Up*(bVehicle?200.:120.),0,1200,Below))Next=Below+Up*(bVehicle?110.:8.);
        else if(!Terrain)Next=Voyager::SurfacePoint(State->SystemSeed,Planet,Voyager::SurfaceNormal(State->SystemSeed,Planet,Next),bVehicle?110:8);
        else Next=GetActorLocation();
    }
    Velocity=(Next-GetActorLocation())/FMath::Max(D,.001f);bMoving=Velocity.SizeSquared()>100;
    SetActorLocation(Next);if(bMoving)SetActorRotation(FMath::RInterpTo(GetActorRotation(),Voyager::TangentRotation(Up,Step),D,6.f));
}
void AVoyagerPoliceUnit::MoveAerial(const FVector& Known,float D)
{
    auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,Planet,GetActorLocation());
    const FRotator Frame=Voyager::TangentRotation(Up);const float Angle=Age*.24f+SlotIndex*2.1f;
    const FVector Ring=Frame.RotateVector(FVector(FMath::Cos(Angle),FMath::Sin(Angle),0));
    FVector Desired=Known+Ring*(1400+SlotIndex*250)+Up*(650+SlotIndex*230);
    FVector Delta=Desired-GetActorLocation();const float Dt=FMath::Min(D,.1f);
    Velocity=FMath::VInterpTo(Velocity,Delta.GetClampedToMaxSize(1900),Dt,2.4f);
    FVector Next=GetActorLocation()+Velocity*Dt;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SecurityDroneAvoidance),false,this);
    for(TActorIterator<AVoyagerPoliceUnit> It(GetWorld());It;++It)Query.AddIgnoredActor(*It);
    if(auto C=SuspectController.Get())if(C->GetPawn())Query.AddIgnoredActor(C->GetPawn());
    FHitResult Hit;
    if(GetWorld()->SweepSingleByChannel(Hit,GetActorLocation(),Next,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(85),Query))
    {
        // Slide along walls and climb around the obstruction; never teleport through it.
        const FVector Slide=FVector::VectorPlaneProject(Velocity,Hit.ImpactNormal)*Dt+Up*450*Dt;
        Next=GetActorLocation()+Slide;
        if(GetWorld()->SweepSingleByChannel(Hit,GetActorLocation(),Next,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(85),Query))Next=GetActorLocation();
        Velocity=(Next-GetActorLocation())/FMath::Max(Dt,.001f);
    }
    // Altitude from the open-sky floor: drones enter open craters, never tunnels.
    double Alt=Voyager::SurfaceAltitude(State->SystemSeed,Planet,Next);
    if(AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld()))
    {
        FVector Top;const FVector Centre=Voyager::PlanetCenter(State->SystemSeed,Planet);
        if(Terrain->ExcavationTopSurface(Planet,(Next-Centre).GetSafeNormal(),Top))Alt=(Next-Centre).Size()-(Top-Centre).Size();
    }
    if(Alt<250)Next+=Up*FMath::Min(250-Alt,450.*Dt);
    SetActorLocation(Next);bMoving=Velocity.SizeSquared()>100;
    SetActorRotation(FMath::RInterpTo(GetActorRotation(),Voyager::TangentRotation(Up,Known-Next),Dt,5));
}
void AVoyagerPoliceUnit::Tick(float D)
{
    Super::Tick(D);Age+=D;
    if(GetNetMode()!=NM_DedicatedServer)
    {
        const FVector Hover= (bVehicle||bDrone)&&Health>0?Pose.Rotation.RotateVector(FVector(0,0,FMath::Sin(Age*(bDrone?2.3f:1.6f))*4.f)):FVector::ZeroVector;
        VisualRoot->SetWorldLocation(FMath::VInterpTo(VisualRoot->GetComponentLocation(),Pose.Location+Hover,D,16.f));
        VisualRoot->SetWorldRotation(FQuat::Slerp(VisualRoot->GetComponentQuat(),Pose.Rotation.Quaternion(),1-FMath::Exp(-D*16.f)));
        if(Health<=0&&Collision->IsCollisionEnabled())Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if(Body)VoyagerGuardKit::Present(Body);
        if(Body&&(Health>0||!Body->ComponentHasTag(TEXT("VoyagerRagdoll"))))if(auto Instance=Body->GetSingleNodeInstance())
        {
            UAnimationAsset* Clip=Health<=0?DeathClip.Get():bMoving?RunClip.Get():VoyagerArsenal::Ready(this)?AimClip.Get():IdleClip.Get();
            if(Clip&&Instance->GetAnimationAsset()!=Clip)Body->PlayAnimation(Clip,Health>0);
            // Imported run cycle travels 210 cm in 0.72 s; pursuit moves at 420 cm/s.
            Instance->SetPlayRate(Health>0&&bMoving?1.44f:1.f);
        }
        if(Trauma.Active())Trauma.Present(this);
    }
    if(!HasAuthority())return;
    if(Health<=0)
    {
        if(bDrone)
        {
            const float Dt=FMath::Min(D,.1f);const FVector Up=GetActorUpVector();Velocity-=Up*980*Dt;
            FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(FallingDrone),false,this);
            const FVector Next=GetActorLocation()+Velocity*Dt;
            if(GetWorld()->SweepSingleByChannel(Hit,GetActorLocation(),Next,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(60),Query))Velocity=FVector::ZeroVector;
            else SetActorLocation(Next);
            Pose.Location=GetActorLocation();
        }
        return;
    }
    auto C=SuspectController.Get();auto PS=C?C->GetPlayerState<AVoyagerPlayerState>():nullptr;auto Law=AVoyagerLaw::Find(GetWorld());
    auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!C||!PS||!Law||PS->WantedStars<=0||Law->IsJailed(C)||!State){Destroy();return;}
    if(State->bTransitioning)return;
    if(!bVehicle&&!bDrone&&Trauma.Responding())
    {
        Tactics.Stop();
        const FVector Before=GetActorLocation();
        // Keep the run cycle between 20 Hz steps instead of toggling idle
        // every render frame. Foot pursuit recomputes velocity on recovery.
        if(!Trauma.Respond(this,D))return;
        Velocity=FVector::ZeroVector;
        bMoving=FVector::DistSquared(Before,GetActorLocation())>.25;
        Pose.Location=GetActorLocation();Pose.Rotation=GetActorRotation();
        NextRoute=0.f;
        return;
    }
    if(Trauma.bDisarmed){Tactics.Stop();bMoving=false;Velocity=FVector::ZeroVector;return;}
    APawn* Target=C->GetPawn();if(!Target)return;
    const bool Visible=CanSee(Target);if(Visible){Law->Contact(C,Target->GetActorLocation());LostContact=0;}else LostContact+=D;
    const FVector Known=PS->LastKnownPosition;const double Distance=FVector::Dist(GetActorLocation(),Known);
    // Cruisers stop outside buildings; officers approach from cover and fan out.
    const bool Foot=!bDrone&&!bVehicle;
    const int32 Now=VoyagerArsenal::Tick(this);
    const auto& Gun=VoyagerArsenal::Profile(VoyagerArsenal::Weapon(this));
    if(Foot)
    {
        Tactics.bReady=Visible||LostContact<3.f||Tactics.Moving()||Tactics.Mag.reloading(Now);
        if(Visible)Tactics.Threat=Target->GetPawnViewLocation();
    }
    if(Foot&&Tactics.Travel(this,Now,D,360.*Trauma.GaitScale(this)))
    {
        bMoving=Tactics.bStrafing;
        Velocity=FVector::ZeroVector;
        NextRoute=0.f;
    }
    else if(bDrone)MoveAerial(Known,D);
    else if(!Visible||Distance>(bVehicle?2200.:FMath::Min(Gun.npc_range_cm*.74,1400.+SlotIndex*350.)))MoveToward(Known,D);
    else
    {
        bMoving=false;Velocity=FVector::ZeroVector;
        SetActorRotation(Voyager::TangentRotation(Voyager::SurfaceNormal(State->SystemSeed,Planet,GetActorLocation()),Known-GetActorLocation()));
    }
    Pose.Location=GetActorLocation();Pose.Rotation=GetActorRotation();
    if(bVehicle||!Visible||(!bDrone&&Cast<AVoyagerShip>(Target))||Trauma.Suppressed(this))return;
    if(!Cast<AVoyagerCharacter>(Target)&&!Cast<AVoyagerShip>(Target))return;
    if(PS->WantedStars<2||Age<NextShot)return;
    const FVector Up=GetActorUpVector(),End=Target->GetPawnViewLocation();
    if(Foot)
    {
        const FVector Start=GetActorLocation()+Up*140.;
        if(Tactics.Moving()||FVector::DistSquared(Start,End)>FMath::Square(double(Gun.npc_range_cm))||
            !Tactics.Mag.fire(Gun,Now))return;
        const auto& Base=VoyagerArsenal::Profile(EVoyagerItem::Carbine);
        NextShot=Age+FMath::Max(.65f,Law->GroundShotInterval()*(Gun.cooldown_ticks+Gun.charge_ticks)/
            (Base.cooldown_ticks+Base.charge_ticks)-PS->WantedStars*.08f);
        FVector Impact;
        ++Fired;
        const bool Connected=VoyagerArsenal::Fire(this,Target,Start,End,Impact,Law->GroundDamage()/Base.npc_damage);
        if(!IsValid(this))return; // Rescue may synchronously end the pursuit.
        if(Connected)++Hits;
        ShotEffect(Start,Impact,false);
        if(IsValid(Target))Tactics.Reposition(this,Target,SlotIndex,Now);
        return;
    }
    NextShot=Age+FMath::Max(.85f,Law->DroneShotInterval()-PS->WantedStars*.12f);
    const FVector Start=GetActorLocation()-Up*22.+GetActorForwardVector()*85.;
    FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(OfficerFire),false,this);
    const bool HitSomething=GetWorld()->LineTraceSingleByChannel(Hit,Start,End,ECC_Visibility,Query);
    ++Fired;ShotEffect(Start,HitSomething?Hit.ImpactPoint:End,false);
    if(HitSomething&&Hit.GetActor()==Target)
        if(UGameplayStatics::ApplyPointDamage(Target,Law->DroneDamage(),(End-Start).GetSafeNormal(),Hit,nullptr,this,nullptr)>0)++Hits;
}
void AVoyagerPoliceUnit::ShotEffect_Implementation(FVector From,FVector To,bool bWarning)
{if(GetNetMode()!=NM_DedicatedServer){DrawDebugLine(GetWorld(),From,To,bWarning?FColor(90,160,255):FColor(255,155,45),false,bWarning?.75f:.12f,0,bWarning?1.f:4.f);DrawDebugPoint(GetWorld(),From,9,FColor(255,220,140),false,.1f);}}
void AVoyagerPoliceUnit::OnRep_Trauma(){Trauma.Present(this);}
float AVoyagerPoliceUnit::TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer)
{
    if(!HasAuthority()||!FMath::IsFinite(Damage)||Damage<=0)return 0;
    if(!bVehicle&&!bDrone)Damage=Trauma.Resolve(this,Damage,Health,Event);
    if(Health<=0||Damage<=0)return 0;
    const float Applied=FMath::Min(Damage,Health);Health-=Applied;ForceNetUpdate();
    if(!bVehicle&&!bDrone)UVoyagerBleed::Record(this,Event,DamageInstigator,Applied,Health,Trauma.Part);
    if((VoyagerBleed::IsPulse(Event)||Event.GetTypeID()==FVoyagerVolleyHit::Id)&&Health>0.f)return Applied;
    if(auto Law=AVoyagerLaw::Find(GetWorld()))Law->ReportCrime(DamageInstigator,GetActorLocation(),Health<=0?110:35,Health<=0?TEXT("security unit destroyed"):TEXT("attack on officer"),this);
    if(Health<=0)
    {
        bMoving=false;
        if(bVehicle||bDrone)SetActorEnableCollision(false);
        else Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if(bVehicle)SetActorRotation(GetActorRotation()+FRotator(0,0,82));
        Pose.Rotation=GetActorRotation();SetLifeSpan(15.f);
    }
    return Applied;
}
