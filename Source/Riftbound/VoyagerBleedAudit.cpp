// Two nearby patrols receive the same sidearm wound. Only one is hit three times.
// Watch the guards after withdrawing. Never write their health or death state.
#include "VoyagerBastion.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"

namespace VoyagerBleedAudit
{
    constexpr int32 ClotSlot=3, FatalSlot=5, Award=12;
    enum class EStage : uint8 { Park, Exit, Single, Triple, Watch, Done };

    struct FPatient
    {
        TWeakObjectPtr<AVoyagerBastion> Guard;
        double FirstShot=0.;
        int32 Previous=125, DirectHP=0, Pulses=0;
        bool AppliedPressure=false;

        bool Sample(double Now)
        {
            if(!Guard.IsValid())return false;
            AppliedPressure|=Guard->Trauma.Treating();
            const int32 HP=Guard->Health;
            if(HP==Previous)return true;
            const bool Multiple=Guard->Slot==FatalSlot;
            const double Age=Now-FirstShot;
            // Allow scheduling jitter without accepting an instant bonus hit.
            const double Due=1.1+Pulses;
            if(!FirstShot||Age<Due-.2||Age>Due+.5||HP!=FMath::Max(0,Previous-(Multiple?8:3)))return false;
            ++Pulses;
            Previous=HP;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER BLEED AUDIT pulse slot=%d time=%.3f hp=%d"),int32(Guard->Slot),Age,HP);
            return true;
        }
    };

    struct FRun
    {
        EStage Stage=EStage::Park;
        FPatient Single,Triple;
        TWeakObjectPtr<AVoyagerCharacter> Walker;
        double Since=0.,LastTry=0.;
        int32 Magazine=0,Cells=0,Shots=0,Balance=0;

        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER BLEED AUDIT FAIL stage=%d shots=%d reason=%s"),int32(Stage),Shots,Reason);
            Stage=EStage::Done;
            FPlatformMisc::RequestExit(false);
        }

        void Place(AVoyagerController* PC,FVector At,FVector Forward)
        {
            const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At);
            const FVector Start=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,98.);
            const FRotator Facing=Voyager::TangentRotation(Up,Forward);
            Walker->SetActorLocationAndRotation(Start,Facing,false,nullptr,ETeleportType::TeleportPhysics);
            PC->SetControlRotation(Facing);
        }

        void Approach(AVoyagerController* PC,const FPatient& Patient,double Now)
        {
            const FVector At=Patient.Guard->GetActorLocation();
            const FVector Away=(At-AVoyagerBastion::Site((Patient.Guard->Slot-3)/2)).GetSafeNormal2D();
            Place(PC,At+Away*340.,-Away);
            Since=Now;
        }

        // Aim below the folded arms and check a clear ray against the live pose.
        bool TorsoRay(const AVoyagerBastion* Guard,FVector& Dir)const
        {
            const FVector Eye=Walker->GetPawnViewLocation();
            FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerBleedAim),true,Walker.Get());
            for(double Height:{108.,101.,115.,120.,126.})
            {
                Dir=(Guard->GetActorLocation()+Guard->GetActorUpVector()*Height-Eye).GetSafeNormal();
                FHitResult Hit;
                if(VoyagerBodyTrace::Trace(Walker->GetWorld(),Hit,Eye,Eye+Dir*120000.,Query)&&
                    Hit.GetActor()==Guard&&VoyagerBodyTrace::Part(Hit)==0)return true;
            }
            return false;
        }

        void Update(AVoyagerController* PC,AVoyagerGameMode* GM,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            const double Now=PC->GetWorld()->GetTimeSeconds();
            if(!Since)
            {
                Since=Now;
                PC->SetIgnoreMoveInput(true);
                PC->SetIgnoreLookInput(true);
                Balance=PS->Minerals;
            }
            if(Now-Since>12.)return Fail(TEXT("TIMEOUT"));
            if(!Voyager::IsHostilePlanet(State->SystemSeed,State->PlanetIndex)||PS->WantedStars)
                return Fail(TEXT("LOCATION_OR_WANTED"));
            if(Stage==EStage::Park||Stage==EStage::Exit)
            {
                auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
                if(!Ship||State->BastionMask)return Fail(TEXT("FRESH_EXPEDITION"));
                if(Stage==EStage::Park)
                {
                    if(Now-Since<2.)return;
                    Ship->DisableInput(PC);
                    Ship->ResetFlight(AVoyagerBastion::Center()+FVector(0,0,160),FRotator::ZeroRotator,true);
                    Stage=EStage::Exit;
                    Since=Now;
                    return;
                }
                if(Now-Since<1.5||Now-LastTry<.5)return;
                LastTry=Now;
                GM->LeaveShip(Ship);
                Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
                if(!Walker.IsValid())return;
                Walker->DisableInput(PC);
                if(!Walker->bWeaponMode)Walker->ToggleWeapon();
                Magazine=PC->Magazine;
                Cells=PS->ItemCount(EVoyagerItem::EnergyCell);
                if(!Walker->bWeaponMode||Magazine<4||Cells<4)return Fail(TEXT("EQUIP"));
                for(TActorIterator<AVoyagerBastion> It(PC->GetWorld());It;++It)
                {
                    if(It->Slot==ClotSlot)Single.Guard=*It;
                    if(It->Slot==FatalSlot)Triple.Guard=*It;
                }
                if(!Single.Guard.IsValid()||!Triple.Guard.IsValid())return Fail(TEXT("MISSING_GUARD"));
                Stage=EStage::Single;
                Approach(PC,Single,Now);
                return;
            }
            if(!Walker.IsValid()||PC->GetPawn()!=Walker.Get()||Walker->Health<=0)return Fail(TEXT("PILOT"));
            if(!Single.Sample(Now)||!Triple.Sample(Now))return Fail(TEXT("DRAIN_AMOUNT_OR_TIME"));
            const bool Killed=Triple.Guard->Health==0;
            if(Single.Guard->Trauma.bFatal||Single.Guard->Trauma.SeverMask||Triple.Guard->Trauma.SeverMask||
               Triple.Guard->Trauma.bFatal!=Killed||Triple.Guard->Trauma.bBlast)
                return Fail(TEXT("DEATH_CLASSIFICATION"));
            if(State->BastionMask!=(Killed?(1<<FatalSlot):0)||PS->Minerals!=Balance+(Killed?Award:0))
                return Fail(TEXT("REWARD_OR_MASK"));
            if(PC->Magazine!=Magazine-Shots||PS->ItemCount(EVoyagerItem::EnergyCell)!=Cells-Shots)
                return Fail(TEXT("AMMUNITION"));

            if(Stage!=EStage::Watch)
            {
                if(Now-Since<.6||Now-LastTry<.31)return;
                auto& Patient=Stage==EStage::Single?Single:Triple;
                FVector Dir;
                if(!TorsoRay(Patient.Guard.Get(),Dir))return;
                LastTry=Now;
                PC->SetControlRotation(Dir.Rotation());
                Walker->ServerMine(FVector_NetQuantizeNormal(Dir));
                ++Shots;
                if(!Patient.FirstShot)Patient.FirstShot=Now;
                Patient.Previous-=34;
                Patient.DirectHP=Patient.Previous;
                if(Patient.Guard->Health!=Patient.Previous||Patient.Guard->Trauma.Part!=0||Patient.Guard->Trauma.bFatal)
                    return Fail(TEXT("NONFATAL_TORSO_HIT"));
                if(Shots==1)
                {
                    Stage=EStage::Triple;
                    Approach(PC,Triple,Now);
                }
                if(Shots<4)return;
                const FVector Pole=AVoyagerBastion::Center();
                Place(PC,Pole+FVector(-4000,0,0),Triple.Guard->GetActorLocation()-Pole);
                Walker->ToggleWeapon();
                Stage=EStage::Watch;
                Since=Now;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BLEED AUDIT PASS direct shots=4 hp=%d,%d"),Single.DirectHP,Triple.DirectHP);
                return;
            }

            // Wait beyond the end of both wounds. Extra ticks or rewards fail above.
            if(Now-Since<7.)return;
            if(!Single.AppliedPressure||Single.Pulses<1||Single.Pulses>3||Single.Guard->Health!=91-Single.Pulses*3||Triple.Pulses!=3||!Killed||Triple.Guard->IsCharging())
                return Fail(TEXT("CLOT_OR_DELAYED_KILL"));
            if(!GM->SaveExpedition(true))return Fail(TEXT("SAVE"));
            const auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Bleed"),0));
            if(!Save||Save->bInvalidCityPayload||Save->BastionMask!=State->BastionMask||Save->Minerals!=PS->Minerals||
                Save->Items!=PS->Items||Save->SystemSeed!=State->SystemSeed||Save->PlanetIndex!=State->PlanetIndex)
                return Fail(TEXT("READBACK"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER BLEED AUDIT COMPLETE treated_hp=%d fatal_hp=%d reward=%d mask=%d shots=%d save=1"),
                   Single.Guard->Health,Triple.Guard->Health,PS->Minerals-Balance,State->BastionMask,Shots);
            Stage=EStage::Done;
            FPlatformMisc::RequestExit(false);
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerBleedAudit"));
        if(!Enabled||!World||!World->IsGameWorld()||World->GetNetMode()!=NM_Standalone||World->GetTimeSeconds()<5.)return;
        static FRun Run;
        if(Run.Stage==EStage::Done)return;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(PC&&GM&&State&&PS&&PC->GetPawn())Run.Update(PC,GM,State,PS);
    }

    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
