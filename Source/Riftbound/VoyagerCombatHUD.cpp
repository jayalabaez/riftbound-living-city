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
        if(!InFront||U<55||U>W-55||V<136||V>H-102)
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
        const float Radius=FMath::Clamp(float(6900./FMath::Max(1.,Range)),24.f,72.f)+(Selected?10*(1-Lock):0);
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
    const FString Weapon=Reload>0?FString::Printf(TEXT("RELOAD  %.1f s"),Reload):
        Move?TEXT("MANEUVERING"):Ready?TEXT("LOCKED"):Contact?TEXT("ACQUIRING"):TEXT("AIM AT HOSTILE");
    Text(Weapon,W-282,63,1.16f,Ready?Aqua:Paper);
    Meter(W-282,103,231,Reload>0?1-Reload/VoyagerGear::Settings().Seeker.ReloadSeconds:Lock,Ready?Aqua:Amber);
    Box(X-170,26,340,65,Ink);
    Text(UnderFire?TEXT("BEAM CHARGING    /    EVADE"):Mode,X,35,1.09f,UnderFire?Red:Paper,true);
    Text(FString::Printf(TEXT("%.0f m/s     /     %.1f km ALT"),Ship->GetVelocity().Size()*.01,Ship->SurfaceAltitude()*.00001),
         X,65,.81f,Dim,true);
    if(PS&&PS->WantedStars)Text(FString::Printf(TEXT("WANTED   %d"),PS->WantedStars),48,136,.92f,Amber);
    if(PC->NoticeTime>0&&!PC->Notice.IsEmpty())Text(PC->Notice,X,104,.89f,Paper,true);
    if(Ship->DamageFeedback>0)
    {
        const FLinearColor Edge(1,.09f,.03f,FMath::Min(.9f,Ship->DamageFeedback*2.f));
        Box(0,0,W,5,Edge);Box(0,H-5,W,5,Edge);
        Box(0,0,5,H,Edge);Box(W-5,0,5,H,Edge);
    }
    const float Cooldown=Ship->ManeuverReadyIn();
    const FString Action=Move==VoyagerAerobatics::Loop?TEXT("VERTICAL LOOP"):
        Move==VoyagerAerobatics::Left?TEXT("ROLL LEFT"):Move==VoyagerAerobatics::Right?TEXT("ROLL RIGHT"):
        Cooldown>0?FString::Printf(TEXT("RECOVERING   %.1f s"),Cooldown):TEXT("Z / X   ROLL       C   LOOP");
    Box(30,H-98,360,70,Ink);
    Text(Action,48,H-87,1.02f,Cooldown?Amber:Aqua);
    Text(TEXT("LMB  LASERS      RMB  BLAST      Q  MISSILE"),48,H-55,.79f,Paper);
    Box(W-390,H-98,360,70,Ink);
    const bool Orbit=Ship->SurfaceAltitude()>=Voyager::AtmosphereHeight;
    Text(Ship->InDogfight()?TEXT("SHIFT   BREAK AWAY"):TEXT("SHIFT   BOOST"),W-371,H-87,1.02f,Aqua);
    Text(Orbit?TEXT("J   CRUISE    /    ")+Voyager::PlanetName(System,Ship->TargetPlanet).ToUpper():FString(TEXT("SPACE   CLIMB      CTRL   DESCEND")),W-371,H-55,.81f,Paper);
}
