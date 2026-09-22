#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerTowerInterior.generated.h"
class UInstancedStaticMeshComponent;

/** One Asterion tower built for real, in place of its exterior massing.
 *
 * The skyline is exterior fabric and always will be - an ecumenopolis has far too many
 * towers to simulate. What this does instead is the pattern the project uses everywhere
 * else: a bounded number of towers within reach of a player are promoted to real geometry
 * - floor slabs, glazed perimeter, a stair core, a corridor and partitioned rooms - and
 * demoted back to fabric when the player leaves. Walk up to any tower and you can go in;
 * the cost does not grow with the size of the city.
 *
 * Both this and the skyline read the same `VoyagerTowerPlan`, so a promoted tower's floors
 * land exactly inside the silhouette the player was just looking at.
 */
USTRUCT()
struct FVoyagerPromotedTower
{
    GENERATED_BODY()
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Meshes;
    uint64 Cell=0;
    int32 Block=INDEX_NONE;
    /** The storey window currently built, which follows the player up the stairs. */
    int32 FirstStorey=0,StoreyCount=0;
    int32 Storeys=0;
    FVector Origin=FVector::ZeroVector,Up=FVector::UpVector;
    double GroundCm=0;
};

UCLASS()
class RIFTBOUND_API AVoyagerTowerInterior : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerTowerInterior();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    static AVoyagerTowerInterior* Find(const UWorld* World);
    int32 PromotedCount() const{return Towers.Num();}
    int32 InstanceCount() const;
    /** Storeys currently standing across every promoted tower. */
    int32 BuiltStoreyCount() const;
    /** How many towers may stand at once, and how far a player promotes one. */
    static constexpr int32 MaxPromoted=4;
    static constexpr double PromoteRangeCm=11000.0;
    static constexpr double DemoteRangeCm=14000.0;
    /** Storeys built around the player's own; the window slides as they climb. */
    static constexpr int32 StoreyWindow=9;
    static constexpr int32 WindowSlack=3;
private:
    void Build(FVoyagerPromotedTower& Tower);
    void Release(int32 Index);
    UPROPERTY() TArray<FVoyagerPromotedTower> Towers;
    int32 BuiltSystem=INDEX_NONE;
};
