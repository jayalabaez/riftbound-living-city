#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "VoyagerExcavation.generated.h"
class UVoyagerSave;
class AVoyagerExcavationCell;
namespace lc { struct ExcavationPrimitive; struct ExcavationCell; }

/** One system's excavation archive as saved: our VEX1 packing (zlib, Base64), or an unreadable
 * blob kept opaque and written back unchanged so a bad file never erases digs. */
USTRUCT()
struct FVoyagerExcavationArchive
{
    GENERATED_BODY()
    UPROPERTY() int32 System=0;
    UPROPERTY() FString Packed;
};

/** A record cell on every peer: the packed primitives of one level-13 cell of one planet.
 * Fields holds count x 5 integers in the pure header's packed form and is shared, never
 * edited in place, so save capture copies references only. */
struct FVoyagerExcavationCellData
{
    int32 System=0;
    uint32 Key=0;
    int32 Revision=0;
    uint64 Digest=0;
    TSharedPtr<const TArray<int32>> Fields;
    FBox Bounds=FBox(ForceInit);       // planet-relative centimetres: the union of the primitive boxes
    bool bStale=false;                 // a client copy whose actor left relevancy
    int32 PrimitiveCount() const{return Fields.IsValid()?Fields->Num()/5:0;}
};

/** Everything the save encoder needs, as shared references copied on the game thread. */
struct FVoyagerExcavationSaveInput
{
    int32 ActiveSystem=0;
    uint64 ActiveTerrainSignature=0;
    TArray<FVoyagerExcavationCellData> ActiveCells;          // sorted by key
    TMap<int32,TSharedPtr<const FString>> Archives;           // every other system, packed
};

enum class EVoyagerCutSource : uint8 { Tool, Bolt, Charge, Blast, Audit };

/** A cut the authority queues: a sphere in world space, as a crater or a tunnel bore. */
struct FVoyagerExcavationCutRequest
{
    FVector WorldCentre=FVector::ZeroVector;
    double RadiusCm=0;
    uint8 Kind=0;                      // lc::ExcavationKind: 0 crater, 1 tunnel
    EVoyagerCutSource Source=EVoyagerCutSource::Audit;
    TWeakObjectPtr<AController> Instigator;
};

/** What one applied cut did. Outcome is lc::ExcavationOutcome: 0 Applied, 1 Extended, 2 NoSolid,
 * 3 BelowFloor, 4 TooDeep, 5 Invalid, 6 WrongCell, 7 Saturated. */
struct FVoyagerExcavationCutOutcome
{
    uint8 Outcome=5;
    int32 Planet=INDEX_NONE;
    uint32 CellKey=0;
    int32 RadiusCm=0;
    int64 RemovedSolidCm3=0;
    bool bProtected=false;             // refused, or shrunk, by a protected volume
    bool bRecordFull=false;            // refused: the system's cell cap or a saturated cell
    bool bUnreadable=false;            // refused: this system's archive could not be read
    double Milliseconds=0;
    bool Changed() const{return Outcome<=1;}
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnVoyagerExcavationChanged,int32 /*System*/,int32 /*Planet*/,const FBox& /*PlanetRelativeBounds*/);

/** Tunables from Content/CityData/excavation.json, clamped. */
struct FVoyagerExcavationSettings
{
    int32 MaxDepthBelowSurfaceCm=40000;
    double ProtectedSitePaddingCm=3000,ProtectedSlabDepthCm=4000,ProtectedPoleRadiusCm=8000,ProtectedPoleDepthCm=4000;
    double RelevancyCm=45000;
    float SaveDebounceSeconds=5.f,FlushIntervalSeconds=.1f;
    int32 QueueCapacity=1024,CutsPerFrame=8;
    double CutBudgetMs=1.0;
    int32 MaxCellsPerSystem=4096,SoftPrimitiveCap=32768,HardPrimitiveCap=65536;
};

/** One replicated record cell of the active system. Dormant until the authority edits it; at
 * most 1,280 fields, about 7 KB when saturated, far below the 64 KB actor update cap. */
UCLASS(NotPlaceable)
class RIFTBOUND_API AVoyagerExcavationCell : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerExcavationCell();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual bool IsNetRelevantFor(const AActor* RealViewer,const AActor* ViewTarget,const FVector& SrcLocation) const override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(Replicated) int32 System=0;
    UPROPERTY(Replicated) uint32 CellKey=0;
    UPROPERTY(Replicated) uint64 Digest=0;
    UPROPERTY(Replicated) TArray<int32> Fields;
    UPROPERTY(ReplicatedUsing=OnRep_Revision) int32 Revision=0;
    /** Authority only: world-space bounds of the record, for relevancy; deep tunnels are far from
     * the actor's location. */
    FBox WorldBounds=FBox(ForceInit);
private:
    UFUNCTION() void OnRep_Revision();
};

/** The excavation store on every peer (D-048 A1 S3). The authority applies queued cuts through
 * the pure rules in livingcity/world/Excavation.h, keeps every system's records, saves them as
 * VEX1 archives and replicates the active system's cells; clients restore whole cells and never
 * run the rules. Nothing here presents geometry: presenters listen to OnExcavationChanged. */
UCLASS()
class RIFTBOUND_API UVoyagerExcavationSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual TStatId GetStatId() const override;
    static UVoyagerExcavationSubsystem* Find(const UWorld* World);
    static const FVoyagerExcavationSettings& Settings();

    // Every peer.
    /** The active system's cells, keyed by (system << 32 | cell key). */
    const TMap<uint64,FVoyagerExcavationCellData>& Cells() const{return Registry;}
    int32 CellCount() const{return Registry.Num();}
    int32 PrimitiveCount() const;
    /** Is this planet-relative point inside any recorded primitive of the active system? */
    bool IsCarved(int32 System,int32 Planet,const FVector& PlanetRelativeCm) const;
    /** Changes whenever a cell changes on this machine. */
    int32 Revision() const{return GlobalRevision;}
    FOnVoyagerExcavationChanged OnExcavationChanged;
    /** The digest of every cell of the system, folded in key order: equal on peers that agree. */
    uint64 SystemDigest(int32 System) const;
    /** Primitives of the system's planet whose boxes meet Bounds, unpacked. */
    void GatherNearby(int32 System,int32 Planet,const FBox& PlanetRelativeBounds,TArray<lc::ExcavationPrimitive>& Out) const;

    // Authority.
    /** Queue a cut; false when the queue is full (logged as an error) or this machine is not the authority. */
    bool QueueCut(const FVoyagerExcavationCutRequest& Request);
    /** Apply one cut now, on the same path the queue uses; true when the record changed. */
    bool CutNow(const FVoyagerExcavationCutRequest& Request,FVoyagerExcavationCutOutcome& Outcome);
    // Authority-only construction of one fixed, reviewed capital metro segment. No arbitrary coordinates.
    bool ConstructMetroSegment(int32 Segment);
    /** A conservative lower bound on the distance from a planet-relative point to the protected
     * volumes of D-048 A1: the whole city planet, settlement slabs and the north-pole clearing. */
    double ProtectionDistanceCm(int32 System,int32 Planet,const FVector& PlanetRelativeCm) const;
    bool IsCarvedAuthoritative(int32 System,int32 Planet,const FVector& PlanetRelativeCm) const{return IsCarved(System,Planet,PlanetRelativeCm);}
    void CaptureSaveInput(FVoyagerExcavationSaveInput& Out) const;
    /** Worker-safe: packs the input into archives, one per system, in system order. */
    static TArray<FVoyagerExcavationArchive> Encode(const FVoyagerExcavationSaveInput& Input);
    /** Restores every archive; the active system's cells are decoded now, the rest on arrival. */
    void RestoreFrom(const UVoyagerSave* Save,int32 SystemSeed);
    bool IsSystemReadable(int32 System) const{return !Unreadable.Contains(System);}
    /** Terrain heights sampled at 26 fixed directions per planet, so a retuned planet is noticed. */
    static uint64 TerrainSignature(int32 System);
    /** The signature carried by the archive a system was restored from, 0 when none. */
    uint64 RestoredSignature(int32 System) const{const uint64* Found=ArchivedSignatures.Find(System);return Found?*Found:0;}
    /** Audits: no debounce, so every commit requests a save at once. */
    void SetSaveDebounce(bool bEnabled){bDebounce=bEnabled;}
    // Statistics for audits and logs.
    int32 QueuedCuts() const{return Queue.Num()-QueueHead;}
    int32 DroppedCuts() const{return Dropped;}
    int32 AppliedCuts() const{return Applied;}
    int32 RefusedFull() const{return Full;}
    int32 RefusedProtected() const{return Protected;}
    int32 MergesRun() const{return Merges;}
    int32 RejectedReplicas() const{return Rejected;}
    int32 RejectedRestores() const{return RestoreRejected;}
    int32 SavesRequested() const{return SaveRequests;}
    double WorstCutMilliseconds() const{return WorstCutMs;}
    double LastDecodeMilliseconds() const{return LastDecodeMs;}
    const FVoyagerExcavationCutOutcome& LastOutcome() const{return Last;}

    // Clients.
    void ApplyReplica(AVoyagerExcavationCell* Cell);
    void ForgetReplica(AVoyagerExcavationCell* Cell);
private:
    struct FDecoded { TArray<FVoyagerExcavationCellData> Cells; uint64 TerrainSignature=0; };
    static uint64 DedupKey(int32 System,uint32 Key){return (uint64(uint32(System))<<32)|Key;}
    bool IsAuthority() const;
    bool ApplyCut(const FVoyagerExcavationCutRequest& Request,FVoyagerExcavationCutOutcome& Outcome,bool bMetro=false);
    /** Changed: bounds the edit is known to touch (the cut). Listeners are told the bounds of
     * every primitive the new record holds and the old one did not, with Changed (D-067): what
     * the edit newly carves, a merge's cover included. Returns those bounds. */
    FBox SetCell(int32 System,uint32 Key,TArray<int32>&& Fields,int32 Revision,bool bBroadcast,const FBox* Changed=nullptr);
    void InstallDecoded(int32 System,FDecoded& Decoded);
    void CompactOnce(int32 System,int32 Planet,uint32 PreferredKey);
    void DestroyActors();
    void PublishCell(const FVoyagerExcavationCellData& Cell);
    void FlushActors(double Now,bool bForce);
    void SwitchSystem(int32 NewSystem);
    void RequestSave(double Now);
    static bool Decode(const FString& Packed,int32 ExpectedSystem,FDecoded& Out,int32& RejectedCells,FString& Why);
    static FString EncodeSystem(int32 System,uint64 TerrainSignature,const TArray<FVoyagerExcavationCellData>& Cells);
    /** Surface crystals whose footing lies in what an edit newly carved settle onto the ground
     * under them; buried ones re-check their exposure (D-067). */
    void UndermineCrystals(int32 System,int32 Planet,const FBox& PlanetRelativeTouched);
    void RescanParked();
    TMap<uint64,FVoyagerExcavationCellData> Registry;
    // Authority: other systems stay packed; systems whose archives could not be read stay opaque.
    TMap<int32,TSharedPtr<const FString>> Archived;
    TSet<int32> Unreadable;
    TMap<int32,uint64> ArchivedSignatures;
    mutable TMap<int32,uint64> SignatureCache;
    UPROPERTY() TMap<uint32,TObjectPtr<AVoyagerExcavationCell>> Actors;
    TSet<uint32> PendingFlush;
    TArray<FVoyagerExcavationCutRequest> Queue;
    int32 QueueHead=0;
    // Clients: cells that arrived for another system than the state's, kept until it matches.
    UPROPERTY() TArray<TObjectPtr<AVoyagerExcavationCell>> Parked;
    int32 ActiveSystem=INDEX_NONE;
    int32 GlobalRevision=1,NextRevision=1;
    int32 Dropped=0,Applied=0,Full=0,Protected=0,Merges=0,Rejected=0,RestoreRejected=0,SaveRequests=0;
    double WorstCutMs=0,LastDecodeMs=0,LastFlush=0,LastSave=-1e9;
    bool bSaveOwed=false,bDebounce=true;
    FVoyagerExcavationCutOutcome Last;
};
