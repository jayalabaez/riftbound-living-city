#include "VoyagerFlightDeck.h"
#include "VoyagerCosmos.h"
#include "VoyagerShip.h"
#include "VoyagerAirframe.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "VoyagerHangar.h"
#include "VoyagerCityLife.h"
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
    Deck.Using=0;
    Deck.bFreeLook=false;
    Deck.Look=FRotator::ZeroRotator;
    Deck.Bob=0;
    MouseYaw=MousePitch=PendingYaw=PendingPitch=0;
    bFiring=bBoostInput=false;
    VisualBank=0;
    VisualRoot->SetRelativeRotation(FRotator::ZeroRotator);
    if(WalkingDeck())
    {
        Deck.Feet=Entry?FVector2D(LongShip()?-1070.:-439.,0):FVector2D(217,0);
        if(!Entry)Deck.Look.Yaw=180;
    }
    if(IsLocallyControlled()&&GetController())ServerPilotView(uint8(Mode));
}
void AVoyagerShip::ServerPilotView_Implementation(uint8 Mode)
{
    if(!GetController()||Mode>uint8(EMode::Walk))return;
    bPilotSight=Mode==uint8(EMode::Cockpit);
    bCrewDeck=Mode==uint8(EMode::Walk);
}
FVector AVoyagerShip::WeaponSight()const
{
    return bPilotSight?GetActorTransform().TransformPosition(VoyagerDeck::Eye()):Camera->GetComponentLocation();
}
void AVoyagerShip::ClientEnterDeck_Implementation(){SetView(EMode::Walk,true);}
void AVoyagerShip::UnPossessed()
{
    Super::UnPossessed();
    bPilotSight=bCrewDeck=false;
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
    if(CanAct()&&Deck.Mode==EMode::Cockpit)
    {
        Deck.bFreeLook=true;
        bFiring=false;
        MouseYaw=MousePitch=PendingYaw=PendingPitch=0;
    }
}
void AVoyagerShip::CentreView()
{
    if(!Deck.bFreeLook)return;
    Deck.bFreeLook=false;
    Deck.Look=FRotator::ZeroRotator;
    MouseYaw=MousePitch=PendingYaw=PendingPitch=0;
}
void AVoyagerShip::CalcCamera(float DeltaSeconds,FMinimalViewInfo& Out)
{
    Super::CalcCamera(DeltaSeconds,Out);
    if(VoyagerCosmos::CrewView(GetWorld(),Out)||!Inside())return;
    Out.Location=GetActorTransform().TransformPosition(Deck.Using==1?FVector(-924,-157,23):Deck.LocalEye());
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
    auto Clear=[this](const FVector2D& P)
    {
        const double Y=FMath::Abs(P.Y);
        if(Interceptor)
        {
            if(P.X < -488.||P.X>378.||Y>92.)return false;
            if(P.X < -300.&&Y>61.)return false;
            if(P.X>48.&&P.X<165.&&Y>54.)return false;
            return P.X<=252.||Y>=83.;
        }
        if(P.X < (Long?-1120:-490)||P.X>378||Y>196)return false;
        if(P.X < -252&&P.X>=-590&&Y>95)return false;
        if(Long&&P.X<-550&&Y>65)return false;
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
int32 VoyagerDeck::FDeck::Fixture()const
{
    if(!Long||Mode!=EMode::Walk||Feet.X<-1000||Feet.X>-606)return 0;
    const double Side=Look.Vector().Y;
    if(Side<-.45||(Side<.45&&Feet.Y<0))return Feet.X<-748?1:0;
    return Feet.X>-859?2:3;
}
void AVoyagerShip::ServerCabinService_Implementation(uint8 Service)
{
    if(!CanAct()||!OnCrewDeck()||Service<1||Service>3)return;
    auto* PC=Cast<AVoyagerController>(GetController());
    if(!PC||PC->GetPawn()!=this)return;
    const double Now=GetWorld()->GetTimeSeconds();
    if(Now-LastCabinService<1.)return;
    if(Service==2){LastCabinService=Now;PC->ServerSurvivalAction(2);return;}
    auto* Life=AVoyagerCityLife::Find(GetWorld());
    if(!Life||!Life->ShipCare(PC,Service==1)){PC->Notify(TEXT("Ship services unavailable."));return;}
    LastCabinService=Now;
    PC->Notify(Service==1?TEXT("Bunk   /   Rest and energy restored"):TEXT("Washroom   /   Hygiene restored"));
}

FString AVoyagerShip::InteriorPrompt()const
{
    if(WalkingDeck())
    {
        if(Deck.Using)return Deck.Using==1?TEXT("RESTING   /   E GET UP"):TEXT("WASHING   /   E FINISH");
        switch(Deck.Fixture())
        {
            case 1:return TEXT("E   REST IN BUNK");
            case 2:return TEXT("E   COOK MEAL   /   1 RAW MEAT + 1 MINERAL");
            case 3:return TEXT("E   USE WASHROOM");
        }
        if(Deck.AtSeat())return TEXT("E   TAKE PILOT SEAT");
        if(Deck.AtHatch())return bLanded?TEXT("W   WALK TO PILOT SEAT     /     E   EXIT THROUGH AFT HATCH"):TEXT("AFT HATCH   /   SEALED IN FLIGHT");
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
    if(bLanded&&AVoyagerHangar::Berth(this)!=INDEX_NONE)
        return TEXT("HOLD SPACE   OPEN & LAUNCH     /     O   ROOF     /     E   EXIT");
    if(bLanded)return TEXT("SPACE   LAUNCH     /     E   EXIT     /     G   WALK     /     V   CHASE");
    if(SurfaceAltitude()<1000)return TEXT("E   LAND & EXIT     /     G   WALK     /     V   CHASE");
    return TEXT("ALT   LOOK & CLICK     /     G   WALK     /     V   CHASE     /     TAB   TARGET     /     J   CRUISE");
}

namespace VoyagerDeck
{
namespace
{
using namespace Geometry;
// The same ship can be parked, piloted or seen by other clients. Bind the
// model plate once to the exterior only. Cabin parts and distant traffic keep
// the small, repeating stock finish. Never put a partial map set on a hull.
void FinishHull(AVoyagerShip* Owner,USceneComponent* Root,FBuilder& Hull,UMaterialInstanceDynamic** Stock)
{
    static constexpr const TCHAR* Names[]={TEXT("Kestrel"),TEXT("Odyssey"),TEXT("Swift"),TEXT("Peregrine")};
    static_assert(UE_ARRAY_COUNT(Names)==AVoyagerShip::ModelCount);
    const TCHAR* Name=Names[Owner->Model<UE_ARRAY_COUNT(Names)?Owner->Model:0];
    auto LoadPlate=[Name](const TCHAR* Suffix)
    {
        const FString Asset=FString::Printf(TEXT("T_Fleet%s%s"),Name,Suffix);
        return LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/Ships/Textures/%s.%s"),*Asset,*Asset));
    };
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Ships/Materials/M_FleetHull.M_FleetHull"));
    auto* Paint=LoadPlate(TEXT("Paint"));
    auto* Normal=LoadPlate(TEXT("NormalMap"));
    auto* Finish=LoadPlate(TEXT("Finish"));
    if(!Base||!Paint||!Normal||!Finish)
    {
        UE_LOG(LogTemp,Warning,TEXT("Missing fleet maps for %s. Using stock finish."),Name);
        Hull.Finish(Owner,Root,Stock);
        return;
    }
    UMaterialInstanceDynamic* Exterior[Count];
    for(int32 I=0;I<Count;++I)Exterior[I]=Stock[I];
    auto Coat=[&](EFinish Slot,float Metal,float Roughness)
    {
        if(Hull.Parts[Slot].V.IsEmpty()||!Stock[Slot])return;
        auto* Mat=UMaterialInstanceDynamic::Create(Base,Owner);
        Mat->SetVectorParameterValue(TEXT("Tint"),Stock[Slot]->K2_GetVectorParameterValue(TEXT("Tint")));
        Mat->SetScalarParameterValue(TEXT("Metallic"),Metal);
        Mat->SetScalarParameterValue(TEXT("Roughness"),Roughness);
        Mat->SetTextureParameterValue(TEXT("Paint"),Paint);
        Mat->SetTextureParameterValue(TEXT("NormalMap"),Normal);
        Mat->SetTextureParameterValue(TEXT("Finish"),Finish);
        Exterior[Slot]=Mat;
    };
    Coat(Ivory,.19f,.38f);
    Coat(Teal,.27f,.31f);
    Coat(Charcoal,.57f,.47f);
    Coat(Alloy,.84f,.30f);
    Coat(Brass,.77f,.33f);
    Hull.Finish(Owner,Root,Exterior);
}

void BuildCabin(FBuilder& C,bool Long)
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
    if(Long)
    {
        C.Block(Charcoal,{-875,0,-69},{642,445,2});
        for(int I=0;I<10;++I)C.Block(Alloy,{-1166.+I*64,0,-67},{61,143,2});
        for(double S:{-1.,1.})
        {
            C.Block(Ice,{-879,S*74,-66},{630,3,2});
            C.Block(Charcoal,{-867,S*142,173},{622,139,45});
            C.Block(Strip,{-870,S*87,148},{580,13,4});
            C.Block(Teal,{-597,S*154,51},{16,108,238});
            C.Block(Brass,{-607,S*98,40},{7,6,216});
        }
        // Port bunk, reading sconce and two under-bed drawers.
        C.Block(Seat,{-861,-160,-38},{229,109,54});
        C.Cushion(Linen,{-861,-160,-6},{218,99,15});
        C.Cushion(Quilt,{-833,-161,5},{148,98,15});
        C.Cushion(Linen,{-943,-161,9},{44,84,18});
        C.Cushion(Linen,{-894,-161,12},{22,97,5});
        for(int J=0;J<5;++J)C.Cushion(Quilt,{-870.+J*24,-161,11},{25,93,6});
        C.Block(Charcoal,{-861,-163,112},{241,120,12});
        C.Block(Strip,{-932,-176,104},{70,17,5});
        for(int J=0;J<2;++J)
        {
            C.Block(Alloy,{-915.+J*110,-103,-38},{103,7,42});
            C.Block(Brass,{-915.+J*110,-98,-32},{39,4,6});
        }
        for(double X:{-983.,-739.})C.Block(Ivory,{X,-160,45},{9,117,221});
        C.Block(Teal,{-675,-162,40},{113,114,216});
        C.Block(Alloy,{-674,-100,55},{84,8,157});
        C.Block(Charcoal,{-705,-93,52},{6,7,60});
        // Starboard galley, two induction rings, pot, backsplash, cupboards.
        C.Block(Teal,{-735,164,-25},{225,92,86});
        C.Block(Ivory,{-735,160,21},{236,106,7});
        C.Block(Charcoal,{-735,202,67},{239,8,88});
        C.Block(Brass,{-735,191,60},{226,5,6});
        for(int J=0;J<3;++J)
        {
            const double X=-811+J*76.;
            C.Block(Ivory,{X,165,119},{71,83,57});
            C.Block(Brass,{X,121,104},{47,5,4});
            C.Block(Alloy,{X,115,-24},{68,6,69});
            C.Block(Charcoal,{X,110,1},{48,4,5});
        }
        C.Block(Strip,{-735,140,88},{210,11,5});
        C.Block(Charcoal,{-786,151,26},{118,68,3});
        for(double X:{-814.,-760.})
        {
            for(int J=0;J<16;++J)
            {
                const double A=J*UE_PI/8.;
                C.Block(Amber,{X+18*FMath::Cos(A),151+18*FMath::Sin(A),28},{2,7,1},FQuat(FVector::UpVector,A));
            }
        }
        C.Block(Alloy,{-673,155,26},{80,65,4});
        C.Block(Charcoal,{-673,155,29},{68,53,3});
        C.Block(Alloy,{-673,188,43},{6,6,30});
        C.Block(Alloy,{-673,173,58},{6,36,6});
        // Enclosed wet head with privacy returns, basin, toilet and shower rail.
        for(double X:{-1100.,-858.})C.Block(Ivory,{X,155,47},{10,119,234});
        for(double X:{-1070.,-888.})C.Block(Teal,{X,99,47},{64,9,234});
        C.Block(Teal,{-979,99,139},{119,9,46});
        C.Block(Alloy,{-979,158,-64},{229,104,5});
        C.Block(Ivory,{-1034,169,-39},{48,60,52});
        C.Block(Ivory,{-1034,161,-10},{63,73,10});
        C.Block(Charcoal,{-1034,161,-3},{45,53,4});
        C.Block(Ivory,{-1034,195,12},{62,14,59});
        C.Block(Teal,{-912,177,-25},{78,58,83});
        C.Block(Ivory,{-912,173,18},{85,67,11});
        C.Block(Alloy,{-912,173,24},{60,46,4});
        C.Block(Charcoal,{-912,173,26},{48,33,2});
        C.Block(Alloy,{-912,198,37},{6,6,24});
        C.Block(Alloy,{-912,188,49},{6,25,5});
        C.Block(Alloy,{-912,176,46},{6,5,7});
        for(double X:{-931.,-893.})C.Block(Brass,{X,197,29},{8,7,9});
        C.Block(Alloy,{-912,204,78},{83,5,82});
        C.Block(Strip,{-912,200,123},{84,5,4});
        C.Block(Alloy,{-980,198,58},{5,5,178});
        C.Block(Alloy,{-980,176,139},{7,49,7});
        C.Block(Ivory,{-980,153,133},{31,24,5});
        C.Shift=-640;
    }
    C.Block(Charcoal,{-550,0,53},{24,196,244});
    for(double S:{-1.,1.})
    {
        C.Block(Alloy,{-536,S*40,45},{8,78,206});
        C.Block(Teal,{-531,S*40,88},{4,72,33});
        C.Block(Amber,{-534,S*91,60},{9,4,188});
        C.Block(Charcoal,{-525,S*12,27},{12,8,34});
    }
    C.Shift=0;
}

void BuildHelm(FBuilder& C,bool Fighter)
{
    const double ConsoleWidth=Fighter?244.:380.;
    C.Block(Alloy,{342,0,-45},{45,51,45});
    C.Block(Seat,{348,0,-23},{80,78,15});
    C.Block(Seat,{310,0,22},{17,76,99});
    C.Block(Charcoal,{301,0,74},{19,64,35});
    C.Block(Teal,{292,0,72},{4,53,10});
    // Flight console. Separate emissive keys are reachable by the cockpit sight ray.
    C.Block(Charcoal,{502,0,-22},{80,ConsoleWidth,91});
    C.Block(Alloy,{482,0,23},{42,ConsoleWidth-4,9});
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
        if(Fighter)continue;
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
        if(Slot==Window)M->SetScalarParameterValue(TEXT("Opacity"),Interceptor?.39f:.34f);
        if(Slot==Ice||Slot==Amber||Slot==Strip||Slot==DriveBlue)M->SetScalarParameterValue(TEXT("Glow"),Glow);
        Mats[Slot]=M;
    };
    Material(Ivory,TEXT("HullPaint"),Interceptor?FLinearColor(.82f,.855f,.89f):FLinearColor(.68f,.69f,.66f));
    Material(Charcoal,TEXT("DarkPanels"),{.056f,.072f,.087f});
    Material(Alloy,TEXT("BrushedMetal"),{.27f,.33f,.37f});
    Material(Teal,TEXT("Livery"),Interceptor?FLinearColor(.018f,.106f,.50f):Long?FLinearColor(.71f,.22f,.054f):Owner->Model==2?FLinearColor(.16f,.24f,.73f):FLinearColor(.024f,.22f,.25f));
    Material(Seat,TEXT("Interior"),{.17f,.072f,.039f});
    Material(Brass,TEXT("BrushedMetal"),{.60f,.33f,.11f});
    Material(Strip,TEXT("Instrument"),{.99f,.82f,.64f},2);
    Material(Ice,TEXT("Instrument"),{.17f,.82f,.94f},2);
    Material(Amber,TEXT("Instrument"),{1,.36f,.084f},2);
    Material(Window,TEXT("CanopyGlass"),Interceptor?FLinearColor(.015f,.08f,.15f):FLinearColor(.076f,.135f,.19f));
    Material(DriveBlue,TEXT("Thruster"),{.12f,.63f,1},1);
    if(Long)
    {
        auto* Fabric=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior"));
        for(EFinish Slot:{Linen,Quilt})
        {
            Mats[Slot]=Mats[Seat];
            if(!Fabric)continue;
            auto* M=UMaterialInstanceDynamic::Create(Fabric,Owner);
            M->SetVectorParameterValue(TEXT("Tint"),Slot==Linen?FLinearColor(.82f,.76f,.62f):FLinearColor(.065f,.18f,.24f));
            M->SetScalarParameterValue(TEXT("SurfaceType"),3.f);
            M->SetScalarParameterValue(TEXT("BumpStrength"),.08f);
            Mats[Slot]=M;
        }
    }
    Drive=Mats[DriveBlue];
    Glass=Mats[Window];
    FBuilder Hull,Legs,Cabin;
    Hull.HullAtlas=true;
    if(Interceptor)
    {
        Geometry::BuildPeregrine(Hull,Legs,Cabin);
        auto* Exhaust=LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Ships/Meshes/SM_KestrelExhaust.SM_KestrelExhaust"));
        if(Exhaust)for(int I=0;I<2;++I)
        {
            auto* Jet=NewObject<UStaticMeshComponent>(Owner);
            Jet->SetupAttachment(Root);
            Jet->SetStaticMesh(Exhaust);
            Jet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Jet->SetCanEverAffectNavigation(false);
            Jet->SetGenerateOverlapEvents(false);
            Jet->SetCastShadow(false);
            Jet->SetRelativeLocation({-802.,I?258.:-258.,-2.});
            Jet->SetMaterial(0,Mats[DriveBlue]);
            Jet->SetVisibility(false);
            Jet->RegisterComponent();
            Jets[I]=Jet;
        }
    }
    else
    {
        Geometry::BuildSurveyHull(Hull,Legs,Long,Owner->Model==2);
        BuildCabin(Cabin,Long);
    }
    BuildHelm(Cabin,Interceptor);
    FinishHull(Owner,Root,Hull,Mats);
    Gear=Legs.Finish(Owner,Root,Mats);
    auto* Room=Cabin.Finish(Owner,Root,Mats);
    Room->SetCastShadow(false);
    Interior=Room;
    // Keep the physical seat and console behind the glass, but turn off
    // expensive lights and live text when looking in from the outside.
    auto* Controls=NewObject<USceneComponent>(Owner);
    Controls->SetupAttachment(Room);
    Controls->RegisterComponent();
    Instruments=Controls;
    static const TCHAR* Keys[]={TEXT("TARGET"),TEXT("CRUISE"),TEXT("CHASE")};
    for(int32 I=0;I<3;++I)Label(Owner,Controls,KeyCentre(I)+FVector(-2.5,0,.8),Keys[I],5.3f);
    if(Interceptor)
    {
        Label(Owner,Controls,{129,0,158},TEXT("AFT    /    04"),8,0);
        Label(Owner,Controls,{83,0,158},TEXT("PEREGRINE   /   04"),9);
    }
    else
    {
        Label(Owner,Controls,{133,0,170},TEXT("02    /    OBSERVATION"),10,0);
        Label(Owner,Controls,{87,0,174},TEXT("01    /    FLIGHT DECK"),10);
    }
    if(Long)
    {
        Label(Owner,Controls,{-979,93,134},TEXT("WASH"),12,-90);
        Label(Owner,Controls,{-861,-99,114},TEXT("BERTH"),10,90);
        Label(Owner,Controls,{-735,118,124},TEXT("GALLEY"),11,-90);
    }
    Label(Owner,Controls,{Long?-1163.:-523.,0,89},Interceptor?TEXT("AIRLOCK     04"):TEXT("AIRLOCK     03"),12,0);
    Speed=Label(Owner,Controls,{448,-84,18},TEXT(""),5.8f);
    Health=Label(Owner,Controls,{448,84,18},TEXT(""),5.8f);
    Destination=Label(Owner,Controls,{454,0,35},TEXT(""),6);
    for(double X:{-210.,341.,-872.})
    {
        if(!Long&&X<-500)continue;
        auto* Light=NewObject<UPointLightComponent>(Owner);
        Light->SetupAttachment(Controls);
        Light->SetRelativeLocation({X,0,142});
        Light->SetCastShadows(false);
        Light->SetAttenuationRadius(385);
        Light->SetLightColor(X>0?FLinearColor(.55f,.78f,1.f):FLinearColor(1,.79f,.56f));
        Light->SetIntensity(480.f);
        Light->RegisterComponent();
    }
    Controls->SetVisibility(false,true);
    if(Interceptor)Room->SetCullDistance(12000.f);
    else Room->SetVisibility(false);
}

void FDeck::Update(AVoyagerShip* Owner,float Delta,float Age)
{
    if(!Interior.IsValid())return;
    const bool Active=Owner->IsLocallyControlled()&&Owner->Inside();
    if(!Interceptor&&Interior->IsVisible()!=Active)
    {
        Interior->SetVisibility(Active);
        if(Glass.IsValid())Glass->SetScalarParameterValue(TEXT("Opacity"),Active?.093f:.34f);
    }
    if(Instruments.IsValid()&&Instruments->IsVisible()!=Active)Instruments->SetVisibility(Active,true);
    const float Target=Owner->bLanded?1:0;
    if(Gear.IsValid()&&GearExtension!=Target)
    {
        GearExtension=FMath::FInterpConstantTo(GearExtension,Target,Delta,.8f);
        Gear->SetVisibility(GearExtension>.01f);
        Gear->SetRelativeLocation({0,0,77.*(1.-GearExtension)});
    }
    if(Interceptor)for(const auto& Nozzle:Jets)
    {
        auto* Jet=Nozzle.Get();
        if(!Jet)continue;
        if(Jet->IsVisible()==Owner->bLanded)Jet->SetVisibility(!Owner->bLanded);
        if(!Owner->bLanded)
        {
            const double Power=FMath::Clamp(double(Owner->Speed)/11000.,0.,1.);
            const double Pulse=1.+.037*FMath::Sin(Age*34.);
            Jet->SetRelativeScale3D({(.39+1.63*Power)*Pulse,1.82,1.82});
        }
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
    const FString DestinationName=Owner->HollowCourse()?TEXT("VESPER"):
        Owner->ReturnCourse(State->SystemSeed)?TEXT("RETURN"):
        Owner->WormholeCourse(State->SystemSeed)?TEXT("OUTBOUND"):
        Voyager::PlanetName(State->SystemSeed,Owner->TargetPlanet).ToUpper();
    Set(Destination.Get(),(Owner->bCruising?TEXT("AUTO   "):TEXT("NAV   "))+DestinationName);
}
}
