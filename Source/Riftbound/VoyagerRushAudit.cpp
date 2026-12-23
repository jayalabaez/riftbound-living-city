// Isolated full-course run. Only the initial warmup positions the ship.
// The pilot steers from live gate coordinates. Flight, timing and rewards
// use the same paths as a normal standalone run.
#include "VoyagerRush.h"
#include "VoyagerBastion.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace VoyagerRushAudit
{
    enum class EStep : uint8 { Warmup, FirstArm, Aborted, Ready, Flying, Result, Confirm, Done };

    struct FRun
    {
        TWeakObjectPtr<AVoyagerShip> Ship;
        FString Folder;
        EStep Step = EStep::Warmup;
        double Since = 0., LastPass = 0.;
        int32 Seed = 0, Planet = INDEX_NONE, Epoch = 0;
        int32 Balance = 0, Passed = 0, Score = 0, Prize = 0;
        bool Headless = false, ReadyShot = false, CoreShot = false, FinalShot = false;
        double Wall=0.;
        TArray<float> Frames;
        FVector StartPosition = FVector::ZeroVector;

        void Advance(EStep NewStep, double Now) { Step = NewStep; Since = Now; }
        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp, Error, TEXT("VOYAGER RUSH AUDIT FAIL step=%d gates=%d reason=%s"), int32(Step), Passed, Reason);
            Step = EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Capture(const TCHAR* Label) const
        {
            if (!Headless && !FParse::Param(FCommandLine::Get(),TEXT("RushNoCaptures")))
                FScreenshotRequest::RequestScreenshot(Folder / (FString(Label) + TEXT(".png")), false, false);
        }

        void Start(AVoyagerController* PC, AVoyagerGameMode* GM, AVoyagerState* State, AVoyagerPlayerState* PS)
        {
            Headless = FParse::Param(FCommandLine::Get(), TEXT("NullRHI"));
            if (!FParse::Value(FCommandLine::Get(), TEXT("RushOutput="), Folder)) return Fail(TEXT("OUTPUT"));
            AVoyagerShip* Craft = GM->ShipFor(PC);
            if (!Craft || !PC->Rush) return Fail(TEXT("MISSING_SHIP_OR_CHALLENGE"));
            const bool Quick=FParse::Param(FCommandLine::Get(),TEXT("VoyagerRushVisit"));
            if (Quick)
            {
                if (PC->GetPawn()!=Craft || PC->Rush->View.Phase!=ERushPhase::Ready) return Fail(TEXT("QUICK_START"));
                const FVector Aim=(PC->Rush->View.Gates[0]-Craft->GetActorLocation()).GetSafeNormal();
                if (Aim.Dot(Craft->GetActorForwardVector())<.999) return Fail(TEXT("QUICK_AIM"));
                PC->Rush->Toggle();
                if (PC->Rush->View.Active()) return Fail(TEXT("QUICK_ABORT"));
                UE_LOG(LogTemp, Display, TEXT("VOYAGER RUSH AUDIT PASS quick_start"));
            }
            if (auto* Character = Cast<AVoyagerCharacter>(PC->GetPawn()))
            {
                Character->SetActorLocation(Craft->GetActorLocation()+FVector(0,0,150), false, nullptr, ETeleportType::TeleportPhysics);
                GM->BoardShip(Character);
            }
            if (PC->GetPawn()!=Craft) return Fail(TEXT("BOARD"));
            Seed = State->SystemSeed;
            Planet = Craft->NearestPlanetIndex();
            int32 Requested=0;
            if (FParse::Value(FCommandLine::Get(), TEXT("RushPlanet="), Requested))
            {
                if (Planet!=Requested) return Fail(TEXT("WRONG_PLANET"));
            }
            else if (Voyager::Biome(Seed,Planet)!=0 || Voyager::IsCityPlanet(Seed,Planet)) return Fail(TEXT("NOT_GARDEN"));
            const FVector Up = FVector(-65000., -13000., Voyager::PlanetRadius(Seed,Planet)).GetSafeNormal();
            const double Height = Voyager::IsHostilePlanet(Seed,Planet)?AVoyagerBastion::RushClearanceCm():10000.;
            StartPosition = Voyager::SurfacePoint(Seed, Planet, Up, Height);
            if (Quick && !Craft->GetActorLocation().Equals(StartPosition,100.)) return Fail(TEXT("QUICK_POSITION"));
            if (!Quick) Craft->ResetFlight(StartPosition, Voyager::TangentRotation(Up), false);
            Craft->SetFlightTestInput(0,0,false);
            Craft->DisableInput(PC);
            PC->SetIgnoreLookInput(true);
            PC->SetIgnoreMoveInput(true);
            PC->SetViewTarget(Craft);
            if (!Headless && !PC->GetHUD()) return Fail(TEXT("MISSING_HUD"));
            if (PC->GetHUD()) PC->GetHUD()->bShowHUD = true;
            Ship = Craft;
            Epoch = Craft->GetFlightEpoch();
            Balance = PS->Minerals;
            Advance(EStep::Warmup, State->GetServerWorldTimeSeconds());
        }

        void Observe(AVoyagerController* PC, AVoyagerGameMode* GM, AVoyagerState* State, AVoyagerPlayerState* PS)
        {
            auto* Craft = Ship.Get();
            if (!Craft || !PC->Rush || PC->GetPawn()!=Craft || PC->GetViewTarget()!=Craft ||
                Craft->bLanded || Craft->bCruising || Craft->Hull<=0 || Craft->GetFlightEpoch()!=Epoch ||
                Craft->NearestPlanetIndex()!=Planet || State->SystemSeed!=Seed)
                return Fail(TEXT("FLIGHT_INTERRUPTED"));
            const double Now = State->GetServerWorldTimeSeconds();
            const double Elapsed = Now-Since;
            const FVoyagerRushView& V = PC->Rush->View;
            if (Elapsed > (Step==EStep::Flying ? 85. : 15.)) return Fail(TEXT("STEP_TIMEOUT"));
            if (Step!=EStep::Result && V.Phase!=ERushPhase::Won && PS->Minerals!=Balance)
                return Fail(TEXT("PREMATURE_PRIZE"));
            switch (Step)
            {
                case EStep::Warmup:
                    if (Elapsed<7.) return;
                    if (V.Active()) return Fail(TEXT("AUTO_ARMED"));
                    Capture(TEXT("Pilot"));
                    Advance(EStep::FirstArm,Now);
                    return;
                case EStep::FirstArm:
                    if (Elapsed<.65) return;
                    PC->Rush->Toggle();
                    if (V.Phase!=ERushPhase::Ready || V.Next!=0) return Fail(TEXT("ARM"));
                    Advance(EStep::Aborted,Now);
                    return;
                case EStep::Aborted:
                    if (Elapsed<1.) return;
                    PC->Rush->Toggle();
                    if (V.Active() || PS->Minerals!=Balance) return Fail(TEXT("ABORT"));
                    UE_LOG(LogTemp, Display, TEXT("VOYAGER RUSH AUDIT PASS abort balance=%d"),Balance);
                    Advance(EStep::Ready,Now);
                    return;
                case EStep::Ready:
                    if (Elapsed<1.) return;
                    PC->Rush->Toggle();
                    if (V.Phase!=ERushPhase::Ready || V.Next!=0 || V.Score!=0 || V.Course.IsEmpty())
                        return Fail(TEXT("RETRY"));
                    UE_LOG(LogTemp, Display, TEXT("VOYAGER RUSH AUDIT PASS ready course=%s"), *V.Course);
                    Advance(EStep::Flying,Now);
                    LastPass = Now;
                    return;
                case EStep::Flying:
                {
                    if (V.bMiss || V.Next<Passed || V.Next>Passed+1 || V.Next>8)
                        return Fail(TEXT("GATE_ORDER_OR_MISS"));
                    if (V.Next>Passed)
                    {
                        if (V.Score<=Score || V.Centers!=V.Next || V.BestStreak!=V.Next)
                            return Fail(TEXT("GATE_SCORE_OR_CENTER"));
                        Score = V.Score;
                        Passed = V.Next;
                        LastPass = Now;
                        UE_LOG(LogTemp, Display, TEXT("VOYAGER RUSH AUDIT PASS gate=%d score=%d centers=%d ms=%d speed_m_s=%.1f altitude_m=%.1f"),
                            Passed, Score, int32(V.Centers), int32(V.ElapsedMs), Craft->Speed*.01, Craft->SurfaceAltitude()*.01);
                    }
                    if (V.Phase==ERushPhase::Won)
                    {
                        Prize = V.Reward;
                        if (Passed!=8 || V.ElapsedMs<=0 || V.ElapsedMs>V.LimitMs || !V.bRecord ||
                            Prize<=0 || PS->Minerals!=Balance+Prize || !CoreShot || !FinalShot)
                            return Fail(TEXT("PRIZE_OR_TIMING"));
                        Craft->SetFlightTestInput(-1,0,false);
                        Advance(EStep::Result,Now);
                        return;
                    }
                    if (!V.Active() || Passed>=8 || (Passed>0 && V.Phase!=ERushPhase::Racing))
                        return Fail(TEXT("UNEXPECTED_END"));
                    if (!ReadyShot && Elapsed>.85) { Capture(TEXT("Ready")); ReadyShot=true; }
                    if (Elapsed<2.) return;
                    if (!CoreShot && Passed>=2 && Now-LastPass>.16)
                    {
                        Capture(TEXT("Streak"));
                        CoreShot=true;
                    }
                    if (!FinalShot && Passed==7 && Now-LastPass>.65)
                    {
                        Capture(TEXT("FinalGate"));
                        FinalShot=true;
                    }
                    if (!Headless)
                    {
                        const double Stamp=FPlatformTime::Seconds();
                        if (Wall>0.) Frames.Add(float((Stamp-Wall)*1000.));
                        Wall=Stamp;
                    }
                    const FVector Delta = V.Gates[Passed]-Craft->GetActorLocation();
                    const double Forward = Delta.Dot(V.Forward);
                    if (Forward < -3500. || Now-LastPass>12.)
                    {
                        UE_LOG(LogTemp, Error, TEXT("VOYAGER RUSH AUDIT deviation next=%d delta=%s forward_cm=%.1f altitude_m=%.1f speed_m_s=%.1f"),
                            Passed,*Delta.ToString(),Forward,Craft->SurfaceAltitude()*.01,Craft->Speed*.01);
                        return Fail(TEXT("OFF_COURSE"));
                    }
                    // Hold the last heading until the server samples the
                    // crossing. Do not turn around if the plane is behind us.
                    if (Forward>20.)
                        Craft->SetActorRotation(FRotationMatrix::MakeFromXZ(Delta, V.Up).Rotator());
                    // Full forward input through climbs and drops, just like holding W.
                    static const bool Boost=FParse::Param(FCommandLine::Get(),TEXT("RushBoost"));
                    Craft->SetFlightTestInput(1,0,Boost);
                    return;
                }
                case EStep::Result:
                {
                    if (PS->Minerals!=Balance+Prize) return Fail(TEXT("DUPLICATE_PRIZE"));
                    if (Elapsed<.9) return;
                    if (V.Phase!=ERushPhase::Won || V.Score!=Score) return Fail(TEXT("RESULT_SCREEN"));
                    if (Craft->Speed>1.)return;
                    Craft->SetFlightTestInput(0,0,false);
                    Capture(TEXT("Result"));
                    Advance(EStep::Confirm,Now);
                    return;
                }
                case EStep::Confirm:
                {
                    if (Elapsed<1. || FScreenshotRequest::IsScreenshotRequested()) return;
                    if (PS->Minerals!=Balance+Prize) return Fail(TEXT("REPEATED_PRIZE"));
                    if (Frames.Num())
                    {
                        Frames.Sort();
                        double Sum=0.;
                        for (float Sample:Frames) Sum+=Sample;
                        UE_LOG(LogTemp, Display, TEXT("VOYAGER RUSH AUDIT frames=%d avg_fps=%.1f p95_ms=%.1f max_ms=%.1f"),
                            Frames.Num(), Frames.Num()*1000./Sum, Frames[(Frames.Num()-1)*95/100], Frames.Last());
                    }
                    Craft->ClearFlightTestInput();
                    if (!GM->SaveExpedition(true)) return Fail(TEXT("SAVE"));
                    const auto* Saved=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Rush"),0));
                    const int64 Key=int64(Seed)*Voyager::PlanetCount+Planet;
                    if (!Saved || Saved->bInvalidCityPayload || Saved->Minerals!=Balance+Prize ||
                        Saved->RushRecords.FindRef(Key)!=Score)
                        return Fail(TEXT("SAVED_PRIZE_OR_RECORD"));
                    UE_LOG(LogTemp, Display, TEXT("VOYAGER RUSH AUDIT PASS save_readback score=%d"),Score);
                    // Turn back along a known clear corridor to check record
                    // transfer without relying on terrain beyond the finish.
                    Craft->SetActorRotation(FRotationMatrix::MakeFromXZ(-V.Forward,V.Up).Rotator());
                    PC->Rush->Toggle();
                    if(V.Phase!=ERushPhase::Ready || V.BestScore!=Score || V.Score || V.Next || PS->Minerals!=Balance+Prize)
                        return Fail(TEXT("REPLAY_RECORD"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH AUDIT PASS replay best=%d"),V.BestScore);
                    UE_LOG(LogTemp, Display, TEXT("VOYAGER RUSH AUDIT COMPLETE seed=%d planet=%d gates=%d score=%d prize=%d balance=%d headless=%d"),
                        Seed, Planet, Passed, Score, Prize, PS->Minerals, int32(Headless));
                    Step=EStep::Done;
                    FPlatformMisc::RequestExit(false);
                    return;
                }
                case EStep::Done:
                    return;
            }
        }
    };

    void Tick(UWorld* World, ELevelTick, float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerRushAudit"));
        if (!Enabled || !World || !World->IsGameWorld() || World->GetNetMode()!=NM_Standalone || World->TimeSeconds<5.)return;
        static TUniquePtr<FRun> Run;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC ? PC->GetPlayerState<AVoyagerPlayerState>() : nullptr;
        if (!PC || !GM || !State || !PS || !PC->GetPawn()) return;
        if (!Run)
        {
            Run=MakeUnique<FRun>();
            Run->Start(PC,GM,State,PS);
        }
        else if (Run->Step!=EStep::Done) Run->Observe(PC,GM,State,PS);
    }

    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
