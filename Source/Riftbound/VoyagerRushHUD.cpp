// The race lives entirely in the ship's instruments. Gate planes use the same
// double-precision world positions as the authority, including in cockpit view.
#include "VoyagerHUD.h"
#include "VoyagerCharacter.h"
#include "VoyagerRush.h"
#include "VoyagerShip.h"
#include "VoyagerMissileRack.h"
#include "CanvasItem.h"
#include "SceneView.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GlobalRenderResources.h"

namespace
{
    using FPoint = FVector2D;
    const FLinearColor Ice(.88f,.99f,1.f);
    const FLinearColor Aqua(.08f,1.f,.84f);
    const FLinearColor Gold(1.f,.63f,.13f);
    const FLinearColor Coral(1.f,.27f,.14f);
    const FLinearColor Glass(.005f,.015f,.029f,.88f);
    const FLinearColor Silver(.49f,.69f,.78f);

    FLinearColor Fade(FLinearColor C,float A)
    {
        C.A*=A;
        return C;
    }

    FString ClockText(int32 Ms)
    {
        Ms=FMath::Max(0,Ms);
        return FString::Printf(TEXT("%02d.%02d"),Ms/1000,Ms/10%100);
    }

    // Canvas lines are opaque. Pack all translucent rims, glows and chevrons
    // into one batch of white-texture triangles instead. No actor per gate.
    struct FRushGlass
    {
        UCanvas& Surface;
        const double HalfW,HalfH;
        FCanvasTriangleItem Batch{FCanvasUVTri(),GWhiteTexture};

        explicit FRushGlass(UCanvas& In)
            : Surface(In), HalfW(In.SizeX*.5), HalfH(In.SizeY*.5)
        {
            Batch.BlendMode=SE_BLEND_Translucent;
            Batch.TriangleList.Reset(1280);
        }

        bool Project(const FVector& P,FPoint& Out)const
        {
            if (!Surface.SceneView) return false;
            const FVector4 Clip=Surface.SceneView->WorldToScreen(P);
            if(Clip.W<150.)return false;
            Out={HalfW*(1.+Clip.X/Clip.W),HalfH*(1.-GProjectionSignY*Clip.Y/Clip.W)};
            return true;
        }

        void Triangle(FPoint A,FPoint B,FPoint C,FLinearColor CA,FLinearColor CB,FLinearColor CC)
        {
            FCanvasUVTri& T=Batch.TriangleList.AddDefaulted_GetRef();
            T.V0_Pos=A; T.V1_Pos=B; T.V2_Pos=C;
            T.V0_Color=CA; T.V1_Color=CB; T.V2_Color=CC;
        }
        void Strip(FPoint A,FPoint B,FPoint C,FPoint D,FLinearColor Front,FLinearColor Back)
        {
            Triangle(A,B,C,Front,Front,Back);
            Triangle(B,D,C,Front,Back,Back);
        }

        void Gate(const FVoyagerRushView& V,int32 I,float Scale,float Time,bool Return)
        {
            const int32 Ahead=I-V.Next;
            const FVector Origin=V.Gates[I];
            const FVector Side=V.Up.Cross(V.Forward).GetSafeNormal();
            const FVector Depth=V.Forward*(V.RadiusCm*.095);
            const FLinearColor Ring=Ahead?Silver:Return?Coral:Aqua;
            const int32 N=Ahead?32:80;
            const double Step=UE_TWO_PI/N;
            const int32 Index=FMath::FloorToInt(Time*16.f)%N;
            FPoint Centre(ForceInit);
            const bool Visible=Project(Origin,Centre);
            const float Shine=.88f+.12f*FMath::Sin(Time*4.5f);
            FPoint P(ForceInit),Q(ForceInit),T(ForceInit);
            bool HasP=false,HasQ=false,HasT=false;
            for(int32 J=0;J<=N;++J)
            {
                double Sin,Cos;
                FMath::SinCos(&Sin,&Cos,J*Step);
                const FVector Axis=Side*Cos+V.Up*Sin;
                const FVector Rim=Origin+Axis*V.RadiusCm;
                FPoint R(ForceInit),B(ForceInit),C(ForceInit);
                const bool HasR=Project(Rim,R);
                const bool HasB=!Ahead&&Project(Rim+Depth,B);
                const bool HasC=!Ahead&&Project(Origin+Axis*V.CoreCm,C);
                if(HasP&&HasR)
                {
                    const FPoint D=R-P;
                    FPoint Out(-D.Y,D.X);
                    if(Out.Normalize())
                    {
                        // Hold a readable minimum edge thickness at long range.
                        // The inside of the bright strip is the precise scoring edge.
                        const float Width=Ahead?1.6f*Scale:FMath::Clamp(float(D.Size())*.34f,3.f*Scale,9.f*Scale);
                        Out*=Width;
                        if(Ahead)
                        {
                            if(J%8!=0)
                            {
                                Strip(P-Out,R-Out,P+Out*2.,R+Out*2.,Fade(Glass,.55f/Ahead),Fade(Glass,.55f/Ahead));
                                Strip(P,R,P+Out,R+Out,Fade(Ring,.76f/Ahead),Fade(Ring,.76f/Ahead));
                            }
                        }
                        else
                        {
                            if(HasQ&&HasB)Strip(P,R,Q,B,Fade(Ring,.46f),Fade(Ring,.07f));
                            Strip(P,R,P-Out*2.,R-Out*2.,Fade(Ring,.31f),Fade(Ring,0));
                            Strip(P,R,P+Out*3.8,R+Out*3.8,Fade(Ring,.36f),Fade(Ring,0));
                            Strip(P-Out*.36,R-Out*.36,P+Out*1.5,R+Out*1.5,Fade(Glass,.94f),Fade(Glass,.87f));
                            if(J%10!=0)
                            {
                                Strip(P,R,P+Out,R+Out,Ice,Fade(Ring,Shine));
                                if((J+Index)%20<4)Strip(P+Out*1.8,R+Out*1.8,P+Out*2.3,R+Out*2.3,Ring,Ice);
                            }
                        }
                    }
                }
                if(HasT&&HasC&&J%10<8&&!Return)
                {
                    const FPoint Edge=C-T;
                    FPoint E(-Edge.Y,Edge.X);
                    if(E.Normalize())
                    {
                        E*=Scale*FMath::Clamp(1.5+Edge.Size()*.09,1.8,4.);
                        Strip(T-E,C-E,T+E,C+E,Glass,Glass);
                        Strip(T-E*.5,C-E*.5,T+E*.5,C+E*.5,Gold,Gold);
                    }
                }
                if(!Ahead&&J%20==0&&J<N&&HasR&&Visible)
                {
                    FPoint Dir=(R-Centre).GetSafeNormal();
                    const FPoint CrossDir(-Dir.Y,Dir.X);
                    const FPoint Base=R+Dir*(Scale*(16.+4.*Shine));
                    const FPoint Tip=Base-Dir*(Scale*12.);
                    for(double Sign:{-1.,1.})
                    {
                        const FPoint End=Base+CrossDir*(Scale*Sign*14.);
                        Strip(Tip,End,Tip+Dir*(Scale*6.),End+Dir*(Scale*6.),Glass,Glass);
                        Strip(Tip,End,Tip+Dir*(Scale*3.),End+Dir*(Scale*3.),Ice,Ring);
                    }
                }
                if(HasR)P=R;
                if(HasB)Q=B;
                if(HasC)T=C;
                HasP=HasR; HasQ=HasB; HasT=HasC;
            }
        }
    };
}

void AVoyagerHUD::DrawRush(AVoyagerController* PC,AVoyagerShip* Ship,float S)
{
    if(!PC||!PC->Rush||!Ship||!Canvas||!GEngine||S<=0.f)return;
    const FVoyagerRushView& V=PC->Rush->View;
    const bool Ready=V.Phase==ERushPhase::Ready, Won=V.Phase==ERushPhase::Won;
    const bool Racing=V.Active()&&V.Next>=0&&V.Next<8;
    const float X=.5f*Canvas->SizeX/S,H=Canvas->SizeY/S,Y=.5f*H;
    const bool Threat=Ship->Missiles&&(Ship->Missiles->Incoming()||Ship->Missiles->EnemyLockFraction()>0.f);
    const float Top=Threat?134.f:23.f;
    const float Age=PC->Rush->FeedbackAge();
    const float Time=GetWorld()->GetTimeSeconds();
    const auto Rect=[&](float Left,float Upper,float Width,float Height,FLinearColor Color)
    {DrawRect(Color,S*Left,S*Upper,S*Width,S*Height);};
    const auto Text=[&](const FString& Label,float CX,float CY,float Scale,FLinearColor Color)
    {
        float TW=0,TH=0;
        GetTextSize(Label,TW,TH,GEngine->GetMediumFont(),S*Scale);
        DrawText(Label,Color,FMath::RoundToFloat(CX*S-TW*.5f),FMath::RoundToFloat(CY*S-TH*.5f),GEngine->GetMediumFont(),S*Scale);
    };
    const auto Line=[&](FPoint A,FPoint B,FLinearColor Tint,float Bold)
    {DrawLine(A.X*S,A.Y*S,B.X*S,B.Y*S,Tint,Bold*S);};
    const FVector ShipAt=Ship->GetActorLocation();
    const float Speed=float(Ship->GetVelocity().Size()*.01);
    const float Altitude=float(Ship->SurfaceAltitude()*.01);
    constexpr float PanelWidth=720.f;
    const float L=X-PanelWidth*.5f;
    if(Racing)
    {
        const int32 NowMs=PC->Rush->ElapsedMs();
        const int32 Remaining=(Ready?V.ArmMs:V.LimitMs)-NowMs;
        const bool Urgent=Remaining<=10000;
        const FLinearColor Clock=Urgent?Coral:Ice;
        const FVector Goal=V.Gates[V.Next];
        const double ToPlane=(Goal-ShipAt).Dot(V.Forward);
        const bool Return=V.bMiss&&ToPlane<=0.;
        const FVector Aim=Return?Goal-12000.*V.Forward:Goal;
        const float Range=float(FVector::Distance(Aim,ShipAt)*.01);
        const float Climb=float((Aim-ShipAt).Dot(V.Up)*.01);
        const bool GoingBack=V.bMiss&&Ship->GetActorForwardVector().Dot(V.Forward)<0.;
        const FLinearColor Target=Return?Coral:Aqua;
        FRushGlass Overlay(*Canvas);
        for(int32 I=Return?V.Next:FMath::Min(V.Next+2,7);I>=V.Next;--I)
            Overlay.Gate(V,I,S,Time,Return);

        FPoint Marker(ForceInit);
        const bool OnScreen=Overlay.Project(Aim,Marker)&&Marker.X>125*S&&Marker.X<(X*2-125)*S&&
                                Marker.Y>(Top+167)*S&&Marker.Y<(H-140)*S;
        if(!Overlay.Batch.TriangleList.IsEmpty())Canvas->DrawItem(Overlay.Batch);
        if(!OnScreen)
        {
            FVector Eye;
            FRotator Look;
            PC->GetPlayerViewPoint(Eye,Look);
            const FVector Local=Look.UnrotateVector(Aim-Eye);
            FPoint Dir(Local.Y,-Local.Z);
            if(Local.X<0&&FMath::Abs(Local.Y)<.15*FMath::Abs(Local.X))Dir={Local.Y<0?-1.:1.,0.};
            if(!Dir.Normalize())Dir={1.,0.};
            const FPoint Across(-Dir.Y,Dir.X);
            const FPoint Tip=FPoint(X,Y)+Dir*FMath::Min(480./FMath::Max(.1,FMath::Abs(Dir.X)),197./FMath::Max(.1,FMath::Abs(Dir.Y)));
            for(float Thickness:{8.f,4.f})for(double Sign:{-1.,1.})
                Line(Tip,Tip-Dir*20.+Across*(Sign*12.),Thickness>5?Glass:Target,Thickness);
            Marker=(Tip-Dir*99.)*S;
        }
        else
        {
            const float Radius=FMath::Clamp(46000.f/FMath::Max(1.f,Range),46.f,206.f);
            Marker.Y=FMath::Max(double((Top+156.f)*S),Marker.Y-S*(Radius+30.f));
        }
        const float MX=Marker.X/S,MY=Marker.Y/S;
        Rect(MX-80,MY-15,160,30,Glass);
        Rect(MX-80,MY-15,3,30,Target);
        const FString GateName=Return?TEXT("TURN"):V.Next==7?TEXT("FINISH"):FString::Printf(TEXT("GATE %02d"),V.Next+1);
        Text(FString::Printf(TEXT("%s    %.0f m"),*GateName,Range),MX,MY,.99f,Target);

        // The flight path marker follows the ship's longitudinal axis rather
        // than the chase camera. This compensates for the camera boom.
        FPoint Guide(ForceInit);
        if(!Ship->InFreeLook()&&Overlay.Project(ShipAt+Ship->GetActorForwardVector()*FMath::Max(4500.,double(Range)*100.),Guide))
        {
            Guide/=S;
            for(float Weight:{5.f,2.f})for(double Sign:{-1.,1.})
            {
                const FLinearColor Color=Weight>3?Glass:Ice;
                Line(Guide+FPoint(5*Sign,0),Guide+FPoint(15*Sign,0),Color,Weight);
                Line(Guide+FPoint(0,5*Sign),Guide+FPoint(0,11*Sign),Color,Weight);
            }
            Rect(Guide.X-1.5,Guide.Y-1.5,3,3,Ice);
        }

        Rect(L,Top,PanelWidth,86,Glass);
        Rect(L,Top,4,86,Target);
        Rect(L+200,Top+14,1,58,Fade(Silver,.4f));
        Rect(L+341,Top+14,1,58,Fade(Silver,.4f));
        Rect(L+574,Top+14,1,58,Fade(Silver,.4f));
        Text(TEXT("S K Y L I N E   R U S H"),L+101,Top+28,1.01f,Aqua);
        Text(V.Course.ToUpper(),L+101,Top+56,.93f,Ice);
        Text(Ready?TEXT("START WINDOW"):TEXT("TIME LEFT"),L+271,Top+22,.84f,Ready?Gold:Silver);
        Text(ClockText(Remaining),L+271,Top+52,1.65f,Clock);
        Text(FString::Printf(TEXT("%d / 8     GATES"),V.Next),L+458,Top+28,.98f,Ice);
        for(int32 I=0;I<8;++I)
        {
            const FLinearColor Tint=I<V.Next?Aqua:I==V.Next?Ice:Fade(Silver,.27f);
            Rect(L+363+I*24,Top+52,20,6,Tint);
            if(I==V.Next)Rect(L+363+I*24,Top+63,20,2,Target);
        }
        if(Ready&&V.BestScore>0)
        {
            Text(FString::Printf(TEXT("%04d   PTS"),V.BestScore),L+647,Top+28,1.2f,Ice);
            Text(TEXT("PLANET BEST"),L+647,Top+58,.91f,Gold);
        }
        else
        {
            Text(FString::Printf(TEXT("%04d   PTS"),V.Score),L+647,Top+28,1.2f,Ice);
            Text(FString::Printf(TEXT("STREAK   %d"),V.Streak),L+647,Top+58,.94f,Gold);
        }
        if(Urgent)Rect(L,Top+84,PanelWidth*FMath::Clamp(Remaining/10000.f,0.f,1.f),3,Coral);
        if(!Return&&(V.Next>0||V.bMiss)&&Age>=0&&Age<.96f)
        {
            const float E=1.f-FMath::SmoothStep(.5f,.96f,Age);
            const FLinearColor Color=V.bMiss?Coral:V.bCenter?Gold:Aqua;
            const FString Verdict=V.bMiss?TEXT("GATE MISSED"):V.bCenter?
                FString::Printf(TEXT("CORE    /    %d IN A ROW"),V.Streak):TEXT("GATE CLEAR");
            Rect(X-121,Top+99,242,35,Fade(Glass,E));
            Text(Verdict,X,Top+116,1.07f,Fade(Color,E));
            for(float Side:{-1.f,1.f})
                Rect(X+Side*(139.f+40.f*Age)-7.f,Top+114,14,4,Fade(Color,E));
        }

        const FString Hint=Ship->InFreeLook()?TEXT("Release Alt to steer"):
            Ship->bLanded?TEXT("Hold Space to launch, then steer toward the first gate."):
            Return?TEXT("Missed gate. Turn around and fly back past it."):
            GoingBack?TEXT("Turn around and fly through the gate from this side."):
            FMath::Abs(Climb)>45.f?FString::Printf(TEXT("%s %.0f m to line up with the gold core."),Climb>0?TEXT("Climb"):TEXT("Descend"),FMath::Abs(Climb)):
            Ready?TEXT("Fly through the first gate to start the clock. Aim for gold to build a streak."):
            V.Next==7?TEXT("Fly through the final gate to collect your prize."):
            TEXT("Gold cores build your streak. Finish fast for a time bonus.");
        Rect(L,H-94,PanelWidth,71,Glass);
        Text(Hint,X,H-73,1.02f,Return||GoingBack?Coral:Ice);
        Text(TEXT("MOUSE   STEER      W   FLY      SHIFT   BOOST      S   BRAKE      SPACE   UP      CTRL   DOWN      R   ABORT"),X,H-45,.89f,Silver);
    }
    else
    {
        const float T=FMath::Clamp(PC->Rush->ResultAge()*3.5f,0.f,1.f);
        const float A=1.f-(1.f-T)*(1.f-T);
        const float Upper=Top-16.f*(1.f-A);
        const FLinearColor Prize=Won?Gold:Coral;
        Rect(L,Upper,PanelWidth,144,Glass);
        Rect(L,Upper,PanelWidth*A,3,Prize);
        Text(V.Course.ToUpper(),X,Upper+24,.98f,Silver);
        Text(Won?(V.bRecord?TEXT("NEW PERSONAL BEST"):TEXT("COURSE COMPLETE")):TEXT("TIME EXPIRED"),
             X,Upper+54,1.53f,Prize);
        const FString Stats=FString::Printf(TEXT("%d / 8 GATES      %d CORES      %d BEST STREAK      %s s      %d PTS"),
            V.Next,V.Centers,V.BestStreak,*ClockText(V.ElapsedMs),V.Score);
        Text(Stats,X,Upper+89,1.f,Ice);
        const FString Total=Won?FString::Printf(TEXT("+%d MINERALS     /     R   FLY AGAIN"),V.Reward):TEXT("R   TRY AGAIN");
        Text(Total,X,Upper+121,1.05f,Won?Aqua:Ice);
    }

    // Small, always-visible flight strip. Keep the lower cockpit unobscured.
    const float Row=H-55.f, Offset=Racing?405.f:160.f;
    for(float Sign:{-1.f,1.f})
    {
        const float Mid=X+Sign*(Offset+83);
        Rect(Mid-105,Row-39,210,71,Glass);
        if(Sign<0)
        {
            Text(FString::Printf(TEXT("%.0f m/s"),Speed),Mid,Row-17,1.14f,Ice);
            Text(FString::Printf(TEXT("ALT   %.0f m"),Altitude),Mid,Row+10,.94f,Altitude<25?Coral:Silver);
        }
        else
        {
            Text(FString::Printf(TEXT("HULL   %.0f"),Ship->Hull),Mid,Row-17,1.04f,Ship->Hull<35?Coral:Ice);
            Text(FString::Printf(TEXT("SHIELD   %.0f"),Ship->Shield),Mid,Row+10,.94f,Aqua);
        }
    }
}
