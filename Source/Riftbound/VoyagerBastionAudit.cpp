// Scripted encounters on a disposable standalone expedition. Initial poses
// are fixed. All attacks, lock timers, disembarking and rewards use gameplay.
#include "VoyagerBastion.h"
#include "VoyagerSuitImpact.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerMissileRack.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace VoyagerBastionAudit
{
    enum class EStep : uint8 { Approach, Engage, ReturnFire, Park, Exit, Dismount, Sidearm, Verify, Clear, Done };

    struct FRun
    {
        EStep Step = EStep::Approach;
        TWeakObjectPtr<AVoyagerBastion> Tower, Guard;
        TWeakObjectPtr<AVoyagerShip> Ship;
        TWeakObjectPtr<AVoyagerCharacter> Walker;
        FString Folder;
        int32 Balance=0, Ammo=0, Cells=0, Shots=0, Mask=0;
        float InitialShield=0, InitialHealth=0;
        bool Headless=false, Pictures=false, Lock=false, Alert=false, Disengaged=false;
        double Since=0, NextShot=0, LastFrame=0, LockAt=0;
        TArray<float> Frames;
        void Advance(EStep Stage, double Now) { Step=Stage; Since=Now; }
        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER BASTION AUDIT FAIL step=%d reason=%s"),int32(Step),Reason);
            Step=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Capture(const TCHAR* Name) const
        {
            if(Pictures) FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),false,false);
        }
        void Sortie(UWorld* World,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            static int32 Part=0;
            static double SincePart=0.;
            const double Now=World->GetTimeSeconds();
            if(!SincePart)SincePart=Now;
            if(Now-SincePart>32.)return Fail(TEXT("SORTIE_TIMEOUT"));
            auto* Craft=Ship.Get();
            if(!Craft||!Craft->IsInterceptor()||!Craft->Missiles||State->BastionMask||PS->Minerals!=Balance)
                return Fail(TEXT("SORTIE_STATE"));
            if(Part==0)
            {
                auto* Gun=Cast<AVoyagerBastion>(Craft->Missiles->Target());
                if(!Gun||Gun->Slot!=0||Craft->Missiles->LockFraction()<1.)return;
                Tower=Gun;
                Capture(TEXT("Seeker"));
                Craft->Missiles->Fire();
                ++Part;
            }
            else if(Part==1)
            {
                if(!Tower.IsValid())return Fail(TEXT("SORTIE_NO_GUN"));
                if(Tower->Health==Tower->MaxHealth)return;
                if(Tower->Health!=Tower->MaxHealth-65||Craft->Shield!=100.f)return Fail(TEXT("SEEKER_DAMAGE"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION SORTIE PASS seeker damage=65"));
                const FVector Up=FVector(-610000.,0.,Voyager::PlanetRadius(Voyager::HomeSystem,1)).GetSafeNormal();
                Craft->ResetFlight(Voyager::SurfacePoint(Voyager::HomeSystem,1,Up,125000.),Voyager::TangentRotation(Up),false);
                if(!AVoyagerBastion::InPatrolZone(Craft))return Fail(TEXT("INTERCEPT_ZONE"));
                ++Part;
                SincePart=Now;
            }
            else if(Part==2)
            {
                if(Tower.IsValid()&&Now-SincePart>2.)return Fail(TEXT("TOWER_UNLOAD"));
                int32 Count=0;
                for(TActorIterator<AVoyagerPirate> It(World);It;++It)
                    if(It->ActorHasTag(TEXT("BastionWing")))++Count;
                if(Count>1)return Fail(TEXT("DUPLICATE_PATROL"));
                if(Count!=1||Craft->Shield>=100.f)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION SORTIE PASS intercept shield=%.0f"),Craft->Shield);
                const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,1,Craft->GetActorLocation());
                Craft->ResetFlight(Voyager::SurfacePoint(Voyager::HomeSystem,1,Up,9000.),Voyager::TangentRotation(Up),false);
                if(AVoyagerBastion::InPatrolZone(Craft))return Fail(TEXT("LOW_ALTITUDE"));
                ++Part;
                SincePart=Now;
            }
            else if(Now-SincePart>9.)
            {
                for(TActorIterator<AVoyagerPirate> It(World);It;++It)if(It->ActorHasTag(TEXT("BastionWing")))return Fail(TEXT("PATROL_RETIRE"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION SORTIE COMPLETE withdraw=1"));
                Step=EStep::Done;
                FPlatformMisc::RequestExit(false);
            }
        }

        void Update(AVoyagerController* PC,AVoyagerGameMode* GM,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            UWorld* World=PC->GetWorld();
            const double Now=World->GetTimeSeconds();
            if(FParse::Param(FCommandLine::Get(),TEXT("BastionReload")))
            {
                auto* Craft=Cast<AVoyagerShip>(PC->GetPawn());
                if(!Craft||!Voyager::IsHostilePlanet(State->SystemSeed,Craft->NearestPlanetIndex())||
                   State->BastionMask!=AVoyagerBastion::All||PS->Minerals!=207||PS->WantedStars)
                    return Fail(TEXT("RELOAD_STATE"));
                int32 Wrecks=0;
                for(TActorIterator<AVoyagerBastion> It(World);It;++It)
                {
                    if(!It->IsTower()||It->Health||It->IsCharging()||It->IsActorTickEnabled())return Fail(TEXT("RELOAD_DEFENDER"));
                    Wrecks|=1<<It->Slot;
                }
                if(Wrecks!=7)return Fail(TEXT("RELOAD_WRECKS"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION RELOAD PASS wrecks=3 guards=0 minerals=207"));
                Step=EStep::Done;
                FPlatformMisc::RequestExit(false);
                return;
            }
            if(!Since)
            {
                Since=Now;
                if(!FParse::Value(FCommandLine::Get(),TEXT("BastionOutput="),Folder))return Fail(TEXT("FOLDER"));
                Headless=FParse::Param(FCommandLine::Get(),TEXT("NullRHI"));
                Pictures=!Headless&&!FParse::Param(FCommandLine::Get(),TEXT("BastionNoCaptures"));
                if(!Headless&&!PC->GetHUD())return Fail(TEXT("NO_HUD"));
                if(PC->GetHUD())PC->GetHUD()->bShowHUD=true;
                PC->SetIgnoreLookInput(true);
                PC->SetIgnoreMoveInput(true);
                Ship=Cast<AVoyagerShip>(PC->GetPawn());
                if(!Ship.IsValid()||State->SystemSeed!=Voyager::HomeSystem||Ship->NearestPlanetIndex()!=1||
                   Ship->bLanded||State->BastionMask||Ship->SurfaceAltitude()<90000.)return Fail(TEXT("START"));
                Ship->DisableInput(PC);
                Ship->SetFlightTestInput(0,0,false);
                Balance=PS->Minerals;
                return;
            }
            if(FParse::Param(FCommandLine::Get(),TEXT("BastionSortie")))return Sortie(World,State,PS);
            const double Elapsed=Now-Since;
            if(Elapsed>16.)return Fail(TEXT("TIMEOUT"));
            if(!Ship.IsValid()||Ship->Hull<=0||PS->WantedStars)return Fail(TEXT("DEATH_OR_LAW"));
            if(Step>=EStep::Engage && Step<EStep::Verify && !Headless)
            {
                const double T=FPlatformTime::Seconds();
                if(LastFrame)Frames.Add(float(1000.*(T-LastFrame)));
                LastFrame=T;
            }
            AVoyagerShip* Craft=Ship.Get();
            if(Step<=EStep::Exit && PC->GetPawn()!=Craft)return Fail(TEXT("LOST_SHIP"));
            if(Step>=EStep::Dismount&&(!Walker.IsValid()||Walker->Health<=0||PC->GetPawn()!=Walker.Get()))
                return Fail(TEXT("LOST_PAWN"));
            switch(Step)
            {
                case EStep::Approach:
                {
                    if(Elapsed<4.)return;
                    int32 Slots=0;
                    for(TActorIterator<AVoyagerBastion> It(World);It;++It)
                    {
                        const int32 Id=It->Slot;
                        if(Id<0||Id>=9||(Slots&(1<<Id))||It->IsTower()!=(Id<3)||It->Health<=0||It->Health!=It->MaxHealth)
                            return Fail(TEXT("INITIAL_ROSTER"));
                        Slots|=1<<Id;
                        if(Id==0)Tower=*It;
                    }
                    if(Slots!=511||!Tower.IsValid())return Fail(TEXT("MISSING_SLOT"));
                    if(Tower->IsCharging())return Fail(TEXT("LOCK_OUT_OF_RANGE"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT PASS roster towers=3 guards=6"));
                    Capture(TEXT("Approach"));
                    Advance(EStep::Engage,Now);
                    return;
                }
                case EStep::Engage:
                {
                    if(Elapsed<.8)return;
                    if(!Tower.IsValid())return Fail(TEXT("TOWER_DESPAWN"));
                    if(Disengaged&&!Lock&&Now-LockAt<2.55)
                    {
                        if(Craft->Shield!=InitialShield)return Fail(TEXT("RANGE_DAMAGE"));
                        if(Now-LockAt>1.1&&Tower->IsCharging())return Fail(TEXT("STUCK_LOCK"));
                        return;
                    }
                    if(InitialShield<=0||Craft->SurfaceAltitude()>90000.)
                    {
                        if(Disengaged)UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT PASS break_lock"));
                        const FVector At=Voyager::SurfacePoint(Voyager::HomeSystem,1,FVector::UpVector)+FVector(-41000,0,10000);
                        const FVector Aim=Tower->GetActorLocation()+Tower->GetActorUpVector()*1800.;
                        Craft->ResetFlight(At,(Aim-At).Rotation(),false);
                        InitialShield=Craft->Shield;
                        if(InitialShield<=0)return Fail(TEXT("SHIELD"));
                        return;
                    }
                    if(!Lock&&Tower->IsCharging()&&Tower->Targeting(Craft))
                    {
                        if(!Disengaged)Capture(TEXT("Lock"));
                        LockAt=Now;
                        Lock=true;
                    }
                    if(Lock&&!Disengaged&&Now-LockAt>.8)
                    {
                        const FVector At=AVoyagerBastion::Center()+FVector(-65000,0,96000);
                        Craft->ResetFlight(At,(Tower->AimPoint()-At).Rotation(),false);
                        Lock=false;
                        Disengaged=true;
                        return;
                    }
                    if(Craft->Shield>=InitialShield)return;
                    if(!Lock||!Disengaged)return Fail(TEXT("UNWARNED_SHOT"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT PASS anti_air shield=%.1f"),Craft->Shield);
                    Advance(EStep::ReturnFire,Now);
                    return;
                }
                case EStep::ReturnFire:
                {
                    if(!Tower.IsValid())return Fail(TEXT("MISSING_TOWER"));
                    if(Tower->Health>0)
                    {
                        if(Now<NextShot)return;
                        const int32 Before=Tower->Health;
                        Craft->ServerShoot();
                        if(Tower->Health>=Before)return Fail(TEXT("SHIP_LASER"));
                        if(Before==Tower->MaxHealth)Capture(TEXT("ReturnFire"));
                        NextShot=Now+.17;
                        return;
                    }
                    if(Tower->TakeDamage(100,FDamageEvent(),PC,Craft)>0||State->BastionMask!=1||PS->Minerals!=Balance+45)
                        return Fail(TEXT("TOWER_REWARD"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT PASS tower minerals=%d"),PS->Minerals);
                    Capture(TEXT("Wreck"));
                    Advance(EStep::Park,Now);
                    return;
                }
                case EStep::Park:
                {
                    if(Elapsed<.85)return;
                    if(State->BastionMask!=1||PS->Minerals!=Balance+45)return Fail(TEXT("DUPLICATE"));
                    if(!Tower.IsValid())return Fail(TEXT("MISSING_WRECK"));
                    double Best=10000.;
                    for(TActorIterator<AVoyagerBastion> It(World);It;++It)
                    {
                        if(It->IsTower()||It->Health<=0)continue;
                        const double D=FVector::Distance(It->GetActorLocation(),Tower->GetActorLocation());
                        if(D<Best){Guard=*It;Best=D;}
                    }
                    if(!Guard.IsValid())return Fail(TEXT("NO_NEARBY_GUARD"));
                    const FVector At=Guard->GetActorLocation();
                    const FVector Out=(At-Tower->GetActorLocation()).GetSafeNormal2D();
                    const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,1,At+Out*2300.);
                    Craft->ResetFlight(Voyager::SurfacePoint(Voyager::HomeSystem,1,Up,160.),Voyager::TangentRotation(Up,Out),true);
                    Advance(EStep::Exit,Now);
                    return;
                }
                case EStep::Exit:
                {
                    if(Elapsed<1.4||Now<NextShot)return;
                    GM->LeaveShip(Craft);
                    Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
                    if(!Walker.IsValid()){NextShot=Now+.5;return;}
                    Walker->DisableInput(PC);
                    if(!Walker->bWeaponMode) Walker->ToggleWeapon();
                    Ammo=PC->Magazine;
                    Cells=PS->ItemCount(EVoyagerItem::EnergyCell);
                    InitialHealth=Walker->Health;
                    if(!Walker->bWeaponMode||Ammo<4||Cells<4)return Fail(TEXT("EQUIP"));
                    Advance(EStep::Dismount,Now);
                    return;
                }
                case EStep::Dismount:
                case EStep::Sidearm:
                {
                    if(!Guard.IsValid())return Fail(TEXT("MISSING_GUARD"));
                    const FVector Eye=Walker->GetActorLocation()+Walker->GetActorUpVector()*64.;
                    const FVector Dir=(Guard->AimPoint()-Eye).GetSafeNormal();
                    PC->SetControlRotation(Dir.Rotation());
                    if(Step==EStep::Dismount)
                    {
                        if(Guard->Targeting(Walker.Get())&&Guard->IsCharging())Alert=true;
                        if(!Alert||Walker->Health>=InitialHealth||Elapsed<.75)return;
                        const auto* Cue=Walker->FindComponentByClass<UVoyagerSuitImpact>();
                        if(!Cue||Cue->Power<=0.f||!Cue->Direction.IsNormalized())return Fail(TEXT("SUIT_IMPACT"));
                        UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT PASS infantry health=%.1f slot=%d"),Walker->Health,int32(Guard->Slot));
                        Capture(TEXT("Soldier"));
                        Advance(EStep::Sidearm,Now);
                        return;
                    }
                    if(Guard->Health>0)
                    {
                        if(Elapsed<.45||Now<NextShot)return;
                        const int32 Before=Guard->Health;
                        Walker->ServerMine(FVector_NetQuantizeNormal(Dir));
                        if(Guard->Health>=Before)return Fail(TEXT("SIDEARM_HIT"));
                        ++Shots;
                        NextShot=Now+.23;
                        return;
                    }
                    Mask=1|(1<<Guard->Slot);
                    if(!Shots||PC->Magazine!=Ammo-Shots||PS->ItemCount(EVoyagerItem::EnergyCell)!=Cells-Shots)
                        return Fail(TEXT("AMMO"));
                    Advance(EStep::Verify,Now);
                    return;
                }
                case EStep::Verify:
                {
                    if(PS->Minerals!=Balance+57||State->BastionMask!=Mask)return Fail(TEXT("PAYOUT_OR_MASK"));
                    if(Elapsed<.9)return;
                    if(NextShot>0){Capture(TEXT("Victory"));NextShot=0;return;}
                    if(Elapsed<1.55||FScreenshotRequest::IsScreenshotRequested())return;
                    if(!GM->SaveExpedition(true))return Fail(TEXT("SAVE"));
                    const auto* Saved=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Bastion"),0));
                    if(!Saved||Saved->bInvalidCityPayload||Saved->BastionMask!=Mask||Saved->Minerals!=PS->Minerals)
                        return Fail(TEXT("READBACK"));
                    if(Frames.Num())
                    {
                        Frames.Sort();
                        double Sum=0.;
                        for(float F:Frames)Sum+=F;
                        UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT frames=%d avg_fps=%.1f p95_ms=%.1f max_ms=%.1f"),
                            Frames.Num(),Frames.Num()*1000./Sum,Frames[(Frames.Num()-1)*95/100],Frames.Last());
                    }
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT PASS partial mask=%d minerals=%d shots=%d wanted=0 save=1"),Mask,PS->Minerals,Shots);
                    // The playable segment above used ship and sidearm input.
                    // Finish the remaining slots directly to check the shared
                    // end state, and ensure every reward can be granted once.
                    for(TActorIterator<AVoyagerBastion> It(World);It;++It)
                    {
                        if(It->Health>0)It->TakeDamage(1000.f,FDamageEvent(),PC,Walker.Get());
                        if(It->TakeDamage(1000.f,FDamageEvent(),PC,Walker.Get())>0)return Fail(TEXT("SECOND_KILL"));
                    }
                    Advance(EStep::Clear,Now);
                    return;
                }
                case EStep::Clear:
                {
                    if(Elapsed<1.2)return;
                    if(State->BastionMask!=AVoyagerBastion::All||PS->Minerals!=Balance+207)return Fail(TEXT("CLEAR"));
                    if(!GM->SaveExpedition(true))return Fail(TEXT("SAVE_CLEAR"));
                    const auto* Final=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Bastion"),0));
                    if(!Final||Final->BastionMask!=AVoyagerBastion::All||Final->Minerals!=PS->Minerals)return Fail(TEXT("CLEAR_READBACK"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION AUDIT COMPLETE mask=511 minerals=%d wanted=0 save=1"),PS->Minerals);
                    Step=EStep::Done;
                    FPlatformMisc::RequestExit(false);
                    return;
                }
                case EStep::Done:return;
            }
        }
    };
    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionAudit"));
        if(!Enabled||!World||!World->IsGameWorld()||World->GetNetMode()!=NM_Standalone||World->GetTimeSeconds()<5.)return;
        static FRun Run;
        if(Run.Step==EStep::Done)return;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(PC&&GM&&State&&PS&&PC->GetPawn())Run.Update(PC,GM,State,PS);
    }
    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){ Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick); }
        ~FRegistration(){ FWorldDelegates::OnWorldPostActorTick.Remove(Handle); }
    } Registration;
}
