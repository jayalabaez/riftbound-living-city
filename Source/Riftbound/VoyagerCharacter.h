#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "VoyagerCityLife.h"
#include "VoyagerHomeMotion.h"
#include "VoyagerItems.h"
#include "VoyagerExplorerView.h"
#include "VoyagerCharacter.generated.h"
class UCameraComponent;
class UAudioComponent;
class AVoyagerCitizen;
class AVoyagerAnimal;
class UProceduralMeshComponent;
class UStaticMeshComponent;
class UVoyagerMovementComponent;
UCLASS()
class RIFTBOUND_API AVoyagerCharacter : public ACharacter
{
    GENERATED_BODY()
public:
    AVoyagerCharacter(const FObjectInitializer& ObjectInitializer);
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void FaceRotation(FRotator NewControlRotation,float DeltaTime=0.f) override;
    virtual FVector GetPawnViewLocation() const override;
    virtual FRotator GetBaseAimRotation() const override;
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual float TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer) override;
    UPROPERTY(Replicated) bool bWeaponMode=false;
    // D-048 A1 S6.
    /** Where a bolt leaves from: the eye, or just short of a wall within 70 cm of it. */
    static FVector BoltLaunchOrigin(UWorld* World,const FVector& Eye,const FVector& Dir,AActor* Ignore);
    int32 RescueCount() const{return Rescues;}
    UPROPERTY() TObjectPtr<class USpotLightComponent> Headlamp;
    /** Audit only: keeps the headlamp off while a rendered capture measures the skylight alone. */
    bool bHeadlampSuppressed=false;
    float EmbeddedSince=-1.f;
    int32 Rescues=0;
    // S7: the tool bores. Work accumulates per pulse at one target and commits a tunnel capsule.
    UPROPERTY(Replicated) uint16 DigProgressPermille=0;
    FVector DigTarget=FVector::ZeroVector;
    float DigWork=0,LastDigTime=-1.f,LastDigNotice=-1.f;
    int32 DigCuts=0;
    int32 DigCutCount() const{return DigCuts;}
    /** Marches the authoritative field from the eye and returns the first solid point within reach. */
    bool FindDigFace(const FVector& Direction,double ReachCm,FVector& OutFace) const;
    void ToggleWeapon();
    void EquipWeapon(EVoyagerItem Weapon);
    EVoyagerItem EquippedWeapon() const { return bWeaponMode?Loadout:EVoyagerItem::Count; }
    void EquipCarbine() { EquipWeapon(EVoyagerItem::Carbine); }
    bool IsCarbineEquipped() const { return EquippedWeapon()==EVoyagerItem::Carbine; }
    UFUNCTION(Server,Reliable) void ServerToggleWeapon();
    UPROPERTY(ReplicatedUsing=OnRep_HeldSupply) int32 HeldSupply=-1;
    UFUNCTION(Server,Reliable) void ServerCycleSupply();
    UFUNCTION(Server,Reliable) void ServerUseHeldSupply(int32 ExpectedItem);
    UFUNCTION() void OnRep_HeldSupply();
    void RefreshHeldSupply();
    UFUNCTION(Server,Reliable) void ServerSelectQuickSlot(int32 Slot);
    UFUNCTION(Server,Reliable) void ServerLiftFloor(int32 Step);
    int32 QuickSlot() const;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
    UPROPERTY(Replicated) float Health=100;
    float ScanPulse=0;
    float MiningFeedback=0;
    float FireKick=0.f;
    uint8 ImpactMark=0;
    bool IsBodycamEnabled() const { return bBodycam; }
    void ToggleBodycam();
    void ToggleThirdPerson();
    bool ThirdPersonEnabled() const {return bThirdPerson;}
    bool ExternalViewActive() const {return bExternalView;}
    float WeaponReloadProgress() const;
    void BeginWeaponReload(float Duration);
    UFUNCTION(Server,Reliable) void ServerEnterDeck();
    UFUNCTION(Server,Reliable) void ServerInteract();
    UFUNCTION(Server,Reliable) void ServerTalk(int32 Topic);
    UFUNCTION(Server,Reliable) void ServerEndTalk();
    AVoyagerCitizen* FocusedCitizen() const;
    void PlayHomeAction(uint8 Kind,uint8 Place,int32 Site,int32 Building,int32 Apartment);
    virtual void CalcCamera(float DeltaTime,FMinimalViewInfo& OutResult) override;
    bool InHomeAction() const { return HomeMotion.Active(); }
    uint8 ActiveHomeFixture() const { return HomeMotion.Kind; }
    bool HomeAnimationPlaying() const { return HomeVisual.Sequence!=nullptr; }
    FString HomeUsePrompt(bool Execute=false) const;
    AVoyagerAnimal* FocusedAnimal() const;
    UFUNCTION(Server,Reliable) void ServerScan();
    UFUNCTION(Server,Reliable) void ServerMine(FVector_NetQuantizeNormal Direction);
    /** D-051: steps through the siege weapons a survivor owns. */
    UFUNCTION(Server,Reliable) void ServerSiegeSelect(int8 Step);
    void NextSiegeWeapon();
    void PreviousSiegeWeapon();
    /** Explosive blaster bolt from the armed sidearm; costs energy cells. */
    UFUNCTION(Server,Reliable) void ServerBlast(FVector_NetQuantizeNormal Direction);
    UVoyagerMovementComponent* GetVoyagerMovement() const;
    float BlasterReadyIn() const;
    /** Remote players see the jetpack exhaust; the owner reads the fuel gauge. */
    UPROPERTY(Replicated) bool bJetpackFlame=false;
    UFUNCTION(Server,Reliable) void ServerSprint(bool bValue);
    UFUNCTION(NetMulticast,Unreliable) void MiningBeam(FVector End,bool Success,uint8 Mark);
private:
    UPROPERTY(Replicated) EVoyagerItem Loadout=EVoyagerItem::Count;
    UPROPERTY(Replicated) FVoyagerHomeMotion HomeMotion;
    UPROPERTY() FVoyagerHomeVisual HomeVisual;
    UPROPERTY() FVoyagerExplorerView ExplorerView;
    UPROPERTY(Replicated) float ReloadEndTime=0.f;
    bool bThirdPerson=false;
    bool bExternalView=false;
    FVector ExternalEye=FVector::ZeroVector;
    FRotator ExternalFacing=FRotator::ZeroRotator;
    FVector HomeOrigin=FVector::ZeroVector;
    void UpdateHomeAction();
    UPROPERTY() TObjectPtr<USceneComponent> Tool;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> SupplyVisual;
    float NextBlast=0,LastServerBlast=-10;
    void JumpPressed();
    void JumpReleased();
    void FireBlaster();
    void CycleSupply();
    TWeakObjectPtr<AVoyagerCitizen> TalkPartner;
    bool bMining=false;
    bool bSprinting=false;
    bool bBodycam=true;
    float CameraStride=0.f;
    float NextShot=0,LastServerShot=-10,LastShotCadence=0,LastScan=-10,LastTalk=-10;
    float LastEquipmentChange=-1.f;
    void Forward(float Value);
    void Right(float Value);
    void Turn(float Value);
    void Look(float Value);
    void StartMine();
    void StopMine();
    void Interact();
    void Scan();
    void Sprint();
    void StopSprint();
    bool CanAct() const;
};

UCLASS()
class RIFTBOUND_API AVoyagerController : public APlayerController
{
    GENERATED_BODY()
public:
    AVoyagerController();
    UPROPERTY(VisibleAnywhere) TObjectPtr<class UVoyagerRush> Rush;
    void ReloadOrRace();
    /** D-048 A1 S7: may a charge attach to this terrain hit? Reason carries the notice when not. */
    static bool ChargeTerrainPlacement(UWorld* World,const FHitResult& Hit,AController* Placer,FString& Reason);
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void UpdateRotation(float DeltaTime) override;
    virtual void SetupInputComponent() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(Replicated) int32 Magazine=24;
    UPROPERTY(Replicated) float ReloadRemaining=0.f;
    void RecallShip();
    void HangarTravel();
    void RoofSwitch();
    double LastFleetAction=-10;
    UFUNCTION(Server,Reliable) void ServerFleet(uint8 Action);
    UFUNCTION(Server,Reliable) void ServerReload();
    UFUNCTION(Server,Reliable) void ServerSurrender();
    void ToggleMenu();
    void CycleGraphics();
    void ApplyGraphics(int32 Level,bool bSave);
    FString GraphicsLabel() const;
    int32 GraphicsLevel=2;
    bool bMenuVisible=false;
    bool bCityPhoneVisible=false;
    bool bBackpackVisible=false;
    bool bNavigationOpen=false;
    float MapYaw=35.f,MapPitch=35.f,MapZoom=1.f;
    int32 MapTarget=0;
    void ToggleNavigation();
    void WormholeNavigation();
    void ReturnWormholeNavigation();
    void CloseNavigation();
    void MapUp();void MapDown();void MapZoomIn();void MapZoomOut();
    void MapNextTarget();void MapPreviousTarget();void MapTravel();void MapHome();
    UFUNCTION(Server,Reliable) void ServerMapTravel(int32 Planet,bool Home);
    int32 CityPhonePage=0;
    int32 DirectoryCity=0, DirectoryWaypoint=INDEX_NONE;
    int32 CityGuideTarget=1;
    UPROPERTY() FVoyagerCityLifeView CityLifeView;
    UPROPERTY(Replicated) TArray<FVoyagerHollowResident> HollowResidents;
    UFUNCTION(Client,Reliable) void ClientOpenHollowDesk(int32 Page);
    void ToggleCityPhone();
    void ToggleBackpack();
    void SelectQuickSlot(int32 Slot);
    void CycleQuickSlot(int32 Step);
    UFUNCTION(Server,Reliable) void ServerSurvivalAction(uint8 Action);
    void CityPhonePreviousPage();
    void CityPhoneNextPage();
    void CityPhoneAction(int32 Number);
    void CycleCityGuide();
    UFUNCTION(Client,Reliable) void ClientReceiveCityLife(const FVoyagerCityLifeView& View);
    UFUNCTION(Server,Reliable) void ServerCityAction(uint8 Action,int32 Argument);
    FString Notice;
    float NoticeTime=0;
    UFUNCTION(Client,Reliable) void Notify(const FString& Message);
    UFUNCTION(Client,Reliable) void ShowConversation(AVoyagerCitizen* Citizen,const FString& Speech,int32 Topic);
    TWeakObjectPtr<AVoyagerCitizen> ConversationTarget;
    FString ConversationSpeech;
    float ConversationTime=0;
    TSharedPtr<class FVoyagerVoice> DialogueVoice;
    void BeginSpeech();
    void EndSpeech();
    void ToggleVoices();
    void BeginQuestion();
    void SubmitQuestion(const FString& Question);
    bool IsAskingQuestion() const { return QuestionOverlay.IsValid(); }
    UFUNCTION(Server,Reliable) void ServerSave();
    UFUNCTION(Server,Reliable) void ServerUpgrade();
private:
    TSharedPtr<class SWidget> MenuWidget;
    TSharedPtr<class SEditableTextBox> AddressBox;
    void ShowMenu();
    void HideMenu();
    void SaveInput();
    void UpgradeInput();
    TSharedPtr<class SWidget> QuestionOverlay;
    void EndQuestion();
    void TalkGreeting();
    void TalkLife();
    void TalkDirections();
    void CloseConversation();
    void CityPhoneFour();
    void CityPhoneFive();
    void CityPhoneSix();
    void CityPhoneSeven();
    void CityPhoneEight();
    void SelectCarbine();
    void SelectShotgun();
    void SelectSniper();
    void SelectPistol();
    void CloseCityPhone();
    TWeakObjectPtr<APawn> CityPhonePawn;
    TWeakObjectPtr<APawn> NavigationPawn;
    float LastSurvivalAction=-10.f;
    float TestTime=0;
    float StageStarted=0;
    float LandingSettledAt=0;
    int32 TestStage=0;
    float LastProbe=0;
    FVector TestStart=FVector::ZeroVector;
    FVector TestLastLocation=FVector::ZeroVector;
    TWeakObjectPtr<APawn> TestFlightPawn;
    int32 TestFlightEpoch=0,TestWorldRevision=0,TestCaptures=0;
    double TestMaxFlightStep=0;
    double TestLastSimSeconds=0;
    double PerformanceWindowStart=0,PreviousFrameTime=0,WorstFrameMs=0;
    uint32 PerformanceFrames=0;
    float PreviousProbeDelta=0;
    void RunProbe(float DeltaSeconds);
    void RunSurfaceAudit(float DeltaSeconds);
    void RunLifeAudit(float DeltaSeconds);
    void RunCityAudit(float DeltaSeconds);
    void RunCityNetworkAudit(float DeltaSeconds);
    TMap<TWeakObjectPtr<AActor>,FVector> LifeAuditPositions;
    TWeakObjectPtr<AVoyagerCitizen> CityAuditCitizen;
    int32 CityAuditStep=0;
    bool bCityAuditSawIndoor=false;
};
