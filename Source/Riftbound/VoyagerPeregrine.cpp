#include "VoyagerAirframe.h"

namespace VoyagerDeck::Geometry
{
namespace Peregrine
{
// All stations are in the body's local frame. The belly carries through
// under the cockpit so there is no seam at the base of the glazing.
struct FStation
{
    double X,Keel,Chine,Shoulder,Crown,Width,Top;
    FVector At(int I,double Side) const
    {
        switch(I)
        {
            case 0:return {X,0,Keel};
            case 1:return {X,Side*Width*.77,Keel};
            case 2:return {X,Side*Width,Chine};
            case 3:return {X,Side*Width,Shoulder};
            case 4:return {X,Side*Top,Crown};
            default:return {X,0,Crown};
        }
    }
};

void Fuselage(FBuilder& H)
{
    constexpr FStation Sections[]={
        {-622,-91,-68,48,122,109,83}, {-539,-108,-72,76,183,137,97},
        {-305,-108,-72,55,194,157,113}, {88,-108,-72,46,186,154,111},
        {157,-108,-72,40,187,151,104}, {330,-105,-70,35,184,146,93},
        {552,-86,-56,18,27,137,99}, {674,-68,-46,4,14,92,65},
        {808,-42,-35,-16,-11,27,16}, {838,-35,-31,-22,-19,9,5}
    };
    for(double S:{-1.,1.})
    {
        const FVector Normals[]={{0,0,-1},{0,S,-1},{0,S,0},{0,S,1},{0,0,1}};
        for(int J=0;J+1<UE_ARRAY_COUNT(Sections);++J)
        {
            const auto& A=Sections[J];
            const auto& B=Sections[J+1];
            for(int I=0;I<5;++I)
            {
                EFinish M=I==0?Charcoal:I==1?Alloy:Ivory;
                if(I==3&&(J==2||J==4||J==5))M=Window;
                if(I==4&&J==5)M=Window;
                if(I==4&&(J==0||J==1||J==2))M=Teal;
                if(I==1&&J>=6)M=Teal;
                if(I==2&&J==8)M=Charcoal;
                H.Face(M,A.At(I,S),B.At(I,S),B.At(I+1,S),A.At(I+1,S),Normals[I]);
            }
            if(J==2||J==4||J==5)
            {
                H.Beam(Charcoal,A.At(3,S),B.At(3,S),9,9);
                H.Beam(Charcoal,A.At(4,S),B.At(4,S),9,9);
                H.Beam(Alloy,A.At(3,S),A.At(4,S),10,11);
                H.Beam(Teal,B.At(3,S),B.At(4,S),9,10);
            }
        }
        // A pair of converging paint darts on the nose and a dorsal spine.
        H.Face(Teal,{553,S*40,28},{553,S*82,28},{806,S*14,-9},{806,S*8,-9},{0,0,1});
        H.Beam(Teal,{550,S*114,20},{808,S*23,-13},11,7);
        H.Beam(Amber,{681,S*89,-10},{731,S*63,-19},5,5);
        H.Beam(Ivory,{-544,S*73,187},{-301,S*64,197},21,9);
        H.Beam(Ivory,{-301,S*64,197},{83,S*39,189},20,9);
        H.Beam(Teal,{-615,S*112,-12},{132,S*145,-18},12,18);
        H.Beam(Alloy,{-622,S*98,76},{-539,S*130,133},10,10);
        H.Block(Amber,{-632,S*85,28},{6,6,124});
        H.Block(Ivory,{-630,S*36,15},{8,68,167});
        H.Block(Teal,{-636,S*36,39},{6,66,33});
        H.Block(Strip,{-639,S*38,90},{5,61,4});
    }
    H.Block(Charcoal,{-618,0,14},{20,180,214});
    H.Block(Alloy,{838,0,-27},{3,15,14});
    H.Block(Charcoal,{-248,0,199},{200,78,10});
    for(int I=0;I<9;++I)H.Block(Alloy,{-337.+I*22,0,206},{9,70,6});
    H.Beam(Charcoal,{331,-93,184},{331,93,184},11,10);
    H.Beam(Charcoal,{552,-128,24},{552,128,24},13,8);
}

// Cranked span with a thin leading edge, tapered thickness and upswept
// outer panels. Colour and control surfaces are cut into the wing mesh.
struct FWing
{
    double Y,Front,Back,Z,Depth;
    FVector At(double Side,double Chord,double Layer) const
    {
        return {FMath::Lerp(Front,Back,Chord),Side*Y,Z+Depth*Layer};
    }
};
void Wing(FBuilder& H,double S)
{
    constexpr FWing Stations[]={
        {118,379,-617,-12,38}, {345,175,-641,-6,33}, {411,97,-649,1,28},
        {593,-167,-660,45,18}, {633,-226,-661,59,15},
        {702,-346,-674,89,11}, {773,-528,-716,201,7}
    };
    constexpr double Chords[]={0,.038,.10,.64,.667,.88,1.};
    constexpr double Foil[]={.23,.73,1.,.82,.77,.49,.22};
    for(int I=0;I+1<UE_ARRAY_COUNT(Stations);++I)
    {
        const FWing& A=Stations[I];
        const FWing& B=Stations[I+1];
        for(int J=0;J+1<UE_ARRAY_COUNT(Chords);++J)
        {
            EFinish Panel=Ivory;
            if(J==0||J==5)Panel=Alloy;
            if(J==1||I==3||I==5)Panel=Teal;
            if(J==3)Panel=Charcoal;
            if(I==1&&J==4)Panel=Teal;
            for(double Face:{-1.,1.})
                H.Face(Face>0?Panel:J==1?Teal:Charcoal,
                    A.At(S,Chords[J],Face*Foil[J]),B.At(S,Chords[J],Face*Foil[J]),
                    B.At(S,Chords[J+1],Face*Foil[J+1]),A.At(S,Chords[J+1],Face*Foil[J+1]),{0,0,Face});
        }
        for(double Edge:{0.,1.})
            H.Face(Edge==0?Ivory:Charcoal,A.At(S,Edge,.23),B.At(S,Edge,.23),
                   B.At(S,Edge,-.23),A.At(S,Edge,-.23),{1.-2.*Edge,0,0});
    }
    H.Beam(Alloy,{-531,S*773,201},{-712,S*773,201},13,15);
    H.Beam(S<0?Amber:Ice,{-546,S*774,210},{-651,S*774,210},9,5);
    H.Beam(Charcoal,{-299,S*481,32},{-594,S*529,39},18,15);
    H.Beam(Ice,{-464,S*508,41},{-561,S*524,45},5,3);
    // A separate swept canard and a paired linear accelerator on the cheek.
    const FVector P(492,S*124,-10),Q(326,S*365,-11),R(258,S*386,-12),T(304,S*127,-10);
    const FVector D(0,0,15);
    H.Face(Teal,P,Q,R,T,{0,0,1});
    H.Face(Charcoal,P-D,Q-D,R-D,T-D,{0,0,-1});
    H.Face(Ivory,P,P-D,Q-D,Q,{1,S,0});
    H.Face(Alloy,Q,Q-D,R-D,R,{0,S,0});
    H.Face(Charcoal,R,R-D,T-D,T,{-1,0,0});
    const double Y=S*245;
    H.Ring(Charcoal,{193,Y,-19},224,26,23,10);
    H.Ring(Ivory,{236,Y,-19},143,30,27,10);
    H.Ring(Alloy,{390,Y,-19},163,20,11,12);
    H.Ring(Teal,{517,Y,-19},39,16,16,12);
    H.Ring(Ice,{556,Y,-19},5,14,.1,12);
}

void Engine(FBuilder& H,double S)
{
    const double Y=S*258;
    auto Band=[&](EFinish M,double X,double End,double R0,double R1)
    {
        H.Ring(M,{X,Y,-2},End-X,R0,R1,20);
    };
    // Inlet, segmented nacelle and the recessed throat of the drive.
    Band(Charcoal,-720,175,81,71);
    Band(Ivory,-643,-364,96,92);
    Band(Teal,-364,-324,92,92);
    Band(Ivory,-324,85,92,84);
    Band(Teal,85,138,84,76);
    Band(Alloy,138,187,76,71);
    Band(Charcoal,187,198,71,22);
    for(int I=-2;I<=2;++I)H.Block(Alloy,{197,Y,-2.+I*21},{7,121.-I*I*7,6});
    H.Beam(Teal,{-600,Y,94},{78,Y,80},42,6);
    for(int I=0;I<6;++I)H.Block(Charcoal,{-178.+I*27,Y,89.-I*.52},{15,67,6});
    Band(Alloy,-682,-643,89,96);
    Band(Teal,-714,-682,84,89);
    Band(Charcoal,-792,-714,79,84);
    Band(Alloy,-807,-792,83,79);
    Band(Alloy,-807,-810,83,69);
    Band(DriveBlue,-810,-813,69,58);
    Band(Charcoal,-813,-815,58,40);
    Band(Ice,-815,-816,40,.1);
    for(int I=0;I<16;++I)
    {
        const double A=I*UE_PI/8.;
        const FVector Radial(0,FMath::Cos(A),FMath::Sin(A));
        H.Beam(I%4?Alloy:Brass,FVector(-784,Y,-2)+Radial*80,FVector(-720,Y,-2)+Radial*85,13,7);
    }

    // Canted rudder blades with a split flash across both sides.
    const FVector A(-609,Y,66),B(-202,Y,72),C(-585,S*382,231),D(-763,S*397,258);
    const FVector Offset(0,10,0);
    const FVector Edge[]={A,B,C,D,A};
    for(int I=0;I<4;++I)
        H.Face(I==1?Ivory:Alloy,Edge[I]-Offset,Edge[I]+Offset,Edge[I+1]+Offset,Edge[I+1]-Offset,
               (Edge[I]+Edge[I+1])*.5-(A+B+C+D)*.25);
    constexpr double Cuts[]={0,.19,.22,.66,.88,1};
    constexpr EFinish Stripe[]={Teal,Brass,Teal,Ivory,Teal};
    for(double T:{-1.,1.})
    {
        const FVector O=Offset*T;
        for(int I=0;I<UE_ARRAY_COUNT(Stripe);++I)
            H.Face(Stripe[I],FMath::Lerp(A,D,Cuts[I])+O,FMath::Lerp(B,C,Cuts[I])+O,
                   FMath::Lerp(B,C,Cuts[I+1])+O,FMath::Lerp(A,D,Cuts[I+1])+O,{0,T,0});
    }
    H.Beam(Amber,D,FMath::Lerp(D,C,.46),14,6);
}

void Cabin(FBuilder& C)
{
    C.Block(Charcoal,{0,0,-75},{1084,238,11});
    for(int I=0;I<14;++I)C.Block(Alloy,{-493.+I*65,0,-69},{62,130,2});
    C.Block(Charcoal,{-538,0,43},{20,245,227});
    C.Block(Teal,{-530,0,39},{11,156,212});
    C.Block(Charcoal,{-524,0,89},{2,145,32});
    C.Block(Charcoal,{106,0,165},{44,228,42});
    C.Block(Charcoal,{-124,0,171},{776,182,9});
    C.Block(Strip,{-132,0,165},{322,9,3});
    for(double S:{-1.,1.})
    {
        C.Block(Charcoal,{106,S*108,39},{44,43,215});
        C.Block(Ice,{106,S*85,52},{21,3,161});
        C.Block(Charcoal,{-50,S*124,-18},{876,20,109});
        C.Block(Teal,{-28,S*118,33},{756,19,15});
        C.Beam(Alloy,{323,S*92,167},{532,S*97,29},8,9);
        C.Beam(Charcoal,{326,S*139,29},{539,S*127,19},16,14);
        C.Block(Alloy,{-417,S*103,45},{173,51,216});
        C.Block(Seat,{-417,S*76,68},{158,5,110});
        C.Block(Amber,{-395,S*72,101},{75,4,4});
        C.Block(Strip,{-78,S*69,-68},{730,3,2});
        C.Block(Seat,{349,S*43,-1},{72,13,13});
        C.Block(Alloy,{325,S*42,-18},{14,9,33});
        C.Beam(Seat,{313,S*32,-20},{299,S*32,83},17,17);
        C.Block(Charcoal,{414,S*102,-19},{84,43,66});
        for(int I=0;I<4;++I)
        {
            C.Block(Alloy,{395.+I*14,S*103,15},{10,27,3});
            C.Block(I==1?Amber:Ice,{395.+I*14,S*103,17},{6,14,1.5});
        }
        C.Beam(Alloy,{398,S*47,-30},{387,S*47,5},6,7);
        C.Block(Charcoal,{387,S*47,9},{15,12,15});
        C.Block(Amber,{383,S*47,17},{6,8,3});
    }
}
} // namespace Peregrine

void BuildPeregrine(FBuilder& Hull,FBuilder& Legs,FBuilder& Cabin)
{
    Peregrine::Fuselage(Hull);
    for(double Side:{-1.,1.})
    {
        Peregrine::Wing(Hull,Side);
        Peregrine::Engine(Hull,Side);
        Legs.Beam(Alloy,{-425,Side*241,-66},{-495,Side*287,-147},26,21);
        Legs.Beam(Charcoal,{-556,Side*261,-75},{-495,Side*287,-147},13,11);
        Legs.Block(Charcoal,{-495,Side*287,-153},{134,74,14});
        Legs.Block(Brass,{-495,Side*287,-144},{84,60,5});
        Legs.Beam(Alloy,{390,Side*46,-78},{450,Side*23,-147},17,19);
    }
    Legs.Block(Charcoal,{448,0,-153},{127,89,14});
    Legs.Block(Alloy,{448,0,-141},{75,71,10});
    Peregrine::Cabin(Cabin);
}
} // namespace VoyagerDeck::Geometry
