#pragma once
#include "CoreMinimal.h"
#include "VoyagerFlightDeck.h"
#include "VoyagerShipVisuals.h"
#include "GameFramework/Pawn.h"
#include "VoyagerShip.generated.h"

class UVoyagerMissileRack;
class UCameraComponent;
class USpringArmComponent;
class USphereComponent;
class UStaticMeshComponent;

// Inputs are retained until acknowledged. Re-sending recent moves recovers dropped
// unreliable packets; sequence numbers prevent the server applying a move twice.
USTRUCT()
struct FVoyagerFlightMove
{
    GENERATED_BODY()
    UPROPERTY() uint32 Sequence=0;
    UPROPERTY() int32 Epoch=0;
    UPROPERTY() float Seconds=0;
    UPROPERTY() float Throttle=0;
    UPROPERTY() float Strafe=0;
    UPROPERTY() float Lift=0;
    UPROPERTY() float Yaw=0;
    UPROPERTY() float Pitch=0;
    UPROPERTY() bool bBoost=false;
    UPROPERTY() bool bPaused=false;
    UPROPERTY() bool bCruiseObserved=false;
    UPROPERTY() uint8 Maneuver=0;
    UPROPERTY() bool bCombatGear=false;
};

// Only the request byte is accepted from a pilot. The authority supplies the
// trajectory basis and clock alongside each acknowledged flight snapshot.
USTRUCT()
struct FVoyagerManeuver
{
    GENERATED_BODY()
    UPROPERTY() FQuat Basis=FQuat::Identity;
    UPROPERTY() float Elapsed=0;
    UPROPERTY() float ReadyIn=0;
    UPROPERTY() uint8 Kind=0;
};

USTRUCT()
struct FVoyagerFlightState
{
    GENERATED_BODY()
    UPROPERTY() FVector Location=FVector::ZeroVector;
    UPROPERTY() FVector Velocity=FVector::ZeroVector;
    UPROPERTY() FRotator Rotation=FRotator::ZeroRotator;
    UPROPERTY() float Speed=0;
    UPROPERTY() uint32 Acknowledged=0;
    UPROPERTY() int32 Epoch=0;
    UPROPERTY() bool bLanded=true;
    UPROPERTY() bool bCruising=false;
    UPROPERTY() int32 CruiseLeg=0;
    UPROPERTY() TArray<FVector> CruiseWaypoints;
    UPROPERTY() FVoyagerManeuver Maneuver;
};

USTRUCT()
struct FVoyagerPiratePose
{
    GENERATED_BODY()
    UPROPERTY() FVector Location=FVector::ZeroVector;
    UPROPERTY() FRotator Rotation=FRotator::ZeroRotator;
};

UCLASS()
class RIFTBOUND_API AVoyagerShip : public APawn
{
    GENERATED_BODY()
public:
    AVoyagerShip();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void CalcCamera(float DeltaSeconds,FMinimalViewInfo& Out) override;
    virtual void UnPossessed() override;
    void ToggleView();
    void ToggleDeck();
    void FreeLook();
    void CentreView();
    // Set once before spawning. Clients receive this in the initial bunch.
    UPROPERTY(Replicated) uint8 Model=0;
    static constexpr int32 ModelCount=4;
    bool LongShip()const{return Model==1;}
    bool IsInterceptor()const{return Model==3;}
    void RollLeft();
    void RollRight();
    void LoopUp();
    uint8 ManeuverKind()const{return Maneuver.Kind;}
    float ManeuverReadyIn()const{return Maneuver.ReadyIn;}
    double HullShift()const{return LongShip()?-320.:0.;}
    double HalfLength()const{return 840.-HullShift();}
    double Reach()const{return VoyagerDeck::BoardRange-HullShift()*.25;}
    double BoardingDistance(const FVector& Point)const;
    FString ShipName()const;
    UFUNCTION(Server,Reliable) void ServerCabinService(uint8 Service);
    bool Inside()const{return Deck.Mode!=VoyagerDeck::EMode::Chase;}
    bool InFreeLook()const{return Deck.bFreeLook;}
    bool WalkingDeck()const{return Deck.Mode==VoyagerDeck::EMode::Walk;}
    FString InteriorPrompt()const;
    UFUNCTION(Client,Reliable) void ClientEnterDeck();
    UFUNCTION(Server,Reliable) void ServerPilotView(uint8 Mode);
    bool OnCrewDeck()const{return LongShip()&&bCrewDeck;}
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual float TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer) override;
    virtual FVector GetVelocity() const override { return FlightVelocity; }
    UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
    UPROPERTY(Replicated) float Hull=100;
    UPROPERTY(Replicated) float Shield=100;
    UPROPERTY(Replicated) float Speed=0;
    UPROPERTY(Replicated) bool bLanded=true;
    UPROPERTY(Replicated) bool bCruising=false;
    UPROPERTY(Replicated) int32 TargetPlanet=0;
    float HitFeedback=0;
    float DamageFeedback=0;
    void SetParked(bool bParked);
    void ResetFlight(FVector Location,FRotator Rotation,bool bParked);
    double SurfaceAltitude() const;
    int32 NearestPlanetIndex() const;
    float AtmosphericDensity() const;
    void StartCruise(int32 Planet);
    void CancelCruise();
    bool WormholeCourse(int32 System)const;
    bool ReturnCourse(int32 System)const;
    bool EnteringMouth(int32 System)const;
    int32 GetFlightEpoch() const { return FlightEpoch; }
    // Cumulative accepted simulation time; authority does not replay moves.
    double GetSimulatedFlightSeconds() const { return SimulatedFlightSeconds; }
    void SetFlightTestInput(float Throttle,float Lift,bool bBoost);
    void ClearFlightTestInput();
    /** Automation needs the last server location, before client prediction. */
    FVector ConfirmedFlightLocation() const { return HasAuthority() ? GetActorLocation() : FlightState.Location; }
    UFUNCTION(Server,Unreliable) void ServerFlightInputs(const TArray<FVoyagerFlightMove>& Moves);
    UFUNCTION(Server,Reliable) void ServerInteract();
    UFUNCTION(Server,Reliable) void ServerSelectTarget();
    UFUNCTION(Server,Reliable) void ServerWarp();
    UFUNCTION(Server,Reliable) void ServerHollow();
    bool HollowCourse()const;
    bool HollowDocking()const;
    UFUNCTION(Server,Reliable) void ServerNextSystem();
    UFUNCTION(Server,Reliable) void ServerSurveyAnomaly(bool bReturn=false);
    UFUNCTION(Server,Unreliable) void ServerShoot();
    /** Heavy explosive blaster bolt; ship must be airborne. */
    UFUNCTION(Server,Reliable) void ServerBlast();
    float BlasterReadyIn() const;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UVoyagerMissileRack> Missiles;
    bool InDogfight() const;
    friend class UVoyagerMissileRack;
    UFUNCTION(NetMulticast,Unreliable) void LaserEffect(FVector End,bool bHit);
    UFUNCTION(NetMulticast,Unreliable) void DamageEffect(bool bDestroyed);
    UFUNCTION(Client,Unreliable) void ConfirmHit();
private:
    UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> Collision;
    friend struct FVoyagerDeckAudit;
    friend struct FHangarAudit;
    friend struct FVoyagerDogfightAudit;
    VoyagerDeck::FDeck Deck;
    bool bPilotSight=false;
    double LastCabinService=-12;
    bool bCrewDeck=false;
    double LastRoofRequest=-5;
    FVector WeaponSight()const;
    void SetView(VoyagerDeck::EMode Mode,bool Entry=false);
    bool UseConsole();
    UPROPERTY() TObjectPtr<USceneComponent> VisualRoot;
    UPROPERTY() TObjectPtr<USpringArmComponent> SpringArm;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Engines;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> LaserBeams;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Impact;
    UPROPERTY(ReplicatedUsing=OnRep_FlightState) FVoyagerFlightState FlightState;
    UFUNCTION() void OnRep_FlightState();
    TArray<FVoyagerFlightMove> PendingMoves;
    FVoyagerManeuver Maneuver;
    uint8 RequestedManeuver=0;
    void RequestManeuver(uint8 Kind);
    TArray<FVector> CruiseWaypoints;
    int32 CruiseLeg=0;
    FVector FlightVelocity=FVector::ZeroVector;
    float ThrottleInput=0,StrafeInput=0,LiftInput=0,MouseYaw=0,MousePitch=0;
    float InputSendTime=0,StateSendTime=0,NextShot=0,LastServerShot=-10,LastDamage=-10;
    float EffectsRemaining=0,Age=0,VisualBank=0;
    float SimulationAccumulator=0,PendingYaw=0,PendingPitch=0,NetDiagnosticTime=0;
    double LastInputPacketTime=0;
    double SimulatedFlightSeconds=0;
    float SimulationCredit=.2f;
    uint32 LocalSequence=0,LastProcessedSequence=0;
    int32 FlightEpoch=0;
    bool bBoostInput=false,bFiring=false,bRecovering=false;
    bool bTestInput=false,bTestBoost=false;
    float TestThrottle=0,TestLift=0;
    void BuildVisuals();
    void SimulateMove(const FVoyagerFlightMove& Move,bool bPermitTravel);
    void SimulateCruise(float DeltaSeconds,bool bAuthorityEffects);
    void SimulateDocking(float D,bool bAuthorityEffects);
    void PlotHollow();
    void PublishFlightState();
    bool CanAct() const;
    void Forward(float Value);
    void Right(float Value);
    void Lift(float Value);
    void Turn(float Value);
    void Look(float Value);
    void Boost();
    void StopBoost();
    void StartFire();
    void StopFire();
    void FireBlaster();
    float NextBlast=0,LastServerBlast=-10;
    void Interact();
    void SelectTarget();
    void Warp();
    void NextSystem();
};

UCLASS()
class RIFTBOUND_API AVoyagerPirate : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerPirate();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual float TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer) override;
    UPROPERTY(Replicated) float Hull=60;
    virtual FVector GetVelocity() const override { return PursuitVelocity; }
    bool IsPainting(const AVoyagerShip* Ship)const{return Ship&&AttackTarget.Get()==Ship;}
    void AssignLane(int32 Slot,const FQuat& EncounterFrame);
    int32 Lane()const{return WingSlot;}
    UFUNCTION(NetMulticast,Unreliable) void BeamEffect(FVector End,bool bWarning);
    UFUNCTION(NetMulticast,Reliable) void DeathEffect();
private:
    UPROPERTY() TObjectPtr<USphereComponent> Collision;
    VoyagerShipVisuals::FAssembly ShipVisuals;
    UPROPERTY() TObjectPtr<USceneComponent> VisualRoot;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Beam;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Engine;
    UPROPERTY(Replicated) TObjectPtr<AVoyagerShip> AttackTarget;
    UPROPERTY(ReplicatedUsing=OnRep_Pose) FVoyagerPiratePose Pose;
    UFUNCTION() void OnRep_Pose();
    int32 WingSlot=0;
    float Age=0,FireTime=2.6f,WarningTime=0,EffectRemaining=0,LostTime=0;
    FVector AimPoint=FVector::ZeroVector,PursuitVelocity=FVector::ZeroVector;
    FQuat Formation=FQuat::Identity;
    float MissileTime=4.f;
    AVoyagerShip* FindTarget() const;
};
