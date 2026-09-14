#include "VoyagerUrbanLayout.h"
#include "VoyagerSettlement.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerUrbanRegression,"Riftbound.Voyager.Home.SpatialAddressAndMap",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVoyagerUrbanRegression::RunTest(const FString&)
{
    for(int32 Face=0;Face<6;++Face)for(double U:{-.999,-.25,0.,.75,.999})for(double V:{-.999,0.,.999})
    {const FVector D=VoyagerUrban::Direction(Face,U,V);int32 F;double A,B;VoyagerUrban::Address(D,F,A,B);
        TestEqual(TEXT("Face round trip"),F,Face);TestTrue(TEXT("Cube seam direction round trip"),VoyagerUrban::Direction(F,A,B).Equals(D,1e-10));
        const auto K=VoyagerUrban::Key(F,11,1000,1200);TestEqual(TEXT("Key X"),VoyagerUrban::X(K),1000);TestEqual(TEXT("Key Y"),VoyagerUrban::Y(K),1200);
        const FVector Point=Voyager::SurfacePoint(Voyager::HomeSystem,0,D,125);
        TestTrue(TEXT("Same spherical datum from street to orbit"),FMath::Abs(Voyager::SurfaceAltitude(Voyager::HomeSystem,0,Point)-125)<.0001);
        TestTrue(TEXT("Opposite directions distinct deterministic building fields"),VoyagerUrban::BuildingSeed(K,2,3)!=VoyagerUrban::BuildingSeed(K,3,2));}
    TestFalse(TEXT("Other worlds are preserved"),Voyager::IsCityPlanet(42,0));
    TestFalse(TEXT("Other home-system planets preserved"),Voyager::IsCityPlanet(Voyager::HomeSystem,1));
    // Archive compatibility is the exact role at each index, not just a role census.
    for(int32 System:{1,42,9001})for(int32 Planet=0;Planet<Voyager::PlanetCount;++Planet)
        for(int32 Site=0;Site<AVoyagerSettlement::SitesPerPlanet;++Site)for(int32 Index=0;Index<AVoyagerSettlement::BuildingCount();++Index)
        {FVoyagerBuildingInfo B;TestTrue(TEXT("Legacy plot resolves"),AVoyagerSettlement::GetBuildingInfo(System,Planet,Site,Index,B));TestEqual(TEXT("Existing archive building kinds retained"),B.Role,Index%6);}
    int32 HomeChanges=0;
    for(int32 Index=0;Index<AVoyagerSettlement::BuildingCount();++Index)
    {FVoyagerBuildingInfo B;AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,0,Index,B);HomeChanges+=B.Role!=Index%6;}
    TestTrue(TEXT("Home city uses new district roles"),HomeChanges>20);
    TestTrue(TEXT("Map switches at 60 km"),VoyagerUrban::SpaceMap(false,6000000));
    TestTrue(TEXT("Hysteresis holds at 58 km"),VoyagerUrban::SpaceMap(true,5800000));
    TestFalse(TEXT("Descending map returns at 54 km"),VoyagerUrban::SpaceMap(true,5400000));
    const FVector Origin(9e8,-8e8,3e8);const FQuat Rotation=FRotator(73,39,-18).Quaternion();
    TestTrue(TEXT("Map uses local offsets at large world coordinates"),VoyagerUrban::LocalMap(Origin+Rotation.GetAxisY()*1000,Origin,Rotation.GetAxisY(),Rotation.GetAxisX(),.1).Equals(FVector2D(100,0),.001));
    return true;
}
#endif
