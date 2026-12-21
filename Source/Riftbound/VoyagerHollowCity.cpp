#include "VoyagerHollow.h"
#include "VoyagerHollowLayout.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"

// The edge of the launch apron opens into twin market streets, each between
// two rows of pylons. The high crossing doubles as a beacon for both gates.
void AVoyagerHollow::BuildCity()
{
    const FName Slate(TEXT("Slate")),Alloy(TEXT("Alloy")),Pearl(TEXT("Pearl")),Gold(TEXT("Gold"));
    const FName Glass(TEXT("Glass")),Cyan(TEXT("Cyan")),Amber(TEXT("Amber")),White(TEXT("White"));
    const FName Jade(TEXT("Jade")),Paving(TEXT("Paving")),Violet(TEXT("Violet"));
    const FName Drum(TEXT("Cylinder")),Orb(TEXT("Sphere")),Box(TEXT("Cube"));
    const FRotator Flat=FRotator::ZeroRotator;
    auto DistrictSign=[&](const TCHAR* Caption,FVector At,double Yaw,float Size)
    {
        if(GetNetMode()==NM_DedicatedServer)return;
        auto* Text=NewObject<UTextRenderComponent>(this);
        Text->SetupAttachment(GetRootComponent());
        Text->SetRelativeLocationAndRotation(At,FRotator(0,Yaw,0));
        Text->SetWorldSize(Size);
        Text->SetHorizontalAlignment(EHTA_Center);
        Text->SetVerticalAlignment(EVRTA_TextCenter);
        Text->SetCastShadow(false);
        Text->SetCullDistance(20000);
        Text->SetText(FText::FromString(Caption));
        Text->RegisterComponent();
    };
    auto Rib=[&](FName Finish,FVector Start,FVector End,double Width,double Depth,bool Blocking=false)
    {
        const FVector Span=End-Start;
        Part(Finish,(Start+End)*.5,{Span.Size()+Width*.16,Width,Depth},Span.Rotation(),Blocking);
    };

    // Stepped observatories alternate with round habitats. Continuous bands
    // wrap the drums, while the angular fronts have broken, recessed lights.
    auto Tower=[&](const FVoyagerBuildingInfo& B)
    {
        const int32 Id=B.Index+1;
        const FVector Location=B.Floor-VoyagerHollow::Origin;
        const double X=Location.X,Y=Location.Y,H=B.Height,Width=B.Width;
        const FRotator Facing=B.Rotation.Rotator();
        const bool Round=Id%3==0;
        const FName Profile=Round?Drum:Box;
        const FName Trim=Id%4==0?Pearl:Gold;
        const FName Lamp=(Id%7==0)?Violet:(Id%3==1)?Amber:Cyan;
        auto Put=[&](FName Finish,FVector P,FVector Size)
        {
            Part(Finish,FVector(X,Y,0)+Facing.RotateVector(P),Size,Facing);
        };
        auto Layer=[&](FName Finish,double Z,double W,double Height,bool Solid=false)
        {
            Part(Finish,{X,Y,Z},{W,W,Height},Facing,Solid,Profile);
        };
        BuildLobby(B.Index);
        const double Break=B.FloorHeight*B.FloorCount;
        for(int Tier=0;Tier<2;++Tier)
        {
            const double Low=Tier?Break:B.FloorHeight;
            const double High=Tier?H:Break;
            const double W=Tier?Width*.71:Width+20.;
            const double Tall=High-Low;
            // The stepped crown is mechanical space. The inhabited tier has
            // four full-height exterior walls, never a solid building proxy.
            const FName Finish=Tier||Id%2?Glass:FName("Facade");
            if(Tier)Layer(Finish,Low+Tall*.5,W,Tall,true);
            else for(double Side:{-1.,1.})
            {
                const double Edge=Side*(Width*.5+5.);
                Part(Finish,Location+Facing.RotateVector({Edge,0,Low+Tall*.5}),{10,W,Tall},Facing,true);
                Part(Finish,Location+Facing.RotateVector({0,Edge,Low+Tall*.5}),{Width,10,Tall},Facing,true);
            }
            Layer(Slate,High-135,W*1.045,270);
            Layer(Trim,High-40,W*1.06,86);
            Layer(Lamp,High-310,W*1.02,48);
            const int Count=FMath::Clamp(FMath::RoundToInt32(Tall/815.),3,15);
            for(int N=0;N<Count;++N)
            {
                const double Z=Low+Tall*(N+.45)/Count;
                const int Pattern=(Id*7+N*13+Tier)%11;
                const FName Light=Pattern<2?Lamp:Pattern<5?Amber:Pattern<8?White:Slate;
                if(Round&&Tier)Layer(Light,Z,W*1.006,Pattern<6?87:146);
                else
                {
                    const double Span=W*(.24+.06*Pattern);
                    const double Face=W*.5+(Tier?0.:12.);
                    Put(Light,{-Face,(Pattern%2?1:-1)*(W-Span)*.37,Z},{36,Span,113});
                    Put(Pattern%2?Light:Slate,{0,(Y<0?1:-1)*Face,Z},{W*.76,36,92});
                    if(Pattern<8)Put(Light,{Face,(W-Span)*.31,Z},{36,Span,87});
                }
            }
            // Continuous piers rise out of the street plinth.
            for(int J=0;J<4;++J)
            {
                const double A=(J+.5)*UE_PI*.5;
                // Keep the occupied tier's corner piers outside the wall.
                const double Pier=Tier?W*.092:W*.038;
                const double R=Tier?W*(Round?.485:.669):FMath::Sqrt(2.)*(Width*.5+Pier*.5-5.);
                Put(J%2?Trim:Slate,{R*FMath::Cos(A),R*FMath::Sin(A),Low+Tall*.5},{Pier,Pier,Tall});
            }
        }
        Layer(Slate,H+245,Width*.53,490,true);
        Layer(Trim,H+524,Width*.47,78);
        if(Round)
        {
            Part(Glass,{X,Y,H+548},{Width*.46,Width*.46,Width*.39},Flat,false,Orb);
            Layer(Lamp,H+593,Width*.47,55);
        }
        else
        {
            const double Mast=850.+390*(Id%5);
            Layer(Trim,H+545+Mast*.5,184,Mast);
            Layer(Amber,H+545+Mast,196,165);
        }
    };

    // The outer district sits beyond the 295–323 m promenade, with clear
    // gaps along both axes. All tower heights include setbacks below the roof.
    for(int32 Index=0;Index<VoyagerHollow::BuildingCount();++Index)Tower(*VoyagerHollow::Tower(Index));
    for(int I=0;I<128;++I)
    {
        const FRotator Pose(0,I*360./128.,0);
        const FVector Along=Pose.Vector();
        const double Y=FMath::Abs(Along.Y)*30900;
        if(Y<6000||(Along.X<0&&Y<16400)||FMath::Abs(Along.X)<.075)continue;
        for(double Edge:{29800.,32000.})
        {
            Part(Slate,Along*Edge+FVector(0,0,.5),{176,1440,1},Pose);
            Part(I%4?Gold:Amber,Along*Edge+FVector(0,0,1.7),{29,1140,1.5},Pose);
        }
    }
    for(double S:{-1.,1.})
    {
        // Inlaid footpaths to the arcades and along the flight corridor.
        // Keep the actual supporting slab continuous beneath the inlay.
        for(int J=0;J<48;++J)
        {
            const double X=-16500.+J*915.;
            Part(J%5?Paving:Alloy,{X,S*11400.,.5},{899,2630,1.});
            Part(Slate,{X,S*11400.,1.2},{902,76,1.});
            Part(J%4?Gold:Amber,{X,S*11400.,1.8},{730,16,1.});
            Part(Slate,{X,S*4830.,.5},{902,480,1.});
            Part(J%3?Gold:Cyan,{X,S*4720.,1.1},{733,34,1.});
            Part(Pearl,{X+335.,S*4910.,1.2},{84,189,1.},FRotator(0,S*27.,0));
        }
        for(int J=0;J<26;++J)
        {
            const double Y=S*(820.+J*1065.);
            Part(Slate,{0,Y,.4},{2610,1045,.8});
            for(double D:{-1.,1.})
                Part(J%3?Gold:White,{D*1180,Y,1.3},{27,958,1.});
        }
        // Slender wayfinding signs stand clear of the west pedestrian loop.
        for(double X:{-14850.,1980.})
        {
            const double Y=S*6090.;
            Part(Gold,{X,Y,310},{95,170,620},Flat,true);
            Part(Slate,{X,Y,495},{140,1090,250},Flat,true);
            Part(Amber,{X,Y,629},{149,1100,19});
            DistrictSign(TEXT("L U M E N   R E A C H"),{X-75,Y,546},180.,67.f);
            DistrictSign(S>0?TEXT("MARKET   02     >"):TEXT("<     MARKET   01"),{X-75,Y,441},180.,70.f);
            DistrictSign(TEXT("W E S T   /   D O C K S"),{X+75,Y,493},0.,67.f);
        }

        // A covered bazaar. Open backs give access to the colonnades beyond.
        // Each stall uses a single solid counter and a roof on two supports.
        const TCHAR* Names[]={TEXT("B R A S S   /   GRILL"),TEXT("S O L   /   MEDICAL"),TEXT("N A D I R   /   CELLS"),
                              TEXT("M I R A   /   GRILL"),TEXT("P O L A R   /   MEDICAL"),TEXT("O R E   /   CELLS")};
        for(int I=0;I<6;++I)
        {
            const double X=VoyagerHollow::Counters[I];
            const double Y=S*13400;
            const FName Hue=I%3==1?Cyan:Amber;
            Part(Slate,{X,Y,55},{1890,310,110},Flat,true);
            Part(Gold,{X,Y,112},{1950,340,10});
            Part(Hue,{X,Y-S*159,90},{1840,17,9});
            for(double U:{-1.,1.})
            {
                Part(Gold,{X+U*910,Y,274},{38,38,340});
                Part(White,{X+U*775,Y,351},{71,71,103},Flat,false,Drum);
                Part(Amber,{X+U*775,Y,410},{22,22,55});
                for(int J=0;J<3;++J)
                {
                    const double W=72.+12*J;
                    Part(I%2?Jade:Gold,{X+U*(319.+J*155),Y,117+W*.5},{W,W,W},Flat,false,Drum);
                    Part(Pearl,{X+U*(319.+J*155),Y,125+W},{W*.78,W*.78,16},Flat,false,Drum);
                }
            }
            Part(I%2?Gold:Pearl,{X,Y,455},{2220,975,48},Flat,true);
            Part(Slate,{X,Y-S*455,426},{2150,86,131});
            Part(Hue,{X,Y-S*489,496},{2160,38,14});
            DistrictSign(Names[(I+int(S>0)*3)%6],{X,Y-S*507,426},-S*90.,70.f);
            for(int J=0;J<9;++J)Part(Slate,{X+(J-4)*236.,Y,488},{16,907,20});
            if(I%2==0&&GetNetMode()!=NM_DedicatedServer)
            {
                auto* Lamp=NewObject<UPointLightComponent>(this);
                Lamp->SetupAttachment(GetRootComponent());
                Lamp->SetRelativeLocation({X,Y-S*415.,323});
                Lamp->SetCastShadows(false);
                Lamp->SetAttenuationRadius(2110);
                Lamp->SetLightColor(I==4?FLinearColor(.32f,.88f,1.f):FLinearColor(1.f,.61f,.32f));
                Lamp->SetIntensity(12900);
                Lamp->SetMaxDrawDistance(11400);
                Lamp->RegisterComponent();
            }
            // A lit steel arcade bridges the open walkway. The continuous
            // headroom stays above a pedestrian and the suspended lanterns.
            Part(Gold,{X,Y-S*1880,1170},{103,3970,102});
            Part(White,{X,Y-S*1970,1108},{56,2500,32});
            Part(Slate,{X,Y-S*480,813},{93,91,681});
            Part(Gold,{X,Y-S*3300,585},{103,103,1170},Flat,true);
            Part(Gold,{X,Y-S*2020,947},{28,28,311});
            Part(Hue,{X,Y-S*2020,768},{163,163,230},Flat,false,Orb);
            Part(Slate,{X,Y-S*2020,680},{126,126,15},Flat,false,Drum);
        }
        // Mark the long public axis to the natural caverns.
        for(const double Y:{1700.,26800.,46800.})
        {
            const FVector Post(1360.,S*Y,310.);
            Part(Gold,Post,{58,58,620},Flat,true);
            Part(Slate,Post+FVector(0,0,250),{1270,85,235},Flat,true);
            Part(S>0?Cyan:Violet,Post+FVector(0,0,378),{1270,90,25});
            DistrictSign(S>0?TEXT("TIDEGLASS    /    CAVE"):TEXT("AMETHYST    /    CAVE"),Post+FVector(0,-S*45,250),-S*90.,70.f);
            DistrictSign(TEXT("PORT     /     CITY"),Post+FVector(0,S*45,250),S*90.,71.f);
        }
        for(int Track=0;Track<34;++Track)
            Part(S>0?Cyan:Violet,{0,S*(27200.+Track*660.),2.},{16,492,1.5});
        // Market-side lantern gardens. The lip contains all the planting
        // and the path keeps a 21 m clear width through the arcade.
        for(double X:{-13100.,-8700.,-4150.,4100.,8000.,12900.,18000.})
        {
            const double Y=S*10060.;
            Part(Paving,{X,Y,44},{1300,380,88},Flat,true);
            Part(Gold,{X,Y,88},{1312,394,11});
            for(int J=0;J<13;++J)
            {
                const double H=167.+(J*121)%243;
                Part(Jade,{X+(J-6)*88.,Y+S*(J%3-1)*78.,85.+H*.34},{89,99,H},
                     FRotator(-32.+(J*71)%62,39.*J,J%2?17.:-22.),false,Orb);
            }
            Part(Gold,{X,Y,215},{27,27,430});
            Part(White,{X,Y,462},{89,89,95},Flat,false,Orb);
            Part(Gold,{X,Y,511},{103,103,17},Flat,false,Drum);
        }
        // Two spans per radial line, stopping at each tower's exterior.
        // One outer tower is already set back to its crown at this height.
        for(double X:{-5800.,6375.})
        {
            const double Z=X<0?7600.:12800.;
            double From=0.;
            for(double Row:{7730.,17200.,24900.})
            {
                int32 Level;
                const int32 Index=VoyagerHollow::FindTower(VoyagerHollow::Origin+FVector(X,S*Row,0),Level);
                const auto* B=VoyagerHollow::Tower(Index);
                if(!B)break;
                const double Half=Z>B->FloorHeight*B->FloorCount?B->Depth*.355:B->Depth*.5;
                const double To=Row-Half;
                if(From>0.&&To>From)
                {
                    const double Length=To-From,Y=S*(From+To)*.5;
                    Part(Slate,{X,Y,Z},{920,Length,920},Flat,true);
                    Part(Gold,{X,Y,Z+490},{1040,Length,80});
                    Part(Cyan,{X-465,Y,Z},{24,Length,117});
                    const int32 Ribs=FMath::Max(1,FMath::RoundToInt32(Length/1400.));
                    for(int I=0;I<Ribs;++I)
                        Part(Pearl,{X,S*(From+(I+.5)*Length/Ribs),Z},{978,73,975});
                }
                From=Row+Half;
            }
        }
    }

    // The meridian crossing cradles an inclined, illuminated double orrery.
    // Its lowest crossbeam is 225 m above the open flight lane.
    for(double Z:{23100.,41400.})
    {
        Part(Slate,{7800,0,Z},{2020,15460,1100},Flat,true);
        Part(Gold,{7800,0,Z+549},{2290,15460,120});
        Part(White,{6780,0,Z},{36,15100,108});
        for(int I=-9;I<=9;++I)
            Part(Pearl,{7800,I*770.,Z},{2100,82,1090});
    }
    const FVector Centre(7800,0,32100);
    for(double S:{-1.,1.})
    {
        Rib(Gold,Centre+FVector(0,S*6540,0),Centre+FVector(0,S*7030,0),282,356,true);
        Rib(Gold,Centre+FVector(0,0,S*6490),Centre+FVector(0,0,S*9100),290,375,true);
    }
    for(int Ring=0;Ring<3;++Ring)
    {
        const double R=6630.-Ring*620.;
        const FRotator Pose(0,Ring==0?0.:Ring==1?49.:-39.,Ring==2?32.:0.);
        auto Orbit=[&](int N)
        {
            const double A=N*2.*UE_PI/48.;
            return Centre+Pose.RotateVector(FVector(0,R*FMath::Cos(A),R*FMath::Sin(A)));
        };
        for(int N=0;N<48;++N)
        {
            const FVector A=Orbit(N),B=Orbit(N+1);
            Rib(Ring==0?Gold:Ring==1?Cyan:Amber,A,B,Ring?107:314,Ring?107:314,Ring==0);
            if(!Ring)
            {
                const FVector Radius=(A-Centre).GetSafeNormal();
                Rib(N%4?Gold:White,A-Radius*98.,A-Radius*(N%4?320.:648.),126,95);
            }
        }
    }
    Part(Cyan,Centre,{1780,1780,1780},Flat,true,Orb);
    Part(Gold,Centre,{2570,2570,310},Flat,false,Drum);
    for(int I=0;I<5;++I)
    {
        const double A=I*2.*UE_PI/5.;
        Part(White,Centre+FVector(0,FMath::Cos(A)*3550.,FMath::Sin(A)*3550.),{402,402,402},Flat,false,Orb);
    }
}
