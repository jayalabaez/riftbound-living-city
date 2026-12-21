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
    Deck.Pressed=Deck.Hover=INDEX_NONE;
    Deck.NextRefresh=0;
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

bool AVoyagerShip::UseConsole()
{
    const int32 Key=Deck.Button();
    if(Key==INDEX_NONE||!CanAct())return false;
    Deck.Pressed=Key;
    Deck.FeedbackUntil=Age+.20f;
    Deck.NextRefresh=0;
    switch(Key)
    {
        case 0:SelectTarget();break;
        case 1:Warp();break;
        case 2:ToggleView();break;
        case 3:
            if(auto* PC=Cast<AVoyagerController>(GetController()))
            {
                CentreView();
                PC->ToggleNavigation();
            }
            break;
        case 4:Deck.Page^=1;break;
        case 5:Deck.bDim=!Deck.bDim;break;
        default:return false;
    }
    return true;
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
            case 0:return bCruising?TEXT("CANCEL CRUISE TO CHANGE DESTINATION"):TEXT("CLICK   NEXT PLANET");
            case 1:
                if(bCruising)return TEXT("CLICK   CANCEL CRUISE");
                return SurfaceAltitude()<Voyager::AtmosphereHeight?TEXT("ASCEND ABOVE 60 KM TO CRUISE"):TEXT("CLICK   ENGAGE CRUISE");
            case 2:return TEXT("CLICK   EXTERNAL VIEW");
            case 3:return TEXT("CLICK   OPEN NAVIGATION MAP");
            case 4:return Deck.Page?TEXT("CLICK   FLIGHT INSTRUMENTS"):TEXT("CLICK   SHIP SYSTEMS");
            case 5:return Deck.bDim?TEXT("CLICK   BRIGHTEN DISPLAYS"):TEXT("CLICK   DIM DISPLAYS");
            default:return TEXT("LOOK AT A CONSOLE KEY AND CLICK     /     RELEASE ALT TO STEER");
        }
    }
    if(bLanded&&AVoyagerHangar::Berth(this)!=INDEX_NONE)
        return TEXT("HOLD SPACE   OPEN & LAUNCH     /     O   ROOF     /     E   EXIT");
    if(bLanded)return TEXT("SPACE   LAUNCH     /     E   EXIT     /     G   WALK     /     V   CHASE");
    if(bCruising)return TEXT("ALT   LOOK & CLICK     /     G   WALK     /     V   CHASE     /     J   CANCEL CRUISE");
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
    Model=Owner->Model;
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
    }
    Geometry::BuildCabin(Cabin,Model);
    Geometry::BuildHelm(Cabin,Model);
    FinishHull(Owner,Root,Hull,Mats);
    Gear=Legs.Finish(Owner,Root,Mats);
    Geometry::DressCabin(Owner,Mats);
    auto* Room=Cabin.Finish(Owner,Root,Mats);
    Room->SetCastShadow(false);
    Interior=Room;
    // Keep the physical seat and console behind the glass, but turn off
    // expensive lights and live text when looking in from the outside.
    auto* Controls=NewObject<USceneComponent>(Owner);
    Controls->SetupAttachment(Room);
    Controls->RegisterComponent();
    Instruments=Controls;
    if(Interceptor)
    {
        Label(Owner,Controls,{129,0,158},TEXT("AFT    /    04"),8,0);
        Label(Owner,Controls,{83,0,158},TEXT("PEREGRINE   /   04"),9);
    }
    else
    {
        Label(Owner,Controls,{133,0,170},Long?TEXT("02    /    CREW"):Model==2?TEXT("02    /    FREIGHT"):TEXT("02    /    SURVEY"),10,0);
        Label(Owner,Controls,{87,0,174},TEXT("01    /    FLIGHT DECK"),10);
    }
    if(Long)
    {
        Label(Owner,Controls,{-979,93,134},TEXT("WASH"),12,-90);
        Label(Owner,Controls,{-861,-99,114},TEXT("BERTH"),10,90);
        Label(Owner,Controls,{-735,118,124},TEXT("GALLEY"),11,-90);
    }
    Label(Owner,Controls,{Long?-1163.:-523.,0,89},FString::Printf(TEXT("AIRLOCK    %02d"),Model+1),12,0);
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
    // A change of focus needs immediate feedback even between data samples.
    const int32 Aim=Active?Button():INDEX_NONE;
    if(Aim!=Hover){Hover=Aim;NextRefresh=0;}
    if(Pressed!=INDEX_NONE&&Age>=FeedbackUntil){Pressed=INDEX_NONE;NextRefresh=0;}
    if(Age<NextRefresh)return;
    NextRefresh=Age+(Owner->bLanded?.35f:.14f);
    if(Drive.IsValid())Drive->SetScalarParameterValue(TEXT("Glow"),Owner->bLanded?.3f:FMath::Clamp(2.f+Owner->Speed/6000.f,2.f,7.f));
    if(Active&&FApp::CanEverRender())UpdatePanel(Owner);
}
}
