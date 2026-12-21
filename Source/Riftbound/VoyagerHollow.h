#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerHollow.generated.h"

class UInstancedStaticMeshComponent;
struct FHollowFolk;
struct FHollowInterior;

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
    void EndPlay(const EEndPlayReason::Type Reason) override;
    bool NearbyResident(const FVector& WorldPosition,int32& Ordinal) const;
    bool HasRooms(int32 Index,int32 Floor) const;
    int32 ActiveRooms() const;
private:
    void BuildRock();
    void BuildCity();
    void BuildPort();
    void BuildLobby(int32 Index);
    void BuildRooms(int32 Index,int32 Floor);
    void UpdateInteriors();
    void Sign(const TCHAR* Text,FVector Local,FRotator Rotation,float Size);
    float InteriorCooldown=0.f;
    TMap<int32,TSharedPtr<FHollowInterior>> Interiors;
    FHollowInterior* Staging=nullptr;
    void BuildGrottos();
    void UpdateFolk(float Delta,const FVector& LocalViewer);
    void Part(FName Finish,FVector Local,FVector SizeCm,FRotator Rotation=FRotator::ZeroRotator,bool Solid=false,FName Shape=TEXT("Cube"));
    void Flush();
    TSharedPtr<FHollowFolk> Folk;
    TMap<FName,TArray<FTransform>> Pending;
    UPROPERTY() TMap<FName,TObjectPtr<UInstancedStaticMeshComponent>> Groups;
    bool bRock=false,bPort=false,bCity=false,bPeople=false;
};
