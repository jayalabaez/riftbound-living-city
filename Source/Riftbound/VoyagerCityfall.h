#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "livingcity/siege/Siege.h"
#include "VoyagerCityfall.generated.h"

class UCapsuleComponent;
class USphereComponent;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class AVoyagerCharacter;
class AVoyagerCityfall;

/** Cityfall tuning (D-051), reviewed in Content/CityData/siege.json. The rules are the pure
 * core's; the file overrides rows in friendly units (points, metres, seconds). */
namespace VoyagerSiege
{
    struct FSettings
    {
        lc::SiegeVitalsRules Vitals;
        lc::SiegeWeaponRule Weapons[lc::SiegeWeaponCount];
        lc::SiegeDirectorRules Director;
        lc::SiegeWeatherRules Weather;
        int32 CellCm = 400, ArenaCells = 120;
        int32 MaxCloseMonsters = 40, MaxCorpses = 24;
        float CorpseSeconds = 12.f, FieldSeconds = .25f, FireToleranceMs = 80.f;
        int32 MaxSplats = 150, MaxDroplets = 220, MaxFragments = 48;
        float MedkitHeal = 50.f;
        // CF2: caches, acid pools and the screecher's mark.
        lc::SiegeLootRules Loot;
        int32 StartCaches = 14, StageCaches = 6, MaxPools = 12;
        float PoolSeconds = 7.f, PoolRadiusCm = 260.f, PoolDelaySeconds = .6f, MarkSeconds = 6.f;
        // CF3: how the weather is shown. What it does is the core's, in `Weather`.
        int32 RainStreaks = 420;
        float RainRadiusCm = 1000.f, RainHeightCm = 1100.f, MistSeconds = 4.f, FlashSeconds = .4f, FlashIntensity = 200000.f;
    };
    const FSettings& Settings();
    const TCHAR* WeaponName(lc::SiegeWeapon Weapon);
    const TCHAR* MonsterName(lc::SiegeMonster Kind);
    const TCHAR* WeatherName(lc::SiegeWeather Weather);
    const TCHAR* PhaseName(lc::SiegePhase Phase);
    const TCHAR* SectorName(int32 Sector);
    /** True when this process runs the mode: -VoyagerCityfall or its audit. */
    bool IsRequested();
}

/** What every machine knows about a survivor: the HUD's numbers, never the rules' state. */
USTRUCT()
struct FVoyagerSiegeSurvivor
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<APlayerState> Player;
    UPROPERTY() int32 ShieldCp = 10000;
    UPROPERTY() int32 HealthCp = 10000;
    UPROPERTY() uint8 Life = 0;               // lc::SiegeLife
    UPROPERTY() uint8 Weapon = 0;             // lc::SiegeWeapon
    UPROPERTY() uint8 Owned = 1;              // bit per weapon
    UPROPERTY() int16 Magazine = 12;
    UPROPERTY() int16 Reserve = 0;
    UPROPERTY() int16 ReloadMs = 0;
    UPROPERTY() int16 BleedTicks = 0;
    UPROPERTY() int16 ReviveTicks = 0;
    UPROPERTY() int32 Kills = 0;
    UPROPERTY() int32 Headshots = 0;
};

USTRUCT()
struct FVoyagerMonsterPose
{
    GENERATED_BODY()
    UPROPERTY() FVector Location = FVector::ZeroVector;
    UPROPERTY() FRotator Rotation = FRotator::ZeroRotator;
    UPROPERTY() FVector Velocity = FVector::ZeroVector;
    UPROPERTY() float GaitDistance = 0.f;
    UPROPERTY() float ServerTime = 0.f;
    UPROPERTY() uint8 State = 0;              // 0 idle, 1 run, 2 attack, 3 stagger
};

/** A corroder's acid on the ground: where, from when, until when (server world seconds). */
USTRUCT()
struct FVoyagerSiegePool
{
    GENERATED_BODY()
    UPROPERTY() FVector_NetQuantize Location;
    UPROPERTY() float ActiveAt = 0.f;
    UPROPERTY() float Until = 0.f;
};

/** One small replicated fact about a death; every client builds the gore from its seed. */
USTRUCT()
struct FVoyagerSiegeDeathCue
{
    GENERATED_BODY()
    UPROPERTY() bool bDead = false;
    UPROPERTY() bool bHeadBurst = false;
    UPROPERTY() uint8 Zone = 1;
    UPROPERTY() FVector_NetQuantizeNormal Direction = FVector::ForwardVector;
    UPROPERTY() uint16 Seed = 0;
    UPROPERTY() float Time = 0.f;
};

/** A materialised member of a close squad: a plain actor with a compact replicated pose, a
 * body capsule and a head sphere. The director moves it; it only presents itself. */
UCLASS()
class RIFTBOUND_API AVoyagerMonster : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerMonster();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual FVector GetVelocity() const override { return Pose.Velocity; }
    virtual float TakeDamage(float Damage, const FDamageEvent& Event, AController* DamageInstigator, AActor* Causer) override;
    void InitializeMonster(lc::SiegeMonster Kind, uint32 Squad, int32 Seed);
    /** Authority. Applies centi-points on a zone; returns true when this hit killed it. */
    bool ApplySiegeHit(int32 DamageCp, lc::SiegeZone Zone, const FVector& Direction, int32 StaggerCp, int32 SlowPermille, AController* Shooter);
    lc::SiegeZone ZoneOf(const FHitResult& Hit) const;
    lc::SiegeMonster MonsterKind() const { return lc::SiegeMonster(Kind); }
    uint32 SquadId() const { return Squad; }
    bool IsAlive() const { return !DeathCue.bDead; }
    bool HeadBurst() const { return DeathCue.bHeadBurst; }
    int32 HealthCentiPoints() const { return HealthCp; }
    FVector HeadLocation() const;
    FVector TorsoLocation() const;
    bool HasVisuals() const { return bVisualsBuilt; }
    bool IsHeadShown() const;
    // Authority steering state, owned by the director's loop.
    FVoyagerMonsterPose& MutablePose() { return Pose; }
    const FVoyagerMonsterPose& GetPose() const { return Pose; }
    double NextAttack = 0, StaggerUntil = 0, SlowUntil = 0, DiedAt = 0;
    double NextAbility = 0, PounceUntil = 0, AbilityPoseUntil = 0;
    FVector PounceVelocity = FVector::ZeroVector;
    int32 SlowPermille = 0, InsideBuilding = INDEX_NONE, WallStrikes = 0;
    bool bPastDoor = false;
private:
    UPROPERTY(ReplicatedUsing = OnRep_Kind) uint8 Kind = 0;
    UPROPERTY(Replicated) uint32 Squad = 0;
    UPROPERTY(ReplicatedUsing = OnRep_Kind) int32 VisualSeed = 1;
    UPROPERTY(ReplicatedUsing = OnRep_Pose) FVoyagerMonsterPose Pose;
    UPROPERTY(ReplicatedUsing = OnRep_DeathCue) FVoyagerSiegeDeathCue DeathCue;
    UPROPERTY(Replicated) int32 HealthCp = 6000;
    UPROPERTY() TObjectPtr<UCapsuleComponent> Body;
    UPROPERTY() TObjectPtr<USphereComponent> Head;
    UPROPERTY() TObjectPtr<USceneComponent> VisualRoot;
    UPROPERTY() TObjectPtr<USceneComponent> BodyRoot;
    UPROPERTY() TObjectPtr<USceneComponent> HeadPivot;
    UPROPERTY() TArray<TObjectPtr<USceneComponent>> ArmPivots;
    UPROPERTY() TArray<TObjectPtr<USceneComponent>> LegPivots;
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> Parts;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> HeadParts;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Stump;
    UFUNCTION() void OnRep_Kind();
    UFUNCTION() void OnRep_Pose();
    UFUNCTION() void OnRep_DeathCue();
    void BuildVisuals();
    void Animate(float DeltaSeconds);
    void PresentDeath();
    double SynchronizedTime() const;
    float BodyScale = 1.f;
    bool bVisualsBuilt = false, bDeathPresented = false;
};

/** A supply cache on a building's ground floor. What it holds is rolled when it is opened, so
 * the same city gives better things later. Replicated so every survivor sees it and sees it go. */
UCLASS()
class RIFTBOUND_API AVoyagerSiegeCache : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerSiegeCache();
    virtual void BeginPlay() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(ReplicatedUsing = OnRep_Taken) bool bTaken = false;
    UPROPERTY(Replicated) int32 Building = INDEX_NONE;
    UFUNCTION() void OnRep_Taken();
private:
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> Parts;
};

/** The mode's director on every machine. The authority steps the pure core at 20 Hz, bakes the
 * arena from the capital's footprints, materialises close squads, moves monsters along the
 * flow field, owns every survivor's vitals and weapons and validates every shot. Every
 * machine draws the HUD from its replicated state and builds gore locally. */
UCLASS()
class RIFTBOUND_API AVoyagerCityfall : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerCityfall();
    static AVoyagerCityfall* Find(const UWorld* World);
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    // ---- survivors (authority)
    /** A trigger pull from a survivor's eye along a direction; the authority validates cadence. */
    bool Fire(AVoyagerCharacter* Shooter, const FVector& Direction);
    bool Reload(AVoyagerCharacter* Shooter);
    bool SelectWeapon(AVoyagerCharacter* Shooter, int32 Step);
    bool GrantWeapon(AController* Survivor, lc::SiegeWeapon Weapon, int32 Rounds);
    /** Routes a pawn's damage through shield and health. Returns the health points lost. */
    float DamageSurvivor(AVoyagerCharacter* Victim, float Points, lc::SiegeDamage Type);
    bool UseMedkit(AVoyagerCharacter* Survivor);
    /** E beside a cache: rolls the loot for the stage and what this survivor carries. */
    bool TryLoot(AVoyagerCharacter* Survivor);
    const TArray<TObjectPtr<AVoyagerSiegeCache>>& Caches() const { return CacheActors; }
    const AVoyagerSiegeCache* NearestCache(const FVector& From, double MaxCm) const;
    bool TryRevive(AVoyagerCharacter* Helper);
    const FVoyagerSiegeSurvivor* SurvivorFor(const APlayerState* Player) const;
    float FireIntervalSeconds(const APlayerState* Player) const;
    bool IsDowned(const APlayerState* Player) const;

    // ---- the arena
    bool WorldToCell(const FVector& World, int32& X, int32& Y) const;
    FVector CellToWorld(int32 X, int32 Y, double ClearanceCm = 0) const;
    bool IsCellOpen(int32 X, int32 Y) const;
    int32 FieldAt(int32 X, int32 Y) const;
    int32 OpenCellCount() const { return OpenCells; }
    int32 ArenaSide() const { return Side; }
    FVector GroundAt(const FVector& World, double ClearanceCm = 0) const;

    // ---- what the director knows (replicated for the HUD and the audit)
    UPROPERTY(Replicated) uint8 Phase = 0;
    UPROPERTY(Replicated) uint8 Stage = 0;
    UPROPERTY(Replicated) uint8 Weather = 0;
    UPROPERTY(Replicated) uint8 EscapeSector = 0;
    UPROPERTY(Replicated) int16 RingMetres = 0;
    UPROPERTY(Replicated) int16 HordeAlive = 0;
    UPROPERTY(Replicated) int16 CloseMonsters = 0;
    UPROPERTY(Replicated) int32 HordeKilled = 0;
    UPROPERTY(Replicated) int32 RunSeed = 0;
    UPROPERTY(Replicated) uint8 RunState = 0;      // 0 running, 1 lost
    UPROPERTY(Replicated) TArray<FVoyagerSiegeSurvivor> Survivors;
    UPROPERTY(Replicated) TArray<FVoyagerSiegePool> Pools;
    /** The survivor a screecher marked: the pack goes for it until the mark fades. */
    UPROPERTY(Replicated) TObjectPtr<APlayerState> MarkedPlayer;
    UPROPERTY(Replicated) float MarkedUntil = 0.f;
    bool IsMarked(const APlayerState* Player) const;
    /** The arena frame, so every machine resolves the escape direction and gore ground. */
    UPROPERTY(Replicated) FVector FrameOrigin = FVector::ZeroVector;
    UPROPERTY(Replicated) FVector FrameForward = FVector::ForwardVector;
    UPROPERTY(Replicated) FVector FrameRight = FVector::RightVector;

    // ---- audits
    const lc::SiegeHorde& Horde() const { return HordeState; }
    void ReportStress(int32 Permille) { lc::ReportSiegeStress(HordeState, Permille); }
    /** Places a squad record at a world position, bypassing the spawn rules. Audit only. */
    uint32 DebugSpawnSquad(lc::SiegeMonster Kind, const FVector& World, int32 Count);
    void DebugSetCalm(bool bHold) { bHoldDirector = bHold; }
    void DebugSetStage(int32 NewStage) { HordeState.stage = FMath::Clamp(NewStage, 0, 20); HordeState.stageTicks = 0; }
    void DebugRestock(int32 Count) { PlaceCaches(Count); }
    int32 PendingCacheCount() const { return PendingCaches; }
    void DebugRefresh(AController* Survivor);
    void DebugMark(APlayerState* Player, float Seconds) { MarkedPlayer = Player; MarkedUntil = float(ServerSeconds() + Seconds); }
    void DebugKillAll(AController* Shooter);
    int32 PoolsShown() const { return ShownPools; }
    FString LastLoot;
    int32 Breaches = 0;
    const TArray<TObjectPtr<AVoyagerMonster>>& Monsters() const { return Actors; }
    struct FCosts { double MaterialiseMs = 0, WorstMaterialiseMs = 0; int32 Materialised = 0; double DirectorMs = 0, WorstDirectorMs = 0, FieldMs = 0, WorstFieldMs = 0, MonstersMs = 0, WorstMonstersMs = 0; int32 Ticks = 0, Fields = 0, MonsterFrames = 0, Shots = 0, RejectedShots = 0; double WeatherMs = 0, WorstWeatherMs = 0, WorstStrikeMs = 0; int32 WeatherFrames = 0; double BreachMs = 0, WorstBreachMs = 0, WorstBreachPresentMs = 0, WorstRestartMs = 0, CacheMs = 0, WorstCacheMs = 0; int32 BreachStrikes = 0, CachesBuilt = 0; };
    const FCosts& Costs() const { return Cost; }
    int32 SplatCount() const;
    int32 LiveDropletCount() const;
    /** Every machine: a death cue arrived; build the gore from its seed. */
    void PresentGore(const AVoyagerMonster* Monster, const FVoyagerSiegeDeathCue& Cue);
    /** Every machine: the blood of a hit that did not kill. */
    UFUNCTION(NetMulticast, Unreliable) void MulticastHit(FVector_NetQuantize At, FVector_NetQuantizeNormal Direction, uint8 Flags);
    UFUNCTION(NetMulticast, Unreliable) void MulticastShot(FVector_NetQuantize From, FVector_NetQuantize To, uint8 WeaponId);
    /** Every machine: lightning landed; flash, bolt and thunder are built locally. */
    UFUNCTION(NetMulticast, Unreliable) void MulticastStrike(FVector_NetQuantize At, bool bBuilding);
    // ---- weather as shown on this machine (audits read these)
    static float MistTarget(uint8 WeatherKind);
    float MistDensity() const { return MistNow; }
    float SkyDimmingShown() const { return DimApplied; }
    int32 RainShown() const { return RainShownNow; }
    float FlashLeftSeconds() const { return FlashLeft; }
    int32 StrikesSeen() const { return StrikesPresented; }
    void DebugSetWeather(lc::SiegeWeather Kind, int32 Seconds, bool bNaturalStrikes = false);
    bool DebugStrike(const FVector& World);
    void OnMonsterKilled(AVoyagerMonster* Monster, AController* Shooter, bool bHead);
private:
    struct FSurvivorState
    {
        TWeakObjectPtr<AController> Controller;
        lc::SiegeVitals Vitals;
        lc::SiegeFireState Fire[lc::SiegeWeaponCount];
        lc::SiegeWeapon Weapon = lc::SiegeWeapon::Pistol;
        uint8 Owned = 1;
        double LastFireClock = 0;
        int32 ShotSerial = 0, Kills = 0, Headshots = 0;
        TWeakObjectPtr<AController> Reviver;      // whoever is helping a downed survivor up
    };
    TArray<FSurvivorState> States;
    lc::SiegeHorde HordeState;
    lc::SiegeWeatherState WeatherState;
    lc::Rng WeatherRng;
    TArray<uint8> Blocked;
    TArray<int32> Field, Queue;
    TArray<lc::SiegePlayer> Players;
    UPROPERTY() TArray<TObjectPtr<AVoyagerMonster>> Actors;
    UPROPERTY() TArray<TObjectPtr<AVoyagerMonster>> Corpses;
    TMap<uint32, int32> Materialised;          // squad id -> living actors
    TMap<uint64, TArray<int32>> Hash;          // 2 m cells -> actor indices, rebuilt each frame
    int32 Side = 0, OpenCells = 0, System = 0, Planet = 0;
    double TickDebt = 0, FieldDebt = 0, LostAt = 0;
    bool bArenaReady = false, bHoldDirector = false;
    FCosts Cost;
    // Gore, local to each machine.
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Droplets;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fragments;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Splats;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> AcidDiscs;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> AcidCores;
    UPROPERTY() TArray<TObjectPtr<AVoyagerSiegeCache>> CacheActors;
    lc::Rng LootRng, CacheRng;                  // what a crate holds, and where crates stand: two streams, so frame timing never reorders draws
    uint32 PoolMask = 0; int32 PoolCount = -1, ShownPools = 0, PendingCaches = 0;
    void BuildPendingCaches(int32 Budget);
    void PlaceCaches(int32 Count);
    void PresentPools();
    void AddPool(const FVector& At, double Now);
    double ServerSeconds() const;
    // Weather, local to each machine (VoyagerCityfallWeather.cpp).
    UPROPERTY() TObjectPtr<class UExponentialHeightFogComponent> Mist;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RainStreaks;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RainMaterial;
    UPROPERTY() TObjectPtr<class UPointLightComponent> Flash;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Bolt;
    struct FRainDrop { float X = 0, Y = 0, Height = 0, Speed = 2000; };
    TArray<FRainDrop> Rain;
    static constexpr int32 BoltSegments = 12;
    float MistNow = 0, RainNow = 0, FlashLeft = 0, FlashPeak = 0, DimNow = 0, DimApplied = 0;
    TWeakObjectPtr<class AVoyagerWorld> SkyOwner; FLinearColor MistColour = FLinearColor(.4f, .45f, .5f);
    int32 RainShownNow = 0, StrikesPresented = 0; uint8 StreakWeather = 255; bool bBoltShown = false;
    void BuildWeather();
    void TickWeather(float DeltaSeconds);
    struct FParticle { FVector Position, Velocity; double FloorRadius = 0; float Life = 0, Size = 1; bool bFragment = false; };
    TArray<FParticle> Particles;
    int32 SplatCursor = 0, SplatsLaid = 0;
    void BuildGorePools();
    void TickGore(float DeltaSeconds);
    void Burst(const FVector& At, const FVector& Direction, int32 Drops, int32 Bits, float Speed, FRandomStream& Random);
    void LaySplat(const FVector& At, const FVector& Normal, float Radius);

    lc::SiegeArena Arena() const;
    void BakeArena();
    void StartRun(int32 Seed);
    void StepCore();
    void RebuildField();
    void SyncSurvivors();
    void MaterialiseSquads();
    void TickMonsters(float DeltaSeconds);
    void RetireMonster(int32 Index, bool bReturnToSquad);
    FSurvivorState* StateFor(const AController* Controller);
    AVoyagerCharacter* NearestSurvivor(const FVector& From, double& OutDistance) const;
    void Publish();
    void ApplyStrike(const lc::SiegeStrike& Strike);
};
