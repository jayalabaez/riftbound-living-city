#pragma once
#include "CoreMinimal.h"
#include "VoyagerTerraces.h"

namespace Voyager
{
    // Reserved destination: additive to existing expeditions, never rerolls their worlds.
    constexpr int32 HomeSystem=700001;
    constexpr int32 HomePlanet=0;
    constexpr int32 BastionPlanet=1;
    inline bool IsHostilePlanet(int32 System,int32 Planet){return System==HomeSystem&&Planet==BastionPlanet;}
    inline bool IsCityPlanet(int32 System,int32 Planet){return System==HomeSystem&&Planet==HomePlanet;}
    inline uint32 Hash(uint32 Value){Value^=Value>>16;Value*=0x7feb352d;Value^=Value>>15;Value*=0x846ca68b;return Value^(Value>>16);}
    inline int32 PlanetSeed(int32 System,int32 Planet){return int32(Hash(uint32(System)*7919u+uint32(Planet)*104729u+4829u)&0x7fffffff);}
    // City keys and archive addresses are permanent; physical destinations may move.
    constexpr int32 CityAddressStride=3, SystemCityCount=15;
    inline int32 CitySiteCount(int32 System,int32 Planet)
    {return Planet<0||Planet>=5?0:System==HomeSystem?(Planet==HomePlanet?SystemCityCount:0):CityAddressStride;}
    inline int32 CityPlanet(int32 System,int32 Key){return System==HomeSystem?HomePlanet:Key/CityAddressStride;}
    inline int32 CitySite(int32 System,int32 Key){return System==HomeSystem?Key:Key%CityAddressStride;}
    inline int32 CitySourcePlanet(int32 System,int32 Planet,int32 Site)
    {return IsCityPlanet(System,Planet)?Site/CityAddressStride:Planet;}
    inline int32 CitySourceSite(int32 System,int32 Planet,int32 Site)
    {return IsCityPlanet(System,Planet)?Site%CityAddressStride:Site;}
    inline uint32 CitySeed(int32 System,int32 Planet,int32 Site)
    {return Hash(uint32(PlanetSeed(System,CitySourcePlanet(System,Planet,Site))) ^ uint32(CitySourceSite(System,Planet,Site)+1)*73856093u);}
    // Each system contains all five climate families while the seed rotates their order.
    inline int32 Biome(int32 System,int32 Planet){return (PlanetSeed(System,0)%5+Planet)%5;}
    inline FString SystemName(int32 System)
    {
        if(System==HomeSystem)return TEXT("ASTERION / HOME SYSTEM");
        static const TCHAR* Names[]={TEXT("LYRA"),TEXT("VESPER"),TEXT("ORION"),TEXT("KESTREL"),TEXT("NACRE"),TEXT("SOLACE"),TEXT("EMBER"),TEXT("AEGIS")};
        return FString::Printf(TEXT("%s-%05d"),Names[Hash(System)%8],System);
    }
    inline FString PlanetName(int32 System,int32 Planet)
    {
        if(IsCityPlanet(System,Planet))return TEXT("Asterion Prime");
        static const TCHAR* Names[]={TEXT("Aurelia"),TEXT("Nivalis"),TEXT("Cinder"),TEXT("Viridia"),TEXT("Amethyst"),TEXT("Ilyra"),TEXT("Oceara"),TEXT("Solene"),TEXT("Veyra"),TEXT("Talos"),TEXT("Eos"),TEXT("Nyx")};
        return FString::Printf(TEXT("%s %c"),Names[uint32(PlanetSeed(System,Planet))%12],TCHAR('b'+Planet));
    }
    inline const TCHAR* BiomeName(int32 B)
    {
        static const TCHAR* Names[]={TEXT("VERDANT GARDEN"),TEXT("CRYSTAL DESERT"),TEXT("FROZEN FRONTIER"),TEXT("EMBER WASTES"),TEXT("VIOLET MYCELIUM")};return Names[FMath::Clamp(B,0,4)];
    }
    inline FLinearColor BiomeColor(int32 B)
    {
        static const FLinearColor Colors[]={FLinearColor(.13f,.44f,.28f),FLinearColor(.63f,.35f,.13f),FLinearColor(.32f,.64f,.74f),FLinearColor(.31f,.075f,.035f),FLinearColor(.38f,.13f,.52f)};return Colors[FMath::Clamp(B,0,4)];
    }
    constexpr int32 PlanetCount=5;
    constexpr double CentimetersPerKm=100000.0;
    constexpr double AtmosphereHeight=60.0*CentimetersPerKm;
    inline double PlanetRadius(int32 System,int32 Index)
    {return (600.0+double(PlanetSeed(System,Index)%301))*CentimetersPerKm;}
    inline FVector PlanetCenter(int32 System,int32 Index)
    {
        static const FVector CentersKm[]={FVector(0,0,0),FVector(5600,1600,500),
            FVector(-3000,6500,-1200),FVector(-6300,-2400,800),FVector(1800,-8200,1500)};
        return CentersKm[FMath::Clamp(Index,0,PlanetCount-1)]*CentimetersPerKm-FVector(0,0,PlanetRadius(System,0));
    }
    // All radial heights are centimetres above the reference sphere.
    constexpr double SeaLevel=-45000.;
    inline bool HasOcean(int32 System,int32 Index)
    {
        const int32 Family=Biome(System,Index);
        return Family==0||Family==4||IsCityPlanet(System,Index);
    }
    RIFTBOUND_API FVector SummitDirection(int32 System,int32 Index);
    RIFTBOUND_API FVector BayDirection(int32 System,int32 Index);
    RIFTBOUND_API FVector OutpostDirection(int32 System,int32 Index,int32 Site);
    RIFTBOUND_API double WildHeight(int32 System,int32 Index,const FVector& Direction,double ArcDistance);
    inline FVector SurfaceNormal(int32 System,int32 Index,const FVector& Position)
    {return (Position-PlanetCenter(System,Index)).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);}
    // The civic plateau and metro portals stop at 305 m. Two sloping
    // embankments meet an ice channel inside the circular boulevard.
    inline double CapitalRelief(double R)
    {
        const double Bank=FMath::SmoothStep(30800.,41300.,R);
        const double Shelf=FMath::SmoothStep(32800.,36500.,R);
        const double Rise=FMath::SmoothStep(44800.,53600.,R);
        return -(2120.*Bank+650.*Shelf)*(1.-Rise);
    }
    // Cut below the north plateau beyond the capital ring. A collar overlaps
    // the sloped edge so the same radial field works for terrain and flight.
    constexpr double PortX=-20000.,PortY=70000.,PortFloor=-1350.;
    inline double TerrainHeight(int32 System,int32 Index,FVector Direction)
    {
        // The same radial field drives rendering, excavation and flight.
        const bool Home=IsCityPlanet(System,Index);
        Direction=Direction.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
        const double ArcDistance=(Direction-FVector::UpVector).Size()*PlanetRadius(System,Index);
        const double Clearing=Home?500000.:80000.;
        if(Home && ArcDistance<90000.)
        {
            const double Scale=PlanetRadius(System,Index)/Direction.Z;
            const double Pit=FMath::Max(FMath::Abs(Direction.X*Scale-PortX)-3340.,FMath::Abs(Direction.Y*Scale-PortY)-4700.);
            if(Pit<360.)return (PortFloor-120.)*(1.-FMath::SmoothStep(0.,360.,Pit));
            const double R2=FMath::Square(Direction.X*Scale-30000.)+FMath::Square(Direction.Y*Scale-12000.);
            if(R2<FMath::Square(30000.))
                return VoyagerTerraces::Height(Direction.X*Scale-30000.,Direction.Y*Scale-12000.,FMath::Sqrt(R2));
            if(R2>FMath::Square(30800.) && R2<FMath::Square(53600.))
            {
                const double R=FMath::Sqrt(R2);
                const FVector2D Local(Direction.X*Scale-30000.,Direction.Y*Scale-12000.);
                const double Weight=FMath::SmoothStep(30800.,36300.,R)*(1.-FMath::SmoothStep(47500.,53600.,R));
                const double Meander=FMath::PerlinNoise2D(Local/8600.)*3120.+FMath::PerlinNoise2D(Local/2850.)*790.;
                return CapitalRelief(R+Meander*Weight);
            }
        }
        if(ArcDistance<=Clearing)return 0.;
        return WildHeight(System,Index,Direction,ArcDistance);
    }
    inline FVector SurfacePoint(int32 System,int32 Index,FVector Direction,double Clearance=0.0)
    {
        Direction=Direction.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
        return PlanetCenter(System,Index)+Direction*(PlanetRadius(System,Index)+TerrainHeight(System,Index,Direction)+Clearance);
    }
    inline double SurfaceAltitude(int32 System,int32 Index,const FVector& Position)
    {
        const FVector Relative=Position-PlanetCenter(System,Index);
        return Relative.Size()-PlanetRadius(System,Index)-TerrainHeight(System,Index,Relative.GetSafeNormal());
    }
    // Aircraft skim liquid surfaces. Excavation and walking still use the seabed.
    inline double FlightAltitude(int32 System,int32 Index,const FVector& Position)
    {
        const FVector Offset=Position-PlanetCenter(System,Index);
        const double H=TerrainHeight(System,Index,Offset);
        return Offset.Size()-PlanetRadius(System,Index)-(HasOcean(System,Index)?FMath::Max(H,SeaLevel):H);
    }
    inline int32 NearestPlanet(int32 System,const FVector& Position)
    {
        int32 Nearest=0;double Best=TNumericLimits<double>::Max();
        for(int32 I=0;I<PlanetCount;++I)
        {
            const double Distance=(Position-PlanetCenter(System,I)).Size()-PlanetRadius(System,I);
            if(Distance<Best){Best=Distance;Nearest=I;}
        }
        return Nearest;
    }
    inline float AtmosphereDensity(double Altitude)
    {
        const double H=FMath::Max(0.0,Altitude);
        return float(FMath::Exp(-H/800000.0)*FMath::Clamp((AtmosphereHeight-H)/1000000.0,0.0,1.0));
    }
    inline FRotator TangentRotation(FVector UnitUp,FVector ForwardHint=FVector::ForwardVector)
    {
        UnitUp=UnitUp.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
        FVector Forward=FVector::VectorPlaneProject(ForwardHint,UnitUp).GetSafeNormal();
        if(Forward.IsNearlyZero())
        {
            const FVector Axis=FMath::Abs(UnitUp.Z)<.9?FVector::UpVector:FVector::ForwardVector;
            Forward=FVector::CrossProduct(Axis,UnitUp).GetSafeNormal();
        }
        return FRotationMatrix::MakeFromXZ(Forward,UnitUp).Rotator();
    }
}
