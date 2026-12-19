#include "VoyagerFlightDeck.h"
#include "VoyagerShip.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "Camera/CameraComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"

using VoyagerDeck::EMode;

void AVoyagerShip::SetView(EMode Mode,bool Entry)
{
    // A held walking key must never become a throttle command or cancel
    // autopilot when the pilot sits down.
    Deck.bWaitForNeutral=WalkingDeck()&&Mode!=EMode::Walk;
    Deck.Mode=Mode;
    Deck.bFreeLook=false;
    Deck.Look=FRotator::ZeroRotator;
    Deck.Bob=0;
    MouseYaw=MousePitch=PendingYaw=PendingPitch=0;
    bFiring=bBoostInput=false;
    VisualBank=0;
    VisualRoot->SetRelativeRotation(FRotator::ZeroRotator);
    if(WalkingDeck())
    {
        Deck.Feet=Entry?FVector2D(-439,0):FVector2D(217,0);
        if(!Entry)Deck.Look.Yaw=180;
    }
    if(IsLocallyControlled()&&GetController())ServerPilotView(Mode==EMode::Cockpit);
}
void AVoyagerShip::ServerPilotView_Implementation(bool FirstPerson){bPilotSight=FirstPerson;}
FVector AVoyagerShip::WeaponSight()const
{
    return bPilotSight?GetActorTransform().TransformPosition(VoyagerDeck::Eye()):Camera->GetComponentLocation();
}
void AVoyagerShip::ClientEnterDeck_Implementation(){SetView(EMode::Walk,true);}
void AVoyagerShip::UnPossessed()
{
    Super::UnPossessed();
    bPilotSight=false;
    SetView(EMode::Chase);
    ThrottleInput=StrafeInput=LiftInput=0;
}
void AVoyagerShip::ToggleView()
{
    if(CanAct())SetView(Deck.Mode==EMode::Cockpit?EMode::Chase:EMode::Cockpit);
}
void AVoyagerShip::ToggleDeck()
{
    if(CanAct())SetView(WalkingDeck()?EMode::Cockpit:EMode::Walk);
}
void AVoyagerShip::FreeLook()
{
    if(CanAct()&&Deck.Mode==EMode::Cockpit){Deck.bFreeLook=true;bFiring=false;}
}
void AVoyagerShip::CentreView()
{
    if(!Deck.bFreeLook)return;
    Deck.bFreeLook=false;
    Deck.Look=FRotator::ZeroRotator;
    MouseYaw=MousePitch=0;
}
void AVoyagerShip::CalcCamera(float DeltaSeconds,FMinimalViewInfo& Out)
{
    Super::CalcCamera(DeltaSeconds,Out);
    if(!Inside())return;
    Out.Location=GetActorTransform().TransformPosition(Deck.LocalEye());
    Out.Rotation=(GetActorQuat()*Deck.Look.Quaternion()).Rotator();
    Out.FOV=WalkingDeck()?94.f:98.f;
    Out.PostProcessSettings.bOverride_MotionBlurAmount=true;
    Out.PostProcessSettings.MotionBlurAmount=0.f;
    Out.PostProcessBlendWeight=1.f;
}

// One bounded crew deck. Resolve a 31 cm body radius in the same local
// coordinates as the internal bulkhead, stowage, chair and console.
void VoyagerDeck::FDeck::Move(float Forward,float Right,float Delta,bool Run)
{
    const FVector2D Input=FVector2D(Forward,Right).GetClampedToMaxSize(1.).GetRotated(Look.Yaw);
    const FVector2D Start=Feet;
    const FVector2D Travel=Input*(Run?395.:248.)*FMath::Min(Delta,.1f);
    const int32 Steps=FMath::Max(1,FMath::CeilToInt(Travel.Size()/8.));
    auto Clear=[](const FVector2D& P)
    {
        const double Y=FMath::Abs(P.Y);
        if(P.X < -490||P.X>378||Y>196)return false;
        if(P.X < -252&&Y>95)return false;
        if(P.X > 50&&P.X < 171&&Y>61)return false;
        if(P.X > 252&&Y<83)return false;
        if(P.X > 177&&Y>148)return false;
        return true;
    };
    for(int32 N=0;N<Steps;++N)
    {
        FVector2D Next=Feet+FVector2D(Travel.X/Steps,0);
        if(Clear(Next))Feet=Next;
        Next=Feet+FVector2D(0,Travel.Y/Steps);
        if(Clear(Next))Feet=Next;
    }
    const double Distance=(Feet-Start).Size();
    Stride+=Distance*.079;
    Bob=FMath::FInterpTo(Bob,Distance>.01?FMath::Sin(Stride)*1.4:0.,double(Delta),14.);
}

int32 VoyagerDeck::FDeck::Button()const
{
    if(!bFreeLook||Mode!=EMode::Cockpit)return INDEX_NONE;
    const FVector Dir=Look.Vector();
    if(Dir.X<.4)return INDEX_NONE;
    const FVector At=Eye()+Dir*((KeyCentre(0).X-Eye().X)/Dir.X);
    for(int32 I=0;I<3;++I)
    {
        const FVector Offset=At-KeyCentre(I);
        if(FMath::Abs(Offset.Y)<=15&&FMath::Abs(Offset.Z)<=7)return I;
    }
    return INDEX_NONE;
}
bool AVoyagerShip::UseConsole()
{
    switch(Deck.Button())
    {
        case 0:SelectTarget();return true;
        case 1:Warp();return true;
        case 2:ToggleView();return true;
        default:return false;
    }
}
FString AVoyagerShip::InteriorPrompt()const
{
    if(WalkingDeck())
    {
        if(Deck.AtSeat())return TEXT("E   TAKE PILOT SEAT");
        if(Deck.AtHatch())return bLanded?TEXT("E   EXIT THROUGH AFT HATCH"):TEXT("AFT HATCH   /   SEALED IN FLIGHT");
        return TEXT("WASD   WALK     /     MOUSE   LOOK     /     G   RETURN TO HELM");
    }
    if(Deck.bFreeLook)
    {
        switch(Deck.Button())
        {
            case 0:return TEXT("CLICK   NEXT PLANET");
            case 1:return bCruising?TEXT("CLICK   CANCEL CRUISE"):TEXT("CLICK   ENGAGE CRUISE");
            case 2:return TEXT("CLICK   EXTERNAL VIEW");
            default:return TEXT("LOOK AT A CONSOLE KEY AND CLICK     /     RELEASE ALT TO STEER");
        }
    }
    if(bLanded)return TEXT("SPACE   LAUNCH     /     E   EXIT     /     G   WALK     /     V   CHASE");
    if(SurfaceAltitude()<1000)return TEXT("E   LAND & EXIT     /     G   WALK     /     V   CHASE");
    return TEXT("ALT   LOOK & CLICK     /     G   WALK     /     V   CHASE     /     TAB   TARGET     /     J   CRUISE");
}

namespace VoyagerDeck
{
namespace
{
enum EFinish {Ivory,Charcoal,Alloy,Teal,Seat,Brass,Strip,Ice,Amber,Window,DriveBlue,Count};
struct FBatch
{
    TArray<FVector> V,N;
    TArray<int32> Tri;
    TArray<FVector2D> UV;
    TArray<FProcMeshTangent> T;
};

// Clockwise Unreal triangles, outward normals, UV repeat in local metres.
struct FBuilder
{
    FBatch Parts[Count];
    void Face(EFinish M,FVector A,FVector B,FVector C,FVector D,FVector Out)
    {
        auto& P=Parts[M];
        const FVector U=(B-A).GetSafeNormal();
        FVector Normal=FVector::CrossProduct(U,D-A).GetSafeNormal();
        const bool Reverse=FVector::DotProduct(Normal,Out)<0;
        if(Reverse)Normal*=-1.;
        const FVector V=FVector::CrossProduct(Normal,U);
        const int32 I=P.V.Num();
        for(const FVector& Point:{A,B,C,D})
        {
            P.V.Add(Point);P.N.Add(Normal);P.T.Add(FProcMeshTangent(U,false));
            P.UV.Add(FVector2D(Point.Dot(U),Point.Dot(V))/175.);
        }
        if(Reverse)P.Tri.Append({I,I+1,I+2,I,I+2,I+3});
        else P.Tri.Append({I,I+2,I+1,I,I+3,I+2});
    }
    void Block(EFinish M,FVector P,FVector Size,FQuat R=FQuat::Identity)
    {
        const FVector X=R.GetAxisX()*Size.X*.5,Y=R.GetAxisY()*Size.Y*.5,Z=R.GetAxisZ()*Size.Z*.5;
        for(double S:{-1.,1.})
        {
            const FVector A=P+X*S,B=P+Y*S,C=P+Z*S;
            Face(M,A-Y-Z,A+Y-Z,A+Y+Z,A-Y+Z,X*S);
            Face(M,B-X-Z,B+X-Z,B+X+Z,B-X+Z,Y*S);
            Face(M,C-X-Y,C+X-Y,C+X+Y,C-X+Y,Z*S);
        }
    }
    void Beam(EFinish M,FVector A,FVector B,double Gauge,double Height)
    {
        const FQuat R=FRotationMatrix::MakeFromX(B-A).ToQuat();
        Block(M,(A+B)*.5,{(B-A).Size(),Gauge,Height},R);
    }
    void Ring(EFinish M,FVector P,double L,double R0,double R1,int32 Sides=24)
    {
        for(int32 I=0;I<Sides;++I)
        {
            auto Unit=[&](int32 J){const double A=2*UE_PI*J/Sides;return FVector(0,FMath::Cos(A),FMath::Sin(A));};
            const FVector A=Unit(I),B=Unit(I+1),End=P+FVector(L,0,0);
            Face(M,P+A*R0,P+B*R0,End+B*R1,End+A*R1,A+B);
        }
    }
    UProceduralMeshComponent* Finish(AVoyagerShip* Owner,USceneComponent* Root,UMaterialInstanceDynamic** Mats)
    {
        auto* Mesh=NewObject<UProceduralMeshComponent>(Owner);
        Mesh->SetupAttachment(Root);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        for(int32 I=0;I<Count;++I)
        {
            auto& P=Parts[I];
            if(P.V.IsEmpty())continue;
            Mesh->CreateMeshSection_LinearColor(I,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
            Mesh->SetMaterial(I,Mats[I]);
        }
        Mesh->RegisterComponent();
        return Mesh;
    }
};
void BuildHull(FBuilder& H,FBuilder& Feet)
{
    // Chamfered pressure shell, swept bow and raked panoramic windscreen.
    H.Block(Charcoal,{0,0,-92},{1272,500,44});
    H.Block(Ivory,{-12,0,207},{1156,434,22});
    H.Block(Charcoal,{-581,0,58},{30,480,278});
    H.Block(Ivory,{-644,0,27},{106,430,226});
    H.Block(Charcoal,{-701,0,46},{12,226,235});
    for(double S:{-1.,1.})
    {
        H.Block(Alloy,{-711,S*48,37},{12,94,199});
        H.Block(Teal,{-719,S*48,73},{6,94,56});
        H.Block(Charcoal,{-724,S*48,73},{4,67,35});
        H.Block(Brass,{-728,S*48,72},{4,55,24});
        H.Block(Amber,{-722,S*105,27},{5,5,181});
        H.Block(Charcoal,{-705,S*166,42},{18,79,183});
        for(int32 J=0;J<10;++J)H.Block(Alloy,{-719,S*166,-28.+J*15},{13,71,5});
        H.Block(Teal,{-581,S*237,59},{174,34,154});
        H.Beam(Alloy,{-698,S*220,123},{-511,S*279,72},23,22);
        H.Beam(Teal,{-698,S*220,37},{-514,S*279,16},22,22);
    }
    H.Block(Strip,{-717,0,152},{8,151,5});
    H.Block(Charcoal,{629,0,-43},{110,468,73});
    H.Face(Window,{680,-230,-8},{680,230,-8},{548,205,197},{548,-205,197},{1,0,1});
    H.Beam(Alloy,{678,-233,-6},{678,233,-6},10,15);
    H.Beam(Charcoal,{548,-212,195},{548,212,195},18,18);
    H.Face(Ivory,{550,-219,196},{550,219,196},{566,219,207},{566,-219,207},{1,0,-1});
    H.Block(Alloy,{723,0,-55},{107,394,58});
    H.Block(Teal,{791,0,-61},{91,181,41});
    H.Block(Charcoal,{837,0,-61},{6,152,29});
    for(double S:{-1.,1.})
    {
        H.Beam(Ivory,{681,S*231,-8},{548,S*205,197},24,23);
        H.Beam(Charcoal,{679,S*182,-8},{548,S*148,197},9,12);
        H.Face(Window,{535,S*238,-10},{680,S*230,-8},{548,S*205,197},{535,S*213,185},{0,S,0});
        H.Block(Ivory,{600,S*237,-42},{157,20,71});
        H.Block(Ivory,{-20,S*239,-42},{1160,31,72});
        H.Block(Teal,{-20,S*256,-42},{1160,6,20});
        H.Block(Charcoal,{-20,S*235,-4},{1160,33,10});
        H.Block(Charcoal,{-14,S*216,187},{1116,48,18});
        H.Beam(Alloy,{-566,S*190,216},{531,S*190,216},22,11);
        H.Beam(Teal,{-570,S*147,220},{539,S*147,220},42,4);
        H.Face(Window,{-298,S*239,0},{542,S*239,0},{542,S*215,184},{-298,S*215,184},{0,S,0});
        H.Block(Ivory,{-440,S*227,94},{295,39,194});
        for(double X:{-290.,-95.,113.,321.,535.})
        {
            H.Beam(Charcoal,{X,S*239,-5},{X,S*215,186},17,22);
            H.Beam(Alloy,{X,S*250,-5},{X,S*226,186},12,10);
        }
        // Broad angular lifting surfaces with a swept leading edge.
        const FVector A(-8,S*224,-36),B(-393,S*774,-36),C(-706,S*755,-36),D(-678,S*215,-36);
        const FVector Drop(0,0,38);
        H.Face(Ivory,A,B,C,D,{0,0,1});
        H.Face(Charcoal,A-Drop,B-Drop,C-Drop,D-Drop,{0,0,-1});
        H.Face(Teal,A,A-Drop,B-Drop,B,{1,S,0});
        H.Face(Alloy,C,B,B-Drop,C-Drop,{0,S,0});
        H.Face(Charcoal,C,C-Drop,D-Drop,D,{-1,0,0});
        H.Beam(Teal,{-439,S*735,-34},{-647,S*726,-34},40,5);
        H.Beam(Alloy,{-8,S*224,-35},{-396,S*773,-35},15,17);
        H.Block(S<0?Amber:Ice,{-467,S*775,-40},{78,6,12});
        // Armoured nacelles, compressor rings and inset luminous drive cores.
        const double Y=S*381;
        H.Ring(Charcoal,{-797,Y,6},616,86,99);
        H.Ring(Ivory,{-698,Y,6},490,106,108);
        H.Ring(Alloy,{-208,Y,6},42,108,82);
        H.Ring(Charcoal,{-166,Y,6},96,82,2);
        H.Ring(Alloy,{-810,Y,6},113,91,108);
        H.Ring(Charcoal,{-832,Y,6},33,75,96);
        H.Ring(DriveBlue,{-834,Y,6},13,67,76);
        H.Ring(Charcoal,{-837,Y,6},13,57,68);
        H.Ring(DriveBlue,{-825,Y,6},-4,58,1);
        // A recessed turbine face and radial vanes catch light from the drive.
        for(int32 Blade=0;Blade<16;++Blade)
        {
            const double Angle=Blade*UE_PI/8;
            const FVector Aft(-836,Y,6);
            const FVector Dir(0,FMath::Cos(Angle),FMath::Sin(Angle));
            H.Beam(Alloy,Aft+Dir*63,Aft+Dir*76,3,3);
        }
        H.Ring(DriveBlue,{-837,Y,6},1,42,.1);
        H.Ring(Charcoal,{-837,Y,6},2,56,42);
        for(int32 J=0;J<4;++J)
        {
            H.Ring(J==1?Teal:Charcoal,{-681.+J*109,Y,6},J==1?49:12,110,110);
            H.Ring(Alloy,{-808.+J*21,Y,6},8,96+J*3,96+J*3);
        }
        // Canted twin stabilizers and position lamps.
        const FVector F0(-642,Y,75),F1(-282,Y,79),F2(-554,Y+S*110,260),F3(-701,Y+S*110,259);
        const FVector Lip(0,S*17,0);
        H.Face(Ivory,F0,F1,F2,F3,{0,-S,0});
        H.Face(Teal,F0+Lip,F1+Lip,F2+Lip,F3+Lip,{0,S,0});
        H.Face(Alloy,F0,F3,F3+Lip,F0+Lip,{-1,0,0});
        H.Face(Alloy,F1,F2,F2+Lip,F1+Lip,{1,0,0});
        H.Face(Charcoal,F2,F3,F3+Lip,F2+Lip,{0,0,1});
        H.Beam(Ice,F3,F3+FVector(81,0,0),9,6);
        H.Block(Charcoal,{295,S*278,-41},{393,47,39});
        H.Ring(Alloy,{430,S*278,-41},166,19,10);
        H.Ring(Ice,{595,S*278,-41},2,10,.5);
        for(double X:{-455.,478.})
        {
            Feet.Beam(Alloy,{X,S*180,-91},{X-42,S*229,-147},19,18);
            Feet.Block(Charcoal,{X-42,S*229,-151},{132,73,18});
        }
    }
    H.Block(Alloy,{-95,0,222},{535,148,12});
    for(int32 I=0;I<13;++I)H.Block(Charcoal,{-314.+I*36,0,230},{19,116,7});
    H.Block(Teal,{-592,0,192},{101,282,41});
    // Sloped dorsal fairing above the aft hatch.
    H.Beam(Ivory,{-698,0,153},{-536,0,216},398,15);
    for(double S:{-1.,1.})
    {
        H.Beam(Teal,{-699,S*106,160},{-535,S*106,223},26,6);
        H.Beam(Alloy,{-707,S*193,153},{-535,S*193,223},15,17);
        H.Beam(Charcoal,{-707,S*171,153},{-535,S*171,223},15,12);
    }
}

void BuildCabin(FBuilder& C)
{
    C.Block(Charcoal,{0,0,-69},{1128,448,2});
    // Cargo rails frame a walk-through arch and a clear viewing gallery.
    for(double S:{-1.,1.})
    {
        C.Block(Alloy,{-47,S*79,-67},{1028,5,2});
        C.Block(Ice,{-31,S*83,-66},{997,2,1});
        C.Block(Charcoal,{-31,S*173,182},{1035,57,28});
        C.Block(Strip,{-28,S*159,166},{991,9,3});
        C.Block(Teal,{-28,S*192,165},{991,8,4});
        C.Block(Alloy,{112,S*165,60},{35,137,260});
        C.Block(Charcoal,{91,S*162,60},{10,130,243});
        C.Block(Ice,{84,S*109,64},{5,4,190});
        C.Block(Brass,{135,S*108,62},{12,9,201});
        C.Block(Charcoal,{-421,S*183,52},{272,76,239});
        for(int32 Rack=0;Rack<3;++Rack)
        {
            const double X=-505+Rack*85;
            C.Block(Ivory,{X,S*142,59},{78,6,207});
            C.Block(Alloy,{X,S*136,93},{61,7,91});
            C.Block(Charcoal,{X,S*130,91},{52,6,74});
            C.Block(Amber,{X,S*126,113},{34,3,4});
            C.Block(Teal,{X,S*133,10},{44,12,7});
            for(int32 Vent=0;Vent<4;++Vent)C.Block(Charcoal,{X,S*136,-28.+Vent*6},{43,8,2});
        }
        C.Block(Alloy,{31,S*215,-5},{608,18,14});
        C.Block(Brass,{14,S*207,29},{593,5,5});
        for(double X:{-266.,-95.,108.,310.})C.Block(Charcoal,{X,S*208,10},{6,6,38});
        C.Block(Charcoal,{370,S*201,-28},{351,44,73});
        C.Block(Teal,{390,S*200,11},{287,44,5});
        for(int I=0;I<6;++I)C.Block(Strip,{-222.+I*98,S*114,-66},{69,3,1});
        // Pedestal seat and padded arm rests, shoulders clear of the sight line.
        C.Block(Seat,{349,S*43,-1},{72,13,13});
        C.Block(Alloy,{325,S*42,-18},{14,9,33});
        C.Beam(Seat,{313,S*32,-20},{299,S*32,83},17,17);
        C.Block(Charcoal,{387,S*46,9},{29,18,8});
        C.Block(Amber,{378,S*46,14},{8,10,3});
    }
    for(int I=0;I<14;++I)C.Block(Alloy,{-526.+I*64,0,-67},{61,143,2});
    C.Block(Teal,{112,0,169},{41,224,50});
    C.Block(Strip,{88,0,157},{9,147,4});
    C.Block(Charcoal,{-550,0,53},{24,196,244});
    for(double S:{-1.,1.})
    {
        C.Block(Alloy,{-536,S*40,45},{8,78,206});
        C.Block(Teal,{-531,S*40,88},{4,72,33});
        C.Block(Amber,{-534,S*91,60},{9,4,188});
        C.Block(Charcoal,{-525,S*12,27},{12,8,34});
    }
    C.Block(Alloy,{342,0,-45},{45,51,45});
    C.Block(Seat,{348,0,-23},{80,78,15});
    C.Block(Seat,{310,0,22},{17,76,99});
    C.Block(Charcoal,{301,0,74},{19,64,35});
    C.Block(Teal,{292,0,72},{4,53,10});
    // Flight console. Separate emissive keys are reachable by the cockpit sight ray.
    C.Block(Charcoal,{502,0,-22},{80,380,91});
    C.Block(Alloy,{482,0,23},{42,376,9});
    C.Block(Charcoal,{469,0,11},{30,117,39});
    for(int I=0;I<3;++I)
    {
        C.Block(Brass,KeyCentre(I)+FVector(4,0,0),{6,32,14});
        C.Block(I==1?Teal:Charcoal,KeyCentre(I),{4,30,12});
        C.Block(I==1?Ice:Amber,KeyCentre(I)+FVector(-2,0,-5),{2,24,1});
        C.Block(Seat,{455.,(I-1)*33.,5},{5,30,12});
    }
    for(double S:{-1.,1.})
    {
        C.Block(Alloy,{463,S*85,14},{17,56,41});
        C.Block(Charcoal,{453,S*85,14},{6,53,38});
        C.Block(Ice,{449,S*85,30},{3,50,1});
        C.Block(Charcoal,{451,S*139,7},{36,31,32});
        for(int Row=0;Row<3;++Row)for(int Col=0;Col<3;++Col)
            C.Block(Row==0?Amber:Ice,{431.,S*(130+Col*9),-2.+Row*9},{4,5,4});
    }
    C.Block(Charcoal,{469,0,35},{27,108,13});
}
UTextRenderComponent* Label(AVoyagerShip* Owner,USceneComponent* Parent,FVector At,const FString& Text,float Size,double Yaw=180)
{
    auto* T=NewObject<UTextRenderComponent>(Owner);
    T->SetupAttachment(Parent);
    T->SetRelativeLocationAndRotation(At,FRotator(0,Yaw,0));
    T->SetHorizontalAlignment(EHTA_Center);
    T->SetVerticalAlignment(EVRTA_TextCenter);
    T->SetTextRenderColor(FColor(204,250,242));
    T->SetWorldSize(Size);
    T->SetCastShadow(false);
    T->SetText(FText::FromString(Text));
    T->RegisterComponent();
    return T;
}
}

void FDeck::Build(AVoyagerShip* Owner,USceneComponent* Root)
{
    if(Owner->GetNetMode()==NM_DedicatedServer)return;
    UMaterialInstanceDynamic* Mats[Count]={};
    auto Material=[&](EFinish Slot,const TCHAR* Name,FLinearColor Color,float Glow=1.f)
    {
        auto* Base=LoadObject<UMaterialInterface>(nullptr,*FString::Printf(TEXT("/Game/Ships/Materials/M_Kestrel%s.M_Kestrel%s"),Name,Name));
        if(!Base)return;
        auto* M=UMaterialInstanceDynamic::Create(Base,Owner);
        M->SetVectorParameterValue(TEXT("Tint"),Color);
        if(Slot==Window)M->SetScalarParameterValue(TEXT("Opacity"),.093f);
        if(Slot==Ice||Slot==Amber||Slot==Strip||Slot==DriveBlue)M->SetScalarParameterValue(TEXT("Glow"),Glow);
        Mats[Slot]=M;
    };
    Material(Ivory,TEXT("HullPaint"),{.68f,.69f,.66f});
    Material(Charcoal,TEXT("DarkPanels"),{.056f,.072f,.087f});
    Material(Alloy,TEXT("BrushedMetal"),{.27f,.33f,.37f});
    Material(Teal,TEXT("Livery"),{.024f,.22f,.25f});
    Material(Seat,TEXT("Interior"),{.17f,.072f,.039f});
    Material(Brass,TEXT("BrushedMetal"),{.60f,.33f,.11f});
    Material(Strip,TEXT("Instrument"),{.99f,.82f,.64f},2);
    Material(Ice,TEXT("Instrument"),{.17f,.82f,.94f},2);
    Material(Amber,TEXT("Instrument"),{1,.36f,.084f},2);
    Material(Window,TEXT("CanopyGlass"),{.076f,.135f,.19f});
    Material(DriveBlue,TEXT("Thruster"),{.12f,.63f,1},1);
    Drive=Mats[DriveBlue];
    FBuilder Hull,Legs,Cabin;
    BuildHull(Hull,Legs);
    Hull.Finish(Owner,Root,Mats);
    Gear=Legs.Finish(Owner,Root,Mats);
    BuildCabin(Cabin);
    auto* Room=Cabin.Finish(Owner,Root,Mats);
    Room->SetCastShadow(false);
    Interior=Room;
    static const TCHAR* Keys[]={TEXT("TARGET"),TEXT("CRUISE"),TEXT("CHASE")};
    for(int32 I=0;I<3;++I)Label(Owner,Room,KeyCentre(I)+FVector(-2.5,0,.8),Keys[I],5.3f);
    Label(Owner,Room,{133,0,170},TEXT("02    /    OBSERVATION"),10,0);
    Label(Owner,Room,{87,0,174},TEXT("01    /    FLIGHT DECK"),10);
    Label(Owner,Room,{-523,0,89},TEXT("AIRLOCK     03"),12,0);
    Speed=Label(Owner,Room,{448,-84,18},TEXT(""),5.8f);
    Health=Label(Owner,Room,{448,84,18},TEXT(""),5.8f);
    Destination=Label(Owner,Room,{454,0,35},TEXT(""),6);
    for(double X:{-210.,341.})
    {
        auto* Light=NewObject<UPointLightComponent>(Owner);
        Light->SetupAttachment(Room);
        Light->SetRelativeLocation({X,0,142});
        Light->SetCastShadows(false);
        Light->SetAttenuationRadius(385);
        Light->SetLightColor(X>0?FLinearColor(.55f,.78f,1.f):FLinearColor(1,.79f,.56f));
        Light->SetIntensity(480.f);
        Light->RegisterComponent();
    }
    Room->SetVisibility(false,true);
}

void FDeck::Update(AVoyagerShip* Owner,float Delta,float Age)
{
    if(!Interior.IsValid())return;
    const bool Active=Owner->IsLocallyControlled()&&Owner->Inside();
    if(Interior->IsVisible()!=Active)Interior->SetVisibility(Active,true);
    const float Target=Owner->bLanded?1:0;
    if(Gear.IsValid()&&GearExtension!=Target)
    {
        GearExtension=FMath::FInterpConstantTo(GearExtension,Target,Delta,.8f);
        Gear->SetVisibility(GearExtension>.01f);
        Gear->SetRelativeLocation({0,0,77.*(1.-GearExtension)});
    }
    if(Age<NextRefresh)return;
    NextRefresh=Age+.14f;
    if(Drive.IsValid())Drive->SetScalarParameterValue(TEXT("Glow"),Owner->bLanded?.3f:FMath::Clamp(2.f+Owner->Speed/6000.f,2.f,7.f));
    if(!Active)return;
    const auto* State=Owner->GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    auto Set=[](UTextRenderComponent* T,const FString& Value)
    {
        if(T&&T->Text.ToString()!=Value)T->SetText(FText::FromString(Value));
    };
    const double Metres=Owner->GetVelocity().Size()/100.;
    Set(Speed.Get(),Metres>=1000.?FString::Printf(TEXT("%.1f KM/S"),Metres/1000.):FString::Printf(TEXT("%.0f M/S"),Metres));
    Set(Health.Get(),FString::Printf(TEXT("SHD  %.0f"),Owner->Shield));
    const FString DestinationName=Voyager::PlanetName(State->SystemSeed,Owner->TargetPlanet).ToUpper();
    Set(Destination.Get(),(Owner->bCruising?TEXT("AUTO   "):TEXT("NAV   "))+DestinationName);
}
}
