#pragma once
#include "CoreMinimal.h"
/** Mirrors VoyagerUrban::Blocks without pulling the layout header into every consumer. */
constexpr int32 VoyagerUrbanBlocks=8;
#include "GameFramework/Actor.h"
#include "VoyagerEcumenopolis.generated.h"
class UInstancedStaticMeshComponent;
/** One instance the skyline emitted, remembered so a single tower's massing can step
 * aside when its interior is built in its place. */
struct FVoyagerUrbanPart
{
    int32 Mesh=0,Instance=0;
    FVector3f OriginalScale=FVector3f::OneVector;
};
USTRUCT()
struct FVoyagerUrbanCell
{
    GENERATED_BODY()
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Meshes;
    FVector Origin=FVector::ZeroVector;
    /** Every part, grouped by the block that emitted it. */
    TArray<FVoyagerUrbanPart> Parts;
    /** 65 prefix offsets into Parts: block B owns [BlockFirstPart[B], BlockFirstPart[B+1]). */
    TArray<int32> BlockFirstPart;
    TArray<uint8> BlockHidden;
};
/** Bounded exterior presentation. Detailed capital services remain in Settlement/CityLife. */
UCLASS()
class RIFTBOUND_API AVoyagerEcumenopolis : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerEcumenopolis();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    int32 ActiveCellCount() const{return Cells.Num();}
    int32 InstanceCount() const;
    static AVoyagerEcumenopolis* Find(const UWorld* World);
    /** Blocks across one cell, each side. */
    static constexpr int32 BlocksPerCell=VoyagerUrbanBlocks*VoyagerUrbanBlocks;
    /** Hides or restores one block's exterior massing. The interior presenter calls this
     * while a tower is promoted, so the player is never inside a solid box. Returns false
     * when the cell is not streamed in. */
    bool SetBlockHidden(uint64 Cell,int32 Block,bool bHideBlock);
    bool IsCellBuilt(uint64 Cell) const{return Cells.Contains(Cell);}
    /** The streamed fine cells, nearest first, for whoever needs to walk them. */
    void GetBuiltCells(TArray<uint64>& Out) const;
private:
    void Build(uint64 Key);
    void BuildBoulevard(uint64 Key,FVoyagerUrbanCell& Cell);
    void Remove(uint64 Key);
    UPROPERTY() TMap<uint64,FVoyagerUrbanCell> Cells;
    int32 BuiltSystem=INDEX_NONE;
};
