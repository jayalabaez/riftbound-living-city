#include "VoyagerCityfall.h"
#include "VoyagerCharacter.h"
#include "VoyagerSettlement.h"
#include "VoyagerCitizen.h"
#include "VoyagerDestruction.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "Engine/World.h"
#include "Engine/DamageEvents.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Misc/App.h"

// Cityfall CF1 (D-051) through the paths players use: the mode's arena against the capital's
// real footprints, a survivor's shield and health through TakeDamage, the pistol through the
// mining RPC with zones, cadence, reload and a head burst with its local gore, a squad
// materialised and attacking, then the live director: fair spawns, a peak that closes the ring,
// the horde arriving, the survivor going down and the run starting over. A peer sees all of it.
namespace VoyagerCityfallAudit
{
struct FRun
{
    double Started = 0, StageStarted = 0, NextPoll = 0, LastShot = 0;
    int32 Stage = 0, Checks = 0, Attempts = 0;
    uint32 Squad = 0; int32 SquadAliveBefore = 0, RejectedBefore = 0, HealthBefore = 0, MinRing = 100000, SeedBefore = 0;
    TSet<uint32> SeenSquads; int32 FairSpawns = 0;
    bool Finished = false, bPeak = false, bClientMonsters = false, bClientBurst = false;
    TWeakObjectPtr<AVoyagerMonster> Target, Burst;
    bool bCaptured = false;
    // CF2
    FVector Home = FVector::ZeroVector; FRotator HomeFacing = FRotator::ZeroRotator;
    int32 Opened = 0, Step = 0, VitalsBefore = 0, Building = INDEX_NONE, BreachesBefore = 0; uint8 OwnedBefore = 0;
    float IntegrityBefore = 0; int32 OpeningsBefore = 0;
    bool bSawPounce = false, bClientCaches = false, bClientPool = false, bCacheCaptured = false, bPoolCaptured = false;
    // CF3
    bool bClientWeather = false, bClientLightning = false, bWeatherCaptured = false; int32 StrikesBefore = 0, StruckBuilding = INDEX_NONE;
};
TUniquePtr<FRun> Run;
void Pass(const TCHAR* Name) { ++Run->Checks; UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT PASS %s"), Name); }
void Fail(const TCHAR* Name) { Run->Finished = true; UE_LOG(LogTemp, Error, TEXT("VOYAGER CITYFALL AUDIT FAIL stage=%d %s"), Run->Stage, Name); FPlatformMisc::RequestExit(false); }
void Next(double Now, int32 Stage) { Run->Stage = Stage; Run->StageStarted = Now; Run->Attempts = 0; }
void Capture(const TCHAR* Name)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("VoyagerCityfallCapture"))) return;
    FString Folder; if (!FParse::Value(FCommandLine::Get(), TEXT("VoyagerCityfallOutput="), Folder)) Folder = FPaths::ProjectSavedDir() / TEXT("VoyagerCityfallAudit");
    IFileManager::Get().MakeDirectory(*Folder, true); FScreenshotRequest::RequestScreenshot(Folder / (FString(Name) + TEXT(".png")), true, false);
}
AVoyagerMonster* NearestMonster(const AVoyagerCityfall* Siege, const FVector& From, const AVoyagerMonster* Except)
{
    AVoyagerMonster* Best = nullptr; double BestSq = TNumericLimits<double>::Max();
    for (AVoyagerMonster* Monster : Siege->Monsters())
    {
        if (!Monster || Monster == Except || !Monster->IsAlive()) continue;
        const double Sq = FVector::DistSquared(Monster->GetActorLocation(), From); if (Sq < BestSq) { BestSq = Sq; Best = Monster; }
    }
    return Best;
}
void Shoot(AVoyagerCharacter* Pawn, const FVector& At)
{
    const FVector Direction = (At - Pawn->GetPawnViewLocation()).GetSafeNormal();
    Pawn->ServerMine_Implementation(FVector_NetQuantizeNormal(Direction));          // the RPC's own body: the path a trigger takes
}
/** An open cell between RMin and RMax cells off that the survivor can see, as CF1's fixture finds its street. */
FVector VisibleStreet(UWorld* World, const AVoyagerCityfall* Siege, const AVoyagerCharacter* Pawn, int32 RMin, int32 RMax)
{
    int32 PX = 0, PY = 0; Siege->WorldToCell(Pawn->GetActorLocation(), PX, PY);
    for (int32 R = RMin; R <= RMax; ++R) for (int32 OY = -R; OY <= R; ++OY) for (int32 OX = -R; OX <= R; ++OX)
    {
        if (FMath::Max(FMath::Abs(OX), FMath::Abs(OY)) != R || !Siege->IsCellOpen(PX + OX, PY + OY)) continue;
        const FVector Candidate = Siege->CellToWorld(PX + OX, PY + OY, 100.0); FHitResult Hit; FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerCityfallAudit), true, Pawn);
        if (!World->LineTraceSingleByChannel(Hit, Pawn->GetPawnViewLocation(), Candidate, ECC_Visibility, Query)) return Candidate;
    }
    return FVector::ZeroVector;
}
/** The worst-off survivor: with a peer present a monster may choose either, and a peer that leaves must not read as damage. */
int32 TeamVitals(const AVoyagerCityfall* Siege) { int32 Least = MAX_int32; for (const FVoyagerSiegeSurvivor& S : Siege->Survivors) Least = FMath::Min(Least, S.ShieldCp + S.HealthCp); return Least; }
void RefreshTeam(UWorld* World, AVoyagerCityfall* Siege) { for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It) Siege->DebugRefresh(It->Get()); }
void Place(AVoyagerCharacter* Pawn, const FVector& At, const FVector& Facing)
{
    const FVector Up = Pawn->GetActorUpVector();
    Pawn->SetActorLocationAndRotation(At, Voyager::TangentRotation(Up, Facing), false, nullptr, ETeleportType::TeleportPhysics);
}
/** The survivor looks where it shoots, so a capture shows what the check saw. */
void LookAt(APlayerController* PC, AVoyagerCharacter* Pawn, const FVector& At)
{
    const FRotator Facing = (At - Pawn->GetPawnViewLocation()).Rotation();
    PC->SetControlRotation(Facing); PC->ClientSetRotation(Facing, true);
}
void ClientTick(UWorld* World, double Now)
{
    AVoyagerCityfall* Siege = AVoyagerCityfall::Find(World);
    APlayerController* PC = World->GetFirstPlayerController();
    if (!Siege || !PC || !PC->PlayerState) { if (Now - Run->Started > 90.0) Fail(TEXT("REMOTE_DIRECTOR_NEVER_ARRIVED")); return; }
    if (Run->Stage == 0)
    {
        if (Siege->FrameOrigin.IsZero() || !Siege->SurvivorFor(PC->PlayerState)) { if (Now - Run->Started > 90.0) Fail(TEXT("REMOTE_SURVIVOR_NOT_REPLICATED")); return; }
        const FVoyagerSiegeSurvivor* Me = Siege->SurvivorFor(PC->PlayerState);
        if (Me->Weapon != 0 || Me->Magazine <= 0) { Fail(TEXT("REMOTE_SURVIVOR_NOT_REPLICATED")); return; }
        Pass(TEXT("REMOTE_SURVIVOR_AND_DIRECTOR_REPLICATE")); Next(Now, 1); return;
    }
    for (TActorIterator<AVoyagerMonster> It(World); It; ++It)
    {
        if (It->HasVisuals() && !Run->bClientMonsters) { Run->bClientMonsters = true; Pass(TEXT("REMOTE_SEES_MONSTERS")); }
        if (!It->IsAlive() && It->HeadBurst() && It->HasVisuals() && !It->IsHeadShown() && Siege->SplatCount() > 0 && !Run->bClientBurst)
        { Run->bClientBurst = true; UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT REMOTE BURST splats=%d droplets=%d"), Siege->SplatCount(), Siege->LiveDropletCount()); Pass(TEXT("REMOTE_HEAD_BURST_BUILT_FROM_THE_CUE")); }
    }
    if (!Run->bClientCaches) for (TActorIterator<AVoyagerSiegeCache> It(World); It; ++It) if (!It->bTaken) { Run->bClientCaches = true; Pass(TEXT("REMOTE_SEES_CACHES")); break; }
    if (!Run->bClientPool && Siege->Pools.Num() > 0 && Siege->PoolsShown() > 0) { Run->bClientPool = true; Pass(TEXT("REMOTE_SEES_THE_ACID_POOL")); }
    if (!Run->bClientWeather && Siege->Weather != 0 && Siege->MistDensity() > .1f)
    { Run->bClientWeather = true; UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT REMOTE WEATHER %s mist=%.3f rain=%d"), VoyagerSiege::WeatherName(lc::SiegeWeather(Siege->Weather)), Siege->MistDensity(), Siege->RainShown()); Pass(TEXT("REMOTE_SEES_THE_WEATHER")); }
    if (!Run->bClientLightning && Siege->StrikesSeen() > 0) { Run->bClientLightning = true; Pass(TEXT("REMOTE_SEES_LIGHTNING")); }
    if (Run->bClientMonsters && Run->bClientBurst && Run->bClientCaches && Run->bClientPool && Run->bClientWeather && Run->bClientLightning)
    {
        Run->Finished = true; UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT CLIENT COMPLETE PASS checks=%d"), Run->Checks); FPlatformMisc::RequestExit(false); return;
    }
    if (Now - Run->Started > 260.0) Fail(!Run->bClientMonsters ? TEXT("REMOTE_SEES_MONSTERS") : !Run->bClientBurst ? TEXT("REMOTE_HEAD_BURST_BUILT_FROM_THE_CUE") : !Run->bClientCaches ? TEXT("REMOTE_SEES_CACHES") : !Run->bClientPool ? TEXT("REMOTE_SEES_THE_ACID_POOL") : !Run->bClientWeather ? TEXT("REMOTE_SEES_THE_WEATHER") : TEXT("REMOTE_SEES_LIGHTNING"));
}
void Tick(UWorld* World, ELevelTick, float)
{
    if (!World || !World->IsGameWorld() || !FParse::Param(FCommandLine::Get(), TEXT("VoyagerCityfallAudit"))) return;
    const double Now = FPlatformTime::Seconds();
    if (!Run) { Run = MakeUnique<FRun>(); Run->Started = Now; Run->StageStarted = Now; }
    if (Run->Finished || Now < Run->NextPoll) return;
    Run->NextPoll = Now + .05;
    if (World->GetNetMode() == NM_Client) { ClientTick(World, Now); return; }
    const double Elapsed = Now - Run->StageStarted;
    AVoyagerCityfall* Siege = AVoyagerCityfall::Find(World);
    APlayerController* PC = World->GetFirstPlayerController(); auto* Pawn = PC ? Cast<AVoyagerCharacter>(PC->GetPawn()) : nullptr;
    const auto* State = World->GetGameState<AVoyagerState>();
    if (!Siege || !Pawn || !State) { if (Now - Run->Started > 60.0) Fail(TEXT("CITYFALL_MODE_READY")); return; }
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const FVoyagerSiegeSurvivor* Me = Siege->SurvivorFor(PC->PlayerState);
    const int32 System = State->SystemSeed, Planet = State->PlanetIndex;
    switch (Run->Stage)
    {
    case 0:
    {
        if (Siege->OpenCellCount() <= 0 || !Me || Elapsed < 3.0) { if (Elapsed > 45.0) Fail(TEXT("CITYFALL_MODE_READY")); return; }
        if (World->GetNetMode() == NM_ListenServer && Siege->Survivors.Num() < 2) { if (Elapsed > 60.0) Fail(TEXT("PEER_NEVER_JOINED")); return; }
        Siege->DebugSetCalm(true); Run->Home = Pawn->GetActorLocation(); Run->HomeFacing = Pawn->GetActorRotation();
        const int32 Side = Siege->ArenaSide(), Open = Siege->OpenCellCount();
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT ARENA side=%d open=%d share=%.2f survivors=%d"), Side, Open, double(Open) / (Side * Side), Siege->Survivors.Num());
        if (Side != S.ArenaCells || Open < Side * Side / 5 || Open > Side * Side * 19 / 20 || !System || System != Voyager::HomeSystem) { Fail(TEXT("CITYFALL_MODE_READY")); return; }
        Pass(TEXT("CITYFALL_MODE_READY"));
        int32 Inside = 0, Doors = 0, Streets = 0, Reach = 0, Buildings = 0;
        for (int32 B = 0; B < AVoyagerSettlement::BuildingCount(); ++B)
        {
            FVoyagerBuildingInfo Info; if (!AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, B, Info)) continue;
            ++Buildings; int32 X = 0, Y = 0;
            if (Siege->WorldToCell(Info.InteriorPoint, X, Y) && !Siege->IsCellOpen(X, Y)) ++Inside;
            if (Siege->WorldToCell(Info.DoorOutside, X, Y) && Siege->IsCellOpen(X, Y)) { ++Doors; if (Siege->FieldAt(X, Y) < lc::SiegeUnreachable) ++Reach; }
        }
        for (int32 N = 0; N < AVoyagerSettlement::StreetNodeCount(); ++N)
        { FVector Node; int32 X = 0, Y = 0; if (AVoyagerSettlement::GetStreetNode(System, Planet, 0, N, Node) && Siege->WorldToCell(Node, X, Y) && Siege->IsCellOpen(X, Y)) ++Streets; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT FOOTPRINTS buildings=%d interiors_blocked=%d doors_open=%d doors_reachable=%d street_nodes_open=%d of %d"), Buildings, Inside, Doors, Reach, Streets, AVoyagerSettlement::StreetNodeCount());
        if (Buildings < 40 || Inside < Buildings || Doors < Buildings * 9 / 10 || Reach < Doors || Streets < AVoyagerSettlement::StreetNodeCount()) { Fail(TEXT("ARENA_MATCHES_THE_CAPITALS_FOOTPRINTS")); return; }
        Pass(TEXT("ARENA_MATCHES_THE_CAPITALS_FOOTPRINTS"));
        if (Me->Weapon != 0 || Me->Owned != 1 || Me->ShieldCp != S.Vitals.maxShieldCp || Me->HealthCp != S.Vitals.maxHealthCp || Me->Magazine != S.Weapons[0].magazine || Me->Reserve != -1 || !Pawn->bWeaponMode) { Fail(TEXT("SURVIVOR_STARTS_WITH_PISTOL_SHIELD_AND_HEALTH")); return; }
        Pass(TEXT("SURVIVOR_STARTS_WITH_PISTOL_SHIELD_AND_HEALTH"));
        Next(Now, 1); return;
    }
    case 1:
    {
        // A squad of three runners in a street the survivor can see, twelve to twenty metres off.
        int32 PX = 0, PY = 0; Siege->WorldToCell(Pawn->GetActorLocation(), PX, PY);
        FVector Where = FVector::ZeroVector;
        for (int32 R = 3; R <= 6 && Where.IsZero(); ++R) for (int32 OY = -R; OY <= R && Where.IsZero(); ++OY) for (int32 OX = -R; OX <= R && Where.IsZero(); ++OX)
        {
            if (FMath::Max(FMath::Abs(OX), FMath::Abs(OY)) != R || !Siege->IsCellOpen(PX + OX, PY + OY)) continue;
            const FVector Candidate = Siege->CellToWorld(PX + OX, PY + OY, 100.0); FHitResult Hit; FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerCityfallAudit), true, Pawn);
            if (!World->LineTraceSingleByChannel(Hit, Pawn->GetPawnViewLocation(), Candidate, ECC_Visibility, Query)) Where = Candidate;
        }
        if (Where.IsZero()) { Fail(TEXT("NO_VISIBLE_STREET_NEAR_THE_SURVIVOR")); return; }
        Run->Squad = Siege->DebugSpawnSquad(lc::SiegeMonster::Ravager, Where, 3);
        if (!Run->Squad) { Fail(TEXT("CLOSE_SQUAD_MATERIALISES")); return; }
        Next(Now, 2); return;
    }
    case 2:
    {
        if (Siege->Monsters().Num() < 3) { if (Elapsed > 5.0) Fail(TEXT("CLOSE_SQUAD_MATERIALISES")); return; }
        for (const AVoyagerMonster* Monster : Siege->Monsters()) if (!Monster || Monster->SquadId() != Run->Squad || Monster->MonsterKind() != lc::SiegeMonster::Ravager || !Monster->HasVisuals()) { Fail(TEXT("CLOSE_SQUAD_MATERIALISES")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT MATERIALISED actors=%d after_s=%.2f"), Siege->Monsters().Num(), Elapsed);
        Pass(TEXT("CLOSE_SQUAD_MATERIALISES"));
        Next(Now, 3); return;
    }
    case 3:
    {
        // A torso round, and a second trigger pull in the same frame that the cadence refuses.
        AVoyagerMonster* Target = NearestMonster(Siege, Pawn->GetActorLocation(), nullptr); if (!Target) { Fail(TEXT("PISTOL_TORSO_HIT_DAMAGES")); return; }
        LookAt(PC, Pawn, Target->TorsoLocation());
        if (Elapsed < .3) return;
        if (!Run->bCaptured) { Run->bCaptured = true; Capture(TEXT("CityfallHorde")); return; }          // a capture gets its own frame
        if (Now - Run->LastShot < .4) return;
        const int32 Before = Target->HealthCentiPoints(), Rejected = Siege->Costs().RejectedShots;
        Shoot(Pawn, Target->TorsoLocation()); Run->LastShot = Now;
        const int32 After = Target->HealthCentiPoints();
        Shoot(Pawn, Target->TorsoLocation());
        if (After == Before) { if (++Run->Attempts > 8) Fail(TEXT("PISTOL_TORSO_HIT_DAMAGES")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT TORSO health_cp=%d->%d rejected=%d->%d"), Before, After, Rejected, Siege->Costs().RejectedShots);
        if (Before - After != S.Weapons[0].damageCp) { Fail(TEXT("PISTOL_TORSO_HIT_DAMAGES")); return; }
        Pass(TEXT("PISTOL_TORSO_HIT_DAMAGES"));
        if (Siege->Costs().RejectedShots != Rejected + 1 || Target->HealthCentiPoints() != After) { Fail(TEXT("FIRE_CADENCE_ENFORCED_BY_THE_AUTHORITY")); return; }
        Pass(TEXT("FIRE_CADENCE_ENFORCED_BY_THE_AUTHORITY"));
        Run->Target = Target; Next(Now, 4); return;
    }
    case 4:
    {
        // One round to a fresh runner's head: it dies, the head bursts, the squad's record loses one.
        if (Now - Run->LastShot < .4) return;
        AVoyagerMonster* Target = NearestMonster(Siege, Pawn->GetActorLocation(), Run->Target.Get()); if (!Target) { Fail(TEXT("PISTOL_HEADSHOT_KILLS_AND_BURSTS_THE_HEAD")); return; }
        LookAt(PC, Pawn, Target->HeadLocation());
        const lc::SiegeSquad* Squad = nullptr; for (int32 I = 0; I < Siege->Horde().squadCount; ++I) if (Siege->Horde().squads[I].id == Run->Squad) Squad = &Siege->Horde().squads[I];
        const int32 AliveBefore = Squad ? Squad->alive : -1, Splats = Siege->SplatCount();
        Shoot(Pawn, Target->HeadLocation()); Run->LastShot = Now;
        if (Target->IsAlive()) { if (++Run->Attempts > 10) Fail(TEXT("PISTOL_HEADSHOT_KILLS_AND_BURSTS_THE_HEAD")); return; }
        Squad = nullptr; for (int32 I = 0; I < Siege->Horde().squadCount; ++I) if (Siege->Horde().squads[I].id == Run->Squad) Squad = &Siege->Horde().squads[I];
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT HEADSHOT burst=%d head_shown=%d squad_alive=%d->%d splats=%d->%d droplets=%d"), Target->HeadBurst(), Target->IsHeadShown(), AliveBefore, Squad ? Squad->alive : -1, Splats, Siege->SplatCount(), Siege->LiveDropletCount());
        if (!Target->HeadBurst() || Target->IsHeadShown() || !Squad || Squad->alive != AliveBefore - 1) { Fail(TEXT("PISTOL_HEADSHOT_KILLS_AND_BURSTS_THE_HEAD")); return; }
        Pass(TEXT("PISTOL_HEADSHOT_KILLS_AND_BURSTS_THE_HEAD"));
        if (Siege->SplatCount() <= Splats || Siege->LiveDropletCount() < 20) { Fail(TEXT("HEAD_BURST_BUILDS_LOCAL_GORE")); return; }
        Pass(TEXT("HEAD_BURST_BUILDS_LOCAL_GORE"));
        Run->Burst = Target; Run->bCaptured = false;
        Next(Now, 5); return;
    }
    case 5:
    {
        if (Run->Burst.IsValid() && Elapsed < 1.0) LookAt(PC, Pawn, Run->Burst->GetActorLocation() + Run->Burst->GetActorUpVector() * 90.0);
        if (Elapsed > .18 && !Run->bCaptured) { Run->bCaptured = true; Capture(TEXT("CityfallHeadBurst")); }
        // The runners reach the survivor: the shield takes it before the health does.
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Me->ShieldCp == S.Vitals.maxShieldCp && Me->HealthCp == S.Vitals.maxHealthCp) { if (Elapsed > 25.0) Fail(TEXT("MONSTER_ATTACK_DRAINS_THE_SHIELD_FIRST")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT ATTACKED shield_cp=%d health_cp=%d after_s=%.1f"), Me->ShieldCp, Me->HealthCp, Elapsed);
        if (Me->HealthCp != S.Vitals.maxHealthCp || Me->ShieldCp >= S.Vitals.maxShieldCp) { Fail(TEXT("MONSTER_ATTACK_DRAINS_THE_SHIELD_FIRST")); return; }
        Pass(TEXT("MONSTER_ATTACK_DRAINS_THE_SHIELD_FIRST"));
        Next(Now, 6); return;
    }
    case 6:
    {
        // Empty the magazine into whatever is left, then reload.
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Me->Magazine > 0 && Me->ReloadMs == 0)
        {
            if (Now - Run->LastShot < .3) return;
            AVoyagerMonster* Target = NearestMonster(Siege, Pawn->GetActorLocation(), nullptr);
            // Heads first, so the fixture's last runners fall before they wear the survivor down; then the sky.
            Shoot(Pawn, Target ? Target->HeadLocation() : Pawn->GetPawnViewLocation() + Pawn->GetActorUpVector() * 2000.0); Run->LastShot = Now;
            if (Elapsed > 40.0) Fail(TEXT("MAGAZINE_EMPTIES_AND_RELOADS")); return;
        }
        if (Me->ReloadMs == 0 && Me->Magazine == 0) { Pawn->GetController<AVoyagerController>()->ServerReload_Implementation(); return; }
        Next(Now, 7); return;
    }
    case 7:
    {
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Me->Magazine != S.Weapons[0].magazine) { if (Elapsed > S.Weapons[0].reloadMs / 1000.0 + 2.0) Fail(TEXT("MAGAZINE_EMPTIES_AND_RELOADS")); return; }
        if (Elapsed < S.Weapons[0].reloadMs / 1000.0 - .2) { Fail(TEXT("MAGAZINE_EMPTIES_AND_RELOADS")); return; }        // no faster than its reload
        Pass(TEXT("MAGAZINE_EMPTIES_AND_RELOADS"));
        // A found rifle: owned, selected, loaded; and back to the pistol.
        if (!Siege->GrantWeapon(PC, lc::SiegeWeapon::Rifle, 60)) { Fail(TEXT("WEAPON_PICKUP_AND_SWITCH")); return; }
        Next(Now, 8); return;
    }
    case 8:
    {
        if (Elapsed < .3) return;
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Run->Attempts == 0)
        {
            if (Me->Weapon != uint8(lc::SiegeWeapon::Rifle) || Me->Magazine != S.Weapons[3].magazine || !(Me->Owned & 8) || Me->Reserve <= 0) { Fail(TEXT("WEAPON_PICKUP_AND_SWITCH")); return; }
            Pawn->ServerSiegeSelect_Implementation(1); Run->Attempts = 1; Run->StageStarted = Now; return;
        }
        if (Me->Weapon != uint8(lc::SiegeWeapon::Pistol)) { Fail(TEXT("WEAPON_PICKUP_AND_SWITCH")); return; }
        Pass(TEXT("WEAPON_PICKUP_AND_SWITCH"));
        // Kill what is left of the fixture, then the shield's own rule on a fresh survivor.
        for (AVoyagerMonster* Monster : TArray<TObjectPtr<AVoyagerMonster>>(Siege->Monsters())) if (Monster && Monster->IsAlive()) Monster->ApplySiegeHit(1000000, lc::SiegeZone::Torso, Pawn->GetActorForwardVector(), 0, 0, PC);
        Next(Now, 9); return;
    }
    case 9:
    {
        // A known dent in a full shield: it must sit untouched for the delay, then fill.
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Run->Attempts == 0)
        {
            if (Me->ShieldCp < S.Vitals.maxShieldCp) { if (Elapsed > 25.0) Fail(TEXT("SHIELD_RETURNS_AFTER_SIX_SECONDS")); return; }
            Pawn->TakeDamage(20.f, FDamageEvent(), nullptr, nullptr); Run->Attempts = 1; Run->StageStarted = Now; return;
        }
        const double Delay = S.Vitals.regenDelayTicks / double(lc::SiegeTicksPerSecond);
        if (Elapsed > .3 && Elapsed < Delay - .4 && Me->ShieldCp != S.Vitals.maxShieldCp - 2000) { Fail(TEXT("SHIELD_RETURNS_AFTER_SIX_SECONDS")); return; }
        if (Me->ShieldCp < S.Vitals.maxShieldCp) { if (Elapsed > Delay + 4.0) Fail(TEXT("SHIELD_RETURNS_AFTER_SIX_SECONDS")); return; }
        if (Elapsed < Delay) { Fail(TEXT("SHIELD_RETURNS_AFTER_SIX_SECONDS")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT SHIELD full again after_s=%.1f health_cp=%d"), Elapsed, Me->HealthCp);
        Pass(TEXT("SHIELD_RETURNS_AFTER_SIX_SECONDS"));
        Run->HealthBefore = Me->HealthCp;
        Pawn->TakeDamage(130.f, FDamageEvent(), nullptr, nullptr);
        Next(Now, 10); return;
    }
    case 10:
    {
        if (Elapsed < .2) return;
        Me = Siege->SurvivorFor(PC->PlayerState);
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT OVERFLOW shield_cp=%d health_cp=%d->%d"), Me->ShieldCp, Run->HealthBefore, Me->HealthCp);
        if (Me->ShieldCp != 0 || Me->HealthCp != Run->HealthBefore - 3000 || Me->Life != 0) { Fail(TEXT("DAMAGE_PAST_THE_SHIELD_REACHES_HEALTH")); return; }
        Pass(TEXT("DAMAGE_PAST_THE_SHIELD_REACHES_HEALTH"));
        Siege->UseMedkit(Pawn);
        Next(Now, 11); return;
    }
    case 11:
    {
        if (Elapsed < .2) return;
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Me->HealthCp != FMath::Min(S.Vitals.maxHealthCp, Run->HealthBefore - 3000 + FMath::RoundToInt(S.MedkitHeal * 100.f)) || Me->ShieldCp != 0) { Fail(TEXT("MEDKIT_RESTORES_HEALTH_ONLY")); return; }
        Pass(TEXT("MEDKIT_RESTORES_HEALTH_ONLY"));
        Next(Now, 20); return;
    }
    // ------------------------------------------------------------ CF2: the evacuated city, caches, abilities
    case 20:
    {
        int32 Citizens = 0; for (TActorIterator<AVoyagerCitizen> It(World); It; ++It) ++Citizens;
        if (Citizens != 0) { Fail(TEXT("CITIZENS_EVACUATED")); return; }
        Pass(TEXT("CITIZENS_EVACUATED"));
        int32 Standing = 0, Indoors = 0; TSet<int32> Buildings;
        for (const AVoyagerSiegeCache* Cache : Siege->Caches())
        {
            if (!IsValid(Cache) || Cache->bTaken) continue;
            ++Standing; Buildings.Add(Cache->Building);
            if (AVoyagerSettlement::FindBuildingAt(System, Planet, 0, Cache->GetActorLocation()) == Cache->Building) ++Indoors;
        }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT CACHES standing=%d indoors=%d buildings=%d wanted=%d"), Standing, Indoors, Buildings.Num(), S.StartCaches);
        if (Standing < S.StartCaches || Indoors != Standing || Buildings.Num() != Standing) { Fail(TEXT("CACHES_PLACED_IN_BUILDINGS")); return; }
        Pass(TEXT("CACHES_PLACED_IN_BUILDINGS"));
        Run->Opened = 0; Run->Step = 0; Next(Now, 21); return;
    }
    case 21:
    {
        // Three caches at stage 0 through the E key's own RPC, then a late stage: better things in the same city.
        Me = Siege->SurvivorFor(PC->PlayerState);
        const bool bLate = Run->Step >= 2;
        if (Run->Step == 0 || Run->Step == 2)
        {
            const AVoyagerSiegeCache* Cache = Siege->NearestCache(Pawn->GetActorLocation(), 1.0e7);
            if (!Cache)
            {
                if (Siege->PendingCacheCount() > 0) return;                              // crates are built two a tick
                if (bLate && Run->Opened < 40) { Siege->DebugRestock(10); return; }
                Fail(TEXT("CACHE_GIVES_STAGE_APPROPRIATE_LOOT")); return;
            }
            FVoyagerBuildingInfo Info; AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, Cache->Building, Info);
            Place(Pawn, Cache->GetActorLocation() + Info.Up * 105.0 + (Info.DoorInside - Cache->GetActorLocation()).GetSafeNormal() * 120.0, Cache->GetActorLocation() - Info.DoorInside);
            Run->OwnedBefore = Me->Owned; Siege->LastLoot.Reset(); ++Run->Step; Run->StageStarted = Now; return;
        }
        if (Elapsed < .15) return;
        if (!Run->bCacheCaptured)
        {
            // The first crate as a survivor walking in sees it, in a frame of its own.
            if (const AVoyagerSiegeCache* Near = Siege->NearestCache(Pawn->GetActorLocation(), 400.0)) LookAt(PC, Pawn, Near->GetActorLocation() + Pawn->GetActorUpVector() * 30.0);
            if (Elapsed < .6) return;
            Run->bCacheCaptured = true; Capture(TEXT("CityfallCache")); Run->StageStarted = Now - .15; return;
        }
        if (Siege->LastLoot.IsEmpty()) { Pawn->ServerInteract_Implementation(); if (Elapsed > 3.0) Fail(TEXT("CACHE_GIVES_STAGE_APPROPRIATE_LOOT")); return; }
        if (Elapsed < .3) return;                                                        // the replicated survivor row catches up
        ++Run->Opened;
        const uint8 Gained = Me->Owned & ~Run->OwnedBefore; int32 GainedStage = -1;
        for (int32 W = 0; W < lc::SiegeWeaponCount; ++W) if (Gained & (1 << W)) GainedStage = S.Weapons[W].stage;
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT LOOT stage=%d opened=%d found=%s owned=%d->%d"), int32(Siege->Stage), Run->Opened, *Siege->LastLoot, int32(Run->OwnedBefore), int32(Me->Owned));
        if (GainedStage > int32(Siege->Horde().stage)) { Fail(bLate ? TEXT("LATER_STAGES_FIND_BETTER_WEAPONS") : TEXT("CACHE_GIVES_STAGE_APPROPRIATE_LOOT")); return; }
        if (!bLate)
        {
            if (Run->Opened < 3) { Run->Step = 0; return; }
            Pass(TEXT("CACHE_GIVES_STAGE_APPROPRIATE_LOOT"));
            Siege->DebugSetStage(4); Siege->DebugRestock(10); Run->Step = 2; return;
        }
        if (GainedStage >= 1)
        {
            Pass(TEXT("LATER_STAGES_FIND_BETTER_WEAPONS"));
            Siege->DebugSetStage(0); Place(Pawn, Run->Home, Run->HomeFacing.Vector()); RefreshTeam(World, Siege);
            Run->Step = 0; Next(Now, 22); return;
        }
        if (Run->Opened > 40) { Fail(TEXT("LATER_STAGES_FIND_BETTER_WEAPONS")); return; }
        Run->Step = 2; return;
    }
    case 22:
    {
        // A stalker in a street in sight: it closes, leaps, and the leap lands harder than its claws.
        if (Run->Step == 0)
        {
            if (Elapsed < .5) return;
            const FVector Where = VisibleStreet(World, Siege, Pawn, 2, 4);
            if (Where.IsZero() || !Siege->DebugSpawnSquad(lc::SiegeMonster::Stalker, Where, 1)) { Fail(TEXT("STALKER_POUNCES")); return; }
            Run->VitalsBefore = TeamVitals(Siege); Run->bSawPounce = false; Run->Step = 1; return;
        }
        for (const AVoyagerMonster* Monster : Siege->Monsters()) if (Monster && Monster->GetPose().State == 4) Run->bSawPounce = true;
        if (!Run->bSawPounce || TeamVitals(Siege) >= Run->VitalsBefore) { if (Elapsed > 20.0) Fail(TEXT("STALKER_POUNCES")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT POUNCE worst_off_vitals_cp=%d->%d after_s=%.1f"), Run->VitalsBefore, TeamVitals(Siege), Elapsed);
        Pass(TEXT("STALKER_POUNCES"));
        Siege->DebugKillAll(PC); RefreshTeam(World, Siege); Run->Step = 0; Next(Now, 23); return;
    }
    case 23:
    {
        // A corroder spits where a survivor stands; the pool burns health past a full shield, then is spent.
        if (Run->Step == 0)
        {
            if (Elapsed < .5) return;
            const FVector Where = VisibleStreet(World, Siege, Pawn, 3, 5);
            if (Where.IsZero() || !Siege->DebugSpawnSquad(lc::SiegeMonster::Corroder, Where, 1)) { Fail(TEXT("CORRODER_POOL_BURNS")); return; }
            Run->Step = 1; return;
        }
        int32 Health = MAX_int32; for (const FVoyagerSiegeSurvivor& Row : Siege->Survivors) Health = FMath::Min(Health, Row.HealthCp);      // the worst-off survivor
        if (Run->Step == 1)
        {
            if (Siege->Pools.Num() == 0) { if (Elapsed > 25.0) Fail(TEXT("CORRODER_POOL_BURNS")); return; }
            bool bUnderSomeone = false;
            for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It) if (const APawn* P = It->Get()->GetPawn()) bUnderSomeone |= FVector::Dist(FVector(Siege->Pools[0].Location), P->GetActorLocation()) < 260.0;
            if (!bUnderSomeone) { Fail(TEXT("CORRODER_POOL_BURNS")); return; }
            Siege->DebugKillAll(PC); Run->VitalsBefore = Health; Run->Step = 2; Run->StageStarted = Now; return;
        }
        if (Run->Step == 2)
        {
            if (Health >= Run->VitalsBefore || Siege->PoolsShown() < 1) { if (Elapsed > 6.0) Fail(TEXT("CORRODER_POOL_BURNS")); return; }
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT POOL health_cp=%d->%d shown=%d after_s=%.1f"), Run->VitalsBefore, Health, Siege->PoolsShown(), Elapsed);
            if (Siege->Pools.Num() > 0) LookAt(PC, Pawn, FVector(Siege->Pools[0].Location) + Pawn->GetActorForwardVector() * 220.0);
            Run->Step = 3; return;
        }
        if (!Run->bPoolCaptured && Elapsed > 1.2) { Run->bPoolCaptured = true; Capture(TEXT("CityfallAcidPool")); return; }
        if (Siege->Pools.Num() > 0) { if (Elapsed > S.PoolSeconds + S.PoolDelaySeconds + 3.0) Fail(TEXT("CORRODER_POOL_BURNS")); return; }
        Pass(TEXT("CORRODER_POOL_BURNS"));
        RefreshTeam(World, Siege); Run->Step = 0; Next(Now, 24); return;
    }
    case 24:
    {
        // A screecher needs no line of sight: it marks a survivor, and the mark fades.
        if (Run->Step == 0)
        {
            if (Elapsed < .5) return;
            const FVector Where = VisibleStreet(World, Siege, Pawn, 5, 8);
            if (Where.IsZero() || !Siege->DebugSpawnSquad(lc::SiegeMonster::Screecher, Where, 1)) { Fail(TEXT("SCREECHER_MARKS_A_SURVIVOR")); return; }
            Run->Step = 1; return;
        }
        if (Run->Step == 1)
        {
            if (!Siege->MarkedPlayer || !Siege->IsMarked(Siege->MarkedPlayer)) { if (Elapsed > 15.0) Fail(TEXT("SCREECHER_MARKS_A_SURVIVOR")); return; }
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT MARK player=%s after_s=%.1f"), *Siege->MarkedPlayer->GetPlayerName(), Elapsed);
            Siege->DebugKillAll(PC); Run->Step = 2; Run->StageStarted = Now; return;
        }
        if (Siege->MarkedPlayer) { if (Elapsed > S.MarkSeconds + 2.0) Fail(TEXT("SCREECHER_MARKS_A_SURVIVOR")); return; }
        if (Elapsed < S.MarkSeconds - 1.0) { Fail(TEXT("SCREECHER_MARKS_A_SURVIVOR")); return; }
        Pass(TEXT("SCREECHER_MARKS_A_SURVIVOR"));
        RefreshTeam(World, Siege); Run->Step = 0; Next(Now, 25); return;
    }
    case 25:
    {
        // The arc of a tempest is electric: twice its damage off a full shield, nothing through to health.
        if (Run->Step == 0)
        {
            if (Elapsed < .5) return;
            for (const FVoyagerSiegeSurvivor& Row : Siege->Survivors) if (Row.ShieldCp != S.Vitals.maxShieldCp || Row.HealthCp != S.Vitals.maxHealthCp) { if (Elapsed > 5.0) Fail(TEXT("TEMPEST_ARC_BURNS_SHIELD_DOUBLE")); return; }
            const FVector Where = VisibleStreet(World, Siege, Pawn, 3, 4);
            if (Where.IsZero() || !Siege->DebugSpawnSquad(lc::SiegeMonster::Tempest, Where, 1)) { Fail(TEXT("TEMPEST_ARC_BURNS_SHIELD_DOUBLE")); return; }
            Run->Step = 1; return;
        }
        const int32 Arc = S.Director.monsters[int32(lc::SiegeMonster::Tempest)].abilityCp;
        for (const FVoyagerSiegeSurvivor& Row : Siege->Survivors)
        {
            if (Row.ShieldCp == S.Vitals.maxShieldCp) continue;
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT ARC shield_cp=%d health_cp=%d arc_cp=%d after_s=%.1f"), Row.ShieldCp, Row.HealthCp, Arc, Elapsed);
            if (Row.ShieldCp != S.Vitals.maxShieldCp - FMath::Min(S.Vitals.maxShieldCp, Arc * 2) || Row.HealthCp != S.Vitals.maxHealthCp) { Fail(TEXT("TEMPEST_ARC_BURNS_SHIELD_DOUBLE")); return; }
            Pass(TEXT("TEMPEST_ARC_BURNS_SHIELD_DOUBLE"));
            Siege->DebugKillAll(PC); RefreshTeam(World, Siege); Run->Step = 0; Next(Now, 26); return;
        }
        if (Elapsed > 20.0) Fail(TEXT("TEMPEST_ARC_BURNS_SHIELD_DOUBLE"));
        return;
    }
    case 26:
    {
        // A survivor hides indoors, marked; a breacher behind the building opens the wall through the structure rule.
        auto* Destruction = AVoyagerDestruction::Find(World);
        if (!Destruction) { Fail(TEXT("BREACHER_BREAKS_INTO_A_BUILDING")); return; }
        if (Run->Step == 0)
        {
            if (Elapsed < .5) return;
            double BestSq = TNumericLimits<double>::Max(); FVoyagerBuildingInfo Best; FVector Behind = FVector::ZeroVector;
            for (int32 B = 0; B < AVoyagerSettlement::BuildingCount(); ++B)
            {
                FVoyagerBuildingInfo Info; if (!AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, B, Info) || Destruction->FindDamage(System, Planet, 0, B)) continue;
                const double Sq = FVector::DistSquared(Info.Floor, Run->Home); if (Sq >= BestSq) continue;
                // An open cell behind it, within reach of the back wall.
                FVector Spot = FVector::ZeroVector;
                for (double Out = 250.0; Out <= 650.0 && Spot.IsZero(); Out += 100.0)
                {
                    const FVector Try = Info.Floor - (Info.DoorOutside - Info.Floor).GetSafeNormal() * (FVector::Dist(Info.DoorThreshold, Info.Floor) + Out);
                    int32 X = 0, Y = 0; if (Siege->WorldToCell(Try, X, Y) && Siege->IsCellOpen(X, Y) && AVoyagerSettlement::FindBuildingAt(System, Planet, 0, Try) == INDEX_NONE) Spot = Try;
                }
                if (Spot.IsZero()) continue;
                BestSq = Sq; Best = Info; Behind = Spot;
            }
            if (Behind.IsZero()) { Fail(TEXT("BREACHER_BREAKS_INTO_A_BUILDING")); return; }
            Run->Building = Best.Index; Run->BreachesBefore = Siege->Breaches;
            Place(Pawn, Best.InteriorPoint + Best.Up * 110.0, Best.Forward);
            Siege->DebugMark(PC->PlayerState, 120.f);
            if (!Siege->DebugSpawnSquad(lc::SiegeMonster::Breacher, Behind, 1)) { Fail(TEXT("BREACHER_BREAKS_INTO_A_BUILDING")); return; }
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT BREACH FIXTURE building=%d behind_m=%.1f"), Best.Index, FVector::Dist(Behind, Best.Floor) / 100.0);
            Run->Step = 1; return;
        }
        const FVoyagerBuildingDamage* Damage = Destruction->FindDamage(System, Planet, 0, Run->Building);
        if (Siege->Breaches == Run->BreachesBefore || !Damage)
        {
            if (Elapsed > 40.0)
            {
                for (const AVoyagerMonster* Monster : Siege->Monsters()) if (Monster)
                    UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT BREACH DIAGNOSTIC kind=%s to_host_m=%.1f state=%d marked_host=%d squads=%d survivors=%d"), VoyagerSiege::MonsterName(Monster->MonsterKind()),
                        FVector::Dist(Monster->GetActorLocation(), Pawn->GetActorLocation()) / 100.0, int32(Monster->GetPose().State), Siege->IsMarked(PC->PlayerState) ? 1 : 0, Siege->Horde().squadCount, Siege->Survivors.Num());
                UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT BREACH DIAGNOSTIC monsters=%d strikes=%d record=%d"), Siege->Monsters().Num(), Siege->Breaches - Run->BreachesBefore, Damage ? 1 : 0);
                Fail(TEXT("BREACHER_BREAKS_INTO_A_BUILDING"));
            }
            return;
        }
        if (Run->Step == 1) UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT BREACH strikes=%d integrity=%.0f openings=%d after_s=%.1f"), Siege->Breaches - Run->BreachesBefore, Damage->Integrity, Damage->Breaches.Num() / 4, Elapsed);
        if (Run->Step == 1 && Damage->Breaches.Num() == 0 && Damage->Integrity >= 1200.f) { if (Elapsed > 40.0) Fail(TEXT("BREACHER_BREAKS_INTO_A_BUILDING")); return; }
        if (Run->Step == 1) { Pass(TEXT("BREACHER_BREAKS_INTO_A_BUILDING")); Me = Siege->SurvivorFor(PC->PlayerState); Run->VitalsBefore = Me->ShieldCp + Me->HealthCp; Run->Step = 2; Run->StageStarted = Now; return; }
        // A blow, a second to the rim, then in through its own opening to the survivor who thought a wall was enough.
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Me->ShieldCp + Me->HealthCp >= Run->VitalsBefore) { if (Elapsed > 35.0) Fail(TEXT("BREACHER_COMES_THROUGH_THE_WALL")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT BREACH ENTERED strikes=%d openings=%d vitals_cp=%d->%d after_s=%.1f"), Siege->Breaches - Run->BreachesBefore, Damage->Breaches.Num() / 4, Run->VitalsBefore, Me->ShieldCp + Me->HealthCp, Elapsed);
        if (Siege->Breaches - Run->BreachesBefore < 2) { Fail(TEXT("BREACHER_COMES_THROUGH_THE_WALL")); return; }
        Pass(TEXT("BREACHER_COMES_THROUGH_THE_WALL"));
        Siege->DebugKillAll(PC); Siege->DebugMark(nullptr, 0.f); Place(Pawn, Run->Home, Run->HomeFacing.Vector()); RefreshTeam(World, Siege);
        Run->Step = 0; Next(Now, 30); return;
    }
    // ------------------------------------------------------------ CF3: the weather as it is shown and as it bites
    case 30:
    {
        // Fog: the mist on this machine settles at the density the rule's visibility asks for.
        if (Run->Step == 0) { if (Elapsed < .5) return; Siege->DebugSetWeather(lc::SiegeWeather::Fog, 600); LookAt(PC, Pawn, Pawn->GetActorLocation() + Run->HomeFacing.Vector() * 4000.0); Run->bWeatherCaptured = false; Run->Step = 1; Run->StageStarted = Now; return; }
        const float Want = AVoyagerCityfall::MistTarget(uint8(lc::SiegeWeather::Fog));
        if (FMath::Abs(Siege->MistDensity() - Want) > Want * .05f || Siege->Weather != uint8(lc::SiegeWeather::Fog)) { if (Elapsed > S.MistSeconds * 6.0 + 10.0) Fail(TEXT("FOG_MIST_MATCHES_THE_RULES_VISIBILITY")); return; }
        if (!Run->bWeatherCaptured) { Run->bWeatherCaptured = true; Capture(TEXT("CityfallFog")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT FOG mist=%.3f wanted=%.3f visibility_m=%d rain=%d after_s=%.1f"), Siege->MistDensity(), Want, S.Weather.visibilityCm[2] / 100, Siege->RainShown(), Elapsed);
        if (Siege->RainShown() != 0) { Fail(TEXT("FOG_MIST_MATCHES_THE_RULES_VISIBILITY")); return; }
        Pass(TEXT("FOG_MIST_MATCHES_THE_RULES_VISIBILITY"));
        Run->Step = 0; Next(Now, 31); return;
    }
    case 31:
    {
        // Acid rain: it falls and burns under open sky, and neither under a roof.
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Run->Step == 0) { RefreshTeam(World, Siege); Siege->DebugSetWeather(lc::SiegeWeather::AcidRain, 600); Run->bWeatherCaptured = false; Run->Step = 1; Run->StageStarted = Now; return; }
        if (Run->Step == 1)
        {
            if (Elapsed < 3.0) return;
            if (!Run->bWeatherCaptured) { Run->bWeatherCaptured = true; Capture(TEXT("CityfallAcidRain")); return; }
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT ACID RAIN outdoors shield_cp=%d health_cp=%d streaks=%d"), Me->ShieldCp, Me->HealthCp, Siege->RainShown());
            if (Me->ShieldCp >= S.Vitals.maxShieldCp || Siege->RainShown() < 1) { Fail(TEXT("ACID_RAIN_BURNS_ONLY_UNDER_OPEN_SKY")); return; }
            FVoyagerBuildingInfo Info; if (!AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, Run->Building, Info)) { Fail(TEXT("ACID_RAIN_BURNS_ONLY_UNDER_OPEN_SKY")); return; }
            Place(Pawn, Info.InteriorPoint + Info.Up * 110.0, Info.Forward);
            Run->Step = 2; Run->StageStarted = Now; return;
        }
        if (Run->Step == 2) { if (Elapsed < 1.0) return; Run->VitalsBefore = Me->ShieldCp + Me->HealthCp; Run->Step = 3; Run->StageStarted = Now; return; }
        if (Elapsed < 2.5) return;
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT ACID RAIN indoors vitals_cp=%d->%d streaks=%d"), Run->VitalsBefore, Me->ShieldCp + Me->HealthCp, Siege->RainShown());
        if (Me->ShieldCp + Me->HealthCp < Run->VitalsBefore || Siege->RainShown() != 0) { Fail(TEXT("ACID_RAIN_BURNS_ONLY_UNDER_OPEN_SKY")); return; }
        Pass(TEXT("ACID_RAIN_BURNS_ONLY_UNDER_OPEN_SKY"));
        Place(Pawn, Run->Home, Run->HomeFacing.Vector()); Run->Step = 0; Next(Now, 32); return;
    }
    case 32:
    {
        // A storm: a bolt beside a survivor is electric through the vitals rule, and every machine is shown it.
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Run->Step == 0) { RefreshTeam(World, Siege); Siege->DebugSetWeather(lc::SiegeWeather::Storm, 600); Run->bWeatherCaptured = false; Run->Step = 1; Run->StageStarted = Now; return; }
        if (Run->Step == 1)
        {
            if (Elapsed < 3.0) return;
            if (Me->ShieldCp != S.Vitals.maxShieldCp || Me->HealthCp != S.Vitals.maxHealthCp) { RefreshTeam(World, Siege); if (Elapsed > 12.0) Fail(TEXT("LIGHTNING_STRIKES_A_SURVIVOR_AND_IS_SHOWN")); return; }
            Run->StrikesBefore = Siege->StrikesSeen();
            if (!Siege->DebugStrike(Pawn->GetActorLocation())) { Fail(TEXT("LIGHTNING_STRIKES_A_SURVIVOR_AND_IS_SHOWN")); return; }
            Run->Step = 2; Run->StageStarted = Now; return;
        }
        if (Run->Step == 2)
        {
            if (Elapsed < .15) return;
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT LIGHTNING shield_cp=%d health_cp=%d strikes_seen=%d->%d flash_left=%.2f sky_dimming=%.2f"), Me->ShieldCp, Me->HealthCp, Run->StrikesBefore, Siege->StrikesSeen(), Siege->FlashLeftSeconds(), Siege->SkyDimmingShown());
            if (Me->ShieldCp >= S.Vitals.maxShieldCp || Me->HealthCp != S.Vitals.maxHealthCp || Siege->StrikesSeen() != Run->StrikesBefore + 1 || Siege->FlashLeftSeconds() <= 0 || Siege->SkyDimmingShown() < .3f) { Fail(TEXT("LIGHTNING_STRIKES_A_SURVIVOR_AND_IS_SHOWN")); return; }
            Pass(TEXT("LIGHTNING_STRIKES_A_SURVIVOR_AND_IS_SHOWN"));
            // Now a roof: the nearest building nothing has damaged yet.
            auto* Destruction = AVoyagerDestruction::Find(World); double BestSq = TNumericLimits<double>::Max(); FVector Roof = FVector::ZeroVector;
            for (int32 B = 0; Destruction && B < AVoyagerSettlement::BuildingCount(); ++B)
            {
                FVoyagerBuildingInfo Info; if (!AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, B, Info) || Destruction->FindDamage(System, Planet, 0, B)) continue;
                const double Sq = FVector::DistSquared(Info.Floor, Run->Home); if (Sq < BestSq) { BestSq = Sq; Run->StruckBuilding = B; Roof = Info.InteriorPoint; }
            }
            if (Run->StruckBuilding == INDEX_NONE) { Fail(TEXT("LIGHTNING_DAMAGES_A_BUILDING_THROUGH_THE_STRUCTURE_RULE")); return; }
            LookAt(PC, Pawn, Roof + Pawn->GetActorUpVector() * 2500.0);                       // the survivor watches the roof the bolt will take
            Run->Step = 3; Run->StageStarted = Now; return;
        }
        if (Run->Step == 3)
        {
            if (Elapsed < 1.2) return;                                                       // the first flash has gone
            FVoyagerBuildingInfo Info; AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, Run->StruckBuilding, Info);
            if (!Siege->DebugStrike(Info.InteriorPoint)) { Fail(TEXT("LIGHTNING_DAMAGES_A_BUILDING_THROUGH_THE_STRUCTURE_RULE")); return; }
            Run->Step = 4; Run->StageStarted = Now; return;
        }
        if (!Run->bWeatherCaptured) { Run->bWeatherCaptured = true; Capture(TEXT("CityfallStorm")); return; }
        auto* Destruction = AVoyagerDestruction::Find(World);
        const FVoyagerBuildingDamage* Damage = Destruction ? Destruction->FindDamage(System, Planet, 0, Run->StruckBuilding) : nullptr;
        if (!Damage) { if (Elapsed > 5.0) Fail(TEXT("LIGHTNING_DAMAGES_A_BUILDING_THROUGH_THE_STRUCTURE_RULE")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT LIGHTNING building=%d integrity=%.0f openings=%d"), Run->StruckBuilding, Damage->Integrity, Damage->Breaches.Num() / 4);
        Pass(TEXT("LIGHTNING_DAMAGES_A_BUILDING_THROUGH_THE_STRUCTURE_RULE"));
        Siege->DebugSetWeather(lc::SiegeWeather::Clear, 600); Run->Step = 0; Next(Now, 33); return;
    }
    case 33:
    {
        if (Siege->MistDensity() > .004f || Siege->RainShown() != 0 || Siege->SkyDimmingShown() != 0.f) { if (Elapsed > S.MistSeconds * 8.0 + 10.0) Fail(TEXT("THE_SKY_CLEARS")); return; }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT CLEARED after_s=%.1f"), Elapsed);
        Pass(TEXT("THE_SKY_CLEARS"));
        RefreshTeam(World, Siege); Next(Now, 27); return;
    }
    case 27:
    {
        if (Elapsed < 1.0) return;
        // The director, live: stress brings the peak.
        Siege->DebugSetCalm(false); Siege->ReportStress(1000);
        for (int32 I = 0; I < Siege->Horde().squadCount; ++I) Run->SeenSquads.Add(Siege->Horde().squads[I].id);
        Run->SeedBefore = Siege->RunSeed;
        Next(Now, 12); return;
    }
    case 12:
    {
        // Nobody is at the controls, so the fixture keeps the survivor on its feet until the peak has
        // closed the ring; the damage it takes meanwhile is the stress that brings the peak.
        Siege->UseMedkit(Pawn);
        const lc::SiegeHorde& Horde = Siege->Horde();
        for (int32 I = 0; I < Horde.squadCount; ++I)
        {
            const lc::SiegeSquad& Squad = Horde.squads[I]; if (Run->SeenSquads.Contains(Squad.id)) continue;
            Run->SeenSquads.Add(Squad.id);
            // Fair: at walking distance, outside the escape, and behind something the survivor cannot see through.
            const FVector Where = Siege->CellToWorld(Squad.x, Squad.y, 110.0); const double Metres = FVector::Dist(Where, Pawn->GetActorLocation()) / 100.0;
            FHitResult Hit; FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerCityfallAudit), true, Pawn);
            const bool bSeen = !World->LineTraceSingleByChannel(Hit, Pawn->GetPawnViewLocation(), Where, ECC_Visibility, Query) && Metres * 100.0 < S.Weather.visibilityCm[Siege->Weather];
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT SPAWN id=%u kind=%s metres=%.0f field=%d sector=%d escape=%d seen=%d"), Squad.id, VoyagerSiege::MonsterName(Squad.kind), Metres, Siege->FieldAt(Squad.x, Squad.y), int32(Squad.sector), Horde.escapeSector, bSeen ? 1 : 0);
            if (World->GetNetMode() != NM_ListenServer && (bSeen || Metres < 30.0)) { Fail(TEXT("DIRECTOR_SPAWNS_FAR_AND_OUT_OF_SIGHT")); return; }
            if (Siege->FieldAt(Squad.x, Squad.y) < S.Director.spawnMinCells || int32(Squad.sector) == Horde.escapeSector) { Fail(TEXT("DIRECTOR_SPAWNS_FAR_AND_OUT_OF_SIGHT")); return; }
            ++Run->FairSpawns;
        }
        if (Siege->Phase == uint8(lc::SiegePhase::Peak)) { Run->bPeak = true; Run->MinRing = FMath::Min(Run->MinRing, int32(Siege->RingMetres)); }
        const bool bArrived = Siege->Monsters().Num() > 0;
        if (Run->FairSpawns >= 3 && Run->bPeak && Run->MinRing <= S.Director.ringEndCells * S.CellCm / 100 + 8 && bArrived)
        {
            Pass(TEXT("DIRECTOR_SPAWNS_FAR_AND_OUT_OF_SIGHT")); Pass(TEXT("PEAK_CLOSES_THE_RING")); Pass(TEXT("THE_HORDE_REACHES_THE_SURVIVOR"));
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT DIRECTOR spawns=%d min_ring_m=%d close=%d alive=%d after_s=%.0f"), Run->FairSpawns, Run->MinRing, Siege->Monsters().Num(), int32(Siege->HordeAlive), Elapsed);
            Next(Now, 13); return;
        }
        if (Elapsed > 150.0) Fail(!Run->bPeak ? TEXT("PEAK_CLOSES_THE_RING") : bArrived ? TEXT("DIRECTOR_SPAWNS_FAR_AND_OUT_OF_SIGHT") : TEXT("THE_HORDE_REACHES_THE_SURVIVOR"));
        return;
    }
    case 13:
    {
        // Left to the horde, the survivor goes down; with nobody standing the run is lost and starts over.
        Me = Siege->SurvivorFor(PC->PlayerState);
        if (Run->Attempts == 0)
        {
            if (Me->Life == 0 && Elapsed > 8.0) Pawn->TakeDamage(1000.f, FDamageEvent(), nullptr, nullptr);             // a peer may be drawing them off
            if (Me->Life == 0) { if (Elapsed > 60.0) Fail(TEXT("SURVIVOR_GOES_DOWN_AT_ZERO_HEALTH")); return; }
            if (Me->HealthCp != 0 || !Siege->IsDowned(PC->PlayerState)) { Fail(TEXT("SURVIVOR_GOES_DOWN_AT_ZERO_HEALTH")); return; }
            Pass(TEXT("SURVIVOR_GOES_DOWN_AT_ZERO_HEALTH")); Run->Attempts = 1; Run->StageStarted = Now; return;
        }
        if (World->GetNetMode() == NM_ListenServer) { Next(Now, 14); return; }                                            // the peer still stands
        if (Siege->RunSeed == Run->SeedBefore) { if (Elapsed > 40.0) Fail(TEXT("LOST_RUN_STARTS_OVER")); return; }
        if (Me->Life != 0 || Me->HealthCp != S.Vitals.maxHealthCp || Siege->Monsters().Num() != 0) { if (Elapsed > 45.0) Fail(TEXT("LOST_RUN_STARTS_OVER")); return; }
        Pass(TEXT("LOST_RUN_STARTS_OVER"));
        Next(Now, 14); return;
    }
    case 14:
    {
        const AVoyagerCityfall::FCosts& C = Siege->Costs();
        const double Director = C.Ticks ? C.DirectorMs / C.Ticks : 0, Field = C.Fields ? C.FieldMs / C.Fields : 0, Monsters = C.MonsterFrames ? C.MonstersMs / C.MonsterFrames : 0;
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL COST director_ms=%.3f worst=%.3f ticks=%d field_ms=%.3f worst=%.3f fields=%d monsters_ms=%.3f worst=%.3f frames=%d materialise_ms_each=%.3f worst_tick=%.3f bodies=%d shots=%d rejected=%d killed=%d"),
            Director, C.WorstDirectorMs, C.Ticks, Field, C.WorstFieldMs, C.Fields, Monsters, C.WorstMonstersMs, C.MonsterFrames, C.Materialised ? C.MaterialiseMs / C.Materialised : 0.0, C.WorstMaterialiseMs, C.Materialised, C.Shots, C.RejectedShots, Siege->HordeKilled);
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL COST CF2 cache_ms_each=%.3f worst_tick=%.3f caches=%d wall_strike_ms=%.3f worst=%.3f present_and_emit_worst=%.3f strikes=%d restart_worst_ms=%.3f weather_ms=%.3f worst=%.3f lightning_worst_ms=%.3f"),
            C.CachesBuilt ? C.CacheMs / C.CachesBuilt : 0.0, C.WorstCacheMs, C.CachesBuilt, C.BreachStrikes ? C.BreachMs / C.BreachStrikes : 0.0, C.WorstBreachMs, C.WorstBreachPresentMs, C.BreachStrikes, C.WorstRestartMs, C.WeatherFrames ? C.WeatherMs / C.WeatherFrames : 0.0, C.WorstWeatherMs, C.WorstStrikeMs);
        // A wall strike is the destruction rule at work (D-046): its present-and-emit answers to that audit's own 5.6 ms
        // first-hit gate, measured the same way; the whole call is reported beside it.
        // First budgets (CLAUDE.md section 4): the director inside the law slice of a tick, the field and the monsters inside
        // a millisecond or two, and a tick that builds bodies inside the 4 ms stream-and-remesh spike cap.
        if (Director > .3 || C.WorstDirectorMs > 1.5 || Field > 1.0 || C.WorstFieldMs > 2.0 || Monsters > 1.5 || C.WorstMonstersMs > 4.0 || C.WorstMaterialiseMs > 4.0 || C.WorstCacheMs > 4.0 ||
            (C.WeatherFrames ? C.WeatherMs / C.WeatherFrames : 0.0) > .5 || C.WorstWeatherMs > 2.0) { Fail(TEXT("DIRECTOR_FIELD_AND_MONSTERS_WITHIN_BUDGET")); return; }
        Pass(TEXT("DIRECTOR_FIELD_AND_MONSTERS_WITHIN_BUDGET"));
        // The two one-off costs answer to the frame's 5.6 ms headroom. A rendered editor shares its game thread with the
        // editor's own rendering, so there they are reported; headless and packaged runs gate them.
        if (GIsEditor && FApp::CanEverRender()) { UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT one-off costs reported, not gated, in a rendered editor")); }
        else
        {
            if (C.WorstBreachPresentMs > 5.6 || C.WorstRestartMs > 5.6) { Fail(TEXT("WALL_STRIKE_AND_RESTART_WITHIN_FRAME_HEADROOM")); return; }
            Pass(TEXT("WALL_STRIKE_AND_RESTART_WITHIN_FRAME_HEADROOM"));
        }
        Run->Finished = true;
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL AUDIT COMPLETE PASS checks=%d seconds=%.2f"), Run->Checks, Now - Run->Started);
        FPlatformMisc::RequestExit(false); return;
    }
    }
}
struct FHook { FHook() { FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick); } } Hook;
}
