#include "VoyagerAirframe.h"

namespace VoyagerDeck::Geometry
{
namespace Peregrine
{
// Cross sections run from the centre of the keel up to the crown. Keeping
// glass and painted panels on the same stations prevents daylight cracks.
struct FStation
{
    double X,Keel,Chine,Shoulder,Crown,Width,Top;
    FVector At(int I,double Side) const
    {
        const double Camber=(Crown-Keel)*.042;
        switch(I)
        {
            case 0:return {X,0,Keel};
            case 1:return {X,Side*Width*.72,Keel+Camber*.45};
            case 2:return {X,Side*Width,Chine};
            case 3:return {X,Side*Width,Shoulder};
            case 4:return {X,Side*Top,Crown-Camber};
            case 5:return {X,Side*Top*.72,Crown-Camber*.19};
            default:return {X,0,Crown};
        }
    }
};

constexpr FStation Sections[]={
    {-622,-91,-68,55,128,111,79}, {-539,-108,-78,79,187,148,108},
    {-305,-108,-78,55,200,157,113}, {88,-108,-78,46,194,154,111},
    {157,-108,-78,40,193,153,109}, {330,-105,-75,35,190,146,97},
    // Sweep the canopy down to the low instrument brow. The forward
    // stations carry the lip into the nose without a step in profile.
    {552,-86,-62,1,12,137,99}, {674,-68,-46,-5,4,92,65},
    {808,-42,-35,-16,-11,27,16}, {838,-35,-31,-22,-19,9,5}
};

// Smooth the loft along and across the body but keep the canopy brow sharp.
FVector BodyNormal(int J,int I,double S)
{
    constexpr int Last=UE_ARRAY_COUNT(Sections)-1;
    const int Prev=J==0||J==6?J:J-1;
    const int Next=J==Last||J==5?J:J+1;
    const FVector Along=Sections[Next].At(I,S)-Sections[Prev].At(I,S);
    const auto& A=Sections[J];
    const FVector Across=I==0?FVector(0,S,0):I==6?FVector(0,-S,0):A.At(I+1,S)-A.At(I-1,S);
    return (Across^Along)*S;
}

void Tail(FBuilder& H,double S)
{
    // An inset blue aft shield carries the painted registry. Its amber edge
    // follows the entire shoulder, with a rolled metal lip on either side.
    constexpr FStation Steps[]={
        Sections[0], {-654,-77,-52,55,102,100,67}, {-665,-69,-48,54,95,96,63},
        {-669,-65,-44,53,91,92,60}, {-662,-58,-38,51,84,86,56}
    };
    constexpr EFinish Lip[]={Charcoal,Alloy,Amber,Charcoal};
    for(int I=0;I<6;++I)
    {
        for(int J=0;J<UE_ARRAY_COUNT(Lip);++J)
        {
            const auto& A=Steps[J];
            const auto& B=Steps[J+1];
            const FVector Radial=(A.At(I,S)+A.At(I+1,S))*.5-FVector(A.X,0,12);
            H.Face(I==0||I==5?Charcoal:Lip[J],A.At(I,S),B.At(I,S),B.At(I+1,S),A.At(I+1,S),
                   FVector(-140,0,0)+(J==3?-Radial:Radial));
        }
        const auto& Rim=Steps[UE_ARRAY_COUNT(Steps)-1];
        const FVector Centre(Rim.X,0,12);
        H.Face(Teal,Centre,Rim.At(I,S),Rim.At(I+1,S),Centre,{-1,0,0});
        const auto& Tip=Sections[UE_ARRAY_COUNT(Sections)-1];
        const FVector Point(Tip.X,0,-27);
        H.Face(Alloy,Point,Tip.At(I,S),Tip.At(I+1,S),Point,{1,0,0});
    }
}

void Fuselage(FBuilder& H)
{
    for(double S:{-1.,1.})
    {
        Tail(H,S);
        for(int J=0;J+1<UE_ARRAY_COUNT(Sections);++J)
        {
            const auto& A=Sections[J];
            const auto& B=Sections[J+1];
            const bool Glazed=J==2||J==4||J==5;
            for(int I=0;I<6;++I)
            {
                EFinish M=I==0?Charcoal:I==1?Alloy:Ivory;
                if((I==3&&Glazed)||(I>=4&&J==5))M=Window;
                if((I==5&&J<5)||(I==1&&J>=6)||(I==4&&J>=6))M=Teal;
                if(I==2&&J==8)M=Charcoal;
                if(M==Window)
                {
                    H.Face(M,A.At(I,S),B.At(I,S),B.At(I+1,S),A.At(I+1,S),I==3?FVector(0,S,1):FVector(1,0,1));
                    continue;
                }
                H.SmoothFace(M,A.At(I,S),B.At(I,S),B.At(I+1,S),A.At(I+1,S),
                    BodyNormal(J,I,S),BodyNormal(J+1,I,S),BodyNormal(J+1,I+1,S),BodyNormal(J,I+1,S));
            }
            if(Glazed)
            {
                H.Beam(Charcoal,A.At(3,S),B.At(3,S),9,9);
                H.Beam(Charcoal,A.At(4,S),B.At(4,S),9,9);
                H.Beam(Alloy,A.At(3,S),A.At(4,S),10,11);
                if(J!=4)H.Beam(Teal,B.At(3,S),B.At(4,S),9,10);
            }
            if(J==5||J==6)
                for(int I=4;I<6;++I)H.Beam(Charcoal,A.At(I,S),A.At(I+1,S),10,8);
        }
        H.Beam(Amber,{681,S*89,-10},{731,S*63,-19},5,5);
    }
}

// The leading edge, alloy lip and painted upper skin share a continuous
// airfoil. Gradually increasing dihedral rolls the wing into its tip.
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
        {593,-167,-660,45,18}, {651,-248,-665,67,15}, {702,-346,-674,96,11},
        {743,-441,-695,142,9}, {773,-528,-716,201,7}
    };
    constexpr double Chords[]={0,.038,.18,.48,.79,.93,1.};
    constexpr double Foil[]={.16,.71,1.,.90,.59,.37,.16};
    constexpr int Tip=UE_ARRAY_COUNT(Stations)-1;
    constexpr int Back=UE_ARRAY_COUNT(Chords)-1;
    for(double Face:{-1.,1.})
    {
        auto Point=[&](int I,int J){return Stations[I].At(S,Chords[J],Face*Foil[J]);};
        auto Normal=[&](int I,int J)
        {
            const FVector Span=Point(I<Tip?I+1:I,J)-Point(I>0?I-1:I,J);
            const FVector Chord=Point(I,J<Back?J+1:J)-Point(I,J>0?J-1:J);
            return (Span^Chord)*(S*Face);
        };
        for(int I=0;I<Tip;++I)
        {
            for(int J=0;J<Back;++J)
            {
                const EFinish M=J==0?Alloy:I>=Tip-2?Teal:Face<0||J==Back-1?Charcoal:Ivory;
                H.SmoothFace(M,Point(I,J),Point(I+1,J),Point(I+1,J+1),Point(I,J+1),
                    Normal(I,J),Normal(I+1,J),Normal(I+1,J+1),Normal(I,J+1));
            }
        }
    }
    for(int I=0;I<Tip;++I)
    {
        const auto& A=Stations[I];
        const auto& B=Stations[I+1];
        for(double Edge:{0.,1.})
            H.Face(Edge==0?Alloy:Charcoal,A.At(S,Edge,.16),B.At(S,Edge,.16),
                   B.At(S,Edge,-.16),A.At(S,Edge,-.16),{1.-2.*Edge,0,0});
    }
    for(int J=0;J<Back;++J)
    {
        const auto& A=Stations[Tip];
        H.Face(J==2?(S<0?Amber:Ice):Alloy,A.At(S,Chords[J],Foil[J]),A.At(S,Chords[J+1],Foil[J+1]),
               A.At(S,Chords[J+1],-Foil[J+1]),A.At(S,Chords[J],-Foil[J]),{0,S,0});
    }

    // Separate swept canard and a paired linear accelerator on the cheek.
    const FVector P(492,S*124,-10),Q(326,S*365,-11),R(258,S*386,-12),T(304,S*127,-10);
    const FVector D(0,0,15);
    H.Face(Teal,P,Q,R,T,{0,0,1});
    H.Face(Charcoal,P-D,Q-D,R-D,T-D,{0,0,-1});
    H.Face(Ivory,P,P-D,Q-D,Q,{1,S,0});
    H.Face(Alloy,Q,Q-D,R-D,R,{0,S,0});
    H.Face(Charcoal,R,R-D,T-D,T,{-1,0,0});
    const double Y=S*245;
    H.Ring(Charcoal,{193,Y,-19},43,24,30,16);
    H.Ring(Ivory,{236,Y,-19},143,30,27,16);
    H.Ring(Charcoal,{379,Y,-19},25,27,19,16);
    H.Ring(Alloy,{404,Y,-19},113,19,15,16);
    H.Ring(Teal,{517,Y,-19},39,15,16,16);
    H.Ring(Ice,{556,Y,-19},5,16,.1,16);
}

void Engine(FBuilder& H,double S)
{
    const double Y=S*258;
    auto Band=[&](EFinish M,double X,double End,double R0,double R1)
    {
        H.Ring(M,{X,Y,-2},End-X,R0,R1,28);
    };
    // Contiguous, closed cowl. The two ends meet at the same diameter
    // as the fairing so the inlet and nozzle never show through the skin.
    // Cant the forward duct clear of the wing. Shearing the existing
    // cylinder keeps its cylindrical paint unwrap and leaves both aft
    // jet sockets on their original axes. Its circumferential tangent
    // has zero axial component and is unchanged by the shear.
    int32 Start[Count];
    for(int I=0;I<Count;++I)Start[I]=H.Parts[I].V.Num();
    Band(Ivory,-643,-112,96,91);
    Band(Ivory,-112,85,91,84);
    Band(Teal,85,138,84,76);
    Band(Alloy,138,187,76,71);
    Band(Charcoal,187,193,71,34);
    Band(Brass,193,195,34,30);
    Band(Charcoal,195,199,30,.1);
    constexpr double Rise=60./842.;
    for(int I=0;I<Count;++I)
    {
        auto& Part=H.Parts[I];
        for(int32 J=Start[I];J<Part.V.Num();++J)
        {
            Part.V[J].Z+=Rise*(Part.V[J].X+643.);
            Part.N[J].X-=Rise*Part.N[J].Z;
            Part.N[J].Normalize();
        }
    }
    Band(Alloy,-682,-643,89,96);
    Band(Teal,-714,-682,84,89);
    Band(Charcoal,-792,-714,79,84);
    Band(Alloy,-807,-792,83,79);
    Band(Alloy,-807,-810,83,69);
    Band(DriveBlue,-810,-813,69,58);
    Band(Charcoal,-813,-815,58,40);
    Band(Ice,-815,-816,40,.1);

    // A tapered swept fin saddles each nacelle. A single oblique flash
    // broadens toward the trailing edge, clear of the ivory leading lip.
    const FVector A(-609,Y,57),B(-202,Y,58),C(-585,S*382,231),D(-763,S*397,258);
    const FVector Root(0,13,0),Tip(0,4,0);
    H.Face(Alloy,A-Root,A+Root,D+Tip,D-Tip,{-1,0,0});
    H.Face(Ivory,B-Root,B+Root,C+Tip,C-Tip,{1,0,0});
    H.Face(Amber,D-Tip,D+Tip,C+Tip,C-Tip,{0,0,1});
    constexpr double Back[]={0,.56,.81,1};
    constexpr double Front[]={0,.85,.93,1};
    constexpr EFinish Stripe[]={Teal,Ivory,Teal};
    for(double T:{-1.,1.})
    {
        auto Rear=[&](int I){return FMath::Lerp(A+Root*T,D+Tip*T,Back[I]);};
        auto Lead=[&](int I){return FMath::Lerp(B+Root*T,C+Tip*T,Front[I]);};
        for(int I=0;I<UE_ARRAY_COUNT(Stripe);++I)
            H.Face(Stripe[I],Rear(I),Lead(I),Lead(I+1),Rear(I+1),{0,T,0});
    }
}

void Cabin(FBuilder& C)
{
    // Stop the footwell just under the console. Continuing the full-width
    // slab into the rising nose exposed both corners below the keel.
    C.Block(Charcoal,{-36,0,-75},{1008,238,11});
    for(int I=0;I<14;++I)C.Block(Alloy,{-493.+I*65,0,-69},{62,130,2});
    C.Block(Charcoal,{-538,0,43},{20,208,227});
    C.Block(Teal,{-530,0,39},{11,156,212});
    C.Block(Charcoal,{-524,0,89},{2,145,32});
    C.Block(Charcoal,{106,0,160},{44,183,34});
    C.Block(Charcoal,{-124,0,171},{776,182,9});
    C.Block(Strip,{-132,0,165},{322,9,3});
    for(double S:{-1.,1.})
    {
        C.Block(Charcoal,{106,S*100,39},{44,27,215});
        C.Block(Ice,{106,S*85,52},{21,3,161});
        C.Block(Charcoal,{-50,S*124,-18},{876,20,109});
        C.Block(Teal,{-28,S*118,33},{756,19,15});
        // Close the inside of the nose. The outside shell is one-sided,
        // and the smaller panels leave the sill visible from the seat.
        const auto& Bow=Sections[6];
        const FVector Corner=Bow.At(4,S);
        C.Beam(Alloy,{323,S*92,167},Corner,8,9);
        C.Beam(Charcoal,{326,S*139,29},Bow.At(3,S),16,14);
        const FVector Heel(467,0,-70),Edge(467,S*116,-70);
        for(int I=3;I<6;++I)
            C.Face(Charcoal,Bow.At(I,S),Bow.At(I+1,S),Heel,Heel,{-1,0,1});
        C.Face(Charcoal,Heel,Bow.At(3,S),Edge,Heel,{-1,0,1});
        C.Face(Charcoal,Bow.At(3,S),Sections[5].At(3,S),{330,S*116,-70},Edge,{0,-S,0});
        C.Block(Alloy,{-417,S*94,45},{173,33,216});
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
        Legs.Skid(-495,Side*287,67,37,Brass);
        Legs.Beam(Alloy,{390,Side*46,-78},{450,Side*23,-147},17,19);
    }
    Legs.Skid(448,0,63.5,44.5);
    Peregrine::Cabin(Cabin);
}
} // namespace VoyagerDeck::Geometry
