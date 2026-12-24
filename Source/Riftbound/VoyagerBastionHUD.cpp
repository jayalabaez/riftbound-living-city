#include "VoyagerHUD.h"
#include "VoyagerBastion.h"
#include "VoyagerGarrison.h"
#include "VoyagerRedoubt.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerMissileRack.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"

// Only Eos draws this strip. The host owns the defeated mask and attack
// targets. Projected brackets are instruments and never confirm a hit.
void AVoyagerHUD::DrawBastion(AVoyagerController* PC,const AVoyagerState* State,float S,float Top,bool WarningsOnly)
{
    APawn* Pawn=PC->GetPawn();
    if(!Pawn||State->bTransitioning||S<=0)return;
    const auto* Ship=Cast<AVoyagerShip>(Pawn);
    const auto* Walker=Cast<AVoyagerCharacter>(Pawn);
    const FVector Position=Pawn->GetActorLocation();
    const FVector Pole=AVoyagerBastion::Center();
    const double Metres=FVector::Distance(Position,Pole)*.01;
    const bool AtFort=Metres<2600.;
    const bool Below=Walker&&AVoyagerRedoubt::Inside(Position);
    const FVector Hatch=Below?AVoyagerRedoubt::InsideDoor():AVoyagerRedoubt::SurfaceDoor();
    const double HatchMetres=FVector::Distance(Position,Hatch)*.01;

    const float W=Canvas->SizeX/S,H=Canvas->SizeY/S,CX=W*.5f;
    const FLinearColor Ink(.009f,.015f,.026f,.89f),Hot(1.f,.24f,.105f),Copper(1.f,.64f,.25f);
    const FLinearColor Mist(.86f,.94f,1.f),Cool(.29f,1.f,.76f);
    auto Text=[&](const FString& Label,float X,float Y,float Size,FLinearColor Tint)
    {
        float TW=0,TH=0;
        GetTextSize(Label,TW,TH,GEngine->GetMediumFont(),S*Size);
        DrawText(Label,Tint,X*S-TW*.5f,Y*S-TH*.5f,GEngine->GetMediumFont(),S*Size);
    };
    auto Box=[&](float X,float Y,float Width,float Height,FLinearColor Tint)
    {DrawRect(Tint,X*S,Y*S,Width*S,Height*S);};
    auto Line=[&](float X,float Y,float U,float V,FLinearColor Tint,float Width)
    {DrawLine(X*S,Y*S,U*S,V*S,Tint,Width*S);};

    int32 Towers=0,Guards=0;
    for(int32 I=0;I<9;++I)
    {
        if(State->BastionMask&(1<<I))continue;
        if(I<3)++Towers;
        else ++Guards;
    }
    FVector Eye;FRotator CameraRotation;
    PC->GetPlayerViewPoint(Eye,CameraRotation);
    int32 Locks=0;
    bool Cannon=false,Fighter=false,Robot=false,Launching=false;
    bool SawThreat=false;
    FVector Nearest=Pole;
    double NearestRange=DBL_MAX;
    // A disabled tower still marks the patrol's base. Show that fixed
    // patrol area until the associated pair has been cleared.
    if(!Below&&!Towers&&AtFort)for(int32 I=0;I<3;++I)
    {
        const int32 Pair=3<<(3+2*I);
        if((State->BastionMask&Pair)==Pair)continue;
        const FVector Post=AVoyagerBastion::Site(I);
        const double Range=FVector::Distance(Position,Post)*.01;
        if(Range<NearestRange){NearestRange=Range;Nearest=Post;}
    }
    FVector2D Placed[9];
    int32 PlacedCount=0;
    const auto DrawContact=[&](AActor* Contact,const FVector& Target,AVoyagerBastion* Guard,AVoyagerGarrison* Vehicle)
    {
        const bool Tower=Guard&&Guard->IsTower();
        const bool Aircraft=Vehicle&&Vehicle->bShip;
        if(Guard?Guard->Targeting(Pawn):Vehicle->Targeting(Pawn))
        {
            ++Locks;
            Cannon=Cannon||Tower;
            Fighter=Fighter||Aircraft;
            Robot=Robot||(Vehicle&&!Aircraft);
        }
        if(WarningsOnly||(Ship&&Ship->WalkingDeck()))return;
        const double Range=FVector::Distance(Target,Position)*.01;
        if(Range>(Tower||Aircraft?2200.:Vehicle?600.:140.))return;
        if(Tower&&!Below&&Range<NearestRange){NearestRange=Range;Nearest=Target;}
        FVector2D Point;
        if(!PC->ProjectWorldLocationToScreen(Target,Point,true))return;
        Point/=S;
        // A label anchored on the torso hid the weapon and head at close range.
        // Move the badge above the silhouette and leave the sight picture clear.
        const bool Close=Walker&&!Tower&&Range<(Aircraft?45.:Guard&&Guard->Slot==11?32.:18.);
        if(Close)
        {
            const double Lift=Vehicle?(Aircraft?215.:107.):Guard->Trauma.Prone()?86.:198.;
            const FVector Over=Contact->GetActorLocation()+Contact->GetActorUpVector()*Lift;
            if(!PC->ProjectWorldLocationToScreen(Over,Point,true))return;
            Point/=S;
        }
        const float X=Point.X,Y=Point.Y;
        if(X<93||X>W-93||Y<Top+122||Y>H-96)return;
        if((!Ship||!Ship->Inside())&&
           (Y>H-239||(X<455&&Y<310)||(X<389&&Y>385)||(X>W-350&&Y<389)))return;
        // A distant AA marker must never sit over the close-range sights.
        if(Walker&&Tower&&FMath::Abs(X-CX)<88.f&&FMath::Abs(Y-H*.5f)<120.f)return;
        // Only trace candidates on screen. A contact through a wall must
        // never leak a health bar, boarding state or position.
        FCollisionQueryParams Params(SCENE_QUERY_STAT(BastionHUD),false,Pawn);
        FHitResult Hit;
        if(GetWorld()->LineTraceSingleByChannel(Hit,Eye,Target,ECC_Visibility,Params)&&Hit.GetActor()!=Contact)return;
        SawThreat=true;
        Launching=Launching||(Aircraft&&Vehicle->Boarding());
        const bool Unarmed=Guard&&!Tower&&Guard->Trauma.bDisarmed;
        const FLinearColor Tint=Unarmed?Cool:Tower?Copper:Hot;
        const float R=Tower?21.f:13.f;
        if(!Close)for(float Side:{-1.f,1.f})
        {
            const float A=X+Side*R,B=Y-Side*R;
            for(float Thickness:{4.f,2.f})
            {
                const FLinearColor Hue=Thickness>2?Ink:Tint;
                Line(A,B,A-Side*R*.56f,B,Hue,Thickness);
                Line(A,B,A,B+Side*R*.56f,Hue,Thickness);
            }
        }
        // Keep clustered patrols legible. Give each visible enemy a
        // bracket, but avoid stacking labels for adjacent targets.
        bool Crowded=false;
        for(int32 I=0;I<PlacedCount;++I)
            if(FMath::Abs(Placed[I].X-X)<124.&&FMath::Abs(Placed[I].Y-Y)<42.)Crowded=true;
        if(Crowded||PlacedCount>=int32(UE_ARRAY_COUNT(Placed)))return;
        Placed[PlacedCount++]=Point;
        const float Base=Y-(Close?26.f:R+31.f);
        Box(X-58,Base,116,24,Ink);
        const bool Tracking=Ship&&Ship->Missiles&&Ship->Missiles->Target()==Contact;
        const float Lock=Tracking?Ship->Missiles->LockFraction():0.f;
        const TCHAR* Mark=Tracking?(Lock>=1.f?TEXT("Q  FIRE"):TEXT("LOCK")):Tower?TEXT("AA"):
            Vehicle?(!Aircraft?TEXT("HUNTER"):Vehicle->Flying()?TEXT("STRIKE"):Vehicle->Boarding()?TEXT("BOARDING"):TEXT("PARKED")):
            Guard->Slot==11?TEXT("PILOT"):VoyagerHotbar::Label(VoyagerHotbar::WeaponSlot(VoyagerArsenal::Weapon(Guard)));
        const FString Label=Unarmed?FString(TEXT("DISARMED")):
            Guard&&!Tower&&VoyagerArsenal::Reload(Guard)>=0.f?FString(TEXT("RELOADING")):FString::Printf(TEXT("%s   %.0f m"),Mark,Range);
        Text(Label,X,Base+11,.87f,Tracking||Unarmed?Cool:Mist);
        if(Tracking)Box(X-58,Base,116*Lock,2,Cool);
        const int32 HP=Guard?Guard->Health:Vehicle->Health;
        const int32 MaxHP=Guard?Guard->MaxHealth:Vehicle->MaxHealth;
        Box(X-58,Base+22,116*FMath::Clamp(float(HP)/FMath::Max(1,MaxHP),0.f,1.f),3,Tint);
    };
    for(TActorIterator<AVoyagerBastion> It(GetWorld());It;++It)
    {
        if(It->Health<=0||It->IsHidden())continue;
        if(It->Slot<9&&(State->BastionMask&(1<<It->Slot)))continue;
        if(Below!=(It->Slot==9||It->Slot==10))continue;
        DrawContact(*It,It->AimPoint(),*It,nullptr);
    }
    if(!Below)for(TActorIterator<AVoyagerGarrison> It(GetWorld());It;++It)
    {
        if(It->Health<=0||It->IsHidden())continue;
        DrawContact(*It,It->GetActorLocation(),nullptr,*It);
    }

    if(WarningsOnly&&!Locks)return;
    if(!AtFort&&!Locks&&!SawThreat&&NearestRange==DBL_MAX)return;
    const FLinearColor Accent=Locks?Hot:Copper;
    Box(CX-221,Top,442,65,Ink);
    Box(CX-221,Top,442,3,Accent);
    const FString Header=Locks?(Fighter?TEXT("STRIKE LOCK"):Cannon?TEXT("ANTI-AIR LOCK"):
        Robot?TEXT("HUNTER LOCK"):TEXT("UNDER FIRE")):
        Below?TEXT("CINDER VAULT"):AtFort?TEXT("EMBER BASTION"):TEXT("EOS PATROL");
    Text(Header,CX-117,Top+21,1.13f,Accent);
    const FString Readout=Locks?FString::Printf(TEXT("%d   ACTIVE %s"),Locks,Locks==1?TEXT("LOCK"):TEXT("LOCKS")):
        Below?TEXT("UNDERGROUND QUARTERS"):Launching?TEXT("PILOT BOARDING"):
        !AtFort?TEXT("HOSTILE TERRITORY"):FString::Printf(TEXT("NORTH   /   %d AA    %d %s"),Towers,Guards,Guards==1?TEXT("GUARD"):TEXT("GUARDS"));
    Text(Readout,CX+95,Top+21,.96f,Mist);
    FString Hint;
    if(PC->bNavigationOpen)Hint=TEXT("M   CLOSE MAP AND EVADE");
    else if(Ship&&Ship->WalkingDeck())Hint=TEXT("G   RETURN TO HELM");
    else if(Locks)Hint=Ship?TEXT("A / D   STRAFE NOW TO DODGE"):
        Walker&&Walker->bWeaponMode?TEXT("TAKE COVER    /    LMB   RETURN FIRE"):TEXT("MOVE TO COVER    /    V   SIDEARM");
    else if(Below)Hint=TEXT("LOOK FOR THE LIFT MARKED SURFACE");
    else if(Launching)Hint=TEXT("DISABLE THE STRIKE CRAFT BEFORE TAKEOFF");
    else if(!AtFort)Hint=Ship?TEXT("EVADE FIRE    /    AIM FOR TOWER HEADS"):TEXT("V   SIDEARM    /    WATCH THE SKY");
    else if(Walker&&HatchMetres<600.)Hint=TEXT("M   FIND CINDER VAULT    /    BLUE DIAMOND");
    else if(Metres>1700.)Hint=FString::Printf(TEXT("HOSTILE SECTOR     /     BASTION  %.1f km     /     M   MAP"),Metres*.001);
    else if(Walker)Hint=Walker->bWeaponMode?TEXT("LMB   FIRE     /     CLEAR THE DEFENDERS"):TEXT("V   DRAW SIDEARM     /     LMB   FIRE");
    else if(Ship&&Ship->bLanded)Hint=TEXT("SPACE   LAUNCH    /    E   DEPLOY ON FOOT");
    else if(Towers&&NearestRange>1000.)Hint=TEXT("APPROACH WITH CAUTION    /    ANTI-AIR DEFENSE");
    else Hint=Towers?TEXT("LMB   FIRE AT THE TOWER HEADS"):TEXT("CINDER VAULT   /   LAND AND FOLLOW THE BLUE MAP PIN");
    Text(Hint,CX,Top+46,.99f,Locks?Accent:Mist);

    const bool ToVault=Walker&&HatchMetres<600.&&HatchMetres>4.;
    if(ToVault){Nearest=Hatch;NearestRange=HatchMetres;}
    if(!WarningsOnly&&!Locks&&!SawThreat&&(!Ship||!Ship->WalkingDeck())&&(NearestRange<DBL_MAX||(AtFort&&Metres>700.)))
    {
        // Guide the player to a public emplacement or the outpost. Never
        // substitute hidden infantry positions for a public objective.
        const FVector Local=CameraRotation.UnrotateVector(Nearest-Eye);
        FVector2D D(Local.Y,-Local.Z);
        if(Local.X<0&&FMath::Abs(Local.Y)<.1*FMath::Abs(Local.X))D={Local.Y<0?-1.:1.,0.};
        if(!D.Normalize())D=FVector2D(0.,-1.);
        FVector2D P;
        if(!PC->ProjectWorldLocationToScreen(Nearest,P,true)||
           FMath::Abs(P.X/S-CX)>330.||FMath::Abs(P.Y/S-H*.5f)>170.)
            P=FVector2D(CX,H*.5f)+D*FMath::Min(315./FMath::Max(.1,FMath::Abs(D.X)),170./FMath::Max(.1,FMath::Abs(D.Y)));
        else P/=S;
        const FVector2D Across(-D.Y,D.X);
        for(float Sign:{-1.f,1.f})
        {
            const FVector2D End=P-D*12.+Across*Sign*8.;
            Line(P.X,P.Y,End.X,End.Y,Ink,5);
            Line(P.X,P.Y,End.X,End.Y,Copper,2);
        }
        const FVector2D Label=P-D*83.;
        const FString Bearing=NearestRange<DBL_MAX
            ?FString::Printf(TEXT("%s   %.0f m"),ToVault?(Below?TEXT("LIFT"):TEXT("VAULT")):Towers||!AtFort?TEXT("AA"):TEXT("PATROL"),NearestRange)
            :FString(TEXT("BASTION"));
        Box(Label.X-62,Label.Y-11,124,22,Ink);
        Text(Bearing,Label.X,Label.Y,.91f,Copper);
    }
}
