#include "VoyagerBleed.h"
#include "VoyagerBastion.h"
#include "VoyagerCitizen.h"
#include "VoyagerGameMode.h"
#include "VoyagerPolice.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "TimerManager.h"

namespace
{
    struct FBloodLossEvent final : FDamageEvent
    {
        static constexpr int32 Id=0x56424c44;
        virtual int32 GetTypeID()const override{return Id;}
        virtual bool IsOfType(int32 Other)const override{return Other==Id||FDamageEvent::IsOfType(Other);}
    };

    const lc::trauma::BleedRules& Settings()
    {
        static const auto Data=[]()
        {
            lc::trauma::BleedRules R{};
            FString Raw;
            TSharedPtr<FJsonObject> Json;
            const TSharedPtr<FJsonObject>* Row=nullptr;
            if(FFileHelper::LoadFileToString(Raw,*(FPaths::ProjectContentDir()/TEXT("CityData/trauma.json")))&&
               FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Raw),Json)&&Json&&
               Json->TryGetObjectField(TEXT("bleed"),Row)&&
               (*Row)->TryGetNumberField(TEXT("first_ticks"),R.first_ticks)&&
               (*Row)->TryGetNumberField(TEXT("interval_ticks"),R.interval_ticks)&&
               (*Row)->TryGetNumberField(TEXT("pulses"),R.pulses)&&
               (*Row)->TryGetNumberField(TEXT("torso_hp"),R.torso_hp)&&
               (*Row)->TryGetNumberField(TEXT("arm_hp"),R.arm_hp)&&
               (*Row)->TryGetNumberField(TEXT("leg_hp"),R.leg_hp)&&
               (*Row)->TryGetNumberField(TEXT("max_hp"),R.max_hp)&&
               (*Row)->TryGetNumberField(TEXT("blast_divisor"),R.blast_divisor)&&
               (*Row)->TryGetNumberField(TEXT("treatment_hp"),R.treatment_hp)&&lc::trauma::valid_bleed(R))return R;
            UE_LOG(LogTemp,Error,TEXT("Invalid bleed rules in CityData/trauma.json. Ongoing blood loss disabled."));
            return lc::trauma::BleedRules{};
        }();
        return Data;
    }
    int32 RemainingHealth(const AActor* Victim)
    {
        if(auto* C=Cast<AVoyagerCitizen>(Victim))return FMath::CeilToInt(C->Health);
        if(auto* B=Cast<AVoyagerBastion>(Victim))return B->Health;
        if(auto* P=Cast<AVoyagerPoliceUnit>(Victim))return FMath::CeilToInt(P->GetHealth());
        return 0;
    }
}

bool VoyagerBleed::IsPulse(const FDamageEvent& Event)
{
    return Event.GetTypeID()==FBloodLossEvent::Id;
}

UVoyagerBleed::UVoyagerBleed()
{
    PrimaryComponentTick.bCanEverTick=false;
}

void UVoyagerBleed::Record(AActor* Victim,const FDamageEvent& Event,AController* Shooter,
                           float Applied,float Remaining,uint8 Part)
{
    if(!Victim->HasAuthority()||Applied<=0.f||VoyagerBleed::IsPulse(Event))return;
    auto* Active=Victim->FindComponentByClass<UVoyagerBleed>();
    if(Remaining<=0.f)
    {
        if(Active)Active->DestroyComponent();
        return;
    }
    const bool Blast=Event.IsOfType(FRadialDamageEvent::ClassID);
    if(!Blast&&!Event.IsOfType(FPointDamageEvent::ClassID))return;
    const auto& R=Settings();
    auto Next=Active?Active->Wound:lc::trauma::Bleeding{};
    if(!lc::trauma::injure(Next,R,FMath::RoundToInt(Applied),Part,Blast))return;
    if(!Active)
    {
        Active=NewObject<UVoyagerBleed>(Victim);
        Active->RegisterComponent();
        Victim->GetWorldTimerManager().SetTimer(Active->Deadline,Active,&UVoyagerBleed::Pulse,
            R.interval_ticks*.05f,true,R.first_ticks*.05f);
    }
    Active->Wound=Next;
    Active->LastHealth=FMath::CeilToInt(Remaining);
    Active->Responsible=Shooter;
}

void UVoyagerBleed::Pulse()
{
    AActor* Victim=GetOwner();
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!IsValid(Victim)||!Victim->HasAuthority()||!State||State->bTransitioning)
    {
        DestroyComponent();
        return;
    }
    const int32 HP=RemainingHealth(Victim);
    const int32 Loss=lc::trauma::pulse(Wound,Settings(),HP,LastHealth);
    if(Loss>0)
    {
        // Run the normal server HP, city record, death and reward pathways.
        // A weak controller cannot keep a disconnected attacker alive.
        Victim->TakeDamage(float(Loss),FBloodLossEvent{},Responsible.Get(),nullptr);
        LastHealth=RemainingHealth(Victim);
    }
    if(!Loss||!Wound.left||LastHealth<=0||LastHealth>=HP)DestroyComponent();
}

void UVoyagerBleed::EndPlay(const EEndPlayReason::Type Reason)
{
    if(auto* World=GetWorld())World->GetTimerManager().ClearTimer(Deadline);
    Super::EndPlay(Reason);
}
