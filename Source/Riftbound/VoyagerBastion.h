#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerBastionVisuals.h"
#include "livingcity/world/Bastion.h"
#include "VoyagerTrauma.h"
#include "VoyagerBastion.generated.h"

class UCapsuleComponent;
class USphereComponent;
class UStaticMeshComponent;
class AVoyagerShip;

UCLASS()
class RIFTBOUND_API AVoyagerBastion : public AActor
{
    GENERATED_BODY()
public:
    static constexpr int32 All=0x1ff;
    static FVector Center();
    static double RushClearanceCm();
    // Shared dimensions keep the cover collision aligned with its armour.
    static FRotator BarrierFacing(int32 Index){return FRotator(0,45.+Index*90.,0);}
    static double BarrierHeight(int32 Index){return Index%2?210.:100.;}
    static constexpr double BarrierDistance=1130.;
    static FVector Site(int32 Index);
    static void ApproachLimits(double DistanceCm,bool Boost,float& Speed,float& Lift,float& Strafe);
    static bool InPatrolZone(const AVoyagerShip* Ship);
    static bool Reserved(FVector Direction,double Padding);
    static FVector StopAtTower(const AVoyagerShip* Ship,const FVector& Start,const FVector& End,bool& Contact,FVector& Normal,bool Roll);
    AVoyagerBastion();
    UPROPERTY(ReplicatedUsing=OnRep_Trauma) FVoyagerTrauma Trauma;
    UFUNCTION() void OnRep_Trauma();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual float TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer) override;
    UPROPERTY(Replicated) uint8 Slot=0;
    UPROPERTY(ReplicatedUsing=OnRep_Health) int32 Health=0;
    UPROPERTY(Replicated) int32 MaxHealth=0;
    bool IsTower()const{return Slot<3;}
    bool IsCharging()const{return Health>0&&Locked!=nullptr;}
    bool Targeting(const APawn* Pawn)const{return IsCharging()&&Locked.Get()==Pawn;}
    FVector AimPoint()const;
    double BlastDistance(const FVector& Point)const;
private:
    UPROPERTY() TObjectPtr<UCapsuleComponent> Core;
    UPROPERTY() TObjectPtr<USphereComponent> Turret;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Beam;
    UPROPERTY(Replicated) TObjectPtr<APawn> Locked;
    UPROPERTY(Replicated) FVector ShotPoint=FVector::ZeroVector;
    UPROPERTY(Replicated) bool bMoving=false;
    UPROPERTY(Replicated) FVector Ground=FVector::ZeroVector;
    UPROPERTY(Replicated) float Heading=0.f;
    UFUNCTION() void OnRep_Health();
    UFUNCTION(NetMulticast,Unreliable) void Flash(FVector End,bool Destruction);
    FVoyagerBastionVisuals Visuals;
    lc::bastion::State Combat;
    FVector LastSeen=FVector::ZeroVector;
    int32 Waypoint=0;
    float Debt=0.f,FlashLeft=0.f;
    void Step();
    void Walk(lc::bastion::Move Move,APawn* Target);
    void Cover();
    FVector Muzzle()const;
    void DrawBeam(FVector End,float Radius);
};
