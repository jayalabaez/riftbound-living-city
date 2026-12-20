#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerHangar.generated.h"

class AVoyagerShip;
class UInstancedStaticMeshComponent;

// Coordinates relative to the flight deck floor, not the terrain surface.
UCLASS()
class RIFTBOUND_API AVoyagerHangar : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerHangar();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    static AVoyagerHangar* Find(const UWorld* W);
    static FTransform Datum();
    static FVector Bay(int32 Index);
    static bool Inside(FVector Where);
    static bool OverPad(FVector Where);
    static int32 Berth(const AVoyagerShip* Ship);
    static AVoyagerShip* Closest(const APawn* Pawn);
    bool Toggle(bool Open);
    bool Clear()const{return Slide>=.999f;}
    bool Closed()const{return Slide<=.001f;}
    bool Opening()const{return bOpening;}
    bool Dock(AVoyagerShip* Ship);
    void Stock(int32 ActiveModel);
    void Shutdown();
    void Build();
private:
    UPROPERTY(Replicated) bool bOpening=false;
    UPROPERTY(Replicated) double Started=-10;
    UPROPERTY(Replicated) float Initial=0;
    UPROPERTY() TObjectPtr<USceneComponent> Leaves[2];
    float Slide=0;
};
