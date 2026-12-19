#include "VoyagerCityfall.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerDestruction.h"
#include "VoyagerBreakage.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Net/UnrealNetwork.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeExit.h"

// ---------------------------------------------------------------- settings
namespace VoyagerSiege
{
namespace
{
    using FJson = TSharedPtr<FJsonObject>;
    bool Number(const FJson& Object, const TCHAR* Key, double& Out)
    {
        double Value = 0;
        if (!Object.IsValid() || !Object->TryGetNumberField(Key, Value) || !FMath::IsFinite(Value)) return false;
        Out = Value; return true;
    }
    void Int(const FJson& Object, const TCHAR* Key, int32& Field, double Scale = 1.0)
    {
        double Value = 0;
        if (Number(Object, Key, Value)) Field = int32(FMath::Clamp(FMath::RoundToDouble(Value * Scale), -2.0e9, 2.0e9));
    }
    FJson Child(const FJson& Object, const TCHAR* Key)
    {
        const TSharedPtr<FJsonObject>* Found = nullptr;
        return Object.IsValid() && Object->TryGetObjectField(Key, Found) && Found ? *Found : FJson();
    }
    void DamageType(const FJson& Object, const TCHAR* Key, lc::SiegeDamage& Field)
    {
        FString Text;
        if (!Object.IsValid() || !Object->TryGetStringField(Key, Text)) return;
        if (Text == TEXT("kinetic")) Field = lc::SiegeDamage::Kinetic;
        else if (Text == TEXT("acid")) Field = lc::SiegeDamage::Acid;
        else if (Text == TEXT("electric")) Field = lc::SiegeDamage::Electric;
        else if (Text == TEXT("impact")) Field = lc::SiegeDamage::Impact;
    }
    const TCHAR* WeaponKeys[lc::SiegeWeaponCount] = {TEXT("pistol"), TEXT("shotgun"), TEXT("smg"), TEXT("rifle"), TEXT("arc_rifle"), TEXT("cryo"), TEXT("launcher"), TEXT("rail")};
    const TCHAR* MonsterKeys[lc::SiegeMonsterCount] = {TEXT("ravager"), TEXT("stalker"), TEXT("breacher"), TEXT("corroder"), TEXT("screecher"), TEXT("tempest"), TEXT("colossus")};
    const TCHAR* WeatherKeys[lc::SiegeWeatherCount] = {TEXT("clear"), TEXT("rain"), TEXT("fog"), TEXT("storm"), TEXT("acid_rain")};

    // The core's director defaults are in 8 m cells; the host's arena is finer, so every
    // distance is restated in metres here and converted once the cell size is known.
    struct FDirectorMetres
    {
        double SpawnMin = 40, SpawnMax = 176, Despawn = 260, Close = 40, Mid = 136, TierSlack = 8, RingStart = 96, RingEnd = 8, RangedRing = 16, Hasten = 48;
        double Calm = 15, BuildUpMax = 75, Peak = 25, Relax = 20, StageSeconds = 180, EscapeHold = 30, StrikeNear = 48;
    };
    FSettings Load()
    {
        FSettings S;
        for (int32 W = 0; W < lc::SiegeWeaponCount; ++W) S.Weapons[W] = lc::DefaultSiegeWeapon(lc::SiegeWeapon(W));
        FDirectorMetres M;
        FString Text; FJson Root;
        const bool bLoaded = FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("CityData/siege.json"))) &&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid();
        if (!bLoaded) UE_LOG(LogTemp, Warning, TEXT("VOYAGER CITYFALL using the core's defaults: siege.json unavailable"));
        const FJson ArenaJson = Child(Root, TEXT("arena")), Gore = Child(Root, TEXT("gore")), Vitals = Child(Root, TEXT("vitals"));
        Int(ArenaJson, TEXT("cell_m"), S.CellCm, 100.0); Int(ArenaJson, TEXT("cells"), S.ArenaCells);
        Int(ArenaJson, TEXT("max_close_monsters"), S.MaxCloseMonsters); Int(ArenaJson, TEXT("max_corpses"), S.MaxCorpses);
        double Value = 0;
        if (Number(ArenaJson, TEXT("corpse_seconds"), Value)) S.CorpseSeconds = float(FMath::Clamp(Value, 1.0, 120.0));
        if (Number(ArenaJson, TEXT("field_seconds"), Value)) S.FieldSeconds = float(FMath::Clamp(Value, .05, 2.0));
        if (Number(ArenaJson, TEXT("fire_tolerance_ms"), Value)) S.FireToleranceMs = float(FMath::Clamp(Value, 0.0, 250.0));
        S.CellCm = FMath::Clamp(S.CellCm, 200, 1000); S.ArenaCells = FMath::Clamp(S.ArenaCells, 32, lc::SiegeMaxGridSide);
        S.MaxCloseMonsters = FMath::Clamp(S.MaxCloseMonsters, 1, 200); S.MaxCorpses = FMath::Clamp(S.MaxCorpses, 0, 100);
        Int(Gore, TEXT("max_splats"), S.MaxSplats); Int(Gore, TEXT("max_droplets"), S.MaxDroplets); Int(Gore, TEXT("max_fragments"), S.MaxFragments);
        S.MaxSplats = FMath::Clamp(S.MaxSplats, 0, 600); S.MaxDroplets = FMath::Clamp(S.MaxDroplets, 0, 1000); S.MaxFragments = FMath::Clamp(S.MaxFragments, 0, 200);

        lc::SiegeVitalsRules V = S.Vitals;
        Int(Vitals, TEXT("max_shield"), V.maxShieldCp, 100.0); Int(Vitals, TEXT("max_health"), V.maxHealthCp, 100.0);
        Int(Vitals, TEXT("regen_delay_seconds"), V.regenDelayTicks, lc::SiegeTicksPerSecond); Int(Vitals, TEXT("regen_per_second"), V.regenCpPerTick, 100.0 / lc::SiegeTicksPerSecond);
        Int(Vitals, TEXT("bleed_out_seconds"), V.bleedOutTicks, lc::SiegeTicksPerSecond); Int(Vitals, TEXT("revive_seconds"), V.reviveTicks, lc::SiegeTicksPerSecond);
        Int(Vitals, TEXT("revive_health"), V.reviveHealthCp, 100.0); Int(Vitals, TEXT("acid_seconds"), V.acidTicks, lc::SiegeTicksPerSecond);
        Int(Vitals, TEXT("acid_per_second"), V.acidCpPerTick, 100.0 / lc::SiegeTicksPerSecond); Int(Vitals, TEXT("stagger_damage"), V.staggerCp, 100.0);
        if (Number(Vitals, TEXT("medkit_heal"), Value)) S.MedkitHeal = float(FMath::Clamp(Value, 1.0, 1000.0));
        const FJson LootJson = Child(Root, TEXT("loot"));
        lc::SiegeLootRules Loot = S.Loot;
        Int(LootJson, TEXT("weapon_chance"), Loot.weaponPermille, 1000.0); Int(LootJson, TEXT("rounds_weight"), Loot.roundsWeight); Int(LootJson, TEXT("medkit_weight"), Loot.medkitWeight);
        Int(LootJson, TEXT("shield_weight"), Loot.shieldWeight); Int(LootJson, TEXT("rounds_magazines"), Loot.roundsMagazines);
        if (lc::ValidSiegeLootRules(Loot)) S.Loot = Loot; else { UE_LOG(LogTemp, Error, TEXT("VOYAGER CITYFALL siege.json loot rejected; defaults kept")); }
        Int(LootJson, TEXT("start_caches"), S.StartCaches); Int(LootJson, TEXT("stage_caches"), S.StageCaches);
        S.StartCaches = FMath::Clamp(S.StartCaches, 0, 60); S.StageCaches = FMath::Clamp(S.StageCaches, 0, 60);
        const FJson Abilities = Child(Root, TEXT("abilities"));
        if (Number(Abilities, TEXT("pool_seconds"), Value)) S.PoolSeconds = float(FMath::Clamp(Value, 1.0, 60.0));
        if (Number(Abilities, TEXT("pool_radius_m"), Value)) S.PoolRadiusCm = float(FMath::Clamp(Value, .5, 10.0) * 100.0);
        if (Number(Abilities, TEXT("pool_delay_seconds"), Value)) S.PoolDelaySeconds = float(FMath::Clamp(Value, 0.0, 5.0));
        if (Number(Abilities, TEXT("mark_seconds"), Value)) S.MarkSeconds = float(FMath::Clamp(Value, 1.0, 60.0));
        const FJson Shown = Child(Root, TEXT("weather_presentation"));
        Int(Shown, TEXT("rain_streaks"), S.RainStreaks); S.RainStreaks = FMath::Clamp(S.RainStreaks, 0, 1200);
        if (Number(Shown, TEXT("rain_radius_m"), Value)) S.RainRadiusCm = float(FMath::Clamp(Value, 3.0, 60.0) * 100.0);
        if (Number(Shown, TEXT("rain_height_m"), Value)) S.RainHeightCm = float(FMath::Clamp(Value, 3.0, 40.0) * 100.0);
        if (Number(Shown, TEXT("mist_seconds"), Value)) S.MistSeconds = float(FMath::Clamp(Value, .2, 60.0));
        if (Number(Shown, TEXT("flash_seconds"), Value)) S.FlashSeconds = float(FMath::Clamp(Value, .05, 3.0));
        if (Number(Shown, TEXT("flash_candelas"), Value)) S.FlashIntensity = float(FMath::Clamp(Value, 0.0, 1.0e8));
        Int(Abilities, TEXT("max_pools"), S.MaxPools); S.MaxPools = FMath::Clamp(S.MaxPools, 0, 24);
        if (lc::ValidSiegeVitalsRules(V)) S.Vitals = V; else { UE_LOG(LogTemp, Error, TEXT("VOYAGER CITYFALL siege.json vitals rejected; defaults kept")); }

        const FJson Weapons = Child(Root, TEXT("weapons"));
        for (int32 W = 0; W < lc::SiegeWeaponCount; ++W)
        {
            const FJson Row = Child(Weapons, WeaponKeys[W]); if (!Row.IsValid()) continue;
            lc::SiegeWeaponRule R = S.Weapons[W];
            Int(Row, TEXT("damage"), R.damageCp, 100.0); Int(Row, TEXT("pellets"), R.pellets); Int(Row, TEXT("interval_ms"), R.intervalMs); Int(Row, TEXT("magazine"), R.magazine);
            Int(Row, TEXT("reload_ms"), R.reloadMs); Int(Row, TEXT("range_m"), R.rangeCm, 100.0); Int(Row, TEXT("falloff_start_m"), R.falloffStartCm, 100.0);
            Int(Row, TEXT("spread_mrad"), R.spreadMilliRad); DamageType(Row, TEXT("type"), R.type);
            Int(Row, TEXT("head_multiplier"), R.headPermille, 1000.0); Int(Row, TEXT("limb_multiplier"), R.limbPermille, 1000.0); Int(Row, TEXT("armour_pierce"), R.piercePermille, 1000.0);
            Int(Row, TEXT("stagger"), R.staggerCp, 100.0); Int(Row, TEXT("structure_damage"), R.structureDamage); Int(Row, TEXT("blast_radius_m"), R.blastRadiusCm, 100.0);
            Int(Row, TEXT("chain_targets"), R.chainTargets); Int(Row, TEXT("slow"), R.slowPermille, 1000.0); Int(Row, TEXT("reserve_max"), R.reserveMax); Int(Row, TEXT("stage"), R.stage);
            if (lc::ValidSiegeWeaponRule(R)) S.Weapons[W] = R; else { UE_LOG(LogTemp, Error, TEXT("VOYAGER CITYFALL siege.json weapon %s rejected; default kept"), WeaponKeys[W]); }
        }
        const FJson Monsters = Child(Root, TEXT("monsters"));
        for (int32 K = 0; K < lc::SiegeMonsterCount; ++K)
        {
            const FJson Row = Child(Monsters, MonsterKeys[K]); if (!Row.IsValid()) continue;
            lc::SiegeMonsterRule R = S.Director.monsters[K];
            Int(Row, TEXT("health"), R.healthCp, 100.0); Int(Row, TEXT("speed_m_s"), R.speedCmS, 100.0); Int(Row, TEXT("attack"), R.attackCp, 100.0);
            Int(Row, TEXT("attack_interval_ms"), R.attackIntervalMs); Int(Row, TEXT("attack_range_m"), R.attackRangeCm, 100.0); DamageType(Row, TEXT("attack_type"), R.attackType);
            Int(Row, TEXT("armour"), R.armourPermille, 1000.0); Int(Row, TEXT("head_burst"), R.headBurstCp, 100.0); Int(Row, TEXT("squad_size"), R.squadSize);
            Int(Row, TEXT("weight"), R.weight); Int(Row, TEXT("stage"), R.stage); Int(Row, TEXT("max_squads"), R.maxSquads);
            Int(Row, TEXT("ability_range_m"), R.abilityRangeCm, 100.0); Int(Row, TEXT("ability_cooldown_ms"), R.abilityCooldownMs); Int(Row, TEXT("ability_damage"), R.abilityCp, 100.0);
            Int(Row, TEXT("structure_damage"), R.structureDamage);
            if (lc::ValidSiegeMonsterRule(R)) S.Director.monsters[K] = R; else { UE_LOG(LogTemp, Error, TEXT("VOYAGER CITYFALL siege.json monster %s rejected; default kept"), MonsterKeys[K]); }
        }
        const FJson Director = Child(Root, TEXT("director"));
        lc::SiegeDirectorRules D = S.Director;
        Int(Director, TEXT("max_squads"), D.maxSquads); Int(Director, TEXT("alive_cap_base"), D.aliveCapBase); Int(Director, TEXT("alive_cap_per_player"), D.aliveCapPerPlayer);
        Int(Director, TEXT("alive_cap_per_stage"), D.aliveCapPerStage); Int(Director, TEXT("alive_cap_max"), D.aliveCapMax); Int(Director, TEXT("peak_intensity"), D.peakIntensity, 1000.0);
        Int(Director, TEXT("max_stage"), D.maxStage); Int(Director, TEXT("hasten_multiplier"), D.hastenPermille, 1000.0);
        Number(Director, TEXT("spawn_min_m"), M.SpawnMin); Number(Director, TEXT("spawn_max_m"), M.SpawnMax); Number(Director, TEXT("despawn_m"), M.Despawn);
        Number(Director, TEXT("close_m"), M.Close); Number(Director, TEXT("mid_m"), M.Mid); Number(Director, TEXT("tier_slack_m"), M.TierSlack);
        Number(Director, TEXT("ring_start_m"), M.RingStart); Number(Director, TEXT("ring_end_m"), M.RingEnd); Number(Director, TEXT("ranged_ring_m"), M.RangedRing); Number(Director, TEXT("hasten_m"), M.Hasten);
        Number(Director, TEXT("calm_seconds"), M.Calm); Number(Director, TEXT("build_up_max_seconds"), M.BuildUpMax); Number(Director, TEXT("peak_seconds"), M.Peak); Number(Director, TEXT("relax_seconds"), M.Relax);
        Number(Director, TEXT("stage_seconds"), M.StageSeconds); Number(Director, TEXT("escape_hold_seconds"), M.EscapeHold);
        auto Cells = [&](double Metres) { return FMath::Max(0, FMath::RoundToInt(Metres * 100.0 / S.CellCm)); };
        auto Ticks = [](double Seconds) { return FMath::Max(0, FMath::RoundToInt(Seconds * lc::SiegeTicksPerSecond)); };
        D.spawnMinCells = Cells(M.SpawnMin); D.spawnMaxCells = Cells(M.SpawnMax); D.despawnCells = Cells(M.Despawn); D.closeCells = Cells(M.Close); D.midCells = Cells(M.Mid);
        D.tierSlackCells = Cells(M.TierSlack); D.ringStartCells = Cells(M.RingStart); D.ringEndCells = Cells(M.RingEnd); D.rangedRingCells = Cells(M.RangedRing); D.hastenCells = Cells(M.Hasten);
        D.calmTicks = Ticks(M.Calm); D.buildUpMaxTicks = Ticks(M.BuildUpMax); D.peakTicks = Ticks(M.Peak); D.relaxTicks = Ticks(M.Relax); D.stageTicks = Ticks(M.StageSeconds); D.escapeHoldTicks = Ticks(M.EscapeHold);
        D.flankGiveUpSteps = FMath::Max(1, 32000 / S.CellCm);
        if (lc::ValidSiegeDirectorRules(D)) S.Director = D;
        else
        {
            UE_LOG(LogTemp, Error, TEXT("VOYAGER CITYFALL siege.json director rejected; defaults restated for the arena's cells"));
            FDirectorMetres Def; lc::SiegeDirectorRules R;
            for (int32 K = 0; K < lc::SiegeMonsterCount; ++K) R.monsters[K] = S.Director.monsters[K];
            R.spawnMinCells = Cells(Def.SpawnMin); R.spawnMaxCells = Cells(Def.SpawnMax); R.despawnCells = Cells(Def.Despawn); R.closeCells = Cells(Def.Close); R.midCells = Cells(Def.Mid);
            R.tierSlackCells = Cells(Def.TierSlack); R.ringStartCells = Cells(Def.RingStart); R.ringEndCells = Cells(Def.RingEnd); R.rangedRingCells = Cells(Def.RangedRing); R.hastenCells = Cells(Def.Hasten);
            S.Director = R;
        }
        const FJson WeatherJson = Child(Root, TEXT("weather"));
        lc::SiegeWeatherRules Wr = S.Weather;
        for (int32 K = 0; K < lc::SiegeWeatherCount; ++K)
        {
            const FJson Row = Child(WeatherJson, WeatherKeys[K]); if (!Row.IsValid()) continue;
            Int(Row, TEXT("min_seconds"), Wr.minTicks[K], lc::SiegeTicksPerSecond); Int(Row, TEXT("max_seconds"), Wr.maxTicks[K], lc::SiegeTicksPerSecond);
            Int(Row, TEXT("visibility_m"), Wr.visibilityCm[K], 100.0); Int(Row, TEXT("shield_regen"), Wr.shieldRegenPermille[K], 1000.0);
            Int(Row, TEXT("monster_speed"), Wr.monsterSpeedPermille[K], 1000.0); Int(Row, TEXT("weight"), Wr.weight[K]); Int(Row, TEXT("stage"), Wr.stage[K]);
        }
        Int(WeatherJson, TEXT("strike_min_seconds"), Wr.strikeMinTicks, lc::SiegeTicksPerSecond); Int(WeatherJson, TEXT("strike_max_seconds"), Wr.strikeMaxTicks, lc::SiegeTicksPerSecond);
        Number(WeatherJson, TEXT("strike_near_m"), M.StrikeNear); Wr.strikeNearCells = FMath::Max(1, Cells(M.StrikeNear));
        Int(WeatherJson, TEXT("strike_damage"), Wr.strikeCp, 100.0); Int(WeatherJson, TEXT("strike_radius_m"), Wr.strikeRadiusCm, 100.0);
        Int(WeatherJson, TEXT("strike_structure_damage"), Wr.strikeStructureDamage); Int(WeatherJson, TEXT("acid_per_second"), Wr.acidCpPerTick, 100.0 / lc::SiegeTicksPerSecond);
        if (lc::ValidSiegeWeatherRules(Wr)) S.Weather = Wr; else { UE_LOG(LogTemp, Error, TEXT("VOYAGER CITYFALL siege.json weather rejected; defaults kept")); }
        return S;
    }
}
const FSettings& Settings() { static const FSettings Value = Load(); return Value; }
const TCHAR* WeaponName(lc::SiegeWeapon Weapon)
{
    static const TCHAR* Names[lc::SiegeWeaponCount] = {TEXT("SERVICE PISTOL"), TEXT("PUMP SHOTGUN"), TEXT("SMG"), TEXT("ASSAULT RIFLE"), TEXT("ARC RIFLE"), TEXT("CRYO PROJECTOR"), TEXT("GRENADE LAUNCHER"), TEXT("RAIL CANNON")};
    const int32 Index = int32(Weapon); return Index >= 0 && Index < lc::SiegeWeaponCount ? Names[Index] : TEXT("UNKNOWN");
}
const TCHAR* MonsterName(lc::SiegeMonster Kind)
{
    static const TCHAR* Names[lc::SiegeMonsterCount] = {TEXT("Ravager"), TEXT("Stalker"), TEXT("Breacher"), TEXT("Corroder"), TEXT("Screecher"), TEXT("Tempest"), TEXT("Colossus")};
    const int32 Index = int32(Kind); return Index >= 0 && Index < lc::SiegeMonsterCount ? Names[Index] : TEXT("Unknown");
}
const TCHAR* WeatherName(lc::SiegeWeather Weather)
{
    static const TCHAR* Names[lc::SiegeWeatherCount] = {TEXT("CLEAR"), TEXT("RAIN"), TEXT("FOG"), TEXT("STORM"), TEXT("ACID RAIN")};
    const int32 Index = int32(Weather); return Index >= 0 && Index < lc::SiegeWeatherCount ? Names[Index] : TEXT("CLEAR");
}
const TCHAR* PhaseName(lc::SiegePhase Phase)
{
    static const TCHAR* Names[4] = {TEXT("CALM"), TEXT("BUILD-UP"), TEXT("PEAK"), TEXT("RELAX")};
    return Names[FMath::Clamp(int32(Phase), 0, 3)];
}
const TCHAR* SectorName(int32 Sector)
{
    static const TCHAR* Names[lc::SiegeSectors] = {TEXT("AHEAD"), TEXT("AHEAD-RIGHT"), TEXT("RIGHT"), TEXT("BEHIND-RIGHT"), TEXT("BEHIND"), TEXT("BEHIND-LEFT"), TEXT("LEFT"), TEXT("AHEAD-LEFT")};
    return Names[((Sector % lc::SiegeSectors) + lc::SiegeSectors) % lc::SiegeSectors];
}
bool IsRequested()
{
    return FParse::Param(FCommandLine::Get(), TEXT("VoyagerCityfall")) || FParse::Param(FCommandLine::Get(), TEXT("VoyagerCityfallAudit"));
}
}

namespace
{
    constexpr double HashCellCm = 200.0;
    uint64 HashKey(int32 X, int32 Y) { return (uint64(uint32(X)) << 32) | uint64(uint32(Y)); }
    constexpr double ArenaHalfLimitCm = 28900.; // Outer ridge and a verge, short of the channel.
}

// ---------------------------------------------------------------- the director
AVoyagerCityfall::AVoyagerCityfall()
{
    PrimaryActorTick.bCanEverTick = true; bReplicates = true; bAlwaysRelevant = true;
    SetReplicateMovement(false); SetNetUpdateFrequency(10.f);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("CityfallRoot")));
}
namespace { TWeakObjectPtr<AVoyagerCityfall> GCityfall; }
AVoyagerCityfall* AVoyagerCityfall::Find(const UWorld* World)
{
    // One director per process world; it registers itself, so asking costs a pointer compare.
    AVoyagerCityfall* Instance = GCityfall.Get();
    return Instance && Instance->GetWorld() == World ? Instance : nullptr;
}
void AVoyagerCityfall::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerCityfall, Phase); DOREPLIFETIME(AVoyagerCityfall, Stage); DOREPLIFETIME(AVoyagerCityfall, Weather); DOREPLIFETIME(AVoyagerCityfall, EscapeSector);
    DOREPLIFETIME(AVoyagerCityfall, RingMetres); DOREPLIFETIME(AVoyagerCityfall, HordeAlive); DOREPLIFETIME(AVoyagerCityfall, CloseMonsters); DOREPLIFETIME(AVoyagerCityfall, HordeKilled);
    DOREPLIFETIME(AVoyagerCityfall, RunSeed); DOREPLIFETIME(AVoyagerCityfall, RunState); DOREPLIFETIME(AVoyagerCityfall, Survivors);
    DOREPLIFETIME(AVoyagerCityfall, Pools); DOREPLIFETIME(AVoyagerCityfall, MarkedPlayer); DOREPLIFETIME(AVoyagerCityfall, MarkedUntil);
    DOREPLIFETIME(AVoyagerCityfall, FrameOrigin); DOREPLIFETIME(AVoyagerCityfall, FrameForward); DOREPLIFETIME(AVoyagerCityfall, FrameRight);
}
void AVoyagerCityfall::BeginPlay()
{
    Super::BeginPlay();
    GCityfall = this;
    if (GetNetMode() != NM_DedicatedServer) { BuildGorePools(); BuildWeather(); }
    if (HasAuthority())
    {
        int32 Seed = 1; if (!FParse::Value(FCommandLine::Get(), TEXT("VoyagerCityfallSeed="), Seed)) Seed = int32(FDateTime::UtcNow().GetTicks() % 1000000) + 1;
        RunSeed = Seed;
    }
}
lc::SiegeArena AVoyagerCityfall::Arena() const
{
    lc::SiegeArena A; A.width = Side; A.height = Side; A.cellCm = VoyagerSiege::Settings().CellCm;
    A.blocked = std::span<const lc::u8>(Blocked.GetData(), static_cast<std::size_t>(Blocked.Num()));
    return A;
}
void AVoyagerCityfall::BakeArena()
{
    const auto* State = GetWorld()->GetGameState<AVoyagerState>(); if (!State) return;
    const double Started = FPlatformTime::Seconds();
    System = State->SystemSeed; Planet = State->PlanetIndex;
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    Side = S.ArenaCells;
    const FVector Origin = AVoyagerSettlement::StreetPoint(System, Planet, 0, 4, 4, 0);
    const FVector Up = Voyager::SurfaceNormal(System, Planet, Origin);
    FrameOrigin = Origin;
    FrameForward = FVector::VectorPlaneProject(AVoyagerSettlement::StreetPoint(System, Planet, 0, 5, 4, 0) - Origin, Up).GetSafeNormal();
    FrameRight = FVector::VectorPlaneProject(AVoyagerSettlement::StreetPoint(System, Planet, 0, 4, 5, 0) - Origin, Up).GetSafeNormal();
    Blocked.Init(0, Side * Side); Field.Init(lc::SiegeUnreachable, Side * Side); Queue.Init(0, Side * Side);
    OpenCells = 0;
    for (int32 Y = 0; Y < Side; ++Y) for (int32 X = 0; X < Side; ++X)
    {
        const double LX = (X - Side * .5 + .5) * S.CellCm, LY = (Y - Side * .5 + .5) * S.CellCm;
        bool bBlocked = FMath::Abs(LX) > ArenaHalfLimitCm || FMath::Abs(LY) > ArenaHalfLimitCm;
        if (!bBlocked)
        {
            // A cell is a building's when its centre or any corner inset by a quarter stands in a footprint.
            static const double Probe[5][2] = {{0, 0}, {.3, .3}, {-.3, .3}, {.3, -.3}, {-.3, -.3}};
            for (const auto& P : Probe)
            {
                const FVector World = FrameOrigin + FrameForward * (LX + P[0] * S.CellCm) + FrameRight * (LY + P[1] * S.CellCm);
                if (AVoyagerSettlement::FindBuildingAt(System, Planet, 0, Voyager::IsCityPlanet(System,Planet)?GroundAt(World,520.):World) != INDEX_NONE) { bBlocked = true; break; }
            }
        }
        Blocked[Y * Side + X] = bBlocked ? 1 : 0; if (!bBlocked) ++OpenCells;
    }
    SetActorLocation(FrameOrigin);
    bArenaReady = true;
    UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL ARENA system=%d planet=%d side=%d cell_cm=%d open=%d blocked=%d bake_ms=%.1f"), System, Planet, Side, S.CellCm, OpenCells, Side * Side - OpenCells,
        (FPlatformTime::Seconds() - Started) * 1000.0);
}
bool AVoyagerCityfall::WorldToCell(const FVector& World, int32& X, int32& Y) const
{
    const double Cell = VoyagerSiege::Settings().CellCm; const FVector Delta = World - FrameOrigin;
    X = FMath::FloorToInt(FVector::DotProduct(Delta, FrameForward) / Cell + Side * .5); Y = FMath::FloorToInt(FVector::DotProduct(Delta, FrameRight) / Cell + Side * .5);
    return X >= 0 && Y >= 0 && X < Side && Y < Side;
}
FVector AVoyagerCityfall::CellToWorld(int32 X, int32 Y, double ClearanceCm) const
{
    const double Cell = VoyagerSiege::Settings().CellCm;
    return GroundAt(FrameOrigin + FrameForward * ((X - Side * .5 + .5) * Cell) + FrameRight * ((Y - Side * .5 + .5) * Cell), ClearanceCm);
}
bool AVoyagerCityfall::IsCellOpen(int32 X, int32 Y) const { return X >= 0 && Y >= 0 && X < Side && Y < Side && Blocked.IsValidIndex(Y * Side + X) && Blocked[Y * Side + X] == 0; }
int32 AVoyagerCityfall::FieldAt(int32 X, int32 Y) const { return X >= 0 && Y >= 0 && X < Side && Y < Side && Field.IsValidIndex(Y * Side + X) ? Field[Y * Side + X] : lc::SiegeUnreachable; }
FVector AVoyagerCityfall::GroundAt(const FVector& World, double ClearanceCm) const
{
    const FVector Up = Voyager::SurfaceNormal(System, Planet, World);
    return Voyager::SurfacePoint(System, Planet, Up, AVoyagerSettlement::WalkingClearance(System, Planet, 0, World) + ClearanceCm);
}

void AVoyagerCityfall::StartRun(int32 Seed)
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    for (int32 I = Actors.Num() - 1; I >= 0; --I) RetireMonster(I, false);
    for (AVoyagerMonster* Corpse : Corpses) if (IsValid(Corpse)) Corpse->Destroy();
    Corpses.Reset(); Materialised.Reset();
    for (AVoyagerSiegeCache* Cache : CacheActors) if (IsValid(Cache)) Cache->Destroy();
    CacheActors.Reset(); PendingCaches = 0; Pools.Reset(); MarkedPlayer = nullptr; MarkedUntil = 0; LootRng.Seed(lc::u64(Seed) * 6364136223846793005ull + 99); CacheRng.Seed(lc::u64(Seed) * 2862933555777941757ull + 7);
    PlaceCaches(S.StartCaches);
    lc::StartSiegeHorde(HordeState, lc::u64(Seed), S.Director);
    WeatherState = lc::SiegeWeatherState(); WeatherState.ticksLeft = S.Weather.minTicks[0]; WeatherRng.Seed(lc::u64(Seed) * 2654435761ull + 17);
    for (FSurvivorState& State : States)
    {
        State.Vitals = lc::FreshSiegeVitals(S.Vitals); State.Weapon = lc::SiegeWeapon::Pistol; State.Owned = 1; State.Kills = 0; State.Headshots = 0;
        for (int32 W = 0; W < lc::SiegeWeaponCount; ++W) State.Fire[W] = lc::FreshSiegeFireState(S.Weapons[W]);
    }
    RunSeed = Seed; RunState = 0; LostAt = 0;
    UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL RUN START seed=%d survivors=%d"), Seed, States.Num());
}
AVoyagerCityfall::FSurvivorState* AVoyagerCityfall::StateFor(const AController* Controller)
{
    if (!Controller) return nullptr;
    for (FSurvivorState& State : States) if (State.Controller.Get() == Controller) return &State;
    return nullptr;
}
const FVoyagerSiegeSurvivor* AVoyagerCityfall::SurvivorFor(const APlayerState* Player) const
{
    if (!Player) return nullptr;
    for (const FVoyagerSiegeSurvivor& Survivor : Survivors) if (Survivor.Player == Player) return &Survivor;
    return nullptr;
}
float AVoyagerCityfall::FireIntervalSeconds(const APlayerState* Player) const
{
    const FVoyagerSiegeSurvivor* Survivor = SurvivorFor(Player);
    const int32 Weapon = Survivor ? FMath::Clamp(int32(Survivor->Weapon), 0, lc::SiegeWeaponCount - 1) : 0;
    return VoyagerSiege::Settings().Weapons[Weapon].intervalMs / 1000.f;
}
bool AVoyagerCityfall::IsDowned(const APlayerState* Player) const { const FVoyagerSiegeSurvivor* S = SurvivorFor(Player); return S && S->Life != uint8(lc::SiegeLife::Alive); }

void AVoyagerCityfall::SyncSurvivors()
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    // Controllers come and go; a survivor's state lives as long as its controller.
    for (int32 I = States.Num() - 1; I >= 0; --I) if (!States[I].Controller.IsValid()) States.RemoveAt(I);
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        APlayerController* PC = It->Get(); if (!PC || !Cast<AVoyagerCharacter>(PC->GetPawn()) || StateFor(PC) || States.Num() >= lc::SiegeMaxPlayers) continue;
        FSurvivorState& State = States.AddDefaulted_GetRef(); State.Controller = PC; State.Vitals = lc::FreshSiegeVitals(S.Vitals);
        for (int32 W = 0; W < lc::SiegeWeaponCount; ++W) State.Fire[W] = lc::FreshSiegeFireState(S.Weapons[W]);
        State.LastFireClock = FPlatformTime::Seconds();
        if (auto* Explorer = Cast<AVoyagerCharacter>(PC->GetPawn())) { Explorer->bWeaponMode = true; Explorer->ForceNetUpdate(); }
        UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL SURVIVOR joined=%s pistol shield=%d health=%d"), *PC->GetName(), State.Vitals.shieldCp / 100, State.Vitals.healthCp / 100);
    }
    Players.SetNum(lc::SiegeMaxPlayers);
    for (int32 I = 0; I < lc::SiegeMaxPlayers; ++I)
    {
        lc::SiegePlayer& P = Players[I]; P = lc::SiegePlayer();
        if (!States.IsValidIndex(I) || States[I].Vitals.life == lc::SiegeLife::Dead) continue;
        const APawn* Pawn = States[I].Controller->GetPawn(); if (!Cast<AVoyagerCharacter>(Pawn)) continue;
        int32 X = 0, Y = 0; WorldToCell(Pawn->GetActorLocation(), X, Y);
        X = FMath::Clamp(X, 0, Side - 1); Y = FMath::Clamp(Y, 0, Side - 1);
        if (!IsCellOpen(X, Y))
        {
            P.indoorX = X; P.indoorY = Y;
            // Indoors the horde walks to the door; anywhere else blocked, to the nearest open cell.
            bool bFound = false; const int32 Building = AVoyagerSettlement::FindBuildingAt(System, Planet, 0, Pawn->GetActorLocation());
            FVoyagerBuildingInfo Info; int32 DX = 0, DY = 0;
            if (Building != INDEX_NONE && AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, Building, Info) && WorldToCell(Info.DoorOutside, DX, DY) && IsCellOpen(DX, DY)) { X = DX; Y = DY; bFound = true; }
            for (int32 R = 1; R <= 8 && !bFound; ++R) for (int32 OY = -R; OY <= R && !bFound; ++OY) for (int32 OX = -R; OX <= R && !bFound; ++OX)
                if ((FMath::Abs(OX) == R || FMath::Abs(OY) == R) && IsCellOpen(X + OX, Y + OY)) { X += OX; Y += OY; bFound = true; }
            if (!bFound) continue;
        }
        P.x = X; P.y = Y; P.active = true;
    }
}
void AVoyagerCityfall::RebuildField()
{
    const double Started = FPlatformTime::Seconds();
    lc::BuildSiegeField(Arena(), std::span<const lc::SiegePlayer>(Players.GetData(), static_cast<std::size_t>(Players.Num())),
        std::span<lc::i32>(Field.GetData(), static_cast<std::size_t>(Field.Num())), std::span<lc::i32>(Queue.GetData(), static_cast<std::size_t>(Queue.Num())));
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0; Cost.FieldMs += Ms; Cost.WorstFieldMs = FMath::Max(Cost.WorstFieldMs, Ms); ++Cost.Fields;
}
void AVoyagerCityfall::StepCore()
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const double Started = FPlatformTime::Seconds();
    const std::span<const lc::SiegePlayer> PlayerSpan(Players.GetData(), static_cast<std::size_t>(Players.Num()));
    const lc::SiegeArena A = Arena();
    const lc::SiegeWeatherStep WeatherStep = lc::StepSiegeWeather(WeatherState, S.Weather, WeatherRng, HordeState.stage, A, PlayerSpan);
    if (WeatherStep.changed) UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL WEATHER %s visibility_m=%d"), VoyagerSiege::WeatherName(WeatherState.kind), S.Weather.visibilityCm[int32(WeatherState.kind)] / 100);
    if (WeatherStep.strike) ApplyStrike(WeatherStep.at);
    const int32 WeatherIndex = int32(WeatherState.kind);
    // An audit's hold keeps the director in its calm, where nothing spawns; squads still move and tier.
    if (bHoldDirector) { HordeState.phase = lc::SiegePhase::Calm; HordeState.phaseTicks = 0; HordeState.stageTicks = 0; }
    {
        lc::SiegeEvent Events[24]; int32 Count = 0;
        lc::StepSiegeHorde(HordeState, S.Director, A, PlayerSpan, std::span<const lc::i32>(Field.GetData(), static_cast<std::size_t>(Field.Num())),
            S.Weather.visibilityCm[WeatherIndex], S.Weather.monsterSpeedPermille[WeatherIndex], std::span<lc::SiegeEvent>(Events, 24), Count);
        for (int32 E = 0; E < Count; ++E)
        {
            const lc::SiegeEvent& Event = Events[E];
            if (Event.kind == lc::SiegeEventKind::SquadSpawned)
            {
                UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL SQUAD id=%u kind=%s members=%d"), Event.id, VoyagerSiege::MonsterName(lc::SiegeMonster(Event.a)), Event.b);
            }
            else if (Event.kind == lc::SiegeEventKind::SquadRemoved)
            {
                for (int32 I = Actors.Num() - 1; I >= 0; --I) if (Actors[I] && Actors[I]->SquadId() == Event.id) RetireMonster(I, false);
                Materialised.Remove(Event.id);
            }
            else if (Event.kind == lc::SiegeEventKind::PhaseChanged)
            {
                UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL PHASE %s stage=%d alive=%d"), VoyagerSiege::PhaseName(lc::SiegePhase(Event.a)), Event.b, lc::SiegeAliveTotal(HordeState));
            }
            else if (Event.kind == lc::SiegeEventKind::StageChanged) { UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL STAGE %d"), Event.a); PlaceCaches(S.StageCaches); }
        }
    }
    // Acid on the ground burns whoever stands in it; spent pools go.
    const double ServerNow = ServerSeconds();
    for (int32 I = Pools.Num() - 1; I >= 0; --I) if (ServerNow > Pools[I].Until) Pools.RemoveAt(I);
    if (MarkedPlayer && ServerNow > MarkedUntil) MarkedPlayer = nullptr;
    // Vitals: regeneration by the weather's word, acid rain under open sky, bleeding and revives.
    int32 Standing = 0;
    for (FSurvivorState& State : States)
    {
        auto* Explorer = State.Controller.IsValid() ? Cast<AVoyagerCharacter>(State.Controller->GetPawn()) : nullptr;
        if (Explorer && WeatherState.kind == lc::SiegeWeather::AcidRain && State.Vitals.life == lc::SiegeLife::Alive)
        {
            int32 X = 0, Y = 0;
            if (WorldToCell(Explorer->GetActorLocation(), X, Y) && IsCellOpen(X, Y)) lc::ApplySiegeDamage(State.Vitals, S.Vitals, S.Weather.acidCpPerTick, lc::SiegeDamage::Kinetic);
        }
        if (Explorer && State.Vitals.life == lc::SiegeLife::Alive)
            for (const FVoyagerSiegePool& Pool : Pools)
                if (ServerNow >= Pool.ActiveAt && FVector::DistSquared(FVector(Pool.Location), Explorer->GetActorLocation()) < FMath::Square(S.PoolRadiusCm + 40.0))
                { lc::ApplySiegeDamage(State.Vitals, S.Vitals, FMath::Max(1, S.Director.monsters[int32(lc::SiegeMonster::Corroder)].abilityCp / lc::SiegeTicksPerSecond), lc::SiegeDamage::Acid); break; }
        // The held weapon's clock runs whether or not the trigger is pulled: reloads finish on time.
        {
            const double Clock = FPlatformTime::Seconds(); const int32 Held = int32(State.Weapon);
            lc::AdvanceSiegeFire(State.Fire[Held], S.Weapons[Held], int32(FMath::Min((Clock - State.LastFireClock) * 1000.0, 60000.0))); State.LastFireClock = Clock;
        }
        const lc::SiegeLife Before = State.Vitals.life;
        // A revive holds while the helper stands, within reach, and is not hit (a hit clears it).
        bool bHelped = false;
        if (State.Vitals.life == lc::SiegeLife::Downed && State.Reviver.IsValid() && Explorer)
        {
            const FSurvivorState* Helper = StateFor(State.Reviver.Get()); const APawn* HelperPawn = State.Reviver->GetPawn();
            bHelped = Helper && Helper->Vitals.life == lc::SiegeLife::Alive && HelperPawn && FVector::DistSquared(HelperPawn->GetActorLocation(), Explorer->GetActorLocation()) < FMath::Square(280.0);
        }
        if (!bHelped) State.Reviver = nullptr;
        lc::TickSiegeVitals(State.Vitals, S.Vitals, S.Weather.shieldRegenPermille[WeatherIndex], bHelped);
        if (Before != State.Vitals.life)
            UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL SURVIVOR %s life=%d"), State.Controller.IsValid() ? *State.Controller->GetName() : TEXT("gone"), int32(State.Vitals.life));
        if (State.Vitals.life == lc::SiegeLife::Alive) ++Standing;
        if (Explorer) { const float Health = State.Vitals.life == lc::SiegeLife::Alive ? FMath::Max(1.f, State.Vitals.healthCp / 100.f) : 0.f; if (!FMath::IsNearlyEqual(Explorer->Health, Health, .01f)) { Explorer->Health = Health; Explorer->ForceNetUpdate(); } }
    }
    if (States.Num() > 0 && Standing == 0 && RunState == 0) { RunState = 1; LostAt = GetWorld()->GetTimeSeconds(); UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL RUN LOST killed=%d stage=%d"), HordeState.killedTotal, HordeState.stage); }
    // A lost run starting over clears every body and crate once, behind the fallen-city card: timed apart from a tick.
    double RestartMs = 0;
    if (RunState == 1 && GetWorld()->GetTimeSeconds() - LostAt > 8.0) { const double Restart = FPlatformTime::Seconds(); StartRun(RunSeed + 1); RestartMs = (FPlatformTime::Seconds() - Restart) * 1000.0; Cost.WorstRestartMs = FMath::Max(Cost.WorstRestartMs, RestartMs); }
    Publish();
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0 - RestartMs; Cost.DirectorMs += Ms; Cost.WorstDirectorMs = FMath::Max(Cost.WorstDirectorMs, Ms); ++Cost.Ticks;
}
void AVoyagerCityfall::Publish()
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    Phase = uint8(HordeState.phase); Stage = uint8(HordeState.stage); Weather = uint8(WeatherState.kind); EscapeSector = uint8(HordeState.escapeSector);
    RingMetres = int16(HordeState.ringCells * S.CellCm / 100); HordeAlive = int16(FMath::Min(32000, lc::SiegeAliveTotal(HordeState))); CloseMonsters = int16(Actors.Num()); HordeKilled = HordeState.killedTotal;
    Survivors.SetNum(States.Num());
    for (int32 I = 0; I < States.Num(); ++I)
    {
        const FSurvivorState& State = States[I]; FVoyagerSiegeSurvivor& Out = Survivors[I];
        Out.Player = State.Controller.IsValid() ? State.Controller->PlayerState : nullptr;
        Out.ShieldCp = State.Vitals.shieldCp; Out.HealthCp = State.Vitals.healthCp; Out.Life = uint8(State.Vitals.life); Out.Weapon = uint8(State.Weapon); Out.Owned = State.Owned;
        const lc::SiegeFireState& Fire = State.Fire[int32(State.Weapon)];
        Out.Magazine = int16(Fire.magazine); Out.Reserve = int16(S.Weapons[int32(State.Weapon)].reserveMax < 0 ? -1 : Fire.reserve); Out.ReloadMs = int16(FMath::Min(32000, Fire.reloadMs));
        Out.BleedTicks = int16(State.Vitals.bleedTicks); Out.ReviveTicks = int16(State.Vitals.reviveTicks); Out.Kills = State.Kills; Out.Headshots = State.Headshots;
    }
}

// ---------------------------------------------------------------- squads into actors
uint32 AVoyagerCityfall::DebugSpawnSquad(lc::SiegeMonster Kind, const FVector& World, int32 Count)
{
    int32 X = 0, Y = 0;
    if (!HasAuthority() || !bArenaReady || !WorldToCell(World, X, Y) || !IsCellOpen(X, Y) || HordeState.squadCount >= lc::SiegeMaxSquads) return 0;
    lc::SiegeSquad& Squad = HordeState.squads[HordeState.squadCount++];
    Squad = lc::SiegeSquad(); Squad.id = HordeState.nextId++; Squad.kind = Kind; Squad.role = lc::SiegeRole::Front; Squad.x = lc::i16(X); Squad.y = lc::i16(Y); Squad.targetX = Squad.x; Squad.targetY = Squad.y;
    Squad.alive = FMath::Clamp(Count, 1, 64); HordeState.spawnedTotal += Squad.alive;
    return Squad.id;
}
void AVoyagerCityfall::MaterialiseSquads()
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    int32 Budget = 2;                                                  // bodies built per core tick
    for (int32 I = 0; I < HordeState.squadCount && Budget > 0; ++I)
    {
        const lc::SiegeSquad& Squad = HordeState.squads[I];
        if (Squad.tier != lc::SiegeTier::Close) continue;
        const bool CanBreach = Squad.kind == lc::SiegeMonster::Breacher || Squad.kind == lc::SiegeMonster::Colossus;
        int32& Living = Materialised.FindOrAdd(Squad.id);
        while (Living < Squad.alive && Actors.Num() < S.MaxCloseMonsters && Budget > 0)
        {
            FRandomStream Random(int32(Squad.id * 7919u + uint32(Living) * 104729u + uint32(RunSeed)));
            int32 X = Squad.x, Y = Squad.y;
            if(!CanBreach||Living>0)for (int32 Try = 0; Try < 8; ++Try) { const int32 TX = Squad.x + Random.RandRange(-2, 2), TY = Squad.y + Random.RandRange(-2, 2); if (IsCellOpen(TX, TY)) { X = TX; Y = TY; break; } }
            const double Cell = S.CellCm;
            const FVector Scatter=CanBreach&&Living==0?FVector::ZeroVector:
                (FrameForward*Random.FRandRange(-.35f,.35f)+FrameRight*Random.FRandRange(-.35f,.35f))*Cell;
            const FVector At = GroundAt(CellToWorld(X,Y)+Scatter,3.0);
            FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            AVoyagerMonster* Monster = GetWorld()->SpawnActor<AVoyagerMonster>(At, Voyager::TangentRotation(Voyager::SurfaceNormal(System, Planet, At), FrameForward), Params);
            if (!Monster) break;
            Monster->InitializeMonster(Squad.kind, Squad.id, Random.RandRange(1, 1 << 30));
            Actors.Add(Monster); ++Living; --Budget;
        }
    }
}
void AVoyagerCityfall::RetireMonster(int32 Index, bool bReturnToSquad)
{
    if (!Actors.IsValidIndex(Index)) return;
    if (AVoyagerMonster* Monster = Actors[Index])
    {
        if (int32* Living = Materialised.Find(Monster->SquadId())) *Living = FMath::Max(0, *Living - 1);
        if (!bReturnToSquad || Monster->IsAlive()) Monster->Destroy();
    }
    Actors.RemoveAtSwap(Index);
}
void AVoyagerCityfall::OnMonsterKilled(AVoyagerMonster* Monster, AController* Shooter, bool bHead)
{
    if (!Monster) return;
    lc::ReportSiegeKills(HordeState, Monster->SquadId(), 1);
    if (FSurvivorState* State = StateFor(Shooter)) { ++State->Kills; if (bHead) ++State->Headshots; }
    const int32 Index = Actors.IndexOfByKey(Monster);
    if (Index != INDEX_NONE) { if (int32* Living = Materialised.Find(Monster->SquadId())) *Living = FMath::Max(0, *Living - 1); Actors.RemoveAtSwap(Index); }
    Monster->DiedAt = GetWorld()->GetTimeSeconds(); Corpses.Add(Monster);
    while (Corpses.Num() > VoyagerSiege::Settings().MaxCorpses) { if (IsValid(Corpses[0])) Corpses[0]->Destroy(); Corpses.RemoveAt(0); }
}
AVoyagerCharacter* AVoyagerCityfall::NearestSurvivor(const FVector& From, double& OutDistance) const
{
    AVoyagerCharacter* Best = nullptr; OutDistance = TNumericLimits<double>::Max();
    for (const FSurvivorState& State : States)
    {
        if (State.Vitals.life == lc::SiegeLife::Dead || !State.Controller.IsValid()) continue;
        auto* Explorer = Cast<AVoyagerCharacter>(State.Controller->GetPawn()); if (!Explorer) continue;
        // The standing are hunted before the downed.
        // The standing before the downed, and the marked before anyone.
        const double Distance = FVector::Dist(From, Explorer->GetActorLocation()) + (State.Vitals.life == lc::SiegeLife::Downed ? 1500.0 : 0.0)
            - (IsMarked(State.Controller->PlayerState) ? 4000.0 : 0.0);
        if (Distance < OutDistance) { OutDistance = Distance; Best = Explorer; }
    }
    return Best;
}
void AVoyagerCityfall::TickMonsters(float DeltaSeconds)
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const double Started = FPlatformTime::Seconds(), Now = GetWorld()->GetTimeSeconds();
    const lc::SiegeArena A = Arena(); const std::span<const lc::i32> FieldSpan(Field.GetData(), static_cast<std::size_t>(Field.Num()));
    const int32 WeatherIndex = int32(WeatherState.kind); const double Cell = S.CellCm;
    // Neighbours by cell, never all pairs.
    Hash.Reset();
    for (int32 I = 0; I < Actors.Num(); ++I)
    {
        if (!Actors[I]) continue;
        const FVector Local = Actors[I]->GetActorLocation() - FrameOrigin;
        Hash.FindOrAdd(HashKey(FMath::FloorToInt(FVector::DotProduct(Local, FrameForward) / HashCellCm), FMath::FloorToInt(FVector::DotProduct(Local, FrameRight) / HashCellCm))).Add(I);
    }
    TMap<uint32, FIntVector> SquadCells;                                     // sum x, sum y, count
    double StrikeMsThisFrame = 0;
    for (int32 I = Actors.Num() - 1; I >= 0; --I)
    {
        AVoyagerMonster* Monster = Actors[I]; if (!IsValid(Monster)) { Actors.RemoveAtSwap(I); continue; }
        const lc::SiegeMonsterRule& Rule = S.Director.monsters[int32(Monster->MonsterKind())];
        const FVector Position = Monster->GetActorLocation(), Up = Voyager::SurfaceNormal(System, Planet, Position);
        double Distance = 0; AVoyagerCharacter* Target = NearestSurvivor(Position, Distance);
        FVoyagerMonsterPose& Pose = Monster->MutablePose();
        if (!Target) { Pose.State = 0; Pose.Velocity = FVector::ZeroVector; continue; }
        if (Distance > S.Director.despawnCells * Cell) { RetireMonster(I, true); continue; }
        int32 X = 0, Y = 0; WorldToCell(Position, X, Y);
        FIntVector& Sum = SquadCells.FindOrAdd(Monster->SquadId()); Sum.X += X; Sum.Y += Y; ++Sum.Z;
        const FVector ToTarget = FVector::VectorPlaneProject(Target->GetActorLocation() - Position, Up);
        const double Flat = ToTarget.Size();
        FVector Wish = FVector::ZeroVector; uint8 StateNow = 1;
        // ---- abilities: each kind has one, on its own cooldown, from the monster table
        int32 AX = 0, AY = 0; WorldToCell(Target->GetActorLocation(), AX, AY);
        const bool bIndoors = !IsCellOpen(AX, AY);
        // Measure reach to a facade, not to an arbitrary point deep inside the lobby.
        FVoyagerBuildingInfo Building;
        bool HasBuilding = false;
        if (bIndoors && Rule.structureDamage > 0 && Flat < S.Director.closeCells * Cell)
        {
            const int32 Index = AVoyagerSettlement::FindBuildingAt(System, Planet, 0, Target->GetActorLocation());
            HasBuilding = Index != INDEX_NONE && AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, Index, Building);
        }
        auto WallDistance = [&](const FVector& Point)
        {
            const auto AtWall = Building.Rotation.UnrotateVector(Point - Building.Floor);
            return FMath::Max(FMath::Abs(AtWall.X) - Building.Width * .5, FMath::Abs(AtWall.Y) - Building.Depth * .5);
        };
        const bool bClear = !bIndoors && IsCellOpen(X, Y) && lc::SiegeLineOfSight(A, X, Y, FMath::Clamp(AX, 0, Side - 1), FMath::Clamp(AY, 0, Side - 1));
        const bool bReady = Now >= Monster->NextAbility && Now >= Monster->StaggerUntil && Rule.abilityCooldownMs > 0;
        const double Cooldown = Rule.abilityCooldownMs / 1000.0;
        bool bPouncing = false, bBreaching = false;
        switch (Monster->MonsterKind())
        {
        case lc::SiegeMonster::Stalker:
            if (bReady && bClear && Flat > 320.0 && Flat < Rule.abilityRangeCm)
            { Monster->NextAbility = Now + Cooldown; Monster->PounceUntil = Now + .5; Monster->PounceVelocity = ToTarget / Flat * FMath::Min(2600.0, Flat / .42); }
            if (Now < Monster->PounceUntil)
            {
                bPouncing = true;
                if (Flat <= Rule.attackRangeCm + 50.0) { Monster->PounceUntil = 0; Monster->NextAttack = Now + Rule.attackIntervalMs / 1000.0; DamageSurvivor(Target, Rule.attackCp * 1.5f / 100.f, lc::SiegeDamage::Impact); }
            }
            break;
        case lc::SiegeMonster::Corroder:
            if (bReady && bClear && Flat > 350.0 && Flat < Rule.abilityRangeCm) { Monster->NextAbility = Now + Cooldown; Monster->AbilityPoseUntil = Now + .5; AddPool(Target->GetActorLocation(), Now); }
            break;
        case lc::SiegeMonster::Screecher:
            if (bReady && Flat < Rule.abilityRangeCm && Target->GetPlayerState())
            {
                Monster->NextAbility = Now + Cooldown; Monster->AbilityPoseUntil = Now + .8;
                MarkedPlayer = Target->GetPlayerState(); MarkedUntil = float(ServerSeconds() + S.MarkSeconds);
                UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL SHRIEK marks=%s"), *Target->GetPlayerState()->GetPlayerName());
            }
            break;
        case lc::SiegeMonster::Tempest:
            if (bReady && bClear && Flat < Rule.abilityRangeCm)
            {
                Monster->NextAbility = Now + Cooldown * (WeatherState.kind == lc::SiegeWeather::Storm ? .5 : 1.0); Monster->AbilityPoseUntil = Now + .4;
                DamageSurvivor(Target, Rule.abilityCp / 100.f, lc::SiegeDamage::Electric);
                MulticastShot(Monster->HeadLocation(), Target->GetActorLocation(), uint8(lc::SiegeWeapon::ArcRifle));
            }
            break;
        case lc::SiegeMonster::Breacher:
        case lc::SiegeMonster::Colossus:
            // Whoever hides indoors has the wall opened on them, through the real structure rule: it leaves the
            // street's flow, walks straight at its prey until the wall stops it, opens the wall, widens the opening
            // with a blow to its rim, and goes in through it.
            if (!bIndoors) Monster->WallStrikes = 0;
            else if ((Flat < 2600.0 || (HasBuilding && WallDistance(Position) < 800.0)) && Rule.structureDamage > 0 && !Monster->bPastDoor)
            {
                bBreaching = true;
                if (Now >= Monster->NextAbility)
                {
                    Monster->NextAbility = Now + .3;                                     // no wall in reach yet: look again shortly
                    FHitResult Wall; FCollisionQueryParams WallQuery(SCENE_QUERY_STAT(VoyagerSiegeBreach), true, Monster);
                    const FVector Reach = Monster->TorsoLocation() + (Target->GetActorLocation() - Monster->TorsoLocation()).GetSafeNormal() * 620.0;
                    const FVector Torso = Monster->TorsoLocation();
                    bool bWall = GetWorld()->LineTraceSingleByChannel(Wall, Torso, Reach, ECC_Visibility, WallQuery) && Cast<AVoyagerSettlement>(Wall.GetActor());
                    if (!bWall && Monster->WallStrikes > 0 && Monster->WallStrikes < 3)
                    {
                        // Its own opening lets the look through: the next blow takes the rim beside it, to widen the way.
                        const FVector Aside = FVector::CrossProduct(Up, (Reach - Torso).GetSafeNormal()).GetSafeNormal() * 110.0;
                        bWall = GetWorld()->LineTraceSingleByChannel(Wall, Torso, Reach + Aside, ECC_Visibility, WallQuery) && Cast<AVoyagerSettlement>(Wall.GetActor());
                    }
                    if (!bWall && Monster->WallStrikes > 0) { Monster->bPastDoor = true; Monster->WallStrikes = 0; }        // the way is open: in it goes
                    if (bWall)
                        if (auto* Destruction = AVoyagerDestruction::Find(GetWorld()))
                        {
                            const double StrikeStarted = FPlatformTime::Seconds();
                            Destruction->DamageHit(Wall, float(Rule.structureDamage), nullptr); ++Breaches;
                            const double StrikeMs = (FPlatformTime::Seconds() - StrikeStarted) * 1000.0; StrikeMsThisFrame += StrikeMs;
                            Cost.BreachMs += StrikeMs; Cost.WorstBreachMs = FMath::Max(Cost.WorstBreachMs, StrikeMs); ++Cost.BreachStrikes;
                            Cost.WorstBreachPresentMs = FMath::Max(Cost.WorstBreachPresentMs, Destruction->LastPresentMilliseconds() + Destruction->LastEmitMilliseconds());
                            Monster->NextAbility = Now + Rule.attackIntervalMs / 1000.0; Monster->AbilityPoseUntil = Now + .5;
                            ++Monster->WallStrikes;
                        }
                }
            }
            break;
        default: break;
        }
        if (Now < Monster->StaggerUntil) { StateNow = 3; }
        else if (bPouncing) { StateNow = 4; }
        else if (Flat <= Rule.attackRangeCm && FMath::Abs(FVector::DotProduct(Target->GetActorLocation() - Position, Up)) < 260.0)
        {
            StateNow = 2;
            if (Now >= Monster->NextAttack)
            {
                Monster->NextAttack = Now + Rule.attackIntervalMs / 1000.0;
                DamageSurvivor(Target, Rule.attackCp / 100.f, Rule.attackType);
            }
        }
        else
        {
            int32 TX = 0, TY = 0; WorldToCell(Target->GetActorLocation(), TX, TY);
            const bool bTargetIndoors = !IsCellOpen(TX, TY);
            const bool bSees = bTargetIndoors ? Monster->bPastDoor : (Flat < 1600.0 && lc::SiegeLineOfSight(A, X, Y, FMath::Clamp(TX, 0, Side - 1), FMath::Clamp(TY, 0, Side - 1)));
            lc::i32 DX = 0, DY = 0;
            if (bSees) Wish = ToTarget / FMath::Max(1.0, Flat);
            else if (IsCellOpen(X, Y) && lc::SiegeFlowStep(A, FieldSpan, X, Y, DX, DY))
            {
                // Toward the next cell's centre, so a corner is rounded on the street and not through a wall.
                const FVector NextCentre = FrameOrigin + FrameForward * ((X + DX - Side * .5 + .5) * Cell) + FrameRight * ((Y + DY - Side * .5 + .5) * Cell);
                Wish = FVector::VectorPlaneProject(NextCentre - Position, Up).GetSafeNormal(); Monster->bPastDoor = false;
            }
            else if (FieldAt(X, Y) == 0 && bTargetIndoors) { Wish = ToTarget / FMath::Max(1.0, Flat); Monster->bPastDoor = true; }    // at the door: go in
            else Wish = ToTarget / FMath::Max(1.0, Flat);
        }
        if (bBreaching && StateNow == 1) Wish = ToTarget / FMath::Max(1.0, Flat);              // off the street's flow, at the wall
        // Separation from neighbours in the nine hash cells around.
        FVector Push = FVector::ZeroVector;
        const FVector Local = Position - FrameOrigin;
        const int32 HX = FMath::FloorToInt(FVector::DotProduct(Local, FrameForward) / HashCellCm), HY = FMath::FloorToInt(FVector::DotProduct(Local, FrameRight) / HashCellCm);
        for (int32 OY = -1; OY <= 1; ++OY) for (int32 OX = -1; OX <= 1; ++OX) if (const TArray<int32>* Bucket = Hash.Find(HashKey(HX + OX, HY + OY)))
            for (int32 Other : *Bucket)
            {
                if (Other == I || !Actors.IsValidIndex(Other) || !Actors[Other]) continue;
                const FVector Away = FVector::VectorPlaneProject(Position - Actors[Other]->GetActorLocation(), Up); const double Gap = Away.Size();
                if (Gap < 120.0) Push += (Gap > 1.0 ? Away / Gap : FVector::VectorPlaneProject(FVector(OX + .3, OY - .2, .1), Up).GetSafeNormal()) * (1.0 - Gap / 120.0);
            }
        double Speed = Rule.speedCmS * S.Weather.monsterSpeedPermille[WeatherIndex] / 1000.0;
        if (const lc::SiegeSquad* Record = lc::FindSiegeSquad(HordeState, Monster->SquadId())) if (Record->hastened) Speed *= S.Director.hastenPermille / 1000.0;
        if (Now < Monster->SlowUntil) Speed *= (1000 - Monster->SlowPermille) / 1000.0;
        FVector Step = FVector::ZeroVector;
        if (StateNow == 1 && Now < Monster->AbilityPoseUntil) StateNow = 2;                      // spitting, shrieking, arcing, breaching: it stands to do it
        if (StateNow == 4) Step = Monster->PounceVelocity * DeltaSeconds;
        else if (StateNow == 1) Step = (Wish + Push * 1.3).GetSafeNormal() * Speed * DeltaSeconds;
        else if (StateNow == 2) Step = Push * 60.0 * DeltaSeconds;
        FVector Candidate = Position + Step;
        int32 CX = 0, CY = 0;
        // The coarse blocked cell may start several metres before a rotated wall.
        // Allow the final approach only outside that wall. Entry still needs a breach.
        auto CanAdvance = [&](const FVector& Point)
        {
            if (!WorldToCell(Point, CX, CY)) return false;
            if (IsCellOpen(CX, CY)) return true;
            if (!bBreaching || !HasBuilding) return false;
            const double Edge = WallDistance(Point);
            return Edge >= 110.0 && Edge < 650.0;
        };
        if (!Monster->bPastDoor && !CanAdvance(Candidate))
        {
            Candidate = Position + Wish * Speed * DeltaSeconds;
            if (!CanAdvance(Candidate)) Candidate = Position;
        }
        FVector Next = GroundAt(Candidate, 3.0);
        if (HasBuilding && (bBreaching || Monster->bPastDoor))
        {
            const double Edge = WallDistance(Next);
            const double Lift = 3.0 - FVector::DotProduct(Next - Building.Floor, Building.Up);
            if (Edge < 460.0 && Lift > 0.0)
                Next += Building.Up * (Lift * FMath::Clamp((460.0 - Edge) / 235.0, 0.0, 1.0));
        }
        const FVector Facing = StateNow == 2 || Step.IsNearlyZero() ? (ToTarget.IsNearlyZero() ? Monster->GetActorForwardVector() : ToTarget.GetSafeNormal()) : Step.GetSafeNormal();
        const FQuat Rotation = FQuat::Slerp(Monster->GetActorQuat(), Voyager::TangentRotation(Up, Facing).Quaternion(), 1.0 - FMath::Exp(-DeltaSeconds * 9.0)).GetNormalized();
        Monster->SetActorLocationAndRotation(Next, Rotation, false);
        Pose.Velocity = (Next - Position) / FMath::Max(DeltaSeconds, .001f); Pose.Location = Next; Pose.Rotation = Rotation.Rotator(); Pose.State = StateNow;
        Pose.GaitDistance = FMath::Fmod(Pose.GaitDistance + float(FVector::VectorPlaneProject(Next - Position, Up).Size()), 26000.f);
        if (const auto* State = GetWorld()->GetGameState<AVoyagerState>()) Pose.ServerTime = float(State->GetServerWorldTimeSeconds());
    }
    for (const auto& Entry : SquadCells) if (Entry.Value.Z > 0) lc::ReportSiegeSquadCell(HordeState, A, Entry.Key, Entry.Value.X / Entry.Value.Z, Entry.Value.Y / Entry.Value.Z);
    for (int32 I = Corpses.Num() - 1; I >= 0; --I) if (!IsValid(Corpses[I]) || Now - Corpses[I]->DiedAt > S.CorpseSeconds) { if (IsValid(Corpses[I])) Corpses[I]->Destroy(); Corpses.RemoveAt(I); }
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0 - StrikeMsThisFrame; Cost.MonstersMs += Ms; Cost.WorstMonstersMs = FMath::Max(Cost.WorstMonstersMs, Ms); ++Cost.MonsterFrames;
}

void AVoyagerCityfall::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (GetNetMode() != NM_DedicatedServer)
    {
        if (!HasAuthority() && !FrameOrigin.IsZero() && FVector::DistSquared(GetActorLocation(), FrameOrigin) > 1.0) SetActorLocation(FrameOrigin);
        TickGore(DeltaSeconds); TickWeather(DeltaSeconds);
    }
    if (!HasAuthority()) return;
    if (!bArenaReady)
    {
        // The world and the first survivor must exist before the arena is baked from them.
        bool bAnyPawn = false;
        for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It) bAnyPawn |= It->Get() && Cast<AVoyagerCharacter>(It->Get()->GetPawn());
        if (!bAnyPawn || GetWorld()->GetTimeSeconds() < 1.5f) return;
        BakeArena(); if (!bArenaReady) return;
        SyncSurvivors(); StartRun(RunSeed); RebuildField();
    }
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    FieldDebt += DeltaSeconds; TickDebt += DeltaSeconds;
    if (FieldDebt >= S.FieldSeconds) { FieldDebt = 0; SyncSurvivors(); RebuildField(); }
    int32 Steps = 0;
    while (TickDebt >= 1.0 / lc::SiegeTicksPerSecond && Steps < 3) { TickDebt -= 1.0 / lc::SiegeTicksPerSecond; ++Steps; StepCore(); }
    if (Steps > 0)
    {
        // Building bodies is the one costly thing here: two a tick, and timed apart from the director.
        const double Started = FPlatformTime::Seconds(); const int32 Before = Actors.Num();
        MaterialiseSquads();
        if (Actors.Num() > Before) { const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0; Cost.MaterialiseMs += Ms; Cost.WorstMaterialiseMs = FMath::Max(Cost.WorstMaterialiseMs, Ms); Cost.Materialised += Actors.Num() - Before; }
        else BuildPendingCaches(2);                                     // never in a tick that built bodies
    }
    if (TickDebt > .5) TickDebt = 0;
    TickMonsters(FMath::Min(DeltaSeconds, .1f));
}

// ---------------------------------------------------------------- survivors
float AVoyagerCityfall::DamageSurvivor(AVoyagerCharacter* Victim, float Points, lc::SiegeDamage Type)
{
    if (!HasAuthority() || !Victim || !FMath::IsFinite(Points) || Points <= 0) return 0;
    FSurvivorState* State = StateFor(Victim->GetController()); if (!State) return 0;
    const lc::SiegeDamageResult Result = lc::ApplySiegeDamage(State->Vitals, VoyagerSiege::Settings().Vitals, FMath::RoundToInt(FMath::Min(Points, 100000.f) * 100.f), Type);
    lc::ReportSiegeStress(HordeState, (Result.shieldLostCp + Result.healthLostCp * 3) / 100 + (Result.downed ? 300 : 0));
    for (FSurvivorState& Other : States) if (Other.Reviver.Get() == Victim->GetController()) Other.Reviver = nullptr;      // a hit interrupts the help
    if (Result.downed) { Victim->Health = 0; Victim->ForceNetUpdate(); }
    return Result.healthLostCp / 100.f;
}
bool AVoyagerCityfall::UseMedkit(AVoyagerCharacter* Survivor)
{
    FSurvivorState* State = Survivor ? StateFor(Survivor->GetController()) : nullptr;
    return State && lc::HealSiege(State->Vitals, VoyagerSiege::Settings().Vitals, FMath::RoundToInt(VoyagerSiege::Settings().MedkitHeal * 100.f)) > 0;
}
bool AVoyagerCityfall::TryRevive(AVoyagerCharacter* Helper)
{
    FSurvivorState* Mine = Helper ? StateFor(Helper->GetController()) : nullptr;
    if (!Mine || Mine->Vitals.life != lc::SiegeLife::Alive) return false;
    for (FSurvivorState& Other : States)
    {
        if (&Other == Mine || Other.Vitals.life != lc::SiegeLife::Downed || !Other.Controller.IsValid()) continue;
        const APawn* Pawn = Other.Controller->GetPawn();
        if (Pawn && FVector::DistSquared(Pawn->GetActorLocation(), Helper->GetActorLocation()) < FMath::Square(260.0)) { Other.Reviver = Helper->GetController(); return true; }
    }
    return false;
}
bool AVoyagerCityfall::GrantWeapon(AController* Survivor, lc::SiegeWeapon Weapon, int32 Rounds)
{
    FSurvivorState* State = StateFor(Survivor); const int32 Index = int32(Weapon);
    if (!State || Index < 0 || Index >= lc::SiegeWeaponCount) return false;
    const lc::SiegeWeaponRule& Rule = VoyagerSiege::Settings().Weapons[Index];
    if (!(State->Owned & (1 << Index))) { State->Owned |= uint8(1 << Index); State->Fire[Index] = lc::FreshSiegeFireState(Rule); State->Weapon = Weapon; }
    lc::AddSiegeAmmo(State->Fire[Index], Rule, Rounds);
    return true;
}
bool AVoyagerCityfall::SelectWeapon(AVoyagerCharacter* Shooter, int32 Step)
{
    FSurvivorState* State = Shooter ? StateFor(Shooter->GetController()) : nullptr; if (!State || Step == 0) return false;
    int32 Index = int32(State->Weapon);
    for (int32 N = 0; N < lc::SiegeWeaponCount; ++N)
    {
        Index = (Index + (Step > 0 ? 1 : lc::SiegeWeaponCount - 1)) % lc::SiegeWeaponCount;
        if (State->Owned & (1 << Index)) { const bool bChanged = Index != int32(State->Weapon); State->Fire[int32(State->Weapon)].reloadMs = 0; State->Weapon = lc::SiegeWeapon(Index); return bChanged; }
    }
    return false;
}
bool AVoyagerCityfall::Reload(AVoyagerCharacter* Shooter)
{
    FSurvivorState* State = Shooter ? StateFor(Shooter->GetController()) : nullptr;
    if (!State || State->Vitals.life != lc::SiegeLife::Alive) return false;
    const int32 Index = int32(State->Weapon);
    const double Clock = FPlatformTime::Seconds(); lc::AdvanceSiegeFire(State->Fire[Index], VoyagerSiege::Settings().Weapons[Index], int32(FMath::Min((Clock - State->LastFireClock) * 1000.0, 60000.0))); State->LastFireClock = Clock;
    return lc::StartSiegeReload(State->Fire[Index], VoyagerSiege::Settings().Weapons[Index]);
}
bool AVoyagerCityfall::Fire(AVoyagerCharacter* Shooter, const FVector& Direction)
{
    if (!HasAuthority() || !Shooter || !bArenaReady || RunState != 0) return false;
    FSurvivorState* State = StateFor(Shooter->GetController());
    if (!State || State->Vitals.life != lc::SiegeLife::Alive) return false;
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const int32 Index = int32(State->Weapon); const lc::SiegeWeaponRule& Rule = S.Weapons[Index]; lc::SiegeFireState& FireState = State->Fire[Index];
    const double Clock = FPlatformTime::Seconds();
    lc::AdvanceSiegeFire(FireState, Rule, int32(FMath::Min((Clock - State->LastFireClock) * 1000.0, 60000.0))); State->LastFireClock = Clock;
    if (FireState.magazine <= 0 && FireState.reloadMs <= 0) lc::StartSiegeReload(FireState, Rule);
    if (!lc::TrySiegeFire(FireState, Rule, int32(S.FireToleranceMs))) { ++Cost.RejectedShots; return false; }
    ++Cost.Shots; ++State->ShotSerial;
    lc::ReportSiegeStress(HordeState, Rule.blastRadiusCm > 0 ? 30 : (Rule.pellets > 1 ? 14 : 5));          // noise draws the horde
    const FVector Eye = Shooter->GetPawnViewLocation(), Aim = Direction.GetSafeNormal();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerSiegeShot), true, Shooter);
    for (const FSurvivorState& Other : States) if (Other.Controller.IsValid() && Other.Controller->GetPawn()) Query.AddIgnoredActor(Other.Controller->GetPawn());
    FRandomStream Random(State->ShotSerial * 7919 + RunSeed);
    auto HitMonster = [&](AVoyagerMonster* Monster, lc::SiegeZone Zone, double Distance, const FVector& At, const FVector& Along, int32 Permille)
    {
        const lc::SiegeMonsterRule& MonsterRule = S.Director.monsters[int32(Monster->MonsterKind())];
        const int32 DamageCp = int32(int64(lc::SiegeWeaponDamageCp(Rule, Zone, int32(FMath::Min(Distance, 2.0e9)), MonsterRule.armourPermille)) * Permille / 1000);
        if (DamageCp <= 0) return;
        const bool bKilled = Monster->ApplySiegeHit(DamageCp, Zone, Along, Rule.staggerCp, Rule.slowPermille, Shooter->GetController());
        MulticastHit(At, Along, uint8((Zone == lc::SiegeZone::Head ? 1 : 0) | (bKilled ? 2 : 0)));
    };
    for (int32 Pellet = 0; Pellet < Rule.pellets; ++Pellet)
    {
        const FVector Dir = Rule.spreadMilliRad > 0 ? Random.VRandCone(Aim, Rule.spreadMilliRad / 1000.f) : Aim;
        FHitResult Hit; const FVector End = Eye + Dir * Rule.rangeCm;
        const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Eye + Dir * 20.0, End, ECC_Visibility, Query);
        const FVector Stop = bHit ? FVector(Hit.ImpactPoint) : End;
        if (Pellet == 0 || Pellet == Rule.pellets / 2) MulticastShot(Eye + Dir * 60.0 - Shooter->GetActorUpVector() * 12.0, Stop, uint8(Index));
        if (!bHit) continue;
        AVoyagerMonster* Struck = Cast<AVoyagerMonster>(Hit.GetActor());
        if (Struck && Struck->IsAlive())
        {
            HitMonster(Struck, Struck->ZoneOf(Hit), Hit.Distance, Hit.ImpactPoint, Dir, 1000);
            // The arc rifle's charge leaps to the nearest others.
            TArray<AVoyagerMonster*> Chain;
            for (AVoyagerMonster* Other : Actors) if (Other && Other != Struck && Other->IsAlive() && FVector::DistSquared(Other->GetActorLocation(), Struck->GetActorLocation()) < FMath::Square(650.0)) Chain.Add(Other);
            Chain.Sort([&](const AVoyagerMonster& L, const AVoyagerMonster& R) { return FVector::DistSquared(L.GetActorLocation(), Struck->GetActorLocation()) < FVector::DistSquared(R.GetActorLocation(), Struck->GetActorLocation()); });
            for (int32 C = 0; C < Rule.chainTargets && C < Chain.Num(); ++C)
            {
                HitMonster(Chain[C], lc::SiegeZone::Torso, Hit.Distance, Chain[C]->TorsoLocation(), (Chain[C]->GetActorLocation() - Struck->GetActorLocation()).GetSafeNormal(), 600);
                MulticastShot(Struck->TorsoLocation(), Chain[C]->TorsoLocation(), uint8(Index));
            }
        }
        else if (!Struck)
        {
            if (Rule.structureDamage > 0 && Rule.blastRadiusCm <= 0) if (auto* Destruction = AVoyagerDestruction::Find(GetWorld())) Destruction->DamageHit(Hit, float(Rule.structureDamage), Shooter->GetController());
            if (auto* Breakage = AVoyagerBreakage::Find(GetWorld())) Breakage->DamageHit(Hit, Rule.damageCp / 100.f, Shooter->GetController());
        }
        if (Rule.blastRadiusCm > 0)
        {
            for (int32 M = Actors.Num() - 1; M >= 0; --M)
            {
                AVoyagerMonster* Near = Actors.IsValidIndex(M) ? Actors[M].Get() : nullptr; if (!Near || !Near->IsAlive() || Near == Struck) continue;
                const double Gap = FVector::Dist(Near->TorsoLocation(), Stop); if (Gap >= Rule.blastRadiusCm) continue;
                HitMonster(Near, lc::SiegeZone::Torso, 0, Near->TorsoLocation(), (Near->TorsoLocation() - Stop).GetSafeNormal(), FMath::RoundToInt(1000.0 * (1.0 - Gap / Rule.blastRadiusCm)));
            }
            if (auto* Destruction = AVoyagerDestruction::Find(GetWorld()))
            {
                FVoyagerBlastProfile Profile; Profile.Radius = float(Rule.blastRadiusCm); Profile.StructureDamage = float(Rule.structureDamage); Profile.PawnDamage = 25.f; Profile.BreachRadius = 200.f; Profile.CraterRadius = 0.f;
                Destruction->Explode(Stop + Hit.ImpactNormal * 10.0, Shooter->GetController(), Profile, Hit.ImpactNormal);
            }
        }
    }
    return true;
}
void AVoyagerCityfall::ApplyStrike(const lc::SiegeStrike& Strike)
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const FVector Ground = CellToWorld(Strike.x, Strike.y, 0), Up = Voyager::SurfaceNormal(System, Planet, Ground);
    UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL LIGHTNING cell=%d,%d building=%d"), Strike.x, Strike.y, Strike.onBuilding ? 1 : 0);
    MulticastStrike(Ground + Up * (Strike.onBuilding ? 0.0 : 5.0), Strike.onBuilding);
    const double StrikeStarted = FPlatformTime::Seconds();
    ON_SCOPE_EXIT { Cost.WorstStrikeMs = FMath::Max(Cost.WorstStrikeMs, (FPlatformTime::Seconds() - StrikeStarted) * 1000.0); };
    if (Strike.onBuilding)
    {
        // A bolt on a building is a real blast through the structure rule, from its roof down.
        FHitResult Hit; FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerSiegeStrike), true);
        if (GetWorld()->LineTraceSingleByChannel(Hit, Ground + Up * 30000.0, Ground, ECC_Visibility, Query))
            if (auto* Destruction = AVoyagerDestruction::Find(GetWorld()))
            {
                FVoyagerBlastProfile Profile; Profile.Radius = float(S.Weather.strikeRadiusCm); Profile.StructureDamage = float(S.Weather.strikeStructureDamage); Profile.PawnDamage = 0.f; Profile.BreachRadius = 260.f; Profile.CraterRadius = 0.f;
                Destruction->Explode(Hit.ImpactPoint, nullptr, Profile, Hit.ImpactNormal);
            }
        return;
    }
    for (FSurvivorState& State : States)
    {
        auto* Explorer = State.Controller.IsValid() ? Cast<AVoyagerCharacter>(State.Controller->GetPawn()) : nullptr; if (!Explorer) continue;
        const double Gap = FVector::Dist(Explorer->GetActorLocation(), Ground);
        if (Gap < S.Weather.strikeRadiusCm) DamageSurvivor(Explorer, S.Weather.strikeCp / 100.f * float(1.0 - Gap / S.Weather.strikeRadiusCm), lc::SiegeDamage::Electric);
    }
}

// ---------------------------------------------------------------- CF2: caches, pools, the mark
double AVoyagerCityfall::ServerSeconds() const
{
    if (const auto* State = GetWorld()->GetGameState<AVoyagerState>()) return State->GetServerWorldTimeSeconds();
    return GetWorld()->GetTimeSeconds();
}
bool AVoyagerCityfall::IsMarked(const APlayerState* Player) const { return Player && MarkedPlayer == Player && ServerSeconds() <= MarkedUntil; }
void AVoyagerCityfall::DebugKillAll(AController* Shooter)
{
    for (AVoyagerMonster* Monster : TArray<TObjectPtr<AVoyagerMonster>>(Actors)) if (Monster && Monster->IsAlive()) Monster->ApplySiegeHit(100000000, lc::SiegeZone::Torso, FrameForward, 0, 0, Shooter);
}
void AVoyagerCityfall::DebugRefresh(AController* Survivor)
{
    if (FSurvivorState* State = StateFor(Survivor)) { State->Vitals = lc::FreshSiegeVitals(VoyagerSiege::Settings().Vitals); }
}
void AVoyagerCityfall::AddPool(const FVector& At, double Now)
{
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings(); if (S.MaxPools <= 0) return;
    while (Pools.Num() >= S.MaxPools) Pools.RemoveAt(0);
    FVoyagerSiegePool& Pool = Pools.AddDefaulted_GetRef();
    const double Server = ServerSeconds(); (void)Now;
    Pool.Location = GroundAt(At, 2.0); Pool.ActiveAt = float(Server + S.PoolDelaySeconds); Pool.Until = float(Server + S.PoolDelaySeconds + S.PoolSeconds);
}
void AVoyagerCityfall::PlaceCaches(int32 Count)
{
    // A request only queues: crates are built two a tick, as bodies are, so a restock is never a spike.
    if (HasAuthority() && Count > 0) PendingCaches = FMath::Min(PendingCaches + Count, AVoyagerSettlement::BuildingCount());
}
void AVoyagerCityfall::BuildPendingCaches(int32 Count)
{
    Count = FMath::Min(Count, PendingCaches); if (!HasAuthority() || Count <= 0) return;
    const double Started = FPlatformTime::Seconds();
    for (int32 I = CacheActors.Num() - 1; I >= 0; --I) if (!IsValid(CacheActors[I]) || CacheActors[I]->bTaken) CacheActors.RemoveAt(I);
    TSet<int32> Used; for (const AVoyagerSiegeCache* Cache : CacheActors) Used.Add(Cache->Building);
    if (Used.Num() >= AVoyagerSettlement::BuildingCount()) { PendingCaches = 0; return; }
    int32 Placed = 0;
    for (int32 Try = 0; Try < Count * 12 && Placed < Count; ++Try)
    {
        const int32 Building = int32(CacheRng.Range(lc::u32(AVoyagerSettlement::BuildingCount()))); if (Used.Contains(Building)) continue;
        FVoyagerBuildingInfo Info; if (!AVoyagerSettlement::GetBuildingInfo(System, Planet, 0, Building, Info)) continue;
        FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        // On the ground floor, a step inside the door and off to one side, where a survivor walking in sees it.
        const FVector Inward = (Info.DoorInside - Info.DoorThreshold).GetSafeNormal(UE_SMALL_NUMBER, -Info.Forward);
        const FVector At = Info.DoorInside + Inward * 260.0 + FVector::CrossProduct(Info.Up, Inward).GetSafeNormal() * 170.0;
        auto* Cache = GetWorld()->SpawnActor<AVoyagerSiegeCache>(At, Voyager::TangentRotation(Info.Up, Inward), Params); if (!Cache) continue;
        Cache->Building = Building; CacheActors.Add(Cache); Used.Add(Building); ++Placed;
    }
    PendingCaches = Placed > 0 ? PendingCaches - Placed : 0;
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0; Cost.CacheMs += Ms; Cost.WorstCacheMs = FMath::Max(Cost.WorstCacheMs, Ms); Cost.CachesBuilt += Placed;
    if (PendingCaches == 0) UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL CACHES standing=%d stage=%d"), CacheActors.Num(), HordeState.stage);
}
const AVoyagerSiegeCache* AVoyagerCityfall::NearestCache(const FVector& From, double MaxCm) const
{
    const AVoyagerSiegeCache* Best = nullptr; double BestSq = MaxCm * MaxCm;
    for (TActorIterator<AVoyagerSiegeCache> It(GetWorld()); It; ++It)
    { if (It->bTaken) continue; const double Sq = FVector::DistSquared(It->GetActorLocation(), From); if (Sq < BestSq) { BestSq = Sq; Best = *It; } }
    return Best;
}
bool AVoyagerCityfall::TryLoot(AVoyagerCharacter* Survivor)
{
    FSurvivorState* State = Survivor ? StateFor(Survivor->GetController()) : nullptr;
    if (!HasAuthority() || !State || State->Vitals.life != lc::SiegeLife::Alive) return false;
    AVoyagerSiegeCache* Cache = const_cast<AVoyagerSiegeCache*>(NearestCache(Survivor->GetActorLocation(), 340.0)); if (!Cache) return false;
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings();
    const lc::SiegeLootRoll Roll = lc::RollSiegeLoot(LootRng, S.Loot, HordeState.stage, State->Owned, std::span<const lc::SiegeWeaponRule>(S.Weapons, static_cast<std::size_t>(lc::SiegeWeaponCount)));
    FString Found;
    switch (Roll.kind)
    {
    case lc::SiegeLoot::Weapon: GrantWeapon(Survivor->GetController(), Roll.weapon, 0); Found = VoyagerSiege::WeaponName(Roll.weapon); break;
    case lc::SiegeLoot::Rounds: lc::AddSiegeAmmo(State->Fire[int32(Roll.weapon)], S.Weapons[int32(Roll.weapon)], Roll.amount); Found = FString::Printf(TEXT("%d ROUNDS  /  %s"), Roll.amount, VoyagerSiege::WeaponName(Roll.weapon)); break;
    case lc::SiegeLoot::ShieldCell: lc::RefillSiegeShield(State->Vitals, S.Vitals); Found = TEXT("SHIELD CELL  /  SHIELD FULL"); break;
    default: if (auto* PS = Survivor->GetPlayerState<AVoyagerPlayerState>()) PS->AddItem(EVoyagerItem::Medkit, 1); Found = TEXT("MEDKIT  /  Q TO HOLD, LMB TO USE"); break;
    }
    LastLoot = Found;
    Cache->bTaken = true; Cache->OnRep_Taken(); Cache->ForceNetUpdate(); Cache->SetLifeSpan(1.f);
    if (auto* PC = Cast<AVoyagerController>(Survivor->GetController())) PC->Notify(FString::Printf(TEXT("CACHE  /  %s"), *Found));
    UE_LOG(LogTemp, Display, TEXT("VOYAGER CITYFALL LOOT stage=%d kind=%d found=%s"), HordeState.stage, int32(Roll.kind), *Found);
    return true;
}
void AVoyagerCityfall::PresentPools()
{
    if (!AcidDiscs) return;
    const VoyagerSiege::FSettings& S = VoyagerSiege::Settings(); const double Server = ServerSeconds();
    // The signature is which pools burn now and which pools they are, so a replaced pool is redrawn.
    uint32 Mask = 0, Shown = 0;
    for (int32 I = 0; I < Pools.Num() && I < S.MaxPools; ++I) if (Server >= Pools[I].ActiveAt && Server <= Pools[I].Until) { Shown |= 1u << I; Mask = HashCombine(Mask, HashCombine(uint32(I), GetTypeHash(Pools[I].Until))); }
    if (Mask == PoolMask && Pools.Num() == PoolCount) return;
    PoolMask = Mask; PoolCount = Pools.Num(); ShownPools = int32(FMath::CountBits(Shown));
    for (int32 I = 0; I < S.MaxPools; ++I)
    {
        const bool bShown = (Shown & (1u << I)) != 0;
        const FVector At = bShown ? FVector(Pools[I].Location) : FrameOrigin; const FVector Up = Voyager::SurfaceNormal(System ? System : Voyager::HomeSystem, Planet, At);
        const FQuat Flat = FRotationMatrix::MakeFromZ(Up).ToQuat(); const float Wide = S.PoolRadiusCm / 50.f;
        // An uneven outline from the pool's own place, the same on every machine.
        const float Skew = 1.f + .16f * FMath::Sin(float(At.X * .013 + At.Y * .007)); const FQuat Turn = Flat * FQuat(FVector::UpVector, float(FMath::Fmod(At.X * .011 + At.Z * .005, 6.28)));
        AcidDiscs->UpdateInstanceTransform(I, FTransform(Turn, At + Up * 1.4, bShown ? FVector(Wide * Skew, Wide / Skew, .008f) : FVector::ZeroVector), true, I == S.MaxPools - 1, true);
        if (AcidCores) AcidCores->UpdateInstanceTransform(I, FTransform(Turn, At + Up * 1.9 + Turn.GetForwardVector() * (Wide * 9.f), bShown ? FVector(Wide * .46f, Wide * .34f, .008f) : FVector::ZeroVector), true, I == S.MaxPools - 1, true);
    }
}

// ---------------------------------------------------------------- the cache actor
AVoyagerSiegeCache::AVoyagerSiegeCache()
{
    bReplicates = true; bAlwaysRelevant = false; SetReplicateMovement(false); SetNetUpdateFrequency(2.f); SetNetCullDistanceSquared(FMath::Square(30000.f));
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("CacheRoot")));
}
void AVoyagerSiegeCache::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerSiegeCache, bTaken); DOREPLIFETIME(AVoyagerSiegeCache, Building);
}
void AVoyagerSiegeCache::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode() == NM_DedicatedServer) return;
    // A supply crate with a lit band, so it reads across a dark room.
    Parts.Add(RiftVisual::Mesh(this, GetRootComponent(), NAME_None, TEXT("Cube"), FVector(0, 0, 24), FVector(.9f, .55f, .46f), FLinearColor(.035f, .05f, .06f)));
    Parts.Add(RiftVisual::Mesh(this, GetRootComponent(), NAME_None, TEXT("Cube"), FVector(0, 0, 49), FVector(.94f, .59f, .05f), FLinearColor(.08f, .1f, .11f)));
    Parts.Add(RiftVisual::Mesh(this, GetRootComponent(), NAME_None, TEXT("Cube"), FVector(0, 0, 30), FVector(.92f, .57f, .05f), FLinearColor(.2f, 1.f, .7f), true));
    Parts.Add(RiftVisual::Mesh(this, GetRootComponent(), NAME_None, TEXT("Cylinder"), FVector(0, 0, 58), FVector(.07f, .07f, .12f), FLinearColor(.2f, 1.f, .7f), true));
    OnRep_Taken();
}
void AVoyagerSiegeCache::OnRep_Taken()
{
    for (UActorComponent* Part : Parts) if (auto* Scene = Cast<USceneComponent>(Part)) Scene->SetVisibility(!bTaken, true);
}
