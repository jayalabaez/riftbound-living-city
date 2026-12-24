#include "VoyagerEosSites.h"
#include "VoyagerData.h"

namespace VoyagerEosSites
{
    namespace
    {
        constexpr int32 System=Voyager::HomeSystem,Planet=Voyager::BastionPlanet;
        // Eos has a radius of 641 km. Rings are 1.32 km apart and the
        // number of posts decreases with circumference towards either pole.
        // Ring zero belongs to the authored fort. Keep these addresses stable
        // across tuning changes and reserve twelve bits for longitude.
        constexpr int32 Rings=1526,Stride=4096;
        constexpr double Step=UE_DOUBLE_PI/Rings;
        constexpr double RadiusOfFort=125000.,Pad=4900.,MaxShift=24000.;

        struct FRing
        {
            int32 Index,Count;
            double Radial,Z,Phase;
            explicit FRing(int32 Row):Index(Row)
            {
                FMath::SinCos(&Radial,&Z,Row*Step);
                Count=FMath::Max(1,FMath::RoundToInt32(2.*Rings*Radial));
                Phase=(Row&1)*.5+double(Voyager::Hash(uint32(Row))&255u)/1024.;
            }
            FVector Direction(int32 Spoke) const
            {
                double S,C;
                FMath::SinCos(&S,&C,(Spoke+Phase)*(2.*UE_DOUBLE_PI/Count));
                return {C*Radial,S*Radial,Z};
            }
        };

        struct FPost
        {
            FSite Site;
            FVector Up=FVector::ZeroVector;
        };

        // The volcanic terrain has no ocean. Prefer a flat foundation and
        // a clear surrounding apron over a fixed offset on the cliff face.
        FPost Survey(int32 Id,const FVector& Axis)
        {
            const double Radius=Voyager::PlanetRadius(System,Planet);
            const FVector Origin=Axis*Radius;
            FVector East,North;
            Axis.FindBestAxisVectors(East,North);
            const double Phase=double(Voyager::Hash(uint32(Id))&65535u)*(2.*UE_DOUBLE_PI/65536.);
            double Best=DBL_MAX;
            FPost Choice;
            for(int32 I=0;I<=12;++I)
            {
                double S,C;
                FMath::SinCos(&S,&C,Phase+I*2.399963229728653);
                const double Shift=MaxShift*FMath::Sqrt(I/12.);
                const FVector D=(Origin+(East*C+North*S)*Shift).GetSafeNormal();
                if(D.Z>.99&&(D-FVector::UpVector).SizeSquared()<FMath::Square(RadiusOfFort/Radius))continue;
                const double H=Voyager::TerrainHeight(System,Planet,D);
                const FVector P=D*Radius;
                double Worst=0.;
                for(const FVector& Delta:{East,-East,North,-North})
                {
                    const double Base=FMath::Abs(Voyager::TerrainHeight(System,Planet,P+Delta*480.)-H);
                    Worst=FMath::Max(Worst,Base*6.);
                    if(Worst>=Best)break;
                    const double Outer=FMath::Abs(Voyager::TerrainHeight(System,Planet,P+Delta*3700.)-H);
                    Worst=FMath::Max(Worst,Outer);
                    if(Worst>=Best)break;
                }
                if(Worst>=Best)continue;
                Best=Worst;
                Choice.Up=D;
                Choice.Site={Id,Voyager::PlanetCenter(System,Planet)+D*(Radius+H)};
                if(Best<75.)break;
            }
            return Choice;
        }

        // The host and vegetation workers share only immutable field inputs.
        // The bounded direct-mapped cache stores no actors or damage.
        const FPost& Lookup(int32 Id,const FVector& Axis)
        {
            static thread_local FPost Cache[256];
            FPost& Entry=Cache[Voyager::Hash(uint32(Id))&255u];
            if(Entry.Site.Id!=Id)Entry=Survey(Id,Axis);
            return Entry;
        }

        template<typename FVisitor>
        bool Visit(const FVector& Up,double Range,FVisitor&& Accept)
        {
            const double Radius=Voyager::PlanetRadius(System,Planet);
            // A post never moves farther than MaxShift from its ring centre.
            const double Outer=(Range+MaxShift+1.)/Radius;
            const double Cap=2.*FMath::Asin(FMath::Min(1.,Outer*.5));
            const double XY=Up.Size2D();
            const double RowAngle=FMath::Atan2(XY,Up.Z);
            const int32 Start=FMath::Max(1,FMath::CeilToInt32((RowAngle-Cap)/Step));
            const int32 End=FMath::Min(Rings,FMath::FloorToInt32((RowAngle+Cap)/Step));
            if(End<Start)return false;
            const double Longitude=FMath::Atan2(Up.Y,Up.X)/(2.*UE_DOUBLE_PI);
            for(int32 Row=Start;Row<=End;++Row)
            {
                const FRing Ring(Row);
                // Chord distance² = nearest meridian distance² plus
                // 4 * radial1 * radial2 * sin²(delta longitude / 2).
                const double Budget=Outer*Outer-FMath::Square(XY-Ring.Radial)-FMath::Square(Up.Z-Ring.Z);
                if(Budget<0.)continue;
                const double Full=4.*XY*Ring.Radial;
                const double Half=Budget>=Full?Ring.Count*.5:
                    FMath::Asin(FMath::Sqrt(Budget/Full))*Ring.Count/UE_DOUBLE_PI;
                const double Mid=Longitude*Ring.Count-Ring.Phase;
                const int32 First=FMath::CeilToInt32(Mid-Half);
                const int32 Last=FMath::Min(First+Ring.Count-1,FMath::FloorToInt32(Mid+Half));
                for(int32 J=First;J<=Last;++J)
                {
                    const int32 Spoke=(J+Ring.Count*2)%Ring.Count;
                    const FPost& Post=Lookup(Row*Stride+Spoke,Ring.Direction(Spoke));
                    if(Post.Site.Id>0&&(Post.Up-Up).SizeSquared()<=FMath::Square(Range/Radius)&&Accept(Post.Site))
                        return true;
                }
            }
            return false;
        }
    }

    bool Resolve(int32 Id,FSite& Out)
    {
        Out={};
        if(Id<Stride||Id/Stride>Rings)return false;
        const FRing Ring(Id/Stride);
        const int32 Spoke=Id%Stride;
        if(Spoke>=Ring.Count)return false;
        Out=Lookup(Id,Ring.Direction(Spoke)).Site;
        return Out.Id==Id;
    }

    void Nearby(const FVector& Observer,double RadiusCm,TArray<FSite>& Out)
    {
        Out.Reset();
        if(!FMath::IsFinite(RadiusCm)||RadiusCm<0.||Observer.ContainsNaN())return;
        const FVector Up=Voyager::SurfaceNormal(System,Planet,Observer);
        Visit(Up,RadiusCm,[&Out](const FSite& Site){ Out.Add(Site);return false; });
        Out.Sort([Up](const FSite& A,const FSite& B)
        {
            const double DA=(Voyager::SurfaceNormal(System,Planet,A.Point)-Up).SizeSquared();
            const double DB=(Voyager::SurfaceNormal(System,Planet,B.Point)-Up).SizeSquared();
            return DA==DB?A.Id<B.Id:DA<DB;
        });
    }

    bool Reserved(FVector Direction,double ExtraCm)
    {
        return Visit(Direction.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector),Pad+FMath::Max(0.,ExtraCm),
            [](const FSite&){return true;});
    }

    double FoundationDistance(FVector WorldPosition)
    {
        // Excavation needs an exact lower bound for cuts and nearby cell
        // compaction. Outside 900 m every candidate is already clear. The
        // extra horizontal reach covers the 49 m pad and radial distortion
        // over Eos's +/- 2.22 km terrain relief.
        double Nearest=90001.;
        Visit(Voyager::SurfaceNormal(System,Planet,WorldPosition),96000.,
            [&](const FSite& Site)
            {
                Nearest=FMath::Min(Nearest,FVector::Distance(Site.Point,WorldPosition)-Pad);
                return Nearest<=0.;
            });
        return FMath::Max(0.,Nearest);
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerEosSitesTest,"Voyager.Bastion.EosSites",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FVoyagerEosSitesTest::RunTest(const FString&)
{
    using namespace VoyagerEosSites;
    constexpr int32 HostSystem=Voyager::HomeSystem,Eos=Voyager::BastionPlanet;
    const FVector Origin=Voyager::PlanetCenter(HostSystem,Eos);
    const double Radius=Voyager::PlanetRadius(HostSystem,Eos);
    TArray<FSite> Ground,Air;
    FSite Decoded;
    TestFalse(TEXT("Original fort has no wilderness address"),Resolve(0,Decoded));
    TestFalse(TEXT("Reject impossible address"),Resolve(MAX_int32,Decoded));
    Nearby(Origin+FVector::UpVector*Radius,124999.,Ground);
    TestTrue(TEXT("No additional post in the fort"),Ground.IsEmpty());

    FRandomStream Sequence(700001);
    const FVector Directions[]={FVector::UpVector,-FVector::UpVector,FVector::ForwardVector,
        FVector(-1.,1.e-9,0.),FVector(-1.,-1.e-9,0.),Voyager::SummitDirection(HostSystem,Eos)};
    for(int32 Sample=0;Sample<50;++Sample)
    {
        const FVector Up=(Sample < int32(UE_ARRAY_COUNT(Directions))?Directions[Sample]:Sequence.VRand()).GetSafeNormal();
        Nearby(Origin+Up*Radius,180000.,Ground);
        Nearby(Origin+Up*(Radius+300000.),180000.,Air);
        if(!TestTrue(TEXT("Surface and flight see the same occupied region"),
            !Ground.IsEmpty()&&Ground.Num()==Air.Num()))return false;
        double Previous=-1.;
        for(int32 I=0;I<Ground.Num();++I)
        {
            const FSite& Found=Ground[I];
            const FVector Normal=Voyager::SurfaceNormal(HostSystem,Eos,Found.Point);
            const double Distance=(Normal-Up).Size()*Radius;
            TestTrue(TEXT("Reconstructed stable identity"),Found.Id==Air[I].Id&&
                Resolve(Found.Id,Decoded)&&Decoded.Point.Equals(Found.Point,.001));
            TestTrue(TEXT("Posts sorted inside search circle"),Distance>=Previous&&Distance<=180000.);
            TestTrue(TEXT("Pad grounded and reserved"),Reserved(Normal,0.)&&FoundationDistance(Found.Point)==0.&&
                FMath::Abs(Voyager::SurfaceAltitude(HostSystem,Eos,Found.Point))<.05);
            for(int32 J=0;J<I;++J)
                TestTrue(TEXT("Separate sites including at the poles and date line"),
                    Found.Id!=Ground[J].Id&&FVector::DistSquared(Found.Point,Ground[J].Point)>FMath::Square(70000.));
            Previous=Distance;
        }
    }
    return true;
}
#endif
