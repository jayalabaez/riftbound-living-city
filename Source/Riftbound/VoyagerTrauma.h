#pragma once
#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "VoyagerTrauma.generated.h"

class USkeletalMeshComponent;
struct FDamageEvent;

// One snapshot per struck human. Only hits, never particles or bone poses, travel
// over the network. The cumulative mask also covers coalesced replication.
USTRUCT()
struct FVoyagerTrauma
{
    GENERATED_BODY()
    UPROPERTY() uint8 Part=0;
    UPROPERTY() uint8 SeverMask=0;
    UPROPERTY() bool bFatal=false;
    UPROPERTY() bool bBlast=false;
    UPROPERTY() float Time=0.f; // First fatal hit, or latest live hit
    UPROPERTY() float ImpactTime=0.f;
    UPROPERTY() FVector_NetQuantize10 LocalPoint=FVector::ZeroVector;
    UPROPERTY() FVector_NetQuantizeNormal Incoming=FVector::ForwardVector;
    UPROPERTY() uint8 Serial=0;
    UPROPERTY() uint8 FallPart=0;
    UPROPERTY() FVector_NetQuantizeNormal FallDirection=FVector::ForwardVector;

    // Phase changes use server time. A hit never depends on local animation or Chaos.
    UPROPERTY() bool bDisarmed=false;
    // A single instance of the carried weapon. A positive timestamp means
    // it is on the ground. Disarmed without a timestamp means it is gone.
    UPROPERTY() FVector DropAt=FVector::ZeroVector;
    UPROPERTY() float DropTime=0.f;
    bool Retrieving()const{return DropTime>0.f&&bDisarmed&&!bFatal&&!Reacting()&&RearmAt>0.f;}
    bool Responding()const{return Reacting()||Retrieving();}
    void ReleaseWeapon(AActor* Owner,float Now);
    void RetireWeapon(AActor* Owner,bool Recovered);
    UPROPERTY() uint8 LowerSide=0;
    UPROPERTY() uint8 Reaction=0;
    UPROPERTY() float PhaseTime=0.f;
    UPROPERTY() float DownTime=0.f;
    UPROPERTY() bool bSheltered=false;
    bool Reacting()const{return Reaction!=0&&!bFatal;}
    bool Prone()const{return DownTime>0.f&&Reacting();}
    bool Treating()const;
    bool Covered()const{return bSheltered&&Reacting();}
    bool Respond(AActor* Owner,float Dt);
    float AimHeight()const;
    // Called on authority after the actor's world, role and damage checks.
    float Resolve(AActor* Owner,float Damage,float Health,const FDamageEvent& Event);
    float GaitScale(const AActor* Owner)const;
    bool Suppressed(const AActor* Owner)const;
    void Present(AActor* Owner);
    bool Active()const{return Serial!=0;}
private:
    void StartResponse(AActor* Owner,FVector Origin,float Now);
    FVector Threat=FVector::ZeroVector;
    FVector Escape=FVector::ZeroVector;
    FVector ReleasePoint=FVector::ZeroVector;
    float RearmAt=0.f,ShownDrop=0.f;
    bool bShownDisarmed=false;
    float MotionDebt=0.f;
    uint8 ShownReaction=0;
    bool bSevere=false;
    float LimpUntil=0.f;
    float StaggerUntil=0.f;
    TWeakObjectPtr<USkeletalMeshComponent> Seen;
    uint8 Presented=0;
    uint8 HiddenMask=0;
    bool bSettled=false;
    FTransform Rest=FTransform::Identity;
    FVector FallTravel=FVector::ZeroVector;
};

namespace VoyagerTrauma
{
    int32 OfficerHealth();
    void Blast(AActor* Target,FVector Center,float Radius,float BaseDamage,AController* Instigator,AActor* Source);
    const FVoyagerTrauma* Find(const AActor* Owner);
}
