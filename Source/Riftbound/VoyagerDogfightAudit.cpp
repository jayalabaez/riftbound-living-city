#include "VoyagerShip.h"
#include "VoyagerMissileRack.h"
#include "VoyagerGameMode.h"
#include "VoyagerCharacter.h"
#include "VoyagerHangar.h"
#include "VoyagerData.h"
#include "VoyagerAerobatics.h"
#include "VoyagerGear.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

// Isolated standalone exercise. Use the stocked fighter, player commands and
// live authoritative weapons. The missile cases use a real attacking corsair
// and hold its other weapons only after its missile has left the ship.
struct FVoyagerDogfightAudit
{
    int32 Step=0;
    double At=0,DriftStart=0,LastFrame=0,TotalMs=0,PeakHeight=0;
    float ShieldBefore=0;
    bool Done=false,Inverted=false,Shot=false,Painting=false;
    FVector Origin=FVector::ZeroVector;
    TWeakObjectPtr<AActor> Blocker;
    TWeakObjectPtr<AVoyagerPirate> Target;
    enum class EResponse : uint8 { Hold, Flare, Roll, Reset };
    EResponse Response=EResponse::Hold;
    TWeakObjectPtr<AVoyagerSeeker> Inbound;
    float PeakLock=0;
    double RechargeAt=0;
    bool Countered=false,Captured=false;
    TArray<float> Frames;

    void Fail(const TCHAR* Why)
    {
        Done=true;
        UE_LOG(LogTemp,Error,TEXT("VOYAGER DOGFIGHT FAIL step=%d %s"),Step,Why);
        FPlatformMisc::RequestExit(false);
    }
    void Capture(const TCHAR* Name)
    {
        if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))return;
        FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("DogfightAudit")/(FString(Name)+TEXT(".png")),true,false);
        LastFrame=0; // Omit capture readback from frame timings.
    }
    void Cover(UWorld* W,const FVector& Centre)
    {
        Blocker=W->SpawnActor<AActor>();
        if(!Blocker.IsValid()){Fail(TEXT("cover spawn"));return;}
        auto* Box=NewObject<UBoxComponent>(Blocker.Get());
        Blocker->SetRootComponent(Box);
        Box->InitBoxExtent({300,30000,30000});
        Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Box->SetCollisionObjectType(ECC_WorldStatic);
        Box->SetCollisionResponseToAllChannels(ECR_Block);
        Box->SetWorldLocation(Centre);
        Box->RegisterComponent();
    }
    void PrepareAttacker(UWorld* W,AVoyagerShip* S)
    {
        S->ResetFlight(Origin,FRotator::ZeroRotator,false);
        S->Hull=100;
        S->Shield=100;
        PeakLock=0;Countered=false;Captured=false;
        for(TActorIterator<AVoyagerPirate> It(W);It;++It)It->Destroy();
        for(int I=0;I<3;++I)
        {
            auto* Raider=W->SpawnActor<AVoyagerPirate>(Origin+FVector(19800.,I*74000.,0),FRotator(0,180,0));
            if(!Raider){Fail(TEXT("missile fixture"));return;}
            Raider->AssignLane(I,S->GetActorQuat());
            if(I)Raider->SetActorTickEnabled(false);
            else Target=Raider;
        }
    }
    void Tick(UWorld* W,ELevelTick,float)
    {
        static const bool Active=FParse::Param(FCommandLine::Get(),TEXT("VoyagerDogfightAudit"));
        if(!Active||Done||!W||!W->IsGameWorld()||W->GetNetMode()!=NM_Standalone)return;
        const double Now=W->TimeSeconds,T=Now-At;
        if(Now<7)return;
        auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());
        auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();
        if(!PC||!GM||!PC->GetPawn()||T>18){Fail(TEXT("missing pilot or step timeout"));return;}
        auto Next=[&](const TCHAR* Name)
        {
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT PASS step=%d %s elapsed=%.3f"),Step,Name,T);
            At=Now;++Step;
        };
        if(Step==0)
        {
            auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
            if(!Walker||!AVoyagerHangar::Find(W)){Fail(TEXT("Asterion start"));return;}
            GM->VisitHangar(PC);
            const FTransform Frame=AVoyagerHangar::Datum();
            Walker->SetActorLocation(AVoyagerHangar::Bay(3)+Frame.TransformVectorNoScale({-1020,0,-57}),false,nullptr,ETeleportType::TeleportPhysics);
            GM->BoardShip(Walker);
            Next(TEXT("board"));return;
        }
        auto* S=Cast<AVoyagerShip>(PC->GetPawn());
        if(!S||S!=GM->ShipFor(PC)||!S->IsInterceptor()||!S->Missiles){Fail(TEXT("missing interceptor/rack"));return;}
        auto* Rack=S->Missiles.Get();
        auto Seekers=[&]()
        {
            int32 Count=0;
            for(TActorIterator<AVoyagerSeeker> It(W);It;++It)++Count;
            return Count;
        };
        if(Step==1)
        {
            if(T<.4)return;
            S->RollLeft();Rack->Fire();Rack->Flares();Next(TEXT("parked input"));return;
        }
        if(Step==2)
        {
            if(T<.4)return;
            if(!S->bLanded||S->ManeuverKind()||Seekers()||Rack->FlareReadyIn()>0||Rack->FlaresActive())
            {Fail(TEXT("fired, flared or rolled while parked"));return;}
            Origin=Voyager::SurfacePoint(Voyager::HomeSystem,0,FVector::UpVector,140.*Voyager::CentimetersPerKm);
            S->SetFlightTestInput(0,0,false);
            S->ResetFlight(Origin,FRotator::ZeroRotator,false);
            PC->SetControlRotation(FRotator::ZeroRotator);
            // An off-axis hostile and two distant contacts also fill the normal
            // spawn budget, keeping incidental pirate patrols out of the range.
            for(int I=0;I<3;++I)
            {
                auto* Bot=W->SpawnActor<AVoyagerPirate>(Origin+FVector(52000,50000.+I*18000.,0),FRotator(0,180,0));
                if(!Bot){Fail(TEXT("range contact"));return;}
                Bot->SetActorTickEnabled(false);
                if(!I){Target=Bot;Bot->Hull=100;}
            }
            Next(TEXT("parked lockout"));return;
        }
        if(Step<=7&&!Target.IsValid()){Fail(TEXT("lost range contact"));return;}
        if(Step==3)
        {
            if(T<2.2)return;
            Rack->Fire();
            if(Rack->Target()||Rack->LockFraction()>0||Seekers()){Fail(TEXT("off-axis launch"));return;}
            Cover(W,Origin+FVector(21000,0,0));
            if(Done)return;
            Target->SetActorLocation(Origin+FVector(52000,0,0));
            Next(TEXT("off-axis rejection"));return;
        }
        if(Step==4)
        {
            if(T<1.5)return;
            Rack->Fire();
            if(Rack->Target()||Rack->LockFraction()>0||Seekers()){Fail(TEXT("launch through cover"));return;}
            // Check the compact pilot overlay during acquisition. Return
            // to chase for the launch and the timed encounter.
            if(!S->Inside())S->ToggleView();
            if(!S->Inside()||S->WalkingDeck()){Fail(TEXT("combat cockpit"));return;}
            Blocker->Destroy();DriftStart=Now;
            Next(TEXT("occlusion"));return;
        }
        if(Step>=5&&Step<=7)Target->SetActorLocation(Origin+FVector(52000,800.*(Now-DriftStart),0));
        if(Step==5)
        {
            if(Rack->LockFraction()<1.f)return;
            if(Rack->Target()!=Target.Get()||T<.3){Fail(TEXT("incorrect or instant lock"));return;}
            Capture(TEXT("Lock"));Next(TEXT("sustained lock"));return;
        }
        if(Step==6)
        {
            if(T<.25||FScreenshotRequest::IsScreenshotRequested())return;
            S->ToggleView();
            if(S->Inside()){Fail(TEXT("combat chase"));return;}
            Rack->Fire();Rack->Fire();
            if(Seekers()!=1||Rack->ReadyIn()<=0||Target->Hull<100){Fail(TEXT("expected one physical seeker"));return;}
            Next(TEXT("launch and duplicate rejection"));return;
        }
        if(Step==7)
        {
            if(!Shot&&T>.09&&Seekers()){Capture(TEXT("Missile"));Shot=true;}
            if(Target->Hull>=100)return;
            if(!Shot||T<.1||Rack->ReadyIn()<=0||Target->Hull<=0){Fail(TEXT("projectile time or reload"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT impact_s=%.3f remaining_hull=%.1f"),T,Target->Hull);
            Rack->Fire();
            Next(TEXT("guided impact"));return;
        }
        if(Step==8)
        {
            if(T<.7)return;
            if(Seekers()||Rack->ReadyIn()<=0){Fail(TEXT("reload bypass"));return;}
            Next(TEXT("reload lockout"));return;
        }
        if(Step==9)
        {
            if(Rack->ReadyIn()>0)return;
            Next(TEXT("rearmed"));return;
        }
        if(Step==10||Step==12||Step==14)
        {
            if(S->ManeuverReadyIn()>0)return;
            Origin=S->GetActorLocation();
            PeakHeight=0;Inverted=false;
            if(Step==10)S->RollLeft();
            if(Step==12)S->RollRight();
            if(Step==14)S->LoopUp();
            Next(TEXT("maneuver request"));return;
        }
        if(Step==11||Step==13||Step==15)
        {
            const int32 Kind=(Step-9)/2;
            const FVector Local=S->GetActorLocation()-Origin;
            PeakHeight=FMath::Max(PeakHeight,Local.Z);
            if(S->ManeuverKind())
            {
                if(S->ManeuverKind()!=Kind){Fail(TEXT("wrong maneuver"));return;}
                if(!Inverted&&S->GetActorUpVector().Z<-.90)
                {
                    Inverted=true;
                    if(Kind!=2)Capture(Kind==1?TEXT("Roll"):TEXT("Loop"));
                }
                return;
            }
            if(T<.15)return;
            if(!Inverted||S->GetActorForwardVector().X<.99||S->GetActorUpVector().Z<.99||S->ManeuverReadyIn()<=0)
            {Fail(TEXT("inversion, recovery or attitude"));return;}
            if(Kind==3?(PeakHeight<5000.||Local.Size()>400.):((Kind==1?-Local.Y:Local.Y)<3000.||Local.X<5000.))
            {Fail(TEXT("maneuver path"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT maneuver=%d displacement_cm=%s peak_cm=%.2f"),Kind,*Local.ToString(),PeakHeight);
            S->LoopUp();
            if(S->RequestedManeuver){Fail(TEXT("maneuver cooldown bypass"));return;}
            Next(Kind==3?TEXT("loop"):Kind==2?TEXT("right roll"):TEXT("left roll"));return;
        }
        if(Step==16)
        {
            if(S->ManeuverReadyIn()>0)return;
            // An isolated shot must punish staying put but miss when the
            // pilot reacts to the same fire-control cue that drives the HUD.
            for(TActorIterator<AVoyagerPirate> It(W);It;++It)It->Destroy();
            for(int I=0;I<3;++I)
            {
                auto* Bot=W->SpawnActor<AVoyagerPirate>(S->GetActorLocation()+FVector(17600.,I*74000.,0),FRotator(0,180,0));
                if(!Bot){Fail(TEXT("dodge fixture"));return;}
                Bot->AssignLane(I,S->GetActorQuat());
                if(I)Bot->SetActorTickEnabled(false);
                else Target=Bot;
            }
            Next(TEXT("dodge fixture"));return;
        }
        if(Step==17)
        {
            if(!Target.IsValid()){Fail(TEXT("missing attacker"));return;}
            if(!Target->IsPainting(S))return;
            ShieldBefore=S->Shield;
            S->RollRight();
            Next(TEXT("evade warning"));return;
        }
        if(Step==18)
        {
            if(T<1.3)return;
            if(!Target.IsValid()||Target->IsPainting(S)||S->ManeuverKind()||S->ManeuverReadyIn()<=0||S->Shield!=ShieldBefore)
            {Fail(TEXT("committed beam followed roll"));return;}
            S->SetFlightTestInput(1,0,false);
            Next(TEXT("rolled clear of committed beam"));return;
        }
        if(Step==19)
        {
            if(T<1)return;
            if(!S->InDogfight()||FMath::Abs(S->Speed-VoyagerAerobatics::Settings().CombatSpeed)>5)
            {Fail(TEXT("combat throttle"));return;}
            S->SetFlightTestInput(1,0,true);
            Next(TEXT("combat throttle"));return;
        }
        if(Step==20)
        {
            if(T<.2)return;
            if(S->Speed<=VoyagerAerobatics::Settings().CombatSpeed){Fail(TEXT("boost escape"));return;}
            S->SetFlightTestInput(0,0,false);
            S->ResetFlight(Origin,FRotator::ZeroRotator,false);
            Next(TEXT("boost escape"));return;
        }
        if(Step==21)
        {
            for(TActorIterator<AVoyagerPirate> It(W);It;++It)It->Destroy();
            for(int I=0;I<3;++I)
            {
                const FVector Offset(12000.+I*2000.,(I-1)*5700.,I*800.);
                auto* Raider=W->SpawnActor<AVoyagerPirate>(S->GetActorLocation()+Offset,(-Offset).Rotation());
                if(!Raider){Fail(TEXT("live contact"));return;}
                Raider->AssignLane(I,S->GetActorQuat());
            }
            Next(TEXT("live corsairs"));return;
        }
        if(Step==22)
        {
            if(T<1.)return;
            const double Clock=FPlatformTime::Seconds();
            if(LastFrame>0)
            {
                const double Ms=1000.*(Clock-LastFrame);
                Frames.Add(float(Ms));TotalMs+=Ms;
            }
            LastFrame=Clock;
            if(!Painting)
            {
                for(TActorIterator<AVoyagerPirate> It(W);It;++It)
                    if(It->IsPainting(S)){Painting=true;Capture(TEXT("Battle"));break;}
            }
            if(T<7.5||S->Shield>=100)return;
            if(!Painting||Frames.Num()<2||TotalMs<=0){Fail(TEXT("no telegraph or samples"));return;}
            Frames.Sort();
            const int32 Count=Frames.Num();
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT TIMING {\"frames\":%d,\"fps\":%.2f,\"p95_ms\":%.3f,\"worst_ms\":%.3f}"),
                Count,1000.*Count/TotalMs,Frames[FMath::CeilToInt(.95*Count)-1],Frames.Last());
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT live shield=%.1f"),S->Shield);
            for(TActorIterator<AVoyagerSeeker> It(W);It;++It)It->Destroy();
            PrepareAttacker(W,S);
            if(Done)return;
            Cover(W,Origin+FVector(3500.,0,0));
            if(Done)return;
            Next(TEXT("live battle"));return;
        }
        if(Step==23)
        {
            if(T<.3)return; // let the previous engagement clear its HUD
            if(!Target.IsValid()||!Blocker.IsValid()||Rack->EnemyLockFraction()>0||
               Rack->Incoming()||Seekers()||S->Shield<100)
            {Fail(TEXT("corsair attack through cover"));return;}
            if(T<8.)return;
            Blocker->Destroy();
            Next(TEXT("blocked enemy lock"));return;
        }
        if(Step==24)
        {
            PrepareAttacker(W,S);
            if(Done)return;
            Next(TEXT("armed corsair"));return;
        }
        if(Step==25)
        {
            if(!Target.IsValid()){Fail(TEXT("missing missile attacker"));return;}
            PeakLock=FMath::Max(PeakLock,Rack->EnemyLockFraction());
            Inbound=Rack->Incoming();
            if(!Inbound.IsValid())return;
            if(PeakLock<.5f||Seekers()!=1||S->Hull<100)
            {Fail(TEXT("launch without warning or multiple missiles"));return;}
            // Suppress further beam fire, leaving the actual seeker ticking.
            Target->SetActorTickEnabled(false);
            S->Shield=100;
            if(Response==EResponse::Flare)
            {
                if(Rack->FlareReadyIn()>0){Fail(TEXT("flare rack not ready"));return;}
                Rack->Flares();
                if(!Rack->FlaresActive()||Rack->FlareReadyIn()<=0){Fail(TEXT("flare deployment"));return;}
                RechargeAt=Now+Rack->FlareReadyIn();
            }
            if(Response==EResponse::Roll)S->RollLeft();
            if(Response==EResponse::Reset)S->ResetFlight(Origin,FRotator::ZeroRotator,false);
            Next(TEXT("incoming after enemy lock"));return;
        }
        if(Step==26)
        {
            if(Inbound.IsValid())
            {
                if(Response==EResponse::Flare)Countered|=Inbound->IsDiverted()&&Inbound->LostTrack();
                if(Response==EResponse::Roll)Countered|=S->ManeuverKind()==1&&Inbound->LostTrack()&&!Inbound->IsDiverted();
            }
            if(Response==EResponse::Hold&&T<.3&&S->Shield<100)
            {Fail(TEXT("instant missile damage"));return;}
            if(Response!=EResponse::Hold&&(S->Shield<100||S->Hull<100))
            {Fail(TEXT("countered seeker hit pilot"));return;}
            if(!Captured&&T>=.18)
            {
                if(Response==EResponse::Hold)
                {
                    if(!Inbound.IsValid()||Rack->Incoming()!=Inbound.Get()){Fail(TEXT("missing incoming warning"));return;}
                    Capture(TEXT("Incoming"));
                }
                if(Response==EResponse::Flare)
                {
                    if(!Rack->FlaresActive()){Fail(TEXT("short flare burst"));return;}
                    Capture(TEXT("Flares"));
                    Rack->Flares();
                    if(Rack->FlareReadyIn()<=0||FMath::Abs(Now+Rack->FlareReadyIn()-RechargeAt)>.06)
                    {Fail(TEXT("flare cooldown bypass"));return;}
                }
                Captured=true;
            }
            if(T<1.8||Seekers()||FScreenshotRequest::IsScreenshotRequested())return;
            if(Rack->Incoming()||Rack->EnemyLockFraction()>0)
            {Fail(TEXT("stale missile warning"));return;}
            if(Response==EResponse::Hold&&!FMath::IsNearlyEqual(S->Shield,100.f-VoyagerGear::Settings().Corsair.Damage,.05f))
            {Fail(TEXT("incorrect incoming missile damage"));return;}
            if((Response==EResponse::Flare||Response==EResponse::Roll)&&!Countered)
            {Fail(TEXT("missile did not lose guidance"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT DEFENCE response=%d shield=%.1f lock=%.2f"),
                int32(Response),S->Shield,PeakLock);
            if(Response==EResponse::Reset){Next(TEXT("flight reset clears incoming"));return;}
            Response=EResponse(int32(Response)+1);
            Step=24;At=Now;return;
        }
        if(Step==27)
        {
            if(Rack->FlareReadyIn()>0)return;
            if(Rack->FlaresActive()){Fail(TEXT("flares failed to expire"));return;}
            Rack->Flares();
            if(!Rack->FlaresActive()||Rack->FlareReadyIn()<=0){Fail(TEXT("flare rearm"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT COMPLETE"));
            Done=true;
            FPlatformMisc::RequestExit(false);
        }
    }
};
namespace
{
struct FDogfightRegistration
{
    FVoyagerDogfightAudit Audit;
    FDelegateHandle Handle;
    FDogfightRegistration()
    {
        Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(&Audit,&FVoyagerDogfightAudit::Tick);
    }
    ~FDogfightRegistration(){if(Handle.IsValid())FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
} DogfightRegistration;
}
