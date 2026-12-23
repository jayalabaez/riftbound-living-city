#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VoyagerRush.generated.h"

class AVoyagerShip;
struct FVoyagerRushCourse;

UENUM()
enum class ERushPhase : uint8 { Idle, Ready, Racing, Won, Expired };

// Published to the owning pilot only. Crossing tests never use projected pixels.
USTRUCT()
struct FVoyagerRushView
{
    GENERATED_BODY()
    UPROPERTY() ERushPhase Phase=ERushPhase::Idle;
    UPROPERTY() FVector Gates[8];
    UPROPERTY() FVector Forward=FVector::ForwardVector;
    UPROPERTY() FVector Up=FVector::UpVector;
    UPROPERTY() FString Course;
    UPROPERTY() int32 RadiusCm=0;
    UPROPERTY() int32 CoreCm=0;
    UPROPERTY() int32 Next=0;
    UPROPERTY() int32 Score=0;
    UPROPERTY() int32 Streak=0;
    UPROPERTY() int32 BestStreak=0;
    UPROPERTY() int32 Centers=0;
    UPROPERTY() int32 Reward=0;
    UPROPERTY() int32 BestScore=0;
    UPROPERTY() int32 ElapsedMs=0;
    UPROPERTY() int32 LimitMs=0;
    UPROPERTY() int32 ArmMs=0;
    UPROPERTY() double Started=0;
    UPROPERTY() double EventTime=0;
    UPROPERTY() bool bRecord=false;
    UPROPERTY() bool bMiss=false;
    UPROPERTY() bool bCenter=false;
    bool Active()const{return Phase==ERushPhase::Ready||Phase==ERushPhase::Racing;}
    FVoyagerRushView(){for(FVector& Gate:Gates)Gate=FVector::ZeroVector;}
};

UCLASS()
class UVoyagerRush : public UActorComponent
{
    GENERATED_BODY()
public:
    UVoyagerRush();
    void Toggle();
    void Observe();
    float ThrottleLimit(float Normal,bool Boost)const;
    UPROPERTY(ReplicatedUsing=OnRep_View) FVoyagerRushView View;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out)const override;
    int32 ElapsedMs()const;
    float FeedbackAge()const;
    float ResultAge()const;
    bool Showing()const{return View.Active()||ResultAge()<8.f;}
    static bool CanEnter(const AVoyagerShip* Ship);
private:
    UFUNCTION(Server,Reliable) void ServerToggle();
    UFUNCTION() void OnRep_View();
    TSharedPtr<FVoyagerRushCourse> Course;
    double LastRequest=-10.;
    double Now()const;
    void Publish();
    void Cancel(const TCHAR* Reason);
};
