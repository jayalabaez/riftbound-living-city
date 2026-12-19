#include "VoyagerLifts.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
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
int32 AVoyagerLifts::Floors()const{auto* D=AVoyagerDestruction::Find(GetWorld());return AVoyagerDestruction::SurvivingFloors(D?D->FindDamage(Voyager::HomeSystem,0,City,Building):nullptr,Info.FloorCount);}
int32 AVoyagerLifts::Rider(const AVoyagerCharacter* Pawn)const{for(int32 I=0;I<Cars.Num();++I)if(Cars[I].Riders.Contains(Pawn))return I;return INDEX_NONE;}
bool AVoyagerLifts::Occupied()const{for(const auto& C:Cars)if(!C.Riders.IsEmpty())return true;return false;}
FVector AVoyagerLifts::Landing(int32 Car,int32 Floor)const{return Info.Floor+Info.Forward*CarX(Car)+Info.Right*(-Info.Depth*.5+Exit)+Info.Up*(Floor*Info.FloorHeight+96);}
int32 AVoyagerLifts::ArrivedFloor(int32 Car)const{return Cars.IsValidIndex(Car)&&Clock()>=uint64(Cars[Car].Arrive)?Cars[Car].To:INDEX_NONE;}
int32 AVoyagerLifts::Near(const AVoyagerCharacter* Pawn,int32& Floor)const{
    if(!bBuilt||!Pawn||Cars.Num()!=2)return INDEX_NONE;const FVector L=Info.Rotation.UnrotateVector(Pawn->GetActorLocation()-Info.Floor);
    Floor=FMath::RoundToInt((L.Z-96)/Info.FloorHeight);if(Floor<0||Floor>=Floors()||FMath::Abs(L.Z-(Floor*Info.FloorHeight+96))>120)return INDEX_NONE;
    for(int32 C=0;C<2;++C)if(FMath::Abs(L.X-CarX(C))<150&&FMath::Abs(L.Y+Info.Depth*.5-302)<90)return C;return INDEX_NONE;
}
AVoyagerLifts* AVoyagerLifts::ForPawn(const AVoyagerCharacter* Pawn){if(!Pawn)return nullptr;for(TActorIterator<AVoyagerLifts> It(Pawn->GetWorld());It;++It){int32 F=0;if(It->Rider(Pawn)!=INDEX_NONE||It->Near(Pawn,F)!=INDEX_NONE)return *It;}return nullptr;}
FString AVoyagerLifts::Prompt(const AVoyagerCharacter* Pawn)const{
    const int32 R=Rider(Pawn);if(R!=INDEX_NONE){const auto& C=Cars[R];if(Clock()<uint64(C.Arrive))return FString::Printf(TEXT("LIFT %s / TRAVELLING TO FLOOR %02d"),R?TEXT("B"):TEXT("A"),C.To+1);
        if(C.Riders[0]!=Pawn)return TEXT("E  LEAVE ELEVATOR / LEAD PASSENGER SELECTS DESTINATION");
        return C.Selected==C.To?TEXT("E  LEAVE ELEVATOR / WHEEL SELECT ANOTHER FLOOR"):FString::Printf(TEXT("E  GO TO FLOOR %02d / WHEEL SELECT FLOOR / SHIFT: 10 FLOORS"),C.Selected+1);}
    int32 F=0;const int32 N=Near(Pawn,F);if(N==INDEX_NONE)return {};
    if(Cars[N].bDisabled)return TEXT("LIFT OUT OF SERVICE / USE THE OTHER LIFT OR STAIRS");
    if(ArrivedFloor(N)==INDEX_NONE)return FString::Printf(TEXT("LIFT %s / EN ROUTE TO FLOOR %02d"),N?TEXT("B"):TEXT("A"),Cars[N].To+1);
    if(!Cars[N].Riders.IsEmpty()&&ArrivedFloor(N)!=F)return TEXT("LIFT OCCUPIED / TRY THE OTHER CAR");
    return ArrivedFloor(N)==F?FString::Printf(TEXT("E  BOARD LIFT %s / FLOOR %02d"),N?TEXT("B"):TEXT("A"),F+1):TEXT("E  CALL ELEVATOR / WAIT BEHIND THE DOORS");
}
void AVoyagerLifts::Release(AVoyagerCharacter* Pawn,int32 Car,int32 Floor)
{
    if(!IsValid(Pawn))return;
    const int32 Seat=(ExitSlots[Car]++)%4;
    const FVector ExitPoint=Landing(Car,FMath::Clamp(Floor,0,FMath::Max(0,Floors()-1)))
        +Info.Forward*(Seat%2?65:-65)+Info.Right*((Seat/2)*82);
    Pawn->SetActorLocation(ExitPoint,false);
    // Look along the lobby towards the main passage on disembarkation.
    if(auto* PC=Cast<APlayerController>(Pawn->GetController()))
    {
        const FRotator Facing=Voyager::TangentRotation(Info.Up,Info.Forward*(Car?-1.:1.)+Info.Right*.14);
        PC->SetControlRotation(Facing);
        PC->ClientSetRotation(Facing,true);
    }
    Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Pawn->ForceNetUpdate();
}
bool AVoyagerLifts::Select(AVoyagerCharacter* Pawn,int32 Step){if(!HasAuthority()||!Pawn||Pawn->Health<=0||(Step!=-1&&Step!=1&&Step!=-10&&Step!=10))return false;const int32 R=Rider(Pawn);if(R==INDEX_NONE)return false;auto& C=Cars[R];if(C.Riders[0]!=Pawn||Clock()<uint64(C.Arrive))return true;C.Selected=FMath::Clamp(C.Selected+Step,0,FMath::Max(0,Floors()-1));ForceNetUpdate();return true;}
bool AVoyagerLifts::TryInteract(AVoyagerCharacter* Pawn){
    if(!HasAuthority()||!Pawn||Pawn->Health<=0||!Pawn->GetController()||!bBuilt)return false;
    UpdateDamage();
    const int32 R=Rider(Pawn);int32 F=0;const int32 N=R!=INDEX_NONE?R:Near(Pawn,F);if(N==INDEX_NONE)return false;auto& C=Cars[N];const uint64 Now=Clock();
    auto Travel=[&](int32 To){const auto J=lc::StartLift(int32(C.To*Info.FloorHeight),int32(To*Info.FloorHeight),Now,42,16);C.From=C.To;C.To=To;C.Depart=int64(J.departTick);C.Arrive=int64(J.arriveTick);C.Selected=To;ForceNetUpdate();};
    if(C.bDisabled||Now<uint64(C.Arrive))return true;
    if(R!=INDEX_NONE){if(C.Selected==C.To||C.Riders[0]!=Pawn){Release(Pawn,R,C.To);C.Riders.Remove(Pawn);ForceNetUpdate();}else if(C.Riders[0]==Pawn)Travel(C.Selected);return true;}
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
    if(!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,City,Building,Info)||!Supports(Info))return;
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

void AVoyagerLifts::SetLandingOpen(int32 Car,int32 Floor)
{
    if(OpenFloors[Car]==Floor)return;
    if(!Shell.IsValid())
        for(TActorIterator<AVoyagerSettlement> It(GetWorld());It;++It){Shell=*It;break;}
    if(!Shell.IsValid())return;
    if(OpenFloors[Car]>=0)Shell->SetLiftLanding(City,Building,Car,OpenFloors[Car],false);
    OpenFloors[Car]=INDEX_NONE;
    if(Floor>=0&&Shell->SetLiftLanding(City,Building,Car,Floor,true))OpenFloors[Car]=Floor;
}

void AVoyagerLifts::UpdateDamage()
{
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
        const lc::LiftJourney Journey{int32(Car.From*Info.FloorHeight),int32(Car.To*Info.FloorHeight),uint64(Car.Depart),uint64(Car.Arrive)};
        const double Z=FMath::Lerp(double(lc::LiftPosition(Journey,Now)),double(lc::LiftPosition(Journey,Now+1)),Time-double(Now));
        if(PresentedHeight[C]!=Z)
        {
            PresentedHeight[C]=Z;
            Cab->SetRelativeLocation({CarX(C),-Info.Depth*.5+Centre,Z});
            const int32 Level=FMath::RoundToInt(Z/Info.FloorHeight)+1;
            if(Indicated[C]!=Level)
            {
                Indicated[C]=Level;
                Signs[C]->SetText(FText::FromString(FString::Printf(TEXT("%s %02d"),C?TEXT("B"):TEXT("A"),Level)));
            }
        }
        // Only replace the stationary leaves while a passenger is at this stop.
        // Close during the interlock, before the car moves off the sill.
        const bool Open=!Car.Riders.IsEmpty() && Now>=Journey.arriveTick;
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
