#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerMetro.generated.h"
class AVoyagerCharacter;
class UPointLightComponent;
class UInstancedStaticMeshComponent;
UCLASS()
class RIFTBOUND_API AVoyagerMetro : public AActor {
    GENERATED_BODY()
public:
    AVoyagerMetro();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    static AVoyagerMetro* Find(const UWorld* World);
    bool TryInteract(AVoyagerCharacter* Pawn);
    FString Prompt(const AVoyagerCharacter* Pawn) const;
    UPROPERTY(Replicated) bool bReady=false;
    UPROPERTY(Replicated) TArray<TObjectPtr<AVoyagerCharacter>> Riders;
private:
    void Build();
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Structure;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rail;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Lights;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Train;
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> Signs;
    UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> CabinLights;
    TArray<FTransform> CarParts;
    TArray<TWeakObjectPtr<AVoyagerCharacter>> LocalRiders;
    int32 NextSegment=0;
    double NextBuild=0;
    bool bBuilt=false;
};
