// Original articulated wildlife. One skinned surface per animal. Each sweep
// describes cross sections in centimetres, not a component or draw call.
#include "VoyagerWildlife.h"
#include "VoyagerFauna.h"
#include "VoyagerData.h"
#include "ProceduralMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"

namespace VoyagerPelt
{
    enum EJoint { Spine, Neck, Skull, Tail, Tip, LeftWing, RightWing, LeftEye, RightEye, Limbs, JointCount=Limbs+6*3 };
    struct FBinding
    {
        int32 A, B;
        float Mix;
        FBinding(int32 Joint):A(Joint),B(Joint),Mix(0){}
        FBinding(int32 From,int32 To,float Alpha):A(From),B(To),Mix(Alpha){}
    };
    struct FRing
    {
        FVector Center;
        double Width, Depth;
        FBinding Joint;
        FLinearColor Color;
    };
    struct FPoint
    {
        FVector3f P,N,T;
        FBinding Joint;
    };
    struct FLeg
    {
        FVector Hip,Knee,Ankle;
        double Bend;
        int32 Bone;
    };
    static FLinearColor Dye(uint32 RGB)
    {
        return FLinearColor::FromSRGBColor(FColor(uint8(RGB>>16),uint8(RGB>>8),uint8(RGB)));
    }
    static FLinearColor Mix(const FLinearColor& A,const FLinearColor& B,double T)
    {
        return A+(B-A)*float(FMath::Clamp(T,0.,1.));
    }
    static FTransform About(FVector Pivot,FRotator Rotation,FVector Shift=FVector::ZeroVector)
    {
        const FQuat Q=Rotation.Quaternion();
        return FTransform(Q,Pivot-Q.RotateVector(Pivot)+Shift);
    }
}

struct FVoyagerAnimalSkin
{
    using FPoint=VoyagerPelt::FPoint;
    using FBinding=VoyagerPelt::FBinding;
    using FRing=VoyagerPelt::FRing;
    using FLeg=VoyagerPelt::FLeg;
    TArray<FPoint> Rest;
    TArray<FLeg> Legs;
    TArray<FVector> V,N;
    TArray<FProcMeshTangent> Tangents;
    TArray<FVector2D> UV,Finish;
    TArray<FColor> Color;
    TArray<int32> Indices;
    // One near-only section, with a soft contact under each support.
    TArray<FVector> Contact;
    TArray<FColor> Opacity;
    TArray<FVector2D> Discs;
    TArray<int32> Quads;
    FVector Chest,Head,Rump,Switch;
    FLinearColor Back,Belly,Trim,Dark,Ivory;
    const VoyagerFauna::FAnatomy& A;
    int32 Type;
    double Pattern;
    bool Close;
    float Fibre;
    bool bNew=true;
    explicit FVoyagerAnimalSkin(const FVoyagerAnimalIdentity& Identity,bool bClose);
    void Trunk();
    void Face();
    void Feet();
    void Display();
    void Sweep(std::initializer_list<FRing> Rings,int32 Sides=10,float Grain=.7f,float Rough=.72f,
               FVector Across=FVector::RightVector,bool bPattern=false);
    void Oval(FVector P,FVector Size,int32 Joint,FLinearColor Dye,float Grain=.6f,float Rough=.67f);
    void Update(UProceduralMeshComponent* Mesh,double Time,double Phase,double Moving,double NeckAngle,double Fall,int32 Side);
};

FVoyagerAnimalSkin::FVoyagerAnimalSkin(const FVoyagerAnimalIdentity& Identity,bool bClose)
    :A(VoyagerFauna::Anatomy(Identity.Species)),Type(Identity.Species),Close(bClose)
{
    using namespace VoyagerPelt;
    const uint32 Planet=Voyager::Hash(Voyager::PlanetSeed(Identity.System,Identity.Planet));
    FRandomStream R(Identity.Seed);
    Pattern=R.FRandRange(0.f,6.28f);
    const double Heat=double(Planet%241)/1000.-.12;
    const FLinearColor Regional(1.+Heat,1.,1.-Heat);
    Back=Dye(A.Back)*Regional*R.FRandRange(.78f,1.14f);
    Belly=Dye(A.Belly)*Regional;
    Trim=Dye(A.Trim)*Regional*R.FRandRange(.88f,1.13f);
    Dark=Dye(0x261d1c);
    Ivory=Dye(0xe1c99d);
    Fibre=Type==1||Type==4||Type==8?-.8f:.88f;
    Chest={A.Length*.68,0.,A.Hip+20.};
    Head=Chest+FVector(A.Reach,0,A.NeckRise);
    Rump={-A.Length*.88,0.,A.Hip+21.};
    Switch=Rump+FVector(-A.Tail*.53,0.,Type==5?-16.:-A.Hip*.24);
    const int32 Budget=Close?4100:1100;
    Rest.Reserve(Budget);UV.Reserve(Budget);Finish.Reserve(Budget);Color.Reserve(Budget);
    Indices.Reserve(6*Budget);
    Trunk();Face();Feet();Display();
    V.SetNumUninitialized(Rest.Num());N.SetNumUninitialized(Rest.Num());Tangents.SetNum(Rest.Num());
}

void FVoyagerAnimalSkin::Sweep(std::initializer_list<FRing> Rings,int32 Sides,float Grain,float Rough,
                               FVector Across,bool bPattern)
{
    using namespace VoyagerPelt;
    if(!Close)Sides=FMath::Max(5,Sides/2);
    const FRing* Path=Rings.begin();
    const int32 Count=int32(Rings.size());
    double Along=0.;
    for(int32 I=0;I<Count;++I)
    {
        const auto& Ring=Path[I];
        const auto& Before=Path[FMath::Max(0,I-1)];
        const auto& After=Path[FMath::Min(Count-1,I+1)];
        const FVector Axis=(After.Center-Before.Center).GetSafeNormal(UE_SMALL_NUMBER,FVector::ForwardVector);
        const double Span=FMath::Max(1.,FVector::Distance(After.Center,Before.Center));
        Across=FVector::VectorPlaneProject(Across,Axis).GetSafeNormal();
        if(Across.IsNearlyZero())Across=FVector::CrossProduct(Axis,FMath::Abs(Axis.Z)<.9?FVector::UpVector:FVector::ForwardVector).GetSafeNormal();
        const FVector Height=Axis.Cross(Across);
        Along+=FVector::Distance(Ring.Center,Before.Center);
        const int32 Start=Rest.Num();
        for(int32 J=0;J<=Sides;++J)
        {
            const double Angle=(J/double(Sides)-.25)*UE_TWO_PI;
            const double C=FMath::Cos(Angle),S=FMath::Sin(Angle);
            const FVector P=Ring.Center+Across*(Ring.Width*C)+Height*(Ring.Depth*S);
            const double DW=(After.Width-Before.Width)/Span,DH=(After.Depth-Before.Depth)/Span;
            const FVector Normal=(Across*(C/Ring.Width)+Height*(S/Ring.Depth)-
                Axis*(C*C*DW/Ring.Width+S*S*DH/Ring.Depth)).GetSafeNormal();
            const FVector T=FVector::VectorPlaneProject(Axis,Normal).GetSafeNormal();
            FLinearColor Shade=Ring.Color;
            if(bPattern)
            {
                // The tail-to-shoulder stripe follows the hide as it bends.
                const double U=P.X/A.Length;
                const double Ripple=FMath::Sin(U*17.+Pattern+S*4.+1.7*FMath::Cos(8.*S));
                const double Saddle=FMath::SmoothStep(.48,.92,S);
                const double Flank=FMath::SmoothStep(-.48,.0,S)*(1.-Saddle);
                const double Band=FMath::SmoothStep(.29,.98,Ripple);
                const double Mask=Type==5?FMath::SmoothStep(.34,.68,FMath::Abs(Ripple*FMath::Sin(S*8.+Pattern+3.*U))):Band;
                Shade=Mix(Shade,Trim,Flank*Mask*(Type==2?.26:.86));
                Shade=Mix(Shade,Trim,.42*Saddle);
                Shade=Mix(Shade,Belly,1.-FMath::SmoothStep(-.79,-.21,S+.08*Ripple));
                if(Type==0||Type==7)Shade=Mix(Shade,Belly,FMath::SmoothStep(.83,1.,Ripple)*Flank*.69);
            }
            Rest.Add({FVector3f(P),FVector3f(Normal),FVector3f(T),Ring.Joint});
            UV.Emplace(Along/59.+Pattern,double(J)/Sides*(bPattern?5.:2.));
            Finish.Emplace(Grain,Rough);
            Color.Add(Shade.ToFColor(false));
            if(I&&J)
            {
                const int32 B=Start+J-1,K=B-Sides-1;
                Indices.Append({K,B,K+1,K+1,B,B+1});
            }
        }
        for(int32 J=1;J<Sides-1;++J)
        {
            if(I==0)Indices.Append({Start,Start+J,Start+J+1});
            if(I==Count-1)Indices.Append({Start,Start+J+1,Start+J});
        }
    }
}

void FVoyagerAnimalSkin::Oval(FVector P,FVector Size,int32 Joint,FLinearColor Dye,float Grain,float Rough)
{
    const FVector X=FVector::ForwardVector*Size.X;
    const double W=Size.Y,H=Size.Z;
    Sweep({{P-X,W*.06,H*.06,Joint,Dye},{P-X*.76,W*.65,H*.65,Joint,Dye},
           {P-X*.32,W*.95,H*.95,Joint,Dye},{P+X*.32,W*.95,H*.95,Joint,Dye},
           {P+X*.76,W*.65,H*.65,Joint,Dye},{P+X,W*.06,H*.06,Joint,Dye}},10,Grain,Rough);
}

void FVoyagerAnimalSkin::Trunk()
{
    using namespace VoyagerPelt;
    const double L=A.Length,W=A.Width,H=A.Depth,Z=A.Hip+16.;
    const bool Bird=A.Pairs==1,Heavy=Type==2||Type==8;
    auto R=[&](double X,double Lift,double RW,double RH)
    {
        return FRing{{X*L,0,Z+Lift*H},W*RW,H*RH,Spine,Back};
    };
    Sweep({R(-1.,.12,.14,.12),R(-.97,.08,.39,.42),R(-.90,.01,.63,.70),R(-.80,0,.81,.86),
           R(-.69,0,.92,.92),R(-.54,0,.96,.92),R(-.42,.0,.91,.86),R(-.3,.0,.86,.83),
           R(-.19,.01,.86,.84),R(-.08,.02,.9,.89),R(.03,.02,.95,.95),R(.13,.03,.99,.99),
           R(.24,.04,1.,1.),R(.35,.07,1.,1.04),R(.46,.10,1.,1.03),R(.57,.1,.98,1.),
           R(.68,.10,.91,.96),R(.78,.11,.82,.87),R(.87,.10,.66,.72),R(.95,.07,.42,.51),
           R(1.,.06,.13,.18)},24,Fibre,.76f,FVector::RightVector,true);
    const FVector D=Head-Chest;
    const double Base=W*(Bird?.72:.86),Top=W*(Heavy?.61:.46);
    Sweep({{Chest-D*.22,Base*.84,Base,Spine,Back},{Chest,Base,Base*1.26,{Spine,Neck,.45f},Back},
           {Chest+D*.31,Base*.89,Base*1.14,Neck,Mix(Back,Belly,.13)},
           {Chest+D*.58,Base*.71,Base*.85,Neck,Back},{Chest+D*.86,Top,Top*1.13,{Neck,Skull,.35f},Back},
           {Head,Top*.88,Top,Skull,Back}},16,Fibre);
    const FVector End=Rump+FVector(-A.Tail,0,Bird?-13.:Type==5?11.:-A.Hip*.47);
    const double T=Bird?23.:Type==8?27.:Type==5?14.:11.;
    Sweep({{Rump+FVector(13,0,0),T,T,Spine,Back},{Rump,T,T,Tail,Back},
           {FMath::Lerp(Rump,Switch,.58),T*.78,T*.79,Tail,Back},{Switch,T*.61,T*.59,{Tail,Tip,.45f},Back},
           {FMath::Lerp(Switch,End,.4),T*.5,T*.44,Tip,Trim},{FMath::Lerp(Switch,End,.78),T*.34,T*.31,Tip,Belly},
           {End,T*.11,T*.1,Tip,Trim}},12,Fibre);
    if(!Bird&&Type!=8)Oval(End+FVector(-3,0,-2),{12,6,7},Tip,Trim);
}

void FVoyagerAnimalSkin::Face()
{
    using namespace VoyagerPelt;
    const bool Beak=Type==3||Type==9,Cat=Type==5,Heavy=Type==2;
    const double W=A.Face*(Beak?.32:Cat?.59:Heavy?.52:Type==8?.52:.40),H=W*(Cat?.91:1.08);
    const double Snout=Cat?.67:Heavy?1.04:Type==9?1.26:1.;
    auto FaceRing=[&](double X,double Z,double Scale,double Height,FLinearColor Tint)
    {
        return FRing{Head+FVector(X*A.Face*Snout,0,(Z-(Type==3&&X>.92?.33:0))*H),W*Scale,H*Height,Skull,Tint};
    };
    Sweep({FaceRing(-.52,.04,.13,.13,Back),FaceRing(-.41,.05,.7,.75,Back),
           FaceRing(-.21,.02,.95,.96,Back),FaceRing(.02,.03,1.,1.,Back),
           FaceRing(.23,.01,.93,.89,Back),FaceRing(.37,-.10,.79,.71,Mix(Back,Belly,.16)),
           FaceRing(.48,-.24,.61,.57,Beak?Dark:Back),FaceRing(.65,-.36,Beak?.47:.62,Beak?.33:.46,Beak?Trim:Belly),
           FaceRing(.83,-.43,Beak?.28:.57,Beak?.21:.39,Beak?Ivory:Belly),
           FaceRing(.95,-.44,Beak?.12:.43,Beak?.14:.32,Dark),FaceRing(1.,-.48,Beak?.03:.11,.1,Dark)},20,Fibre);
    if(!Beak)Oval(Head+FVector(.56*A.Face*Snout,0,-.72*H),FVector(.37*A.Face*Snout,.48*W,.22*H),Skull,Mix(Belly,Dark,.32));
    const double Ear=Type==6?26.:Type==5?34.:Type==1?20.:41.;
    for(double S : {-1.,1.})
    {
        const FVector Eye=Head+FVector(.245*A.Face,W*.879*S,.23*H);
        const int32 Lid=S<0?LeftEye:RightEye;
        const double E=FMath::Clamp(W*.16,3.3,5.4);
        // The orbital stripe is set into the cheek. Two nested caps leave a
        // warm iris and a pin of reflected sky over the dark pupil.
        Oval(Eye,{E*2.6,E*.7,E*1.05},Skull,Mix(Back,Dark,.72),.3f);
        Oval(Eye+FVector(.22*E,.46*E*S,0),{E*1.14,E*.76,E},Lid,Dye(0x98512a),0,.28f);
        if(Close)
        {
            Oval(Eye+FVector(.48*E,1.*E*S,0),{E*.66,E*.44,E*.73},Lid,Dye(0x150f10),0,.12f);
            Oval(Eye+FVector(.74*E,1.36*E*S,.34*E),{.2*E,.13*E,.18*E},Lid,Dye(0xf0f1eb),0,.14f);
            if(!Beak)Oval(Head+FVector(.89*A.Face*Snout,S*W*.49,-H*.37),{3.3,2.2,2.35},Skull,Dark,0,.35f);
        }
        if(!Beak&&Type!=8)
        {
            const FVector P=Head+FVector(-.2*A.Face,S*.54*W,.51*H);
            const FVector D(-.47*Ear,S*Ear*(Cat?.48:.92),Ear*(Cat?.95:.52));
            Sweep({{P,7,8,Skull,Back},{P+D*.43,9.,12.,Skull,Back},{P+D*.74,5.,8.,Skull,Mix(Back,Trim,.65)},
                   {P+D,.9,1.,Skull,Trim}},10,.6f,.68f,FVector::ForwardVector);
        }
        if(Cat)
        {
            const FVector EarTip=Head+FVector(-11.-.47*Ear,S*(W*.54+Ear*.48),H*.51+Ear*.95);
            Sweep({{EarTip-FVector(0,0,8),4,5,Skull,Trim},{EarTip,2,3,Skull,Trim},
                   {EarTip+FVector(-7,S*4,15),.3,.3,Skull,Dark}},7);
            Oval(Head+FVector(.39*A.Face,S*.28*W,-H*.43),{12,12,11},Skull,Belly);
            for(int32 J=0;J<4;++J)
            {
                const FVector P=Head+FVector(-2.-5.*J,S*W*.73,1.-J);
                Sweep({{P,10,12,Skull,Back},{P+FVector(-5,6*S,-14),8,8,Skull,Mix(Belly,Back,J*.27)},
                       {P+FVector(-9,14*S,-26.-J),1,2,Skull,Trim}},8);
            }
        }
        if(Type==0||Type==7)
        {
            const FVector P=Head+FVector(-8,S*W*.54,H*.75);
            auto Q=[&](double X,double Y,double Z){return P+FVector(X,Y*S,Z)*(Type==0?.82:1.);};
            Sweep({{P,7,7,Skull,Dark},{Q(-7,10,26),5,6,Skull,Trim},{Q(-30,15,48),4.5,5.,Skull,Trim},
                   {Q(-45,21,73),2.8,3.,Skull,Ivory},{Q(-41,18,92),.4,.4,Skull,Ivory}},10);
            for(int32 K=0;K<(Type==7?3:1);++K)
            {
                const FVector B=K==0?Q(-7,10,26):K==1?Q(-30,15,48):Q(-44,21,72);
                Sweep({{B,3.5,3.6,Skull,Trim},{B+FVector(11,S*6,13),2.,2.,Skull,Ivory},
                       {B+FVector(19-2*K,S*7,29),.35,.35,Skull,Ivory}},7);
            }
        }
        if(Heavy)
        {
            const FVector P=Head+FVector(42,S*W*.48,-.56*H);
            Sweep({{P,11,11,Skull,Dye(0x937656)},{P+FVector(17,14*S,-15),10,10,Skull,Ivory},
                   {P+FVector(37,20*S,-24),8,8,Skull,Ivory},{P+FVector(58,22*S,-20),5,5,Skull,Ivory},
                   {P+FVector(78,20*S,-3),.7,.7,Skull,Ivory}},12,.32f,.43f);
        }
        if(Type==6)
        {
            const FVector P=Head+FVector(-5,S*W*.65,.62*H);
            auto Q=[&](double X,double Y,double Z){return P+FVector(X,Y*S,Z);};
            Sweep({{P,12,12,Skull,Dark},{Q(-9,10,18),12,13,Skull,Trim},{Q(-27,17,23),11,12,Skull,Trim},
                   {Q(-44,22,13),10,10,Skull,Mix(Trim,Ivory,.25)},{Q(-52,25,-9),9,9,Skull,Trim},
                   {Q(-44,29,-31),8,8,Skull,Mix(Trim,Ivory,.4)},{Q(-22,30,-34),6,6,Skull,Ivory},
                   {Q(-9,32,-20),3,4,Skull,Ivory},{Q(-9,32,-10),.4,.4,Skull,Ivory}},12,-.72f);
        }
        if(Type==4||Type==9)
        {
            const FVector P=Head+FVector(-8,S*12,14);
            const FVector D(-24,19*S,48);
            Sweep({{P,4,4,Skull,Back},{P+D*.54,3,6,Skull,Trim},{P+D,1.5,2,Skull,Trim}},8);
            Oval(P+D,{7,5,9},Skull,Mix(Trim,Belly,.3),-.43f,.31f);
        }
    }
}

void FVoyagerAnimalSkin::Feet()
{
    using namespace VoyagerPelt;
    for(int32 Pair=0;Pair<A.Pairs;++Pair)for(double Side:{-1.,1.})
    {
        const bool Fore=A.Pairs>1&&Pair==A.Pairs-1;
        const bool Bird=A.Pairs==1,Stocky=Type==2||Type==8;
        const double X=A.Length*(Bird?-.09:Pair==0?-.63:Fore?.62:0.);
        const double W=A.Width*(Stocky?.69:.75);
        const double H=A.Hip;
        const double Radius=(Stocky?.38:Bird?.46:.40)*A.Width;
        const double Bend=Fore?-1.:1.;
        const FVector Hip(X,W*Side,H);
        const FVector Knee=Hip+FVector(Bend*H*(Bird?.21:.125),Side*3,-H*.44);
        const FVector Ankle=Hip+FVector(Bend*H*(Bird?-.12:-.065),Side*5,11.-H);
        const int32 Bone=Limbs+Legs.Num()*3;
        Legs.Add({Hip,Knee,Ankle,Bend,Bone});
        const double R=Radius;
        const FLinearColor Lower=Mix(Back,Trim,.43);
        Sweep({{Hip+FVector(-5,0,31),R*.65,R*.78,Spine,Back},
               {Hip+FVector(0,0,17),R,R*1.54,{Spine,Bone,.55f},Back},
               {Hip,R*1.07,R*1.72,Bone,Back},{FMath::Lerp(Hip,Knee,.44),R*.91,R*1.25,Bone,Back},
               {FMath::Lerp(Hip,Knee,.8),R*.65,R*.75,Bone,Lower},
               {Knee,R*.58,R*.71,{Bone,Bone+1,.5f},Lower},
               {FMath::Lerp(Knee,Ankle,.22),R*.53,R*.63,Bone+1,Lower},
               {FMath::Lerp(Knee,Ankle,.66),R*.41,R*.43,Bone+1,Mix(Lower,Belly,.53)},
               {FMath::Lerp(Knee,Ankle,.88),R*.38,R*.39,Bone+1,Lower},
               {Ankle,R*.45,R*.50,{Bone+1,Bone+2,.6f},Dark},
               {Ankle-FVector(0,0,7),R*.33,R*.42,Bone+2,Dark}},12,Fibre);
        const double Foot=Bird?1.2:Type==5?1.35:Stocky?.95:.84;
        const FVector Heel=Ankle+FVector(.27*R,0,-4);
        Oval(Heel,{R*Foot,R*(Type==5?1.:.72),7},Bone+2,Type==5?Trim:Dark,.3f,.52f);
        if(Close)for(double Toe:{-1.,1.})
        {
            const FVector From=Heel+FVector(0,Toe*R*.22,-1);
            Sweep({{From,R*.28,4,Bone+2,Dark},{From+FVector(R,Toe*R*.16,-.6),R*.27,5,Bone+2,Dark},
                   {From+FVector(R*(Bird?2.:1.35),Toe*R*.28,-2.),Bird?.45:3.,Bird?.45:3.,Bone+2,Trim}},7,.1f);
        }
    }
}

void FVoyagerAnimalSkin::Display()
{
    using namespace VoyagerPelt;
    if(Type==1||Type==3||Type==9)
    {
        // A fluted sail on the dune runner, swept pinions on the striders.
        if(Type==1)for(int32 I=0;I<8;++I)
        {
            const double U=I/7.;
            const FVector P((U-.5)*123,0,A.Hip+A.Depth*.78+12);
            const FVector D(-21,0,36+42*FMath::Sin(UE_PI*U));
            Sweep({{P,7,17,Spine,Back},{P+D*.48,5,17,Spine,Trim},{P+D*.85,2,12,Spine,Mix(Belly,Trim,.33)},
                   {P+D,.5,4,Spine,Trim}},8,-.54f);
        }
        else
        {
            for(double S:{-1.,1.})
            {
                const int32 Joint=S<0?LeftWing:RightWing;
                const FVector Base(34,S*A.Width*.66,A.Hip+30.);
                for(int32 I=0;I<8;++I)
                {
                    const FVector P=Base+FVector(-10.*I,S*3,0);
                    const FVector D(-68.-6*I,S*(95.-6*I),-8.);
                    Sweep({{P,11,7,Joint,Back},{P+D*.36,18,6,Joint,Back},{P+D*.71,13,4,Joint,Trim},
                           {P+D*.86,10,3,Joint,Belly},{P+D,1,.5,Joint,Trim}},8,.94f,.6f,FVector::ForwardVector);
                }
            }
            const FVector P=Head+FVector(-8,0,11);
            Sweep({{P,6,18,Skull,Back},{P+FVector(-13,0,23),5,24,Skull,Trim},
                   {P+FVector(-41,0,45),1.4,7,Skull,Belly}},10);
        }
    }
    if(Type==8||Type==4)
    {
        const double W=A.Width;
        for(int32 I=0;I<6;++I)
        {
            const double T=(I-2.5)/3.;
            const FVector P(T*A.Length,0,A.Hip+20.+A.Depth*(.67-.22*T*T+.16*T));
            const double Scale=1.-T*T*.45;
            Oval(P,{37,W*Scale,31*Scale},Spine,Mix(Back,Trim,I%2?.17:.36),-.96f,.48f);
            for(double S:{-1.,1.})
            {
                const FVector Root=P+FVector(0,W*S*.47,12.);
                const FVector D(-21,W*S*.26,Type==8?27.:14.);
                Sweep({{Root,11,15,Spine,Back},{Root+D*.66,7,10,Spine,Trim},
                       {Root+D,.8,1.,Spine,Type==8?Ivory:Trim}},8,-.76f);
                if(Type==4)Oval(Root+D,{9,8,11},Spine,Trim,-.3f,.25f);
            }
        }
    }
    if(Type==0||Type==2||Type==7)
    {
        // Neck ruff / shoulder mantle. Tuskbeasts have a long layered skirt.
        const bool Shag=Type==2;
        for(double S:{-1.,1.})for(int32 I=0;I<(Shag?13:6);++I)
        {
            const double U=I/(Shag?12.:5.);
            const FVector P((.74-U*(Shag?1.31:.55))*A.Length,S*A.Width*(Shag?.82:.15),A.Hip+21.+A.Depth*(Shag?.2:.89));
            const FVector D(-22.,S*(Shag?2.:5.),Shag?-91.+22.*U:23.-14.*U);
            Sweep({{P,11,19,Spine,Back},{P+D*.38,11,17,Spine,Mix(Back,Trim,.34)},
                   {P+D*.76,7,11,Spine,Trim},{P+D,.5,.6,Spine,Trim}},7,.95f);
        }
    }
}

void FVoyagerAnimalSkin::Update(UProceduralMeshComponent* Mesh,double Time,double Phase,double Moving,
                                double NeckAngle,double Fall,int32 Side)
{
    using namespace VoyagerPelt;
    const auto Ease=[Fall](double Start,double End){return FMath::SmoothStep(Start,End,Fall);};
    const double Impact=FMath::Sin(UE_PI*Ease(0.,.28));
    const double Fold=Ease(.06,.61), Roll=Ease(.26,.8), Stop=Ease(.75,1.);
    const double Rebound=FMath::Sin(UE_PI*Stop);
    const double Active=1.-Ease(0.,.38);
    const double Breath=FMath::Sin(Time*2.2+Pattern);
    const double Heave=FMath::Cos(2.*Phase)*Moving;
    const double Bob=Active*(1.2*Breath-3.*Heave);
    const double Drop=FMath::Lerp(.48*A.Hip,A.Hip+20.-A.Width,Roll)*Fold;
    const double Tilt=(A.Pairs==1?87.:91.)*Roll+5.*Rebound;
    const FVector Rib(0,0,A.Hip+20.);
    FTransform Bones[JointCount];
    Bones[Spine]=About(Rib,FRotator(Active*Heave-7.*Impact-6.*Fold+5.*Roll,0.,Side*Tilt),
                       {-6.*Impact,Side*(.47*A.Width*Roll+2.*Rebound),Bob-Drop+3.*Rebound});
    Bones[Neck]=About(Chest,FRotator(Active*(NeckAngle+Breath*1.6+Heave*3.)+13.*Impact-24.*Fold,
                        Side*(9.*Roll+4.*Rebound)+Active*6.*FMath::Sin(Time*.85+Pattern),0.))*Bones[Spine];
    Bones[Skull]=About(Head,FRotator(-.38*Active*NeckAngle-13.*Fold+4.*Rebound,0.,Side*13.*Roll))*Bones[Neck];
    const double Sway=Active*(FMath::Sin(Time*2.+Pattern)*9.+Moving*12.*FMath::Sin(Phase));
    Bones[Tail]=About(Rump,FRotator(Active*(Moving*19.+Breath*3.)-12.*Fold,Sway+Side*13.*Roll,0.))*Bones[Spine];
    Bones[Tip]=About(Switch,FRotator(Active*Breath*10.-6.*Roll,Sway*1.4+Side*7.*Stop,0.))*Bones[Tail];
    for(double S:{-1.,1.})
    {
        // Withdraw the iris behind the dark lid at impact.
        const double Blink=1.-FMath::SmoothStep(.0,.11,FMath::Abs(FMath::Fmod(Time+Pattern,4.7)-2.));
        Bones[S<0?LeftEye:RightEye]=FTransform(FVector(0,-9.*S*FMath::Max(Blink*Active,Ease(.04,.21)),0))*Bones[Skull];
        const double Flap=Moving*Active*(39.+29.*FMath::Sin(Phase*2.));
        Bones[S<0?LeftWing:RightWing]=About({34.,S*A.Width*.66,A.Hip+30.},
            FRotator(0.,S*(34.-Flap*.38),S*(56.-Flap+15.*Fold)))*Bones[Spine];
    }

    // Two-segment leg solve in the sagittal plane. Each foot sweeps back on
    // the planted beat and clears the ground on its return. Keep the joints
    // connected as the knees fold, including the middle pair of hexapods.
    for(int32 I=0;I<Legs.Num();++I)
    {
        const FLeg& L=Legs[I];
        const double Beat=Phase+UE_PI*(I%2+I/2);
        const double Lift=FMath::Max(0.,FMath::Sin(Beat));
        // Return the foot with a smooth arc. The stance half travels a
        // half stride at body speed, independent of walking speed.
        const double Gait=FMath::Min(1.,Moving*4.)*Active;
        const double Cycle=FMath::Frac(Beat/UE_TWO_PI);
        const double Travel=Cycle<.5?FMath::SmoothStep(0.,.5,Cycle)-.5:1.5-2.*Cycle;
        const double FarLeg=L.Hip.Y*Side>0?1.:0.;
        const double Tuck=Ease(.04+FarLeg*.07,.64);
        const double Reach=(FarLeg*.33-.10)*Roll+.03*Stop;
        const FVector Target=L.Ankle+FVector(.5*VoyagerFauna::Stride(Type)*Gait*Travel-L.Bend*(.27*Tuck+Reach)*A.Hip,0.,
            .23*A.Hip*Gait*Lift+(.54*Tuck-Reach)*A.Hip-Bob);
        const double Upper=(L.Knee-L.Hip).Size(), Lower=(L.Ankle-L.Knee).Size();
        const FVector Axis=(Target-L.Hip).GetSafeNormal();
        const double Span=FMath::Clamp((Target-L.Hip).Size(),FMath::Abs(Upper-Lower)+.1,Upper+Lower-.1);
        const double Along=(Upper*Upper-Lower*Lower+Span*Span)/(2.*Span);
        const FVector Bend=FVector::CrossProduct(Axis,FVector::RightVector).GetSafeNormal()*L.Bend;
        const FVector Knee=L.Hip+Axis*Along+Bend*FMath::Sqrt(FMath::Max(0.,Upper*Upper-Along*Along));
        const FVector Foot=L.Hip+Axis*Span;
        const FQuat UpperQ=FQuat::FindBetweenNormals((L.Knee-L.Hip).GetSafeNormal(),(Knee-L.Hip).GetSafeNormal());
        const FQuat LowerQ=FQuat::FindBetweenNormals((L.Ankle-L.Knee).GetSafeNormal(),(Foot-Knee).GetSafeNormal());
        Bones[L.Bone]=FTransform(UpperQ,L.Hip-UpperQ.RotateVector(L.Hip))*Bones[Spine];
        Bones[L.Bone+1]=FTransform(LowerQ,Knee-LowerQ.RotateVector(L.Knee))*Bones[Spine];
        Bones[L.Bone+2]=About(L.Ankle,FRotator(-Gait*Lift*26.-Tuck*(39.+FarLeg*17.),0.,0.),Foot-L.Ankle)*Bones[Spine];
    }

    FTransform3f Skinning[JointCount];
    for(int32 I=0;I<Limbs+Legs.Num()*3;++I)Skinning[I]=FTransform3f(Bones[I]);
    double Lowest=UE_BIG_NUMBER;
    for(int32 I=0;I<Rest.Num();++I)
    {
        const FPoint& R=Rest[I];
        const FTransform3f& From=Skinning[R.Joint.A];
        FVector3f P=From.TransformPosition(R.P);
        FVector3f Normal=From.TransformVectorNoScale(R.N);
        FVector3f Tangent=From.TransformVectorNoScale(R.T);
        if(R.Joint.Mix>0)
        {
            const FTransform3f& To=Skinning[R.Joint.B];
            P=FMath::Lerp(P,To.TransformPosition(R.P),R.Joint.Mix);
            Normal=FMath::Lerp(Normal,To.TransformVectorNoScale(R.N),R.Joint.Mix).GetSafeNormal();
            Tangent=FMath::Lerp(Tangent,To.TransformVectorNoScale(R.T),R.Joint.Mix).GetSafeNormal();
        }
        V[I]=FVector(P);
        N[I]=FVector(Normal);
        Tangents[I]=FProcMeshTangent(FVector(Tangent),false);
        Lowest=FMath::Min(Lowest,V[I].Z);
    }
    // Avoid balancing the carcass on a single horn, ear or wingtip.
    const double Floor=FMath::Lerp(Lowest,FMath::Max(Lowest,-3.),Roll);
    for(FVector& P:V)P.Z=FMath::Max(0.,P.Z-Floor);
    if(Close && Mesh->GetMaterial(1))
    {
        Contact.Reset();
        Opacity.Reset();
        const auto Shade=[this](const FVector& P,double X,double Y,double Alpha)
        {
            const int32 Id=Contact.Num();
            Contact.Append({{P.X-X,P.Y-Y,2.},{P.X+X,P.Y-Y,2.},{P.X+X,P.Y+Y,2.},{P.X-X,P.Y+Y,2.}});
            const FColor Mask(uint8(255.*FMath::Clamp(Alpha,0.,1.)),0,0);
            Opacity.Append({Mask,Mask,Mask,Mask});
            if(bNew)
            {
                Quads.Append({Id,Id+2,Id+1,Id,Id+3,Id+2});
                Discs.Append({{0.,0.},{1.,0.},{1.,1.},{0.,1.}});
            }
        };
        Shade(Bones[Spine].TransformPosition(Rib),1.55*A.Length,1.85*A.Width,.26+.42*Fold);
        Shade(Bones[Skull].TransformPosition(Head),A.Face,A.Face*.84,.36*Roll);
        for(const FLeg& L:Legs)
        {
            const FVector P=Bones[L.Bone+2].TransformPosition(L.Ankle);
            const double ContactStrength=1.-FMath::SmoothStep(11.,29.,P.Z-Floor);
            Shade(P,.78*A.Width,.58*A.Width,.56*ContactStrength);
        }
        if(bNew)Mesh->CreateMeshSection(1,Contact,Quads,{},Discs,Opacity,{},false);
        else Mesh->UpdateMeshSection(1,Contact,{},Discs,Opacity,{});
    }
    else if(bNew&&Mesh->GetNumSections()>1)Mesh->ClearMeshSection(1);
    if(bNew)
    {
        Mesh->CreateMeshSection(0,V,Indices,N,UV,Finish,{}, {},Color,Tangents,false);
        bNew=false;
    }
    else Mesh->UpdateMeshSection(0,V,N,UV,Finish,{}, {},Color,Tangents);
}

void AVoyagerAnimal::BuildVisuals()
{
    if(GetNetMode()==NM_DedicatedServer)return;
    if(!Coat)
    {
        Coat=NewObject<UProceduralMeshComponent>(this);
        Coat->SetupAttachment(VisualRoot);
        Coat->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Coat->SetGenerateOverlapEvents(false);
        Coat->SetCanEverAffectNavigation(false);
        Coat->SetCastShadow(true);
        Coat->SetCullDistance(65000.f);
        Coat->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_FieldCoat.M_FieldCoat")));
        Coat->SetMaterial(1,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_FieldContact.M_FieldContact")));
        Coat->RegisterComponent();
    }
    Skin.Reset();
    VisualRoot->SetWorldLocationAndRotation(GetActorLocation(),GetActorRotation());
    VisualRoot->SetWorldScale3D(FVector(Identity.Scale));
    bVisualsBuilt=true;
    bDeathSettled=false;
    SkinTimer=0;
    Animate(.016f);
}

void AVoyagerAnimal::Animate(float D)
{
    if(!bVisualsBuilt)return;
    SkinTimer-=D;
    if(bDeathSettled)
    {
        if(Skin->Close||SkinTimer>0.f)return;
        SkinTimer=.25f;
        const auto* Viewer=GetWorld()->GetFirstPlayerController();
        if(!Viewer||!Viewer->PlayerCameraManager||
           FVector::DistSquared(Viewer->PlayerCameraManager->GetCameraLocation(),Pose.Location)>FMath::Square(3200.))return;
        Skin=MakeShared<FVoyagerAnimalSkin>(Identity,true);
        Skin->Update(Coat,DeathTime,0.,0.,0.,1.,FallSide);
        return;
    }
    const double Time=SynchronizedTime();
    const auto& Form=VoyagerFauna::Anatomy(Identity.Species);
    const double Fall=IsDead()&&DeathTime>0.?FMath::Clamp((Time-DeathTime)/Form.Duration,0.,1.):0.;
    const double Lead=FMath::Clamp(Time-Pose.ServerTime,0.,.15);
    const FVector Target=Pose.Location+Pose.Velocity*Lead;
    const double Alpha=IsDead()?1.:1.-FMath::Exp(-D*22.);
    VisualRoot->SetWorldLocationAndRotation(FMath::Lerp(VisualRoot->GetComponentLocation(),Target,Alpha),
        FQuat::Slerp(VisualRoot->GetComponentQuat(),Pose.Rotation.Quaternion(),Alpha));
    const double Speed=IsDead()?Pose.ImpactSpeed:Pose.Velocity.Size();
    const double Moving=FMath::Clamp(Speed/230.,0.,1.);
    if(SkinTimer>0.f&&Fall<1.&&(IsAlive()||Fall>.06))return;
    const auto* PC=GetWorld()->GetFirstPlayerController();
    const double Distance=PC&&PC->PlayerCameraManager?
        FVector::Dist(PC->PlayerCameraManager->GetCameraLocation(),Target):0.;
    const bool Close=Distance<(Skin&&Skin->Close?3900.:3200.);
    if(!Skin||(IsAlive()&&Skin->Close!=Close))
        Skin=MakeShared<FVoyagerAnimalSkin>(Identity,Close);
    const float Period=Close?1.f/45.f:Distance<8500.?1.f/14.f:1.f/5.f;
    SkinTimer=FMath::Max(SkinTimer,-Period*.9f)+Period;
    const double Stride=VoyagerFauna::Stride(Identity.Species)*Identity.Scale;
    const double Phase=Skin->Pattern+(Pose.GaitDistance+Lead*Pose.Velocity.Size())*UE_TWO_PI/Stride;
    Skin->Update(Coat,Time,Phase,Moving,AnimatedNeck,Fall,FallSide);
    bDeathSettled=Fall>=1.;
}
