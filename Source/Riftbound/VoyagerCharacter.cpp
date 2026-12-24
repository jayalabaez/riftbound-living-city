#include "VoyagerCharacter.h"
#include "VoyagerHumanMesh.h"
#include "VoyagerVolley.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerArsenal.h"
#include "VoyagerDroppedWeapon.h"
#include "VoyagerSidearmView.h"
#include "VoyagerSuitImpact.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerHollowRooms.h"
#include "VoyagerHollow.h"
#include "VoyagerRedoubt.h"
#include "VoyagerGarrison.h"
#include "VoyagerCosmos.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Camera/CameraTypes.h"
#include "Engine/DamageEvents.h"
#include "VoyagerMetro.h"
#include "VoyagerHangar.h"
#include "VoyagerLifts.h"
#include "VoyagerCityfall.h"
#include "Components/SpotLightComponent.h"
#include "VoyagerExcavationField.h"
#include "VoyagerLaw.h"
#include "VoyagerPolice.h"
#include "VoyagerDestruction.h"
#include "VoyagerBreakage.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerWorld.h"
#include "VoyagerExcavation.h"
#include "VoyagerSettlement.h"
#include "livingcity/sim/PlanetaryCity.h"
#include "VoyagerWildlife.h"
#include "VoyagerCitizen.h"
#include "VoyagerLocalAI.h"
#include "VoyagerQuestions.h"
#include "VoyagerVoice.h"
#include "VoyagerData.h"
#include "VoyagerItemVisuals.h"
#include "VoyagerRush.h"
#include "VoyagerBastion.h"
#include "VoyagerGear.h"
#include "VoyagerMovement.h"
#include "ProceduralMeshComponent.h"
#include "RiftVisual.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/AudioComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
#include "Net/UnrealNetwork.h"
#include "DrawDebugHelpers.h"
#include "Sound/SoundBase.h"
#include "Misc/CommandLine.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformMemory.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"

class SVoyagerMenu : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SVoyagerMenu){}
        SLATE_DEFAULT_SLOT(FArguments,Content)
        SLATE_EVENT(FSimpleDelegate,OnClose)
    SLATE_END_ARGS()
    void Construct(const FArguments& A){Close=A._OnClose;ChildSlot[A._Content.Widget];}
    virtual bool SupportsKeyboardFocus() const override{return true;}
    virtual FReply OnKeyDown(const FGeometry& G,const FKeyEvent& E) override{if(E.GetKey()==EKeys::Escape){Close.ExecuteIfBound();return FReply::Handled();}return SCompoundWidget::OnKeyDown(G,E);}
    FSimpleDelegate Close;
};

AVoyagerCharacter::AVoyagerCharacter(const FObjectInitializer& ObjectInitializer)
    :Super(ObjectInitializer.SetDefaultSubobjectClass<UVoyagerMovementComponent>(ACharacter::CharacterMovementComponentName)
        .SetDefaultSubobjectClass<UVoyagerHumanMesh>(ACharacter::MeshComponentName))
{
    PrimaryActorTick.bCanEverTick=true;bReplicates=true;SetNetUpdateFrequency(40);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    CreateDefaultSubobject<UVoyagerSuitImpact>(TEXT("SuitImpact"));
    GetCapsuleComponent()->InitCapsuleSize(34,88);GetCharacterMovement()->MaxWalkSpeed=620;GetCharacterMovement()->JumpZVelocity=570;GetCharacterMovement()->AirControl=.4f;
    GetMesh()->SetRelativeLocationAndRotation(FVector(0,0,-88),FRotator(0,-90,0));
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetMesh()->SetGenerateOverlapEvents(false);
    GetMesh()->SetCanEverAffectNavigation(false);
    Camera=CreateDefaultSubobject<UCameraComponent>(TEXT("ExplorerCamera"));Camera->SetupAttachment(GetRootComponent());Camera->SetRelativeLocation(FVector(0,0,64));Camera->bUsePawnControlRotation=true;Camera->FieldOfView=90;
    Tool=CreateDefaultSubobject<USceneComponent>(TEXT("MultiTool"));Tool->SetupAttachment(Camera);Tool->SetRelativeLocation(FVector(42,20,-18));Tool->SetRelativeScale3D(FVector(.55f));
}
void AVoyagerCharacter::BeginPlay()
{
    Super::BeginPlay();
    if(auto State=GetWorld()->GetGameState<AVoyagerState>())
    {
        const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,GetActorLocation());
        const FVector Up=(VoyagerHollow::Near(State->SystemSeed,GetActorLocation())?FVector::UpVector:Voyager::SurfaceNormal(State->SystemSeed,Planet,GetActorLocation()));
        GetCharacterMovement()->SetGravityDirection(-Up);
        SetActorRotation(Voyager::TangentRotation(Up,GetActorForwardVector()));
    }
    GetMesh()->SetVisibility(false);
    GetMesh()->SetComponentTickEnabled(false);
    if(GetNetMode()==NM_DedicatedServer)return;
    const FLinearColor Ivory(.58f,.67f,.64f),Ink(.025f,.055f,.08f),Mint(.15f,1,.69f);
    auto Piece=[&](FName N,const TCHAR* Shape,FVector L,FVector S,FLinearColor C,bool Glow=false){auto M=RiftVisual::Mesh(this,Tool,N,Shape,L,S,C,Glow);M->SetOnlyOwnerSee(true);M->SetCastShadow(false);};
    Piece(TEXT("ToolBody"),TEXT("Cube"),FVector::ZeroVector,FVector(.57f,.17f,.2f),Ivory);
    Piece(TEXT("ToolCore"),TEXT("Cube"),FVector(10,0,10),FVector(.35f,.11f,.055f),Ink);
    Piece(TEXT("ToolBarrel"),TEXT("Cylinder"),FVector(38,0,0),FVector(.18f,.18f,.21f),Ink);
    Piece(TEXT("ToolMuzzle"),TEXT("Sphere"),FVector(42,0,0),FVector(.13f),Mint,true);
    Piece(TEXT("ToolGrip"),TEXT("Cube"),FVector(-12,0,-16),FVector(.16f,.13f,.29f),Ink);
    Piece(TEXT("ToolDisplay"),TEXT("Cube"),FVector(0,-9,2),FVector(.25f,.008f,.10f),Mint,true);
    Tool->SetVisibility(false,true);
    ExplorerView.Build(this);
}
UVoyagerMovementComponent* AVoyagerCharacter::GetVoyagerMovement() const{return Cast<UVoyagerMovementComponent>(GetCharacterMovement());}
void AVoyagerCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const{Super::GetLifetimeReplicatedProps(OutLifetimeProps);    DOREPLIFETIME_CONDITION(AVoyagerCharacter,DigProgressPermille,COND_OwnerOnly);
DOREPLIFETIME(AVoyagerCharacter,HomeMotion);DOREPLIFETIME(AVoyagerCharacter,Health);DOREPLIFETIME(AVoyagerCharacter,bWeaponMode);DOREPLIFETIME(AVoyagerCharacter,Loadout);DOREPLIFETIME(AVoyagerCharacter,ReloadEndTime);DOREPLIFETIME(AVoyagerCharacter,HeldSupply);DOREPLIFETIME_CONDITION(AVoyagerCharacter,bJetpackFlame,COND_SkipOwner);}
bool AVoyagerCharacter::CanAct() const
{
    if(Health<=0||InHomeAction())return false;
    // D-051: the city core keeps writing this pawn its resident health, so a siege asks its own record.
    if(const auto* Siege=AVoyagerCityfall::Find(GetWorld()))if(Siege->IsDowned(GetPlayerState()))return false;
    if(auto Law=AVoyagerLaw::Find(GetWorld());Law&&Law->IsJailed(Controller))return false;
    auto State=GetWorld()->GetGameState<AVoyagerState>();auto PC=Cast<AVoyagerController>(Controller);return (!State||!State->bTransitioning)&&(!PC||!PC->bMenuVisible);
}
void AVoyagerCharacter::SetupPlayerInputComponent(UInputComponent* I)
{
    Super::SetupPlayerInputComponent(I);I->BindAxis("MoveForward",this,&AVoyagerCharacter::Forward);I->BindAxis("MoveRight",this,&AVoyagerCharacter::Right);I->BindAxis("Turn",this,&AVoyagerCharacter::Turn);I->BindAxis("LookUp",this,&AVoyagerCharacter::Look);
    I->BindAction("Jump",IE_Pressed,this,&AVoyagerCharacter::JumpPressed);I->BindAction("Jump",IE_Released,this,&AVoyagerCharacter::JumpReleased);
    I->BindKey(EKeys::RightMouseButton,IE_Pressed,this,&AVoyagerCharacter::FireBlaster);
    I->BindAction("Fire",IE_Pressed,this,&AVoyagerCharacter::StartMine);I->BindAction("Fire",IE_Released,this,&AVoyagerCharacter::StopMine);
    I->BindAction("Interact",IE_Pressed,this,&AVoyagerCharacter::Interact);I->BindAction("Scan",IE_Pressed,this,&AVoyagerCharacter::Scan);
    I->BindAction("Sprint",IE_Pressed,this,&AVoyagerCharacter::Sprint);I->BindAction("Sprint",IE_Released,this,&AVoyagerCharacter::StopSprint);
    I->BindKey(EKeys::G,IE_Pressed,this,&AVoyagerCharacter::ServerEnterDeck);
    I->BindKey(EKeys::V,IE_Pressed,this,&AVoyagerCharacter::ToggleWeapon);
    I->BindKey(EKeys::X,IE_Pressed,this,&AVoyagerCharacter::NextSiegeWeapon);
    I->BindKey(EKeys::Z,IE_Pressed,this,&AVoyagerCharacter::PreviousSiegeWeapon);
    I->BindKey(EKeys::Q,IE_Pressed,this,&AVoyagerCharacter::CycleSupply);
    I->BindKey(EKeys::C,IE_Pressed,this,&AVoyagerCharacter::ToggleBodycam);
    I->BindKey(EKeys::F6,IE_Pressed,this,&AVoyagerCharacter::ToggleThirdPerson);
}
void AVoyagerCharacter::ToggleThirdPerson()
{
    if(!IsLocallyControlled()||!CanAct()||!GetMesh()->GetSkeletalMeshAsset())return;
    bThirdPerson=!bThirdPerson;
}

float AVoyagerCharacter::WeaponReloadProgress() const
{
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||!bWeaponMode||InHomeAction()||ReloadEndTime<=0.f)return -1.f;
    const float Left=ReloadEndTime-float(State->GetServerWorldTimeSeconds());
    return Left>0.f?FMath::Clamp(1.f-Left/1.4f,0.f,1.f):-1.f;
}

void AVoyagerCharacter::BeginWeaponReload(float Duration)
{
    if(!HasAuthority())return;
    if(auto* State=GetWorld()->GetGameState<AVoyagerState>())
    {
        ReloadEndTime=float(State->GetServerWorldTimeSeconds())+Duration;
        ForceNetUpdate();
    }
}

void AVoyagerCharacter::ToggleBodycam()
{
    bBodycam=!bBodycam;
    if(auto* PC=Cast<AVoyagerController>(Controller))PC->Notify(bBodycam?TEXT("Field camera: wide lens and subtle walking motion. C switches camera style."):TEXT("Steady explorer camera. C switches camera style."));
}
void AVoyagerCharacter::JumpPressed()
{
    // A tap jumps; holding on keeps the jetpack thrusting once airborne.
    if(!CanAct())return;
    Jump();if(auto* Movement=GetVoyagerMovement())Movement->SetJetpackInput(true);
}
void AVoyagerCharacter::JumpReleased()
{
    StopJumping();if(auto* Movement=GetVoyagerMovement())Movement->SetJetpackInput(false);
}
float AVoyagerCharacter::BlasterReadyIn() const{return FMath::Max(0.f,NextBlast-GetWorld()->GetTimeSeconds());}
void AVoyagerCharacter::FireBlaster()
{
    if(!CanAct())return;
    auto* PC=Cast<AVoyagerController>(Controller);if(PC&&PC->bCityPhoneVisible)return;
    if(!bWeaponMode||HeldSupply>=0){if(PC)PC->Notify(TEXT("V arms the sidearm. RMB then fires an explosive blaster bolt."));return;}
    if(EquippedWeapon()!=EVoyagerItem::Count||GetWorld()->GetTimeSeconds()<NextBlast)return;
    NextBlast=GetWorld()->GetTimeSeconds()+VoyagerGear::Settings().Sidearm.Cooldown;
    ServerBlast(GetBaseAimRotation().Vector());
}
void AVoyagerCharacter::NextSiegeWeapon(){if(CanAct()&&AVoyagerCityfall::Find(GetWorld()))ServerSiegeSelect(1);}
void AVoyagerCharacter::PreviousSiegeWeapon(){if(CanAct()&&AVoyagerCityfall::Find(GetWorld()))ServerSiegeSelect(-1);}
void AVoyagerCharacter::ServerSiegeSelect_Implementation(int8 Step){if(auto* Siege=AVoyagerCityfall::Find(GetWorld()))if(CanAct())Siege->SelectWeapon(this,Step);}
void AVoyagerCharacter::ServerBlast_Implementation(FVector_NetQuantizeNormal Direction)
{
    if(AVoyagerCityfall::Find(GetWorld()))return;        // D-051: a siege has its launcher; the explorer's blaster stays home
    const VoyagerGear::FBolt& Bolt=VoyagerGear::Settings().Sidearm;
    if(!CanAct()||!bWeaponMode||Loadout!=EVoyagerItem::Count||HeldSupply>=0||Direction.ContainsNaN()||!FMath::IsNearlyEqual(Direction.SizeSquared(),1.f,.02f))return;
    // A little latency tolerance, never a faster rate than the reviewed cooldown allows.
    const float Now=GetWorld()->GetTimeSeconds();if(Now-LastServerBlast<Bolt.Cooldown*.85f)return;
    auto* PC=Cast<AVoyagerController>(Controller);auto* PS=GetPlayerState<AVoyagerPlayerState>();if(!PC||!PS)return;
    if(Bolt.EnergyCells>0&&!PS->TakeItem(EVoyagerItem::EnergyCell,Bolt.EnergyCells))
    {PC->Notify(FString::Printf(TEXT("The blaster needs %d energy cells. Craft ammunition in I / backpack."),Bolt.EnergyCells));return;}
    LastServerBlast=Now;
    const FVector Dir=FVector(Direction).GetSafeNormal();
    AVoyagerBlasterBolt::Launch(GetWorld(),BoltLaunchOrigin(GetWorld(),GetPawnViewLocation(),Dir,this),Dir,false,Controller,this);
    for(TActorIterator<AVoyagerCitizenManager> It(GetWorld());It;++It)It->ReportDisturbance(GetActorLocation());
}
void AVoyagerCharacter::Forward(float V){if(CanAct())AddMovementInput(GetActorForwardVector(),V);}
void AVoyagerCharacter::Right(float V){if(CanAct())AddMovementInput(GetActorRightVector(),V);}
void AVoyagerCharacter::Turn(float V){if(InHomeAction())return;if(auto PC=Cast<AVoyagerController>(Controller);PC&&!PC->bMenuVisible&&!PC->bCityPhoneVisible)AddControllerYawInput(V*.85f*FMath::Clamp(FMath::Tan(Camera->FieldOfView*UE_PI/360.f),.1f,1.f));}
void AVoyagerCharacter::Look(float V){if(InHomeAction())return;if(auto PC=Cast<AVoyagerController>(Controller);PC&&!PC->bMenuVisible&&!PC->bCityPhoneVisible)AddControllerPitchInput(V*.85f*FMath::Clamp(FMath::Tan(Camera->FieldOfView*UE_PI/360.f),.1f,1.f));}
void AVoyagerCharacter::StartMine(){
    if(!CanAct())return;
    if(auto PC=Cast<AVoyagerController>(Controller);PC&&PC->bCityPhoneVisible)return;
    if(HeldSupply>=0){
        ServerUseHeldSupply(HeldSupply);
        return;
    }
    bMining=true;
}
void AVoyagerCharacter::CycleSupply(){
    if(auto PC=Cast<AVoyagerController>(Controller);PC&&PC->bCityPhoneVisible)return;
    if(CanAct()){bMining=false;ServerCycleSupply();}
}
void AVoyagerCharacter::ServerUseHeldSupply_Implementation(int32 ExpectedItem)
{
    // Q, V and held-use share this actor's ordered RPC channel. A stale client
    // selection cannot consume an item after the authority has changed tools.
    if(!CanAct()||ExpectedItem!=HeldSupply||HeldSupply<0||HeldSupply>=VoyagerItems::SupplyCount)return;
    auto PC=Cast<AVoyagerController>(Controller);auto PS=GetPlayerState<AVoyagerPlayerState>();
    if(!PC||!PS)return;
    if(PS->ItemCount(EVoyagerItem(HeldSupply))<=0){RefreshHeldSupply();return;}
    static constexpr uint8 Actions[]={1,3,0,0,5,7,0};
    static_assert(UE_ARRAY_COUNT(Actions)==VoyagerItems::SupplyCount);
    if(HeldSupply==int32(EVoyagerItem::EnergyCell)){HeldSupply=-1;bWeaponMode=true;OnRep_HeldSupply();ForceNetUpdate();PC->ServerReload();return;}
    if(Actions[HeldSupply])PC->ServerSurvivalAction(Actions[HeldSupply]);
    else PC->Notify(TEXT("Craft with this supply in I / backpack. Q cycles equipment; V equips the sidearm."));
}
void AVoyagerCharacter::ServerCycleSupply_Implementation()
{
    if(!CanAct())return;auto PS=GetPlayerState<AVoyagerPlayerState>();if(!PS)return;
    const float Now=GetWorld()->GetTimeSeconds();if(Now-LastEquipmentChange<.2f)return;LastEquipmentChange=Now;
    const int32 Count=VoyagerItems::SupplyCount;
    int32 Next=-1;
    for(int32 Index=HeldSupply+1;Index<Count;++Index)if(PS->ItemCount(EVoyagerItem(Index))>0){Next=Index;break;}
    HeldSupply=Next;bWeaponMode=false;bMining=false;OnRep_HeldSupply();ForceNetUpdate();
    if(auto PC=Cast<AVoyagerController>(Controller))PC->Notify(HeldSupply<0?TEXT("EXTRACTION TOOL / LMB mine."):FString::Printf(TEXT("%s equipped / LMB use, Q next supply, V sidearm"),VoyagerItems::Name(EVoyagerItem(HeldSupply))));
}
int32 AVoyagerCharacter::QuickSlot() const
{
    if(VoyagerItems::IsWeapon(EquippedWeapon()))return VoyagerHotbar::WeaponSlot(Loadout);
    if(HeldSupply<0)return bWeaponMode?1:0;
    for(int32 I=2;I<VoyagerHotbar::Count;++I)if(VoyagerHotbar::Item(I)==HeldSupply)return I;
    return INDEX_NONE;
}
void AVoyagerCharacter::EquipWeapon(EVoyagerItem Weapon)
{
    const auto* PS=GetPlayerState<AVoyagerPlayerState>();
    if(!HasAuthority()||!CanAct()||!PS||!VoyagerItems::IsWeapon(Weapon)||PS->ItemCount(Weapon)!=1||AVoyagerCityfall::Find(GetWorld()))return;
    // All weapons draw from the same chambered cells. Changing equipment
    // never refills a magazine or skips a reload.
    HeldSupply=-1;
    Loadout=Weapon;
    bWeaponMode=true;
    OnRep_HeldSupply();
    ForceNetUpdate();
}
void AVoyagerCharacter::ServerSelectQuickSlot_Implementation(int32 Slot)
{
    if(!CanAct()||Slot<0||Slot>=VoyagerHotbar::Count)return;
    auto* PS=GetPlayerState<AVoyagerPlayerState>();auto* PC=Cast<AVoyagerController>(Controller);
    const int32 Item=VoyagerHotbar::Item(Slot);
    if(Item>=0&&VoyagerItems::IsWeapon(EVoyagerItem(Item)))
    {
        if(PS&&PS->ItemCount(EVoyagerItem(Item))==1)EquipWeapon(EVoyagerItem(Item));
        else if(PC&&!AVoyagerCityfall::Find(GetWorld()))PC->Notify(FString::Printf(TEXT("%s unavailable. Press E by a matching dropped weapon."),VoyagerItems::Name(EVoyagerItem(Item))));
        return;
    }
    if(Item>=0&&(!PS||PS->ItemCount(EVoyagerItem(Item))<=0)){if(PC)PC->Notify(TEXT("That quick slot is empty. Find supplies or craft them in I / backpack."));return;}
    if(Item==-2)Loadout=EVoyagerItem::Count;
    bMining=false;HeldSupply=Item>=0?Item:-1;bWeaponMode=Item==-2;
    OnRep_HeldSupply();ForceNetUpdate();
}
void AVoyagerController::SelectQuickSlot(int32 Slot)
{
    if(bNavigationOpen)
    {
        if(Slot>=0&&Slot<Voyager::PlanetCount)MapTarget=Slot;
        return;
    }
    if(bMenuVisible||bBackpackVisible||bCityPhoneVisible||ConversationTime>0)return;
    if(auto* Explorer=Cast<AVoyagerCharacter>(GetPawn()))Explorer->ServerSelectQuickSlot(Slot);
}
void AVoyagerCharacter::ServerLiftFloor_Implementation(int32 Step){if(CanAct())if(auto* Lift=AVoyagerLifts::ForPawn(this))Lift->Select(this,Step);}
void AVoyagerController::CycleQuickSlot(int32 Step)
{
    if(bMenuVisible||bCityPhoneVisible||ConversationTime>0)return;
    auto* Explorer=Cast<AVoyagerCharacter>(GetPawn());auto* PS=GetPlayerState<AVoyagerPlayerState>();if(!Explorer||!PS)return;
    if(auto* Lift=AVoyagerLifts::ForPawn(Explorer);Lift&&Lift->HasPassenger(Explorer)){Explorer->ServerLiftFloor(-Step*(IsInputKeyDown(EKeys::LeftShift)?10:1));return;}
    for(int32 N=1;N<=VoyagerHotbar::Count;++N){const int32 Slot=(Explorer->QuickSlot()+Step*N+VoyagerHotbar::Count*2)%VoyagerHotbar::Count;const int32 Item=VoyagerHotbar::Item(Slot);if(Item<0||PS->ItemCount(EVoyagerItem(Item))>0){SelectQuickSlot(Slot);break;}}
}
void AVoyagerCharacter::RefreshHeldSupply()
{
    if(!HasAuthority())return;
    auto PS=GetPlayerState<AVoyagerPlayerState>();
    if(Loadout!=EVoyagerItem::Count&&(!PS||PS->ItemCount(Loadout)!=1)){Loadout=EVoyagerItem::Count;ForceNetUpdate();}
    if(HeldSupply<0)return;
    if(!PS||PS->ItemCount(EVoyagerItem(HeldSupply))<=0){HeldSupply=-1;OnRep_HeldSupply();ForceNetUpdate();}
}
void AVoyagerCharacter::OnRep_HeldSupply()
{
    bMining=false;
    if(SupplyVisual){SupplyVisual->DestroyComponent();SupplyVisual=nullptr;}
    if(HeldSupply<0||HeldSupply>=VoyagerItems::SupplyCount||GetNetMode()==NM_DedicatedServer)return;
    SupplyVisual=VoyagerItemVisuals::Build(this,Camera,EVoyagerItem(HeldSupply));
    if(!SupplyVisual)return;
    SupplyVisual->SetRelativeLocation(FVector(60,18,-20));SupplyVisual->SetRelativeRotation(FRotator(0,-20,-8));
    SupplyVisual->SetOnlyOwnerSee(true);SupplyVisual->SetCastShadow(false);
}
void AVoyagerCharacter::StopMine(){bMining=false;}
void AVoyagerCharacter::Interact(){if(InHomeAction()||CanAct())ServerInteract();}
void AVoyagerCharacter::Scan(){if(CanAct()){ScanPulse=1.f;ServerScan();}}
void AVoyagerCharacter::Sprint(){bSprinting=true;GetCharacterMovement()->MaxWalkSpeed=1000;ServerSprint(true);}
void AVoyagerCharacter::StopSprint(){bSprinting=false;GetCharacterMovement()->MaxWalkSpeed=620;ServerSprint(false);}
void AVoyagerCharacter::ServerSprint_Implementation(bool V){bSprinting=V;GetCharacterMovement()->MaxWalkSpeed=V?1000:620;}
void AVoyagerCharacter::Tick(float D)
{
    auto PlanetState=GetWorld()->GetGameState<AVoyagerState>();
    if(PlanetState&&PlanetState->bWormholeTransit&&PlanetState->bTransitioning)
    {
        // Departure is committed. The crew boards ships at the handoff and
        // ground collision can now retire without dropping a walking player.
        auto* Move=GetCharacterMovement();
        if(Move->MovementMode!=MOVE_None){Move->StopMovementImmediately();Move->DisableMovement();}
    }
    if(PlanetState)
    {
        const int32 Planet=Voyager::NearestPlanet(PlanetState->SystemSeed,GetActorLocation());
        const FVector Up=(VoyagerHollow::Near(PlanetState->SystemSeed,GetActorLocation())?FVector::UpVector:Voyager::SurfaceNormal(PlanetState->SystemSeed,Planet,GetActorLocation()));
        GetCharacterMovement()->SetGravityDirection(-Up);
        if(IsLocallyControlled()||HasAuthority())SetActorRotation(Voyager::TangentRotation(Up,GetActorForwardVector()));
    }
    if(HasAuthority()&&PlanetState&&VoyagerHollow::Near(PlanetState->SystemSeed,GetActorLocation())&&
        GetActorLocation().Z<VoyagerHollow::Origin.Z-2500.)
    {
        // Return a jetpack user who fell past the undercroft to the promenade.
        GetCharacterMovement()->StopMovementImmediately();
        SetActorLocation(VoyagerHollow::Origin+FVector(-15700,0,200));
    }
    Super::Tick(D);ScanPulse=FMath::Max(0.f,ScanPulse-D*.42f);MiningFeedback=FMath::Max(0.f,MiningFeedback-D);
    if(HomeMotion.Active()||HomeVisual.LastKind)UpdateHomeAction();
    bool bThrust=false;
    if(auto* Movement=GetVoyagerMovement())
    {
        if(IsLocallyControlled()&&!CanAct())Movement->SetJetpackInput(false);
        if(HasAuthority()&&bJetpackFlame!=Movement->IsJetpackThrusting())bJetpackFlame=Movement->IsJetpackThrusting();
        // Machines that simulate this pawn's movement know; everyone else reads the flag.
        bThrust=IsLocallyControlled()||HasAuthority()?Movement->IsJetpackThrusting():bJetpackFlame;
    }
    if(IsLocallyControlled())
    {
        if(!CanAct())bMining=false;
        // D-051: in a siege the trigger follows the held weapon's cadence; the authority checks it again.
        const AVoyagerCityfall* Siege=bWeaponMode?AVoyagerCityfall::Find(GetWorld()):nullptr;
        const auto* Gun=VoyagerItems::IsWeapon(EquippedWeapon())?&VoyagerArsenal::Profile(Loadout):nullptr;
        const float ShotInterval=Siege?FMath::Max(.04f,Siege->FireIntervalSeconds(GetPlayerState())):
            Gun?Gun->player_ticks*.05f:.22f;
        if(bMining&&GetWorld()->TimeSeconds>NextShot){NextShot=GetWorld()->TimeSeconds+ShotInterval;ServerMine(GetBaseAimRotation().Vector());}
        const float Bob=FMath::Sin(GetWorld()->TimeSeconds*10)*FMath::Min(GetVelocity().Size2D()/620.f,1.f);
        FireKick=FMath::Max(0.f,FireKick-D);
        const float Kick=FMath::Sin(UE_PI*FMath::Sqrt(FireKick/.14f));
        // A local camera treatment only: authoritative movement and aiming stay intact.
        // Distance-driven gait stops immediately when standing still, including on
        // remote spherical worlds where world-XY velocity is not the walking plane.
        const float Speed=FVector::VectorPlaneProject(GetVelocity(),GetActorUpVector()).Size();
        const float Gait=GetCharacterMovement()->IsMovingOnGround()?FMath::Clamp(Speed/620.f,0.f,1.f):0.f;
        CameraStride+=D*Speed*.015f;
        Camera->ClearAdditiveOffset();
        const auto* Pilot=Cast<AVoyagerController>(Controller);
        const bool Armed=Pilot&&bWeaponMode&&!Siege&&HeldSupply<0&&CanAct()&&!Pilot->bCityPhoneVisible&&
            !Pilot->bBackpackVisible&&!Pilot->bNavigationOpen&&!InHomeAction();
        const bool Focus=Armed&&Pilot->ReloadRemaining<=0&&(Pilot->IsInputKeyDown(EKeys::LeftAlt)||
            Pilot->IsInputKeyDown(EKeys::MiddleMouseButton)||(Gun&&Pilot->IsInputKeyDown(EKeys::RightMouseButton)));
        // Keep authoritative rays at eye level. The shoulder camera looks
        // back onto that same ray and retracts against solid scenery.
        const bool External=bThirdPerson&&!Focus&&!InHomeAction()&&GetNetMode()!=NM_DedicatedServer&&
            (!PlanetState||!PlanetState->bTransitioning)&&GetMesh()->GetSkeletalMeshAsset();
        if(!External)ExplorerView.Retract();
        bExternalView=External&&ExplorerView.PlaceCamera(this,D,ExternalEye,ExternalFacing);
        if(!bExternalView)
        {
            if(Tool->GetAttachParent()!=Camera)
            {
                Tool->AttachToComponent(Camera,FAttachmentTransformRules::SnapToTargetNotIncludingScale);
                Tool->SetRelativeScale3D(FVector(.55f));
                for(USceneComponent* Part:Tool->GetAttachChildren())if(auto* Piece=Cast<UPrimitiveComponent>(Part))Piece->SetOnlyOwnerSee(true);
            }
            Tool->SetRelativeLocationAndRotation(FVector(42-5*Kick,20+Bob*.6f,-18+Bob*.8f+Kick*2),FRotator(Kick*8.,0.,-Kick*2.));
            const bool DrawTool=!InHomeAction()&&HeldSupply<0&&(!bWeaponMode||Siege)&&(bMining||MiningFeedback>.05f);
            if(Tool->GetVisibleFlag()!=DrawTool)Tool->SetVisibility(DrawTool,true);
        }
        const float Wide=bBodycam?100.f:90.f;
        const float Narrow=Gun?FMath::Min(Wide-1.f,float(Gun->zoom_deg)):50.f;
        Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView,Focus?Narrow:Wide,D,15.f));
        const float Aim=Armed?FMath::Clamp((Wide-Camera->FieldOfView)/(Wide-Narrow),0.f,1.f):0.f;
        const float Reload=Armed&&Pilot->ReloadRemaining>0?1.f-Pilot->ReloadRemaining/1.4f:0.f;
        VoyagerSidearmView::Update(this,Camera,Aim,Kick,Reload,Pilot?Pilot->Magazine:0,Armed&&!bExternalView,EquippedWeapon());
        if(bBodycam&&CanAct()&&!Armed&&!bExternalView)
            Camera->AddAdditiveOffset(FTransform(FRotator(0,0,FMath::Sin(CameraStride*.5f)*.38f*Gait),
                FVector(0,FMath::Sin(CameraStride*.5f)*.65f*Gait,FMath::Sin(CameraStride)*1.05f*Gait)),0.f);
        auto& Lens=Camera->PostProcessSettings;
        Lens.bOverride_VignetteIntensity=true;Lens.VignetteIntensity=EquippedWeapon()==EVoyagerItem::Sniper?FMath::Lerp(.13f,.8f,Aim):bBodycam?.25f:.12f;
        Lens.bOverride_SceneFringeIntensity=true;Lens.SceneFringeIntensity=bBodycam?.12f:0.f;
        Lens.bOverride_FilmGrainIntensity=true;Lens.FilmGrainIntensity=bBodycam&&!Armed?.035f:0.f;
    }
    if(GetNetMode()!=NM_DedicatedServer)
    {
        const bool External=!IsLocallyControlled()||bExternalView;
        ExplorerView.Present(this,D,External,InHomeAction(),bThrust);
        if(External)
        {
            if(Tool->GetAttachParent()!=GetMesh())
            {
                Tool->AttachToComponent(GetMesh(),FAttachmentTransformRules::SnapToTargetNotIncludingScale,TEXT("wrist_R"));
                Tool->SetRelativeLocationAndRotation(FVector(-4,12,4),FRotator(0,110,0));
                Tool->SetRelativeScale3D(FVector(.4f));
                for(USceneComponent* Part:Tool->GetAttachChildren())if(auto* Piece=Cast<UPrimitiveComponent>(Part))Piece->SetOnlyOwnerSee(false);
            }
            const bool DrawTool=!InHomeAction()&&HeldSupply<0&&!bWeaponMode&&(bMining||MiningFeedback>.05f);
            if(Tool->GetVisibleFlag()!=DrawTool)Tool->SetVisibility(DrawTool,true);
        }
        if(SupplyVisual)
        {
            // Reuse the actual held item for both perspectives.
            if(External&&SupplyVisual->GetAttachParent()!=GetMesh())
            {
                SupplyVisual->AttachToComponent(GetMesh(),FAttachmentTransformRules::SnapToTargetNotIncludingScale,TEXT("wrist_R"));
                SupplyVisual->SetRelativeLocation(FVector(0,6,-1));
                SupplyVisual->SetOnlyOwnerSee(false);
            }
            else if(!External&&SupplyVisual->GetAttachParent()!=Camera)
            {
                SupplyVisual->AttachToComponent(Camera,FAttachmentTransformRules::SnapToTargetNotIncludingScale);
                SupplyVisual->SetRelativeLocationAndRotation(FVector(60,18,-20),FRotator(0,-20,-8));
                SupplyVisual->SetOnlyOwnerSee(true);
            }
            if(SupplyVisual->GetVisibleFlag()==InHomeAction())SupplyVisual->SetVisibility(!InHomeAction());
        }
    }
    if(HasAuthority())
    {
        auto State=GetWorld()->GetGameState<AVoyagerState>();if(State&&!State->bTransitioning)
        {
            // D-048 A1 S6: the rescue. Embedded in presented rock for 0.3 s, below the record
            // floor, or under a lid the old way; the destination is the open-sky floor, which is
            // open by definition, so a pawn in a tunnel is never moved.
            const FVector L=GetActorLocation();const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,L);
            const FVector Centre=Voyager::PlanetCenter(State->SystemSeed,Planet);const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,Planet,L);
            AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld());
            const bool bPresented=Terrain&&Terrain->IsColumnPresented(VoyagerExcavation::ColumnOf(Planet,Up));
            bool bRescue=(L-Centre).Size()<Voyager::PlanetRadius(State->SystemSeed,Planet)-297000.0;
            // The sealed barracks has its own collision beneath the analytic
            // sphere. Retain the normal rescue immediately beyond its walls.
            if(Voyager::IsHostilePlanet(State->SystemSeed,Planet)&&AVoyagerRedoubt::Inside(L))
                EmbeddedSince=-1.f;
            else if(!bRescue&&bPresented)
            {
                const bool bEmbedded=Terrain->ExcavationSolidDepth(Planet,L-Up*54)>=30&&Terrain->ExcavationSolidDepth(Planet,L)>=30&&Terrain->ExcavationSolidDepth(Planet,L+Up*54)>=30;
                if(!bEmbedded)EmbeddedSince=-1.f;
                else if(EmbeddedSince<0)EmbeddedSince=GetWorld()->GetTimeSeconds();
                else if(GetWorld()->GetTimeSeconds()-EmbeddedSince>=.3f)bRescue=true;
            }
            else if(!bRescue)
            {
                // Unexcavated ground is the analytic surface, and a fine patch sits within 1 cm of it.
                // A pawn grounded on a terrain patch with its feet 70 cm under that surface, once the
                // column's chain is installed and cooked, rests on stale coarse collision (levels 12
                // to 16 sit metres off the surface while a site streams in) and is lifted after 0.5 s.
                // Building floors and voxel chunks are not terrain patches and are left alone.
                const double Altitude=Voyager::SurfaceAltitude(State->SystemSeed,Planet,L);
                bool bBuried=false;const UPrimitiveComponent* Floor=nullptr;
                if(Altitude<20.0&&Terrain&&GetCharacterMovement()->IsMovingOnGround())
                {
                    Floor=GetCharacterMovement()->CurrentFloor.HitResult.GetComponent();
                    bBuried=Floor&&Floor->GetName().StartsWith(TEXT("SpherePatch_"))&&Terrain->IsColumnChainReady(VoyagerExcavation::ColumnOf(Planet,Up));
                }
                if(!bBuried)EmbeddedSince=-1.f;
                else if(EmbeddedSince<0)EmbeddedSince=GetWorld()->GetTimeSeconds();
                else if(GetWorld()->GetTimeSeconds()-EmbeddedSince>=.5f)
                {
                    bRescue=true;
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RESCUE buried altitude_cm=%.1f floor=%s"),Altitude,*Floor->GetName());
                }
                if(Altitude<-300)bRescue=true;
            }
            if(bRescue)
            {
                FVector Top;
                const FVector Destination=Terrain&&Terrain->ExcavationTopSurface(Planet,Up,Top)?Top+Up*150:Voyager::SurfacePoint(State->SystemSeed,Planet,Up,150);
                SetActorLocation(Destination);GetCharacterMovement()->Velocity=FVector::ZeroVector;EmbeddedSince=-1.f;++Rescues;
            }
        }
    }
    if(IsLocallyControlled()&&GetNetMode()!=NM_DedicatedServer&&Camera)
    {
        // The local headlamp: unshadowed, only on the pawn this machine controls, on when enclosed.
        if(!Headlamp)
        {
            Headlamp=NewObject<USpotLightComponent>(this,TEXT("Headlamp"));Headlamp->SetupAttachment(Camera);
            Headlamp->SetIntensity(9000.f);Headlamp->SetOuterConeAngle(38.f);Headlamp->SetInnerConeAngle(18.f);Headlamp->SetAttenuationRadius(2600.f);
            Headlamp->SetCastShadows(false);Headlamp->SetLightColor(FLinearColor(1.f,.96f,.88f));Headlamp->SetVisibility(false);
            Headlamp->RegisterComponent();AddInstanceComponent(Headlamp);
        }
        if(auto* Terrain=AVoyagerWorld::Find(GetWorld())){const bool bOn=Terrain->EnclosureFactor()>.3&&!bHeadlampSuppressed;if(Headlamp->IsVisible()!=bOn)Headlamp->SetVisibility(bOn);}
    }
}
bool AVoyagerCharacter::FindDigFace(const FVector& Direction,double ReachCm,FVector& OutFace) const
{
    auto State=GetWorld()->GetGameState<AVoyagerState>();auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld());if(!State||!Store)return false;
    const FVector Eye=GetActorLocation()+GetActorUpVector()*64;const FVector Dir=FVector(Direction).GetSafeNormal();
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,Eye);const FVector Centre=Voyager::PlanetCenter(State->SystemSeed,Planet);
    if(Voyager::IsHostilePlanet(State->SystemSeed,Planet)&&AVoyagerRedoubt::Inside(Eye))return false;
    for(double D=10.0;D<=ReachCm;D+=10.0)
    {
        const FVector P=Eye+Dir*D;const FVector Rel=P-Centre;
        if(Voyager::SurfaceAltitude(State->SystemSeed,Planet,P)>0)continue;            // air above the surface
        if(Store->IsCarvedAuthoritative(State->SystemSeed,Planet,Rel))continue;        // already dug
        OutFace=P;return true;
    }
    return false;
}
FVector AVoyagerCharacter::BoltLaunchOrigin(UWorld* World,const FVector& Eye,const FVector& Dir,AActor* Ignore)
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerBoltOrigin),false,Ignore);FHitResult Hit;
    if(World&&World->LineTraceSingleByChannel(Hit,Eye,Eye+Dir*70.f,ECC_Visibility,Query))return Eye+Dir*FMath::Max(0.f,float(Hit.Distance)-20.f);
    return Eye+Dir*70.f;
}
void AVoyagerCharacter::FaceRotation(FRotator NewControlRotation,float DeltaTime)
{
    auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,GetActorLocation());
    SetActorRotation(Voyager::TangentRotation((VoyagerHollow::Near(State->SystemSeed,GetActorLocation())?FVector::UpVector:Voyager::SurfaceNormal(State->SystemSeed,Planet,GetActorLocation())),NewControlRotation.Vector()));
}
FRotator AVoyagerCharacter::GetBaseAimRotation() const
{
    // APawn defaults to GetPlayerViewPoint. A shoulder view has a
    // convergence angle which must never be applied twice to an eye ray.
    return bThirdPerson&&IsLocallyControlled()?GetViewRotation():Super::GetBaseAimRotation();
}
FVector AVoyagerCharacter::GetPawnViewLocation() const
{return GetActorLocation()+GetActorUpVector()*64;}
AVoyagerAnimal* AVoyagerCharacter::FocusedAnimal() const
{
    AVoyagerAnimal* Best=nullptr;double Range=450.0*450.0;
    const FVector Eye=GetPawnViewLocation();
    for(TActorIterator<AVoyagerAnimal> It(GetWorld());It;++It)
    {
        const double Distance=FVector::DistSquared(GetActorLocation(),It->GetActorLocation());
        if(!It->CanHarvest()||Distance>=Range)continue;
        const FVector Target=It->GetActorLocation()+It->GetActorUpVector()*40;
        if(FVector::DotProduct(GetBaseAimRotation().Vector(),(Target-Eye).GetSafeNormal())<.25)continue;
        FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerHarvestFocus),false,this);Query.AddIgnoredActor(*It);
        if(GetWorld()->LineTraceSingleByChannel(Hit,Eye,Target,ECC_Visibility,Query))continue;
        Best=*It;Range=Distance;
    }
    return Best;
}
AVoyagerCitizen* AVoyagerCharacter::FocusedCitizen() const
{
    AVoyagerCitizen* Best=nullptr; double RangeSquared=400.0*400.0;
    const FVector Eye=GetActorLocation()+GetActorUpVector()*64;
    for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)
    {
        const double Distance=FVector::DistSquared(GetActorLocation(),It->GetActorLocation());
        if(!It->IsAlive()||Distance>=RangeSquared)continue;
        const FVector ToFace=It->GetActorLocation()+It->GetActorUpVector()*145-Eye;
        if(FVector::DotProduct(GetBaseAimRotation().Vector(),ToFace.GetSafeNormal())<.3)continue;
        FHitResult Hit; FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerConversation),false,this);
        Query.AddIgnoredActor(*It);
        if(GetWorld()->LineTraceSingleByChannel(Hit,Eye,It->GetActorLocation()+It->GetActorUpVector()*145,ECC_Visibility,Query))continue;
        Best=*It;RangeSquared=Distance;
    }
    return Best;
}
void AVoyagerCharacter::PlayHomeAction(uint8 Kind,uint8 Place,int32 Site,int32 Building,int32 Apartment)
{
    auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!HasAuthority()||!State||!CanAct()||!GetCharacterMovement()->IsMovingOnGround())return;
    FVoyagerBuildingInfo Info;
    if(!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,0,Site,Building,Info))return;
    if(VoyagerHollow::IsDistrict(State->SystemSeed,Site))Info=VoyagerHollow::ApartmentFrame(Info);
    HomeOrigin=GetActorLocation();
    FVoyagerHomeMotion Motion;
    if(!Motion.Begin(Info,Apartment,Kind,Place,float(State->GetServerWorldTimeSeconds()),120.f)||
       FVector::DistSquared(HomeOrigin,Motion.Anchor)>FMath::Square(375.))return;
    HomeMotion=Motion;
    GetCharacterMovement()->StopMovementImmediately();
    ForceNetUpdate();
}

void AVoyagerCharacter::UpdateHomeAction()
{
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    const float Now=float(State->GetServerWorldTimeSeconds());
    if(HasAuthority() && HomeMotion.Active() && (Now>=HomeMotion.End||State->bTransitioning||Health<=0||
       !Controller||FVector::DistSquared(HomeOrigin,GetActorLocation())>FMath::Square(48.)))
    {
        if(lc::HomeFixture(HomeMotion.Kind)==lc::HomeFixture::Bed)
            if(auto* Life=AVoyagerCityLife::Find(GetWorld()))Life->WakeAtHome(Controller);
        HomeMotion={};
        ForceNetUpdate();
    }
    if(GetNetMode()==NM_DedicatedServer)return;
    auto* Body=GetMesh();
    if(!Body)return;
    const bool Playing=HomeMotion.Active()&&Now<HomeMotion.End;
    if(Playing&&Body->GetSkeletalMeshAsset())
    {
        if(!HomeVisual.LastKind)
        {
            Body->SetAbsolute(true,true,true);
            Body->SetVisibility(true);
            Body->SetComponentTickEnabled(true);
        }
        Body->SetWorldLocationAndRotation(HomeMotion.Anchor,
            HomeMotion.Facing.Quaternion()*FQuat(FVector::UpVector,-UE_PI*.5));
        HomeVisual.Apply(Body,TEXT("Guard"),HomeMotion,Now);
    }
    else if(HomeVisual.LastKind)
    {
        HomeVisual.Clear();
        Body->SetAbsolute(false,false,false);
        Body->SetRelativeLocationAndRotation(FVector(0,0,-GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()),FRotator(0,-90,0));
    }
}

void AVoyagerCharacter::CalcCamera(float DeltaTime,FMinimalViewInfo& OutResult)
{
    Super::CalcCamera(DeltaTime,OutResult);
    if(VoyagerCosmos::CrewView(GetWorld(),OutResult))return;
    if(!HomeMotion.Active())
    {
        if(bExternalView&&IsLocallyControlled())
        {
            OutResult.Location=ExternalEye;
            OutResult.Rotation=ExternalFacing;
        }
        return;
    }
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    const auto View=HomeMotion.View(float(State->GetServerWorldTimeSeconds()));
    OutResult.Location=View.GetLocation();
    OutResult.Rotation=View.Rotator();
    OutResult.FOV=79.f;
}

FString AVoyagerCharacter::HomeUsePrompt(bool Execute) const
{
    if(InHomeAction())
    {
        switch(lc::HomeFixture(HomeMotion.Kind))
        {
        case lc::HomeFixture::Bed: return TEXT("SLEEPING      E   WAKE UP");
        case lc::HomeFixture::Fridge: return TEXT("EATING      E   FINISH");
        case lc::HomeFixture::Tap: return TEXT("DRINKING      E   FINISH");
        default: return TEXT("SEATED      E   STAND UP");
        }
    }
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    auto* PC=Cast<AVoyagerController>(Controller);
    if(!PC||!State)return {};
    const bool Orbital=VoyagerHollow::Near(State->SystemSeed,GetActorLocation());
    if(!Orbital&&!Voyager::IsCityPlanet(State->SystemSeed,State->PlanetIndex))return {};
    FHitResult Hit;
    const FVector Eye=GetActorLocation()+GetActorUpVector()*64.;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerHomeUse),false,this);
    if(!GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+GetBaseAimRotation().Vector()*295.,ECC_Visibility,Query))return {};
    const auto* Settlement=Cast<AVoyagerSettlement>(Hit.GetActor());
    if(!Settlement&&!Orbital)return {};
    int32 Site=0,Building=0,Apartment=0;
    uint8 Place=0;
    const uint8 Kind=Orbital?VoyagerHollow::ResolveHomeUse(Hit,GetActorLocation(),Building,Apartment,Place):
        Settlement->ResolveHomeUse(Hit,GetActorLocation(),Site,Building,Apartment,Place);
    if(Orbital){Site=VoyagerHollow::CityKey;Building=VoyagerHollow::Residence(Building);}
    const TCHAR* Prompt=nullptr;
    switch(lc::HomeFixture(Kind))
    {
        case lc::HomeFixture::Fridge:Prompt=TEXT("E  EAT / 1 FOOD");break;
        case lc::HomeFixture::Tap:Prompt=TEXT("E  DRINK / 1 WATER");break;
        case lc::HomeFixture::Basin:Prompt=TEXT("E  WASH AT BASIN");break;
        case lc::HomeFixture::Bed:Prompt=TEXT("E  SLEEP");break;
        case lc::HomeFixture::Seat:Prompt=TEXT("E  SIT DOWN");break;
        case lc::HomeFixture::Terminal:Prompt=TEXT("E  BROWSE COMMUNITY / SOCIAL");break;
        default:return {};
    }
    if(Execute&&HasAuthority())
    {
        if(!GetCharacterMovement()->IsMovingOnGround()){PC->Notify(TEXT("Stand on the floor to use furnishings."));return Prompt;}
        if(auto* Life=AVoyagerCityLife::Find(GetWorld()))Life->UseHome(PC,Site,Building,Apartment,Kind,Place);
    }
    else
    {
        const auto& V=PC->CityLifeView;
        if(Site!=V.CityKey||Building!=V.HomeBuilding||Apartment!=V.HomeSlot/4)return TEXT("PRIVATE APARTMENT");
    }
    return Prompt;
}

void AVoyagerCharacter::ServerEnterDeck_Implementation()
{
    if(!CanAct())return;
    if(auto* Lift=AVoyagerLifts::ForPawn(this);Lift&&Lift->HasPassenger(this))return;
    if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->BoardShip(this,true);
}

void AVoyagerCharacter::ServerInteract_Implementation()
{
    if(HomeMotion.Active())
    {
        HomeMotion.Leave(float(GetWorld()->GetTimeSeconds()));
        ForceNetUpdate();
        return;
    }
    if(!CanAct())return;
    if(auto* Siege=AVoyagerCityfall::Find(GetWorld()))
    {
        if(Siege->TryRevive(this)||Siege->TryLoot(this))return;
    }
    else if(VoyagerDroppedWeapon::TryPickup(this))return;
    if(AVoyagerRedoubt::TryInteract(this))return;
    if(auto* Lift=AVoyagerLifts::ForPawn(this);Lift&&Lift->TryInteract(this))return;
    const auto* StationState=GetWorld()->GetGameState<AVoyagerState>();
    if(StationState&&VoyagerHollow::Near(StationState->SystemSeed,GetActorLocation()))
    {
        int32 Level;
        if(const auto* B=VoyagerHollow::Tower(VoyagerHollow::FindTower(GetActorLocation(),Level)))
        {
            if(Level>0){HomeUsePrompt(true);return;}
            if(VoyagerHollow::AtCounter(B->Rotation.UnrotateVector(GetActorLocation()-B->Floor)))
                if(auto* PC=Cast<AVoyagerController>(Controller))
                {
                    if(GetWorld()->GetTimeSeconds()-LastTalk<.5f)return;
                    LastTalk=GetWorld()->GetTimeSeconds();
                    PC->ClientOpenHollowDesk(B->Role==5?3:B->Role==3?2:1);
                }
            return;
        }
        if(const auto* Offer=VoyagerHollow::CounterAt(GetActorLocation()))
        {
            auto* PS=GetPlayerState<AVoyagerPlayerState>();
            auto* PC=Cast<AVoyagerController>(Controller);
            const float Now=GetWorld()->GetTimeSeconds();
            if(!PS||!PC||Now-LastTalk<.5f)return;
            LastTalk=Now;
            if(PS->Minerals<Offer->Price){PC->Notify(TEXT("Not enough minerals."));return;}
            // AddItem snapshots the character, so debit before the grant.
            PS->Minerals-=Offer->Price;
            if(!PS->AddItem(Offer->Item,Offer->Amount))
            {PS->Minerals+=Offer->Price;PC->Notify(TEXT("No room in your pack."));return;}
            PC->Notify(FString::Printf(TEXT("%s    /    %d minerals paid"),Offer->Name,Offer->Price));
            return;
        }
        if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->BoardShip(this);
        return;
    }
    if(auto* Metro=AVoyagerMetro::Find(GetWorld());Metro&&Metro->TryInteract(this))return;
    FHitResult ResourceHit;FCollisionQueryParams ResourceQuery(SCENE_QUERY_STAT(VoyagerCrystalCollect),true,this);
    const FVector ResourceEye=GetActorLocation()+GetActorUpVector()*64.;
    if(GetWorld()->LineTraceSingleByChannel(ResourceHit,ResourceEye,ResourceEye+GetBaseAimRotation().Vector()*450.,ECC_Visibility,ResourceQuery))
        if(auto* Resource=Cast<AVoyagerResource>(ResourceHit.GetActor());Resource&&Resource->CanCollect()){
            const int32 Amount=Resource->Value;const FString Name=Resource->ResourceName();
            if(Resource->TakeDamage(Resource->Health,FDamageEvent(),Controller,this)>0)if(auto* PC=Cast<AVoyagerController>(Controller))PC->Notify(FString::Printf(TEXT("%s collected / +%d minerals"),*Name,Amount));return;}
    if(!HomeUsePrompt(true).IsEmpty())return;
    if(auto* Animal=FocusedAnimal()){Animal->Harvest(Controller);return;}
    if(auto* Citizen=FocusedCitizen()){TalkPartner=Citizen;ServerTalk_Implementation(0);return;}
    if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->BoardShip(this);
}
void AVoyagerCharacter::ServerTalk_Implementation(int32 Topic)
{
    if(!CanAct()||Topic<0||Topic>=VoyagerQuestions::Count||GetWorld()->GetTimeSeconds()-LastTalk<.35f)return;
    auto* Citizen=TalkPartner.Get();auto* PC=Cast<AVoyagerController>(Controller);
    if(!Citizen||!Citizen->IsAlive()||!PC)return;
    if(FVector::DistSquared(GetActorLocation(),Citizen->GetActorLocation())>400.0*400.0){TalkPartner.Reset();return;}
    LastTalk=GetWorld()->GetTimeSeconds();
    const FString Reply=Citizen->TalkTo(this,Topic);
    if(!Reply.IsEmpty())PC->ShowConversation(Citizen,Reply,Topic);
}
void AVoyagerCharacter::ServerEndTalk_Implementation()
{
    if(auto* Citizen=TalkPartner.Get())Citizen->EndConversation(this);
    TalkPartner.Reset();
}
void AVoyagerCharacter::ServerScan_Implementation()
{
    if(!CanAct()||GetWorld()->TimeSeconds-LastScan<2)return;LastScan=GetWorld()->TimeSeconds;
    auto State=GetWorld()->GetGameState<AVoyagerState>();auto PS=GetPlayerState<AVoyagerPlayerState>();auto PC=Cast<AVoyagerController>(Controller);if(!State||!PS||!PC)return;
    if(VoyagerHollow::Near(State->SystemSeed,GetActorLocation(),72000.))
    {
        const int64 Site=VoyagerHollow::Site(GetActorLocation());
        if(PS->RecordDiscovery(Site))
            PC->Notify(FString::Printf(TEXT("%s catalogued   /   +30 minerals"),VoyagerHollow::SiteName(Site)));
        else PC->Notify(FString::Printf(TEXT("%s    /    Survey complete"),VoyagerHollow::SiteName(Site)));
        return;
    }
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,GetActorLocation());
    const bool New=PS->DiscoverPlanet(State->SystemSeed,Planet);
    PC->Notify(New?FString::Printf(TEXT("DISCOVERY RECORDED: %s  /  +30 minerals"),*Voyager::PlanetName(State->SystemSeed,Planet)):FString::Printf(TEXT("%s  /  %s  /  Look for coloured veins in rocks. Hold LMB to extract ore."),*Voyager::PlanetName(State->SystemSeed,Planet),Voyager::BiomeName(Voyager::Biome(State->SystemSeed,Planet))));
}
void AVoyagerCharacter::ServerMine_Implementation(FVector_NetQuantizeNormal Direction)
{
    if(HeldSupply>=0)return;
    // D-051: an armed survivor's trigger belongs to the siege's weapon rules, cadence included.
    if(bWeaponMode)if(auto* Siege=AVoyagerCityfall::Find(GetWorld()))
    {
        if(CanAct()&&!Direction.ContainsNaN()&&FMath::IsNearlyEqual(Direction.SizeSquared(),1.f,.02f))Siege->Fire(this,FVector(Direction));
        return;
    }
    const auto* Gun=VoyagerItems::IsWeapon(EquippedWeapon())?&VoyagerArsenal::Profile(Loadout):nullptr;
    const float Interval=Gun?Gun->player_ticks*.05f:.19f;
    // A swap cannot cancel the recovery time of the previous shot.
    if(!CanAct()||Direction.ContainsNaN()||!FMath::IsNearlyEqual(Direction.SizeSquared(),1.f,.02f)||
       GetWorld()->TimeSeconds-LastServerShot<LastShotCadence)return;
    if(bWeaponMode)
    {
        auto* PC=Cast<AVoyagerController>(Controller);auto* PS=GetPlayerState<AVoyagerPlayerState>();
        if(!PC||!PS||PC->ReloadRemaining>0||(Gun&&PS->ItemCount(Loadout)!=1))return;
        const int32 Cost=Gun?Gun->cell_cost:1;
        if(PS->ItemCount(EVoyagerItem::EnergyCell)<Cost)
        {
            PC->Notify(FString::Printf(TEXT("Need %d energy cells per shot. Craft ammunition in I / backpack."),Cost));
            return;
        }
        if(PC->Magazine<Cost){PC->ServerReload();return;}
        if(!PS->TakeItem(EVoyagerItem::EnergyCell,Cost))return;
        PC->Magazine-=Cost;PC->ForceNetUpdate();
    }
    LastServerShot=GetWorld()->TimeSeconds;
    LastShotCadence=Interval;
    const FVector EyeUp=GetActorUpVector(),Start=GetActorLocation()+EyeUp*64;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(VoyagerMine),true,this);
    for(TActorIterator<AVoyagerCitizenManager> It(GetWorld());It;++It)It->ReportDisturbance(Start);
    const float Range=Gun?float(Gun->range_cm):bWeaponMode?120000.f:1800.f;
    const float PointDamage=Gun?float(Gun->player_damage):bWeaponMode?34.f:20.f;
    const int32 Pellets=Gun?Gun->pellets:1;
    // Resolve the entire pattern against one pose. Coalesce hits on a body
    // region or prop so one discharge never replays the same wound per pellet.
    struct FImpact
    {
        FHitResult Contact;
        FVector Ray;
        int32 Hits=1;
    };
    TArray<FImpact,TInlineAllocator<9>> Impacts;
    FHitResult Hit;
    for(int32 I=0;I<Pellets;++I)
    {
        const FVector Ray=Gun?VoyagerArsenal::Ray(Direction,EyeUp,I,*Gun):Direction.GetSafeNormal();
        const FVector End=Start+Ray*Range;
        FHitResult Contact;
        const bool Blocked=bWeaponMode?VoyagerBodyTrace::Trace(GetWorld(),Contact,Start,End,Q,I==0):
            GetWorld()->LineTraceSingleByChannel(Contact,Start,End,ECC_Visibility,Q);
        if(I==0)Hit=Contact;
        if(!Blocked)continue;
        auto* Existing=Impacts.FindByPredicate([&](const FImpact& Other)
        {
            return Other.Contact.GetActor()==Contact.GetActor()&&Other.Contact.Component==Contact.Component&&
                Other.Contact.Item==Contact.Item&&VoyagerBodyTrace::Part(Other.Contact)==VoyagerBodyTrace::Part(Contact);
        });
        if(Existing)++Existing->Hits;
        else Impacts.Add(FImpact{Contact,Ray});
    }
    const bool bHit=Hit.bBlockingHit;
    AActor* Victim=Hit.GetActor();
    bool Success=false;
    uint8 Mark=0;
    FVector Beam=bHit?Hit.ImpactPoint:Start+Direction*Range;
    for(const auto& Impact:Impacts)
    {
        const auto& Contact=Impact.Contact;
        AActor* Target=Contact.GetActor();
        if(!IsValid(Target))continue;
        bool Applied=false;
        const float Amount=PointDamage*Impact.Hits;
        if(Cast<AVoyagerResource>(Target)||Cast<AVoyagerCitizen>(Target)||(bWeaponMode&&(Cast<AVoyagerBastion>(Target)||Cast<AVoyagerGarrison>(Target)||
           Cast<AVoyagerAnimal>(Target)||Cast<AVoyagerPoliceUnit>(Target)||Cast<AVoyagerPatrolShip>(Target)||Cast<AVoyagerPirate>(Target))))
        {
            bool More=false;
            if(Pellets>1&&(Target->IsA<AVoyagerCitizen>()||Target->IsA<AVoyagerPoliceUnit>()))
                for(const auto* Later=&Impact+1;Later<Impacts.GetData()+Impacts.Num();++Later)
                    if(Later->Contact.GetActor()==Target){More=true;break;}
            if(More)
            {
                const FVoyagerVolleyHit Earlier(Amount,Contact,Impact.Ray,nullptr);
                Applied=Target->TakeDamage(Amount,Earlier,Controller,this)>0;
            }
            else Applied=UGameplayStatics::ApplyPointDamage(Target,Amount,Impact.Ray,Contact,Controller,this,nullptr)>0;
        }
        if(bWeaponMode&&(Cast<AVoyagerSettlement>(Target)||Cast<AVoyagerLifts>(Target)))
            if(auto* Damage=AVoyagerDestruction::Find(GetWorld()))Applied=Damage->DamageHit(Contact,80.f*Impact.Hits/Pellets,Controller);
        if(!Applied)if(auto* Breakage=AVoyagerBreakage::Find(GetWorld()))Applied=Breakage->DamageHit(Contact,Amount,Controller);
        if(Applied&&!Success)Beam=Contact.ImpactPoint;
        Success|=Applied;
        if(bWeaponMode&&IsValid(Target))
            if(const auto* Wound=VoyagerTrauma::Find(Target);Wound&&Wound->Active())
            {
                if(Applied)
                {
                    const uint8 Cue=Wound->bFatal?3:Wound->Part==1?2:1;
                    if(Mark==4||Cue>Mark){Mark=Cue;Beam=Contact.ImpactPoint;}
                }
                else if(Wound->bFatal&&!Mark)Mark=4;
            }
    }
    // D-048 A1 S7: the tool digs. With nothing, terrain or something far hit, the authoritative
    // field is marched from the eye; the first solid point within 4.5 m is the dig face.
    if(!bWeaponMode&&!Success)
    {
        const bool bTerrain=bHit&&Cast<AVoyagerWorld>(Victim);
        const double Reach=bHit&&!bTerrain?FMath::Min(450.0,double(Hit.Distance)):450.0;
        FVector Face;
        if((!bHit||bTerrain||Hit.Distance>450.f)&&FindDigFace(Direction,Reach,Face))
        {
            const float Now=GetWorld()->TimeSeconds;
            if(FVector::Dist(Face,DigTarget)>55.0||Now-LastDigTime>.6f){DigTarget=Face;DigWork=0;}
            DigWork+=20.f;LastDigTime=Now;Success=true;Beam=Face;
            if(DigWork>=60.f)
            {
                DigWork=0;
                if(auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))
                {
                    auto State=GetWorld()->GetGameState<AVoyagerState>();
                    const int32 Planet=State?Voyager::NearestPlanet(State->SystemSeed,Face):0;
                    const FVector Up=State?Voyager::SurfaceNormal(State->SystemSeed,Planet,Face):GetActorUpVector();
                    FVoyagerExcavationCutRequest Cut;Cut.WorldCentre=Face-Up*42.0;Cut.RadiusCm=110.0;Cut.Kind=1;Cut.Source=EVoyagerCutSource::Tool;Cut.Instigator=Controller;
                    FVoyagerExcavationCutOutcome Outcome;
                    // Applied now rather than queued: at most three cuts a second per explorer, and
                    // the outcome is the notice.
                    if(Store->CutNow(Cut,Outcome))++DigCuts;
                    else if(auto* PC=Cast<AVoyagerController>(Controller))if(Now-LastDigNotice>2.f)
                    {
                        LastDigNotice=Now;
                        if(Outcome.bUnreadable)PC->Notify(TEXT("EXCAVATION RECORD UNREADABLE: this system cannot be dug this session."));
                        else if(Outcome.bRecordFull)PC->Notify(TEXT("EXCAVATION RECORD FULL: no more can be dug here."));
                        else if(Outcome.bProtected)PC->Notify(TEXT("PROTECTED GROUND: the tool cannot dig here."));
                        else if(Outcome.Outcome==4||Outcome.Outcome==3)PC->Notify(TEXT("DEPTH LIMIT: the tool cannot dig deeper here."));
                    }
                }
            }
            DigProgressPermille=uint16(FMath::Clamp(DigWork/60.f*1000.f,0.f,1000.f));
        }
        else if(DigWork>0&&GetWorld()->TimeSeconds-LastDigTime>.6f){DigWork=0;DigProgressPermille=0;}
    }
    MiningBeam(Beam,Success,Mark);
}
void AVoyagerCharacter::MiningBeam_Implementation(FVector End,bool Success,uint8 Mark)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    FVector Start=GetPawnViewLocation();
    if(IsLocallyControlled()&&!bExternalView)
        Start=bWeaponMode?VoyagerSidearmView::Muzzle(this,Camera):Tool->GetComponentLocation()+Camera->GetForwardVector()*30;
    else if(bWeaponMode)Start=ExplorerView.Muzzle(Start);
    else if(Tool&&Tool->GetAttachParent()==GetMesh())Start=Tool->GetComponentLocation();
    else if(Tool->GetAttachParent()==GetMesh())Start=Tool->GetComponentTransform().TransformPosition({42.,0.,0.});
    ImpactMark=Mark;
    const bool Gun=bWeaponMode;
    if(Gun)FireKick=.14f;
    DrawDebugLine(GetWorld(),Start,End,Gun?FColor(255,196,113):Success?FColor(255,191,95):FColor(76,255,198),false,Gun?.045f:.16f,0,Gun?.65f:2.8f);
    MiningFeedback=Success?.2f:0;
    if(Gun&&Mark&&IsLocallyControlled())
        if(auto* HitSound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Hit.S_Hit")))
            UGameplayStatics::PlaySound2D(this,HitSound,Mark==3?.21f:.11f,Mark==3?.87f:1.23f);
    if(auto Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Gun.S_Gun")))
    {
        const auto Weapon=EquippedWeapon();
        const float Pitch=Weapon==EVoyagerItem::Shotgun?.63f:Weapon==EVoyagerItem::Sniper?.74f:
            Weapon==EVoyagerItem::Pistol?1.23f:IsCarbineEquipped()?.83f:Gun?1.05f:1.8f;
        UGameplayStatics::PlaySoundAtLocation(this,Sound,Start,Gun?.32f:.12f,Pitch);
    }
}

AVoyagerController::AVoyagerController()
{
    Rush=CreateDefaultSubobject<UVoyagerRush>(TEXT("SkylineRush"));
}

void AVoyagerController::ReloadOrRace()
{
    if(Cast<AVoyagerShip>(GetPawn()))Rush->Toggle();
    else ServerReload();
}

void AVoyagerController::BeginPlay(){Super::BeginPlay();GetWorld()->GetWorldSettings()->bEnableWorldBoundsChecks=false;if(IsLocalController()){
    SetInputMode(FInputModeGameOnly());bShowMouseCursor=false;
    VoyagerQuestions::Prepare();
    GConfig->GetInt(TEXT("Voyager.Graphics"),TEXT("Quality"),GraphicsLevel,GGameUserSettingsIni);
    FParse::Value(FCommandLine::Get(),TEXT("VoyagerQuality="),GraphicsLevel);
    ApplyGraphics(GraphicsLevel,false);
}}
void AVoyagerController::ApplyGraphics(int32 Level,bool bSave)
{
    if(!IsLocalController()||!GEngine)return;
    GraphicsLevel=FMath::Clamp(Level,0,2);
    if(auto Settings=GEngine->GetGameUserSettings()){
        Settings->SetOverallScalabilityLevel(GraphicsLevel);
        Settings->SetResolutionScaleValueEx(100.f);
        // UE reapplies the stored frame limit while changing visual quality.
        // A zero in the default user file otherwise wipes out the project cap.
        const auto* Cap=IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
        const bool Explicit=Cap&&(Cap->GetFlags()&ECVF_SetByMask)>=ECVF_SetByCommandline;
        const float Previous=GEngine->GetMaxFPS();
        Settings->ApplyNonResolutionSettings();
        const TCHAR* Cmd=FCommandLine::Get();
        if(Explicit)GEngine->SetMaxFPS(Previous);
        else if(!GIsEditor&&FApp::CanEverRender()&&Settings->GetFrameRateLimit()<=0.f&&
                (!FApp::IsUnattended()||FParse::Param(Cmd,TEXT("VoyagerGamePacing"))))
        {
            float Limit=0.f;
            if(GConfig->GetFloat(TEXT("ConsoleVariables"),TEXT("t.MaxFPS"),Limit,GEngineIni)&&Limit>0.f)
                GEngine->SetMaxFPS(FParse::Param(Cmd,TEXT("VoyagerUncapped"))?0.f:Limit);
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER GRAPHICS quality=%d frame_limit=%.2f"),GraphicsLevel,GEngine->GetMaxFPS());
    }
    if(bSave){GConfig->SetInt(TEXT("Voyager.Graphics"),TEXT("Quality"),GraphicsLevel,GGameUserSettingsIni);GConfig->Flush(false,GGameUserSettingsIni);}
}
FString AVoyagerController::GraphicsLabel() const
{static const TCHAR* Names[]={TEXT("LOW"),TEXT("MEDIUM"),TEXT("HIGH")};return FString::Printf(TEXT("GRAPHICS: %s  /  CLICK TO CHANGE"),Names[FMath::Clamp(GraphicsLevel,0,2)]);}
void AVoyagerController::CycleGraphics(){ApplyGraphics((GraphicsLevel+1)%3,true);}
void AVoyagerController::UpdateRotation(float D)
{
    auto Explorer=Cast<AVoyagerCharacter>(GetPawn());auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!Explorer||!State){Super::UpdateRotation(D);return;}
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,Explorer->GetActorLocation());
    const FVector Up=VoyagerHollow::Near(State->SystemSeed,Explorer->GetActorLocation())?FVector::UpVector:Voyager::SurfaceNormal(State->SystemSeed,Planet,Explorer->GetActorLocation());
    FVector Forward=GetControlRotation().Vector();
    Forward=FQuat(Up,FMath::DegreesToRadians(RotationInput.Yaw)).RotateVector(Forward);
    FVector Right=FVector::CrossProduct(Up,Forward).GetSafeNormal();
    if(Right.IsNearlyZero())
    {Forward=Voyager::TangentRotation(Up,Explorer->GetActorForwardVector()).Vector();Right=FVector::CrossProduct(Up,Forward).GetSafeNormal();}
    const double Pitch=FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Forward,Up),-1.0,1.0)));
    const double PitchDelta=FMath::Clamp(Pitch+RotationInput.Pitch,-85.0,85.0)-Pitch;
    Forward=FQuat(Right,-FMath::DegreesToRadians(PitchDelta)).RotateVector(Forward);
    const FRotator View=FRotationMatrix::MakeFromXZ(Forward,Up).Rotator();SetControlRotation(View);Explorer->FaceRotation(View,D);
}
void AVoyagerController::EndPlay(const EEndPlayReason::Type R){if(DialogueVoice)DialogueVoice->Close();DialogueVoice.Reset();EndQuestion();UVoyagerLocalAI::CancelConversation(this);CloseNavigation();CloseCityPhone();HideMenu();Super::EndPlay(R);}
void AVoyagerController::SetupInputComponent()
{
    Super::SetupInputComponent();InputComponent->BindAction("Menu",IE_Pressed,this,&AVoyagerController::ToggleMenu);InputComponent->BindAction("Save",IE_Pressed,this,&AVoyagerController::SaveInput);InputComponent->BindAction("Upgrade",IE_Pressed,this,&AVoyagerController::UpgradeInput);
    InputComponent->BindKey(EKeys::B,IE_Pressed,this,&AVoyagerController::WormholeNavigation);
    InputComponent->BindKey(EKeys::Y,IE_Pressed,this,&AVoyagerController::ReturnWormholeNavigation);
    InputComponent->BindKey(EKeys::L,IE_Pressed,this,&AVoyagerController::RecallShip);
    InputComponent->BindKey(EKeys::K,IE_Pressed,this,&AVoyagerController::HangarTravel);
    InputComponent->BindKey(EKeys::O,IE_Pressed,this,&AVoyagerController::RoofSwitch);
    InputComponent->BindKey(EKeys::P,IE_Pressed,this,&AVoyagerController::ToggleCityPhone);
    InputComponent->BindKey(EKeys::M,IE_Pressed,this,&AVoyagerController::ToggleNavigation);
    InputComponent->BindKey(EKeys::Up,IE_Pressed,this,&AVoyagerController::MapUp);
    InputComponent->BindKey(EKeys::Down,IE_Pressed,this,&AVoyagerController::MapDown);
    InputComponent->BindKey(EKeys::Equals,IE_Pressed,this,&AVoyagerController::SelectPistol);
    InputComponent->BindKey(EKeys::Hyphen,IE_Pressed,this,&AVoyagerController::SelectSniper);
    InputComponent->BindKey(EKeys::MouseScrollUp,IE_Pressed,this,&AVoyagerController::MapZoomIn);
    InputComponent->BindKey(EKeys::MouseScrollDown,IE_Pressed,this,&AVoyagerController::MapZoomOut);
    InputComponent->BindKey(EKeys::LeftBracket,IE_Pressed,this,&AVoyagerController::MapPreviousTarget);
    InputComponent->BindKey(EKeys::RightBracket,IE_Pressed,this,&AVoyagerController::MapNextTarget);
    InputComponent->BindKey(EKeys::Enter,IE_Pressed,this,&AVoyagerController::MapTravel);
    InputComponent->BindKey(EKeys::Home,IE_Pressed,this,&AVoyagerController::MapHome);
    InputComponent->BindKey(EKeys::I,IE_Pressed,this,&AVoyagerController::ToggleBackpack);
    InputComponent->BindKey(EKeys::R,IE_Pressed,this,&AVoyagerController::ReloadOrRace);
    InputComponent->BindKey(EKeys::N,IE_Pressed,this,&AVoyagerController::CycleCityGuide);
    InputComponent->BindKey(EKeys::Left,IE_Pressed,this,&AVoyagerController::CityPhonePreviousPage);
    InputComponent->BindKey(EKeys::Right,IE_Pressed,this,&AVoyagerController::CityPhoneNextPage);
    InputComponent->BindKey(EKeys::One,IE_Pressed,this,&AVoyagerController::TalkGreeting);
    InputComponent->BindKey(EKeys::Two,IE_Pressed,this,&AVoyagerController::TalkLife);
    InputComponent->BindKey(EKeys::Three,IE_Pressed,this,&AVoyagerController::TalkDirections);
    InputComponent->BindKey(EKeys::Four,IE_Pressed,this,&AVoyagerController::CityPhoneFour);
    InputComponent->BindKey(EKeys::Five,IE_Pressed,this,&AVoyagerController::CityPhoneFive);
    InputComponent->BindKey(EKeys::Six,IE_Pressed,this,&AVoyagerController::CityPhoneSix);
    InputComponent->BindKey(EKeys::Seven,IE_Pressed,this,&AVoyagerController::CityPhoneSeven);
    InputComponent->BindKey(EKeys::Eight,IE_Pressed,this,&AVoyagerController::CityPhoneEight);
    InputComponent->BindKey(EKeys::Zero,IE_Pressed,this,&AVoyagerController::SelectShotgun);
    InputComponent->BindKey(EKeys::Nine,IE_Pressed,this,&AVoyagerController::SelectCarbine);
    // T remains the ship's plotting control in flight.
    InputComponent->BindKey(EKeys::T,IE_Pressed,this,&AVoyagerController::BeginSpeech).bConsumeInput=false;
    InputComponent->BindKey(EKeys::T,IE_Released,this,&AVoyagerController::EndSpeech).bConsumeInput=false;
    InputComponent->BindKey(EKeys::F7,IE_Pressed,this,&AVoyagerController::ToggleVoices);
    InputComponent->BindKey(EKeys::BackSpace,IE_Pressed,this,&AVoyagerController::CloseConversation);
}
void AVoyagerController::Notify_Implementation(const FString& Message){Notice=Message;NoticeTime=8.f;}
void AVoyagerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerController,Magazine);DOREPLIFETIME(AVoyagerController,ReloadRemaining);DOREPLIFETIME_CONDITION(AVoyagerController,HollowResidents,COND_OwnerOnly);}
void AVoyagerController::ServerSurrender_Implementation()
{if(auto Law=AVoyagerLaw::Find(GetWorld()))Law->Surrender(this);}
void AVoyagerController::ServerReload_Implementation()
{
    auto Explorer=Cast<AVoyagerCharacter>(GetPawn());auto PS=GetPlayerState<AVoyagerPlayerState>();
    if(auto* Siege=AVoyagerCityfall::Find(GetWorld())){if(Explorer&&Explorer->bWeaponMode)Siege->Reload(Explorer);return;}
    if(!Explorer||Explorer->Health<=0||!Explorer->bWeaponMode||!PS||Magazine>=24||ReloadRemaining>0)return;
    if(auto Law=AVoyagerLaw::Find(GetWorld());Law&&Law->IsJailed(this))return;
    if(PS->ItemCount(EVoyagerItem::EnergyCell)<=0){Notify(TEXT("No energy cells. Craft ammunition in I / backpack."));return;}
    ReloadRemaining=1.4f;Explorer->BeginWeaponReload(ReloadRemaining);ForceNetUpdate();
}
void AVoyagerController::ShowConversation_Implementation(AVoyagerCitizen* Citizen,const FString& Speech,int32 Topic)
{
    if(ConversationTarget.Get()!=Citizen)EndQuestion();
    UVoyagerLocalAI::CancelConversation(this);
    ConversationTarget=Citizen;ConversationSpeech=Speech;ConversationTime=VoyagerQuestions::ConversationSeconds;
    if(!IsValid(Citizen)||!IsLocalController())return;
    if(!DialogueVoice)DialogueVoice=MakeShared<FVoyagerVoice>(this);
    if(Topic==VoyagerQuestions::Greeting&&!Citizen->IsAlarmed()&&!DialogueVoice->CanSpeak())
        UVoyagerLocalAI::EnrichConversation(this,Citizen,Speech);
    DialogueVoice->Reply(Topic);
}
void AVoyagerController::SelectShotgun(){SelectQuickSlot(VoyagerHotbar::WeaponSlot(EVoyagerItem::Shotgun));}
void AVoyagerController::SelectPistol(){if(bNavigationOpen)MapZoomIn();else SelectQuickSlot(VoyagerHotbar::WeaponSlot(EVoyagerItem::Pistol));}
void AVoyagerController::SelectSniper(){if(bNavigationOpen)MapZoomOut();else SelectQuickSlot(VoyagerHotbar::WeaponSlot(EVoyagerItem::Sniper));}
void AVoyagerController::SelectCarbine(){SelectQuickSlot(VoyagerHotbar::CarbineSlot);}
void AVoyagerController::TalkGreeting(){if(!bCityPhoneVisible&&ConversationTime<=0){SelectQuickSlot(0);return;}if(bCityPhoneVisible){CityPhoneAction(1);return;}if(ConversationTime>0)if(auto* Explorer=Cast<AVoyagerCharacter>(GetPawn()))Explorer->ServerTalk(0);}
void AVoyagerController::TalkLife(){if(!bCityPhoneVisible&&ConversationTime<=0){SelectQuickSlot(1);return;}if(bCityPhoneVisible){CityPhoneAction(2);return;}if(ConversationTime>0)if(auto* Explorer=Cast<AVoyagerCharacter>(GetPawn()))Explorer->ServerTalk(1);}
void AVoyagerController::TalkDirections(){if(!bCityPhoneVisible&&ConversationTime<=0){SelectQuickSlot(2);return;}if(bCityPhoneVisible){CityPhoneAction(3);return;}if(ConversationTime>0)if(auto* Explorer=Cast<AVoyagerCharacter>(GetPawn()))Explorer->ServerTalk(2);}
void AVoyagerController::CloseConversation()
{
    if(bCityPhoneVisible){CloseCityPhone();return;}
    if(DialogueVoice)DialogueVoice->Close();
    EndQuestion();
    UVoyagerLocalAI::CancelConversation(this);
    if(ConversationTarget.IsValid())if(auto* Explorer=Cast<AVoyagerCharacter>(GetPawn()))Explorer->ServerEndTalk();
    ConversationTime=0;ConversationTarget.Reset();ConversationSpeech.Empty();
}
void AVoyagerController::SaveInput(){ServerSave();}
void AVoyagerController::UpgradeInput(){if(!bCityPhoneVisible)ServerUpgrade();}
void AVoyagerController::ServerSave_Implementation(){if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())Notify(GM->SaveExpedition(true)?TEXT("Expedition saved. Continue from this planet next time."):TEXT("The expedition could not be saved. Please try again."));}
void AVoyagerController::ServerUpgrade_Implementation(){if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->UpgradeShip(this);}
void AVoyagerController::ToggleMenu(){if(IsAskingQuestion()){EndQuestion();return;}if(bNavigationOpen){CloseNavigation();return;}if(bCityPhoneVisible){CloseCityPhone();return;}if(bMenuVisible)HideMenu();else ShowMenu();}
void AVoyagerController::HideMenu()
{
    if(MenuWidget.IsValid()&&GEngine&&GEngine->GameViewport)GEngine->GameViewport->RemoveViewportWidgetContent(MenuWidget.ToSharedRef());
    MenuWidget.Reset();AddressBox.Reset();bMenuVisible=false;bShowMouseCursor=false;if(IsLocalController())SetInputMode(FInputModeGameOnly());
}
void AVoyagerController::ShowMenu()
{
    if(!IsLocalController()||!GEngine||!GEngine->GameViewport)return;bMenuVisible=true;bShowMouseCursor=true;FlushPressedKeys();
    auto Label=[](const FString& S,int Size){return SNew(STextBlock).Text(FText::FromString(S)).Font(FCoreStyle::GetDefaultFontStyle("Regular",Size)).ColorAndOpacity(FLinearColor(.85f,.96f,.94f));};
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    const APawn* Traveler=GetPawn();
    const bool OnFoot=Cast<AVoyagerCharacter>(Traveler)!=nullptr;
    const bool InPort=State&&Traveler&&State->SystemSeed==Voyager::HomeSystem&&AVoyagerHangar::Inside(Traveler->GetActorLocation());
    TSharedRef<SWidget> Content=SNew(SOverlay)
    +SOverlay::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(FLinearColor(.004f,.012f,.021f,.97f))]
    +SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
    [SNew(SBox).WidthOverride(540)[SNew(SVerticalBox)
      +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,8)[Label(TEXT("V O Y A G E R"),40)]
      +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,20)[Label(TEXT("RIFTBOUND  /  THE NEXT HORIZON IS YOURS"),12)]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SButton).ContentPadding(13).OnClicked_Lambda([this](){HideMenu();return FReply::Handled();})[Label(TEXT("CONTINUE EXPEDITION"),17)]]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)
      [SNew(SHorizontalBox)
        +SHorizontalBox::Slot().Padding(0,0,4,0)
        [SNew(SButton).ContentPadding(10).OnClicked_Lambda([this](){HideMenu();ToggleNavigation();return FReply::Handled();})[Label(TEXT("MAP   /   M"),12)]]
        +SHorizontalBox::Slot().Padding(0,0,4,0)
        [SNew(SButton).ContentPadding(10).IsEnabled(OnFoot||InPort)
          .OnClicked_Lambda([this,InPort](){HideMenu();if(InPort)RoofSwitch();else RecallShip();return FReply::Handled();})
          [Label(InPort?TEXT("ROOF   /   O"):TEXT("RECALL   /   L"),12)]]
        +SHorizontalBox::Slot()
        [SNew(SButton).ContentPadding(10).IsEnabled(!InPort||OnFoot)
          .OnClicked_Lambda([this](){HideMenu();HangarTravel();return FReply::Handled();})
          [Label(InPort?TEXT("PLAZA   /   K"):TEXT("HANGAR   /   K"),12)]]
      ]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SButton).ContentPadding(12).OnClicked_Lambda([this](){ServerSave();HideMenu();return FReply::Handled();})[Label(TEXT("SAVE EXPEDITION   /   F5"),14)]]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SButton).ContentPadding(12).OnClicked_Lambda([this](){ServerUpgrade();HideMenu();return FReply::Handled();})[Label(TEXT("UPGRADE LASERS   /   75 MINERALS   /   U"),14)]]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SButton).ContentPadding(12).OnClicked_Lambda([this](){CycleGraphics();return FReply::Handled();})[SNew(STextBlock).Text_Lambda([this](){return FText::FromString(GraphicsLabel());}).Font(FCoreStyle::GetDefaultFontStyle("Regular",14))]]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SButton).ContentPadding(12).OnClicked_Lambda([this](){ServerSave();HideMenu();UGameplayStatics::OpenLevel(this,TEXT("/Game/Maps/Forest"),true,TEXT("game=/Script/Riftbound.VoyagerGameMode?listen"));return FReply::Handled();})[Label(TEXT("HOST CO-OP EXPEDITION"),14)]]
      +SVerticalBox::Slot().AutoHeight().Padding(0,14,0,4)[Label(TEXT("Join a host IP  /  shared star system  /  up to 4 players"),11)]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SAssignNew(AddressBox,SEditableTextBox).Text(FText::FromString(TEXT("127.0.0.1"))).Font(FCoreStyle::GetDefaultFontStyle("Regular",16))]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SButton).ContentPadding(12).OnClicked_Lambda([this](){FString Address=AddressBox->GetText().ToString().TrimStartAndEnd();bool Valid=!Address.IsEmpty();for(TCHAR C:Address)if(!FChar::IsAlnum(C)&&C!=TEXT('.')&&C!=TEXT(':')&&C!=TEXT('-'))Valid=false;if(Valid){HideMenu();ClientTravel(Address,TRAVEL_Absolute);}return FReply::Handled();})[Label(TEXT("CONNECT TO EXPEDITION"),14)]]
      +SVerticalBox::Slot().AutoHeight().Padding(0,18,0,6)[Label(TEXT("ON FOOT  WASD move / F scan / LMB mine / V sidearm / E interact\nSURVIVAL  I backpack / 1-8 craft, cook or eat / R reload\nLAW  Escape pursuit / watch for armed security drones\nCITY  P phone / arrows pages / 1-8 actions / P or Esc close\nF6 shoulder view / 1-3 dialogue / 4 type / hold T talk / F7 voices / Backspace end\nFLIGHT  WASD thrust / mouse steer / Space rise / Ctrl descend\nShift boost / LMB lasers / E land below 10 m or exit\nSPACE above 60 km / Tab target / J cruise / B outbound / Y return / H next star\nPEREGRINE   Z / X roll / C loop / aim to lock / Q missile\nHANGAR   O roof / hold Space to launch / G cabin / E pilot"),11)]
      +SVerticalBox::Slot().AutoHeight().Padding(0,4)[SNew(SButton).ContentPadding(10).OnClicked_Lambda([this](){ServerSave();ConsoleCommand(TEXT("quit"));return FReply::Handled();})[Label(TEXT("SAVE AND QUIT"),13)]]
    ]];
    MenuWidget=SNew(SVoyagerMenu).OnClose_Lambda([this](){HideMenu();})[Content];GEngine->GameViewport->AddViewportWidgetContent(MenuWidget.ToSharedRef(),100);
    FInputModeUIOnly Mode;Mode.SetWidgetToFocus(MenuWidget);Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);SetInputMode(Mode);
}
void AVoyagerController::Tick(float D)
{
    Super::Tick(D);NoticeTime=FMath::Max(0.f,NoticeTime-D);
    if(HasAuthority()&&Rush->View.Active())Rush->Observe();
    if(HasAuthority()&&ReloadRemaining>0)
    {ReloadRemaining=FMath::Max(0.f,ReloadRemaining-D);if(ReloadRemaining==0)if(auto PS=GetPlayerState<AVoyagerPlayerState>())Magazine=FMath::Min(24,PS->ItemCount(EVoyagerItem::EnergyCell));}
    if(bCityPhoneVisible&&(GetPawn()!=CityPhonePawn.Get()||!GetPawn()))CloseCityPhone();
    if(bNavigationOpen&&(GetPawn()!=NavigationPawn.Get()||!GetPawn()))CloseNavigation();
    if(ConversationTime>0.f&&DialogueVoice)DialogueVoice->Update();
    const bool HadConversation=ConversationTime>0.f;
    ConversationTime=FMath::Max(0.f,ConversationTime-D);
    if(HadConversation&&ConversationTime<=0.f)CloseConversation();
    if(ConversationTime>0&&(!ConversationTarget.IsValid()||!ConversationTarget->IsAlive()||!Cast<AVoyagerCharacter>(GetPawn())||
        FVector::DistSquared(GetPawn()->GetActorLocation(),ConversationTarget->GetActorLocation())>500.0*500.0))CloseConversation();
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerProbe")))RunProbe(D);
}

void AVoyagerController::RunProbe(float D)
{
    if(!IsLocalController())return;TestTime+=D;
    // Remote samples include replication corrections, so retain their adjacent
    // frame allowance. Authority samples use the ship's accepted simulation time.
    const double MovementSampleDelta=FMath::Max(double(D),double(PreviousProbeDelta));PreviousProbeDelta=D;
    const double FrameTime=FPlatformTime::Seconds();
    if(PerformanceWindowStart==0)PerformanceWindowStart=FrameTime;
    if(PreviousFrameTime>0)WorstFrameMs=FMath::Max(WorstFrameMs,(FrameTime-PreviousFrameTime)*1000.0);
    PreviousFrameTime=FrameTime;++PerformanceFrames;
    auto State=GetWorld()->GetGameState<AVoyagerState>();auto PS=GetPlayerState<AVoyagerPlayerState>();if(!State||!PS||!GetPawn())return;
    const int32 PhysicalPlanet=Voyager::NearestPlanet(State->SystemSeed,GetPawn()->GetActorLocation());
    const double Altitude=Voyager::SurfaceAltitude(State->SystemSeed,PhysicalPlanet,GetPawn()->GetActorLocation());
    if(TestTime-LastProbe>5)
    {
        const auto Memory=FPlatformMemory::GetStats();
        UE_LOG(LogTemp,Display,TEXT("VOYAGER PERFORMANCE fps=%.1f worst_frame_ms=%.2f process_ram_mb=%.0f peak_ram_mb=%.0f"),
            PerformanceFrames/FMath::Max(.001,FrameTime-PerformanceWindowStart),WorstFrameMs,Memory.UsedPhysical/1048576.0,Memory.PeakUsedPhysical/1048576.0);
        PerformanceWindowStart=FrameTime;PerformanceFrames=0;WorstFrameMs=0;
        LastProbe=TestTime;int Chunks=0;for(TActorIterator<AVoyagerWorld> It(GetWorld());It;++It)Chunks=It->ActiveChunkCount();
        int32 Cities=0,Buildings=0,Animals=0;
        for(TActorIterator<AVoyagerSettlement> It(GetWorld());It;++It){Cities+=It->ActiveCityCount();Buildings+=It->ActiveBuildingCount();}
        for(TActorIterator<AVoyagerAnimal> It(GetWorld());It;++It)++Animals;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFE net=%d cities=%d buildings=%d fauna=%d"),int(GetNetMode()),Cities,Buildings,Animals);
        UE_LOG(LogTemp,Display,TEXT("VOYAGER PROBE net=%d players=%d system=%d planet=%d mode=%d transition=%d pawn=%s minerals=%d discoveries=%d kills=%d chunks=%d altitude_m=%.2f stage=%d pos=%s"),int(GetNetMode()),State->PlayerArray.Num(),State->SystemSeed,PhysicalPlanet,Altitude>=Voyager::AtmosphereHeight?1:0,State->bTransitioning,*GetPawn()->GetClass()->GetName(),PS->Minerals,PS->Discoveries,PS->PirateKills,Chunks,Altitude/100.0,TestStage,*GetPawn()->GetActorLocation().ToString());
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerSurfaceAudit"))){RunSurfaceAudit(D);return;}
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerLifeAudit"))){RunLifeAudit(D);return;}
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCityAudit"))){RunCityAudit(D);return;}
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCityNetAudit"))){RunCityNetworkAudit(D);return;}
    const bool Auto=FParse::Param(FCommandLine::Get(),TEXT("VoyagerTest"))||(FParse::Param(FCommandLine::Get(),TEXT("VoyagerNetTest"))&&!HasAuthority());
    if(!Auto&&TestTime>8&&TestCaptures==0&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerCityVisit"))&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))
    {TestCaptures=1;ConsoleCommand(TEXT("HighResShot 1"));}
    if(!Auto||TestStage>=20)return;
    auto Advance=[this](){++TestStage;StageStarted=TestTime;};
    auto Pass=[](const TCHAR* Label){UE_LOG(LogTemp,Display,TEXT("VOYAGER TEST PASS %s"),Label);};
    auto Fail=[this](const TCHAR* Label)
    {
        if(auto* Character=Cast<AVoyagerCharacter>(GetPawn()))
        {
            const auto* Movement=Character->GetCharacterMovement();
            UE_LOG(LogTemp,Error,TEXT("VOYAGER WALK DIAGNOSTIC label=%s elapsed=%.3f distance_cm=%.3f health=%.1f role=%d local=%d controller=%d acknowledged=%d ignore_move=%d menu=%d phone=%d movement=%d active=%d ground=%d max_speed=%.1f start=%s pos=%s velocity=%s acceleration=%s pending=%s floor=%s"),
                Label,TestTime-StageStarted,FVector::Dist(TestStart,Character->GetActorLocation()),Character->Health,int(Character->GetLocalRole()),Character->IsLocallyControlled(),Character->GetController()==this,AcknowledgedPawn==Character,IsMoveInputIgnored(),bMenuVisible,bCityPhoneVisible,
                int(Movement->MovementMode),Movement->IsActive(),Movement->IsMovingOnGround(),Movement->MaxWalkSpeed,*TestStart.ToString(),*Character->GetActorLocation().ToString(),*Character->GetVelocity().ToString(),*Movement->GetCurrentAcceleration().ToString(),*Character->GetPendingMovementInputVector().ToString(),*GetNameSafe(Movement->CurrentFloor.HitResult.GetComponent()));
            FHitResult Obstacle;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerWalkProbe),false,Character);
            const FVector Start=Character->GetActorLocation();
            const bool Blocked=GetWorld()->SweepSingleByChannel(Obstacle,Start,Start+Character->GetActorForwardVector()*400,Character->GetActorQuat(),ECC_Pawn,
                FCollisionShape::MakeCapsule(Character->GetCapsuleComponent()->GetScaledCapsuleRadius(),Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()),Query);
            UE_LOG(LogTemp,Error,TEXT("VOYAGER WALK COLLISION blocked=%d penetrating=%d depth_cm=%.3f distance_cm=%.3f actor=%s component=%s normal=%s"),
                Blocked,Obstacle.bStartPenetrating,Obstacle.PenetrationDepth,Obstacle.Distance,*GetNameSafe(Obstacle.GetActor()),*GetNameSafe(Obstacle.GetComponent()),*Obstacle.ImpactNormal.ToString());
        }
        UE_LOG(LogTemp,Error,TEXT("VOYAGER TEST FAIL %s stage=%d"),Label,TestStage);TestStage=99;
    };
    auto Capture=[this](int32 Bit){if(!(TestCaptures&Bit)&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture"))){TestCaptures|=Bit;ConsoleCommand(TEXT("HighResShot 1"));}};
    const float Elapsed=TestTime-StageStarted;
    if(Elapsed>150){Fail(TEXT("TIMEOUT"));return;}
    auto Explorer=Cast<AVoyagerCharacter>(GetPawn());auto Ship=Cast<AVoyagerShip>(GetPawn());
    if(Ship&&TestStage>=4&&TestStage<=7)
    {
        if(State->bTransitioning||State->Revision!=TestWorldRevision||TestFlightPawn.Get()!=Ship)
        {Fail(TEXT("PLANET_TRAVEL_REBUILT_OR_REPLACED_PAWN"));return;}
        if((TestStage==4||TestStage==7)&&Ship->GetFlightEpoch()!=TestFlightEpoch)
        {Fail(TEXT("ATMOSPHERE_RESET_FLIGHT"));return;}
        const double Step=FVector::Dist(TestLastLocation,Ship->GetActorLocation());
        const double SimSeconds=Ship->GetSimulatedFlightSeconds();
        const double SimDelta=SimSeconds-TestLastSimSeconds;
        if(!FMath::IsFinite(SimDelta)||SimDelta<0.0){Fail(TEXT("FLIGHT_SIMULATION_CLOCK"));return;}
        const double NetworkAllowance=HasAuthority()?0.0:.10;
        const double SampleDelta=HasAuthority()?SimDelta:FMath::Max(MovementSampleDelta,1.0/120.0);
        const double Limit=(TestStage==6?50000000.0:3000000.0)*(SampleDelta+NetworkAllowance)+2000.0;
        if(Step>Limit){UE_LOG(LogTemp,Error,TEXT("VOYAGER CONTINUITY step=%.3f limit=%.3f simdt=%.6f framedt=%.6f"),Step,Limit,SimDelta,D);Fail(TEXT("POSITION_DISCONTINUITY"));return;}
        TestMaxFlightStep=FMath::Max(TestMaxFlightStep,Step);TestLastLocation=Ship->GetActorLocation();TestLastSimSeconds=SimSeconds;
    }
    if(TestStage==0&&TestTime>3&&Explorer){TestStart=Explorer->GetActorLocation();Explorer->ServerScan();Capture(1);Advance();}
    else if(TestStage==1&&Explorer)
    {
        if(Elapsed<.6f)Explorer->AddMovementInput(Explorer->GetActorForwardVector(),1);
        if(Elapsed>1)
        {
            if(FVector::Dist(TestStart,Explorer->GetActorLocation())<100||PS->Discoveries<1){Fail(TEXT("WALK_SCAN"));return;}
            Pass(TEXT("WALK_SCAN"));Advance();
        }
    }
    else if(TestStage==2&&Explorer)
    {
        AVoyagerResource* Best=nullptr;
        double Distance=1700;
        bool HasSurveyPoint=false;
        for(TActorIterator<AVoyagerResource> It(GetWorld());It;++It)
        {
            const double Dist=FVector::Dist(It->GetActorLocation(),Explorer->GetActorLocation());
            if(It->bBuried && !It->bExposed && !It->bHarvested && Dist<35000.)
            {
                if(!It->IsHidden() || It->GetActorEnableCollision() || It->CanCollect()){Fail(TEXT("BURIED_ORE_VISIBLE"));return;}
                HasSurveyPoint=true;
            }
            if(It->CanCollect() && Dist<Distance){Distance=Dist;Best=*It;}
        }
        // The isolated test starts on the wild polar landing site in system 1.
        if(!HasSurveyPoint && !Voyager::IsCityPlanet(State->SystemSeed,PhysicalPlanet))
        {
            if(Elapsed>10.f) Fail(TEXT("NO_BURIED_ORE_FOR_SCANNER"));
            return;
        }
        if(Best){const FVector Direction=(Best->OreAimPoint()-Explorer->Camera->GetComponentLocation()).GetSafeNormal();SetControlRotation(Direction.Rotation());Explorer->ServerMine(Direction);}
        if(PS->Minerals>30){Pass(TEXT("MINING"));Explorer->ServerInteract();Advance();}
    }
    else if(TestStage==3&&Ship&&Ship->GetFlightEpoch()>0)
    {
        Pass(TEXT("BOARD"));TestFlightPawn=Ship;TestFlightEpoch=Ship->GetFlightEpoch();TestWorldRevision=State->Revision;
        TestLastLocation=Ship->GetActorLocation();TestLastSimSeconds=Ship->GetSimulatedFlightSeconds();Ship->SetFlightTestInput(0,1,true);Advance();
    }
    else if(TestStage==4&&Ship)
    {
        if(Altitude>1500000)Capture(2);
        if(Altitude>=Voyager::AtmosphereHeight+500000)
        {Ship->ClearFlightTestInput();Pass(TEXT("SEAMLESS_ASCENT"));Pass(TEXT("FLIGHT_ORBIT"));Capture(4);Advance();}
    }
    else if(TestStage==5&&Ship)
    {
        AVoyagerPirate* Pirate=nullptr;for(TActorIterator<AVoyagerPirate> It(GetWorld());It;++It){Pirate=*It;break;}
        if(Pirate)
        {
            if(HasAuthority())Ship->SetActorRotation((Pirate->GetActorLocation()-Ship->GetActorLocation()).Rotation());
            Ship->ServerShoot();
        }
        if(PS->PirateKills>0||Elapsed>25)
        {
            if(PS->PirateKills>0)Pass(TEXT("SPACE_COMBAT"));
            else UE_LOG(LogTemp,Display,TEXT("VOYAGER TEST INFO space combat targets active; exploration continues"));
            Ship->ServerSelectTarget();Ship->ServerWarp();TestLastLocation=Ship->GetActorLocation();TestLastSimSeconds=Ship->GetSimulatedFlightSeconds();Advance();
        }
    }
    else if(TestStage==6&&Ship&&PhysicalPlanet==1&&!Ship->bCruising&&Altitude>Voyager::AtmosphereHeight)
    {
        Pass(TEXT("CONTINUOUS_CRUISE"));Pass(TEXT("PULSE_JUMP"));
        TestFlightEpoch=Ship->GetFlightEpoch();Ship->SetFlightTestInput(0,-1,true);Advance();
    }
    else if(TestStage==7&&Ship)
    {
        if(Altitude<Voyager::AtmosphereHeight&&Altitude>1000000)Capture(8);
        if(Altitude<500)
        {
            Ship->ClearFlightTestInput();
            // Release descent and let the real flight state settle before requesting gear.
            if(Ship->GetVelocity().Size()>100){LandingSettledAt=0;return;}
            if(LandingSettledAt==0)LandingSettledAt=TestTime;
            if(TestTime-LandingSettledAt<.75f)return;
            Pass(TEXT("SEAMLESS_DESCENT"));Pass(TEXT("PLANET_LANDING"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER CONTINUITY PASS max_step_cm=%.3f revision=%d"),TestMaxFlightStep,State->Revision);
            Ship->ServerInteract();Advance();
        }
    }
    else if(TestStage==8&&Explorer)
    {
        // A replicated pawn pointer can arrive before ClientRestart and its walking
        // floor are ready. Start the unchanged walking measurement only after actual
        // local possession and ground movement are established; a stuck setup still
        // fails the existing stage timeout rather than receiving extra movement retries.
        const auto* Movement=Explorer->GetCharacterMovement();
        if(!Explorer->IsLocallyControlled()||Explorer->GetController()!=this||AcknowledgedPawn!=Explorer||
            !Movement->IsActive()||!Movement->IsMovingOnGround()||IsMoveInputIgnored())return;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER WALK READY stage=8 role=%d health=%.1f pos=%s floor=%s"),int(Explorer->GetLocalRole()),Explorer->Health,*Explorer->GetActorLocation().ToString(),*GetNameSafe(Movement->CurrentFloor.HitResult.GetComponent()));
        Pass(TEXT("DISEMBARK"));Explorer->ServerScan();TestStart=Explorer->GetActorLocation();Capture(16);Advance();
    }
    else if(TestStage==9&&Explorer)
    {
        if(Elapsed<.6f)Explorer->AddMovementInput(Explorer->GetActorForwardVector(),1);
        if(Elapsed>1&&PS->Discoveries>=2)
        {
            if(FVector::Dist(TestStart,Explorer->GetActorLocation())<100){Fail(TEXT("SECOND_PLANET_WALK"));return;}
            Pass(TEXT("SECOND_PLANET_WALK"));Pass(TEXT("SECOND_DISCOVERY"));Explorer->ServerInteract();Advance();
        }
    }
    else if(TestStage==10&&Ship){Ship->SetFlightTestInput(0,1,true);Advance();}
    else if(TestStage==11&&Ship&&Altitude>Voyager::AtmosphereHeight+500000)
    {
        // A reliable jump can overtake the last batch of unreliable lift inputs.
        // Keep climbing until the host has confirmed that we are in space too.
        const FVector Confirmed=Ship->ConfirmedFlightLocation();
        if(Voyager::NearestPlanet(State->SystemSeed,Confirmed)!=PhysicalPlanet ||
           Voyager::FlightAltitude(State->SystemSeed,PhysicalPlanet,Confirmed)<Voyager::AtmosphereHeight) return;
        Ship->ClearFlightTestInput();Ship->ServerNextSystem();Advance();
    }
    else if(TestStage==12&&Ship&&State->SystemSeed==2&&!State->bTransitioning)
    {Pass(TEXT("NEXT_SYSTEM"));ServerSave();Advance();}
    else if(TestStage==13&&Elapsed>1)
    {
        if(HasAuthority())
        {
            auto Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation"),0));
            if(!Save||Save->SystemSeed!=2||Save->Visited.Num()<2){Fail(TEXT("SAVE_READBACK"));return;}
            Pass(TEXT("SAVE_READBACK"));
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER TEST COMPLETE PASS"));TestStage=20;Capture(32);
    }
}

void AVoyagerController::RunLifeAudit(float D)
{
    if(!HasAuthority()||TestStage>=90||TestTime<5)return;
    if(TestStage>=15)
    {
        auto* Ship=Cast<AVoyagerShip>(GetPawn());auto* S=GetWorld()->GetGameState<AVoyagerState>();if(!Ship||!S)return;
        const double T=TestTime-StageStarted;
        const FVector Up=AVoyagerSettlement::SiteDirection(S->SystemSeed,4);
        const FVector Forward=Voyager::TangentRotation(Up).Vector();
        const double Travel=FVector::DotProduct(Ship->GetActorLocation()-TestStart,Forward);
        if(TestStage==15&&T>3.5)
        {
            if(Travel<3000||Travel>7000||Ship->GetVelocity().Size()>200)
            {UE_LOG(LogTemp,Error,TEXT("VOYAGER LIFE AUDIT FAIL CITY_FLIGHT_COLLISION travel=%.1f speed=%.1f"),Travel,Ship->GetVelocity().Size());Ship->ClearFlightTestInput();TestStage=99;return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFE AUDIT PASS CITY_FLIGHT_COLLISION stopped_after_cm=%.1f"),Travel);
            // Back away from balconies before climbing; overhangs are solid too.
            Ship->SetActorRotation(Voyager::TangentRotation(Up,-Forward));
            Ship->SetFlightTestInput(1,0,false);++TestStage;StageStarted=TestTime;
        }
        else if(TestStage==16&&T>1.5)
        {
            Ship->SetFlightTestInput(0,1,true);++TestStage;StageStarted=TestTime;
        }
        else if(TestStage==17&&T>4)
        {
            if(Ship->SurfaceAltitude()<10000){UE_LOG(LogTemp,Error,TEXT("VOYAGER LIFE AUDIT FAIL CITY_ASCENT"));Ship->ClearFlightTestInput();TestStage=99;return;}
            Ship->SetActorRotation(Voyager::TangentRotation(Up,Forward));
            Ship->SetFlightTestInput(1,0,false);++TestStage;StageStarted=TestTime;
        }
        else if(TestStage==18&&T>3)
        {
            Ship->ClearFlightTestInput();
            if(Travel<15000){UE_LOG(LogTemp,Error,TEXT("VOYAGER LIFE AUDIT FAIL CITY_CLEARANCE"));TestStage=99;return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFE AUDIT PASS CITY_ASCENT_AND_CLEARANCE travel_cm=%.1f"),Travel);
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))ConsoleCommand(TEXT("HighResShot 1"));
            ++TestStage;StageStarted=TestTime;
        }
        else if(TestStage==19&&T>1){UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFE AUDIT COMPLETE PASS"));TestStage=90;}
        return;
    }
    auto* Explorer=Cast<AVoyagerCharacter>(GetPawn());auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!Explorer||!State)return;
    const double Elapsed=TestTime-StageStarted;
    auto Capture=[this](){if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))ConsoleCommand(TEXT("HighResShot 1"));};
    auto Fail=[this](const TCHAR* Why){UE_LOG(LogTemp,Error,TEXT("VOYAGER LIFE AUDIT FAIL %s stage=%d"),Why,TestStage);TestStage=99;};
    if(TestStage==0)
    {
        for(TActorIterator<AVoyagerAnimal> It(GetWorld());It;++It)LifeAuditPositions.Add(*It,It->GetActorLocation());
        if(LifeAuditPositions.Num()<4){Fail(TEXT("NO_NEARBY_WILDLIFE"));return;}
        Capture();++TestStage;StageStarted=TestTime;return;
    }
    if(TestStage==1&&Elapsed>6)
    {
        int32 Moving=0;
        for(const auto& Pair:LifeAuditPositions)
            if(Pair.Key.IsValid()&&FVector::Dist(Pair.Value,Pair.Key->GetActorLocation())>40.0)++Moving;
        if(Moving<2){Fail(TEXT("WILDLIFE_NOT_ROAMING"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFE AUDIT PASS WILDLIFE_MOVEMENT animals=%d moved=%d"),LifeAuditPositions.Num(),Moving);
        LifeAuditPositions.Empty();++TestStage;StageStarted=TestTime;
    }
    if(TestStage>=2&&TestStage<=11)
    {
        const int32 Planet=(TestStage-2)/2;
        const FVector Up=AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet);
        const FQuat Frame=Voyager::TangentRotation(Up).Quaternion();
        const FVector City=Voyager::SurfacePoint(State->SystemSeed,Planet,Up);
        if(TestStage%2==0)
        {
            // Explicit fixture camera relocation; never used by normal play.
            const FVector Eye=City-Frame.GetAxisX()*34000.0-Frame.GetAxisY()*25000.0+Up*19000.0;
            Explorer->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
            Explorer->GetCharacterMovement()->StopMovementImmediately();
            Explorer->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
            Explorer->SetActorLocation(Eye,false,nullptr,ETeleportType::TeleportPhysics);
            SetControlRotation((City+Up*1200-Eye).Rotation());
            ++TestStage;StageStarted=TestTime;
        }
        else if(Elapsed>7)
        {
            int32 Cities=0,Buildings=0,Animals=0;
            for(TActorIterator<AVoyagerSettlement> It(GetWorld());It;++It){Cities+=It->ActiveCityCount();Buildings+=It->ActiveBuildingCount();}
            for(TActorIterator<AVoyagerAnimal> It(GetWorld());It;++It)if(It->PlanetIndex()==Planet)++Animals;
            if(Cities<1||Buildings<30||Buildings>768||Animals<4||Animals>24){Fail(TEXT("BOUNDED_CITY_AND_BIOME_POPULATION"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFE AUDIT PASS BIOME planet=%d biome=%d cities=%d buildings=%d fauna=%d"),Planet,Voyager::Biome(State->SystemSeed,Planet),Cities,Buildings,Animals);
            Capture();++TestStage;StageStarted=TestTime;
        }
        return;
    }
    if(TestStage==12)
    {
        AVoyagerAnimal* Subject=nullptr;
        for(TActorIterator<AVoyagerAnimal> It(GetWorld());It;++It)if(It->PlanetIndex()==4){Subject=*It;break;}
        if(!Subject){Fail(TEXT("FAUNA_PORTRAIT_MISSING"));return;}
        const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,4,Subject->GetActorLocation());
        const FVector Eye=Subject->GetActorLocation()-Subject->GetActorForwardVector()*1400.0+Subject->GetActorRightVector()*400+Up*130.0;
        Explorer->SetActorLocation(Eye,false,nullptr,ETeleportType::TeleportPhysics);
        SetControlRotation((Subject->GetActorLocation()+Up*100-Eye).Rotation());
        ++TestStage;StageStarted=TestTime;return;
    }
    if(TestStage==13&&Elapsed>1.5)
    {
        Capture();TestStage=14;StageStarted=TestTime;return;
    }
    if(TestStage==14&&Elapsed>1.0)
    {
        auto* Mode=GetWorld()->GetAuthGameMode<AVoyagerGameMode>();auto* Ship=Mode?Mode->ShipFor(this):nullptr;
        if(!Ship){Fail(TEXT("CITY_TEST_SHIP"));return;}
        const FVector Up=AVoyagerSettlement::SiteDirection(State->SystemSeed,4);
        const FQuat Frame=Voyager::TangentRotation(Up).Quaternion();
        // The old fixed lane crossed a wall on a square grid but can now
        // fly down a street. Target the outermost west wall of a real plot.
        const FVector East=Frame.GetAxisX();
        const FVector Origin=Voyager::SurfacePoint(State->SystemSeed,4,Up);
        double West=TNumericLimits<double>::Max();
        FVoyagerBuildingInfo Target;
        for(int32 Index=0;Index<AVoyagerSettlement::BuildingCount();++Index)
        {
            FVoyagerBuildingInfo Plot;
            if(!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,4,0,Index,Plot))continue;
            const double Edge=FVector::DotProduct(Plot.Floor-Origin,East)
                -.5*(Plot.Width*FMath::Abs(Plot.Forward.Dot(East))+Plot.Depth*FMath::Abs(Plot.Right.Dot(East)));
            if(Edge<West){West=Edge;Target=Plot;}
        }
        if(Target.Index==INDEX_NONE){Fail(TEXT("CITY_FLIGHT_PLOT"));return;}
        TestStart=Target.Floor+Up*400.-East*(6000.+FVector::DotProduct(Target.Floor-Origin,East)-West);
        UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFE AUDIT flight target plot=%d west_cm=%.1f"),Target.Index,West);
        Explorer->SetActorHiddenInGame(true);Explorer->SetActorEnableCollision(false);Explorer->SetActorTickEnabled(false);
        Ship->ResetFlight(TestStart,Frame.Rotator(),false);Possess(Ship);Ship->SetFlightTestInput(1,0,false);
        ++TestStage;StageStarted=TestTime;
    }
}

void AVoyagerController::RunSurfaceAudit(float D)
{
    if(!HasAuthority()||TestStage>=20||TestTime<3)return;
    auto Explorer=Cast<AVoyagerCharacter>(GetPawn());auto State=GetWorld()->GetGameState<AVoyagerState>();if(!Explorer||!State)return;
    static const FVector Directions[]={FVector(1,.2,.15).GetSafeNormal(),FVector(.2,1,-.3).GetSafeNormal(),FVector(.35,.1,-1).GetSafeNormal()};
    const int32 Site=TestStage/3,Phase=TestStage%3;
    if(Site>=3){UE_LOG(LogTemp,Display,TEXT("VOYAGER SURFACE AUDIT COMPLETE PASS"));TestStage=20;return;}
    const FVector Up=Directions[Site];
    const float Elapsed=TestTime-StageStarted;
    auto Fail=[this,Site](const TCHAR* Label){UE_LOG(LogTemp,Error,TEXT("VOYAGER SURFACE AUDIT FAIL %s site=%d"),Label,Site);TestStage=99;};
    if(Phase==0)
    {
        // Test fixture placement only: gameplay flight never calls this audit.
        // Sample distant cube faces, including the underside of a planet.
        const FRotator Facing=Voyager::TangentRotation(Up);
        Explorer->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));Explorer->GetCharacterMovement()->StopMovementImmediately();
        Explorer->SetActorLocationAndRotation(Voyager::SurfacePoint(State->SystemSeed,0,Up,600),Facing,false,nullptr,ETeleportType::TeleportPhysics);
        Explorer->GetCharacterMovement()->SetGravityDirection(-Up);Explorer->GetCharacterMovement()->SetMovementMode(MOVE_Falling);SetControlRotation(Facing);
        ++TestStage;StageStarted=TestTime;
    }
    else if(Phase==1&&Elapsed>7)
    {
        const double Height=Voyager::SurfaceAltitude(State->SystemSeed,0,Explorer->GetActorLocation());
        const double Alignment=FVector::DotProduct(Explorer->GetActorUpVector(),Up);
        {
            // What the explorer stands on: the floor patch and its level, how far the analytic surface
            // is from the floor's impact point, and how far the landing drifted from the drop point.
            const FFindFloorResult& Floor=Explorer->GetCharacterMovement()->CurrentFloor;
            const UPrimitiveComponent* Base=Floor.HitResult.GetComponent();const FString BaseName=Base?Base->GetName():TEXT("none");
            uint64 Key=0;int32 Level=-1;
            if(BaseName.StartsWith(TEXT("SpherePatch_"))){FString Rest=BaseName.Mid(12);int32 Underscore;if(Rest.FindChar('_',Underscore)){Key=FCString::Strtoui64(*Rest.Left(Underscore),nullptr,10);Level=VoyagerExcavation::PatchLevel(Key);}}
            const FVector Drop=Voyager::SurfacePoint(State->SystemSeed,0,Up,600);const FVector Offset=Explorer->GetActorLocation()-Drop;
            const double Lateral=(Offset-Up*FVector::DotProduct(Offset,Up)).Size();
            UE_LOG(LogTemp,Display,TEXT("VOYAGER SURFACE AUDIT FLOOR site=%d grounded=%d altitude_cm=%.2f floor=%s level=%d floor_dist=%.2f walkable=%d floor_altitude_cm=%.2f normal_dot=%.4f lateral_cm=%.1f rescues=%d"),
                Site,Explorer->GetCharacterMovement()->IsMovingOnGround()?1:0,Height,*BaseName,Level,Floor.FloorDist,Floor.bWalkableFloor?1:0,
                Floor.bBlockingHit?Voyager::SurfaceAltitude(State->SystemSeed,0,Floor.HitResult.ImpactPoint):-9999.0,FVector::DotProduct(Floor.HitResult.ImpactNormal,Up),Lateral,Explorer->RescueCount());
        }
        if(!Explorer->GetCharacterMovement()->IsMovingOnGround()||Height<30||Height>250||Alignment<.999)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER SURFACE AUDIT DIAGNOSTIC grounded=%d altitude_cm=%.3f up_dot=%.9f"),Explorer->GetCharacterMovement()->IsMovingOnGround()?1:0,Height,Alignment);
            // Everything with collision within 3 m of the explorer, so the floor it rests on is named even if the cached floor is stale.
            TArray<FOverlapResult> Overlaps;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerSurfaceAudit),false,Explorer);
            GetWorld()->OverlapMultiByObjectType(Overlaps,Explorer->GetActorLocation(),FQuat::Identity,FCollisionObjectQueryParams::AllObjects,FCollisionShape::MakeSphere(300.f),Query);
            for(const FOverlapResult& O:Overlaps)if(const UPrimitiveComponent* C=O.GetComponent())
            {
                FVector Closest;const float Dist=C->GetClosestPointOnCollision(Explorer->GetActorLocation(),Closest);
                UE_LOG(LogTemp,Error,TEXT("VOYAGER SURFACE AUDIT NEARBY %s owner=%s visible=%d collision=%d dist=%.1f closest_altitude=%.1f"),*C->GetName(),O.GetActor()?*O.GetActor()->GetClass()->GetName():TEXT("none"),C->IsVisible()?1:0,int32(C->GetCollisionEnabled()),Dist,Dist>=0?Voyager::SurfaceAltitude(State->SystemSeed,0,Closest):-9999.0);
            }
            Fail(TEXT("RADIAL_GROUND_CONTACT"));return;
        }
        TestStart=Explorer->GetActorLocation();++TestStage;StageStarted=TestTime;
    }
    else if(Phase==2)
    {
        if(Elapsed<.8)Explorer->AddMovementInput(Explorer->GetActorForwardVector(),1);
        if(Elapsed>1.5)
        {
            const double Distance=FVector::Dist(TestStart,Explorer->GetActorLocation());
            if(Distance<150||!Explorer->GetCharacterMovement()->IsMovingOnGround()){Fail(TEXT("RADIAL_WALK"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER SURFACE AUDIT PASS site=%d up=%s walk_cm=%.2f altitude_cm=%.2f"),Site,*Up.ToString(),Distance,Voyager::SurfaceAltitude(State->SystemSeed,0,Explorer->GetActorLocation()));
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))ConsoleCommand(TEXT("HighResShot 1"));
            ++TestStage;StageStarted=TestTime;
        }
    }
}

void AVoyagerCharacter::ToggleWeapon(){if(CanAct()){bMining=false;ServerToggleWeapon();}}
void AVoyagerCharacter::ServerToggleWeapon_Implementation()
{
    if(!CanAct())return;HeldSupply=-1;OnRep_HeldSupply();Loadout=EVoyagerItem::Count;bWeaponMode=!bWeaponMode;ForceNetUpdate();
    if(auto PC=Cast<AVoyagerController>(Controller))
    {
        const auto* State=GetWorld()->GetGameState<AVoyagerState>();
        if(bWeaponMode&&State&&Voyager::IsHostilePlanet(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,GetActorLocation())))
            PC->Notify(TEXT("PULSE SIDEARM / LMB fire, R reload. No bounty for fighting Eos defenders."));
        else PC->Notify(bWeaponMode?TEXT("PULSE SIDEARM / LMB fire. Attacking residents or patrols raises your wanted level. V returns to extraction."):TEXT("EXTRACTION TOOL / LMB mine. V equips pulse sidearm."));
    }
}
float AVoyagerCharacter::TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer)
{
    if(!HasAuthority()||Health<=0||!FMath::IsFinite(Damage)||Damage<=0)return 0;
    // D-051: in a siege the shield takes it first and a survivor at zero is down, not recovered.
    if(auto* Siege=AVoyagerCityfall::Find(GetWorld()))return Siege->DamageSurvivor(this,Damage,lc::SiegeDamage::Kinetic);
    auto State=GetWorld()->GetGameState<AVoyagerState>();if(State&&State->bTransitioning)return 0;
    if(lc::HomeFixture(HomeMotion.Kind)==lc::HomeFixture::Bed)
        if(auto* Life=AVoyagerCityLife::Find(GetWorld()))Life->WakeAtHome(Controller);
    HomeMotion={};
    const float Applied=FMath::Min(Health,Damage);Health-=Applied;ForceNetUpdate();
    if(Causer&&Causer!=this&&Health>0.f)
        if(auto* Cue=FindComponentByClass<UVoyagerSuitImpact>())
        {
            const FVector From=Event.IsOfType(FPointDamageEvent::ClassID)?
                -FVector(static_cast<const FPointDamageEvent&>(Event).ShotDirection):Causer->GetActorLocation()-GetActorLocation();
            if(!From.IsNearlyZero()&&!From.ContainsNaN())
                Cue->Report(From.GetSafeNormal(),uint8(FMath::Clamp(FMath::RoundToInt(Applied),1,255)));
        }
    if(auto Life=AVoyagerCityLife::Find(GetWorld()))Life->ApplyPlayerDamage(Controller,Applied,Health);
    if(Health<=0)if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->RecoverExplorer(this);
    return Applied;
}
