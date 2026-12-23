#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerDestruction.h"
#include "VoyagerGear.generated.h"
class UStaticMeshComponent;

/** Explorer and ship gear tuning, reviewed in Content/CityData/explorer_gear.json. */
namespace VoyagerGear
{
    struct FBolt
    {
        float Speed=9000.f;         // cm/s
        float Seconds=3.f;          // flight time before the bolt fizzles
        float SweepRadius=18.f;     // cm
        float Cooldown=.7f;         // s
        int32 EnergyCells=4;        // sidearm only
        float Scale=1.f;            // presentation
        FVoyagerBlastProfile Blast;
    };
    struct FJetpack
    {
        float Acceleration=2100.f;  // cm/s^2 against radial gravity
        float MaxRise=950.f;        // cm/s
        float Seconds=4.f;          // full tank of thrust
        float RechargeSeconds=5.f;  // empty to full on the ground
        float AirControl=.85f;
    };
    struct FSeeker
    {
        float Range=140000.f, MinRange=4000.f, Cone=13.f, RetainCone=22.f;
        float LockSeconds=.8f, ReloadSeconds=5.f;
        float Speed=65000.f, TurnDegrees=195.f, Lifetime=3.5f, Damage=65.f;
    };
    struct FCorsair
    {
        float LockSeconds=1.4f, MinRange=11000.f, Range=55000.f;
        float Speed=12500.f, PursuitSpeed=31000.f, TurnDegrees=105.f, Lifetime=5.f;
        float Damage=24.f, Reload=12.f, SalvoInterval=5.f;
        float FlareSeconds=1.65f, FlareReload=8.f;
    };
    struct FSettings
    {
        FBolt Sidearm, Ship;
        float CarbineDamage=40.f,CarbineInterval=.14f;
        FJetpack Jetpack;
        FSeeker Seeker;
        FCorsair Corsair;
    };
    const FSettings& Settings();
}

/** An explosive blaster bolt. The authority sweeps it along a straight line and detonates it
 * through the shared destruction blast; every machine draws the same straight flight from
 * the replicated origin and direction, so nothing about its motion needs to replicate. */
UCLASS()
class RIFTBOUND_API AVoyagerBlasterBolt : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerBlasterBolt();
    /** Authority only. The shooter and its pawn never trigger their own bolt. */
    static AVoyagerBlasterBolt* Launch(UWorld* World,const FVector& Origin,const FVector& Direction,bool bShip,AController* InstigatorController,AActor* Shooter);
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    bool IsShipBolt() const { return bShipBolt; }
    bool HasDetonated() const { return bDetonated; }
    FVector GetImpactPoint() const { return ImpactPoint; }
private:
    UPROPERTY(Replicated) FVector Origin=FVector::ZeroVector;
    UPROPERTY(Replicated) FVector_NetQuantizeNormal Direction=FVector::ForwardVector;
    UPROPERTY(Replicated) bool bShipBolt=false;
    UPROPERTY(ReplicatedUsing=OnRep_Detonated) bool bDetonated=false;
    UPROPERTY(Replicated) FVector ImpactPoint=FVector::ZeroVector;
    UPROPERTY() TObjectPtr<USceneComponent> Visual;
    UFUNCTION() void OnRep_Detonated();
    TWeakObjectPtr<AController> InstigatorController;
    float Age=0;
    void Detonate(const FVector& At,const FVector& Normal=FVector::ZeroVector);
    const VoyagerGear::FBolt& Tuning() const;
};
