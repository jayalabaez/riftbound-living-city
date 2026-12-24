#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerGarrisonVisuals.h"
#include "livingcity/world/Bastion.h"
#include "VoyagerGarrison.generated.h"

class AVoyagerBastion;
class UBoxComponent;
class UStaticMeshComponent;

namespace EosDefense
{
    struct FSpec
    {
        lc::bastion::Rules Fighter,Hunter;
        int32 Flight=0,Climb=0,Radar=0,Polar=0,Ground=0;
    };
    const FSpec& Spec();
    bool Valid();
}

UCLASS()
class RIFTBOUND_API AVoyagerGarrison : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerGarrison();
    UPROPERTY(Replicated) bool bShip=false;
    UPROPERTY(Replicated) int32 Post=0;
    UPROPERTY(Replicated) int32 Health=0;
    UPROPERTY(Replicated) int32 MaxHealth=0;
    bool Flying() const { return bAirborne; }
    bool Boarding() const { return bBoarding; }
    bool Targeting(const APawn* P)const{return Health>0&&Locked&&Locked.Get()==P;}
    void Link(AVoyagerBastion* Pilot);
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    virtual float TakeDamage(float Damage,const FDamageEvent& Event,AController* From,AActor* Source) override;
    int32 Salvos()const{return Shots;}
    int32 ConfirmedHits()const{return Hits;}
private:
    UPROPERTY() TObjectPtr<UBoxComponent> Hull;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Beam;
    UPROPERTY(Replicated) bool bAirborne=false;
    UPROPERTY(Replicated) bool bBoarding=false;
    UPROPERTY(Replicated) FVector Position=FVector::ZeroVector;
    UPROPERTY(Replicated) FRotator Facing=FRotator::ZeroRotator;
    UPROPERTY(Replicated) FVector Aim=FVector::ZeroVector;
    UPROPERTY(Replicated) TObjectPtr<APawn> Locked;
    UFUNCTION(NetMulticast,Unreliable) void Flash(FVector End,bool Destroyed);
    FVoyagerGarrisonVisuals Visuals;
    TWeakObjectPtr<AVoyagerBastion> Crewman;
    lc::bastion::Crew Crew;
    lc::bastion::State Combat;
    FVector Home=FVector::ZeroVector,LastSeen=FVector::ZeroVector,Velocity=FVector::ZeroVector;
    FQuat Basis=FQuat::Identity;
    float Debt=0.f,FlashLeft=0.f;
    int32 Steps=0,Shots=0,Hits=0,Launch=0;
    void Step();
    void MoveUnit(FVector Destination,FVector LookAt);
    void BeginSortie(bool Alert);
    void DrawBeam(const FVector& End,float Size);
};
