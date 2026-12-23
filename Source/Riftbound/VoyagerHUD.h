#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "VoyagerHUD.generated.h"

UCLASS()
class RIFTBOUND_API AVoyagerHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
    /** D-048 A1 S6: the on-foot altitude line underground, for the HUD and its audit. */
    static FString DepthReadout(double SurfaceAltitudeCm);
private:
    void DrawBastion(class AVoyagerController* PC,const class AVoyagerState* State,float Scale,float Top,bool WarningsOnly);
    void DrawDogfight(class AVoyagerController* PC,class AVoyagerShip* Ship,float Scale,int32 System);
    void DrawRush(AVoyagerController* PC,AVoyagerShip* Ship,float Scale);
    void DrawMissileWarning(AVoyagerController* PC,AVoyagerShip* Ship,float Scale);
    void DrawNavigation(class AVoyagerController* Controller);
    bool bMapSpace=false;
    int32 MapModeSystem=INDEX_NONE;
    double NextMapSample=0;
    int32 MapSystem=INDEX_NONE,MapPlanet=INDEX_NONE,MapSite=INDEX_NONE;
    struct FMapBuilding{FVector Corners[4];FVector Door;int32 Role=0;};
    TArray<FMapBuilding> MapBuildings;
    void DrawCityPhone(class AVoyagerController* Controller);
    void DrawBackpack(class AVoyagerController* Controller);
    void DrawCityGuide(class AVoyagerController* Controller);
    double NextGuideSample=0;
    int32 GuideSystem=INDEX_NONE,GuideCity=INDEX_NONE,GuideMode=INDEX_NONE,GuideBuilding=INDEX_NONE;
    FVector GuideDoor=FVector::ZeroVector,GuideUp=FVector::UpVector;
    FString GuideBuildingName;
    TWeakObjectPtr<APawn> TrackedPawn;
    double PreviousSampleTime = 0.0;
    double DisplayedSpeedCm = 0.0;
    double RadialSpeedCm = 0.0;
    int32 PreviousSystem = INDEX_NONE;
    double NextCitySample = 0;
    int32 NearbySite = 0, InsideBuilding = INDEX_NONE, ClosestBuilding = INDEX_NONE, CityPopulation = 0;
    FString InteriorName;
    FVector ClosestDoor = FVector::ZeroVector;
};
