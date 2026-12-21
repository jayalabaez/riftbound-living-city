#include "VoyagerHollowRooms.h"
#include "VoyagerHollow.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerLifts.h"
#include "VoyagerResidential.h"
#include "livingcity/sim/PlanetaryCity.h"

namespace
{
using EUse = lc::HomeFixture;

// Room coordinates match VoyagerHomeMotion. Y points inwards from each
// threshold, so the two rows are mirrored without mirroring the furniture.
struct FSuitePlan
{
    VoyagerResidential::FUnit Unit;
    double Side, Width, Depth, Wall, Desk, Sofa, Bed, Basin;

    FSuitePlan(const FVoyagerBuildingInfo& B, int32 Number)
        : Unit(VoyagerResidential::Unit(B.Width,B.Depth,Number))
        , Side(Number<4?-1.:1.)
        , Width(Unit.MaxX-Unit.MinX), Depth(Unit.MaxY-Unit.MinY)
        , Wall(Width*.5-10.), Desk(VoyagerResidential::Table(Depth))
        , Sofa(493.+(Depth-760.)*.5), Bed(Depth-130.), Basin(Depth-452.)
    {}

    FVector Point(double X,double Y,double Z) const
    {
        return {Unit.X()+X,Unit.DoorY()+Side*Y,Z};
    }

    // The same small solid set is used for both collision and server hit
    // validation. Personal effects never block a trace to the worktop.
    template<typename Visitor>
    void Fixtures(Visitor&& Add) const
    {
        Add("Ink",EUse::Fridge,0,Point(-Wall+41,112,100),{82,88,200});
        Add("Walnut",EUse::Tap,0,Point(-Wall+37,321,48),{74,314,96});
        Add("Porcelain",EUse::Basin,0,Point(Wall-36,Basin,45),{72,105,90});
        Add("Leather",EUse::Seat,4,Point(-Wall+54,Sofa,24),{102,184,48});
        Add("Leather",EUse::Seat,4,Point(-Wall+16,Sofa,76),{26,184,56});
        Add("Leather",EUse::Seat,0,Point(Wall-69,Desk-86,43),{81,54,16});
        Add("Walnut",EUse::Seat,0,Point(Wall-69,Desk-110,52),{86,9,104});
        Add("Walnut",EUse::Seat,0,Point(Wall-69,Desk,76),{135,91,10});
        Add("Ink",EUse::Terminal,0,Point(Wall-69,Desk+28,130),{92,9,50});
        for(int32 Place=0;Place<4;++Place)
        {
            const double X=(Place&1?1.:-1.)*(Wall-56.);
            Add("Linen",EUse::Bed,uint8(Place),Point(X,Bed,43+(Place/2)*132),{108,212,36});
        }
    }
};

const TCHAR* PublicLevel(int32 Role)
{
    switch(Role)
    {
    case 0: return TEXT("PROVISIONS");
    case 2: return TEXT("EXCHANGE");
    case 3: return TEXT("WORKS");
    case 5: return TEXT("CIVIC OFFICE");
    default: return TEXT("RECEPTION");
    }
}
}

uint8 VoyagerHollow::ResolveHomeUse(const FHitResult& Hit,const FVector& Feet,int32& BuildingIndex,
                                     int32& Apartment,uint8& Place)
{
    if(!Cast<AVoyagerHollow>(Hit.GetActor())||!Hit.bBlockingHit)return 0;
    int32 Level;
    const int32 Index=FindTower(Feet,Level);
    const auto* B=Tower(Index);
    if(!B||Level<1)return 0;
    const FVector Local=B->Rotation.UnrotateVector(Feet-B->Floor);
    const int32 Number=VoyagerResidential::UnitAt(B->Width,B->Depth,Local);
    if(Number==INDEX_NONE)return 0;
    const FVector Impact=B->Rotation.UnrotateVector(Hit.ImpactPoint-B->Floor)-FVector(0,0,Level*B->FloorHeight);
    uint8 Kind=0;
    FSuitePlan(*B,Number).Fixtures([&](FName,EUse Use,uint8 Slot,FVector P,FVector Size)
    {
        const FVector Offset=(Impact-P).GetAbs()-Size*.5;
        if(Kind||Offset.GetMax()>1.5)return;
        Kind=uint8(Use);
        Place=Slot;
        BuildingIndex=Index;
        Apartment=(Level-1)*VoyagerResidential::UnitsPerFloor+Number;
    });
    return Kind;
}

// The public shell stays resident with the skyline. A real opening and the
// deck beneath it keep the entrance valid even before furnishings stream in.
void AVoyagerHollow::BuildLobby(int32 Index)
{
    const auto* B=VoyagerHollow::Tower(Index);
    if(!B)return;
    const FVector Base=B->Floor-VoyagerHollow::Origin;
    const FRotator Pose=B->Rotation.Rotator();
    auto Box=[&](FName Finish,FVector P,FVector Size,bool Solid=false)
    {
        Part(Finish,Base+B->Rotation.RotateVector(P),Size,Pose,Solid);
    };
    const double W=B->Width*.5,D=B->Depth*.5,H=B->FloorHeight;
    const FName Accent=B->Role==5?"Violet":B->Role==3?"Cyan":"Amber";
    Box("Slate",{0,D-9,H*.5},{2*W,18,H},true);
    Box("Slate",{0,-D+8,(H+360)*.5},{420,16,H-360},true);
    for(double S:{-1.,1.})
    {
        Box("Slate",{S*(W-9),0,H*.5},{18,2*D-36,H},true);
        Box("Slate",{S*(W+210)*.5,-D+8,H*.5},{W-210,16,H},true);
        Box("Gold",{S*232,-D-8,190},{42,20,380});
        Box(Accent,{S*215,-D-20,181},{8,10,362});
        Box("Glass",{S*(W+295)*.5,-D-4,266},{W-452,12,396});
        Box("Gold",{0,S*(D+12),H-68},{B->Width+48,24,76});
        Box("Gold",{S*(W+12),0,H-68},{24,B->Depth,76});
        Box(Accent,{0,S*(D+7),H-128},{B->Width+28,14,22});
        Box(Accent,{S*(W+7),0,H-128},{14,B->Depth,22});
    }
    Box("Alloy",{0,-D-64,389},{712,165,36});
    Box("White",{0,-D-138,371},{693,10,14});
    Box("Slate",{0,-D-25,474},{854,47,127});
    const FString Title=B->Name.ToUpper()+TEXT("   /   ")+PublicLevel(B->Role);
    Sign(*Title,Base+B->Rotation.RotateVector({0,-D-52,475}),FRotator(0,Pose.Yaw-90.,0),41.f);
}

void AVoyagerHollow::BuildRooms(int32 Index,int32 Floor)
{
    using namespace VoyagerHollow;
    const auto* B=Tower(Index);
    if(!B||Floor<0||Floor>=B->FloorCount)return;
    const FVector Base=B->Floor-Origin+B->Up*(B->FloorHeight*Floor);
    const FRotator Pose=B->Rotation.Rotator();
    const double W=B->Width*.5,D=B->Depth*.5;
    const double Ceiling=Floor?370.:615.;
    const FName Accent=B->Role==5?"Violet":B->Role==3?"Cyan":"Amber";
    auto Box=[&](FName Finish,FVector P,FVector Size,bool Solid=false)
    {
        Part(Finish,Base+B->Rotation.RotateVector(P),Size,Pose,Solid);
    };
    auto Label=[&](const FString& Text,FVector P,double Yaw,float Size)
    {
        Sign(*Text,Base+B->Rotation.RotateVector(P),FRotator(0,Pose.Yaw+Yaw,0),Size);
    };

    // Keep the vertical volume of both lifts unobstructed on every stop.
    constexpr double Axis=AVoyagerLifts::Axis,Well=AVoyagerLifts::HalfWell,Sill=AVoyagerLifts::Sill;
    auto Slab=[&](FName Finish,double Z)
    {
        Box(Finish,{0,Sill*.5,Z},{2*W,2*D-Sill,20},true);
        Box(Finish,{0,-D+Sill*.5,Z},{2*(Axis-Well),Sill,20},true);
        for(double S:{-1.,1.})
            Box(Finish,{S*(W+Axis+Well)*.5,-D+Sill*.5,Z},{W-Axis-Well,Sill,20},true);
    };
    if(Floor)Slab("Paving",-10);
    Slab("Pearl",Ceiling+10);
    if(Floor==B->FloorCount-1)
        for(double S:{-1.,1.})Box("Slate",{S*Axis,-D+Sill*.5,Ceiling+10},{2*Well,Sill,20},true);
    for(double S:{-1.,1.})
    {
        const double X=S*Axis;
        for(double T:{-1.,1.})
            Box("Ink",{X+T*(Well+8),-D+Sill*.5,Ceiling*.5},{16,Sill,Ceiling},true);
        Box("Ink",{X,-D+208,(Ceiling+280)*.5},{220,8,Ceiling-280},true);
        Box("Barrier",{X,-D+205,140},{220,4,280},true);
        Box("Brass",{X,-D+216,286},{242,8,8});
        Box("White",{X,-D+219,263},{72,8,4});
        Box("Brass",{X+S*117,-D+214,132},{16,6,46});
        Box("Cyan",{X+S*117,-D+218,136},{9,3,9});
        Label(S<0?TEXT("A    /    LIFT"):TEXT("B    /    LIFT"),{X,-D+215,318},90.,24.f);
    }

    if(!Floor)
    {
        // Central arcade. A single line of sight from the door to the desk
        // and continuous paths around both ends for workers and customers.
        Box("Paving",{0,0,.5},{2*W-45,2*D-45,1});
        Box("Rug",{0,-D*.5+247,1.4},{338,D+380,1});
        for(double S:{-1.,1.})
        {
            Box("Brass",{S*169,-D*.5+247,2},{6,D+380,1.5});
            Box("Walnut",{S*650,878,Ceiling*.5},{64,95,Ceiling},true);
            Box(Accent,{S*650,825,247},{7,9,473});
            Box("Brass",{S*473,CounterY,74},{78,35,158});
            Box("Ink",{S*473,CounterY-19,139},{74,12,42});
            Box("Cyan",{S*473,CounterY-26,139},{59,4,27});
            for(int32 K=0;K<3;++K)
            {
                const double Y=-D+622.+K*537.;
                Box("Ink",{S*325,Y,Ceiling-12},{240,117,24});
                Box("White",{S*325,Y,Ceiling-26},{212,70,5});
            }
        }
        Box("Walnut",{0,CounterY,55},{2*CounterHalfWidth,100,110},true);
        Box("Porcelain",{0,CounterY,110},{1210,109,10});
        Box("Brass",{0,CounterY-52,35},{1200,7,9});
        Box(Accent,{0,CounterY-54,93},{1200,6,5});
        Box("Ink",{0,879,291},{1250,38,582},true);
        Box("Brass",{0,845,314},{1195,16,8});
        Box("Walnut",{0,845,448},{1230,24,110});
        Label(PublicLevel(B->Role),{0,828,447},-90,59);
        Label(B->Name.ToUpper(),{0,851,362},-90,28);
        for(int32 Bay=-2;Bay<=2;++Bay)
        {
            const double X=Bay*225.;
            Box("Brass",{X-108,832,183},{6,48,218});
            for(int32 Row=0;Row<3;++Row)
            {
                const double Z=97.+Row*72.;
                Box("Walnut",{X,832,Z},{208,48,8});
                for(int32 Item=0;Item<4;++Item)
                {
                    const int32 Id=Index+Row+Bay*Bay+Item;
                    const double Tall=(B->Role==3?35.:21.)+7.*(Id%4);
                    const FName Goods=Id%3==0?"Clay":Id%3==1?"Linen":"Jade";
                    Box(Goods,{X-71+Item*46.,828,Z+4+Tall*.5},{37,38,Tall});
                }
            }
        }
        // Suspended brass light bars and recessed display wings frame the
        // counters. Leave both staff routes around the ends of the desk clear.
        for(double S:{-1.,1.})
        {
            const double X=S*944;
            Box("Walnut",{X,1130,201},{492,90,402},true);
            Box("Ink",{X,1079,201},{461,14,367});
            Box("Brass",{X,1064,306},{430,12,8});
            Label(B->Role==5?TEXT("DIRECTORY"):B->Role==3?TEXT("ROSTER"):TEXT("COLLECTION"),{X,1058,342},-90,34);
            for(int32 Row=0;Row<3;++Row)
            {
                const double Z=71.+80*Row;
                Box("Walnut",{X,1040,Z},{437,94,10},true);
                Box(Accent,{X,991,Z},{430,5,3});
                for(int32 N=0;N<6;++N)
                {
                    const double H=26.+((N+Row*2+Index)*17)%32;
                    const FName Finish=(N+Row)%3==0?"Linen":(N+Row)%3==1?"Jade":"Clay";
                    Box(Finish,{X+N*66-165.,1046,Z+5+H*.5},{41,43,H});
                }
            }
            for(double Y:{210.,623.})
            {
                Box("Brass",{S*583,Y,501},{5,5,228});
                Box("Ink",{S*583,Y,383},{131,51,22});
                Box("White",{S*583,Y,368},{119,47,10});
            }
            for(double Y:{115.,910.})
            {
                Box("Clay",{X,Y,48},{143,143,96},true);
                Box("Brass",{X,Y,93},{148,148,9});
                for(int32 N=-2;N<=2;++N)
                {
                    const double H=124.+(2-FMath::Abs(N))*43.;
                    Part("Leaf",Base+B->Rotation.RotateVector({X+N*21.,Y+N%2*29.,98+H*.47}),
                        {50,61,H},(B->Rotation*FRotator(-N*14.,0,0).Quaternion()).Rotator(),false,TEXT("Sphere"));
                }
            }
        }
        // Side bays are clear at the staff positions. Framed wall panels
        // and high backed seats soften the large industrial podium.
        for(double S:{-1.,1.})
        {
            const double X=S*(W-94.);
            Box("Walnut",{X,-545,109},{116,1140,218},true);
            for(int32 I=0;I<8;++I)
            {
                const double Y=-1035.+I*140.;
                Box("Ink",{X-S*59,Y,113},{6,121,183});
                Box("Brass",{X-S*64,Y+41,115},{8,6,61});
                Box(Accent,{X-S*64,Y,185},{7,78,8});
            }
            Box("Leather",{S*(W-183),588,27},{145,741,54},true);
            Box("Clay",{S*(W-124),588,92},{26,744,76});
            for(int32 K=0;K<5;++K)
                Box("Linen",{S*(W-194),295+K*146.,56},{108,140,14});
            for(double Y:{84.,1090.})
            {
                Box("Porcelain",{S*(W-185),Y,50},{163,155,100},true);
                for(int32 K=0;K<5;++K)
                    Box("Leaf",{S*(W-180)+31*(K%3-1),Y+26*(K-2),120.+14*K},{35,32,96.+23*K});
            }
        }
        return;
    }

    // Residential levels share the planetary address scheme. The horizontal
    // gallery and the perpendicular spine connect the two lifts to all doors.
    const double Spine=VoyagerResidential::Spine(B->Width);
    for(double S:{-1.,1.})
    {
        Box("Pearl",{0,S*(D-8),Ceiling*.5},{2*W,16,Ceiling},true);
        Box("Pearl",{S*(W-8),0,Ceiling*.5},{16,2*D-32,Ceiling},true);
        Box("Brass",{Spine+S*111,-D*.5+98,.9},{5,D+76,1.8});
        Box("Brass",{0,S*112,.9},{2*W-43,5,1.8});
        Box("White",{S*Axis,-D+313,Ceiling-8},{405,22,12});
    }
    Box("Ink",{Spine,-D+28,221},{284,14,90});
    Label(FString::Printf(TEXT("LEVEL  %02d"),Floor),{Spine,-D+38,232},90,28);
    Label(FString::Printf(TEXT("HOMES  %02d-01  /  08"),Floor),{Spine,-D+38,198},90,16);
    Box("Walnut",{Spine,-D*.5+180,Ceiling-10},{85,D-365,20});
    Box("White",{Spine,-D*.5+180,Ceiling-21},{19,D-370,6});
    Box("Ink",{0,0,Ceiling-9},{2*W-50,156,18});
    Box("White",{0,0,Ceiling-21},{2*W-70,29,8});

    // A garden bench and a map of the local door numbers terminate the
    // gallery where the planetary buildings reserve space for their stairs.
    for(double S:{-1.,1.})
    {
        Box("Leather",{W-262,S*329,28},{131,336,56},true);
        Box("Walnut",{W-204,S*329,65},{23,336,130},true);
        Box("Clay",{W-285,S*619,48},{136,156,96},true);
        for(int32 N=0;N<5;++N)
            Box("Leaf",{W-312+23*(N%3),S*(577.+19*N),144.+N*12},{36,28,130.+N*14});
    }
    Box("Ink",{W-30,0,193},{28,453,190});
    Label(FString::Printf(TEXT("APARTMENTS  %02d"),Floor),{W-47,0,247},180,27);
    Label(TEXT("01   02     |     03   04"),{W-47,0,197},180,24);
    Label(TEXT("05   06     |     07   08"),{W-47,0,153},180,24);

    for(int32 Number=0;Number<VoyagerResidential::UnitsPerFloor;++Number)
    {
        const FSuitePlan Room(*B,Number);
        const double Wall=Room.Wall,Depth=Room.Depth,Width=Room.Width,Desk=Room.Desk;
        const int32 Style=Index*11+Floor*7+Number*13;
        const FName Cloth=Style%3==0?"Rug":Style%3==1?"Clay":"Jade";
        auto Item=[&](FName Finish,double X,double Y,double Z,FVector Size,bool Solid=false)
        {
            Box(Finish,Room.Point(X,Y,Z),Size,Solid);
        };
        // One physical party wall per shared edge. Each home opens through
        // a 1.7 m portal and has an enclosed rear wall, including both homes
        // directly behind the lift lobby.
        if(Number%2==0)Item("Pearl",-Width*.5,Depth*.5,Ceiling*.5,{16,Depth,Ceiling},true);
        Item("Pearl",Width*.5,Depth*.5,Ceiling*.5,{16,Depth,Ceiling},true);
        Item("Pearl",0,Depth,Ceiling*.5,{Width,16,Ceiling},true);
        if(Number<4)
        {
            Item("Ink",0,Depth+10,57,{Width-6,4,114});
            Item("Brass",0,Depth+13,116,{Width-6,4,5});
            if(Number==1||Number==2)
            {
                Item("Ink",0,Depth+12,191,{346,8,90});
                Label(FString::Printf(TEXT("LEVEL %02d   /   HOMES  01 - 08"),Floor),
                    Room.Point(0,Depth+20,191),-90,25);
            }
        }
        for(double S:{-1.,1.})
        {
            Item("Pearl",S*(Width+170)*.25,0,Ceiling*.5,{(Width-170)*.5,16,Ceiling},true);
            Item("Walnut",S*94,0,127,{18,31,254});
            Item("Ink",S*(Width*.25+49),-11,43,{Width*.5-106,5,86});
            Item("Brass",S*(Width*.25+49),-14,87,{Width*.5-106,3,4});
            Item("Ink",S*(Wall-3),Depth*.5,8,{5,Depth-22,16});
        }
        Item("Walnut",0,0,312,{170,20,116},true);
        Item("White",0,-15,257,{174,11,5});
        Item("Ink",162,-14,176,{103,12,57});
        Item("Brass",162,-21,151,{103,4,5});
        const FString Address=VoyagerResidential::Address(((Floor-1)*8+Number)*4);
        Label(Address,Room.Point(162,-23,176),-Room.Side*90.,23);
        Room.Fixtures([&](FName Finish,EUse,uint8,FVector P,FVector Size){Box(Finish,P,Size,true);});

        // Kitchen. Fridge, recessed basin and worktop share the hit volumes
        // above. The cupboards stop short of the luminaires.
        Item("Alloy",-Wall+82,112,98,{4,81,184});
        Item("Brass",-Wall+87,143,108,{6,7,61});
        Item("Porcelain",-Wall+38,321,96,{77,315,7});
        Item("Ink",-Wall+43,231,100,{52,82,2});
        Item("Brass",-Wall+17,231,120,{5,7,44});
        Item("Brass",-Wall+31,231,142,{31,7,5});
        Item("Ink",-Wall+42,416,100,{58,77,3});
        for(int32 I=0;I<3;++I)
        {
            const double Y=216.+I*105.;
            Item("Walnut",-Wall+25,Y,208,{49,101,83});
            Item("Brass",-Wall+51,Y,179,{4,41,5});
            Item("Ink",-Wall+75,Y,52,{4,36,4});
            Item("Porcelain",-Wall+31,303+I*23,110,{15,16,19});
        }
        Item("White",-Wall+35,321,164,{8,302,5});

        // Terminal and a pulled-back chair facing its keyboard.
        const double X=Wall-69;
        for(double S:{-1.,1.})
        {
            Item("Brass",X+S*56,Desk,36,{7,78,72});
            Item("Ink",X+S*35,Desk-86,18,{7,52,36});
        }
        Item("Ink",X,Desk+28,94,{14,7,28});
        Item("Cyan",X,Desk+22,130,{84,4,42});
        Item("Ink",X,Desk-16,83,{61,22,5});
        Item("Porcelain",X+47,Desk-20,91,{18,18,20});
        Item("Walnut",Wall-21,Desk,204,{42,215,7});
        for(int32 J=0;J<7;++J)
        {
            const double H=22.+(Style*7+J*5)%19;
            Item(J%3==0?Cloth:J%3==1?"Ink":"Linen",Wall-21,Desk-91+J*12,208+H*.5,{28,10,H});
        }
        Item("Clay",Wall-22,Desk+53,222,{33,34,29});
        Item("Leaf",Wall-22,Desk+53,257,{36,43,52});

        // Living area. A framed print faces the reading sofa.
        for(double S:{-1.,1.})
            Item(Cloth,-Wall+55,Room.Sofa+S*83,62,{94,16,39});
        Item("Walnut",-Wall+19,Room.Sofa,160,{37,212,6});
        Item("Linen",-Wall+22,Room.Sofa+38,172,{27,55,18});
        Item("Walnut",Wall-7,Room.Sofa,172,{14,252,142});
        Item("Linen",Wall-16,Room.Sofa,172,{6,236,128});
        Item(Cloth,Wall-20,Room.Sofa,172,{5,221,114});
        for(int32 I=0;I<5;++I)
            Item("Brass",Wall-24,Room.Sofa-85+I*43,155+(Style+I*21)%43,{5,21,44.+(Style+I*13)%34});
        Item("Rug",0,Room.Sofa,1,{Width*.45,Depth*.31,2});

        // The sanitary alcove opens from the central aisle. Leave the
        // walking line through to the two double bunks free at all times.
        const double Bath=Room.Basin;
        Item("Pearl",Wall-107,Bath-91,151,{214,13,302},true);
        Item("Walnut",Wall-107,Bath-101,151,{199,8,287});
        Item("Porcelain",Wall-36,Bath,92,{77,108,5});
        Item("Ink",Wall-3,Bath,156,{8,86,88});
        Item("Brass",Wall-15,Bath,106,{7,11,29});
        Item("Porcelain",Wall-46,Bath+130,21,{92,71,42},true);
        Item("Linen",Wall-18,Bath+130,64,{31,69,54});
        for(double S:{-1.,1.})
        {
            const double BunkCenter=S*(Wall-56);
            Item("Pearl",S*(Wall+90)*.5,Depth-260,Ceiling*.5,{Wall-90,16,Ceiling},true);
            Item("Walnut",BunkCenter,Room.Bed+107,114,{113,8,228},true);
            Item("Walnut",BunkCenter,Room.Bed-107,114,{113,8,228},true);
            for(int32 K=0;K<2;++K)
            {
                const double Z=62.+132*K;
                Item(Cloth,BunkCenter,Room.Bed-28,Z+4,{107,155,9});
                Item("Linen",BunkCenter,Room.Bed+75,Z+8,{80,38,16});
                Item("White",S*(Wall-12),Room.Bed+51,Z+98,{22,69,6});
            }
        }
        Item("Ink",0,Depth-260,315,{180,17,110},true);
        Item("Walnut",0,Depth*.5,Ceiling-10,{139,Depth*.84,20});
        Item("White",0,Depth*.5,Ceiling-22,{37,Depth*.73,6});
    }
}
