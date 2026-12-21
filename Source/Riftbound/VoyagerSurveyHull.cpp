#include "VoyagerAirframe.h"

namespace VoyagerDeck::Geometry
{
namespace Survey
{
// Shared cross section from keel to crown. The same vertices bound the
// glazing, shoulder stripe, belly and rear pressure door, including where
// the longer cabin pushes the transom back by 6.4 m.
struct FFrame
{
    double X,Width,Keel,Sill,Shoulder,Crown,Band;
    FVector At(int I,double S) const
    {
        auto P=[&](double Y,double Z){return FVector(X,S*Y,Z);};
        switch(I)
        {
            case 0:return P(0,Keel);
            case 1:return P(Width*.73,Keel+5);
            case 2:return P(Width*.95,FMath::Lerp(Keel,Sill,.31));
            case 3:return P(Width,FMath::Lerp(Keel,Sill,.57));
            case 4:return P(Width*.99,FMath::Lerp(Keel,Sill,.74));
            case 5:return P(Width*.95,Sill);
            case 6:return P(Width*.86,Shoulder);
            case 7:return P(Width*.81,FMath::Lerp(Shoulder,Crown,.40));
            case 8:return P(Band+10,Crown-15);
            case 9:return P(Band,Crown-11);
            case 10:return P(Band-41,Crown-4);
            case 12:return P(41-Band,Crown-4);
            default:return P(0,Crown);
        }
    }
};

void PressureShell(FBuilder& H,bool Long,bool Swift,double S)
{
    const double Aft=Long?-1365.:-725.;
    const FFrame Frames[]={
        {Aft,191,-85,-5,118,159,118},
        {Aft+48,220,-99,0,148,187,127},
        {Aft+91,235,-106,0,169,209,141},
        {Aft+165,250,-114,0,184,226,154},
        {Long?-704.:-428.,252,-114,0,184,234,Swift?173.:162.},
        {-298,252,-114,0,184,234,Swift?168.:170.},
        {112,252,-114,0,184,234,Swift?151.:161.},
        {345,252,-111,0,184,228,Swift?135.:146.},
        {456,252,-108,0,184,222,Swift?122.:133.},
        {535,252,-104,0,184,215,Swift?112.:124.}
    };
    constexpr int Last=UE_ARRAY_COUNT(Frames)-1;
    const EFinish Paint[]={Charcoal,Charcoal,Alloy,Teal,Ivory,Ivory,Charcoal,Ivory,Long?Brass:Alloy,Teal,Ivory};
    // Derive smooth normals from adjacent longitudinal and transverse chords.
    auto N=[&](int J,int I)
    {
        const auto& Frame=Frames[J];
        const FVector Across=Frame.At(I+1,S)-(I==0?Frame.At(1,-S):Frame.At(I-1,S));
        const FVector Along=Frames[FMath::Min(J+1,Last)].At(I,S)-Frames[FMath::Max(J-1,0)].At(I,S);
        return (Along^Across)*-S;
    };
    for(int J=0;J<Last;++J)
    {
        const auto& A=Frames[J];
        const auto& B=Frames[J+1];
        for(int I=0;I<11;++I)
        {
            const EFinish M=(I==5&&A.X>=-298)?Window:Paint[I];
            H.SmoothFace(M,A.At(I,S),B.At(I,S),B.At(I+1,S),A.At(I+1,S),
                N(J,I),N(J+1,I),N(J+1,I+1),N(J,I+1));
        }
    }

    // Inward-facing ceiling, lining and floor hide the back of the skin
    // in the walkable deck. Keep both ends open for the window and hatch.
    const double Rear=Aft+153;
    H.Lining=true;
    H.Face(Ivory,{Rear,0,196},{535,0,196},{535,S*215,196},{Rear,S*215,196},{0,0,-1});
    H.Face(Charcoal,{Rear,0,-70},{584,0,-70},{584,S*225,-70},{Rear,S*225,-70},{0,0,1});
    H.Face(Charcoal,{Rear,S*225,-70},{584,S*225,-70},{584,S*235,0},{Rear,S*235,0},{0,-S,0});
    H.Face(Charcoal,{Rear,S*225,0},{-293,S*225,0},{-293,S*213,197},{Rear,S*213,197},{0,-S,0});
    H.Face(Charcoal,{Rear,0,-70},{Rear,S*225,-70},{Rear,S*225,196},{Rear,0,196},{1,0,0});
    H.Lining=false;
    H.Beam(Charcoal,{-298,S*239,-4},{535,S*239,-4},22,11);
    H.Beam(Charcoal,{-298,S*212,188},{535,S*212,188},19,18);
    for(double X:{-295.,-61.,136.,384.})
    {
        const double Rake=X<-290.?0.:Swift?84.:52.;
        H.Beam(Charcoal,{X,S*239,-5},{X-Rake,S*216,188},15,19);
        H.Beam(Alloy,{X,S*249,-5},{X-Rake,S*226,188},9,7);
    }

    // Recess the oblong airlock in nested machined reveals. Leave the
    // centre of the door clear for the airframe number on the tail plate.
    const auto& T=Frames[0];
    const FVector2D Rim[]={{0,-69},{64,-69},{86,-52},{93,-29},{93,-8},{93,29},
        {93,105},{85,123},{69,135},{54,139},{41,140},{0,140}};
    auto Seal=[&](int I,double Depth,double Scale)
    {
        return FVector(Aft+Depth,S*Rim[I].X*Scale,36+(Rim[I].Y-36)*Scale);
    };
    for(int I=0;I<11;++I)
    {
        auto Band=[&](EFinish M,FVector A,FVector B,FVector C,FVector D)
        {
            H.Face(M,A,B,C,D,{-1,0,0});
        };
        Band(I<2?Charcoal:I==3?Teal:Ivory,T.At(I,S),T.At(I+1,S),Seal(I+1,0,1.08),Seal(I,0,1.08));
        Band(Alloy,Seal(I,0,1.08),Seal(I+1,0,1.08),Seal(I+1,-5,1),Seal(I,-5,1));
        Band(I>=3&&I<=7?Strip:Teal,Seal(I,-5,1),Seal(I+1,-5,1),Seal(I+1,-5,.95),Seal(I,-5,.95));
        Band(Charcoal,Seal(I,-5,.95),Seal(I+1,-5,.95),Seal(I+1,8,.88),Seal(I,8,.88));
        const FVector Hub(Aft+8,0,36);
        Band(Charcoal,Seal(I,8,.88),Seal(I+1,8,.88),Hub,Hub);
    }

    // Sweep the glazing around the pilots. The bowed glass, roof return,
    // sill and foredeck meet along two shared arcs, right up to the jamb.
    const auto& Bow=Frames[Last];
    const FFrame Nose[]={
        Bow,{602,252,-101,-3,0,0,0},{708,225,-91,-12,0,0,0},
        {772,177,-78,-23,0,0,0},{812,120,-68,-34,0,0,0},
        {830,73,-62,-42,0,0,0},{837,31,-58,-47,0,0,0}
    };
    auto Top=[&](double T){return FVector(604-69*T*T,Bow.At(6,S).Y*T,211-27*T*T);};
    auto Base=[&](double T){return FVector(713-111*T*T,Bow.At(5,S).Y*T,-8+5*T*T);};
    auto GlassNormal=[&](double T){return FVector(1,S*.86*T,.50-.14*T*T);};
    // Keep the fan centre ahead of the outermost canopy tangent.
    const FVector Hub(828,0,-42);
    H.Face(Window,Bow.At(5,S),Base(1),Top(1),Bow.At(6,S),{0,S,0});
    H.Beam(Charcoal,{535,S*239,-4},Base(1)+FVector(0,0,-4),22,11);
    H.Beam(Ivory,Base(1),Top(1),22,21);
    H.Beam(Charcoal,Base(.81),Top(.81),8,10);
    for(int I=6;I<11;++I)
    {
        const double A=Bow.At(I,S).Y/Bow.At(6,S).Y;
        const double B=Bow.At(I+1,S).Y/Bow.At(6,S).Y;
        H.SmoothFace(Window,Base(A),Base(B),Top(B),Top(A),
            GlassNormal(A),GlassNormal(B),GlassNormal(B),GlassNormal(A));
        H.Face(Ivory,Bow.At(I,S),Bow.At(I+1,S),Top(B),Top(A),{0,0,1});
        H.Face(Ivory,Base(A),Base(B),Hub,Hub,{0,0,1});
        H.Beam(Charcoal,Top(A),Top(B),11,11);
        H.Beam(Alloy,Base(A),Base(B),10,10);
        H.Lining=true;
        const FVector Ceiling(535,0,196),Footwell(584,0,-70);
        H.Face(Charcoal,Ceiling,Top(A),Top(B),Ceiling,{0,0,-1});
        H.Face(Charcoal,Footwell,Base(A),Base(B),Footwell,{-1,0,1});
        H.Lining=false;
    }
    H.Lining=true;
    H.Face(Charcoal,{535,0,196},{535,S*215,196},Top(1),{535,0,196},{-1,0,0});
    H.Face(Charcoal,{584,0,-70},{584,S*225,-70},Base(1),{584,0,-70},{-1,0,1});
    H.Lining=false;
    for(int J=0;J+1<UE_ARRAY_COUNT(Nose);++J)
    {
        const auto& A=Nose[J];
        const auto& B=Nose[J+1];
        for(int I=0;I<5;++I)
            H.Face(Paint[I],A.At(I,S),B.At(I,S),B.At(I+1,S),A.At(I+1,S),{0,S,-1});
        if(J>0)H.Face(J>3?Teal:Ivory,A.At(5,S),B.At(5,S),Hub,Hub,{0,0,1});
    }
    const auto& Tip=Nose[UE_ARRAY_COUNT(Nose)-1];
    H.Face(Teal,Tip.At(5,S),{Tip.X,0,Tip.Sill},Hub,Hub,{0,0,1});
    for(int I=0;I<5;++I)
        H.Face(Alloy,Tip.At(I,S),Tip.At(I+1,S),{Tip.X,0,Tip.Sill},{Tip.X,0,Tip.Sill},{1,0,0});
}

struct FFoil
{
    double Y,Lead,Trail,Z,Radius;
    FVector At(double S,double Chord,double Height) const
    {
        return {FMath::Lerp(Lead,Trail,Chord),S*Y,Z+Radius*Height};
    }
};

void Wing(FBuilder& H,double S,bool Long,bool Swift)
{
    // Thicker lifting root and gently washed-out tips, with an integrated
    // reflex winglet on the courier. Tip lamps seal the edge of the foil.
    const FFoil Foils[]={
        {230,Swift?123.:220.,Long?-996.:-632.,-46,35},
        // End the liveaboard's longer strake before the return-fold bore.
        {305,Swift?80.:159.,Long?-742.:-645.,-45,36},
        {389,Swift?18.:62.,Long?-728.:-659.,-44,36},
        {445,Swift?-67.:-10.,Long?-713.:-663.,-45,31},
        {500,Swift?-175.:-97.,-672,-46,27},
        {576,Swift?-272.:-189.,-679,-46,23},
        {647,Swift?-346.:-253.,-691,-40,21},
        {717,Swift?-407.:-334.,-702,Swift?-3.:-33.,15},
        {753,Swift?-473.:-388.,-704,Swift?53.:-23.,11},
        {774,Swift?-571.:-447.,-666,Swift?110.:-14.,8}
    };
    constexpr int Last=UE_ARRAY_COUNT(Foils)-1;
    constexpr double Chord[]={0,.036,.092,.325,.855,.951,1};
    constexpr double Height[]={.18,.61,.82,1,.51,.29,.15};
    constexpr int Trailing=UE_ARRAY_COUNT(Chord)-1;
    for(double Side:{1.,-1.})
    {
        auto P=[&](int J,int K){return Foils[J].At(S,Chord[K],Height[K]*Side);};
        auto N=[&](int J,int K)
        {
            const FVector Along=P(J,FMath::Min(K+1,Trailing))-P(J,FMath::Max(K-1,0));
            const FVector Across=P(FMath::Min(J+1,Last),K)-P(FMath::Max(J-1,0),K);
            return (Across^Along)*(S*Side);
        };
        for(int J=0;J<Last;++J)
        {
            for(int K=0;K<Trailing;++K)
            {
                EFinish M=K==0?Alloy:K==1?Teal:K==Trailing-1?Charcoal:Ivory;
                if(Side<0&&K>1)M=Charcoal;
                H.SmoothFace(M,P(J,K),P(J+1,K),P(J+1,K+1),P(J,K+1),
                    N(J,K),N(J+1,K),N(J+1,K+1),N(J,K+1));
            }
            const int K=Side>0?0:Trailing;
            const auto& A=Foils[J];
            const auto& B=Foils[J+1];
            H.Face(Side>0?Alloy:Charcoal,A.At(S,Chord[K],Height[K]),B.At(S,Chord[K],Height[K]),
                B.At(S,Chord[K],-Height[K]),A.At(S,Chord[K],-Height[K]),{Side,0,0});
        }
    }
    const auto& Tip=Foils[Last];
    for(int I=0;I<Trailing;++I)
        H.Face(I==2?(S<0?Amber:Ice):Alloy,Tip.At(S,Chord[I],Height[I]),Tip.At(S,Chord[I+1],Height[I+1]),
            Tip.At(S,Chord[I+1],-Height[I+1]),Tip.At(S,Chord[I],-Height[I]),{0,S,0});
}

void DrivePod(FBuilder& H,double S,bool Long,bool Swift)
{
    // The jet and turbine lip meet at the same radius, without overlapping
    // cylinders. Each return fold faces the camera looking into the drive.
    const double Y=S*381;
    const double Body=Swift?93.:108.;
    auto Shell=[&](EFinish M,double X,double X1,double R,double R1)
    {
        H.Ring(M,{X,Y,6},X1-X,R,R1,28,X1<X);
    };
    Shell(DriveBlue,-820,-822,0,44);
    Shell(Charcoal,-822,-833,44,54);
    Shell(DriveBlue,-833,-836,54,64);
    Shell(Alloy,-836,-837,64,72);
    Shell(Charcoal,-837,-803,72,85);
    Shell(Long?Brass:Alloy,-803,-788,85,90);
    Shell(Alloy,-788,-692,90,Body);
    Shell(Charcoal,-692,-665,Body,Body+2);
    Shell(Teal,-665,-574,Body+2,Body+2);
    Shell(Ivory,-574,-307,Body+2,Body);
    Shell(Ivory,-307,-215,Body,Body*.89);
    Shell(Alloy,-215,-164,Body*.89,Body*.69);
    Shell(Charcoal,-164,-106,Body*.69,Body*.34);
    Shell(Teal,-106,-89,Body*.34,0);

    // Tapered, canted tailplanes. The courier's short swept fins leave
    // the outer winglet visible. The liveaboard uses tall upright fins.
    const double Cant=Long?53.:Swift?124.:94.;
    const double Peak=Swift?177.:Long?260.:244.;
    auto V=[&](double T,double W,double Inset)
    {
        const double Front=FMath::Lerp(-251.,Swift?-618.:Long?-457.:-535.,T);
        const double Back=FMath::Lerp(-660.,Swift?-735.:-702.,T);
        return FVector(FMath::Lerp(Front,Back,W),Y+S*(T*Cant+Inset*(16.-11.*T)),FMath::Lerp(59.,Peak,T));
    };
    for(double Side:{-1.,1.})
    {
        H.Face(Ivory,V(0,0,Side),V(0,1,Side),V(.72,1,Side),V(.72,0,Side),{0,Side*S,0});
        H.Face(Teal,V(.72,0,Side),V(.72,1,Side),V(1,1,Side),V(1,0,Side),{0,Side*S,0});
        const double W=Side>0?0.:1.;
        H.Face(Side>0?Alloy:Charcoal,V(0,W,-1),V(0,W,1),V(1,W,1),V(1,W,-1),{Side,0,0});
    }
    H.Face(Alloy,V(1,0,-1),V(1,0,1),V(1,1,1),V(1,1,-1),{0,0,1});
    H.Beam(Ice,V(1,.15,0),V(1,.61,0),6,5);

    // Shoulder-mounted launchers end at the original laser origin.
    auto Barrel=[&](EFinish M,double X,double X1,double R,double R1)
    {
        H.Ring(M,{X,S*278,-41},X1-X,R,R1,14);
    };
    Barrel(Teal,45,157,0,34);
    Barrel(Ivory,157,394,34,30);
    Barrel(Charcoal,394,437,30,20);
    Barrel(Alloy,437,578,20,12);
    Barrel(Teal,578,593,12,11);
    Barrel(Ice,593,596,11,0);
}
}

void BuildSurveyHull(FBuilder& H,FBuilder& Feet,bool Long,bool Swift)
{
    for(double S:{-1.,1.})
    {
        Survey::PressureShell(H,Long,Swift,S);
        Survey::Wing(H,S,Long,Swift);
        Survey::DrivePod(H,S,Long,Swift);
        for(double X:{-1059.,-497.,436.})
        {
            if(!Long&&X<-1000)continue;
            Feet.Beam(Alloy,{X+42,S*180,-91},{X,S*229,-147},19,18);
            Feet.Skid(X,S*229,66,36.5);
        }
    }
}
}
