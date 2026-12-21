#include "VoyagerCockpit.h"
#include "VoyagerAirframe.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"

namespace VoyagerDeck::Helm
{
// One drawing for each model. Offsets are from the pilot's eye along
// the keel, across the cockpit, then absolute instrument height.
// Keep the brow below the flight path. The displays fit in the lower
// third of the forward view and the full-height keys are reached with Alt.
struct FMount
{
    double Forward,Side,Z,Width,Height,Yaw,Pitch;
};
constexpr FMount Mounts[][Displays]={
    // Kestrel. Two canted pods either side of a raised survey table.
    {{98,-50,16,33,17.5,24,25},{110,0,15,52,19,0,22},{98,50,16,33,17.5,-24,25}},
    // Odyssey. Broad low bridge under a continuous bronze brow.
    {{108,-54,14,38,20,13,21},{113,0,14,58,20,0,21},{108,54,14,38,20,-13,21}},
    // Swift. High driver's binnacle and a stepped starboard route tablet.
    {{96,-46,15,31,16.5,25,28},{104,-3,17,40,17,2,20},{101,44,14,37,17,-18,28}},
    // Peregrine. Recessed targeting bay between two swept cheek panels.
    {{97,-46,15,32,18,30,24},{107,0,14,47,17,0,20},{97,46,15,32,18,-30,24}}
};
static_assert(UE_ARRAY_COUNT(Mounts)==AVoyagerShip::ModelCount);
FPlate Instrument(uint8 Model,int32 Index)
{
    const auto& M=Mounts[Model<AVoyagerShip::ModelCount?Model:0][Index];
    const FQuat R=FRotator(-M.Pitch,-M.Yaw,0).Quaternion();
    constexpr int32 Starts[]={6,448,1098},Ends[]={438,1088,1530};
    return {{Eye().X+M.Forward,M.Side,M.Z},R.GetAxisY(),R.GetAxisZ(),M.Width,M.Height,
            {Starts[Index],6,Ends[Index],246}};
}

FPlate Switch(uint8 Model,int32 Index)
{
    // Order on the bridge from port to starboard. Indices 0..2 retain
    // target, cruise and exterior on the existing input path.
    constexpr int32 Slot[]={1,2,3,0,4,5};
    const int32 Col=Slot[Index];
    FPlate P=Instrument(Model,Col/2);
    const double Side=(Col%2==0?-.25:.25)*P.W;
    P.Centre=P.At(Side,-P.H*.5-8.,1.8);
    P.W=P.W*.5-2.8;
    P.H=9.4;
    const int32 Mid=(P.Pixels.Min.X+P.Pixels.Max.X)/2;
    P.Pixels={Col%2?Mid+4:P.Pixels.Min.X,260,Col%2?P.Pixels.Max.X:Mid-4,374};
    return P;
}

bool FPlate::Contains(FVector Origin,FVector Direction)const
{
    const FVector Normal=Front();
    const double Denom=Direction.Dot(Normal);
    if(Denom>-.01)return false;
    const double Depth=(Centre-Origin).Dot(Normal)/Denom;
    const FVector Local=Origin+Depth*Direction-Centre;
    return Depth>0&&FMath::Abs(Local.Dot(Right))<=W*.5+.65&&FMath::Abs(Local.Dot(Up))<=H*.5+.65;
}

// One unlit section for the entire panel, attached below the occupant-only
// instrument root. Its material owns the render target while this ship lives.
void MakeDisplay(FDeck& Deck,AVoyagerShip* Owner)
{
    auto* Parent=Deck.Instruments.Get();
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Ships/Cabin/M_CockpitDisplay.M_CockpitDisplay"));
    if(!Parent||!Base)return;
    auto* Target=UKismetRenderingLibrary::CreateRenderTarget2D(Owner,Width,Height,
        ETextureRenderTargetFormat::RTF_RGBA8,FLinearColor::Black,false);
    if(!Target)return;
    auto* Mat=UMaterialInstanceDynamic::Create(Base,Owner);
    Mat->SetTextureParameterValue(TEXT("PanelTex"),Target);
    auto* Glass=NewObject<UProceduralMeshComponent>(Owner);
    Glass->SetupAttachment(Parent);
    Glass->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Glass->SetCanEverAffectNavigation(false);
    Glass->SetCastShadow(false);
    Glass->SetGenerateOverlapEvents(false);
    Geometry::FBatch Q;
    for(int32 I=0;I<Displays+Keys;++I)
    {
        const auto P=I<Displays?Instrument(Deck.Model,I):Switch(Deck.Model,I-Displays);
        const int32 First=Q.V.Num();
        for(int32 J=0;J<4;++J)
        {
            const bool Right=J==1||J==2,Bottom=J>1;
            Q.V.Add(P.At((Right?.5:-.5)*P.W,(Bottom?-.5:.5)*P.H));
            Q.UV.Add({double(Right?P.Pixels.Max.X:P.Pixels.Min.X)/Width,
                      double(Bottom?P.Pixels.Max.Y:P.Pixels.Min.Y)/Height});
            Q.N.Add(P.Front());
            Q.T.Add(FProcMeshTangent(P.Right,false));
        }
        Q.Tri.Append({First,First+2,First+1,First,First+3,First+2});
    }
    Glass->CreateMeshSection_LinearColor(0,Q.V,Q.Tri,Q.N,Q.UV,TArray<FLinearColor>(),Q.T,false);
    Glass->SetMaterial(0,Mat);
    Glass->RegisterComponent();
    Deck.Screen=Glass;
    Deck.Display=Target;
    Deck.DisplayMaterial=Mat;
}
}

namespace VoyagerDeck
{
FVector FDeck::KeyCentre(int32 I)const
{
    return I>=0&&I<Helm::Keys?Helm::Switch(Model,I).Centre:Eye();
}
int32 FDeck::Button()const
{
    if(!bFreeLook||Mode!=EMode::Cockpit)return INDEX_NONE;
    const FVector Ray=Look.Vector();
    if(Ray.X<.25)return INDEX_NONE;
    for(int32 I=0;I<Helm::Keys;++I)
        if(Helm::Switch(Model,I).Contains(Eye(),Ray))return I;
    return INDEX_NONE;
}
}

namespace VoyagerDeck::Geometry
{
namespace Dashboard
{
using Helm::FPlate;
void Rim(FBuilder& C,const FPlate& P,EFinish Finish,double Margin,double Cut,double Rise,double Depth)
{
    // Octagonal reveal with an angled shoulder and a single rear cap.
    auto Point=[&](int32 I,double Side,double Level)
    {
        const double W=P.W*.5+Side,H=P.H*.5+Side;
        const double R=FMath::Min(Cut,.75*Side);
        const FVector2D V[]={{-W+R,H},{W-R,H},{W,H-R},{W,R-H},{W-R,-H},{R-W,-H},{-W,R-H},{-W,H-R}};
        return P.At(V[I%8].X,V[I%8].Y,Level);
    };
    for(int I=0;I<8;++I)
    {
        const FVector A=Point(I,Margin,Rise-.6),B=Point(I+1,Margin,Rise-.6);
        const FVector Outside=(A+B)*.5-P.At(0,0,Rise-.6);
        C.Face(Charcoal,A,B,Point(I+1,Margin,-Depth),Point(I,Margin,-Depth),Outside);
        C.Face(Finish,A,B,Point(I+1,Margin*.64,Rise),Point(I,Margin*.64,Rise),P.Front());
        C.Face(Finish,Point(I,Margin*.64,Rise),Point(I+1,Margin*.64,Rise),
            Point(I+1,.01,-.06),Point(I,.01,-.06),P.Front());
        C.Face(Charcoal,Point(I,Margin,-Depth),Point(I+1,Margin,-Depth),P.At(0,0,-Depth),
            P.At(0,0,-Depth),-P.Front());
    }
}
void Rail(FBuilder& C,EFinish M,const FPlate& P,double X0,double Y0,double X1,double Y1,double D,double W)
{
    C.Beam(M,P.At(X0,Y0,D),P.At(X1,Y1,D),W,W);
}

void Grip(FBuilder& C,EFinish M,FVector A,FVector B,double R)
{
    const FVector Axis=(B-A).GetSafeNormal();
    FVector U,V;
    Axis.FindBestAxisVectors(U,V);
    auto N=[&](int32 I){return U*FMath::Cos(I*UE_PI/5.)+V*FMath::Sin(I*UE_PI/5.);};
    for(int32 I=0;I<10;++I)
    {
        const FVector P=N(I),Q=N(I+1);
        C.SmoothFace(M,A+P*R,A+Q*R,B+Q*R,B+P*R,P,Q,Q,P);
        C.Face(M,A,A+P*R,A+Q*R,A,-Axis);
        C.Face(M,B,B+P*R,B+Q*R,B,Axis);
    }
}

// Fold each housing back under the glass into a tapered air plenum.
// Depth always stays behind the switch faces, including on the raked pods.
void Console(FBuilder& C,const FPlate& P,uint8 Model,int32 Index)
{
    const bool Long=Model==1,Swift=Model==2,Fighter=Model==3;
    const double W=P.W*.5,H=P.H*.5;
    const double Toe=Long?.98:Swift?.63:Fighter?.69:.83;
    const EFinish Shell=Long?Seat:Fighter?Charcoal:Swift?Alloy:Ivory;
    const EFinish Edge=Long?Brass:Teal;
    const double Top=H+3.3,Bottom=-H-14;
    struct FCross {double Half,Level,Z; EFinish Surface;};
    const FCross Profile[]={
        {W,Top,-2,Charcoal},{W+1,Top-2,-.9,Charcoal},
        {W+2,Bottom,-.9,Shell},{W+1,Bottom-2,2,Edge},
        {W,Bottom-3,2,Shell},{W*Toe,Bottom-11,-1,Charcoal},
        {W*Toe-2,Bottom-16,-8,Shell},{W*.76,Bottom-13,-25,Charcoal},
        {W+1,Top-6,-23,Shell},{W+1,Top-1,-14,Shell}
    };
    auto At=[&](int32 J,double S)
    {
        const auto& L=Profile[J%UE_ARRAY_COUNT(Profile)];
        return P.At(S*L.Half,L.Level,L.Z);
    };
    const FVector Core=P.At(0,-8,-11);
    for(int32 J=0;J<int32(UE_ARRAY_COUNT(Profile));++J)
    {
        const FVector A=At(J,-1),B=At(J,1),D=At(J+1,-1),E=At(J+1,1);
        C.Face(Profile[J].Surface,A,B,E,D,(A+B+D+E)*.25-Core);
        for(double S:{-1.,1.})
        {
            const FVector Hub=Core+P.Right*(S*W);
            C.Face(Shell,At(J,S),At(J+1,S),Hub,Hub,S*P.Right);
        }
    }
    // Flush grille slats on the sloping lower face.
    for(int32 J=-1;J<=1;++J)
    {
        const double V=.52+.17*J;
        const FVector A=FMath::Lerp(At(4,-.49),At(5,-.49),V);
        const FVector B=FMath::Lerp(At(4,.49),At(5,.49),V);
        const FVector T=(At(5,0)-At(4,0))*.045;
        const FVector Off=P.Front()*.12;
        C.Face(Charcoal,A-T+Off,B-T+Off,B+T+Off,A+T+Off,P.Front());
    }
    for(double S:{-1.,1.})
    {
        // Captive fasteners on the two shoulders.
        for(double Z:{H-1.,-H+1.})
        {
            const FVector Pin=P.At(S*(W+1.5),Z,1.23);
            Grip(C,Long?Brass:Alloy,Pin-P.Front()*.26,Pin,.52);
            C.Beam(Charcoal,Pin-P.Up*.32,Pin+P.Up*.32,.16,.16);
        }
    }
    if(Long||Fighter)
    {
        const double R=Long?2.45:Index==1?2.85:1.55;
        Grip(C,Seat,P.At(-W-2,Top,2),P.At(W+2,Top,2),R);
        Rail(C,Long?Brass:Alloy,P,-W,Top-.55,W,Top-.55,2+R,.35);
    }
    if(Index==1||Long)return;
    const double Side=Index==0?-1.:1.;
    if(Swift)
    {
        // Deep blue wedge that follows the angle of the courier's tablet.
        C.Beam(Teal,P.At(Side*(W+2),H,0),P.At(Side*(W+7),Bottom,-5),6,5);
        C.Beam(Ivory,P.At(Side*(W+4),H-7,3),P.At(Side*(W+7),Bottom+3,-1),1,1);
        return;
    }
    const FVector A=P.At(Side*(W+6),Top-6,5),B=P.At(Side*(W+6),Bottom+5,5);
    Grip(C,Fighter?Seat:Teal,A,B,1.85);
    for(FVector End:{A,B})Grip(C,Fighter?Alloy:Ivory,End,End-P.Right*Side*6-P.Front()*7,2.2);
}
}

void BuildHelm(FBuilder& C,uint8 Model)
{
    using namespace Dashboard;
    const bool Fighter=Model==3,Long=Model==1,Swift=Model==2;
    const EFinish Trim=Long?Brass:Fighter?Alloy:Ivory;
    // Recessed bucket, stitched seat pads, contoured side bolsters and headrest.
    C.Block(Charcoal,{342,0,-48},{47,58,38});
    C.Cushion(Seat,{348,0,-23},{80,76,15});
    C.Block(Alloy,{302,0,18},{9,69,99});
    C.Cushion(Seat,{310,0,21},{16,67,94});
    C.Cushion(Seat,{301,0,78},{19,55,30});
    for(double S:{-1.,1.})
    {
        C.Beam(Seat,{318,S*32,8},{310,S*28,63},12,15);
        C.Beam(Teal,{310,S*16,69},{310,S*16,88},2,2);
        C.Beam(Alloy,{481,S*30,-64},{478,S*43,-12},8,12);
    }
    // Split footwell and recessed thrust pedals below the three pods.
    C.Block(Charcoal,{510,0,-44},{26,Fighter?176.:210.,45});
    for(double S:{-1.,1.})
    {
        C.Beam(Charcoal,{492,S*60,-40},{462,S*76,-4},34,32);
        C.Beam(Trim,{468,S*40,-26},{438,S*53,-61},6,8);
        C.Beam(Alloy,{493,S*17,-30},{451,S*17,-56},7,6);
        C.Block(Seat,{448,S*17,-55},{7,19,25},FRotator(-20,0,0).Quaternion());
        for(double H:{-6.,-2.,2.,6.})
            C.Block(Alloy,{444+H*.364,S*17,-55+H},{1.6,15,.9});
    }
    for(int32 I=0;I<Helm::Displays;++I)
    {
        const auto P=Helm::Instrument(Model,I);
        const double W=P.W*.5,H=P.H*.5;
        const double Y=I==0?-1.:1.;
        const double Depth=Long?19.:Fighter?11.:14.;
        Console(C,P,Model,I);
        // Lower rail, sloped rear pedestal and rubber brow.
        C.Beam(Charcoal,P.At(-W-2,-H-8,-6),P.At(W+2,-H-8,-6),13,12);
        C.Beam(Alloy,P.At(0,-H-7,-6),{488,P.Centre.Y,-39},16,15);
        Rim(C,P,Fighter?Charcoal:Long?Brass:Alloy,2.25,1.8,.75,Depth);
        Rail(C,Charcoal,P,-W-2,H+2.4,W+2,H+2.4,1.4,3.4);
        if(!Long&&!Fighter)Rail(C,Trim,P,-W,H+2.6,W,H+2.6,3.16,.62);
        for(double S:{-1.,1.})
        {
            Rail(C,Charcoal,P,S*(W+1.8),-H-14,S*(W+1.8),H,0,2.2);
            C.Beam(Teal,P.At(S*(W+1.6),H-4,.9),P.At(S*(W+1.6),H-8,.9),1.5,1.5);
        }
        if(Long)
        {
            // Warm bridge with paired brass rails and hand grips.
            Rail(C,Brass,P,-W,-H-14,W,-H-14,2,1.8);
            if(I!=1)
            {
                const FVector A=P.At(Y*(W+5),H-1,4),B=P.At(Y*(W+5),-H-9,4);
                Grip(C,Seat,A,B,2.5);
                for(FVector End:{A,B})Grip(C,Brass,End,End-P.Right*Y*5-P.Front()*7,2.6);
            }
        }
        else if(Swift)
        {
            Rail(C,Teal,P,-W-1,H+3.6,W+1,H+3.6,.3,2.1);
            Rail(C,Alloy,P,-W,-H-14,W,-H-14,1,1.25);
        }
        else if(Fighter)
        {
            // Crash guards around the combat optics.
            for(double S:{-1.,1.})
                C.Beam(Alloy,P.At(S*(W+1),H+1,1),P.At(S*(W+3),H+4,-7),2,2);
            Rail(C,Teal,P,-W,-H-13.5,W,-H-13.5,1,1.5);
        }
        else
        {
            Rail(C,Ivory,P,-W-1,-H-14,W+1,-H-14,1.3,2.5);
            if(I!=1)Rail(C,Ivory,P,Y*(W+3),-H-13,Y*(W+3),H+2,-.5,3);
        }
    }
    for(int32 I=0;I<Helm::Keys;++I)
    {
        const auto K=Helm::Switch(Model,I);
        Rim(C,K,I==1?Teal:Charcoal,1.13,.9,-.15,4.);
        Rail(C,I==1?Brass:Alloy,K,-K.W*.29,-K.H*.5-.32,K.W*.29,-K.H*.5-.32,.01,.46);
    }
}
}
