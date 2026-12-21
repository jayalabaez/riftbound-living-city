#include "VoyagerLifts.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerData.h"
#include "VoyagerDestruction.h"
#include "RiftVisual.h"
#include "livingcity/world/LiftTransit.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/GameStateBase.h"

void VoyagerHollow::StreamLifts(UWorld* World)
{
    if(!World||World->GetNetMode()==NM_Client)return;
    // One pair per visited tower, shared by all of its occupants. A player in
    // space or flying through the vault never promotes the tower's machinery.
    constexpr int32 MaxPairs=4;
    TArray<int32,TInlineAllocator<MaxPairs>> Wanted;
    for(auto It=World->GetPlayerControllerIterator();It&&Wanted.Num()<MaxPairs;++It)
    {
        auto* PC=It->Get();
        const auto* Walker=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;
        if(!Walker)continue;
        int32 Floor=0;
        const int32 Index=FindTower(Walker->GetActorLocation(),Floor,900.);
        if(Index!=INDEX_NONE)Wanted.AddUnique(Index);
    }
    int32 Retained=0;
    for(TActorIterator<AVoyagerLifts> It(World);It;++It)
    {
        if(It->City!=LiftCity)continue;
        if(Wanted.RemoveSingle(It->Building)||It->Occupied())++Retained;
        else It->Destroy();
    }
    for(int32 Index:Wanted)
    {
        if(Retained>=MaxPairs)break;
        FVoyagerBuildingInfo B;
        if(!Building(Index,B)||B.FloorCount<2)continue;
        const FTransform Transform(B.Rotation,B.Floor);
        auto* Lift=World->SpawnActorDeferred<AVoyagerLifts>(AVoyagerLifts::StaticClass(),Transform,
            nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if(!Lift)continue;
        Lift->City=LiftCity;
        Lift->Building=Index;
        Lift->FinishSpawning(Transform);
        ++Retained;
    }
}

void VoyagerHollow::ReleaseLifts(UWorld* World)
{
    if(!World||World->GetNetMode()==NM_Client)return;
    for(TActorIterator<AVoyagerLifts> It(World);It;++It)
        if(It->City==LiftCity)It->Destroy();
}

AVoyagerLifts::AVoyagerLifts()
{
    bReplicates=true;
    SetReplicateMovement(false);
    SetNetCullDistanceSquared(900000000.);
    SetNetUpdateFrequency(10);
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PostPhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("LiftRoot")));
    Cars.SetNum(2);
}
void AVoyagerLifts::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const {Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerLifts,City);DOREPLIFETIME(AVoyagerLifts,Building);DOREPLIFETIME(AVoyagerLifts,Cars);}
uint64 AVoyagerLifts::Clock()const{const auto* S=GetWorld()->GetGameState<AVoyagerState>();return uint64(FMath::Max(0.,double(S?S->GetServerWorldTimeSeconds():0))*20);}
int32 AVoyagerLifts::Floors()const
{
    if(City==VoyagerHollow::LiftCity)return Info.FloorCount;
    auto* D=AVoyagerDestruction::Find(GetWorld());
    return AVoyagerDestruction::SurvivingFloors(D?D->FindDamage(Voyager::HomeSystem,0,City,Building):nullptr,Info.FloorCount);
}
int32 AVoyagerLifts::Rider(const AVoyagerCharacter* Pawn)const{for(int32 I=0;I<Cars.Num();++I)if(Cars[I].Riders.Contains(Pawn))return I;return INDEX_NONE;}
bool AVoyagerLifts::Occupied()const{for(const auto& C:Cars)if(!C.Riders.IsEmpty())return true;return false;}
FVector AVoyagerLifts::Landing(int32 Car,int32 Floor)const{return Info.Floor+Info.Forward*CarX(Car)+Info.Right*(-Info.Depth*.5+Exit)+Info.Up*(Floor*Info.FloorHeight+96);}
int32 AVoyagerLifts::ArrivedFloor(int32 Car)const{return Cars.IsValidIndex(Car)&&Cars[Car].From==Cars[Car].To?Cars[Car].To:INDEX_NONE;}
int32 AVoyagerLifts::Near(const AVoyagerCharacter* Pawn,int32& Floor)const{
    if(!bBuilt||!Pawn||Cars.Num()!=2)return INDEX_NONE;const FVector L=Info.Rotation.UnrotateVector(Pawn->GetActorLocation()-Info.Floor);
    Floor=FMath::RoundToInt((L.Z-96)/Info.FloorHeight);if(Floor<0||Floor>=Floors()||FMath::Abs(L.Z-(Floor*Info.FloorHeight+96))>120)return INDEX_NONE;
    for(int32 C=0;C<2;++C)if(FMath::Abs(L.X-CarX(C))<150&&FMath::Abs(L.Y+Info.Depth*.5-302)<90)return C;return INDEX_NONE;
}
AVoyagerLifts* AVoyagerLifts::ForPawn(const AVoyagerCharacter* Pawn){if(!Pawn)return nullptr;for(TActorIterator<AVoyagerLifts> It(Pawn->GetWorld());It;++It){int32 F=0;if(It->Rider(Pawn)!=INDEX_NONE||It->Near(Pawn,F)!=INDEX_NONE)return *It;}return nullptr;}
FString AVoyagerLifts::LevelLabel(int32 Floor)const
{
    if(City==VoyagerHollow::LiftCity)
        return Floor==0?FString(TEXT("LOBBY / SHOPS")):FString::Printf(TEXT("APARTMENTS %02d"),Floor);
    return FString::Printf(TEXT("FLOOR %02d"),Floor+1);
}
FString AVoyagerLifts::Prompt(const AVoyagerCharacter* Pawn)const{
    const int32 R=Rider(Pawn);if(R!=INDEX_NONE){const auto& C=Cars[R];if(ArrivedFloor(R)==INDEX_NONE)return FString::Printf(TEXT("LIFT %s / TRAVELLING TO %s"),R?TEXT("B"):TEXT("A"),*LevelLabel(C.To));
        if(C.Riders[0]!=Pawn)return TEXT("E  LEAVE ELEVATOR / LEAD PASSENGER SELECTS DESTINATION");
        return C.Selected==C.To?TEXT("E  LEAVE ELEVATOR / WHEEL SELECT ANOTHER FLOOR"):FString::Printf(TEXT("E  GO TO %s / WHEEL SELECT FLOOR / SHIFT + WHEEL 10"),*LevelLabel(C.Selected));}
    int32 F=0;const int32 N=Near(Pawn,F);if(N==INDEX_NONE)return {};
    if(Cars[N].bDisabled)return TEXT("LIFT OUT OF SERVICE / USE THE OTHER LIFT OR STAIRS");
    if(ArrivedFloor(N)==INDEX_NONE)return FString::Printf(TEXT("LIFT %s / EN ROUTE TO %s"),N?TEXT("B"):TEXT("A"),*LevelLabel(Cars[N].To));
    if(!Cars[N].Riders.IsEmpty()&&ArrivedFloor(N)!=F)return TEXT("LIFT OCCUPIED / TRY THE OTHER CAR");
    return ArrivedFloor(N)==F?FString::Printf(TEXT("E  BOARD LIFT %s / %s"),N?TEXT("B"):TEXT("A"),*LevelLabel(F)):TEXT("E  CALL ELEVATOR / WAIT BEHIND THE DOORS");
}
bool AVoyagerLifts::Release(AVoyagerCharacter* Pawn,int32 Car,int32 Floor)
{
    if(!IsValid(Pawn))return false;
    const bool Orbital=City==VoyagerHollow::LiftCity;
    const FVector LandingPoint=Landing(Car,FMath::Clamp(Floor,0,FMath::Max(0,Floors()-1)));
    FVector ExitPoint;
    // Recheck the destination on authority. A second rider or an apartment
    // still streaming in must never send the passenger down an empty shaft.
    for(int32 Try=0;Try<4;++Try)
    {
        const int32 Seat=(ExitSlots[Car]+Try)%4;
        ExitPoint=LandingPoint+Info.Forward*(Seat%2?65:-65)+Info.Right*((Seat/2)*82);
        if(Orbital)
        {
            FCollisionQueryParams Query(SCENE_QUERY_STAT(VesperLiftExit),false,Pawn);
            FHitResult Hit;
            if(!GetWorld()->LineTraceSingleByChannel(Hit,ExitPoint,ExitPoint-Info.Up*130.,ECC_Pawn,Query)||
               Hit.ImpactNormal.Dot(Info.Up)<.96||Hit.Distance<70.||
               GetWorld()->OverlapBlockingTestByChannel(ExitPoint,Info.Rotation,ECC_Pawn,FCollisionShape::MakeCapsule(34,88),Query))
            {
                if(Try<3)continue;
                if(auto* PC=Cast<AVoyagerController>(Pawn->GetController()))
                    PC->Notify(TEXT("Landing blocked. Wait in the lift and press E again."));
                return false;
            }
        }
        ExitSlots[Car]=(Seat+1)%4;
        break;
    }
    Pawn->SetActorLocation(ExitPoint,false);
    // Look along the lobby towards the main passage on disembarkation.
    if(auto* PC=Cast<APlayerController>(Pawn->GetController()))
    {
        const FRotator Facing=Voyager::TangentRotation(Info.Up,Info.Forward*(Car?-1.:1.)+Info.Right*.14);
        PC->SetControlRotation(Facing);
        if(Orbital)PC->ClientSetLocation(ExitPoint,Facing);
        else PC->ClientSetRotation(Facing,true);
    }
    Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Pawn->ForceNetUpdate();
    return true;
}
bool AVoyagerLifts::Select(AVoyagerCharacter* Pawn,int32 Step){if(!HasAuthority()||!Pawn||Pawn->Health<=0||(Step!=-1&&Step!=1&&Step!=-10&&Step!=10))return false;const int32 R=Rider(Pawn);if(R==INDEX_NONE)return false;auto& C=Cars[R];if(C.Riders[0]!=Pawn||Clock()<uint64(C.Arrive))return true;C.Selected=FMath::Clamp(C.Selected+Step,0,FMath::Max(0,Floors()-1));ForceNetUpdate();return true;}
bool AVoyagerLifts::TryInteract(AVoyagerCharacter* Pawn){
    if(!HasAuthority()||!Pawn||Pawn->Health<=0||!Pawn->GetController()||!bBuilt)return false;
    UpdateDamage();
    const int32 R=Rider(Pawn);int32 F=0;const int32 N=R!=INDEX_NONE?R:Near(Pawn,F);if(N==INDEX_NONE)return false;auto& C=Cars[N];const uint64 Now=Clock();
    auto Travel=[&](int32 To){const auto J=lc::StartLift(int32(C.To*Info.FloorHeight),int32(To*Info.FloorHeight),Now,42,16);C.From=C.To;C.To=To;C.Depart=int64(J.departTick);C.Arrive=int64(J.arriveTick);C.Selected=To;ForceNetUpdate();};
    if(C.bDisabled||Now<uint64(C.Arrive))return true;
    if(R!=INDEX_NONE)
    {
        if(C.Selected==C.To||C.Riders[0]!=Pawn)
        {
            if(Release(Pawn,R,C.To)){C.Riders.Remove(Pawn);ForceNetUpdate();}
        }
        else Travel(C.Selected);
        return true;
    }
    if(C.To!=F){if(C.Riders.IsEmpty())Travel(F);return true;}
    if(C.Riders.Num()>=4)return true;
    if(C.Riders.IsEmpty()){C.Selected=F==0?FMath::Min(1,Floors()-1):0;ExitSlots[N]=0;}
    C.Riders.Add(Pawn);Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->DisableMovement();
    const FRotator Facing=Voyager::TangentRotation(Info.Up,Info.Right+Info.Forward*(C.Riders.Num()%2?.24:-.24));
    if(auto* PC=Cast<APlayerController>(Pawn->GetController())){PC->SetControlRotation(Facing);PC->ClientSetRotation(Facing,true);}
    ForceNetUpdate();return true;
}
void AVoyagerLifts::Build()
{
    const bool Orbital=City==VoyagerHollow::LiftCity;
    if(Orbital)
    {
        // Shorter orbital towers use the same pair as the high-rise district.
        if(!VoyagerHollow::Building(Building,Info)||Info.FloorCount<2)return;
    }
    else if(!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,City,Building,Info)||!Supports(Info))return;
    SetActorLocationAndRotation(Info.Floor,Info.Rotation);
    Shell=Cast<AVoyagerSettlement>(GetOwner());
    auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior"));
    auto Finish=[&](FLinearColor Tint,int32 Type)->UMaterialInterface*
    {
        if(!Base)return RiftVisual::Material(this,Tint);
        auto* M=UMaterialInstanceDynamic::Create(Base,this);
        M->SetVectorParameterValue(TEXT("Tint"),Tint);
        M->SetScalarParameterValue(TEXT("SurfaceType"),Type);
        M->SetScalarParameterValue(TEXT("BumpStrength"),.05f);
        return M;
    };
    auto* Stone=Finish({.046f,.071f,.087f},4);
    auto* Brass=Finish({.62f,.43f,.21f},2);
    auto* Walnut=Finish({.34f,.153f,.066f},1);
    auto* Glow=RiftVisual::Material(this,{.97f,.85f,.62f},true);
    if(Orbital)BuildHollowLandings(Cube,Stone,Brass,Glow);
    for(int32 C=0;C<2;++C)
    {
        auto* Cab=NewObject<USceneComponent>(this);
        Cab->SetupAttachment(GetRootComponent());
        Cab->SetRelativeLocation(FVector(CarX(C),-Info.Depth*.5+Centre,0));
        Cab->RegisterComponent();
        Cabs[C]=Cab;
        auto Mount=[&](UStaticMeshComponent* M,UMaterialInterface* Material,bool Solid)
        {
            M->SetupAttachment(Cab);
            M->SetMobility(EComponentMobility::Movable);
            M->SetStaticMesh(Cube);
            M->SetMaterial(0,Material);
            M->SetGenerateOverlapEvents(false);
            M->SetCanEverAffectNavigation(false);
            M->SetCollisionProfileName(TEXT("BlockAllDynamic"));
            M->SetCollisionEnabled(Solid?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
            M->SetCastShadow(false);
        };
        auto Batch=[&](UMaterialInterface* Material)
        {
            auto* Mesh=NewObject<UInstancedStaticMeshComponent>(this);
            Mount(Mesh,Material,false);
            return Mesh;
        };
        auto* Frame=Batch(Stone);
        auto* Trim=Batch(Brass);
        auto* Wood=Batch(Walnut);
        auto* Light=Batch(Glow);
        auto Part=[](UInstancedStaticMeshComponent* M,double X,double Y,double Z,FVector Size)
        {
            M->AddInstance(FTransform(FQuat::Identity,FVector(X,Y,Z),Size/100.));
        };
        // All coordinates in cabin space. The solid landing lives on the building.
        Part(Frame,0,0,-5,{216,174,10});
        Part(Frame,0,0,280,{216,174,10});
        Part(Frame,0,-83,138,{216,8,276});
        Part(Frame,0,82,263,{208,8,32});
        Part(Light,0,0,273,{149,123,3});
        Part(Trim,0,-71,99,{190,5,5});
        for(int32 Side:{-1,1})
        {
            Part(Frame,Side*104,0,138,{8,174,276});
            Part(Frame,Side*88,82,124,{32,8,248});
            Part(Wood,Side*49,-77,137,{96,4,249});
            Part(Wood,Side*98,0,137,{4,148,249});
            Part(Trim,Side*91,0,99,{5,143,5});
            Part(Trim,Side*74,76,123,{4,4,246});
            Part(Light,Side*78,75,134,{2,3,194});
            Part(Trim,Side*91,76,126,{15,4,53});
            for(int32 Button=0;Button<5;++Button)
                Part(Light,Side*91,73,111+Button*7,{5,2,2});
            Part(Trim,Side*76,0,273,{3,127,3});
            auto* Door=NewObject<UStaticMeshComponent>(this);
            Mount(Door,Brass,true);
            Door->SetRelativeLocation(FVector(Side*37,87,125));
            Door->SetRelativeScale3D({.738,.05,2.5});
            Door->RegisterComponent();
            Panels[C][Side>0]=Door;
        }
        Part(Trim,-88,75,177,{28,3,22});
        Part(Frame,-88,73,177,{26,2,20});
        for(auto* M:{Frame,Trim,Wood,Light})M->RegisterComponent();
        auto* Sign=NewObject<UTextRenderComponent>(this);
        Sign->SetupAttachment(Cab);
        Sign->SetRelativeLocationAndRotation(FVector(-88,71,177),FRotator(0,-90,0));
        Sign->SetHorizontalAlignment(EHTA_Center);
        Sign->SetVerticalAlignment(EVRTA_TextCenter);
        Sign->SetWorldSize(9);
        Sign->SetTextRenderColor(FColor(255,224,158));
        Sign->SetCastShadow(false);
        Sign->RegisterComponent();
        Signs[C]=Sign;
    }
    bBuilt=true;
}

void AVoyagerLifts::BuildHollowLandings(UStaticMesh* Cube,UMaterialInterface* Frame,UMaterialInterface* Brass,UMaterialInterface* Glow)
{
    // The orbital floor owns the permanent pawn barrier, including when a
    // passenger is looking out of the cab. Only the visible leaves swap.
    if(GetNetMode()==NM_DedicatedServer)return;
    auto Batch=[&](UMaterialInterface* Surface,bool BlocksSight)
    {
        auto* Mesh=NewObject<UInstancedStaticMeshComponent>(this);
        Mesh->SetupAttachment(GetRootComponent());
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetMaterial(0,Surface);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCastShadow(false);
        Mesh->SetCollisionEnabled(BlocksSight?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
        Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
        if(BlocksSight)Mesh->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        return Mesh;
    };
    auto* Trim=Batch(Frame,false);
    auto* Doors=Batch(Brass,true);
    auto* Lamps=Batch(Glow,false);
    HollowLeaves=Doors;
    const double Front=-Info.Depth*.5;
    for(int32 Level=0;Level<Info.FloorCount;++Level)
        for(int32 Car=0;Car<2;++Car)
        {
            const FVector Portal(CarX(Car),Front+209.,Level*Info.FloorHeight);
            auto Place=[&](UInstancedStaticMeshComponent* M,FVector At,FVector Size)
            {
                M->AddInstance(FTransform(FQuat::Identity,Portal+At,Size*.01));
            };
            for(double Side:{-1.,1.})
            {
                Place(Trim,{Side*92.5,0,125},{35,6,250});
                Place(Lamps,{Side*77.,4,125},{2,2,236});
                Place(Doors,{Side*37.5,0,125},{74.6,6,250});
            }
            Place(Trim,{0,0,265},{220,6,30});
            Place(Lamps,{0,4,256},{148,2,3});
            const double Button=Car?-95.:95.;
            Place(Trim,{Button,5,120},{18,5,42});
            Place(Lamps,{Button,8,120},{8,2,8});
        }
    for(auto* M:{Trim,Doors,Lamps})M->RegisterComponent();
}

void AVoyagerLifts::SetLandingOpen(int32 Car,int32 Floor)
{
    if(OpenFloors[Car]==Floor)return;
    if(City==VoyagerHollow::LiftCity)
    {
        if(auto* Leaves=HollowLeaves.Get())
        {
            auto Show=[&](int32 Level,bool Visible)
            {
                if(Level<0||Level>=Info.FloorCount)return;
                for(int32 Side=0;Side<2;++Side)
                {
                    const FVector P(CarX(Car)+(Side?37.5:-37.5),-Info.Depth*.5+209.,Level*Info.FloorHeight+125.);
                    const FTransform Pose(FQuat::Identity,P,Visible?FVector(.746,.06,2.5):FVector::ZeroVector);
                    Leaves->UpdateInstanceTransform((Level*2+Car)*2+Side,Pose,false,Side==1,true);
                }
            };
            Show(OpenFloors[Car],true);
            Show(Floor,false);
        }
        OpenFloors[Car]=Floor;
        return;
    }
    if(!Shell.IsValid())
        for(TActorIterator<AVoyagerSettlement> It(GetWorld());It;++It){Shell=*It;break;}
    if(!Shell.IsValid())return;
    if(OpenFloors[Car]>=0)Shell->SetLiftLanding(City,Building,Car,OpenFloors[Car],false);
    OpenFloors[Car]=INDEX_NONE;
    if(Floor>=0&&Shell->SetLiftLanding(City,Building,Car,Floor,true))OpenFloors[Car]=Floor;
}

void AVoyagerLifts::UpdateDamage()
{
    if(City==VoyagerHollow::LiftCity)return;
    const auto* D=AVoyagerDestruction::Find(GetWorld());
    if(!D||SeenDamage==D->Revision())return;
    SeenDamage=D->Revision();
    const auto* Damage=D->FindDamage(Voyager::HomeSystem,0,City,Building);
    const int32 Standing=AVoyagerDestruction::SurvivingFloors(Damage,Info.FloorCount);
    for(int32 C=0;C<2;++C)
    {
        auto& Car=Cars[C];
        const bool Broken=Standing<1||D->LiftDisabled(Damage,int32(CarX(C)),FMath::RoundToInt(-Info.Depth*.5),int32(Standing*Info.FloorHeight));
        if(Car.bDisabled==Broken && Car.To<Standing && (Car.From<Standing||Clock()>=uint64(Car.Arrive)))
        {
            Car.Selected=FMath::Min(Car.Selected,Standing-1);
            continue;
        }
        const lc::LiftJourney Journey{int32(Car.From*Info.FloorHeight),int32(Car.To*Info.FloorHeight),uint64(Car.Depart),uint64(Car.Arrive)};
        const int32 Stop=FMath::Clamp(FMath::RoundToInt(lc::LiftPosition(Journey,Clock())/Info.FloorHeight),0,FMath::Max(0,Standing-1));
        for(auto P:Car.Riders)Release(P,C,Stop);
        Car=FVoyagerLiftCar();
        Car.From=Car.To=Car.Selected=Stop;
        Car.bDisabled=Broken;
        ForceNetUpdate();
    }
}

void AVoyagerLifts::Tick(float Delta)
{
    Super::Tick(Delta);
    if(!bBuilt)Build();
    if(!bBuilt||Cars.Num()!=2)return;
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    if(State->SystemSeed!=Voyager::HomeSystem){if(HasAuthority())Destroy();return;}
    if(HasAuthority())UpdateDamage();
    const double Time=FMath::Max(0.,double(State->GetServerWorldTimeSeconds())*20.);
    const uint64 Now=uint64(Time);
    decltype(PreviousRiders) Current;
    for(int32 C=0;C<2;++C)
    {
        auto& Car=Cars[C];
        if(HasAuthority()&&Car.Riders.RemoveAll([](const auto& P)
        {
            if(!IsValid(P))return true;
            if(P->Health>0&&P->GetController())return false;
            P->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
            return true;
        }))ForceNetUpdate();

        auto* Cab=Cabs[C];
        if(Cab->IsVisible()==Car.bDisabled)
        {
            Cab->SetVisibility(!Car.bDisabled,true);
            for(auto* Panel:Panels[C])Panel->SetCollisionEnabled(Car.bDisabled?ECollisionEnabled::NoCollision:ECollisionEnabled::QueryOnly);
        }
        if(Car.bDisabled){SetLandingOpen(C,INDEX_NONE);continue;}
        // Client clocks can reach the end of the interpolation before the
        // authority. Confirm arrival through the existing replicated endpoints
        // so a displayed exit prompt can never race the server interlock.
        if(HasAuthority()&&Car.From!=Car.To&&Now>=uint64(Car.Arrive))
        {
            Car.From=Car.To;
            ForceNetUpdate();
        }
        const lc::LiftJourney Journey{int32(Car.From*Info.FloorHeight),int32(Car.To*Info.FloorHeight),uint64(Car.Depart),uint64(Car.Arrive)};
        const double Z=FMath::Lerp(double(lc::LiftPosition(Journey,Now)),double(lc::LiftPosition(Journey,Now+1)),Time-double(Now));
        if(PresentedHeight[C]!=Z)
        {
            PresentedHeight[C]=Z;
            Cab->SetRelativeLocation({CarX(C),-Info.Depth*.5+Centre,Z});
            const int32 Level=FMath::RoundToInt(Z/Info.FloorHeight)+(City==VoyagerHollow::LiftCity?0:1);
            if(Indicated[C]!=Level)
            {
                Indicated[C]=Level;
                const FString Caption=Level==0?FString::Printf(TEXT("%s  L"),C?TEXT("B"):TEXT("A")):
                    FString::Printf(TEXT("%s %02d"),C?TEXT("B"):TEXT("A"),Level);
                Signs[C]->SetText(FText::FromString(Caption));
            }
        }
        // Only replace the stationary leaves while a passenger is at this stop.
        // Close during the interlock, before the car moves off the sill.
        const bool Open=!Car.Riders.IsEmpty() && Car.From==Car.To;
        const double Slide=Car.Riders.IsEmpty()||(!Open&&Now>=Journey.departTick)?0.:
            FMath::FInterpConstantTo(Aperture[C],Open?1.:0.,double(Delta),1.85);
        SetLandingOpen(C,Open||Slide>0?FMath::RoundToInt(Z/Info.FloorHeight):INDEX_NONE);
        if(Aperture[C]!=Slide)
        {
            Aperture[C]=Slide;
            const double Offset=37.+74.*FMath::SmoothStep(0.,1.,Slide);
            for(int32 I=0;I<2;++I)Panels[C][I]->SetRelativeLocation({I?Offset:-Offset,87,125});
        }
        for(int32 I=0;I<Car.Riders.Num();++I)
        {
            auto* P=Car.Riders[I].Get();
            if(!IsValid(P))continue;
            Current.Add(P);
            if(P->GetCharacterMovement()->MovementMode!=MOVE_None)P->GetCharacterMovement()->DisableMovement();
            const FVector Seat=Cab->GetComponentTransform().TransformPosition(FVector(I%2?49:-49,I/2?36:-36,96));
            if((HasAuthority()||P->IsLocallyControlled())&&!P->GetActorLocation().Equals(Seat,.01))
                P->SetActorLocation(Seat,false);
        }
    }
    for(auto P:PreviousRiders)
        if(P.IsValid()&&!Current.Contains(P)&&P->GetCharacterMovement()->MovementMode==MOVE_None)
            P->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    PreviousRiders=MoveTemp(Current);
}

void AVoyagerLifts::EndPlay(const EEndPlayReason::Type Reason)
{
    for(int32 C=0;C<2;++C)if(OpenFloors[C]>=0)SetLandingOpen(C,INDEX_NONE);
    for(auto P:PreviousRiders)if(P.IsValid())P->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Super::EndPlay(Reason);
}
