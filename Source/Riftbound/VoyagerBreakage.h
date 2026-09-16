#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerBreakage.generated.h"
class UVoyagerSave;
class AVoyagerDestruction;
namespace lc { struct Scorch; }

/** One breakable world instance as its presenter describes it: a tree, boulder, shrub, street
 * fixture or landmark. Position is the body's centre; the visual mesh may sit off-centre. */
struct FVoyagerBreakTarget
{
    int32 Planet=0;
    uint8 Kind=0;                              // lc::BreakKind
    uint64 Key=0;
    FVector Position=FVector::ZeroVector;
    FVector Up=FVector::UpVector;
    FQuat Rotation=FQuat::Identity;
    FVector SizeCm=FVector(100);               // the body's box
    int32 ThresholdSizeCm=0;                   // height or largest extent, for the break rule
    FLinearColor Tint=FLinearColor::White;
    uint8 Material=0;                          // EVoyagerDebrisMaterial
    uint8 VisualMesh=0;                        // EVoyagerDebrisVisual
    FVector VisualScale=FVector::OneVector;
    float VisualOffsetCm=0;                    // visual origin along the body's Z from its centre
    int32 Pieces=1;                            // 1 topples whole; more shatters into that many chunks
    bool bTopple=false;                        // fall over rather than fly apart
    bool bGlow=false;
};

/** Implemented by the actors that draw breakable instances. Registration is by class: the
 * breakage system finds vegetation, settlements and the world builder itself. */
class IVoyagerBreakableSource
{
public:
    virtual ~IVoyagerBreakableSource(){}
    /** Instances within Reach of Centre on Planet, for a blast. */
    virtual void CollectBreakables(int32 Planet,const FVector& Centre,double Reach,TArray<FVoyagerBreakTarget>& Out)=0;
    /** The instance a trace hit, when this presenter drew it. */
    virtual bool ResolveBreakableHit(const FHitResult& Hit,FVoyagerBreakTarget& Out)=0;
    /** A key of one of this presenter's kinds is broken. bFresh: broken now, on this machine's
     * clock, rather than restored or received on arrival. */
    virtual void PresentBroken(int32 Planet,uint8 Kind,uint64 Key,bool bFresh)=0;
    /** Ground within Radius of Centre on Planet is burnt. */
    virtual void PresentScorch(int32 Planet,const FVector& Centre,double Radius,bool bFresh){}
};

/** Sorted unique keys of one (system, planet, kind, slice) record, or the packed scorches of one
 * (system, planet). Packed counts and raw values on the wire; malformed counts are refused. */
USTRUCT()
struct FVoyagerBreakagePayload
{
    GENERATED_BODY()
    UPROPERTY() TArray<uint64> Keys;
    UPROPERTY() TArray<int32> Fields;
    bool NetSerialize(FArchive& Ar,UPackageMap* Map,bool& bOutSuccess);
};
template<> struct TStructOpsTypeTraits<FVoyagerBreakagePayload> : public TStructOpsTypeTraitsBase2<FVoyagerBreakagePayload>
{
    enum { WithNetSerializer = true };
};

/** A saved record: keys are sorted and unique; Kind 255 holds scorches as four fields each. */
USTRUCT()
struct FVoyagerBrokenRecord
{
    GENERATED_BODY()
    UPROPERTY() int32 System=1;
    UPROPERTY() int32 Planet=0;
    UPROPERTY() uint8 Kind=0;
    UPROPERTY() uint8 Slice=0;
    UPROPERTY() TArray<uint64> Keys;
    UPROPERTY() TArray<int32> Fields;
};

/** One replicated slice of the active system's breakage. At most 4,096 keys or 2,048 scorches,
 * so no actor update approaches Unreal's 64 KB cap. */
UCLASS(NotPlaceable)
class RIFTBOUND_API AVoyagerBreakageShard : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerBreakageShard();
    virtual void BeginPlay() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(Replicated) int32 System=0;
    UPROPERTY(Replicated) int32 Planet=0;
    UPROPERTY(Replicated) uint8 Kind=0;
    UPROPERTY(Replicated) uint8 Slice=0;
    UPROPERTY(ReplicatedUsing=OnRep_Payload) FVoyagerBreakagePayload Payload;
    static constexpr uint8 ScorchKind=255;
private:
    UFUNCTION() void OnRep_Payload();
};

/** Whole-instance breakage: trees, boulders, shrubs, street fixtures and landmarks break as one
 * piece and stay broken; blasts burn ground cover in scorch discs that stay. The authority
 * applies damage through the pure rules in livingcity/world/Breakage.h, keeps the records for
 * every visited system, saves them, and publishes the active system's records in slices.
 * Presenters hide what is broken and the debris pool animates the fall. */
UCLASS()
class RIFTBOUND_API AVoyagerBreakage : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerBreakage();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    static AVoyagerBreakage* Find(const UWorld* World);
    /** Every machine: is this instance broken? */
    bool IsBroken(int32 System,int32 Planet,uint8 Kind,uint64 Key) const;
    /** Every machine: is this planet-relative point inside a scorch? */
    bool IsScorched(int32 System,int32 Planet,const FVector& PlanetRelativeCm) const;
    /** Every machine: the scorches of a planet, as planet-relative centimetres. */
    void GetScorches(int32 System,int32 Planet,TArray<lc::Scorch>& Out) const;
    int32 BrokenCount(int32 System,int32 Planet,uint8 Kind) const;
    int32 ScorchCount(int32 System,int32 Planet) const;
    /** Changes whenever presented breakage may have changed. */
    int32 Revision() const{return HasAuthority()?AuthorityRevision:ClientRevision;}
    // Authority.
    /** Damage one instance; true when it breaks now. Transient damage accumulates until then. */
    bool ApplyDamage(const FVoyagerBreakTarget& Target,float Damage,AController* DamageInstigator,const FVector& From);
    /** A blast: every presenter's instances within the structural reach take falling-off damage,
     * and ground cover inside the scorch radius burns. */
    void ApplyBlast(const FVector& Centre,float Radius,float Damage,AController* DamageInstigator);
    /** A trace hit on a breakable instance. */
    bool DamageHit(const FHitResult& Hit,float Damage,AController* DamageInstigator);
    void SaveTo(UVoyagerSave* Save) const;
    void RestoreFrom(const UVoyagerSave* Save);
    /** Clients: a slice arrived or changed. */
    void NotifyShard(AVoyagerBreakageShard* Shard);
    double LastBlastMilliseconds() const{return LastBlastMs;}
    /** Where the last blast spent its time: collecting candidates, applying and presenting breaks
     * (including their bodies), and the scorch. */
    double LastCollectMilliseconds() const{return LastCollectMs;}
    double LastApplyMilliseconds() const{return LastApplyMs;}
    double LastScorchMilliseconds() const{return LastScorchMs;}
    int32 LastBlastBroken() const{return LastBroken;}
    int32 LastBlastBodies() const{return LastBodies;}
    int32 RefusedFull() const{return Refused;}
    /** Presenters of breakable instances on this machine. */
    static void GatherSources(const UWorld* World,TArray<IVoyagerBreakableSource*>& Out);
private:
    struct FRecord { TArray<uint64> Keys; };
    struct FScorchRecord { TArray<int32> Fields; };
    static uint64 RecordKey(int32 System,int32 Planet,uint8 Kind,uint8 Slice);
    static uint32 PlanetKey(int32 System,int32 Planet);
    bool Break(const FVoyagerBreakTarget& Target,AController* DamageInstigator,const FVector& From);
    void Emit(const FVoyagerBreakTarget& Target,const FVector& From);
    void Present(int32 Planet,uint8 Kind,uint64 Key,bool bFresh);
    void PresentScorch(int32 Planet,const FVector& Centre,double Radius,bool bFresh);
    void PublishShard(int32 System,int32 Planet,uint8 Kind,uint8 Slice);
    void PublishAll();
    int32 ShardIndex(int32 Planet,uint8 Kind,uint8 Slice) const;
    const TArray<uint64>* KeysOf(int32 System,int32 Planet,uint8 Kind,uint8 Slice) const;
    const TArray<int32>* ScorchFieldsOf(int32 System,int32 Planet) const;
    // Authority records for every system; keyed by RecordKey and PlanetKey.
    TMap<uint64,FRecord> Records;
    TMap<uint32,FScorchRecord> Scorches;
    // Damage taken so far by instances that have not broken. Session state, not saved.
    TMap<uint64,float> Partial;
    UPROPERTY() TArray<TObjectPtr<AVoyagerBreakageShard>> Shards;
    // Client copies of the active system's slices, keyed like the authority records.
    TMap<uint64,FRecord> ClientRecords;
    TMap<uint32,FScorchRecord> ClientScorches;
    int32 ActiveSystem=INDEX_NONE;
    int32 AuthorityRevision=1,ClientRevision=1;
    // A blast saves once after every break it caused, not once per break, and looks the
    // presenters and the destruction system up once rather than per break.
    bool bBatching=false,bSaveOwed=false;
    TArray<IVoyagerBreakableSource*> BatchSources;
    TWeakObjectPtr<AVoyagerDestruction> BatchDestruction;
    int32 LastBroken=0,LastBodies=0,Refused=0;
    double LastBlastMs=0,LastCollectMs=0,LastApplyMs=0,LastScorchMs=0;
};
