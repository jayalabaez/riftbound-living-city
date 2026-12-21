#include "VoyagerCockpit.h"
#include "VoyagerShip.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerMissileRack.h"
#include "VoyagerCosmos.h"
#include "VoyagerHollowSite.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/Font.h"
#include "VoyagerAerobatics.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"

namespace VoyagerDeck::Helm
{
namespace Dial
{
const FLinearColor Void(.004f,.009f,.016f),Face(.012f,.027f,.042f),Muted(.30f,.46f,.55f);
const FLinearColor White(.84f,.94f,1),Danger(1,.106f,.055f),Gold(1,.51f,.11f);
const FLinearColor Accent[]={{.049f,.85f,.66f},{1,.51f,.12f},{.21f,.64f,1},{1,.30f,.089f}};
static_assert(UE_ARRAY_COUNT(Accent)==AVoyagerShip::ModelCount);

FString Speed(double Metres)
{
    if(FMath::Abs(Metres)>=1000.)return FString::Printf(TEXT("%.1f KM/S"),Metres*.001);
    return FString::Printf(TEXT("%.0f M/S"),Metres);
}
FString Range(double Cm)
{
    if(FMath::Abs(Cm)<Voyager::CentimetersPerKm)return FString::Printf(TEXT("%.0f M"),Cm*.01);
    return FString::Printf(TEXT("%.1f KM"),Cm/Voyager::CentimetersPerKm);
}
FString Cooldown(float Seconds)
{
    return Seconds>0?FString::Printf(TEXT("%.1f S"),Seconds):TEXT("READY");
}

// One read-only sample per refresh. Resolve the actual course before computing
// the body-relative bearing. Planet ranges end at the reference sphere.
struct FSample
{
    FString Target,Local,Flight,Distance;
    FVector Aim,Up;
    double Velocity,Climb,Clearance,Air;
    int32 Nearest;
    FSample(const AVoyagerShip& Ship,int32 System)
    {
        const FVector P=Ship.GetActorLocation();
        Nearest=Ship.NearestPlanetIndex();
        const FVector Normal=Voyager::SurfaceNormal(System,Nearest,P);
        Up=Ship.GetActorQuat().UnrotateVector(Normal);
        Clearance=FMath::Max(0.,Voyager::FlightAltitude(System,Nearest,P));
        Velocity=Ship.GetVelocity().Size()*.01;
        Climb=Ship.GetVelocity().Dot(Normal)*.01;
        Air=Voyager::AtmosphereDensity(Clearance);
        Local=Voyager::PlanetName(System,Nearest).ToUpper();
        Flight=Ship.bLanded?TEXT("PARKED"):Ship.bCruising?TEXT("AUTO"):
            Clearance<Voyager::AtmosphereHeight?TEXT("ATMO"):TEXT("SPACE");
        FVector Goal;
        double Radius=0;
        if(Ship.HollowCourse())
        {
            const bool Dock=Ship.HollowDocking();
            Target=Dock?TEXT("LUMEN REACH"):TEXT("VESPER");
            Goal=Dock?VoyagerHollow::Berth:VoyagerHollow::Approach;
        }
        else if(Ship.WormholeCourse(System))
        {
            const bool Reverse=Ship.ReturnCourse(System);
            Target=Reverse?TEXT("RETURN"):TEXT("OUTBOUND");
            Goal=Reverse?VoyagerCosmos::ReturnCenter(System):VoyagerCosmos::AnomalyCenter(System);
        }
        else
        {
            Target=Voyager::PlanetName(System,Ship.TargetPlanet).ToUpper();
            Goal=Voyager::PlanetCenter(System,Ship.TargetPlanet);
            Radius=Voyager::PlanetRadius(System,Ship.TargetPlanet);
        }
        Distance=Radius>0&&Ship.TargetPlanet==Nearest&&Ship.bLanded
            ?TEXT("LOCAL"):Range(FMath::Max(0.,(Goal-P).Size()-Radius));
        Aim=Ship.GetActorQuat().UnrotateVector((Goal-P).GetSafeNormal());
    }
};

struct FPanel
{
    FCanvas& Batch;
    FIntRect Bounds;
    FLinearColor Tone;
    double W()const{return Bounds.Width();}
    double H()const{return Bounds.Height();}
    double Mid()const{return W()*.5;}
    FVector2D Pt(double X,double Y)const{return {Bounds.Min.X+X,Bounds.Min.Y+Y};}
    void Rect(double X,double Y,double DX,double DY,FLinearColor Tint)
    {
        if(DX>0&&DY>0)Batch.DrawTile(Bounds.Min.X+X,Bounds.Min.Y+Y,DX,DY,0,0,1,1,Tint,nullptr,false);
    }
    void Line(FVector2D A,FVector2D B,double Weight,FLinearColor Tint)
    {
        FCanvasLineItem Stroke(Pt(A.X,A.Y),Pt(B.X,B.Y));
        Stroke.LineThickness=Weight;
        Stroke.SetColor(Tint);
        Batch.DrawItem(Stroke);
    }
    void Label(const FString& Text,double X,double Y,double HeightPx,double Limit,FLinearColor Tint)
    {
        // Use two cached sizes at atlas resolution. Enlarging the HUD
        // bitmap font here softens even the large speed digits.
        // FCanvas requires an actual UFont backing the Slate style.
        // Use the same engine-owned runtime font as the pilot HUD.
        const FSlateFontInfo Font(GEngine->GetLargeFont(),HeightPx>=55?46.f:26.f,TEXT("Bold"));
        const auto Measure=FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
        const FVector2D Size=Measure->Measure(FStringView(Text),Font);
        if(Size.X<=0||Size.Y<=0)return;
        const double Scale=FMath::Min(HeightPx/Size.Y,Limit/Size.X);
        FCanvasTextStringViewItem Glyphs(Pt(X,Y)-Size*(Scale*.5),FStringView(Text),Font,Tint);
        Glyphs.Scale=FVector2D(Scale,Scale);
        Batch.DrawItem(Glyphs);
    }
    void Header(const FString& Text)
    {
        Rect(0,0,W(),H(),Face);
        Rect(14,49,W()-28,2,Muted*.44f);
        Rect(14,16,8,23,Tone);
        Label(Text,Mid(),26,39,W()-65,Tone);
    }
    void Row(const FString& Legend,const FString& Value,double Y,FLinearColor Ink)
    {
        Label(Legend,.229*W(),Y,36,.39*W(),Muted);
        Label(Value,.712*W(),Y,45,.49*W(),Ink);
    }
    void Meter(double X,double Y,double Span,double Fraction,FLinearColor Ink)
    {
        Rect(X,Y,Span,9,Muted*.29f);
        Rect(X,Y,Span*FMath::Clamp(Fraction,0.,1.),9,Ink);
        for(int I=1;I<10;++I)Rect(X+I*Span*.1-2,Y,4,9,Face);
    }
    static FVector2D Axis(double Angle){return {FMath::Sin(Angle),-FMath::Cos(Angle)};}

    // Ring and needle follow local roll and pitch. The reference plane
    // belongs to the nearest planet and is undefined at a vertical attitude.
    void Horizon(const FSample& S,double X,double Y,double R)
    {
        const FVector2D C(X,Y);
        const double Tilt=FMath::Atan2(S.Up.Y,S.Up.Z);
        const double Pitch=FMath::Asin(FMath::Clamp(S.Up.X,-1.,1.));
        for(int I=0;I<36;++I)
        {
            const FVector2D Direction=Axis(UE_TWO_PI*I/36.);
            Line(C+Direction*(R-(I%3?5.:12.)),C+Direction*R,I%3?2.:4.,I%3?Muted:White);
        }
        if(FMath::Abs(S.Up.X)<.999)
        {
            const FVector2D Tangent=Axis(Tilt+UE_HALF_PI);
            const FVector2D Centre=C-Axis(Tilt)*FMath::Clamp(Pitch*R,-R*.49,R*.49);
            Line(Centre-Tangent*R*.65,Centre+Tangent*R*.65,5,Tone);
            for(double Side:{-1.,1.})
            {
                const FVector2D Tick=Centre+Axis(Tilt)*R*.19*Side;
                Line(Tick-Tangent*R*.25,Tick+Tangent*R*.25,3,Muted);
            }
        }
        Line(C-FVector2D(R*.38,0),C-FVector2D(8,0),5,Gold);
        Line(C+FVector2D(8,0),C+FVector2D(R*.38,0),5,Gold);
        Rect(X-3,Y-3,6,6,White);
    }
    void Navigation(const FSample& S)
    {
        Header(S.Flight+TEXT("    /    ")+S.Target);
        // Project the complete bearing circle, including targets behind us.
        const FVector2D C(105,145);
        const double Heading=FMath::Atan2(S.Aim.Y,S.Aim.X);
        for(int I=0;I<24;++I)
        {
            const auto V=Axis(I*UE_TWO_PI/24.);
            Line(C+V*(I%3?65.:57.),C+V*73.,I%3?3:5,I%3?Muted:White);
        }
        // Directly above or below, azimuth is undefined. Use a vertical
        // cue instead of amplifying small attitude errors into full turns.
        if(S.Aim.SizeSquared2D()<.001)
        {
            const double Down=S.Aim.Z<0?1.:-1.;
            for(double Step:{-9.,19.})
            {
                const FVector2D Tip=C+FVector2D(0,(Step+9.)*Down);
                for(double Side:{-1.,1.})Line(Tip,Tip+FVector2D(Side*28.,-19.*Down),6,Tone);
            }
        }
        else
        {
            const FVector2D U=Axis(Heading),V(-U.Y,U.X);
            const FVector2D Tip=C+U*51.;
            Line(C-U*32.,Tip,6,Tone);
            Line(Tip,Tip-U*22.+V*15.,6,Tone);
            Line(Tip,Tip-U*22.-V*15.,6,Tone);
        }
        const double X=(W()+185)*.5;
        Label(S.Distance,X,108,64,W()-216,White);
        const FString Elev=FString::Printf(TEXT("EL  %+.0f DEG"),FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(S.Aim.Z,-1.,1.))));
        Label(Elev,X,179,40,W()-216,Muted);
    }
    void Vital(const AVoyagerShip& Ship)
    {
        Header(TEXT("INTEGRITY"));
        for(int I=0;I<2;++I)
        {
            const double HP=I?Ship.Hull:Ship.Shield;
            const double Y=87+86*I;
            Row(I?TEXT("HULL"):TEXT("SHIELD"),FString::Printf(TEXT("%.0f %%"),HP),Y,White);
            Meter(24,Y+32,W()-48,HP*.01,HP<35?Danger:I?White:Tone);
        }
    }
    void Motion(const FSample& S)
    {
        Header(TEXT("VELOCITY"));
        Label(Speed(S.Velocity),Mid(),108,80,W()-42,White);
        Row(TEXT("CLIMB"),Speed(S.Climb),191,S.Climb<0?Gold:Tone);
    }
    void Profile(const FSample& S)
    {
        Header(S.Local);
        Horizon(S,100,145,79);
        Label(Range(S.Clearance),(W()+172)*.5,116,49,W()-192,White);
        Label(TEXT("ALTITUDE"),(W()+172)*.5,172,36,W()-192,Muted);
    }
};
}

namespace Dial
{
void Flight(FPanel& P,int Index,const AVoyagerShip& Ship,const FSample& S)
{
    const auto Model=Ship.Model;
    if(Index==0)
    {
        if(Model==0)P.Profile(S);
        if(Model==1)P.Motion(S);
        if(Model==2)P.Vital(Ship);
        if(Model==3)
        {
            P.Header(TEXT("COUNTERMEASURES"));
            const auto* Rack=Ship.Missiles.Get();
            const bool Incoming=Rack&&Rack->Incoming();
            const float Lock=Rack?Rack->EnemyLockFraction():0;
            P.Label(Incoming?TEXT("INBOUND"):Lock>0?TEXT("TRACKED"):TEXT("CLEAR"),P.Mid(),98,55,P.W()-36,Incoming||Lock>0?Danger:White);
            P.Meter(28,139,P.W()-56,Lock,Danger);
            const FString Flare=!Rack?TEXT("--"):Ship.bLanded||Ship.bCruising?TEXT("SAFE"):
                Rack->FlaresActive()?TEXT("ACTIVE"):Cooldown(Rack->FlareReadyIn());
            P.Row(TEXT("FLARE"),Flare,191,P.Tone);
        }
    }
    if(Index==1)
    {
        if(Model==0||Model==1)P.Navigation(S);
        if(Model==2)
        {
            P.Header(TEXT("SWIFT    /    ")+S.Flight);
            P.Label(Speed(S.Velocity),P.Mid(),106,83,P.W()-36,White);
            P.Row(TEXT("TARGET"),S.Target,191,P.Tone);
        }
        if(Model==3)
        {
            const auto* Rack=Ship.Missiles.Get();
            const double Lock=Rack?Rack->LockFraction():0.;
            P.Header(TEXT("PEREGRINE    /    ")+S.Flight);
            P.Horizon(S,112,144,78);
            const FString Status=Lock>=1.?TEXT("LOCKED"):Lock>0?TEXT("TRACKING"):TEXT("NO LOCK");
            P.Label(Status,407,104,58,360,Lock>0?P.Tone:White);
            P.Meter(229,139,354,Lock,P.Tone);
            P.Label(Speed(S.Velocity),407,189,46,359,White);
        }
    }
    if(Index==2)
    {
        if(Model==0)P.Motion(S);
        if(Model==1)P.Vital(Ship);
        if(Model==2)P.Profile(S);
        if(Model==3)
        {
            P.Header(TEXT("WEAPONS"));
            const bool Safe=Ship.bLanded||Ship.bCruising;
            const FString Seeker=!Ship.Missiles?TEXT("--"):Safe||Ship.ManeuverKind()?TEXT("SAFE"):
                Cooldown(Ship.Missiles->ReadyIn());
            const FString Roll=Safe?TEXT("SAFE"):Ship.ManeuverKind()?TEXT("ACTIVE"):
                S.Clearance<VoyagerAerobatics::Settings().EntryHeight?TEXT("LOW ALT"):Cooldown(Ship.ManeuverReadyIn());
            P.Row(TEXT("BLAST"),Ship.bLanded?TEXT("SAFE"):Cooldown(Ship.BlasterReadyIn()),91,White);
            P.Row(TEXT("SEEKER"),Seeker,149,White);
            P.Row(TEXT("ROLL"),Roll,207,P.Tone);
        }
    }
}

void Systems(FPanel& P,int Index,const AVoyagerShip& Ship,const FSample& S)
{
    if(Index==0){P.Vital(Ship);return;}
    if(Index==1)
    {
        if(Ship.Model>=2){P.Navigation(S);return;}
        P.Header(S.Local+TEXT("    /    APPROACH"));
        P.Row(TEXT("ALT"),Range(S.Clearance),89,White);
        P.Row(TEXT("CLIMB"),Speed(S.Climb),145,White);
        P.Row(TEXT("AIR"),FString::Printf(TEXT("%.1f %%"),S.Air*100.),204,P.Tone);
        return;
    }
    if(Ship.IsInterceptor()){P.Profile(S);return;}
    const auto* PS=Ship.GetPlayerState<AVoyagerPlayerState>();
    P.Header(Ship.LongShip()?TEXT("PROVISIONS"):Ship.Model==2?TEXT("MANIFEST"):TEXT("EXPEDITION"));
    if(!PS){P.Label(TEXT("NO LINK"),P.Mid(),143,45,380,Muted);return;}
    auto Qty=[&](EVoyagerItem Item){return FString::FromInt(PS->ItemCount(Item));};
    if(Ship.LongShip())
    {
        P.Row(TEXT("FOOD"),Qty(EVoyagerItem::CookedMeat),89,White);
        P.Row(TEXT("RAW"),Qty(EVoyagerItem::RawMeat),145,White);
        P.Row(TEXT("MEDKIT"),Qty(EVoyagerItem::Medkit),204,P.Tone);
    }
    else
    {
        P.Row(TEXT("ORE"),FString::FromInt(PS->Minerals),89,White);
        P.Row(TEXT("CELLS"),Qty(EVoyagerItem::EnergyCell),145,White);
        if(Ship.Model==2)P.Row(TEXT("FOOD"),Qty(EVoyagerItem::CookedMeat),204,P.Tone);
        else P.Row(TEXT("FINDS"),FString::FromInt(PS->Discoveries),204,P.Tone);
    }
}
void Draw(FCanvas& Canvas,const AVoyagerShip& Ship,const FDeck& Deck,int32 System)
{
    const uint8 Model=Deck.Model;
    const FSample S(Ship,System);
    Canvas.DrawTile(0,0,Width,Height,0,0,1,1,Void,nullptr,false);
    for(int32 I=0;I<Displays;++I)
    {
        FPanel Plate{Canvas,Instrument(Model,I).Pixels,Accent[Model]};
        if(Deck.Page)Systems(Plate,I,Ship,S);
        else Flight(Plate,I,Ship,S);
    }
    const TCHAR* Labels[]={Ship.bCruising?TEXT("AUTO"):TEXT("TARGET"),Ship.bCruising?TEXT("CANCEL"):TEXT("CRUISE"),TEXT("CHASE"),
                           TEXT("MAP"),Deck.Page?TEXT("FLIGHT"):TEXT("SYS"),Deck.bDim?TEXT("BRT"):TEXT("DIM")};
    for(int32 I=0;I<Keys;++I)
    {
        FPanel P{Canvas,Switch(Model,I).Pixels,Accent[Model]};
        const bool Selected=Deck.Hover==I,Hit=Deck.Pressed==I;
        const bool Lit=(I==4&&Deck.Page)||(I==1&&Ship.bCruising)||(I==5&&Deck.bDim);
        const auto Hue=Hit?White:Selected||Lit?P.Tone:Face;
        P.Rect(0,0,P.W(),P.H(),Hue);
        P.Rect(0,0,P.W(),6,Hit||Selected||Lit?White:P.Tone*.68f);
        P.Label(Labels[I],P.Mid(),P.H()*.51,52,P.W()-25,Hit||Selected||Lit?Void:White);
    }
}
}
}

void VoyagerDeck::FDeck::UpdatePanel(AVoyagerShip* Owner)
{
    if(!GEngine||!FSlateApplication::IsInitialized()||Model>=AVoyagerShip::ModelCount)return;
    const auto* State=Owner->GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    if(!Screen.IsValid())
    {
        if(bDisplayFailed)return;
        Helm::MakeDisplay(*this,Owner);
        if(!Screen.IsValid())
        {
            bDisplayFailed=true;
            UE_LOG(LogTemp,Warning,TEXT("Voyager display unavailable for model %d. Using pilot HUD."),Model);
            return;
        }
    }
    if(!Display.IsValid()||!DisplayMaterial.IsValid())return;
    DisplayMaterial->SetScalarParameterValue(TEXT("Brightness"),bDim?.42f:1.55f);
    auto* Resource=Display->GameThread_GetRenderTargetResource();
    if(!Resource)return;
    FCanvas Canvas(Resource,nullptr,Owner->GetWorld(),Owner->GetWorld()->GetFeatureLevel(),FCanvas::CDM_DeferDrawing);
    Helm::Dial::Draw(Canvas,*Owner,*this,State->SystemSeed);
    Canvas.Flush_GameThread();
}
