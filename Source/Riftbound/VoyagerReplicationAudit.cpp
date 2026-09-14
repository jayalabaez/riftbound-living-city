#include "VoyagerDestruction.h"
#include "VoyagerSettlement.h"
#include "VoyagerGameMode.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "livingcity/destruct/BuildingStructure.h"

// Many buildings shot to full opening records before a client joins. The joining client must
// receive every record intact, then damage committed after it joined. Uses its own save slot.
namespace VoyagerReplicationAudit
{
constexpr int32 SaturatedBuildings=40;
constexpr int32 LiveBuilding=SaturatedBuildings;
struct FRun
{
    TWeakObjectPtr<UWorld> World;
    double Started=0,StageStarted=0,NextPoll=0;
    int32 Stage=0,Checks=0,System=1;
    bool Finished=false;
};
TUniquePtr<FRun> Run;
void Pass(const TCHAR* Name){++Run->Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER REPLICATION AUDIT PASS %s"),Name);}
void Fail(const TCHAR* Name){Run->Finished=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER REPLICATION AUDIT FAIL stage=%d %s"),Run->Stage,Name);FPlatformMisc::RequestExit(false);}
void Next(double Now,int32 Stage){Run->Stage=Stage;Run->StageStarted=Now;}
/** A full record of 256 small openings across one facade, identical on every machine. */
bool MakeRecord(int32 System,int32 Building,FVoyagerBuildingDamage& Out)
{
    FVoyagerBuildingInfo Info;
    if(!AVoyagerSettlement::GetBuildingInfo(System,0,0,Building,Info))return false;
    Out=FVoyagerBuildingDamage();Out.System=System;Out.Planet=0;Out.Site=0;Out.Building=Building;
    Out.Breaches.SetNum(lc::StructureBreachFieldCount);
    const double Top=FMath::Min(Info.FloorCount*Info.FloorHeight,double(lc::StructureBreachMaxZCm));
    for(int32 Index=0;Index<lc::StructureMaxBreaches;++Index)
    {
        lc::StructureBreach Breach;
        Breach.x=lc::i16(FMath::Clamp(FMath::RoundToInt(-Info.Width*.5),-lc::StructureBreachReachCm,lc::StructureBreachReachCm));
        Breach.y=lc::i16(FMath::RoundToInt(-Info.Depth*.5+(Index%16+.5)*Info.Depth/16.0));
        Breach.z=lc::i16(FMath::RoundToInt((Index/16+.5)*Top/16.0));
        Breach.radius=lc::u16(30+Index%7);
        lc::PackBreach(Breach,&Out.Breaches[Index*lc::StructureBreachFields]);
    }
    return true;
}
bool Matches(const FVoyagerBuildingDamage* Received,const FVoyagerBuildingDamage& Expected)
{
    return Received&&Received->Breaches==Expected.Breaches&&Received->Integrity==Expected.Integrity&&
        Received->CollapsedFromFloor==Expected.CollapsedFromFloor&&Received->SupportDamage==Expected.SupportDamage;
}
void Tick(UWorld* World,ELevelTick Type,float Delta)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerReplicationAudit"))||!World||!World->IsGameWorld())return;
    auto* State=World->GetGameState<AVoyagerState>();auto* Damage=AVoyagerDestruction::Find(World);
    if(!State||!Damage||World->GetTimeSeconds()<8.f)return;
    if(!Run){Run=MakeUnique<FRun>();Run->World=World;Run->Started=Run->StageStarted=FPlatformTime::Seconds();Run->System=State->SystemSeed;}
    if(Run->Finished||Run->World.Get()!=World)return;
    const double Now=FPlatformTime::Seconds(),Elapsed=Now-Run->StageStarted;
    if(Now<Run->NextPoll)return;Run->NextPoll=Now+.25;
    if(Now-Run->Started>200){Fail(TEXT("TIMEOUT"));return;}

    if(World->GetNetMode()==NM_Client)
    {
        switch(Run->Stage)
        {
        case 0:
        {
            int32 Received=0;FVoyagerBuildingDamage Expected;
            for(int32 Building=0;Building<SaturatedBuildings;++Building)
                if(MakeRecord(Run->System,Building,Expected)&&Matches(Damage->FindDamage(Run->System,0,0,Building),Expected))++Received;
            if(Received<SaturatedBuildings)
            {
                if(Elapsed>45.0){UE_LOG(LogTemp,Error,TEXT("VOYAGER REPLICATION AUDIT RECEIVED %d of %d"),Received,SaturatedBuildings);Fail(TEXT("PEER_MISSING_SATURATED_RECORDS"));}
                return;
            }
            Pass(TEXT("PEER_RECEIVES_EVERY_SATURATED_RECORD"));Next(Now,1);return;
        }
        case 1:
        {
            const auto* Live=Damage->FindDamage(Run->System,0,0,LiveBuilding);
            if(!Live||Live->Breaches.IsEmpty()){if(Elapsed>60.0)Fail(TEXT("PEER_MISSING_LIVE_DAMAGE"));return;}
            Pass(TEXT("PEER_RECEIVES_LIVE_DAMAGE_AFTER_JOIN"));
            Run->Finished=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER REPLICATION AUDIT CLIENT COMPLETE PASS checks=%d"),Run->Checks);
            FPlatformMisc::RequestExit(false);return;
        }
        }
        return;
    }

    switch(Run->Stage)
    {
    case 0:
    {
        auto* Save=NewObject<UVoyagerSave>();Save->WrittenSchema=UVoyagerSave::CurrentSchema;
        for(int32 Building=0;Building<SaturatedBuildings;++Building)
        {
            FVoyagerBuildingDamage Record;
            if(!MakeRecord(Run->System,Building,Record)){Fail(TEXT("FIXTURE_BUILDING"));return;}
            Save->BuildingDamage.Add(MoveTemp(Record));
        }
        Damage->RestoreFrom(Save);
        FVoyagerBuildingDamage Expected;
        for(int32 Building=0;Building<SaturatedBuildings;++Building)
            if(!MakeRecord(Run->System,Building,Expected)||!Matches(Damage->FindDamage(Run->System,0,0,Building),Expected)){Fail(TEXT("FIXTURE_RESTORE"));return;}
        Pass(TEXT("REPLICATION_FIXTURE_SATURATES_BUILDINGS"));
        UE_LOG(LogTemp,Display,TEXT("VOYAGER REPLICATION FIXTURE READY records=%d openings_each=%d"),SaturatedBuildings,lc::StructureMaxBreaches);
        Next(Now,1);return;
    }
    case 1:
        if(State->PlayerArray.Num()<2){if(Elapsed>120.0)Fail(TEXT("PEER_NEVER_JOINED"));return;}
        Next(Now,2);return;
    case 2:
    {
        if(Elapsed<12.0)return;
        FVoyagerBuildingInfo Info;
        if(!AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,LiveBuilding,Info)){Fail(TEXT("LIVE_BUILDING"));return;}
        const FVector Impact=Info.Floor+Info.Up*(Info.FloorHeight*1.5)-Info.Forward*(Info.Width*.5);
        if(!Damage->DamageBuilding(Run->System,0,0,LiveBuilding,80,Impact,nullptr)){Fail(TEXT("LIVE_DAMAGE"));return;}
        Pass(TEXT("HOST_LIVE_DAMAGE_COMMITTED"));Next(Now,3);return;
    }
    case 3:
        if(Elapsed<20.0)return;
        Run->Finished=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER REPLICATION AUDIT COMPLETE PASS checks=%d"),Run->Checks);
        FPlatformMisc::RequestExit(false);return;
    }
}
struct FHook{FHook(){FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}} Hook;
}
