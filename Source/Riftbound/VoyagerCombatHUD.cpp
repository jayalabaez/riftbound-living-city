#include "VoyagerHUD.h"
#include "VoyagerShip.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "VoyagerGear.h"
#include "VoyagerMissileRack.h"
#include "VoyagerAerobatics.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"

// One alert for all flight views. The incoming round has priority over
// any new lock. The dial points towards it in the pilot's current view.
void AVoyagerHUD::DrawMissileWarning(AVoyagerController* PC,AVoyagerShip* Ship,float Scale)
{
    const auto& Rack=*Ship->Missiles;
    const auto* Missile=Rack.Incoming();
    const AActor* Source=Missile?static_cast<const AActor*>(Missile):Rack.LockSource();
    const float Strength=FMath::Clamp(Rack.EnemyLockFraction(),0.f,1.f);
    if(!Missile&&Strength<=0)return;
    const FLinearColor Alert=Missile?FLinearColor(1.f,.21f,.11f):FLinearColor(1.f,.67f,.19f);
    const FLinearColor White(.95f,.98f,1.f),Ink(.016f,.017f,.028f,.96f);
    const float X=Canvas->SizeX*.5f/Scale;
    auto Box=[&](float L,float T,float Width,float Height,FLinearColor Color)
    {DrawRect(Color,(X+L)*Scale,T*Scale,Width*Scale,Height*Scale);};
    auto Label=[&](const FString& Value,float Left,float Top,float Size,FLinearColor Tint)
    {DrawText(Value,Tint,(X+Left)*Scale,Top*Scale,GEngine->GetMediumFont(),Size*Scale);};
    Box(-253,24,506,96,Ink);
    Box(-253,24,506,3,Alert);
    Box(-163,39,1,66,FLinearColor(.23f,.29f,.34f));
    Label(Missile?TEXT("MISSILE INBOUND"):TEXT("ENEMY LOCK"),-144,38,1.34f,Alert);

    // Keep the call to action honest while walking, using the map or
    // recovering from an evasive maneuver.
    const bool Flares=Ship->IsInterceptor()&&Rack.FlareReadyIn()<=0;
    const bool Roll=Ship->IsInterceptor()&&!Ship->InFreeLook()&&Ship->ManeuverReadyIn()<=0&&
        Ship->SurfaceAltitude()>=VoyagerAerobatics::Settings().EntryHeight;
    const TCHAR* Prompt=PC->bNavigationOpen?TEXT("M   RETURN TO FLIGHT"):
        Ship->WalkingDeck()?TEXT("G   RETURN TO HELM"):
        Flares&&Roll?TEXT("F   FLARES     /     Z OR X   ROLL"):
        Flares?TEXT("F   RELEASE FLARES"):Roll?TEXT("Z OR X   ROLL TO EVADE"):
        Ship->ManeuverKind()?TEXT("EVASIVE MANEUVER"):Ship->InFreeLook()?TEXT("RELEASE ALT   /   STEER AWAY"):
        TEXT("SHIFT + W   BOOST AWAY");
    Label(Prompt,-144,77,1.02f,White);
    if(!Missile)
    {
        Label(FString::Printf(TEXT("%d%%"),FMath::FloorToInt(100*Strength)),149,43,1.02f,Alert);
        Box(-144,107,371,4,FLinearColor(.18f,.21f,.25f));
        Box(-144,107,371*Strength,4,Alert);
    }
    if(!IsValid(Source))return;
    const FVector Offset=Source->GetActorLocation()-Ship->GetActorLocation();
    if(Missile)Label(FString::Printf(TEXT("%.0f m"),Offset.Size()*.01),148,43,1.02f,White);
    FVector Eye;
    FRotator Look;
    PC->GetPlayerViewPoint(Eye,Look);
    const FVector Relative=Look.UnrotateVector(Offset.GetSafeNormal());
    const FVector2D Centre(X-207,71);
    auto Mark=[&](FVector2D A,FVector2D B,FLinearColor Color,float Thickness)
    {
        A=(A+Centre)*Scale;B=(B+Centre)*Scale;
        DrawLine(A.X,A.Y,B.X,B.Y,Color,Thickness*Scale);
    };
    for(int I=0;I<12;++I)
    {
        const float Angle=I*(UE_PI/6.f);
        const FVector2D Radial(FMath::Cos(Angle),FMath::Sin(Angle));
        Mark(Radial*31,Radial*(I%3?34:38),FLinearColor(.35f,.43f,.51f),1.6f);
    }
    const bool Aft=Relative.X<0;
    Label(Aft?TEXT("AFT"):TEXT("FWD"),Aft?-219:-222,63,.8f,White);
    FVector2D Dir(Relative.Y,-Relative.Z);
    if(Dir.SizeSquared()<.0064)Dir=FVector2D(0,Aft?1:-1);
    else Dir.Normalize();
    const FVector2D Perp(-Dir.Y,Dir.X);
    for(double Side:{-1.,1.})Mark(Dir*36,Dir*23+Perp*Side*9,Alert,3.5f);
}

// Both pilot views use the same projection and the same confirmed track. Keep
// the centre and the lower part of the chase view clear for attitude cues.
void AVoyagerHUD::DrawDogfight(AVoyagerController* PC,AVoyagerShip* Ship,float Scale,int32 System)
{
    const float W=Canvas->SizeX/Scale,H=Canvas->SizeY/Scale,X=W*.5f,Y=H*.5f;
    const FLinearColor Paper(.88f,.96f,1.f),Dim(.45f,.66f,.75f),Aqua(.18f,1.f,.82f);
    const FLinearColor Amber(1.f,.66f,.19f),Red(1.f,.19f,.085f),Ink(.005f,.014f,.028f,.84f);
    auto Box=[&](float L,float T,float Width,float Height,FLinearColor Tint)
    {DrawRect(Tint,L*Scale,T*Scale,Width*Scale,Height*Scale);};
    auto Line=[&](float A,float B,float C,float D,FLinearColor Tint,float Thickness=1.6f)
    {DrawLine(A*Scale,B*Scale,C*Scale,D*Scale,Tint,Thickness*Scale);};
    auto Text=[&](const FString& Label,float A,float B,float Size,FLinearColor Tint,bool Center=false)
    {
        float TW=0,TH=0;
        if(Center)GetTextSize(Label,TW,TH,GEngine->GetMediumFont(),Size*Scale);
        const float Left=A*Scale-TW*.5f;
        DrawText(Label,FLinearColor(0,0,0,.85f),Left+1,B*Scale+2,GEngine->GetMediumFont(),Size*Scale);
        DrawText(Label,Tint,Left,B*Scale,GEngine->GetMediumFont(),Size*Scale);
    };
    auto Meter=[&](float A,float B,float Width,float Fraction,FLinearColor Tint)
    {
        Box(A,B,Width,4,FLinearColor(.11f,.20f,.26f));
        Box(A,B,Width*FMath::Clamp(Fraction,0.f,1.f),4,Tint);
    };
    const auto& Rack=*Ship->Missiles;
    const bool Incoming=Rack.Incoming()!=nullptr||Rack.EnemyLockFraction()>0;
    const auto* Contact=Rack.Target();
    const float Lock=Rack.LockFraction();
    const bool Ready=Lock>=1;
    const float Reload=Rack.ReadyIn();
    const uint8 Move=Ship->ManeuverKind();
    bool UnderFire=false;
    int32 Count=0;
    const FVector Position=Ship->GetActorLocation();
    FVector View;
    FRotator Look;
    PC->GetPlayerViewPoint(View,Look);
    const FVector Right=Look.Quaternion().GetRightVector(),Up=Look.Quaternion().GetUpVector();
    auto Bracket=[&](const AActor& Enemy,bool Danger,bool Selected)
    {
        const FVector ToEnemy=Enemy.GetActorLocation()-Position;
        const double Range=ToEnemy.Size()*.01;
        const FLinearColor Color=Selected?(Ready?Aqua:Amber):Danger?Red:FLinearColor(1.f,.54f,.34f);
        FVector2D Screen=FVector2D::ZeroVector;
        const bool InFront=PC->ProjectWorldLocationToScreen(Enemy.GetActorLocation(),Screen,true);
        const float U=Screen.X/Scale,V=Screen.Y/Scale;
        const float Radius=FMath::Clamp(float(6900./FMath::Max(1.,Range)),24.f,72.f)+(Selected?10*(1-Lock):0);
        if(!InFront||U<Radius+40||U>W-Radius-40||V<170+Radius||V>H-145-Radius)
        {
            // Off-screen arrows are expressed in camera space, even mid-roll.
            const FVector Bearing=Enemy.GetActorLocation()-View;
            FVector2D Dir(Bearing.Dot(Right),-Bearing.Dot(Up));
            if(!Dir.Normalize())Dir={0.,1.};
            const FVector2D Tip(X+Dir.X*330,Y+Dir.Y*212);
            for(double S:{-1.,1.})
            {
                const FVector2D End=Tip-Dir*16+FVector2D(-Dir.Y,Dir.X)*(S*8);
                Line(Tip.X,Tip.Y,End.X,End.Y,Color,2.4f);
            }
            return;
        }
        for(float I:{-1.f,1.f})for(float J:{-1.f,1.f})
        {
            const float A=U+I*Radius,B=V+J*Radius;
            Line(A,B,A-I*10,B,Color);
            Line(A,B,A,B-J*10,Color);
        }
        if(Selected)
        {
            constexpr int Segments=32;
            for(int I=0;I<Segments;++I)
            {
                const float A=2.f*UE_PI*I/Segments-UE_PI*.5f;
                const float R=Radius+7.f;
                const float B=A+.14f;
                Line(U+R*FMath::Cos(A),V+R*FMath::Sin(A),U+R*FMath::Cos(B),V+R*FMath::Sin(B),
                    I<Lock*Segments?Color:FLinearColor(.39f,.53f,.59f,.38f),2.5f);
            }
            Text(Ready?TEXT("Q   FIRE"):TEXT("TRACKING"),U,V-Radius-35,1.01f,Color,true);
        }
        Text(FString::Printf(TEXT("%.0f m"),Range),U,V+Radius+12,.87f,Color,true);
    };
    for(TActorIterator<AVoyagerPirate> It(GetWorld());It;++It)
    {
        if(It->Hull<=0||FVector::DistSquared(Position,It->GetActorLocation())>FMath::Square(300000.))continue;
        ++Count;
        UnderFire|=It->IsPainting(Ship);
        if(Contact!=*It)Bracket(**It,It->IsPainting(Ship),false);
    }
    if(Contact)Bracket(*Contact,false,true);
    const FLinearColor Sight=Ship->HitFeedback>0?Amber:Paper;
    for(float S:{-1.f,1.f})
    {
        Line(X+6*S,Y,X+14*S,Y,Sight);
        Line(X,Y+6*S,X,Y+14*S,Sight);
    }
    Box(X-1,Y-1,2,2,Sight);
    const auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
    const FString Mode=Count?FString::Printf(TEXT("CORSAIRS    /    %02d"),Count):TEXT("INTERCEPT");
    const FString Weapon=Reload>0?FString::Printf(TEXT("RELOAD  %.1f s"),Reload):
        Move?TEXT("MANEUVERING"):Ready?TEXT("LOCKED"):Contact?TEXT("ACQUIRING"):TEXT("AIM AT HOSTILE");
    const bool Cockpit=Ship->Inside();
    if(Cockpit)
    {
        // Keep health and the lock state visible even on the systems page.
        // The instrument cluster carries the detailed weapon and flare data.
        Box(16,14,202,30,Ink);
        Text(FString::Printf(TEXT("HULL %.0f   /   SHIELD %.0f"),Ship->Hull,Ship->Shield),
             117,21,.94f,Ship->Hull<35?Red:Paper,true);
        Box(W-206,14,190,30,Ink);
        Text(TEXT("Q   /   ")+Weapon,W-111,21,.94f,Ready?Aqua:Paper,true);
        Meter(W-206,44,190,Reload>0?1-Reload/VoyagerGear::Settings().Seeker.ReloadSeconds:Lock,Ready?Aqua:Amber);
    }
    else
    {
        Box(30,26,272,101,Ink);
        Box(30,26,3,101,Ship->Hull<35?Red:Aqua);
        Text(TEXT("PEREGRINE    /    04"),48,36,.97f,Dim);
        Text(FString::Printf(TEXT("SHIELD   %03d"),FMath::CeilToInt(Ship->Shield)),48,64,.91f,Aqua);
        Meter(162,72,118,Ship->Shield*.01f,Aqua);
        Text(FString::Printf(TEXT("HULL      %03d"),FMath::CeilToInt(Ship->Hull)),48,93,.91f,Paper);
        Meter(162,101,118,Ship->Hull*.01f,Ship->Hull<35?Red:Paper);
        Box(W-302,26,272,101,Ink);
        Box(W-33,26,3,101,Ready?Aqua:Amber);
        Text(TEXT("Q    /    GUIDED MISSILE"),W-282,36,.97f,Dim);
        Text(Weapon,W-282,63,1.16f,Ready?Aqua:Paper);
        Meter(W-282,103,231,Reload>0?1-Reload/VoyagerGear::Settings().Seeker.ReloadSeconds:Lock,Ready?Aqua:Amber);
    }
    if(!Incoming)
    {
        Box(X-170,26,340,65,Ink);
        Text(UnderFire?TEXT("BEAM CHARGING    /    EVADE"):Mode,X,35,1.09f,UnderFire?Red:Paper,true);
        Text(FString::Printf(TEXT("%.0f m/s     /     %.1f km ALT"),Ship->GetVelocity().Size()*.01,Ship->SurfaceAltitude()*.00001),
             X,65,.81f,Dim,true);
        if(PC->NoticeTime>0&&!PC->Notice.IsEmpty())Text(PC->Notice,X,104,.89f,Paper,true);
    }
    else
    {
        DrawMissileWarning(PC,Ship,Scale);
        if(UnderFire)
        {
            Box(X+264,48,205,48,Ink);
            Text(TEXT("BEAM CHARGING"),X+366,62,.97f,Red,true);
        }
    }
    if(PS&&PS->WantedStars)Text(FString::Printf(TEXT("WANTED   %d"),PS->WantedStars),48,136,.92f,Amber);
    if(Ship->DamageFeedback>0)
    {
        const FLinearColor Edge(1,.09f,.03f,FMath::Min(.9f,Ship->DamageFeedback*2.f));
        Box(0,0,W,5,Edge);Box(0,H-5,W,5,Edge);
        Box(0,0,5,H,Edge);Box(W-5,0,5,H,Edge);
    }
    if(Cockpit)
    {
        if(Ship->InFreeLook())
        {
            Box(X-195,H-40,390,27,Ink);
            Text(Ship->InteriorPrompt(),X,H-34,.93f,Aqua,true);
        }
        return;
    }
    const float Cooldown=Ship->ManeuverReadyIn();
    const FString Action=Ship->InFreeLook()?TEXT("RELEASE ALT   /   STEER"):
        Move==VoyagerAerobatics::Loop?TEXT("VERTICAL LOOP"):
        Move==VoyagerAerobatics::Left?TEXT("ROLL LEFT"):Move==VoyagerAerobatics::Right?TEXT("ROLL RIGHT"):
        Cooldown>0?FString::Printf(TEXT("RECOVERING   %.1f s"),Cooldown):TEXT("Z / X   ROLL       C   LOOP");
    Box(30,H-98,360,70,Ink);
    Text(Action,48,H-87,1.02f,Cooldown?Amber:Aqua);
    Text(Ship->InFreeLook()?TEXT("LMB   USE COCKPIT CONSOLE"):TEXT("LMB  LASERS      RMB  BLAST      Q  MISSILE"),48,H-55,.79f,Paper);
    Box(W-390,H-98,360,70,Ink);
    const float FlareWait=Rack.FlareReadyIn();
    const bool Released=Rack.FlaresActive();
    const FString FlareStatus=Released?TEXT("DEPLOYED"):FlareWait>0?
        FString::Printf(TEXT("%.1f s"),FlareWait):TEXT("READY");
    Text(TEXT("F    FLARES"),W-371,H-87,1.02f,Paper);
    Text(FlareStatus,W-180,H-87,1.02f,Released||FlareWait<=0?Aqua:Amber);
    const bool Orbit=Ship->SurfaceAltitude()>=Voyager::AtmosphereHeight;
    const FString Flight=Incoming?FString::Printf(TEXT("SHIFT   BOOST     /     %.0f m/s"),Ship->GetVelocity().Size()*.01):
        Orbit?TEXT("SHIFT   BOOST     J   ")+Voyager::PlanetName(System,Ship->TargetPlanet).ToUpper():
        FString(TEXT("SPACE   CLIMB      CTRL   DESCEND"));
    Text(Flight,W-371,H-55,.81f,Paper);
}
