#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "VoyagerMissileRack.generated.h"

class AVoyagerShip;
class AVoyagerPirate;
class AVoyagerSeeker;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;

// Only the pilot receives targeting data. Reload time uses server world time
// so changing views, leaving the seat and re-possessing do not reset it.
USTRUCT()
struct FVoyagerTrack
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<AActor> Contact;
    UPROPERTY() uint8 Strength=0;
    UPROPERTY() float ReadyAt=0;
    UPROPERTY() bool bCloseCombat=false;
};

USTRUCT()
struct FVoyagerThreat
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<AVoyagerPirate> Source;
    UPROPERTY() TObjectPtr<AVoyagerSeeker> Missile;
    UPROPERTY() uint8 Strength=0;
    UPROPERTY() float FlaresUntil=0;
    UPROPERTY() float ReloadAt=0;
};

UCLASS()
class RIFTBOUND_API UVoyagerMissileRack : public UActorComponent
{
    GENERATED_BODY()
public:
    UVoyagerMissileRack();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void Update(AVoyagerShip& Ship,float Delta);
    void Fire();
    void Flares();
    float FlareReadyIn() const;
    bool FlaresActive() const;
    AActor* LockSource() const;
    float EnemyLockFraction() const;
    AVoyagerSeeker* Incoming() const;
    void UpdateDefense(AVoyagerShip& Ship,float Delta);
    bool TrackCorsair(AVoyagerPirate& Corsair,AVoyagerShip& Ship,float Delta);
    AActor* Target() const {return IsValid(Track.Contact)?Track.Contact.Get():nullptr;}
    float LockFraction() const {return Target()?Track.Strength/255.f:0.f;}
    float ReadyIn() const;
    bool InRange() const {return Track.bCloseCombat;}
private:
    UPROPERTY(Replicated) FVoyagerTrack Track;
    UPROPERTY(Replicated) FVoyagerThreat Threat;
    UFUNCTION(Server,Reliable) void ServerFlares();
    UFUNCTION(NetMulticast,Unreliable) void FlareBurst(FVector Origin,FQuat Basis,FVector Velocity);
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Sparks;
    FVector FlareOrigin=FVector::ZeroVector,FlareDrift=FVector::ZeroVector;
    FQuat FlareBasis=FQuat::Identity;
    float FlareAge=-1,Paint=0;
    double LastPaint=-1,NextSalvo=0,NextTone=0;
    uint8 Tone=0;
    int32 DefenseEpoch=INDEX_NONE;
    TWeakObjectPtr<AController> Defender;
    void EndPaint();
    void AnimateFlares(float Delta);
    void UpdateAlarm();
    UFUNCTION(Server,Reliable) void ServerFire(AActor* Expected);
    TWeakObjectPtr<AController> Pilot;
    int32 Epoch=INDEX_NONE;
    float Sample=0,Tracking=0;
    double NextRequest=0;
    bool bPort=false,bWasLocked=false;
    void ClearTrack();
    bool Armed(const AVoyagerShip& Ship) const;
    bool Visible(const AVoyagerShip& Ship,AActor* Contact,bool Retain,double& Alignment) const;
};

USTRUCT()
struct FVoyagerSeekerPose
{
    GENERATED_BODY()
    UPROPERTY() FVector Position=FVector::ZeroVector;
    UPROPERTY() FVector_NetQuantizeNormal Direction=FVector::ForwardVector;
    UPROPERTY() bool bImpact=false;
    UPROPERTY() bool bHostile=false;
    UPROPERTY() bool bDiverted=false;
    UPROPERTY() bool bBallistic=false;
    UPROPERTY() float Speed=0;
};

// Short-lived, server-steered, one hit at most. Never quantize absolute
// coordinates using Unreal's default movement replication at planetary scale.
UCLASS()
class RIFTBOUND_API AVoyagerSeeker : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerSeeker();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    static bool Launch(AVoyagerShip& Ship,AActor* Enemy,bool Port);
    static AVoyagerSeeker* LaunchHostile(AVoyagerPirate& Raider,AVoyagerShip& Target);
    bool LostTrack() const {return Pose.bDiverted||Pose.bBallistic||Pose.bImpact;}
    bool IsDiverted() const {return Pose.bDiverted;}
    void Divert(const FVector& Point,const FVector& Velocity);
private:
    UPROPERTY(ReplicatedUsing=ReceivePose) FVoyagerSeekerPose Pose;
    UFUNCTION() void ReceivePose();
    TWeakObjectPtr<AActor> Enemy;
    TWeakObjectPtr<AController> Pilot;
    int32 Epoch=0;
    float Age=0,ClientElapsed=0;
    FVector Heading=FVector::ForwardVector;
    FVector Decoy=FVector::ZeroVector,Drift=FVector::ZeroVector;
    bool ValidFlight(AVoyagerShip*& Ship,AActor*& Victim) const;
    void Impact(const FVector& At,bool DirectHit);
    void ShowImpact();
    bool bShown=false;
};
