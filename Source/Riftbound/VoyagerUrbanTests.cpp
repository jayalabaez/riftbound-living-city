#include "VoyagerUrbanLayout.h"
#include "VoyagerSettlement.h"
#include "VoyagerTransitLayout.h"
#include "VoyagerMetropolis.h"
#include "VoyagerArchitecture.h"
#include "VoyagerResidential.h"
#include "livingcity/destruct/BuildingStructure.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "VoyagerGameMode.h"
#include "VoyagerCityPayload.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerCityPayloadTest,"Riftbound.Voyager.Save.CityPayload",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVoyagerCityPayloadTest::RunTest(const FString&)
{
    auto* Save=NewObject<UVoyagerSave>();
    Save->WrittenSchema=UVoyagerSave::CurrentSchema;
    Save->Minerals=173;
    Save->DeferredCityCount=2;
    TArray<FVoyagerCityArchive> Cities;
    Cities.AddDefaulted(2);
    Cities[0].System=18;Cities[0].PackedState=TEXT("YWJjZA==");
    Cities[1].System=21;Cities[1].State={0,3,5,255};
    TArray<uint8> Bytes;
    if(!UGameplayStatics::SaveGameToMemory(Save,Bytes)||!VoyagerCityPayload::Append(Bytes,Cities))return false;
    auto* Loaded=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    TestTrue(TEXT("Packed and raw city records survive"),Loaded&&!Loaded->bInvalidCityPayload&&Loaded->Minerals==173&&
        Loaded->DeferredCityCount==0&&Loaded->CityArchives.Num()==2&&Loaded->CityArchives[0].PackedState==Cities[0].PackedState&&
        Loaded->CityArchives[1].State==Cities[1].State);
    Bytes.Last()^=1;
    auto* Bad=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    TestTrue(TEXT("Checksum failure rejects all records"),Bad&&Bad->bInvalidCityPayload&&Bad->CityArchives.IsEmpty());
    Bytes.SetNum(Bytes.Num()-14);
    Bad=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    TestTrue(TEXT("Short payload rejected"),Bad&&Bad->bInvalidCityPayload&&Bad->CityArchives.IsEmpty());
    return true;
}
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
    // Every relocated borough keeps its original seed and exact per-index building role.
    TestEqual(TEXT("Home world holds the system cities"),Voyager::CitySiteCount(Voyager::HomeSystem,0),15);
    for(int32 P=1;P<5;++P)TestEqual(TEXT("Home-system wilderness has no city services"),Voyager::CitySiteCount(Voyager::HomeSystem,P),0);
    for(int32 Key=0;Key<15;++Key)
    {
        const uint32 Original=Voyager::Hash(uint32(Voyager::PlanetSeed(Voyager::HomeSystem,Key/3))^uint32(Key%3+1)*73856093u);
        TestEqual(TEXT("Archive seed unchanged after relocation"),Voyager::CitySeed(Voyager::HomeSystem,0,Key),Original);
        for(int32 Index=0;Index<60;++Index)
        {
            FVoyagerBuildingInfo B;TestTrue(TEXT("Every destination has accessible building data"),AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,Key,Index,B));
            if(Key>=3)TestEqual(TEXT("Relocated archive role remains unchanged"),B.Role,Index%6);
            if(B.Role==4){TestTrue(TEXT("Inhabited high-rise has human-scale floors"),B.FloorCount==VoyagerResidential::Floors&&B.FloorHeight==480);for(int32 U=0;U<8;++U){const auto Unit=VoyagerResidential::Unit(B.Width,B.Depth,U);TestTrue(TEXT("Apartment is human scale"),Unit.MaxX-Unit.MinX>350&&Unit.MaxY-Unit.MinY>600);TestEqual(TEXT("Room address round trip"),VoyagerResidential::UnitAt(B.Width,B.Depth,FVector(Unit.X(),Unit.Y(),0)),U);TestTrue(TEXT("Stair strip is reserved"),Unit.MaxX<=B.Width*.5-720);}}
            TestEqual(TEXT("Relocated buildings lie on home planet"),Voyager::NearestPlanet(Voyager::HomeSystem,B.Floor),0);
            TestEqual(TEXT("Address inverse still finds the same building"),AVoyagerSettlement::FindBuildingAt(Voyager::HomeSystem,0,Key,B.InteriorPoint),Index);
        }
    }
    const double Quarter=2*(10400.-500.)+500.*UE_PI*.5;
    for(int32 Side=0;Side<4;++Side)for(double End:{Side*Quarter,Side*Quarter+19800.})
    {
        const auto A=VoyagerTransit::RoundedTransit(End-.001,10400.,500.),B=VoyagerTransit::RoundedTransit(End+.001,10400.,500.);
        TestTrue(TEXT("Transit curve and tangent are continuous across corners and seam"),std::hypot(A.x-B.x,A.y-B.y)<.003&&A.dx*B.dx+A.dy*B.dy>.99999);
    }
    for(int32 I=0;I<VoyagerMetropolis::ParkCount;++I)
        TestTrue(TEXT("Park mask excludes exterior and promoted towers"),VoyagerMetropolis::Reserved(VoyagerMetropolis::Direction(VoyagerMetropolis::Park(I)),0));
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerMetropolisRegression,"Riftbound.Voyager.Home.MetropolisReset",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVoyagerMetropolisRegression::RunTest(const FString&)
{
    using namespace VoyagerMetropolis;
    TSet<int32> Reached;Reached.Add(0);
    for(int32 Pass=0;Pass<DistrictCount;++Pass)for(int32 I=0;I<LinkCount;++I){const auto E=Link(I);if(Reached.Contains(E.X))Reached.Add(E.Y);if(Reached.Contains(E.Y))Reached.Add(E.X);}
    TestEqual(TEXT("All districts connected"),Reached.Num(),DistrictCount);
    for(int32 I=0;I<DistrictCount;++I)for(int32 J=I+1;J<DistrictCount;++J)
        TestTrue(TEXT("District footprints do not overlap"),(District(I)-District(J)).Size()>60000.);
    for(int32 I=0;I<LinkCount;++I)for(int32 J=0;J<=LinkSegments;++J){const auto P=LinkPoint(I,double(J)/LinkSegments);
        TestTrue(TEXT("District links remain outside the bridge cut"),P.Size()>=RingRadius-1.);
        TestTrue(TEXT("Shared road exclusion covers rendered route"),Reserved(Direction(P),1.));
        for(int32 D=0;D<DistrictCount;++D){const auto Local=P-District(D);TestFalse(TEXT("Connector avoids occupied plots"),Local.Size()<16500.);}}
    for(int32 Site=0;Site<DistrictCount;++Site){
        if(Site==0)continue;
        for(int32 X:{-1,1})for(int32 Y:{-1,1}){
            const FVector Up=Direction(District(Site)+FVector2D(X*21600.,Y*21600.));
            TestEqual(TEXT("District and street edges stay level"),Voyager::TerrainHeight(Voyager::HomeSystem,0,Up),0.);
        }
    }
    for(int32 Y:{-1,1})
        TestEqual(TEXT("Metro entrance stays level"),Voyager::TerrainHeight(Voyager::HomeSystem,0,Direction(FVector2D(6000,Y*26000.))),0.);
    for(int32 Branch=0;Branch<4;++Branch)
    {
        for(double T:{0.,.61,1.})
        {
            const auto P=Connector(Branch,T);
            const double Ground=Voyager::TerrainHeight(Voyager::HomeSystem,0,Direction(P));
            TestTrue(TEXT("Bridge has level approaches and spans the cut"),T==.61?Ground<-2400.:T==0?FMath::Abs(Ground)<1150.:Ground==0.);
            TestTrue(TEXT("Bridge deck stays at street elevation"),FMath::Abs((DeckPoint(P,0)-Voyager::PlanetCenter(Voyager::HomeSystem,0)).Size()-Voyager::PlanetRadius(Voyager::HomeSystem,0))<.1);
        }
    }
    TSet<int32> Seen;
    TArray<int32> Queue={0};Seen.Add(0);
    for(int32 I=0;I<Queue.Num();++I)
    {
        TArray<int32,TInlineAllocator<4>> Links;
        VoyagerTerraces::Links(Queue[I],Links);
        for(int32 Link:Links)if(!Seen.Contains(Link)){Seen.Add(Link);Queue.Add(Link);}
    }
    TestEqual(TEXT("All three promenades are connected"),Queue.Num(),AVoyagerSettlement::SidewalkNodes);
    for(int32 Site=0;Site<DistrictCount;++Site)
    {
        TArray<FVoyagerBuildingInfo> Lots;
        double Low=1.e9,High=-1.e9;
        for(int32 I=0;I<60;++I)
        {
            FVoyagerBuildingInfo A;
            if(!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,Site,I,A))return false;
            Low=FMath::Min(Low,A.Floor.Z);High=FMath::Max(High,A.Floor.Z);
            const auto Basis=Voyager::TangentRotation(Direction(District(Site))).Quaternion();
            const auto Origin=DeckPoint(District(Site),0.);
            for(int32 X:{-1,0,1})for(int32 Y:{-1,0,1})
            {
                const auto Corner=A.Floor+A.Forward*X*(A.Width*.5+225.)+A.Right*Y*(A.Depth*.5+225.);
                const FVector2D P(Basis.UnrotateVector(Corner-Origin));
                const double Angle=FMath::Atan2(P.Y,P.X);
                const int32 B=VoyagerTerraces::Band(I);
                if(P.Size()<VoyagerTerraces::Radius(B,Angle,Site)+655 ||
                    (B<2&&P.Size()>VoyagerTerraces::Radius(B+1,Angle,Site)-655)||
                    FMath::Min(FMath::Abs(P.X),FMath::Abs(P.Y))<655)
                    AddError(FString::Printf(TEXT("Apron intersects street site=%d plot=%d"),Site,I));
            }
            const auto Extent=[](const FVoyagerBuildingInfo& B,const FVector& Axis)
            {
                return FMath::Abs(B.Forward.Dot(Axis))*(B.Width*.5+225.)+
                    FMath::Abs(B.Right.Dot(Axis))*(B.Depth*.5+225.);
            };
            for(const auto& B:Lots)
            {
                bool Clear=false;
                for(const auto& Axis:{A.Forward,A.Right,B.Forward,B.Right})
                    if(FMath::Abs((A.Floor-B.Floor).Dot(Axis))>Extent(A,Axis)+Extent(B,Axis)){Clear=true;break;}
                if(!Clear)AddError(FString::Printf(TEXT("Overlapping aprons site=%d plots=%d,%d"),Site,I,B.Index));
            }
            Lots.Add(A);
        }
        if(Site==0)
        {
            AddInfo(FString::Printf(TEXT("Capital floor range %.1f m"),(High-Low)/100.));
            TestTrue(TEXT("Distinct hillside elevations"),High-Low>1450.);
        }
    }
    TSet<uint8> Forms;
    for(int32 I=0;I<120;++I)
    {
        const auto Profile=VoyagerArchitecture::Design(700001,I,0);
        Forms.Add(uint8(Profile.Form));
        double Last=0;
        for(int32 Level=0;Level<18;++Level)
        {
            const double Cut=Profile.Retreat(Level,18,3000.);
            TestTrue(TEXT("Upper floor retains stair landing and is supported"),Cut>=Last&&3000.-Cut>=1490.);
            TestEqual(TEXT("Apartments retain full room depth"),VoyagerArchitecture::Design(700001,I,4).Retreat(Level,18,3400.),0.);
            Last=Cut;
        }
    }
    TestEqual(TEXT("Distinct capital profiles"),Forms.Num(),6);
    const FVector Remote=Direction(FVector2D(1800000.,-750000.));
    TestTrue(TEXT("Terrain varies beyond the plain"),FMath::Abs(Voyager::TerrainHeight(Voyager::HomeSystem,0,Remote))>100.);
    TestFalse(TEXT("Remote wilderness is clear of all settlements"),AVoyagerSettlement::IsWithinSite(Voyager::HomeSystem,0,Remote,1200.));
    auto* Save=NewObject<UVoyagerSave>();Save->Minerals=713;Save->Upgrades=3;Save->Visited={5,3500005};
    for(int32 S:{1,Voyager::HomeSystem}){FVoyagerCityArchive C;C.System=S;Save->CityArchives.Add(C);
        for(int32 P:{0,1}){FVoyagerBuildingDamage B;B.System=S;B.Planet=P;Save->BuildingDamage.Add(B);FVoyagerBrokenRecord R;R.System=S;R.Planet=P;Save->Broken.Add(R);}}
    FVoyagerCityArchive PortArchive;PortArchive.System=Voyager::HomeSystem;PortArchive.Planet=Voyager::PlanetCount;
    Save->CityArchives.Add(PortArchive);Save->SystemSeed=Voyager::HomeSystem;Save->CityResidentLocations={15,12,2,0};
    Save->ResetAsterion();
    TestEqual(TEXT("Orbital tenant survives reset"),Save->CityResidentLocations[0],15);
    TestEqual(TEXT("Surface tenant returns to capital"),Save->CityResidentLocations[1],0);
    TestEqual(TEXT("Cargo survives reset"),Save->Minerals,713);TestEqual(TEXT("Upgrades survive reset"),Save->Upgrades,3);
    TestEqual(TEXT("Other cities retained"),Save->CityArchives.Num(),2);TestEqual(TEXT("Other worlds damage retained"),Save->BuildingDamage.Num(),3);TestEqual(TEXT("Other worlds breakage retained"),Save->Broken.Num(),3);
    TArray<uint8> Bytes;TestTrue(TEXT("Reset saves"),UGameplayStatics::SaveGameToMemory(Save,Bytes));
    const auto* Loaded=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    TestTrue(TEXT("Reset marker round trip"),Loaded&&Loaded->AsterionResetSerial==1&&Loaded->CityArchives.Num()==1&&Loaded->Visited==Save->Visited);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerArcologyRegression,"Riftbound.Voyager.Home.ArcologyStructure",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVoyagerArcologyRegression::RunTest(const FString&)
{
    const lc::StructureShape Shape{256,8000,8400,480};
    TestTrue(TEXT("Giant footprint and human-height floors accepted"),lc::ValidShape(Shape));
    lc::BuildingStructure State;
    for(int32 Z:{-240,32767,32768,65536,122600}) {
        lc::StructureBreach B;B.x=-3990;B.y=210;B.z=Z;B.radius=120;B.kind=lc::BreachKind::Glass;
        lc::u16 Packed[lc::StructureBreachFields]{};lc::PackBreach(B,Packed);const auto Restored=lc::UnpackBreach(Packed);
        TestEqual(TEXT("High and negative breach elevation round trip"),Restored.z,Z);
        TestTrue(TEXT("All breach fields preserved"),Restored.x==B.x&&Restored.y==B.y&&Restored.radius==B.radius&&Restored.kind==B.kind);
    }
    TestTrue(TEXT("A high glass hit is local"),lc::ApplyBreach(State,Shape,4000,0,110100,120,lc::BreachKind::Glass));
    TestEqual(TEXT("High hit is never clamped to low storey"),State.breaches[0].z,110100);
    TestEqual(TEXT("Glass does not load supports"),State.brokenGlassFloors,0u);
    for(int32 Support=0;Support<3;++Support)TestTrue(TEXT("Upper regional support takes damage"),lc::ApplyStructuralImpact(State,256,220,Support,18000,false));
    TestEqual(TEXT("Upper collapse preserves the lower 220 floors"),lc::StandingFloors(State,256),220);
    TestEqual(TEXT("Ground support is untouched"),State.supportDamage[0],lc::u16(0));
    FVoyagerBuildingDamage Legacy;Legacy.CollapsedFromFloor=12;Legacy.SupportDamage.Init(0,72);Legacy.SupportDamage[44]=20000;
    Legacy.Breaches={uint16(int16(-123)),45,uint16(int16(-200)),uint16(120|0x8000)};
    TestTrue(TEXT("Legacy opening upgrades"),Legacy.UpgradeOpenings());
    TestTrue(TEXT("Legacy elevation and radius preserved"),lc::UnpackBreach(Legacy.Breaches.GetData()).z==-200&&Legacy.CollapsedFromFloor==12);
    const auto Once=Legacy.Breaches;TestTrue(TEXT("Migration is idempotent"),Legacy.UpgradeOpenings()&&Legacy.Breaches==Once);
    lc::BuildingStructure Restored;
    TestTrue(TEXT("Old 72 supports restore without repairing ruin"),lc::RestoreStructure(Restored,120000,0,std::span<const lc::u16>(Legacy.SupportDamage.GetData(),72),12,std::span<const lc::u16>(Legacy.Breaches.GetData(),Legacy.Breaches.Num())));
    TestTrue(TEXT("New upper supports are pristine"),Restored.supportDamage[880]==0&&Restored.supportDamage[44]==20000&&Restored.collapsedFromFloor==12);
    FVoyagerBuildingDamage Wire;Wire.BreachFormat=1;Wire.SupportDamage.Init(18000,lc::StructureSupportCount);Wire.CollapsedFromFloor=220;
    lc::StructureBreach High;High.x=4000;High.z=100100;High.radius=120;
    Wire.Breaches.SetNum(lc::StructureBreachFields);lc::PackBreach(High,Wire.Breaches.GetData());
    TArray<uint8> Bytes;FMemoryWriter Writer(Bytes);bool Success=false;Wire.NetSerialize(Writer,nullptr,Success);TestTrue(TEXT("Tall damage serializes"),Success);
    TestTrue(TEXT("Six full records fit beneath network bunch cap"),(lc::StructureSupportCount*2+lc::StructureBreachFieldCount*2+64)*6<60000);
    FMemoryReader Reader(Bytes);FVoyagerBuildingDamage Peer;Peer.NetSerialize(Reader,nullptr,Success);
    TestTrue(TEXT("Peer gets exact high damage and supports"),Success&&Peer.Breaches==Wire.Breaches&&Peer.SupportDamage==Wire.SupportDamage&&Peer.CollapsedFromFloor==220&&Peer.BreachFormat==1);
    for(int32 Site=0;Site<15;++Site)for(int32 Index=0;Index<60;++Index){
        FVoyagerBuildingInfo B;
        TestTrue(TEXT("Existing building address retained"),AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,Site,Index,B));
        TestTrue(TEXT("Compact structures have at most 18 storeys"),B.FloorCount>=3&&B.FloorCount<=18&&B.FloorHeight==480);
    }
    return true;
}
#endif
