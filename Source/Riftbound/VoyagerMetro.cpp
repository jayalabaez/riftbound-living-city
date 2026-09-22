#include "VoyagerMetro.h"
#include "VoyagerMetroLayout.h"
#include "VoyagerExcavation.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "RiftVisual.h"
#include "livingcity/world/MetroTransit.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
namespace {
lc::MetroPhase Phase(const UWorld* W){const auto* S=W->GetGameState<AVoyagerState>();return lc::CapitalMetroPhase(uint64(FMath::Max(0.,double(S?S->GetServerWorldTimeSeconds():0))*20.));}
}
AVoyagerMetro::AVoyagerMetro(){
    bReplicates=true;bAlwaysRelevant=true;SetReplicateMovement(false);PrimaryActorTick.bCanEverTick=true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("MetroRoot")));
    Structure=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Concourse"));
    Rail=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Rail"));
    Lights=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Lighting"));
    Train=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("MetroCars"));
    for(auto* M:{Structure.Get(),Rail.Get(),Lights.Get(),Train.Get()}){M->SetupAttachment(GetRootComponent());M->SetMobility(EComponentMobility::Movable);M->SetCollisionEnabled(ECollisionEnabled::NoCollision);M->SetCanEverAffectNavigation(false);M->SetGenerateOverlapEvents(false);}
}
void AVoyagerMetro::BeginPlay(){Super::BeginPlay();SetActorLocationAndRotation(VoyagerMetroLayout::Origin(),VoyagerMetroLayout::Basis());}
void AVoyagerMetro::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const {Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerMetro,bReady);DOREPLIFETIME(AVoyagerMetro,Riders);}
AVoyagerMetro* AVoyagerMetro::Find(const UWorld* W){for(TActorIterator<AVoyagerMetro> It(W);It;++It)return *It;return nullptr;}
void AVoyagerMetro::Build(){
    auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    for(auto* M:{Structure.Get(),Rail.Get(),Lights.Get(),Train.Get()})M->SetStaticMesh(Cube);
    Structure->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.38f,.4f,.37f)));Rail->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.09f,.12f,.14f)));
    Lights->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.48f,.58f,.60f),true));Train->SetMaterial(0,RiftVisual::Material(this,FLinearColor(.28f,.4f,.39f)));
    Structure->SetCollisionProfileName(TEXT("BlockAll"));Structure->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    auto Add=[](UInstancedStaticMeshComponent* M,FVector P,FVector Size){M->AddInstance(FTransform(FQuat::Identity,P,Size/100.));};
    Add(Structure,FVector(0,0,-2710),FVector(1150,54000,80));
    for(int32 Side:{-1,1})Add(Rail,FVector(Side*90,0,-2630),FVector(16,54000,60));
    for(int32 Y=-27000;Y<=27000;Y+=1500){for(int32 Side:{-1,1})Add(Rail,FVector(Side*660,Y,-1800),FVector(50,80,1500));Add(Lights,FVector(0,Y,-1060),FVector(350,80,12));}
    auto Sign=[&](FVector P,const FString& Text,float Size,float Yaw=0){auto* T=NewObject<UTextRenderComponent>(this);AddInstanceComponent(T);T->SetupAttachment(GetRootComponent());T->SetRelativeLocation(P);T->SetRelativeRotation(FRotator(0,Yaw,0));T->SetText(FText::FromString(Text));T->SetWorldSize(Size);T->SetTextRenderColor(FColor(193,223,218));T->SetCollisionEnabled(ECollisionEnabled::NoCollision);T->RegisterComponent();Signs.Add(T);};
    for(int32 Station=0;Station<2;++Station){const double Y=Station?26000:-26000;
        Add(Structure,FVector(1100,Y,-2620),FVector(1500,4400,140));
        for(int32 I=0;I<33;++I){const auto P=VoyagerMetroLayout::Stairs(Station,I/32.);for(int32 Side:{-1,1})Add(Structure,P+FVector(0,Side*370,230),FVector(170,40,700));}
        // 148 real 18 cm steps, 31 cm treads; no teleporting through a terrain lid.
        for(int32 I=0;I<148;++I){const auto P=VoyagerMetroLayout::Stairs(Station,I/147.);Add(Structure,P-FVector(0,0,14),FVector(4600./147+2,320,28));
            if(I%12==0)for(int32 Side:{-1,1})Add(Rail,P+FVector(0,Side*190,70),FVector(12,12,140));}
        Add(Structure,VoyagerMetroLayout::Stairs(Station,0)+FVector(180,0,-35),FVector(400,450,70));
        Sign(VoyagerMetroLayout::Stairs(Station,0)+FVector(200,240,250),Station?TEXT("METRO / NORTH GATE\nSTAIRS TO PLATFORM"):TEXT("METRO / SOUTH GATE\nSTAIRS TO PLATFORM"),65);
        Sign(FVector(1700,Y,-2100),TEXT("CAPITAL LINE\nE  BOARD DURING STOP"),50,180);
        for(int32 I=-2;I<=2;++I)Add(Lights,FVector(1100,Y+I*700,-1000),FVector(380,90,12));
    }
    auto Part=[&](FVector P,FVector Size){CarParts.Add(FTransform(FQuat::Identity,P,Size/100.));Train->AddInstance(CarParts.Last());};
    for(int32 Car=-1;Car<=1;++Car){const double Y=Car*1120.;Part(FVector(0,Y,-2570),FVector(440,1060,40));Part(FVector(0,Y,-2180),FVector(440,1060,35));
        for(int32 Side:{-1,1}){Part(FVector(Side*220,Y,-2505),FVector(20,1060,90));for(int32 End:{-1,1})Part(FVector(Side*220,Y+End*450,-2300),FVector(25,70,220));
            Part(FVector(Side*140,Y,-2520),FVector(95,720,60));}
        for(int32 End:{-1,1})Part(FVector(0,Y+End*515,-2370),FVector(440,25,340));}
    if(GetNetMode()!=NM_DedicatedServer)for(int32 I=0;I<7;++I){auto* Light=NewObject<UPointLightComponent>(this);AddInstanceComponent(Light);Light->SetupAttachment(GetRootComponent());Light->SetMobility(EComponentMobility::Movable);Light->SetIntensity(4500.f);Light->SetAttenuationRadius(I<3?1000.f:2800.f);Light->SetCastShadows(false);Light->SetLightColor(FLinearColor(.85f,.91f,1.f));Light->RegisterComponent();
        Light->SetRelativeLocation(I<3?FVector(0,(I-1)*1120,-2250):FVector(1100,I<5?-26000:26000,-1300)+FVector(0,I%2?1100:-1100,0));CabinLights.Add(Light);}
    bBuilt=true;
}
FString AVoyagerMetro::Prompt(const AVoyagerCharacter* Pawn) const {
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!Pawn||!State||State->SystemSeed!=Voyager::HomeSystem||!bReady)return {};
    const auto P=Phase(GetWorld());if(Riders.Contains(Pawn))return P.station>=0?TEXT("E  LEAVE METRO AT PLATFORM"):TEXT("CAPITAL METRO / NEXT STOP / PLEASE REMAIN ABOARD");
    const auto L=VoyagerMetroLayout::Local(Pawn->GetActorLocation());
    if(L.X>300&&L.X<2050&&FMath::Abs(L.Z+2450)<350&&FMath::Min(FMath::Abs(L.Y-26000),FMath::Abs(L.Y+26000))<1800)
        return P.station>=0&&FMath::Abs(L.Y-P.positionCm)<1900?TEXT("E  BOARD CAPITAL METRO"):TEXT("CAPITAL METRO / WAIT ON PLATFORM");
    return {};
}
bool AVoyagerMetro::TryInteract(AVoyagerCharacter* Pawn){
    if(!HasAuthority()||!Pawn||Pawn->Health<=0||!Pawn->GetController()||Prompt(Pawn).IsEmpty())return false;
    const auto P=Phase(GetWorld());const int32 Seat=Riders.IndexOfByKey(Pawn);auto* PC=Cast<AVoyagerController>(Pawn->GetController());
    if(P.station<0){if(PC)PC->Notify(TEXT("The train stops at each platform. Wait for the doors."));return true;}
    if(Seat!=INDEX_NONE){Riders.RemoveAt(Seat);Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);Pawn->SetActorLocation(VoyagerMetroLayout::Point(FVector(1100,P.positionCm,-2455)),false);Pawn->ForceNetUpdate();ForceNetUpdate();return true;}
    const FVector L=VoyagerMetroLayout::Local(Pawn->GetActorLocation());if(FMath::Abs(L.Y-P.positionCm)>1900)return true;
    if(Riders.Num()>=4){if(PC)PC->Notify(TEXT("This service is full. Wait for the next train."));return true;}
    Riders.Add(Pawn);Pawn->GetController()->SetControlRotation(Voyager::TangentRotation(VoyagerMetroLayout::Basis().GetAxisZ(),VoyagerMetroLayout::Basis().GetAxisY()*(P.station==0?1:-1)));Pawn->GetCharacterMovement()->DisableMovement();ForceNetUpdate();return true;
}
void AVoyagerMetro::Tick(float D){
    Super::Tick(D);auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    const bool Active=State->SystemSeed==Voyager::HomeSystem&&!State->bTransitioning;
    SetActorHiddenInGame(!Active);
    if(!Active){Structure->SetCollisionEnabled(ECollisionEnabled::NoCollision);if(HasAuthority()){for(auto P:Riders)if(IsValid(P))P->GetCharacterMovement()->SetMovementMode(MOVE_Walking);Riders.Reset();bReady=false;NextSegment=0;}return;}
    if(!bBuilt)Build();Structure->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    if(HasAuthority()&&!bReady&&GetWorld()->TimeSeconds>=NextBuild){NextBuild=GetWorld()->TimeSeconds+.1;
        if(auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))for(int32 I=0;I<2&&NextSegment<VoyagerMetroLayout::TotalCuts;++I){if(!Store->ConstructMetroSegment(NextSegment))break;++NextSegment;}
        if(NextSegment>=VoyagerMetroLayout::TotalCuts){bReady=true;ForceNetUpdate();UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO READY segments=%d"),NextSegment);}}
    if(HasAuthority())Riders.RemoveAll([](const auto& P){if(!IsValid(P))return true;if(P->Health<=0||!P->GetController()){P->GetCharacterMovement()->SetMovementMode(MOVE_Walking);return true;}return false;});
    const auto P=Phase(GetWorld());
    for(int32 I=0;I<FMath::Min(3,CabinLights.Num());++I)CabinLights[I]->SetRelativeLocation(FVector(0,P.positionCm+(I-1)*1120,-2250));
    for(int32 I=0;I<CarParts.Num();++I){FTransform T=CarParts[I];T.AddToTranslation(FVector(0,P.positionCm,0));Train->UpdateInstanceTransform(I,T,false,false,true);}Train->MarkRenderStateDirty();
    for(auto Old:LocalRiders)if(Old.IsValid()&&!Riders.Contains(Old.Get()))Old->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    LocalRiders.Reset();
    for(int32 I=0;I<Riders.Num();++I)if(auto* Pawn=Riders[I].Get();IsValid(Pawn)){LocalRiders.Add(Pawn);Pawn->GetCharacterMovement()->DisableMovement();
        if(HasAuthority()||Pawn->IsLocallyControlled())Pawn->SetActorLocation(VoyagerMetroLayout::Point(FVector((I%2?1:-1)*105,P.positionCm+(I/2)*300,-2455)),false);}
}
void AVoyagerMetro::EndPlay(const EEndPlayReason::Type Reason){for(auto P:Riders)if(IsValid(P))P->GetCharacterMovement()->SetMovementMode(MOVE_Walking);Super::EndPlay(Reason);}
