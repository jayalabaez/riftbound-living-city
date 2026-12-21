#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "VoyagerMissileRack.generated.h"

class AVoyagerShip;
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

UCLASS()
class RIFTBOUND_API UVoyagerMissileRack : public UActorComponent
{
    GENERATED_BODY()
public:
    UVoyagerMissileRack();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void Update(AVoyagerShip& Ship,float Delta);
    void Fire();
    AActor* Target() const {return IsValid(Track.Contact)?Track.Contact.Get():nullptr;}
    float LockFraction() const {return Target()?Track.Strength/255.f:0.f;}
    float ReadyIn() const;
    bool InRange() const {return Track.bCloseCombat;}
private:
    UPROPERTY(Replicated) FVoyagerTrack Track;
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
private:
    UPROPERTY(ReplicatedUsing=ReceivePose) FVoyagerSeekerPose Pose;
    UFUNCTION() void ReceivePose();
    TWeakObjectPtr<AActor> Enemy;
    TWeakObjectPtr<AController> Pilot;
    int32 Epoch=0;
    float Age=0,ClientElapsed=0;
    FVector Heading=FVector::ForwardVector;
    void Impact(const FVector& At,bool DirectHit);
    void ShowImpact();
    bool bShown=false;
};
