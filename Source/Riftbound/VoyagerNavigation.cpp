#include "VoyagerHUD.h"
#include "VoyagerBastion.h"
#include "VoyagerRedoubt.h"
#include "VoyagerHollowSite.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerHangar.h"
#include "VoyagerCosmos.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerUrbanLayout.h"
#include "VoyagerMetropolis.h"
#include "VoyagerMetroLayout.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "CanvasItem.h"
#include "Components/InputComponent.h"

void AVoyagerController::ToggleNavigation()
{
    if(bNavigationOpen){CloseNavigation();return;}
    if(!IsLocalController()||bMenuVisible||!GetPawn())return;
    CloseConversation();NavigationPawn=GetPawn();
    if(UInputComponent* Input=GetPawn()->InputComponent)
    {
        for(int32 I=0;I<Input->GetNumActionBindings();++I){const auto& B=Input->GetActionBinding(I);if(B.KeyEvent==IE_Released)B.ActionDelegate.Execute(EKeys::Invalid);}
        for(auto& Axis:Input->AxisBindings)Axis.AxisDelegate.Execute(0.f);
    }
    FlushPressedKeys();bNavigationOpen=true;bMenuVisible=true;GetPawn()->DisableInput(this);SetIgnoreMoveInput(true);SetIgnoreLookInput(true);
    if(auto* Ship=Cast<AVoyagerShip>(GetPawn()))MapTarget=Ship->TargetPlanet;
}
void AVoyagerController::CloseNavigation()
{
    if(!bNavigationOpen)return;
    if(NavigationPawn.IsValid()&&NavigationPawn.Get()==GetPawn())NavigationPawn->EnableInput(this);
    NavigationPawn.Reset();bNavigationOpen=false;bMenuVisible=false;SetIgnoreMoveInput(false);SetIgnoreLookInput(false);FlushPressedKeys();
}
void AVoyagerController::MapUp(){if(bNavigationOpen)MapPitch=FMath::Clamp(MapPitch+8.f,-65.f,75.f);}
void AVoyagerController::MapDown(){if(bNavigationOpen)MapPitch=FMath::Clamp(MapPitch-8.f,-65.f,75.f);}
void AVoyagerController::MapZoomIn(){if(bNavigationOpen)MapZoom=FMath::Clamp(MapZoom*1.2f,.4f,2.f);else CycleQuickSlot(-1);}
void AVoyagerController::MapZoomOut(){if(bNavigationOpen)MapZoom=FMath::Clamp(MapZoom/1.2f,.4f,2.f);else CycleQuickSlot(1);}
void AVoyagerController::MapNextTarget(){if(bNavigationOpen)MapTarget=(MapTarget+1)%Voyager::PlanetCount;}
void AVoyagerController::MapPreviousTarget(){if(bNavigationOpen)MapTarget=(MapTarget+Voyager::PlanetCount-1)%Voyager::PlanetCount;}
void AVoyagerController::MapTravel(){if(bNavigationOpen){const int32 Target=MapTarget;CloseNavigation();ServerMapTravel(Target,false);}}
void AVoyagerController::WormholeNavigation()
{
    auto* Ship=Cast<AVoyagerShip>(GetPawn());
    if(!Ship||bCityPhoneVisible)return;
    if(bNavigationOpen)CloseNavigation();
    if(!bMenuVisible)Ship->ServerSurveyAnomaly();
}
void AVoyagerController::ReturnWormholeNavigation()
{
    auto* Ship=Cast<AVoyagerShip>(GetPawn());
    if(!Ship||bCityPhoneVisible)return;
    if(bNavigationOpen)CloseNavigation();
    if(!bMenuVisible)Ship->ServerSurveyAnomaly(true);
}
void AVoyagerController::MapHome(){if(bNavigationOpen)CloseNavigation();if(!bMenuVisible)ServerMapTravel(Voyager::HomePlanet,true);}
void AVoyagerController::ServerMapTravel_Implementation(int32 Planet,bool Home)
{
    auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>();if(!GM||Planet<0||Planet>=Voyager::PlanetCount)return;
    if(Home)GM->ReturnHome(this);else GM->WarpToPlanet(this,Planet);
}

void AVoyagerHUD::DrawNavigation(AVoyagerController* PC)
{
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();APawn* Pawn=PC->GetPawn();if(!Canvas||!State||!Pawn||State->bTransitioning||PC->bCityPhoneVisible)return;
    const bool Full=PC->bNavigationOpen;if(PC->bMenuVisible&&!Full)return;
    const float Scale=FMath::Min(Canvas->SizeX/1600.f,Canvas->SizeY/900.f);
    const FVector Position=Pawn->GetActorLocation();const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,Position);
    const double Altitude=Voyager::SurfaceAltitude(State->SystemSeed,Planet,Position);
    if(!Full&&Voyager::IsCityPlanet(State->SystemSeed,Planet)&&AVoyagerHangar::Inside(Position))return;
    if(MapModeSystem!=State->SystemSeed){bMapSpace=Altitude>=Voyager::AtmosphereHeight;MapModeSystem=State->SystemSeed;}
    bMapSpace=VoyagerUrban::SpaceMap(bMapSpace,Altitude);
    const float X=Full?70*Scale:30*Scale,Y=Full?65*Scale:400*Scale;
    const float W=Full?Canvas->SizeX-140*Scale:260*Scale,H=Full?Canvas->SizeY-130*Scale:215*Scale;
    const FVector2D C(X+W*.5f,Y+H*.5f+8*Scale);
    const FLinearColor Ink(.014f,.022f,.036f,Full?1.f:.97f),Muted(.44f,.59f,.64f),White(.90f,.94f,.94f),Cyan(.3f,.86f,1),Gold(1,.72f,.32f);
    const bool Cleared=(State->BastionMask&AVoyagerBastion::All)==AVoyagerBastion::All;
    const FLinearColor Threat(1.f,.32f,.13f);
    DrawRect(Ink,X,Y,W,H);
    auto Label=[&](FString T,float A,float B,float Size,FLinearColor Color){DrawText(T,Color,A,B,GEngine->GetSmallFont(),Size*Scale);};
    auto Inside=[&](FVector2D P){return P.X>X+10*Scale&&P.X<X+W-10*Scale&&P.Y>Y+34*Scale&&P.Y<Y+H-30*Scale;};
    // Liang-Barsky clipping keeps every street and footprint inside its map panel.
    auto Line=[&](FVector2D A,FVector2D B,FLinearColor Color,float Width=1.f)
    {
        const FVector2D D=B-A;double T0=0,T1=1;
        const double P[]={-D.X,D.X,-D.Y,D.Y},Q[]={A.X-(X+10*Scale),X+W-10*Scale-A.X,A.Y-(Y+34*Scale),Y+H-30*Scale-A.Y};
        for(int I=0;I<4;++I){if(FMath::Abs(P[I])<1e-9){if(Q[I]<0)return;}else{double R=Q[I]/P[I];if(P[I]<0)T0=FMath::Max(T0,R);else T1=FMath::Min(T1,R);if(T0>T1)return;}}
        A+=D*T0;B=A+D*(T1-T0);DrawLine(A.X,A.Y,B.X,B.Y,Color,Width*Scale);
    };
    auto Disc=[&](FVector2D P,float R,FLinearColor Color)
    {
        if(!Inside(P)||R<=0)return;
        for(int32 I=0;I<24;++I){const double A=I*UE_TWO_PI/24,B=(I+1)*UE_TWO_PI/24;
            FCanvasTriangleItem Tri(P,P+FVector2D(FMath::Cos(A),FMath::Sin(A))*R,P+FVector2D(FMath::Cos(B),FMath::Sin(B))*R,GWhiteTexture);Tri.SetColor(Color);Canvas->DrawItem(Tri);}
    };
    Label(bMapSpace?TEXT("SYSTEM NAVIGATION / 3D"):TEXT("SURFACE NAVIGATION"),X+14*Scale,Y+10*Scale,Full?1.5f:1.f,Cyan);
    if(!bMapSpace)
    {
        int32 Site=0;double Best=DBL_MAX;
        for(int32 I=0;I<Voyager::CitySiteCount(State->SystemSeed,Planet);++I){double D=FVector::DistSquared(Position,Voyager::SurfacePoint(State->SystemSeed,Planet,AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet,I)));if(D<Best){Best=D;Site=I;}}
        const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,Planet,Position);const FRotator Frame=Voyager::TangentRotation(Up);
        const FVector North=Frame.Vector(),East=FRotationMatrix(Frame).GetScaledAxis(EAxis::Y);
        const double Range=((Full?45000.:35000.)+FMath::Clamp(Altitude*.15,0.,1500000.))/PC->MapZoom;
        const double Pixels=FMath::Min(W,H-70*Scale)*.5f/Range;
        auto Point=[&](FVector P){return C+VoyagerUrban::LocalMap(P,Position,East,North,Pixels);};
        if(MapSystem!=State->SystemSeed||MapPlanet!=Planet||MapSite!=Site||GetWorld()->TimeSeconds>=NextMapSample)
        {
            MapSystem=State->SystemSeed;MapPlanet=Planet;MapSite=Site;NextMapSample=GetWorld()->TimeSeconds+1;MapBuildings.Reset();
            if(Best<FMath::Square(300000.))for(int32 I=0;I<AVoyagerSettlement::BuildingCount();++I)
            {FVoyagerBuildingInfo B;if(!AVoyagerSettlement::GetBuildingInfo(MapSystem,Planet,Site,I,B))continue;FMapBuilding M;M.Role=B.Role;M.Door=B.DoorOutside;
                M.Corners[0]=B.Floor-B.Forward*B.Width*.5f-B.Right*B.Depth*.5f;M.Corners[1]=B.Floor+B.Forward*B.Width*.5f-B.Right*B.Depth*.5f;
                M.Corners[2]=B.Floor+B.Forward*B.Width*.5f+B.Right*B.Depth*.5f;M.Corners[3]=B.Floor-B.Forward*B.Width*.5f+B.Right*B.Depth*.5f;MapBuildings.Add(M);}
        }
        if(Voyager::IsCityPlanet(State->SystemSeed,Planet)&&Best<FMath::Square(Range+160000.))
        {
            const FLinearColor TransitColor(.3f,.85f,.92f);
            Line(Point(VoyagerMetroLayout::Point(FVector(0,-26000,0))),Point(VoyagerMetroLayout::Point(FVector(0,26000,0))),TransitColor,Full?3:1);
            for(int32 Station=0;Station<2;++Station)Disc(Point(VoyagerMetroLayout::Point(VoyagerMetroLayout::Stairs(Station,0))),Full?6:3,TransitColor);
            auto Metro=[&](FVector2D P){return Point(Voyager::SurfacePoint(State->SystemSeed,Planet,VoyagerMetropolis::Direction(P)));};
            for(int32 I=0;I<192;++I)Line(Metro(VoyagerMetropolis::Ring(I*UE_TWO_PI/192)),Metro(VoyagerMetropolis::Ring((I+1)*UE_TWO_PI/192)),FLinearColor(.35f,.39f,.4f),2);
            for(int32 B=0;B<4;++B)for(int32 I=0;I<40;++I)Line(Metro(VoyagerMetropolis::Connector(B,I/40.)),Metro(VoyagerMetropolis::Connector(B,(I+1)/40.)),FLinearColor(.35f,.39f,.4f),2);
            for(int32 I=0;I<8;++I){const auto P=Metro(VoyagerMetropolis::Park(I));Disc(P,FMath::Clamp(float(VoyagerMetropolis::ParkRadius*Pixels),2.f,45.f),FLinearColor(.15f,.4f,.25f));}
            for(int32 B=0;B<VoyagerMetropolis::LinkCount;++B)for(int32 I=0;I<VoyagerMetropolis::LinkSegments;++I)
                Line(Metro(VoyagerMetropolis::LinkPoint(B,double(I)/VoyagerMetropolis::LinkSegments)),Metro(VoyagerMetropolis::LinkPoint(B,double(I+1)/VoyagerMetropolis::LinkSegments)),FLinearColor(.46f,.48f,.43f),Full?3:1);
        }
        if(Best<FMath::Square(300000.))
        {
            if(Voyager::IsCityPlanet(State->SystemSeed,Planet))
            {
                const auto Centre=VoyagerMetropolis::District(Site);
                for(int32 B=0;B<3;++B)
                {
                    const int32 Steps=Full?108:36;
                    auto At=[&](double A){return Point(VoyagerMetropolis::DeckPoint(Centre+VoyagerTerraces::Point(B,A,0.,Site),0.));};
                    FVector2D Prev=At(0.);
                    for(int32 I=1;I<=Steps;++I)
                    {
                        const auto Here=At(I*UE_TWO_PI/Steps);
                        Line(Prev,Here,FLinearColor(.30f,.34f,.36f),Full?5:2);Prev=Here;
                    }
                    if(B==2)for(int32 I=0;I<4;++I)
                        Line(Point(VoyagerMetropolis::DeckPoint(Centre,0.)),At(I*UE_PI*.5),FLinearColor(.30f,.34f,.36f),Full?5:2);
                }
            }
            else for(int32 I=0;I<AVoyagerSettlement::StreetSpan;++I)
            {Line(Point(AVoyagerSettlement::StreetPoint(State->SystemSeed,Planet,Site,I,0)),Point(AVoyagerSettlement::StreetPoint(State->SystemSeed,Planet,Site,I,8)),FLinearColor(.30f,.34f,.36f),Full?5:2);
                Line(Point(AVoyagerSettlement::StreetPoint(State->SystemSeed,Planet,Site,0,I)),Point(AVoyagerSettlement::StreetPoint(State->SystemSeed,Planet,Site,8,I)),FLinearColor(.30f,.34f,.36f),Full?5:2);}
            static const FLinearColor Colors[]={FLinearColor(.30f,.60f,.61f),FLinearColor(.83f,.65f,.36f),FLinearColor(.58f,.50f,.70f),FLinearColor(.80f,.42f,.37f),FLinearColor(.38f,.67f,.48f),FLinearColor(.40f,.54f,.76f)};
            for(const auto& B:MapBuildings){for(int I=0;I<4;++I)Line(Point(B.Corners[I]),Point(B.Corners[(I+1)%4]),Colors[FMath::Clamp(B.Role,0,5)],Full?3:1);if(Full)Disc(Point(B.Door),2*Scale,Gold);}
        }
        for(int32 I=0;I<Voyager::CitySiteCount(State->SystemSeed,Planet);++I)
        {const FVector2D P=Point(Voyager::SurfacePoint(State->SystemSeed,Planet,AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet,I)));if(Inside(P)){Disc(P,5*Scale,Gold);if(Full)Label(I==0&&Voyager::IsCityPlanet(State->SystemSeed,Planet)?TEXT("HOME / CAPITAL PLAZA"):AVoyagerSettlement::SiteName(State->SystemSeed,Planet,I),P.X+9*Scale,P.Y-25*Scale,1.1f,Gold);}}
        for(TActorIterator<AVoyagerShip> It(GetWorld());It;++It)if(It->GetOwner()==PC){const auto P=Point(It->GetActorLocation());Disc(P,4*Scale,Cyan);if(Full&&Inside(P))Label(TEXT("YOUR SHIP"),P.X+7*Scale,P.Y+6*Scale,1.f,Cyan);}
        if(Voyager::IsCityPlanet(State->SystemSeed,Planet))
        {
            const FVector2D Port=Point(AVoyagerHangar::Datum().GetLocation());
            const FVector2D Pin=C+(Port-C).GetClampedToMaxSize((H-101*Scale)*.46);
            Disc(Pin,6*Scale,Gold);
            if(Full)Label(TEXT("K  HANGAR"),Pin.X+10*Scale,Pin.Y-6*Scale,1.25f,Gold);
        }
        if(Voyager::IsHostilePlanet(State->SystemSeed,Planet))
        {
            // Fixed emplacements are public objectives. Avoid revealing the
            // position of infantry hidden behind terrain or fortifications.
            if(!Cleared&&Up.Z>.99)for(int32 Tower=0;Tower<3;++Tower)
            {
                const bool Armed=(State->BastionMask&(1<<Tower))==0;
                const int32 Patrol=3<<(3+2*Tower);
                if(!Armed&&(State->BastionMask&Patrol)==Patrol)continue;
                const FVector2D P=Point(AVoyagerBastion::Site(Tower));
                if(!Inside(P))continue;
                const FLinearColor Tint=Armed?Threat:Gold;
                Disc(P,(Armed?6:4)*Scale,Tint);
                Disc(P,2*Scale,Ink);
                if(Full&&P.X<X+W-98*Scale&&Range<210000.)
                    Label(FString::Printf(TEXT("%s  %02d"),Armed?TEXT("AA"):TEXT("PATROL"),Tower+1),P.X+10*Scale,P.Y-8*Scale,1.14f,Tint);
            }
            // Only map the permanent AA sites currently streamed around
            // this player. Mobile hunters, crew and launchers stay hidden.
            for(TActorIterator<AVoyagerBastion> It(GetWorld());It;++It)
            {
                if(!It->IsTower()||It->Post<=0||It->Health<=0)continue;
                const FVector2D P=Point(It->GetActorLocation());
                if(!Inside(P))continue;
                Disc(P,5*Scale,Threat);
                Disc(P,2*Scale,Ink);
                if(Full&&P.X<X+W-60*Scale&&Range<210000.)Label(TEXT("AA"),P.X+9*Scale,P.Y-8*Scale,1.f,Threat);
            }
            const bool Underground=AVoyagerRedoubt::Inside(Position);
            const FVector Access=Underground?AVoyagerRedoubt::InsideDoor():AVoyagerRedoubt::SurfaceDoor();
            const auto Hatch=Point(Access);
            if(Up.Z>.99&&Inside(Hatch))
            {
                const double R=(Full?8.:5.)*Scale;
                const FVector2D U(0.,R),V(R,0.);
                Line(Hatch+U,Hatch+V,Cyan,2);Line(Hatch+V,Hatch-U,Cyan,2);
                Line(Hatch-U,Hatch-V,Cyan,2);Line(Hatch-V,Hatch+U,Cyan,2);
                if(Full)
                {
                    const double Left=Hatch.X+(Hatch.X>X+W-192*Scale?-179.:12.)*Scale;
                    const double Row=Hatch.Y+(Hatch.Y<Y+84*Scale?16.:-23.)*Scale;
                    Label(FString::Printf(TEXT("%s  /  %.0f m"),Underground?TEXT("SURFACE LIFT"):TEXT("CINDER VAULT"),
                          FVector::Dist(Access,Position)*.01),Left,Row,1.1f,Cyan);
                }
            }
            if(Full)Label(Underground?TEXT("CINDER VAULT   /   QUARTERS"):TEXT("EOS   /   HOSTILE TERRITORY"),X+280*Scale,Y+13*Scale,1.1f,Threat);
        }
        if(Full)
        {
            // A great-circle bearing is stable beyond the local map boundary.
            auto Landmark=[&](FVector Destination,const TCHAR* Name,FLinearColor Hue)
            {
                const double Angle=FMath::Acos(FMath::Clamp(Up.Dot(Destination),-1.,1.));
                const double Metres=Angle*Voyager::PlanetRadius(State->SystemSeed,Planet)*.01;
                FVector2D Bearing(Destination.Dot(East),-Destination.Dot(North));
                if(!Bearing.Normalize())Bearing=FVector2D(0.,-1.);
                const FVector2D Pin=C+Bearing*FMath::Min(Metres*100.*Pixels,(H-132*Scale)*.43);
                const FVector2D Tip=Pin+Bearing*(9.*Scale),Wing(-Bearing.Y*5.*Scale,Bearing.X*5.*Scale);
                Line(Pin+Wing,Tip,Hue,2);Line(Pin-Wing,Tip,Hue,2);Line(Pin-Wing,Pin+Wing,Hue);
                const FString Distance=Metres>=1000.?FString::Printf(TEXT("%.1f km"),Metres*.001):FString::Printf(TEXT("%.0f m"),Metres);
                Label(FString(Name)+TEXT("  /  ")+Distance,Pin.X+(Bearing.X<0.?-147.:13.)*Scale,
                    Pin.Y+(Bearing.Y<0.?-18.:8.)*Scale,1.06f,Hue);
            };
            if(Voyager::IsHostilePlanet(State->SystemSeed,Planet)&&
               (Up-FVector::UpVector).Size()*Voyager::PlanetRadius(State->SystemSeed,Planet)>Range*.85)
                Landmark(FVector::UpVector,TEXT("BASTION"),Threat);
            const int32 Family=Voyager::Biome(State->SystemSeed,Planet);
            static const TCHAR* Peaks[]={TEXT("HIGH RIDGE"),TEXT("RED MESA"),TEXT("ICE RANGE"),TEXT("CALDERA"),TEXT("SPORE RIDGE")};
            Landmark(Voyager::SummitDirection(State->SystemSeed,Planet),Peaks[Family],FLinearColor(1.f,.60f,.33f));
            if(Voyager::HasOcean(State->SystemSeed,Planet))
                Landmark(Voyager::BayDirection(State->SystemSeed,Planet),TEXT("TIDAL BAY"),FLinearColor(.31f,.92f,.85f));
        }
        const FVector Heading=Pawn->GetActorForwardVector();FVector2D Tip(FVector::DotProduct(Heading,East),-FVector::DotProduct(Heading,North));Tip.Normalize();const FVector2D Side(-Tip.Y,Tip.X);
        Line(C+Tip*10*Scale,C-Tip*6*Scale+Side*6*Scale,White,2);Line(C+Tip*10*Scale,C-Tip*6*Scale-Side*6*Scale,White,2);
        Label(TEXT("N"),C.X,Y+38*Scale,1.f,White);
        Label(FString::Printf(TEXT("%s   /   %.0f m"),*Voyager::PlanetName(State->SystemSeed,Planet),Range/100),X+14*Scale,Y+H-24*Scale,1.f,Muted);
    }
    else
    {
        FVector Center=FVector::ZeroVector;for(int32 I=0;I<5;++I)Center+=Voyager::PlanetCenter(State->SystemSeed,I);Center/=5;
        const FRotator Rotation(PC->MapPitch,PC->MapYaw,0);const FVector Back=Rotation.Vector(),Right=FRotationMatrix(Rotation).GetScaledAxis(EAxis::Y),Up=FRotationMatrix(Rotation).GetScaledAxis(EAxis::Z);
        const double Distance=24000.*Voyager::CentimetersPerKm/PC->MapZoom;const double Focal=FMath::Min(W,H)*1.15f;
        auto Project=[&](FVector P){const FVector D=P-Center;const double Z=FMath::Max(Distance-FVector::DotProduct(D,Back),Distance*.08f);return C+FVector2D(FVector::DotProduct(D,Right),-FVector::DotProduct(D,Up))*(Focal/Z);};
        TArray<int32> Order{0,1,2,3,4};Order.Sort([&](int32 A,int32 B){return FVector::DotProduct(Voyager::PlanetCenter(State->SystemSeed,A)-Center,Back)<FVector::DotProduct(Voyager::PlanetCenter(State->SystemSeed,B)-Center,Back);});
        for(int32 I:Order)
        {
            const FVector World=Voyager::PlanetCenter(State->SystemSeed,I);const FVector2D P=Project(World);
            const float R=FMath::Max(2.,Voyager::PlanetRadius(State->SystemSeed,I)*Focal/FMath::Max(Distance-FVector::DotProduct(World-Center,Back),Distance*.08f));
            const FLinearColor Color=Voyager::IsCityPlanet(State->SystemSeed,I)?Gold:Voyager::BiomeColor(Voyager::Biome(State->SystemSeed,I));
            Disc(P,R,Color*.30f);Disc(P-FVector2D(R*.18f,R*.12f),R*.70f,Color*.60f);
            for(int Ring=0;Ring<3;++Ring)for(int J=0;J<24;++J)
            {const double A=J*UE_TWO_PI/24,B=(J+1)*UE_TWO_PI/24;const double Flat=Ring==0?1:.3f;
                const FVector2D A2(FMath::Cos(A)*R,FMath::Sin(A)*R*Flat),B2(FMath::Cos(B)*R,FMath::Sin(B)*R*Flat);
                Line(P+(Ring==2?FVector2D(A2.Y,A2.X):A2),P+(Ring==2?FVector2D(B2.Y,B2.X):B2),I==PC->MapTarget?Cyan:Color*.8f);}
            const bool Fort=Voyager::IsHostilePlanet(State->SystemSeed,I);
            if(Full&&Inside(P))
            {
                Label(FString::Printf(TEXT("[%d] %s"),I+1,*Voyager::PlanetName(State->SystemSeed,I)),P.X+R+6*Scale,P.Y,1.2f,Fort?Threat:I==PC->MapTarget?Cyan:White);
                if(Fort)Label(TEXT("HOSTILE"),P.X+R+6*Scale,P.Y+22*Scale,1.f,Threat);
            }
        }
        const FVector2D Player=Project(Position);
        const int32 System=State->SystemSeed;
        const FVector2D Gate=Project(VoyagerCosmos::AnomalyCenter(System));
        const FVector2D BackGate=Project(VoyagerCosmos::ReturnCenter(System));
        const auto* Ship=Cast<AVoyagerShip>(Pawn);
        const bool ToGate=Ship&&Ship->WormholeCourse(System);
        const FVector2D HollowPoint=Project(VoyagerHollow::Origin);
        if(Full&&System==Voyager::HomeSystem&&Inside(HollowPoint))
        {
            const FVector2D Lead=HollowPoint+FVector2D(83,-88)*Scale;
            Line(HollowPoint,Lead,Gold,1.5f);
            Disc(HollowPoint,5*Scale,Gold);
            Label(TEXT("[T] VESPER HOLLOW"),Lead.X,Lead.Y-15*Scale,1.1f,Gold);
        }
        const FVector2D Course=Ship&&Ship->HollowCourse()?HollowPoint:ToGate?(Ship->ReturnCourse(System)?BackGate:Gate):Project(Voyager::PlanetCenter(System,PC->MapTarget));
        Line(Player,Course,FLinearColor(.2f,.7f,.85f,.45f),1);
        // The return mouth projects almost on top of world 1. A leader
        // separates its label from both the planet and the ship at low zoom.
        auto Marker=[&](FVector2D Point,bool Returning)
        {
            const FVector2D D=Point-C;
            const double Limit=FMath::Max(1.,FMath::Max(FMath::Abs(D.X)/(W*.5-30*Scale),FMath::Abs(D.Y)/(H*.5-62*Scale)));
            const FVector2D Pin=C+D/Limit;
            const FLinearColor Color=Returning?Cyan:Gold;
            Disc(Pin,(Full?10:5)*Scale,Color);
            Disc(Pin,(Full?7:3)*Scale,Ink);
            Disc(Pin,2*Scale,Color);
            if(!Full)return;
            const double Side=Pin.X>C.X?-1.:1.;
            const double Drop=Returning?(Pin.Y<Y+175*Scale?118.:-118.):(Pin.Y<Y+120*Scale?40.:-40.);
            const FVector2D End=Pin+FVector2D(Side*(Returning?50.:13.),Drop)*Scale;
            Line(Pin,End,Color);
            const int32 Link=Returning?VoyagerCosmos::Source(System):VoyagerCosmos::Destination(System);
            const FString Title=Returning?TEXT("Y   RETURN"):TEXT("B   OUTBOUND");
            Label(Title+TEXT("   /   ")+Voyager::SystemName(Link),
                End.X+(Side<0.?-230.:6.)*Scale,End.Y-9*Scale,1.1f,Color);
        };
        Marker(Gate,false);
        Marker(BackGate,true);
        Disc(Player,4*Scale,White);
        if(Full&&Inside(Player))Label(TEXT("YOU"),Player.X+6*Scale,Player.Y-16*Scale,1.f,White);
        if(Full)
        {
            const int32 Target=PC->MapTarget;
            const double Km=FMath::Max(0.,Voyager::SurfaceAltitude(State->SystemSeed,Target,Position))*.00001;
            const bool Fort=Voyager::IsHostilePlanet(State->SystemSeed,Target);
            const TCHAR* Note=Fort?TEXT("    /    HOSTILE    /    EMBER BASTION"):TEXT("");
            Label(FString::Printf(TEXT("[%d] %s    /    %.0f km%s"),Target+1,*Voyager::PlanetName(State->SystemSeed,Target),Km,Note),X+14*Scale,Y+H-52*Scale,1.35f,Fort?Threat:Gold);
        }
        Label(Full?TEXT("ARROWS rotate   +/- zoom   1-5 or [ ] select   ENTER cruise   B outbound   Y return   HOME Asterion"):TEXT("M EXPAND / HOME RETURN"),X+14*Scale,Y+H-24*Scale,1.f,Muted);
    }
    if(Full)Label(TEXT("M CLOSE     L RECALL SHIP     K HANGAR     HOME ASTERION"),X+W-440*Scale,Y+12*Scale,1.f,Muted);
    else Label(TEXT("M"),X+W-24*Scale,Y+10*Scale,1.f,White);
}
