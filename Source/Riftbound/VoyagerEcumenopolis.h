#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerEcumenopolis.generated.h"
class UInstancedStaticMeshComponent;
USTRUCT()
struct FVoyagerUrbanCell
{
    GENERATED_BODY()
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Meshes;
    FVector Origin=FVector::ZeroVector;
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
private:
    void BuildBoulevard(FVoyagerUrbanCell& Cell);
    void Remove(uint64 Key);
    UPROPERTY() TMap<uint64,FVoyagerUrbanCell> Cells;
    int32 BuiltSystem=INDEX_NONE;
};
