#include "VoyagerAirframe.h"

namespace VoyagerDeck::Geometry
{
namespace CabinFittings
{
// The crew deck is built once into the existing finish sections. All parts are
// fixed to the pressure vessel. Keep offsets in cm in FDeck::Move's frame.
void Fascia(FBuilder& C,EFinish Finish,FVector P,FVector Facing,double W,double H,double Radius,double Depth)
{
    // Rear face sits on a wall. Join the eight corners to one inset face,
    // leaving the back open to avoid extra coplanar faces on the support.
    const FVector Side(Facing.Y,-Facing.X,0);
    const double A=W*.5,B=H*.5;
    const FVector2D Corners[]={{A-Radius,B},{Radius-A,B},{-A,B-Radius},{-A,Radius-B},
        {Radius-A,-B},{A-Radius,-B},{A,Radius-B},{A,B-Radius}};
    const double Inset=FMath::Min(Depth*.46,Radius*.58);
    auto At=[&](int I,double Lift)
    {
        const auto Offset=Corners[I%8];
        return P+Facing*(Lift*Depth)+Side*(Offset.X*(1-Lift*Inset/A))+
            FVector::UpVector*(Offset.Y*(1-Lift*Inset/B));
    };
    for(int I=0;I<8;++I)
    {
        const FVector X=At(I,0),Y=At(I+1,0);
        C.Face(Finish,X,Y,At(I+1,1),At(I,1),X+Y-P*2.);
    }
    for(int I=1;I<7;I+=2)C.Face(Finish,At(0,1),At(I,1),At(I+1,1),At(I+2,1),Facing);
}

// Elliptical sections make a flared rim, tapered pot, or closed lid. Each
// successive pair defines a strip. The sign of the delta in height handles
// both the exterior of the fitting and recessed faces such as the sink.
struct FBand
{
    double Radius,Height;
    EFinish Finish;
};
template<int N>
void Turn(FBuilder& C,FVector P,double Rx,double Ry,const FBand (&Bands)[N],int Sides=12)
{
    auto Edge=[&](int I)
    {
        const double Angle=2.*UE_PI*I/Sides;
        return FVector(Rx*FMath::Cos(Angle),Ry*FMath::Sin(Angle),0);
    };
    for(int I=0;I<Sides;++I)
    {
        const FVector A=Edge(I),B=Edge(I+1);
        for(int J=1;J<N;++J)
        {
            const auto& Lo=Bands[J-1];
            const auto& Hi=Bands[J];
            const FVector Base=P+FVector(0,0,Lo.Height),Top=P+FVector(0,0,Hi.Height);
            const FVector Out=(A+B)*(Hi.Height-Lo.Height)+FVector::UpVector*(Lo.Radius-Hi.Radius);
            C.Face(Hi.Finish,Base+A*Lo.Radius,Base+B*Lo.Radius,Top+B*Hi.Radius,Top+A*Hi.Radius,Out);
        }
    }
}

void DeckPlates(FBuilder& C,bool Long,bool Courier)
{
    const double Rear=Long?-1184.:-544.;
    const int Bays=Long?25:15;
    // Use top faces only where the continuous dark floor supports the rail.
    auto Inlay=[&](EFinish Finish,double X0,double X1,double Y0,double Y1,double Z)
    {
        C.Face(Finish,{X0,Y0,Z},{X1,Y0,Z},{X1,Y1,Z},{X0,Y1,Z},FVector::UpVector);
    };
    Inlay(Charcoal,Rear,535,-224,224,-68);
    for(int I=0;I<Bays;++I)
    {
        const double X=Rear+I*64.;
        Inlay(Alloy,X,X+62,-72,72,-67.5);
        // Tread inserts on top of the rails. The side gaps expose metal.
        for(double S:{-1.,1.})
        {
            Inlay(Charcoal,X+1,X+61,S*1,S*67,-67.);
            if(!(I%3))Inlay(Courier?Amber:Strip,X+7,X+28,S*55,S*60,-66.5);
        }
    }
    for(double S:{-1.,1.})
    {
        Inlay(Teal,Rear,445,S*74,S*82,-67);
        Inlay(Long?Strip:Ice,Rear,445,S*76,S*78,-66.5);
        C.Block(Charcoal,{-31,S*173,180},{1035,57,26});
        C.Block(Strip,{-28,S*159,166},{991,8,3});
        C.Block(Teal,{-28,S*192,165},{991,8,5});
        // Crash rail inside the base of the glazing. Keep the gallery clear
        // at y=196 and the walk from the airlock to the helm unobstructed.
        C.Block(Alloy,{31,S*218,-5},{608,18,14});
        C.Block(Long?Brass:Teal,{14,S*210,29},{593,5,5});
        for(double X:{-266.,-95.,108.,310.})C.Beam(Charcoal,{X,S*218,1},{X,S*210,29},5,5);
        C.Block(Charcoal,{370,S*202,-28},{351,42,73});
        C.Block(Teal,{390,S*202,11},{287,42,5});
        for(double X:{252.,354.,456.})
            Fascia(C,Alloy,{X,S*181,-27},{0,-S,0},88,49,8,2);
        // Armrests and the upper seat rails stay inside the helm envelope.
        C.Cushion(Seat,{349,S*43,-1},{72,16,14});
        C.Block(Alloy,{325,S*42,-18},{14,9,33});
        C.Beam(Seat,{313,S*32,-20},{299,S*32,83},17,17);
        C.Block(Charcoal,{387,S*46,9},{29,18,8});
        C.Block(Teal,{378,S*46,14},{8,10,3});
    }
}

void Passage(FBuilder& C,bool Long,bool Courier)
{
    // Exposed structure, sloped jambs and a recessed instrument chase.
    const EFinish Casing=Courier?Alloy:Ivory;
    const EFinish Trim=Long?Brass:Teal;
    C.Block(Teal,{112,0,169},{41,224,50});
    C.Block(Strip,{88,0,157},{9,147,4});
    C.Block(Charcoal,{-30,0,191},{1030,92,9});
    for(double S:{-1.,1.})
    {
        C.Block(Charcoal,{112,S*159,60},{34,126,257});
        C.Block(Alloy,{112,S*98,36},{38,7,205});
        C.Block(Trim,{-30,S*51,191},{1030,6,9});
        C.Beam(Casing,{108,S*74,149},{108,S*99,118},36,12);
        C.Beam(Trim,{87,S*74,149},{87,S*99,118},4,5);
        C.Beam(Strip,{85,S*97,116},{85,S*97,-40},4,3.5);
        C.Beam(Trim,{136,S*106,124},{136,S*106,-48},6,6);
        Fascia(C,Casing,{95,S*161,61},{-1,0,0},113,237,18,6);
        Fascia(C,Charcoal,{89,S*161,82},{-1,0,0},83,121,14,4);
        C.Block(Trim,{84,S*161,36},{2,73,5});
        for(int J=0;J<4;++J)
            C.Block(Charcoal,{88,S*157,-18.+J*7},{3,58,3});
        // Wraparound ceiling ribs, with individual service bays at the
        // outer edges. Keep a wide channel for the entry light.
        for(double X:{-296.,-85.,313.})
        {
            C.Block(Casing,{X,S*88,185},{17,176,8});
            C.Beam(Casing,{X,S*126,183},{X,S*145,171},15,8);
            C.Block(Trim,{X,S*111,179},{11,21,5});
        }
        // Each model has different equipment fixed inside the recessed wall.
        if(Long)
        {
            C.Beam(Brass,{83,S*128,69},{83,S*128,117},5,5);
            for(int I=0;I<3;++I)
                Fascia(C,I==0?Seat:Teal,{85,S*(142+I*21),91},{-1,0,0},17,64,5,6);
        }
        else if(Courier)
        {
            for(double Z:{53.,84.,115.})
            {
                Fascia(C,Alloy,{85,S*161,Z},{-1,0,0},64,23,5,5);
                C.Block(Charcoal,{78,S*161,Z},{4,23,5});
            }
            C.Block(Teal,{78,S*143,86},{5,6,88});
        }
        else
        {
            // Three sealed sample tubes held captive between transverse rails.
            for(double Y:{140.,161.,182.})
            {
                static constexpr FBand Cartridge[]={{.83,0,Alloy},{1,5,Alloy},{1,59,Teal},
                                                   {.89,64,Alloy},{0,64,Charcoal}};
                Turn(C,{77,S*Y,55},7.5,7.5,Cartridge,8);
            }
            for(double Z:{59.,110.})
            {
                C.Block(Brass,{69,S*161,Z},{5,68,4});
                for(double Y:{129.,193.})C.Block(Alloy,{77,S*Y,Z},{17,4,4});
            }
        }
    }
}

void Stowage(FBuilder& C,bool Long,bool Courier)
{
    for(double S:{-1.,1.})
    {
        C.Block(Charcoal,{-421,S*179,52},{268,76,239});
        const FVector In(0,-S,0);
        if(Courier)
        {
            // A pair of tie-down straps runs across each freight cassette.
            for(int J=0;J<3;++J)
            {
                const double Z=-18.+J*65;
                Fascia(C,J==1?Alloy:Ivory,{-421,S*141,Z},In,245,61,10,9);
                C.Block(Charcoal,{-421,S*132,Z},{59,5,13});
                C.Block(Brass,{-421,S*128,Z},{41,4,6});
            }
            for(double X:{-509.,-336.})
            {
                C.Block(Teal,{X,S*129,50},{10,7,219});
                C.Block(Alloy,{X,S*123,41},{14,4,19});
            }
        }
        else for(int Rack=0;Rack<3;++Rack)
        {
            const double X=-505.+Rack*85;
            Fascia(C,Long?Seat:Ivory,{X,S*141,56},In,81,209,13,6);
            Fascia(C,Long?Alloy:Charcoal,{X,S*135,88},In,61,105,10,5);
            C.Block(Long?Brass:Teal,{X,S*128,53},{45,6,6});
            C.Block(Strip,{X,S*129,115},{33,3,2});
            for(int J=0;J<3;++J)C.Block(Charcoal,{X,S*135,-27.+J*7},{41,3,3});
        }
    }
    const double X=Long?-1190.:-550.;
    C.Block(Charcoal,{X,0,53},{24,196,244});
    for(double S:{-1.,1.})
    {
        Fascia(C,Alloy,{X+12,S*40,45},{1,0,0},78,206,11,6);
        C.Block(Teal,{X+21,S*40,88},{6,72,33});
        C.Block(Amber,{X+16,S*91,60},{9,4,188});
        C.Block(Charcoal,{X+24,S*12,27},{12,8,34});
        C.Beam(Brass,{X+29,S*12,18},{X+29,S*12,36},6,7);
    }
}

void Berth(FBuilder& C)
{
    // The resting camera is at (-924,-157,23). A quilt with broad
    // undulating stitched channels leaves the entire sightline clear.
    C.Block(Seat,{-861,-160,-38},{229,109,54});
    C.Cushion(Linen,{-861,-160,-6},{218,99,15});
    C.Cushion(Quilt,{-823,-161,5},{148,98,14});
    C.Cushion(Linen,{-943,-161,8},{44,84,17});
    C.Cushion(Linen,{-894,-161,12},{22,97,5});
    for(int J=0;J<5;++J)C.Cushion(Quilt,{-870.+J*27,-161,11},{29,93,6});
    C.Block(Charcoal,{-861,-163,112},{241,120,12});
    C.Block(Strip,{-931,-158,104},{62,14,5});
    C.Block(Brass,{-861,-106,108},{226,4,4});
    C.Block(Seat,{-861,-215,61},{231,9,91});
    for(int J=0;J<4;++J)
        Fascia(C,Seat,{-948.+J*57,-210.5,60},{0,1,0},54,82,7,6);
    // Recessed shelf, books and a retainer at the foot of the berth.
    C.Block(Alloy,{-803,-196,50},{84,22,4});
    for(int I=0;I<5;++I)
    {
        const double Z=15.+(I*7)%11;
        C.Block(I==0?Teal:I==3?Linen:Charcoal,{-781.-I*8,-195,52+Z*.5},{7,15,Z});
    }
    C.Block(Brass,{-803,-185,58},{84,3,3});
    for(double X:{-763.,-843.})C.Block(Alloy,{X,-185,55},{3,4,8});
    for(int J=0;J<2;++J)
    {
        Fascia(C,Ivory,{-915.+J*110,-105,-38},{0,1,0},103,46,7,5);
        C.Block(Brass,{-915.+J*110,-98,-32},{39,4,6});
    }
    for(double X:{-983.,-739.})C.Block(Ivory,{X,-160,45},{9,117,221});
    C.Block(Teal,{-675,-162,40},{113,114,216});
    Fascia(C,Alloy,{-674,-105,55},{0,1,0},92,161,10,5);
    C.Block(Charcoal,{-705,-98,52},{6,7,60});
}

void Tap(FBuilder& C,FVector P)
{
    C.Block(Alloy,P+FVector(0,21,13),{5,5,26});
    C.Beam(Alloy,P+FVector(0,21,26),P+FVector(0,14,32),5,5);
    C.Block(Alloy,P+FVector(0,5,32),{5,20,5});
    C.Block(Alloy,P+FVector(0,-5,29),{5,5,8});
    for(double S:{-1.,1.})C.Block(Brass,P+FVector(S*19,20,4),{9,8,9});
}

void Galley(FBuilder& C)
{
    const FVector Front(0,-1,0);
    C.Block(Teal,{-735,164,-25},{225,92,86});
    C.Block(Ivory,{-735,160,21},{236,106,7});
    C.Block(Charcoal,{-735,204,67},{239,8,88});
    C.Block(Brass,{-735,197,61},{226,5,5});
    for(int J=0;J<3;++J)
    {
        const double X=-811.+J*76;
        C.Block(Ivory,{X,165,119},{71,83,57});
        C.Block(Brass,{X,121,104},{47,5,4});
        Fascia(C,Ivory,{X,118,-24},Front,68,69,7,5);
        C.Block(Charcoal,{X,110,1},{48,4,5});
    }
    C.Block(Strip,{-735,140,88},{210,11,5});
    C.Block(Charcoal,{-786,151,26},{118,68,3});
    static constexpr FBand Induction[]={{1,0,Alloy},{.87,0,Amber}};
    for(double X:{-814.,-760.})Turn(C,{X,151,27.8},20,20,Induction,16);
    // Clamped saucepan and fitted lid on the induction pad.
    static constexpr FBand Pot[]={{.84,0,Alloy},{1,5,Alloy},{1,21,Alloy},
        {1.05,23,Brass},{1.05,25,Charcoal},{.3,28,Alloy},{.2,30,Charcoal},{0,30,Charcoal}};
    Turn(C,{-814,151,27.5},17,17,Pot);
    C.Beam(Seat,{-798,151,42},{-771,151,48},7,6);
    C.Block(Alloy,{-673,155,26},{80,65,4});
    static constexpr FBand Basin[]={{1,0,Alloy},{.88,4,Alloy},{.72,.8,Charcoal},{.13,.8,Alloy},{0,.8,Charcoal}};
    Turn(C,{-673,151,28},31,22,Basin,16);
    Tap(C,{-673,161,28});
    for(double X:{-821.,-793.,-765.})
    {
        C.Block(Alloy,{X,193,59},{3,4,32});
        C.Block(Brass,{X,193,41},{10,4,11});
    }
}

void Washroom(FBuilder& C)
{
    for(double X:{-1100.,-858.})C.Block(Ivory,{X,155,47},{10,119,234});
    for(double X:{-1070.,-888.})C.Block(Teal,{X,99,47},{64,9,234});
    C.Block(Teal,{-979,99,139},{119,9,46});
    C.Block(Alloy,{-979,158,-64},{229,104,5});
    // Moulded ceramic toilet with fitted lid, recessed drain and towel rail.
    static constexpr FBand Toilet[]={{.59,-61,Ivory},{.62,-36,Ivory},{1,-21,Ivory},{1,-13,Ivory},
        {.95,-10,Charcoal},{.94,-6,Seat},{0,-5,Seat}};
    Turn(C,{-1034,153,0},26,32,Toilet,16);
    C.Block(Ivory,{-1034,195,-15},{59,20,90});
    C.Block(Alloy,{-1034,183,14},{23,4,11});
    C.Block(Teal,{-912,177,-25},{78,58,83});
    Fascia(C,Ivory,{-912,148,-24},{0,-1,0},71,67,9,4);
    C.Block(Brass,{-912,141,-1},{28,4,4});
    C.Block(Ivory,{-912,173,18},{85,67,11});
    static constexpr FBand Sink[]={{.72,0,Ivory},{1,15,Ivory},{.88,15,Ivory},
                                  {.67,3,Ivory},{.14,3,Ivory},{0,3,Charcoal}};
    Turn(C,{-912,165,23.5},34,21,Sink,16);
    Tap(C,{-912,173,23.5});
    Fascia(C,Ivory,{-912,214,87},{0,-1,0},87,82,10,6);
    Fascia(C,Alloy,{-912,208,87},{0,-1,0},79,72,9,3);
    C.Block(Strip,{-912,201,126},{74,6,4});
    C.Block(Alloy,{-980,198,58},{5,5,178});
    C.Block(Alloy,{-980,176,139},{7,49,7});
    static constexpr FBand Shower[]={{0,0,Charcoal},{1,0,Alloy},{1,4,Alloy},{0,4,Alloy}};
    Turn(C,{-980,153,131},16,16,Shower);
    for(double X:{-1075.,-1005.})C.Block(Alloy,{X,209,91},{5,29,5});
    C.Block(Brass,{-1040,195,91},{76,5,5});
    C.Block(Linen,{-1042,191,71},{41,7,48});
    C.Block(Teal,{-1042,187,54},{41,2,4});
    static constexpr FBand Drain[]={{1,0,Alloy},{.8,.5,Alloy},{0,.5,Charcoal}};
    Turn(C,{-978,135,-61},11,11,Drain);
}

void InterceptorKit(FBuilder& C)
{
    // This is the only deck where the interior stays visible in chase.
    // Limit detail to the aft survival packs and pressure-frame bracing.
    for(double S:{-1.,1.})
    {
        const FVector In(0,-S,0);
        Fascia(C,Charcoal,{-417,S*73.5,39},In,146,43,7,4);
        for(double X:{-468.,-369.})
        {
            C.Block(Teal,{X,S*69,68},{7,4,109});
            C.Block(Brass,{X,S*65,47},{11,4,15});
        }
        C.Beam(Alloy,{88,S*83,122},{88,S*59,146},9,7);
        C.Beam(Teal,{118,S*84,121},{118,S*59,146},9,7);
        C.Block(Charcoal,{106,S*95,19},{41,14,39});
        C.Beam(Brass,{85,S*94,13},{85,S*94,33},6,6);
        C.Block(Teal,{-118,S*75,164},{680,5,5});
    }
}
}

void BuildCabin(FBuilder& C,uint8 Model)
{
    using namespace CabinFittings;
    if(Model==3)
    {
        InterceptorKit(C);
        return;
    }
    const bool Long=Model==1,Courier=Model==2;
    DeckPlates(C,Long,Courier);
    Passage(C,Long,Courier);
    Stowage(C,Long,Courier);
    if(Long)
    {
        for(double S:{-1.,1.})
        {
            C.Block(Charcoal,{-864,S*145,173},{624,127,45});
            C.Block(Strip,{-866,S*87,148},{579,13,4});
            C.Block(Teal,{-597,S*154,51},{16,108,238});
            C.Block(Brass,{-607,S*98,40},{7,6,216});
        }
        Berth(C);
        Galley(C);
        Washroom(C);
    }
}
}
