#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerHollow.generated.h"

class UInstancedStaticMeshComponent;
struct FHollowFolk;

// A resident set of presentation components only while a crew is in range.
// Local X follows the illuminated flight corridor. Z=0 is the promenade.
UCLASS()
class RIFTBOUND_API AVoyagerHollow : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerHollow();
    virtual void Tick(float Delta) override;
    void Stream(double Distance);
private:
    void BuildRock();
    void BuildCity();
    void BuildPort();
    void BuildGrottos();
    void UpdateFolk(float Delta,const FVector& LocalViewer);
    void Part(FName Finish,FVector Local,FVector SizeCm,FRotator Rotation=FRotator::ZeroRotator,bool Solid=false,FName Shape=TEXT("Cube"));
    void Flush();
    TSharedPtr<FHollowFolk> Folk;
    TMap<FName,TArray<FTransform>> Pending;
    UPROPERTY() TMap<FName,TObjectPtr<UInstancedStaticMeshComponent>> Groups;
    bool bRock=false,bPort=false,bCity=false,bPeople=false;
};
