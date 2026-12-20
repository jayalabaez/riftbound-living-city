#include "VoyagerData.h"

namespace Voyager
{
    FVector OutpostDirection(int32 System,int32 Index,int32 Site)
    {
        if(Site<=0)return FVector(30000,12000,PlanetRadius(System,Index)).GetSafeNormal();
        FRandomStream Random{int32(Hash(uint32(PlanetSeed(System,Index))+uint32(Site)*104729u))};
        FVector D=Random.VRand();
        if(D.Z>.75)D.Z=-.35;
        return D.GetSafeNormal();
    }

    namespace Relief
    {
        // Cache immutable inputs per worker. Terrain queries also run on the
        // game thread for flight, landing, excavation and nearby vegetation.
        struct FRegion
        {
            int32 System=INDEX_NONE,Family=0;
            double Radius=0,Clear=0;
            bool Ocean=false,Outposts=false;
            FVector Offset,Peak,Bay,West,East;
        };
        const FRegion& Region(int32 System,int32 Index)
        {
            thread_local FRegion Cache[PlanetCount];
            FRegion& R=Cache[FMath::Clamp(Index,0,PlanetCount-1)];
            if(R.System==System)return R;
            const uint32 Seed=uint32(PlanetSeed(System,Index));
            R.System=System;R.Family=Biome(System,Index);R.Radius=PlanetRadius(System,Index);
            R.Clear=IsCityPlanet(System,Index)?500000.:80000.;
            R.Ocean=HasOcean(System,Index);R.Outposts=CitySiteCount(System,Index)==3;
            R.Offset=FVector(double(Seed%997)*.117,double(Hash(Seed)%991)*.131,double(Hash(Seed+37)%983)*.109);
            R.East=OutpostDirection(System,Index,1);R.West=OutpostDirection(System,Index,2);
            const double Bearing=(int32(Hash(Seed+7)%81)-40)*UE_PI/180.;
            auto Local=[&](double Angle,double Distance)
            {return FVector(FMath::Cos(Angle)*Distance,FMath::Sin(Angle)*Distance,R.Radius).GetSafeNormal();};
            R.Peak=Local(Bearing,R.Clear+414000.+double(Hash(Seed+13)%85000));
            R.Bay=Local(Bearing-1.26-double(Hash(Seed+18)%35)*.01,R.Clear+369000.);
            return R;
        }
    }
    FVector SummitDirection(int32 System,int32 Index){return Relief::Region(System,Index).Peak;}
    FVector BayDirection(int32 System,int32 Index){return Relief::Region(System,Index).Bay;}

    double WildHeight(int32 System,int32 Index,const FVector& D,double ArcDistance)
    {
        const auto& R=Relief::Region(System,Index);
        const int32 B=R.Family;
        double Edge=ArcDistance-R.Clear;
        if(R.Outposts&&D.Z<.78)
        {
            const double Site2=FMath::Min((D-R.West).SizeSquared(),(D-R.East).SizeSquared())*FMath::Square(R.Radius);
            if(Site2<FMath::Square(345000.))
            {
                Edge=FMath::Sqrt(Site2)-42000.;
                if(Edge<=0.)return 0.;
            }
        }
        const FVector Q=D*R.Radius;
        auto Noise=[](const FVector& P){return double(FMath::PerlinNoise3D(P));};
        const double Continent=Noise(D*4.7+R.Offset);
        const FVector P=Q/1690000.+R.Offset;
        const double Fold=Noise(P);
        const double Divide=Noise(Q/480000.+R.Offset+FVector(.64,.21,.43)*Fold);
        const double Spur=Noise(Q/151000.+R.Offset+FVector(.25,-.14,.31)*Divide);
        const double Hill=Noise(Q/48000.+R.Offset);
        const double Scree=Noise(Q/11700.+R.Offset);
        const double Rim=1.-FMath::Min(1.,FMath::Abs(Divide*1.72+Spur*.25+Hill*.058));
        const double Uplift=FMath::SmoothStep(-.28,.54,Fold+Continent*.48);
        const double Ridge=Rim*Rim*(.48+.52*Rim);
        const double Base=R.Ocean?-51000.:2200.;
        double H=Base+Continent*(R.Ocean?133000.:65000.)+Fold*64000.;
        const double Flank=FMath::SmoothStep(0.,150000.,Edge);
        if(B==1)
        {
            // Differential erosion leaves benches separated by sandstone scarps.
            const double Mesa=FMath::SmoothStep(-.09,.03,Divide+.19*Spur)+
                .66*FMath::SmoothStep(.09,.16,Divide+.12*Spur);
            H+=Uplift*(66000.*Mesa+12400.*Ridge)+Spur*9700.;
            const double Dune=FMath::Sin((Q.X+.46*Q.Y-.25*Q.Z)/4100.+Hill*2.8);
            H+=(1.-Uplift)*1450.*(Dune+.28*Dune*Dune);
        }
        else
        {
            constexpr double PeakHeights[]={105000.,82000.,145000.,124000.,110000.};
            const double Strength=Uplift*(R.Ocean?FMath::SmoothStep(-72000.,-24000.,H):1.);
            H+=Strength*(PeakHeights[B]*Ridge+Spur*22700.+Hill*5100.);
            // Narrow drainage valleys follow the same folded domain at every LOD.
            const double Drain=FMath::Max(0.,1.-FMath::Abs(Spur+.42*Divide)*7.);
            H-=Drain*Drain*(3300.+Strength*7800.);
        }
        H=H*Flank+(Hill*5900.+Scree*940.)*FMath::SmoothStep(0.,37000.,Edge);

        if(ArcDistance<R.Clear+1000000.)
        {
            // The landing region has a reachable watershed on every seed. A
            // broad outer apron seats the feature in the surrounding ranges.
            const double Range=(D-R.Peak).Size()*R.Radius;
            if(Range<410000.)
            {
                const double Knife=Noise(Q/22400.+R.Offset+FVector(3.2,.1,1.6));
                const double Crag=Noise(Q/8100.+R.Offset+FVector(.1,2.7,.61));
                const double Distance=Range*(1.+.20*Divide+.118*Spur+.059*Hill+.019*Knife);
                const double Cone=FMath::Max(0.,1.-Distance/405000.);
                const double Mask=1.-FMath::SmoothStep(185000.,410000.,Range);
                const double Talus=Knife*5300.+Crag*1850.+Scree*2600.;
                double Mountain;
                if(B==3)
                {
                    const double Caldera=FMath::SmoothStep(23100.,47500.,Distance);
                    const double Fluting=FMath::Abs(Spur+.52*Hill+.11*Knife);
                    const double Wall=213000.*Cone*(1.-.19*Fluting)+13400.*Hill+Talus;
                    Mountain=FMath::Lerp(122000.+Scree*220.,Wall,Caldera);
                }
                else if(B==1)
                {
                    // Two escarpments and a wind-worn sandstone table.
                    const double RimLine=Cone+.12*Spur+.054*Hill+.017*Knife;
                    Mountain=18500.*Cone+43000.*FMath::SmoothStep(.19,.32,RimLine)
                        +58300.*FMath::SmoothStep(.51,.61,RimLine)+.52*Talus+Hill*3600.;
                }
                else
                {
                    const double Rock=1.-FMath::Abs(.92*Spur+.46*Hill+.23*Knife);
                    const double Spine=.35+.40*Ridge+.34*Rock*Rock+.15*Spur+.10*Hill;
                    Mountain=Cone*199000.*Spine+Talus+Hill*12700.;
                }
                H=FMath::Lerp(H,Mountain,Mask);
            }
            if(R.Ocean)
            {
                const double Coast=(D-R.Bay).Size()*R.Radius;
                if(Coast<535000.)
                {
                    const double Eroded=Coast+Divide*59000.+Spur*41000.+Hill*16500.+Scree*3600.;
                    // A wide, gently shelving intertidal strip separates deep
                    // channels from the rising coastal foothills.
                    const double Shelf=-97000.+45500.*FMath::SmoothStep(52000.,162000.,Eroded)
                        +13600.*FMath::SmoothStep(124000.,276000.,Eroded)
                        +61500.*FMath::SmoothStep(245000.,415000.,Eroded)
                        +1550.*Hill+430.*Scree;
                    H=FMath::Lerp(H,Shelf,1.-FMath::SmoothStep(301000.,535000.,Coast));
                }
            }
        }
        // Soft shoulders keep extreme elevations inside the shared collision
        // and excavation envelope without clipping summits to flat planes.
        const double Excess=FMath::Max(0.,FMath::Abs(H)-173000.);
        if(Excess>0.)H=FMath::Sign(H)*(173000.+49000.*Excess/(49000.+Excess));
        return H*FMath::SmoothStep(0.,95000.,Edge);
    }
}
