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
namespace {double CarX(int32 Car){return Car?600:-600;}}
AVoyagerLifts::AVoyagerLifts(){
    bReplicates=true;SetReplicateMovement(false);SetNetCullDistanceSquared(900000000.);SetNetUpdateFrequency(10);PrimaryActorTick.bCanEverTick=true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("LiftRoot")));
    Shaft=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Shaft"));Doors=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("LandingDoors"));Cabin=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Cabins"));
    for(auto* M:{Shaft.Get(),Doors.Get(),Cabin.Get()}){M->SetupAttachment(GetRootComponent());M->SetMobility(EComponentMobility::Movable);M->SetGenerateOverlapEvents(false);M->SetCanEverAffectNavigation(false);M->SetCollisionProfileName(TEXT("BlockAll"));}
    Cabin->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);Cars.SetNum(2);
}
void AVoyagerLifts::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const {Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerLifts,City);DOREPLIFETIME(AVoyagerLifts,Building);DOREPLIFETIME(AVoyagerLifts,Cars);}
uint64 AVoyagerLifts::Clock()const{const auto* S=GetWorld()->GetGameState<AVoyagerState>();return uint64(FMath::Max(0.,double(S?S->GetServerWorldTimeSeconds():0))*20);}
int32 AVoyagerLifts::Floors()const{auto* D=AVoyagerDestruction::Find(GetWorld());return AVoyagerDestruction::SurvivingFloors(D?D->FindDamage(Voyager::HomeSystem,0,City,Building):nullptr,Info.FloorCount);}
int32 AVoyagerLifts::Rider(const AVoyagerCharacter* Pawn)const{for(int32 I=0;I<Cars.Num();++I)if(Cars[I].Riders.Contains(Pawn))return I;return INDEX_NONE;}
bool AVoyagerLifts::Occupied()const{for(const auto& C:Cars)if(!C.Riders.IsEmpty())return true;return false;}
FVector AVoyagerLifts::Landing(int32 Car,int32 Floor)const{return Info.Floor+Info.Forward*CarX(Car)+Info.Right*(-Info.Depth*.5+160)+Info.Up*(Floor*Info.FloorHeight+96);}
int32 AVoyagerLifts::ArrivedFloor(int32 Car)const{return Cars.IsValidIndex(Car)&&Clock()>=uint64(Cars[Car].Arrive)?Cars[Car].To:INDEX_NONE;}
int32 AVoyagerLifts::Near(const AVoyagerCharacter* Pawn,int32& Floor)const{
    if(!bBuilt||!Pawn)return INDEX_NONE;const FVector L=Info.Rotation.UnrotateVector(Pawn->GetActorLocation()-Info.Floor);
    Floor=FMath::RoundToInt((L.Z-96)/Info.FloorHeight);if(Floor<0||Floor>=Floors()||FMath::Abs(L.Z-(Floor*Info.FloorHeight+96))>120)return INDEX_NONE;
    for(int32 C=0;C<2;++C)if(FMath::Abs(L.X-CarX(C))<190&&FMath::Abs(L.Y+Info.Depth*.5-130)<260)return C;return INDEX_NONE;
}
AVoyagerLifts* AVoyagerLifts::ForPawn(const AVoyagerCharacter* Pawn){if(!Pawn)return nullptr;for(TActorIterator<AVoyagerLifts> It(Pawn->GetWorld());It;++It){int32 F=0;if(It->Rider(Pawn)!=INDEX_NONE||It->Near(Pawn,F)!=INDEX_NONE)return *It;}return nullptr;}
FString AVoyagerLifts::Prompt(const AVoyagerCharacter* Pawn)const{
    const int32 R=Rider(Pawn);if(R!=INDEX_NONE){const auto& C=Cars[R];if(Clock()<uint64(C.Arrive))return FString::Printf(TEXT("LIFT %s / TRAVELLING TO FLOOR %02d"),R?TEXT("B"):TEXT("A"),C.To+1);
        if(C.Riders[0]!=Pawn)return TEXT("E  LEAVE ELEVATOR / LEAD PASSENGER SELECTS DESTINATION");
        return C.Selected==C.To?TEXT("E  LEAVE ELEVATOR / WHEEL SELECT ANOTHER FLOOR"):FString::Printf(TEXT("E  GO TO FLOOR %02d / WHEEL SELECT FLOOR / SHIFT: 10 FLOORS"),C.Selected+1);}
    int32 F=0;const int32 N=Near(Pawn,F);if(N==INDEX_NONE)return {};return ArrivedFloor(N)==F?FString::Printf(TEXT("E  BOARD LIFT %s / FLOOR %02d"),N?TEXT("B"):TEXT("A"),F+1):TEXT("E  CALL ELEVATOR / WAIT BEHIND THE DOORS");
}
void AVoyagerLifts::Release(AVoyagerCharacter* Pawn,int32 Car,int32 Floor){if(!IsValid(Pawn))return;const int32 Seat=(ExitSlots[Car]++)%4;
    Pawn->SetActorLocation(Landing(Car,FMath::Clamp(Floor,0,FMath::Max(0,Floors()-1)))+Info.Forward*(Seat%2?65:-65)+Info.Right*((Seat/2)*100),false);Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);Pawn->ForceNetUpdate();}
bool AVoyagerLifts::Select(AVoyagerCharacter* Pawn,int32 Step){if(!HasAuthority()||!Pawn||Pawn->Health<=0||(Step!=-1&&Step!=1&&Step!=-10&&Step!=10))return false;const int32 R=Rider(Pawn);if(R==INDEX_NONE)return false;auto& C=Cars[R];if(C.Riders[0]!=Pawn||Clock()<uint64(C.Arrive))return true;C.Selected=FMath::Clamp(C.Selected+Step,0,FMath::Max(0,Floors()-1));ForceNetUpdate();return true;}
bool AVoyagerLifts::TryInteract(AVoyagerCharacter* Pawn){
    if(!HasAuthority()||!Pawn||Pawn->Health<=0||!Pawn->GetController()||!bBuilt)return false;const int32 R=Rider(Pawn);int32 F=0;const int32 N=R!=INDEX_NONE?R:Near(Pawn,F);if(N==INDEX_NONE)return false;auto& C=Cars[N];const uint64 Now=Clock();
    auto Travel=[&](int32 To){const auto J=lc::StartLift(int32(C.To*Info.FloorHeight),int32(To*Info.FloorHeight),Now,Info.FloorCount>40?100:20);C.From=C.To;C.To=To;C.Depart=int64(J.departTick);C.Arrive=int64(J.arriveTick);C.Selected=To;ForceNetUpdate();};
    if(Now<uint64(C.Arrive))return true;
    if(R!=INDEX_NONE){if(C.Selected==C.To||C.Riders[0]!=Pawn){Release(Pawn,R,C.To);C.Riders.Remove(Pawn);ForceNetUpdate();}else if(C.Riders[0]==Pawn)Travel(C.Selected);return true;}
    if(C.To!=F){if(C.Riders.IsEmpty())Travel(F);return true;}
    if(C.Riders.Num()>=4)return true;
    if(C.Riders.IsEmpty()){C.Selected=F==0?FMath::Min(1,Floors()-1):0;ExitSlots[N]=0;}
    C.Riders.Add(Pawn);Pawn->GetCharacterMovement()->DisableMovement();
    const FRotator Facing=Voyager::TangentRotation(Info.Up,Info.Right);
    if(auto* PC=Cast<APlayerController>(Pawn->GetController())){PC->SetControlRotation(Facing);PC->ClientSetRotation(Facing,true);}
    ForceNetUpdate();return true;
}
void AVoyagerLifts::Build(){
    if(!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,City,Building,Info)||!Supports(Info))return;
    SetActorLocationAndRotation(Info.Floor,Info.Rotation);auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    for(auto* M:{Shaft.Get(),Doors.Get(),Cabin.Get()})M->SetStaticMesh(Cube);
    Shaft->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.16f,.19f,.21f)));Doors->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.35f,.40f,.43f)));Cabin->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.52f,.57f,.56f)));
    const double Y=-Info.Depth*.5,H=Info.FloorCount*Info.FloorHeight;
    auto Add=[](UInstancedStaticMeshComponent* M,FVector P,FVector S){M->AddInstance(FTransform(FQuat::Identity,P,S/100.));};
    for(int32 C=0;C<2;++C){const double X=CarX(C);
        for(int32 Side:{-1,1})Add(Shaft,FVector(X+Side*150,Y-180,H*.5),FVector(24,350,H));
        Add(Shaft,FVector(X,Y-360,H*.5),FVector(324,24,H));Add(Shaft,FVector(X,Y-180,H+20),FVector(324,380,40));
        for(int32 F=0;F<Info.FloorCount;++F){const double Z=F*Info.FloorHeight;
            Add(Shaft,FVector(X,Y-20,Z-10),FVector(290,90,20));
            for(int32 Side:{-1,1}){Add(Shaft,FVector(X+Side*110,Y-25,Z+150),FVector(24,45,300));Add(Doors,FVector(X+Side*49,Y-30,Z+143),FVector(98,16,286));}
            Add(Shaft,FVector(X,Y-25,Z+295),FVector(244,45,24));}}
    // One shared cabin mesh, transformed for each car. Open toward the landing doors.
    auto Part=[&](FVector P,FVector S){CarParts.Add(FTransform(FQuat::Identity,P,S/100.));};
    Part(FVector(0,0,-10),FVector(276,320,20));Part(FVector(0,0,315),FVector(276,320,20));Part(FVector(0,-150,150),FVector(276,12,300));
    for(int32 Side:{-1,1}){Part(FVector(Side*132,0,150),FVector(12,300,300));Part(FVector(Side*110,0,95),FVector(12,270,10));}
    for(int32 C=0;C<2;++C)for(const auto& T:CarParts)Cabin->AddInstance(T);
    for(int32 I=0;I<Shaft->GetInstanceCount();++I){FTransform T;Shaft->GetInstanceTransform(I,T,false);ShaftParts.Add(T);}
    bBuilt=true;
}
void AVoyagerLifts::Tick(float D){
    Super::Tick(D);if(!bBuilt)Build();if(!bBuilt||Cars.Num()!=2)return;const uint64 Now=Clock();const int32 LiveFloors=Floors();
    const auto* S=GetWorld()->GetGameState<AVoyagerState>();if(!S||S->SystemSeed!=Voyager::HomeSystem||LiveFloors<1){if(HasAuthority()){for(int32 C=0;C<2;++C){for(auto P:Cars[C].Riders)Release(P,C,0);Cars[C].Riders.Reset();}Destroy();}return;}
    if(PresentedFloors!=LiveFloors){PresentedFloors=LiveFloors;OpenFloors[0]=OpenFloors[1]=-2;
        const double Ceiling=LiveFloors*Info.FloorHeight;
        for(int32 I=0;I<ShaftParts.Num();++I){FTransform T=ShaftParts[I];FVector Size=T.GetScale3D(),P=T.GetLocation();const double Low=P.Z-Size.Z*50,High=P.Z+Size.Z*50;
            if(Low>=Ceiling)Size=FVector::ZeroVector;else if(High>Ceiling){P.Z=(Low+Ceiling)*.5;Size.Z=(Ceiling-Low)/100.;}T.SetLocation(P);T.SetScale3D(Size);Shaft->UpdateInstanceTransform(I,T,false,false,true);}Shaft->MarkRenderStateDirty();}
    TArray<TWeakObjectPtr<AVoyagerCharacter>> Current;
    for(int32 C=0;C<2;++C){auto& Car=Cars[C];if(HasAuthority()){
        Car.Riders.RemoveAll([](const auto& P){if(!IsValid(P))return true;if(P->Health<=0||!P->GetController()){P->GetCharacterMovement()->SetMovementMode(MOVE_Falling);return true;}return false;});
        if(Car.To>=LiveFloors||Car.From>=LiveFloors){for(auto P:Car.Riders)Release(P,C,LiveFloors-1);Car=FVoyagerLiftCar();Car.From=Car.To=Car.Selected=LiveFloors-1;ForceNetUpdate();}}
        const lc::LiftJourney J{int32(Car.From*Info.FloorHeight),int32(Car.To*Info.FloorHeight),uint64(Car.Depart),uint64(Car.Arrive)};const double Fraction=FMath::Clamp(double(S->GetServerWorldTimeSeconds())*20.-double(Now),0.,1.);
        const double Z=FMath::Lerp(double(lc::LiftPosition(J,Now)),double(lc::LiftPosition(J,Now+1)),Fraction);
        if(PresentedHeight[C]!=Z){PresentedHeight[C]=Z;
            for(int32 I=0;I<CarParts.Num();++I){FTransform T=CarParts[I];T.AddToTranslation(FVector(CarX(C),-Info.Depth*.5-185,Z));Cabin->UpdateInstanceTransform(C*CarParts.Num()+I,T,false,false,true);}
            Cabin->MarkRenderStateDirty();}
        const int32 OpenFloor=Now>=uint64(Car.Arrive)?Car.To:INDEX_NONE;
        if(OpenFloors[C]!=OpenFloor){OpenFloors[C]=OpenFloor;
        for(int32 F=0;F<Info.FloorCount;++F){const bool Open=OpenFloor==F;
            for(int32 Side=0;Side<2;++Side){const int32 Index=(C*Info.FloorCount+F)*2+Side;const double X=CarX(C)+(Side?1:-1)*(49+(Open?101:0));
                Doors->UpdateInstanceTransform(Index,FTransform(FQuat::Identity,FVector(X,-Info.Depth*.5-30,F*Info.FloorHeight+143),F<LiveFloors?FVector(.98,.16,2.86):FVector::ZeroVector),false,false,true);}}
        Doors->MarkRenderStateDirty();}
        for(int32 I=0;I<Car.Riders.Num();++I)if(auto* P=Car.Riders[I].Get();IsValid(P)){Current.Add(P);P->GetCharacterMovement()->DisableMovement();
            if(HasAuthority()||P->IsLocallyControlled())P->SetActorLocation(Info.Floor+Info.Rotation.RotateVector(FVector(CarX(C)+(I%2?60:-60),-Info.Depth*.5-130-(I/2)*100,Z+96)),false);}}
    for(auto P:PreviousRiders)if(P.IsValid()&&!Current.Contains(P))P->GetCharacterMovement()->SetMovementMode(MOVE_Walking);PreviousRiders=MoveTemp(Current);
}
void AVoyagerLifts::EndPlay(const EEndPlayReason::Type Reason){for(auto& C:Cars)for(auto P:C.Riders)if(IsValid(P))P->GetCharacterMovement()->SetMovementMode(MOVE_Walking);Super::EndPlay(Reason);}
