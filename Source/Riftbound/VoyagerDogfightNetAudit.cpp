#include "VoyagerShip.h"
#include "VoyagerMissileRack.h"
#include "VoyagerGameMode.h"
#include "VoyagerCharacter.h"
#include "VoyagerHangar.h"
#include "VoyagerData.h"
#include "VoyagerGear.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"

namespace
{
// One actor instance on each peer exercises prediction, authoritative movement,
// owner-only tracking, a real server RPC and replicated damage on the same target.
struct FDogfightNetAudit
{
    FDelegateHandle Handle;
    int32 Step=0;
    bool Done=false,Inverted=false,Launched=false;
    double Started=0,LastDamage=0,DeflectedAt=0;
    bool SawWarning=false;
    float Before=0;
    FVector Origin=FVector::ZeroVector;
    TWeakObjectPtr<AVoyagerPirate> Target;
    TWeakObjectPtr<AVoyagerSeeker> Missile;
    FDogfightNetAudit(){Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FDogfightNetAudit::Tick);}
    ~FDogfightNetAudit(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    void Fail(const TCHAR* Reason)
    {
        UE_LOG(LogTemp,Error,TEXT("VOYAGER DOGFIGHT NETWORK FAIL step=%d %s"),Step,Reason);
        Done=true;
    }
    static AVoyagerPirate* Spawn(UWorld* W,const FVector& Pos)
    {
        auto* P=W->SpawnActor<AVoyagerPirate>(Pos,FRotator(0,180,0));
        if(P){P->Hull=100;P->SetActorTickEnabled(false);}
        return P;
    }
    void Tick(UWorld* W,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerDogfightNet"))&&
            FParse::Param(FCommandLine::Get(),TEXT("VoyagerDogfightAudit"));
        if(!Enabled||Done||!W||!W->IsGameWorld())return;
        const bool Server=W->GetNetMode()==NM_ListenServer;
        if(!Server&&W->GetNetMode()!=NM_Client)return;
        AVoyagerController* Remote=nullptr;
        for(auto It=W->GetPlayerControllerIterator();It;++It)
        {
            auto* PC=Cast<AVoyagerController>(It->Get());
            if(PC&&PC->IsLocalController()!=Server){Remote=PC;break;}
        }
        if(!Remote||!Remote->GetPawn())return;
        const double Now=W->TimeSeconds;
        if(!Started)Started=Now;
        if(Now-Started>50){Fail(TEXT("timeout"));return;}
        if(Server&&Step==0)
        {
            if(Now-Started<3)return; // allow post-login pawn and ship setup
            auto* Walker=Cast<AVoyagerCharacter>(Remote->GetPawn());
            auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();
            if(!Walker||!GM||!AVoyagerHangar::Find(W)){Fail(TEXT("arrival"));return;}
            GM->VisitHangar(Remote);
            Walker->SetActorLocation(AVoyagerHangar::Bay(3)+AVoyagerHangar::Datum().TransformVectorNoScale({-1020,0,-57}),
                false,nullptr,ETeleportType::TeleportPhysics);
            GM->BoardShip(Walker);
            auto* Fighter=Cast<AVoyagerShip>(Remote->GetPawn());
            if(!Fighter||!Fighter->IsInterceptor()||GM->ShipFor(Remote)!=Fighter){Fail(TEXT("remote boarding"));return;}
            Origin=Voyager::SurfacePoint(Voyager::HomeSystem,0,FVector::UpVector,140.*Voyager::CentimetersPerKm);
            Fighter->ResetFlight(Origin,FRotator::ZeroRotator,false);
            // Reserve the three scheduled pirate slots outside acquisition cone.
            for(int I=0;I<3;++I)
            {
                auto* P=Spawn(W,Origin+FVector(40000.,65000.+I*10000.,0));
                if(!P){Fail(TEXT("range setup"));return;}
                if(!I)Target=P;
            }
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT NETWORK remote boarded"));
            Step=1;return;
        }
        auto* S=Cast<AVoyagerShip>(Remote->GetPawn());
        if(!S||!S->IsInterceptor()||S->bLanded||!S->Missiles||S->SurfaceAltitude()<Voyager::AtmosphereHeight)return;
        auto* Rack=S->Missiles.Get();
        if(Step==0)
        {
            if(!S->IsLocallyControlled()||!Rack->InRange()||!S->GetFlightEpoch())return;
            Origin=S->GetActorLocation();
            S->SetFlightTestInput(0,0,false);S->RollLeft();
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT NETWORK client roll requested"));
            Step=1;return;
        }
        if(Step==1)
        {
            if(S->ManeuverKind()==1&&S->GetActorUpVector().Z<-.8)Inverted=true;
            if(!Inverted||S->ManeuverKind())return;
            const FVector Offset=S->GetActorLocation()-Origin;
            if(Offset.Y>-3000.||S->GetActorUpVector().Z<.98){Fail(TEXT("roll path"));return;}
            if(Server)
            {
                if(!Target.IsValid()){Fail(TEXT("range setup lost"));return;}
                Target->Destroy();
                Target=Spawn(W,S->GetActorLocation()+S->GetActorForwardVector()*52000.);
                if(!Target.IsValid()){Fail(TEXT("target spawn"));return;}
            }
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT NETWORK roll finished y_cm=%.1f"),Offset.Y);
            Step=2;return;
        }
        if(Step==2)
        {
            if(Rack->LockFraction()<1)return;
            if(Server&&Rack->Target()!=Target.Get()){Fail(TEXT("wrong lock"));return;}
            Target=Cast<AVoyagerPirate>(Rack->Target());
            if(!Target.IsValid()){Fail(TEXT("target replication"));return;}
            if(!Server){Rack->Fire();Rack->Fire();}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT NETWORK lock"));
            Step=3;return;
        }
        if(Step==3)
        {
            for(TActorIterator<AVoyagerSeeker> It(W);It;++It)
            {
                if(Launched&&Missile.Get()!=*It){Fail(TEXT("duplicate projectile"));return;}
                Missile=*It;Launched=true;
            }
            if(!Target.IsValid()){Fail(TEXT("destroyed target"));return;}
            if(Target->Hull>=100)return;
            if(!Launched||Rack->ReadyIn()<=0||!FMath::IsNearlyEqual(Target->Hull,100.f-VoyagerGear::Settings().Seeker.Damage))
            {Fail(TEXT("damage, projectile or reload"));return;}
            if(!LastDamage)LastDamage=Now;
            if(Now-LastDamage<.5)return;
            if(Server)
            {
                Target->AssignLane(0,S->GetActorQuat());
                Target->SetActorTickEnabled(true);
            }
            Step=4;
            return;
        }
        if(!Target.IsValid()){Fail(TEXT("attacker lost"));return;}
        if(Step==4)
        {
            SawWarning|=Rack->EnemyLockFraction()>0&&Rack->LockSource()==Target.Get();
            if(!Rack->Incoming())return;
            if(!SawWarning){Fail(TEXT("no lock warning"));return;}
            Missile=Rack->Incoming();
            Before=S->Shield;
            if(Server)Target->SetActorTickEnabled(false);
            else {Rack->Flares();Rack->Flares();}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT NETWORK inbound shield=%.1f"),Before);
            Step=5;
            return;
        }
        if(!DeflectedAt)
        {
            if(!Missile.IsValid()){Fail(TEXT("lost seeker before diversion"));return;}
            if(!Missile->IsDiverted()||Rack->Incoming()||Rack->FlareReadyIn()<=0)return;
            DeflectedAt=Now;
        }
        if(Now-DeflectedAt<2)return;
        if(S->Shield<Before||Rack->Incoming()||Rack->FlareReadyIn()<=0)
        {Fail(TEXT("flare diversion or reload"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DOGFIGHT NETWORK %s PASS lock_warning=1 diverted=1 remaining_hull=%.1f"),Server?TEXT("HOST"):TEXT("CLIENT"),Target->Hull);
        Done=true;
    }
} DogfightNetAudit;
}
