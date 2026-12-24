#include "VoyagerHUD.h"
#include "VoyagerSuitImpact.h"
#include "VoyagerDroppedWeapon.h"
#include "VoyagerRush.h"
#include "VoyagerBastion.h"
#include "VoyagerRedoubt.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerHollowRooms.h"
#include "VoyagerHollow.h"
#include "VoyagerResidential.h"
#include "VoyagerMetro.h"
#include "VoyagerLifts.h"
#include "VoyagerExcavation.h"
#include "VoyagerCityfall.h"
#include "GameFramework/PlayerState.h"
#include "VoyagerLaw.h"
#include "VoyagerCharacter.h"
#include "VoyagerVoice.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerMissileRack.h"
#include "VoyagerHangar.h"
#include "VoyagerCosmos.h"
#include "VoyagerWorld.h"
#include "VoyagerData.h"
#include "VoyagerSettlement.h"
#include "VoyagerWildlife.h"
#include "VoyagerCitizen.h"
#include "VoyagerMovement.h"
#include "Camera/CameraComponent.h"
#include "VoyagerArsenal.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"

void AVoyagerHUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas || !GEngine || !GetWorld()) return;
    auto* PC = Cast<AVoyagerController>(GetOwningPlayerController());
    auto* State = GetWorld()->GetGameState<AVoyagerState>();
    if (!PC || !State) return;
    APawn* Pawn = PC->GetPawn();
    auto* Explorer = Cast<AVoyagerCharacter>(Pawn);
    auto* Ship = Cast<AVoyagerShip>(Pawn);
    const float W = Canvas->SizeX, H = Canvas->SizeY;
    const float S = FMath::Max(.1f, FMath::Min(W / 1600.f, H / 900.f));
    const bool Flying=Ship&&Ship->Missiles&&!Ship->bLanded&&!Ship->bCruising&&!State->bTransitioning;
    const bool MissileThreat=Flying&&(Ship->Missiles->Incoming()||Ship->Missiles->EnemyLockFraction()>0);
    if(PC->bNavigationOpen&&!State->bTransitioning)
    {
        DrawNavigation(PC);
        if(Pawn&&Voyager::IsHostilePlanet(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,Pawn->GetActorLocation())))
            DrawBastion(PC,State,S,MissileThreat?143.f:98.f,true);
        if(MissileThreat)DrawMissileWarning(PC,Ship,S);
        return;
    }
    auto* Expedition = PC->GetPlayerState<AVoyagerPlayerState>();
    const FVector Position = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;
    const int32 NearestPlanet = Voyager::NearestPlanet(State->SystemSeed, Position);
    const double AltitudeCm = FMath::Max(0.0, double(Ship ? Ship->SurfaceAltitude() : Voyager::SurfaceAltitude(State->SystemSeed, NearestPlanet, Position)));
    const double AltitudeKm = AltitudeCm / 100000.0;
    const double AtmosphereCm = Voyager::AtmosphereHeight;
    const bool bSpace = AltitudeCm >= AtmosphereCm;
    const bool bNearGround = AltitudeCm < 1000.0;
    const float AirDensity = Voyager::AtmosphereDensity(AltitudeCm);
    const TCHAR* Zone = bNearGround ? TEXT("SURFACE") : AltitudeCm < AtmosphereCm ? TEXT("ATMOSPHERE") : AltitudeKm < 90.0 ? TEXT("EXOSPHERE") : TEXT("ORBITAL SPACE");
    const double SampleTime = GetWorld()->GetTimeSeconds();
    const double SampleDelta = SampleTime - PreviousSampleTime;
    if (Pawn && TrackedPawn.Get() == Pawn && PreviousSystem == State->SystemSeed && SampleDelta > .00001 && !State->bTransitioning)
    {
        const FVector Velocity = Pawn->GetVelocity();
        DisplayedSpeedCm += (Velocity.Size() - DisplayedSpeedCm) * FMath::Clamp(SampleDelta * 7.0, 0.0, 1.0);
        RadialSpeedCm = FVector::DotProduct(Velocity, Voyager::SurfaceNormal(State->SystemSeed, NearestPlanet, Position));
    }
    else if(!Pawn || TrackedPawn.Get()!=Pawn || PreviousSystem!=State->SystemSeed || State->bTransitioning)
    { DisplayedSpeedCm = 0.0; RadialSpeedCm = 0.0; }
    TrackedPawn = Pawn; PreviousSampleTime = SampleTime; PreviousSystem = State->SystemSeed;
    const bool bReentry = AltitudeCm > 100000.0 && AltitudeCm < AtmosphereCm && RadialSpeedCm < -20000.0;
    const float VW = W / S, VH = H / S;
    const FLinearColor White(.91f, .97f, 1.f), Muted(.49f, .65f, .71f), Mint(.37f, 1.f, .79f);
    const FLinearColor Amber(1.f, .70f, .30f), Red(1.f, .34f, .27f), Dark(.008f, .018f, .033f, .88f);
    const FLinearColor Line(.18f, .34f, .40f, .7f), Track(.12f, .20f, .25f, .85f);
    auto Rect = [&](float X, float Y, float Width, float Height, FLinearColor C)
    { DrawRect(C, X * S, Y * S, Width * S, Height * S); };
    auto Text = [&](const FString& T, float X, float Y, float Size, FLinearColor C)
    { DrawText(T, C, X * S, Y * S, GEngine->GetMediumFont(), Size * S * 1.8f, false); };
    auto Center = [&](const FString& T, float X, float Y, float Size, FLinearColor C, float MaxWidth = 0.f)
    {
        float TW = 0, TH = 0;
        GetTextSize(T, TW, TH, GEngine->GetMediumFont(), Size * S * 1.8f);
        const float Available = (MaxWidth > 0.f ? MaxWidth : VW - 80.f) * S;
        if (TW > Available) { Size *= Available / TW; TW = Available; }
        DrawText(T, C, X * S - TW * .5f, Y * S, GEngine->GetMediumFont(), Size * S * 1.8f, false);
    };
    auto Stroke = [&](float X1, float Y1, float X2, float Y2, FLinearColor C, float Thickness = 1.f)
    { DrawLine(X1 * S, Y1 * S, X2 * S, Y2 * S, C, Thickness * S); };
    auto Panel = [&](float X, float Y, float Width, float Height)
    { Rect(X, Y, Width, Height, Dark); Rect(X, Y, Width, 1, Line); };
    auto Bar = [&](float X, float Y, float Width, float Value, FLinearColor C)
    { Rect(X, Y, Width, 4, Track); Rect(X, Y, Width * FMath::Clamp(Value, 0.f, 1.f), 4, C); };

    auto DrawPilotSight=[&]()
    {
        const float X=VW*.5f,Y=VH*.5f;
        Stroke(X-11,Y,X-4,Y,Mint,1.5f);
        Stroke(X+4,Y,X+11,Y,Mint,1.5f);
        Rect(X-1,Y-1,2,2,White);
    };
    auto DrawQuickSlots=[&]()
    {
        int32 Slots=VoyagerHotbar::CarbineSlot;
        if(Expedition)for(int32 I=VoyagerHotbar::CarbineSlot;I<VoyagerHotbar::Count;++I)
            Slots+=Expedition->ItemCount(EVoyagerItem(VoyagerHotbar::Item(I)))>0;
        const float Gap=6,SlotW=FMath::Min(76.f,(VW-686.f)/Slots-Gap),Left=VW*.5f-(Slots*(SlotW+Gap)-Gap)*.5f,Top=VH-78;
        const int32 Equipped=Explorer->QuickSlot();
        int32 Column=0;
        for(int32 I=0;I<VoyagerHotbar::Count;++I)
        {
            const int32 Item=VoyagerHotbar::Item(I),Count=Item>=0&&Expedition?Expedition->ItemCount(EVoyagerItem(Item)):0;
            if(I>=VoyagerHotbar::CarbineSlot&&!Count)continue;
            const float X=Left+Column++*(SlotW+Gap);const bool Selected=Equipped==I;
            Panel(X,Top,SlotW,49);if(Selected)Rect(X,Top+46,SlotW,3,Mint);
            Text(VoyagerHotbar::Key(I),X+5,Top+3,.45f,Selected?Mint:Muted);
            Center(VoyagerHotbar::Label(I),X+SlotW*.5f,Top+18,.43f,(Item<0||Count>0)?White:Muted,SlotW-4.f);
            if(Item>=0&&I<VoyagerHotbar::CarbineSlot)Text(FString::FromInt(Count),X+SlotW-24,Top+2,.46f,Count>0?Mint:Muted);
        }
    };
    // Leave the lens and the flight path clear on both sides of the cockpit glass.
    const int32 System=State->SystemSeed;
    const bool Bastion=Pawn&&Voyager::IsHostilePlanet(System,NearestPlanet);
    const bool Contested=(State->BastionMask&AVoyagerBastion::All)!=AVoyagerBastion::All;
    const bool InVault=Bastion&&Explorer&&AVoyagerRedoubt::Inside(Position);
    const auto VaultPrompt=[&](){return Bastion&&Explorer?AVoyagerRedoubt::Prompt(Explorer):FString();};
    const auto ShowBastion=[&](float Top,bool WarningsOnly=false)
    {
        if(Bastion&&!State->bTransitioning&&!PC->bMenuVisible&&!PC->bCityPhoneVisible&&!PC->bBackpackVisible)
            DrawBastion(PC,State,S,Top,WarningsOnly);
    };
    if(State->bTransitioning&&State->bWormholeTransit)
    {
        Center((State->bReturnTransit?TEXT("RETURN    /    "):TEXT("TRANSIT    /    "))+State->TransitionLabel,
            VW*.5f,VH-63,.57f,White);
        return;
    }
    // The resident owns the lower third. Skip unrelated map and targeting
    // passes during ordinary conversation, but keep danger visible.
    if(Explorer&&PC->ConversationTime>0&&PC->ConversationTarget.IsValid()&&!State->bTransitioning&&
       (!PC->bMenuVisible||PC->IsAskingQuestion()))
    {
        const bool Asking=PC->IsAskingQuestion();
        const float BoxWidth=FMath::Min(890.f,VW-100.f),Left=(VW-BoxWidth)*.5f,Top=VH-(Asking?364.f:254.f);
        Panel(Left,Top,BoxWidth,202);
        Rect(Left,Top,3,202,Mint);
        const auto* Speaker=PC->ConversationTarget.Get();
        Text(Speaker->DisplayName(),Left+26,Top+17,.78f,White);
        float NameWidth=0,NameHeight=0;
        GetTextSize(Speaker->DisplayName(),NameWidth,NameHeight,GEngine->GetMediumFont(),.78f*S*1.8f);
        Text(Speaker->RoleName().ToUpper(),Left+46+NameWidth/S,Top+21,.52f,Mint);
        const auto& Voice=PC->DialogueVoice;
        if(Voice&&!Asking)
        {
            const bool Playing=Voice->HasAudio();
            const FString Badge=Playing?FString(TEXT("SPEAKING")):Voice->Status();
            if(!Badge.IsEmpty())
            {
                float BW=0,BH=0;
                GetTextSize(Badge,BW,BH,GEngine->GetMediumFont(),.48f*S*1.8f);
                const float Room=BoxWidth-NameWidth/S-242;
                if(Room>0)
                {
                    const float Scale=FMath::Min(1.f,Room*S/FMath::Max(BW,1.f));
                    Text(Badge,Left+BoxWidth-26-BW*Scale/S,Top+21,.48f*Scale,Playing?Mint:Amber);
                }
            }
            if(!Voice->Transcript().IsEmpty())
            {
                Panel(Left,Top-41,BoxWidth,36);
                const FString Input=TEXT("YOU    ")+Voice->Transcript();
                float TW=0,TH=0;
                GetTextSize(Input,TW,TH,GEngine->GetMediumFont(),.55f*S*1.8f);
                Text(Input,Left+26,Top-32,.55f*FMath::Min(1.f,(BoxWidth-52)*S/FMath::Max(TW,1.f)),Mint);
            }
        }
        TArray<FString> Words;
        PC->ConversationSpeech.ParseIntoArrayWS(Words);
        FString CurrentLine;
        float Y=Top+54;
        const float Size=PC->ConversationSpeech.Len()>190?.62f:.71f;
        for(const FString& Word:Words)
        {
            const FString Candidate=CurrentLine.IsEmpty()?Word:CurrentLine+TEXT(" ")+Word;
            float TW=0,TH=0;
            GetTextSize(Candidate,TW,TH,GEngine->GetMediumFont(),Size*S*1.8f);
            if(TW>(BoxWidth-52)*S&&!CurrentLine.IsEmpty())
            { Text(CurrentLine,Left+26,Y,Size,White);Y+=24;CurrentLine=Word; }
            else CurrentLine=Candidate;
        }
        if(!CurrentLine.IsEmpty())Text(CurrentLine,Left+26,Y,Size,White);
        Rect(Left+26,Top+156,BoxWidth-52,1,Line);
        if(Asking)
        {
            Text(TEXT("ASK ABOUT  /  WORK    HOME    SUPPLIES    SHIPS    EXPLORATION"),Left+26,Top+173,.5f,Mint);
            Text(FString::Printf(TEXT("%.0f s"),PC->ConversationTime),Left+BoxWidth-70,Top+172,.53f,Muted);
        }
        else
        {
            Text(TEXT("1  GREET     2  LIFE     3  ADVICE     4  TYPE     HOLD T  TALK     F7  VOICE"),Left+26,Top+171,.53f,Mint);
            Text(TEXT("BACKSPACE  END"),Left+BoxWidth-152,Top+172,.49f,Muted);
        }
        if(Explorer->Health<100.f||(Expedition&&Expedition->WantedStars))
        {
            Panel(25,25,320,50);
            Text(FString::Printf(TEXT("HEALTH  %.0f"),Explorer->Health),42,41,.60f,White);
            if(Expedition&&Expedition->WantedStars)
                Text(FString::Printf(TEXT("WANTED  %d"),Expedition->WantedStars),192,41,.60f,Amber);
        }
        return;
    }
    if(!PC->bMenuVisible&&!PC->bCityPhoneVisible&&!State->bTransitioning&&(Explorer||Ship)&&
       (VoyagerHollow::Near(System,Position)||(Ship&&Ship->HollowCourse())))
    {
        const FVector Here=Position-VoyagerHollow::Origin;
        const bool Guided=Ship&&Ship->HollowCourse();
        const bool InPort=Here.SizeSquared()<FMath::Square(82000.);
        const bool Apron=VoyagerHollow::Apron(Position);
        Panel(32,27,316,78);
        Text(TEXT("V E S P E R    /    H O L L O W"),48,39,.63f,White);
        Text(InPort?TEXT("LUMEN REACH   /   PORT"):TEXT("ASTERION   /   ORBITAL COLONY"),48,73,.49f,Mint);
        FString Hint;
        if(Ship)
        {
            Panel(VW-286,27,254,78);
            Text(FString::Printf(TEXT("%.0f m/s   /   %s"),Ship->GetVelocity().Size()*.01,
                Guided?TEXT("GUIDANCE"):TEXT("MANUAL")),VW-270,39,.59f,White);
            Text(InPort?FString::Printf(TEXT("DECK    %+.0f m"),Here.Z*.01):
                FString::Printf(TEXT("PORT    %.2f km"),Here.Size()*.00001),VW-270,73,.52f,Mint);
            if(Ship->WalkingDeck()||Ship->InFreeLook())Hint=Ship->InteriorPrompt();
            else if(Ship->bLanded)Hint=TEXT("SPACE   LAUNCH     /     E   DISEMBARK");
            else if(Guided)Hint=Ship->HollowDocking()?TEXT("INBOUND    /    LUMEN REACH       T   CANCEL"):
                TEXT("VESPER APPROACH       T   CANCEL");
            else if(Apron&&Here.Z>0&&Here.Z<1000)Hint=Ship->GetVelocity().Size()<500?
                TEXT("E   LAND & DISEMBARK     /     SPACE   LIFT"):TEXT("S   BRAKE BELOW 5 m/s");
            else if(Apron)Hint=TEXT("CTRL   DESCEND TO 10 m     /     SPACE   CLIMB TO 135 m FOR EXIT");
            else if(Here.X<-28500.&&VoyagerHollow::InLane(Position))Hint=TEXT("T   GUIDE TO PORT     /     W   FLY THROUGH THE GATE");
            else if(Here.SizeSquared()>FMath::Square(VoyagerHollow::HullRadius))
                Hint=TEXT("T   VESPER APPROACH     /     J   CRUISE TO PLANET");
            else Hint=TEXT("FOLLOW BLUE LAMPS AT 135 m     /     LAND AT THE WEST APRON");
            if(Ship->InFreeLook())DrawPilotSight();
            else if(!Guided&&!Ship->bLanded&&!Ship->WalkingDeck())
            {
                Stroke(VW*.5f-7,VH*.5f,VW*.5f+7,VH*.5f,White,1.35f);
                Stroke(VW*.5f,VH*.5f-7,VW*.5f,VH*.5f+7,White,1.35f);
            }
        }
        else
        {
            const int64 Site=VoyagerHollow::Site(Position);
            Hint=Site!=VoyagerHollow::Discovery?FString::Printf(TEXT("F   SCAN    /    %s    /    FOLLOW LIGHTS BACK TO PORT"),VoyagerHollow::SiteName(Site)):
                FMath::Abs(Here.X)<2500.?TEXT("FOLLOW THE LIT PATHS TO THE CRYSTAL CAVES    /    F   SCAN"):
                FMath::Abs(FMath::Abs(Here.Y)-11400.)<2800.?TEXT("E   TRADE AT COUNTERS    /    CAVES AT THE CENTRAL CROSSING"):
                TEXT("F   SCAN    /    FOLLOW THE BRASS PATHS TO THE MARKETS");
            if(const auto* Offer=VoyagerHollow::CounterAt(Position))
                Hint=FString::Printf(TEXT("E   BUY %s     /     %d MINERALS"),Offer->Name,Offer->Price);
            for(TActorIterator<AVoyagerShip> It(GetWorld());It;++It)if(It->GetOwner()==PC)
            {
                if(It->BoardingDistance(Position)<It->Reach())Hint=TEXT("E   BOARD     /     G   CABIN     /     F   SCAN VESPER HOLLOW");
                else
                {
                    Panel(VW-306,27,274,56);
                    const FVector Offset=It->GetActorLocation()-Position;
                    const FVector Relative=PC->GetControlRotation().UnrotateVector(Offset);
                    const float Angle=FMath::RadiansToDegrees(FMath::Atan2(float(Relative.Y),float(Relative.X)));
                    Text(FString::Printf(TEXT("SHIP  %.0f m    /    %s %.0f deg"),Offset.Size()*.01,Angle>0?TEXT("R"):TEXT("L"),FMath::Abs(Angle)),
                        VW-300,44,.55f,Mint);
                }
                break;
            }
            if(Expedition)Text(FString::Printf(TEXT("%d   MINERALS"),Expedition->Minerals),48,115,.52f,Amber);
            if(InPort)
            {
                int32 Level;
                const int32 TowerId=VoyagerHollow::FindTower(Position,Level);
                const auto* Address=VoyagerHollow::Tower(TowerId);
                const auto& View=PC->CityLifeView;
                if(Address)
                {
                    Text(Address->Name+FString::Printf(TEXT("    /    %s"),Level?*FString::Printf(TEXT("APT   %02d"),Level):TEXT("LOBBY")),48,147,.56f,White);
                    if(Level>0)
                    {
                        Hint=Explorer->HomeUsePrompt();
                        if(Hint.IsEmpty())Hint=TEXT("P   RESIDENCE    /    N   CITY GUIDE    /    TWIN LIFTS BY THE GALLERY");
                    }
                    else if(VoyagerHollow::AtCounter(Address->Rotation.UnrotateVector(Position-Address->Floor)))
                        Hint=Address->Role==5?TEXT("E   CIVIC SERVICES"):Address->Role==3?TEXT("E   EMPLOYMENT DESK"):TEXT("E   SHOP    /    FOOD, WATER AND SUPPLIES");
                    else Hint=TEXT("VISIT THE COUNTER    /    LIFTS BY ENTRANCE    /    P   PHONE");
                }
                if(const auto* Lift=AVoyagerLifts::ForPawn(Explorer))
                {
                    const FString LiftHint=Lift->Prompt(Explorer);
                    if(!LiftHint.IsEmpty())Hint=LiftHint;
                }
                if(View.CityKey==VoyagerHollow::CityKey)
                {
                    Text(FString::Printf(TEXT("%.2f CR    /    P   PHONE    /    N   GUIDE"),double(View.CreditsMinor)*.01),48,179,.5f,Mint);
                    Text(View.ClockText,48,204,.47f,White);
                    if(!Explorer->InHomeAction())DrawCityGuide(PC);
                }
                for(TActorIterator<AVoyagerHollow> It(GetWorld());It;++It)
                {
                    int32 Contact;
                    if(!It->NearbyResident(Position,Contact))continue;
                    const auto* Person=PC->HollowResidents.FindByPredicate([Contact](const auto& Row){return Row.Ordinal==Contact;});
                    if(!Person)break;
                    const int32 NameSeed=int32(Voyager::Hash(uint32(Voyager::PlanetSeed(System,5))^uint32(Contact*104729+5371))&0x7fffffff);
                    const FString Job=Person->Work>=0?FString::Printf(TEXT("WORK %02d   %02d:00-%02d:00"),Person->Work+1,Person->ShiftStart/60,Person->ShiftEnd/60):TEXT("RESIDENT");
                    Center(FString::Printf(TEXT("%s    /    HOME %02d   %s    /    %s"),*AVoyagerCitizen::ResidentName(NameSeed),Person->Home+1,*VoyagerResidential::Address(Person->HomeSlot),*Job),VW*.5f,VH-194,.52f,Mint,660);
                    break;
                }
            }
            if(!Explorer->InHomeAction())
            {
                if(const FString Drop=VoyagerDroppedWeapon::Prompt(Explorer);!Drop.IsEmpty())Hint=Drop;
                else if(const FString Vault=VaultPrompt();!Vault.IsEmpty())Hint=Vault;
            }
            DrawQuickSlots();
        }
        const float Y=VH-(Explorer?161:68);
        Panel(VW*.5f-337,Y,674,39);
        Center(Hint,VW*.5f,Y+10,.57f,White,648);
        if(PC->NoticeTime>0&&!PC->Notice.IsEmpty())Center(PC->Notice,VW*.5f,53,.56f,Amber,760);
        return;
    }
    if(Ship&&!PC->bMenuVisible&&!PC->bCityPhoneVisible&&!State->bTransitioning&&!Ship->WalkingDeck()&&
       !Ship->bCruising&&PC->Rush&&PC->Rush->Showing())
    {
        DrawRush(PC,Ship,S);
        ShowBastion(MissileThreat?301.f:185.f,true);
        if(MissileThreat)DrawMissileWarning(PC,Ship,S);
        return;
    }
    const bool PilotFighter=Flying&&Ship->IsInterceptor()&&!Ship->WalkingDeck()&&!PC->bMenuVisible&&!PC->bCityPhoneVisible;
    if(PilotFighter&&(MissileThreat||Ship->InDogfight()||(!Bastion&&(Ship->Missiles->Target()||Ship->Missiles->ReadyIn()>0))||
       Ship->ManeuverKind()||Ship->ManeuverReadyIn()>0))
    {
        DrawDogfight(PC,Ship,S,System);
        ShowBastion(147.f);
        return;
    }
    if(MissileThreat&&!PC->bMenuVisible&&!PC->bCityPhoneVisible)DrawMissileWarning(PC,Ship,S);
    auto FlareStatus=[&](float X,float Y)
    {
        if(!PilotFighter)return;
        const float Wait=Ship->Missiles->FlareReadyIn();
        const bool Released=Ship->Missiles->FlaresActive();
        Text(Released?TEXT("FLARES OUT"):Wait>0?FString::Printf(TEXT("FLARES %.1f s"),Wait):TEXT("F   FLARES"),
             X,Y,.51f,Released||Wait<=0?Mint:Amber);
    };
    if(Ship&&bSpace&&!PC->bMenuVisible&&!PC->bCityPhoneVisible&&!State->bTransitioning)
    {
        const bool Course=Ship->WormholeCourse(System);
        const FVector Back=VoyagerCosmos::ReturnCenter(System)-Position;
        const double BackRadius=VoyagerCosmos::ReturnRadius(System);
        const bool Returning=Course?Ship->ReturnCourse(System):Back.SizeSquared()<FMath::Square(5.*BackRadius);
        const double Mouth=Returning?BackRadius:VoyagerCosmos::MouthRadius(System);
        const FVector DeltaToGate=Returning?Back:VoyagerCosmos::AnomalyCenter(System)-Position;
        const double Range=DeltaToGate.Size()/Mouth;
        // A new arrival is facing away from the return mouth. Keep all
        // orbital instruments until the pilot looks at a gate or plots it.
        const bool Facing=Ship->GetActorForwardVector().Dot(DeltaToGate.GetSafeNormal())>.75;
        if(Course||(!Ship->bCruising&&Range<5.&&Facing))
        {
            const bool Enter=Ship->EnteringMouth(System);
            const bool Ready=Returning?Position.Equals(VoyagerCosmos::ReturnSurveyPoint(System),100.):
                Range>1.&&Range<=VoyagerCosmos::EntryRange;
            const int32 Linked=Returning?VoyagerCosmos::Source(System):VoyagerCosmos::Destination(System);
            const FString Label=Returning?TEXT("RETURN    /    "):TEXT("OUTBOUND    /    ");
            const FString Key=Returning?TEXT("Y"):TEXT("B");
            Panel(29,26,338,70);
            Text(Label+Voyager::SystemName(Linked),46,36,.60f,Returning?Mint:Amber);
            Text(FString::Printf(TEXT("%.1f KM TO RIM    /    %.1f KM/S"),FMath::Max(0.,Range-1.)*Mouth/100000.,DisplayedSpeedCm*.00001),46,64,.51f,White);
            Panel(VW-251,26,222,70);
            Text(Enter?TEXT("AUTO ENTRY"):Course?TEXT("APPROACH"):TEXT("MANUAL FLIGHT"),VW-234,36,.59f,Enter?Amber:Mint);
            Text(FString::Printf(TEXT("SHIELD %03d    HULL %03d"),FMath::CeilToInt(Ship->Shield),FMath::CeilToInt(Ship->Hull)),VW-234,64,.49f,White);
            FlareStatus(VW-234,106);
            if(Ship->InFreeLook())DrawPilotSight();
            const FString Hint=(Ship->WalkingDeck()||Ship->InFreeLook())?Ship->InteriorPrompt():
                Enter?Key+TEXT("   CANCEL ENTRY      /      CROSSING TAKES THE WHOLE CREW"):
                Course?Key+TEXT("   CANCEL APPROACH      /      STOPPING OUTSIDE THE RIM"):
                Ready?Key+TEXT("   ENTER WORMHOLE     /     W + SHIFT   FLY IN     /     J   LEAVE"):
                Key+TEXT("   APPROACH WORMHOLE     /     W + SHIFT   FLY IN");
            Panel(VW*.5f-318,VH-72,636,45);
            Center(Hint,VW*.5f,VH-59,.54f,White,606);
            if(!Enter&&PC->NoticeTime>0&&!PC->Notice.IsEmpty())Center(PC->Notice,VW*.5f,VH-110,.53f,White,766);
            return;
        }
    }
    if(Ship&&Ship->Inside()&&!PC->bMenuVisible&&!PC->bCityPhoneVisible&&!State->bTransitioning)
    {
        const bool Walk=Ship->WalkingDeck();
        const float Mid=VW*.5f;
        const FString Nav=Voyager::PlanetName(State->SystemSeed,Ship->TargetPlanet).ToUpper()+
            (Voyager::IsHostilePlanet(System,Ship->TargetPlanet)?TEXT(" / HOSTILE"):TEXT(""));
        const FString Location=Ship->bCruising?TEXT("AUTO  /  ")+Nav:Voyager::PlanetName(State->SystemSeed,NearestPlanet).ToUpper();
        const FString Integrity=FString::Printf(TEXT("HULL %.0f   /   SHIELD %.0f"),Ship->Hull,Ship->Shield);
        const FString Telemetry=FString::Printf(TEXT("%.2f KM   /   %.0f M/S"),AltitudeKm,DisplayedSpeedCm*.01);
        const FLinearColor Health=Ship->Hull<35?Red:White;
        if(Walk)
        {
            Panel(24,22,338,58);
            Text(Location,39,31,.62f,Mint);
            Text(Telemetry,39,54,.52f,White);
            Panel(VW-300,22,276,58);
            Text(Integrity,VW-285,31,.55f,Health);
            Text(Ship->ShipName(),VW-285,54,.48f,Muted);
            Panel(Mid-350,VH-62,700,42);
            Center(Ship->InteriorPrompt(),Mid,VH-50,.55f,Mint,675);
        }
        else
        {
            // Keep the glass clear. Put the control hint at the edge so
            // it cannot cover the gauges or the row of physical keys.
            const FLinearColor Shade(.005f,.014f,.027f,.68f);
            Rect(16,14,228,47,Shade);
            Center(Location,130,19,.55f,Mint,214);
            Center(Telemetry,130,39,.52f,White,214);
            Rect(VW-206,14,190,28,Shade);
            Center(Integrity,VW-111,20,.52f,Health,176);
            if(UVoyagerRush::CanEnter(Ship))Text(TEXT("R   SKYLINE RUSH"),32,IsValid(Ship->Missiles)&&PilotFighter?93:70,.5f,Amber);
            const FString Hint=Ship->InteriorPrompt();
            float TW=0,TH=0;
            GetTextSize(Hint,TW,TH,GEngine->GetMediumFont(),S*.94f);
            const float Span=FMath::Min(TW/S+22.f,VW*.45f);
            Rect(16,VH-40,Span,27,Shade);
            Center(Hint,16+Span*.5f,VH-34,.52f,Mint,Span-20);
        }
        if(!Walk)
        {
            DrawPilotSight();
            FVector2D Screen;
            if(!Ship->InFreeLook()&&!MissileThreat&&PC->ProjectWorldLocationToScreen(Voyager::PlanetCenter(State->SystemSeed,Ship->TargetPlanet),Screen,true))
                if(Screen.Y/S>106&&Screen.Y/S<VH-135&&Screen.X/S>130&&Screen.X/S<VW-130)
                    Center(Nav,Screen.X/S,Screen.Y/S-39,.52f,Mint);
        }
        if(Voyager::IsCityPlanet(State->SystemSeed,NearestPlanet)&&!AVoyagerHangar::Inside(Position))
            Text(bSpace?TEXT("T   VESPER HOLLOW"):TEXT("K   DOCK AT HANGAR"),VW-(Walk?274:193),Walk?90:50,.5f,Mint);
        FlareStatus(Walk?39:24,Walk?90:67);
        ShowBastion(MissileThreat?151.f:16.f);
        if(!MissileThreat&&PC->NoticeTime>0&&!PC->Notice.IsEmpty())Center(PC->Notice,Mid,91,.57f,White,800);
        if(Ship->DamageFeedback>0||Ship->Hull<35)Center(TEXT("HULL ALERT"),Mid,124,.65f,Red);
        if(Expedition&&Expedition->WantedStars>0)Text(FString::Printf(TEXT("WANTED   %d"),Expedition->WantedStars),VW-270,115,.54f,Amber);
        return;
    }
    if((Ship||Explorer)&&!PC->bMenuVisible&&!PC->bCityPhoneVisible&&!State->bTransitioning&&
       Voyager::IsCityPlanet(State->SystemSeed,NearestPlanet)&&AVoyagerHangar::Inside(Position))
    {
        const float Mid=VW*.5f;
        auto* Port=AVoyagerHangar::Find(GetWorld());
        auto* Choice=Explorer?AVoyagerHangar::Closest(Explorer):Ship;
        const bool Opening=Port&&Port->Opening();
        Panel(30,26,344,67);
        Text(TEXT("ASTERION   /   FLIGHT HANGAR"),46,35,.66f,White);
        Text(Opening?(Port->Clear()?TEXT("ROOF OPEN"):TEXT("OPENING ROOF")):(Port&&Port->Closed()?TEXT("ROOF CLOSED"):TEXT("CLOSING ROOF")),46,65,.46f,Opening?Mint:Amber);
        Panel(Mid-373,VH-98,746,75);
        Center(Choice?Choice->ShipName():TEXT("01  KESTREL    /    02  ODYSSEY    /    03  SWIFT    /    04  PEREGRINE"),Mid,VH-85,.71f,White,700);
        const FString Use=Ship?TEXT("HOLD SPACE TO LAUNCH     E EXIT     V COCKPIT"):
            Choice?TEXT("E PILOT     G WALK INSIDE"):TEXT("WALK TO A REAR HATCH");
        Center(Use+(Opening?TEXT("     O CLOSE ROOF"):TEXT("     O OPEN ROOF"))+(Explorer?TEXT("     K PLAZA"):TEXT("")),Mid,VH-53,.51f,Mint,709);
        if(!MissileThreat&&PC->NoticeTime>0&&!PC->Notice.IsEmpty())
        {
            Panel(Mid-347,28,694,45);
            Center(PC->Notice,Mid,41,.56f,White,670);
        }
        return;
    }
    if(Explorer && Explorer->InHomeAction() && !PC->bMenuVisible && !PC->bCityPhoneVisible && !State->bTransitioning)
    {
        Panel(VW*.5f-170,VH-86,340,46);
        Center(Explorer->HomeUsePrompt(),VW*.5f,VH-73,.67f,Mint);
        return;
    }
    if(SampleTime>=NextCitySample)
    {
        NextCitySample=SampleTime+.35;
        double CityDistance=DBL_MAX;
        for(int32 Site=0;Site<Voyager::CitySiteCount(State->SystemSeed,NearestPlanet);++Site)
        {
            const FVector CenterPoint=Voyager::SurfacePoint(State->SystemSeed,NearestPlanet,AVoyagerSettlement::SiteDirection(State->SystemSeed,NearestPlanet,Site));
            const double Distance=FVector::DistSquared(Position,CenterPoint);
            if(Distance<CityDistance){CityDistance=Distance;NearbySite=Site;}
        }
        CityPopulation=0;InsideBuilding=INDEX_NONE;ClosestBuilding=INDEX_NONE;InteriorName.Empty();
        for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)
            if(It->IsAlive()&&It->PlanetIndex()==NearestPlanet&&It->SiteIndex()==NearbySite)++CityPopulation;
        if(Explorer&&CityDistance<FMath::Square(50000.0))
        {
            InsideBuilding=AVoyagerSettlement::FindBuildingAt(State->SystemSeed,NearestPlanet,NearbySite,Position);
            double DoorDistance=DBL_MAX;
            for(int32 Index=0;Index<AVoyagerSettlement::BuildingCount();++Index)
            {
                FVoyagerBuildingInfo Info;
                if(!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,NearestPlanet,NearbySite,Index,Info))continue;
                if(Index==InsideBuilding)InteriorName=Info.Name;
                const double Distance=FVector::DistSquared(Position,Info.DoorOutside);
                if(Distance<DoorDistance){DoorDistance=Distance;ClosestBuilding=Index;ClosestDoor=Info.DoorOutside;}
            }
        }
    }

    // Orient a short arc toward the actual incoming shot, including while aiming.
    if(Explorer&&!State->bTransitioning)
        if(const auto* Cue=Explorer->FindComponentByClass<UVoyagerSuitImpact>())
        {
            const double Age=SampleTime-Cue->Time;
            if(Age>=0.&&Age<.68&&Cue->Power>0.f)
            {
                const FVector Up=Explorer->GetActorUpVector();
                const FVector Front=FVector::VectorPlaneProject(PC->GetControlRotation().Vector(),Up).GetSafeNormal();
                const double Angle=FMath::Atan2(Cue->Direction.Dot(Up.Cross(Front)),Cue->Direction.Dot(Front));
                const double Radius=108.+Age*36.;
                const float Fade=1.f-float(Age/.68);
                auto Point=[&](double A){return FVector2D(VW*.5+Radius*FMath::Sin(A),VH*.5-Radius*FMath::Cos(A));};
                for(int32 J=-9;J<9;++J)
                {
                    const auto A=Point(Angle+J*.045),B=Point(Angle+(J+1)*.045);
                    const float T=1.f-FMath::Abs(J+.5f)/9.f;
                    Stroke(A.X,A.Y,B.X,B.Y,FLinearColor(1.f,.105f,.033f,Fade*(.25f+.75f*T)),1.5f+T*(3.f+5.f*Cue->Power));
                }
            }
        }

    // Precision aim uses the optical sight and a small hit indicator. Keep
    // movement cues and the energy count, clear the navigation panels.
    if(Explorer&&Explorer->bWeaponMode&&Explorer->Camera->FieldOfView<72.f&&!PC->bMenuVisible&&
        !PC->bCityPhoneVisible&&!PC->bBackpackVisible&&!PC->bNavigationOpen&&!State->bTransitioning)
    {
        const float X=VW*.5f,Y=VH*.5f;
        if(Explorer->EquippedWeapon()==EVoyagerItem::Sniper)
        {
            const FLinearColor Etch(.007f,.013f,.018f,.87f);
            // Angular subtensions follow the live zoom during both transitions.
            const float Focal=X/FMath::Tan(Explorer->Camera->FieldOfView*UE_PI/360.f);
            for(float Side:{-1.f,1.f})
            {
                Stroke(X+Side*9,Y,X+Side*.098f*Focal,Y,Etch,1.3f);
                Stroke(X,Y+Side*9,X,Y+Side*.098f*Focal,Etch,1.3f);
                for(int32 I=1;I<=8;++I)
                {
                    const float Offset=Side*I*.01f*Focal,Height=I%2?3.f:6.f;
                    Stroke(X+Offset,Y-Height,X+Offset,Y+Height,Etch,1.3f);
                    Stroke(X-Height,Y+Offset,X+Height,Y+Offset,Etch,1.3f);
                }
            }
        }
        if(Explorer->EquippedWeapon()==EVoyagerItem::Shotgun)
        {
            const auto& Pattern=VoyagerArsenal::Profile(EVoyagerItem::Shotgun);
            const float Radius=X*FMath::Tan(Pattern.spread_mdeg*UE_PI/180000.f)/FMath::Tan(Explorer->Camera->FieldOfView*UE_PI/360.f);
            for(int32 I=0;I<12;++I)
            {
                const float A=I*UE_PI/6.f,B=A+.25f;
                Stroke(X+FMath::Cos(A)*Radius,Y+FMath::Sin(A)*Radius,X+FMath::Cos(B)*Radius,Y+FMath::Sin(B)*Radius,Muted,1.2f);
            }
        }
        Rect(X-2,Y-2,4,4,FLinearColor(.01f,.02f,.025f,.72f));
        Rect(X-1,Y-1,2,2,Mint);
        if(Explorer->MiningFeedback>0&&Explorer->ImpactMark)
        {
            const FLinearColor Color=Explorer->ImpactMark==3?Red:White;
            for(float A:{-1.f,1.f})for(float B:{-1.f,1.f})
                Stroke(X+A*6,Y+B*6,X+A*13,Y+B*13,Color,2.f);
        }
        Panel(32,VH-78,210,43);
        Text(FString::Printf(TEXT("SUIT  %03d     /     %02d   CELLS"),FMath::CeilToInt(Explorer->Health),PC->Magazine),46,VH-68,.62f,White);
        if(const FString Drop=VoyagerDroppedWeapon::Prompt(Explorer);!Drop.IsEmpty())
            Center(Drop,X,VH-68,.66f,Mint,580);
        else if(const FString Vault=VaultPrompt();!Vault.IsEmpty())
            Center(Vault,X,VH-68,.66f,Mint,580);
        ShowBastion(23.f,true);
        return;
    }

    // Keep the center of the view clear: navigation and expedition data live on the edges.
    Panel(16,16,420,AltitudeKm<20.0?266:213);
    Rect(32, 30, 3, 61, Mint);
    Text(TEXT("R I F T B O U N D"), 49, 28, .73f, Muted);
    Text(TEXT("V O Y A G E R"), 47, 51, 1.28f, White);
    Text(Voyager::SystemName(State->SystemSeed) + TEXT("  /  PROCEDURAL FRONTIER"), 33, 108, .62f, Muted);
    Text(Voyager::PlanetName(State->SystemSeed, NearestPlanet).ToUpper(), 32, 139, 1.22f, White);
    Text(FString::Printf(TEXT("%s  /  %s"), InVault?TEXT("UNDERGROUND"):Zone, Voyager::IsCityPlanet(State->SystemSeed,NearestPlanet)?TEXT("FROZEN FRONTIER / HOME"):Voyager::BiomeName(Voyager::Biome(State->SystemSeed, NearestPlanet))), 34, 177, .60f, Mint);
    Text(FString::Printf(TEXT("NEAREST WORLD  /  DIAMETER %.0f km"), Voyager::PlanetRadius(State->SystemSeed, NearestPlanet) * 2.0 / 100000.0), 34, 201, .49f, Muted);
    bool bDepthLine = false;
    if (Explorer)
    {
        // D-048 A1 S6: underground the altitude line reads depth; on Asterion Prime the ground
        // cannot be dug, and the nearest wild world is named. Either owns the row the local time
        // or fauna line would use (S8: the two overlapped in the rendered captures).
        const double Signed = Voyager::SurfaceAltitude(State->SystemSeed, NearestPlanet, Position);
        const auto* Store = UVoyagerExcavationSubsystem::Find(GetWorld());
        if(InVault)
        {
            Text(FString::Printf(TEXT("SURFACE LIFT    /    %.0f m"),FVector::Dist(Position,AVoyagerRedoubt::InsideDoor())*.01),34,253,.49f,Mint);
            bDepthLine=true;
        }
        else if (Signed < -200.0 && Store && Store->IsCarvedAuthoritative(State->SystemSeed, NearestPlanet, Position - Voyager::PlanetCenter(State->SystemSeed, NearestPlanet)))
        { Text(DepthReadout(Signed), 34, 253, .60f, Amber); bDepthLine = true; }
        else if (Voyager::IsCityPlanet(State->SystemSeed, NearestPlanet))
        {
            bDepthLine = true;
            int32 Wild = 1; double Best = TNumericLimits<double>::Max();
            for (int32 I = 0; I < Voyager::PlanetCount; ++I)
            {
                if (Voyager::IsCityPlanet(State->SystemSeed, I)) continue;
                const double D = FVector::DistSquared(Position, Voyager::PlanetCenter(State->SystemSeed, I));
                if (D < Best) { Best = D; Wild = I; }
            }
            Text(FString::Printf(TEXT("PROTECTED GROUND  /  DIG ON %s"), *Voyager::PlanetName(State->SystemSeed, Wild).ToUpper()), 34, 254, .49f, Muted);
        }
    }
    if(Pawn&&AltitudeKm<20.0)
    {
        const FVector SiteUp=Bastion?FVector::UpVector:AVoyagerSettlement::SiteDirection(State->SystemSeed,NearestPlanet,NearbySite);
        const FVector Site=Voyager::SurfacePoint(State->SystemSeed,NearestPlanet,SiteUp,4500.0);
        const double Distance=FVector::Dist(Position,Site)/100.0;
        if(InVault)Text(TEXT("CINDER VAULT    /    UNDERGROUND QUARTERS"),34,228,.49f,Amber);
        else if(Bastion&&Distance<900.)Text(FString::Printf(TEXT("CINDER VAULT    /    %.0f m    /    M   MAP"),FVector::Dist(Position,AVoyagerRedoubt::SurfaceDoor())*.01),34,228,.49f,Amber);
        else if(Bastion)Text(FString::Printf(TEXT("HOSTILE    /    EMBER BASTION    /    %.1f km"),Distance/1000.),34,228,.49f,Red);
        else Text(FString::Printf(TEXT("%s  /  %.1f km"),*AVoyagerSettlement::SiteName(State->SystemSeed,NearestPlanet,NearbySite),Distance/1000.0),34,228,.49f,Amber);
        FVector2D Projected;
        if(!Bastion&&Distance<20000.0&&PC->ProjectWorldLocationToScreen(Site,Projected,true))
        {
            const float X=Projected.X/S,Y=Projected.Y/S;
            if(X>375&&X<VW-360&&Y>230&&Y<VH-270)
            {
                Stroke(X-8,Y,X,Y-8,Amber);Stroke(X,Y-8,X+8,Y,Amber);
                Center(FString::Printf(TEXT("CITY  %.0f m"),Distance),X,Y+10,.48f,Amber);
            }
        }
        AVoyagerAnimal* Closest=nullptr;double Best=FMath::Square(16000.0);
        for(TActorIterator<AVoyagerAnimal> It(GetWorld());It;++It)
        {
            const double D=FVector::DistSquared(Position,It->GetActorLocation());
            if(D<Best){Best=D;Closest=*It;}
        }
        if(bDepthLine){}
        else if(CityPopulation>0&&Distance<650)
        {
            Text(FString::Printf(TEXT("LOCAL TIME %s  /  %d RESIDENTS NEARBY"),*AVoyagerCitizenManager::ClockText(GetWorld()),CityPopulation),34,253,.46f,Mint);
        }
        else if(Closest)
        {
            Text(FString::Printf(TEXT("FAUNA  /  %s  /  %.0f m"),*Closest->SpeciesName(),FMath::Sqrt(Best)/100.0),34,253,.49f,Mint);
        }
    }

    const float Right = VW - 326;
    Panel(Right, 31, 294, 98);
    Text(TEXT("YOUR EXPEDITION"), Right + 17, 43, .58f, Muted);
    Text(FString::Printf(TEXT("%04d"), Expedition ? Expedition->Minerals : 0), Right + 16, 65, 1.16f, White);
    Text(FString::Printf(TEXT("%03d"), Expedition ? Expedition->Discoveries : 0), Right + 157, 65, 1.16f, Mint);
    Text(TEXT("MINERALS"), Right + 17, 102, .48f, Muted);
    Text(TEXT("DISCOVERIES"), Right + 158, 102, .48f, Muted);
    Text(Explorer?TEXT("P  PHONE    F6  VIEW    ESC  MANUAL    F5  SAVE"):TEXT("P  CITY PHONE   /   ESC  MANUAL   /   F5  SAVE"), Right + 3, 142, .46f, Muted);

    const bool Wanted=Expedition&&Expedition->WantedStars>0;
    if(Wanted&&MissileThreat)
        Text(FString::Printf(TEXT("WANTED   %d"),Expedition->WantedStars),Right+3,161,.5f,Amber);
    if(Wanted&&!MissileThreat)
    {
        const float X=VW*.5f-145.f;
        Panel(X,22,290,103);
        for(int32 Star=0;Star<5;++Star)
        {
            const float SX=X+40+Star*52;
            const FLinearColor Color=Star<Expedition->WantedStars?(Expedition->bLawSearching?Amber:Red):Track;
            for(int32 Point=0;Point<10;++Point)
            {
                const float A=-PI*.5f+Point*PI*.2f,B=A+PI*.2f;
                const float R=Point%2?6.f:14.f,R2=Point%2?14.f:6.f;
                Stroke(SX+FMath::Cos(A)*R,49+FMath::Sin(A)*R,SX+FMath::Cos(B)*R2,49+FMath::Sin(B)*R2,Color,2.f);
            }
        }
        Center(Expedition->bLawSearching?TEXT("SEARCHING LAST KNOWN POSITION"):TEXT("WANTED / PATROL PURSUIT"),VW*.5f,74,.53f,Expedition->bLawSearching?Amber:Red,270);
        Center(Expedition->bLawSearching?FString::Printf(TEXT("Stay out of sight  /  %.0f s"),Expedition->WantedSearchSeconds):TEXT("Break line of sight to escape"),VW*.5f,98,.44f,Muted,270);
        for(TActorIterator<AVoyagerPatrolShip> It(GetWorld());It;++It)
        {
            FVector2D Screen;
            if(It->Hull>0&&It->Suspect==Expedition&&FVector::DistSquared(Position,It->GetActorLocation())<FMath::Square(200000.f)&&PC->ProjectWorldLocationToScreen(It->GetActorLocation(),Screen,true))
            {
                const float PX=Screen.X/S,PY=Screen.Y/S;
                if(PX>20&&PX<VW-20&&PY>140&&PY<VH-180)
                {Stroke(PX-12,PY-10,PX+12,PY-10,Red,2);Stroke(PX-12,PY+10,PX+12,PY+10,Red,2);Center(TEXT("PATROL"),PX,PY+16,.43f,Red);}
            }
        }
    }
    int32 NearbyPirates = 0;
    if (Pawn)
    {
        for (TActorIterator<AVoyagerPirate> It(GetWorld()); It; ++It)
        {
            if (It->Hull <= 0 || FVector::DistSquared(Pawn->GetActorLocation(), It->GetActorLocation()) >= FMath::Square(95000.f)) continue;
            ++NearbyPirates;
            FVector2D EnemyScreen;
            if (PC->ProjectWorldLocationToScreen(It->GetActorLocation(), EnemyScreen, true))
            {
                const float EX = EnemyScreen.X / S, EY = EnemyScreen.Y / S;
                if (EX > 90 && EX < VW - 90 && EY > 210 && EY < VH - 285)
                {
                    Stroke(EX - 21, EY - 21, EX - 9, EY - 21, Red, 1.4f);
                    Stroke(EX - 21, EY - 21, EX - 21, EY - 9, Red, 1.4f);
                    Stroke(EX + 21, EY + 21, EX + 9, EY + 21, Red, 1.4f);
                    Stroke(EX + 21, EY + 21, EX + 21, EY + 9, Red, 1.4f);
                    Center(TEXT("RAIDER"), EX, EY + 29, .48f, Red);
                }
            }
        }
    }
    if (NearbyPirates > 0 && !MissileThreat && !Wanted)
    {
        Panel(VW * .5f - 164, 32, 328, 49);
        Center(FString::Printf(TEXT("HOSTILE SIGNALS  /  %02d"), NearbyPirates), VW * .5f, 47, .68f, Amber);
    }

    const float CX = VW * .5f, CY = VH * .5f;
    FLinearColor Reticle = (Explorer && Explorer->MiningFeedback > 0) || (Ship && Ship->HitFeedback > 0) ? Amber : White;
    Stroke(CX - 14, CY, CX - 6, CY, Reticle, 1.5f);
    Stroke(CX + 6, CY, CX + 14, CY, Reticle, 1.5f);
    Stroke(CX, CY - 14, CX, CY - 6, Reticle, 1.5f);
    Stroke(CX, CY + 6, CX, CY + 14, Reticle, 1.5f);
    Rect(CX - 1, CY - 1, 2, 2, Reticle);
    if(Explorer&&Explorer->bWeaponMode&&Explorer->ImpactMark&&Explorer->MiningFeedback>0)
    {
        const FLinearColor Cue=Explorer->ImpactMark==3?Red:Explorer->ImpactMark==2?Amber:White;
        const float R=8.f+18.f*(.2f-Explorer->MiningFeedback);
        for(float X:{-1.f,1.f})for(float Y:{-1.f,1.f})
            Stroke(CX+R*X,CY+R*Y,CX+(R+6)*X,CY+(R+6)*Y,Cue,2.f);
    }

    FString Action, SubAction;
    // D-051: a siege draws the survivor's shield, health, weapon, team and the director's word.
    const AVoyagerCityfall* Siege = Explorer ? AVoyagerCityfall::Find(GetWorld()) : nullptr;
    if (Siege)
    {
        const FLinearColor Blue(.30f, .66f, 1.f);
        const FVoyagerSiegeSurvivor* Me = Siege->SurvivorFor(PC->PlayerState);
        const float Shield = Me ? Me->ShieldCp / 100.f : 0.f, Health = Me ? Me->HealthCp / 100.f : 0.f;
        Panel(32, VH - 155, 290, 109);
        Text(TEXT("SHIELD"), 49, VH - 142, .5f, Muted); Text(FString::Printf(TEXT("%03d"), FMath::CeilToInt(Shield)), 110, VH - 147, .9f, Shield < 1 ? Red : Blue);
        Bar(49, VH - 118, 256, Shield / FMath::Max(1.f, VoyagerSiege::Settings().Vitals.maxShieldCp / 100.f), Blue);
        Text(TEXT("HEALTH"), 49, VH - 102, .5f, Muted); Text(FString::Printf(TEXT("%03d"), FMath::CeilToInt(Health)), 110, VH - 107, .9f, Health < 30 ? Red : White);
        Bar(49, VH - 78, 256, Health / FMath::Max(1.f, VoyagerSiege::Settings().Vitals.maxHealthCp / 100.f), Health < 30 ? Red : Mint);
        if (const UVoyagerMovementComponent* Movement = Explorer->GetVoyagerMovement()) Bar(49, VH - 63, 256, Movement->GetJetpackFuel(), Muted);
        Panel(VW - 322, VH - 155, 290, 109);
        const lc::SiegeWeapon Held = Me ? lc::SiegeWeapon(FMath::Clamp(int32(Me->Weapon), 0, lc::SiegeWeaponCount - 1)) : lc::SiegeWeapon::Pistol;
        Text(VoyagerSiege::WeaponName(Held), VW - 305, VH - 140, .57f, Muted);
        const FString Rounds = !Me ? FString(TEXT("--")) : Me->ReloadMs > 0 ? FString::Printf(TEXT("RELOADING %.1f s"), Me->ReloadMs / 1000.f)
            : Me->Reserve < 0 ? FString::Printf(TEXT("%02d  /  --"), int32(Me->Magazine)) : FString::Printf(TEXT("%02d  /  %03d"), int32(Me->Magazine), int32(Me->Reserve));
        Text(Rounds, VW - 305, VH - 116, 1.1f, Me && Me->Magazine <= 0 ? Amber : White);
        Text(FString::Printf(TEXT("KILLS %d   HEADS %d   /   X Z SWITCH   R RELOAD"), Me ? Me->Kills : 0, Me ? Me->Headshots : 0), VW - 305, VH - 74, .45f, Muted);
        Panel(VW * .5f - 230, 16, 460, 58);
        Center(FString::Printf(TEXT("CITYFALL   /   STAGE %d   /   %s   /   %s"), int32(Siege->Stage) + 1, VoyagerSiege::PhaseName(lc::SiegePhase(Siege->Phase)), VoyagerSiege::WeatherName(lc::SiegeWeather(Siege->Weather))), VW * .5f, 24, .62f, Siege->Phase == uint8(lc::SiegePhase::Peak) ? Red : White, 440);
        Center(FString::Printf(TEXT("HORDE %d   NEAR %d   KILLED %d   RING %d m"), int32(Siege->HordeAlive), int32(Siege->CloseMonsters), Siege->HordeKilled, int32(Siege->RingMetres)), VW * .5f, 47, .5f, Muted, 440);
        // The way out, relative to where the survivor looks.
        {
            const FVector Up = Explorer->GetActorUpVector();
            FVector Out = Siege->FrameForward, Side = Siege->FrameRight; int32 DX = 0, DY = 0; lc::SiegeSectorDirection(Siege->EscapeSector, DX, DY);
            const FVector Escape = FVector::VectorPlaneProject(Out * DX + Side * DY, Up).GetSafeNormal(), Look = FVector::VectorPlaneProject(Explorer->GetControlRotation().Vector(), Up).GetSafeNormal();
            const double Angle = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Look, Escape), Up), FVector::DotProduct(Look, Escape)));
            const int32 Relative = ((FMath::RoundToInt(Angle / 45.0) % 8) + 8) % 8;
            Center(FString::Printf(TEXT("WAY OUT  /  %s"), VoyagerSiege::SectorName(Relative)), VW * .5f, 80, .5f, Mint, 440);
        }
        float Row = 96;
        for (const FVoyagerSiegeSurvivor& Mate : Siege->Survivors)
        {
            if (!Mate.Player || Mate.Player == PC->PlayerState) continue;
            Panel(32, Row + 190, 200, 34); Text(Mate.Player->GetPlayerName().Left(14).ToUpper(), 42, Row + 194, .42f, Mate.Life == 0 ? White : Red);
            Bar(42, Row + 210, 180, Mate.ShieldCp / 10000.f, Blue); Bar(42, Row + 216, 180, Mate.HealthCp / 10000.f, Mate.Life == 0 ? Mint : Red); Row += 40;
        }
        // Caches: a marker for the ones within reach of a short walk, a prompt beside one.
        for (TActorIterator<AVoyagerSiegeCache> It(GetWorld()); It; ++It)
        {
            if (It->bTaken) continue;
            const double Metres = FVector::Dist(It->GetActorLocation(), Explorer->GetActorLocation()) / 100.0; if (Metres > 90.0) continue;
            const FVector Screen = Canvas->Project(It->GetActorLocation() + Explorer->GetActorUpVector() * 90.0);
            if (Screen.Z > 0 && Screen.X > 0 && Screen.Y > 0 && Screen.X < W && Screen.Y < H) Center(FString::Printf(TEXT("CACHE  %d m"), FMath::RoundToInt(Metres)), Screen.X / S, Screen.Y / S, .42f, Mint, 200);
        }
        if (Siege->NearestCache(Explorer->GetActorLocation(), 340.0)) Center(TEXT("E  OPEN CACHE"), VW * .5f, VH * .5f + 42, .74f, Mint);
        // What the weather means for a survivor, in a line.
        {
            const lc::SiegeWeather Sky = lc::SiegeWeather(FMath::Clamp(int32(Siege->Weather), 0, lc::SiegeWeatherCount - 1));
            const int32 Sight = VoyagerSiege::Settings().Weather.visibilityCm[int32(Sky)] / 100;
            if (Sky == lc::SiegeWeather::AcidRain) Center(InsideBuilding != INDEX_NONE ? TEXT("ACID RAIN  /  STAY UNDER THE ROOF  /  SHIELDS DO NOT RECHARGE") : TEXT("ACID RAIN  /  GET UNDER A ROOF  /  SHIELDS DO NOT RECHARGE"), VW * .5f, 98, .5f, Red, 520);
            else if (Sky == lc::SiegeWeather::Storm) Center(FString::Printf(TEXT("STORM  /  LIGHTNING  /  SIGHT %d m  /  SHIELDS RECHARGE SLOWLY"), Sight), VW * .5f, 98, .5f, Amber, 520);
            else if (Sky == lc::SiegeWeather::Fog) Center(FString::Printf(TEXT("FOG  /  SIGHT %d m  /  THE HORDE ARRIVES UNSEEN"), Sight), VW * .5f, 98, .5f, Muted, 520);
            else if (Sky == lc::SiegeWeather::Rain) Center(FString::Printf(TEXT("RAIN  /  SIGHT %d m"), Sight), VW * .5f, 98, .5f, Muted, 520);
        }
        if (Siege->IsMarked(PC->PlayerState)) Center(TEXT("MARKED  /  THE PACK IS COMING FOR YOU"), VW * .5f, 116, .6f, Red, 440);
        if (Me && Me->Life == uint8(lc::SiegeLife::Downed))
            Center(Me->ReviveTicks > 0 ? FString::Printf(TEXT("BEING HELPED UP  %d%%"), int32(Me->ReviveTicks) * 100 / FMath::Max(1, VoyagerSiege::Settings().Vitals.reviveTicks)) : FString::Printf(TEXT("DOWN  /  BLEEDING OUT  %d s"), int32(Me->BleedTicks) / lc::SiegeTicksPerSecond), VW * .5f, VH * .5f + 60, 1.1f, Red);
        else if (Me && Me->Life == uint8(lc::SiegeLife::Dead)) Center(TEXT("YOU DIED"), VW * .5f, VH * .5f + 60, 1.3f, Red);
        if (Siege->RunState == 1) Center(TEXT("THE CITY HAS FALLEN  /  A NEW RUN BEGINS"), VW * .5f, VH * .5f + 110, .9f, Amber);
        Action = TEXT("SURVIVE  /  HOLD TOGETHER  /  REACH THE WAY OUT");
        SubAction = TEXT("LMB fire   -   R reload   -   X / Z weapon   -   E help a friend up   -   SPACE jetpack");
    }
    else if (Explorer)
    {
        Panel(32, VH - 155, 290, 109);
        Text(TEXT("EXOSUIT  /  LIFE SUPPORT"), 49, VH - 140, .57f, Muted);
        Text(FString::Printf(TEXT("%03d"), FMath::CeilToInt(Explorer->Health)), 48, VH - 119, 1.6f, Explorer->Health < 30 ? Amber : White);
        Text(TEXT("%"), 146, VH - 97, .67f, Muted);
        Bar(49, VH - 63, 256, Explorer->Health / 100.f, Explorer->Health < 30 ? Amber : Mint);
        if (const UVoyagerMovementComponent* Movement = Explorer->GetVoyagerMovement())
        {
            const float Fuel = Movement->GetJetpackFuel();
            Text(FString::Printf(TEXT("JETPACK  %03d%%"), FMath::RoundToInt(Fuel * 100.f)), 186, VH - 117, .55f, Movement->IsJetpackThrusting() ? Amber : Muted);
            Bar(186, VH - 95, 119, Fuel, Fuel < .2f ? Amber : White);
        }

        Panel(VW - 322, VH - 155, 290, 109);
        const bool Held=Explorer->HeldSupply>=0&&Explorer->HeldSupply<VoyagerItems::SupplyCount;
        const auto Weapon=Explorer->EquippedWeapon();
        const bool LootGun=VoyagerItems::IsWeapon(Weapon);
        const int32 Cost=LootGun?VoyagerArsenal::Profile(Weapon).cell_cost:1;
        const FString GunLabel=LootGun?FString::Printf(TEXT("%s   /   %d CELL%s"),*FString(VoyagerItems::Name(Weapon)).ToUpper(),Cost,Cost==1?TEXT(""):TEXT("S")):FString();
        const auto Supply=EVoyagerItem(Explorer->HeldSupply);
        Text(Held?VoyagerItems::Name(Supply):LootGun?*GunLabel:Explorer->bWeaponMode?TEXT("PULSE SIDEARM   /   ALT AIM"):TEXT("TERRAIN MULTITOOL"), VW - 305, VH - 140, .57f, Muted);
        const bool Usable=Held&&(Supply==EVoyagerItem::RawMeat||Supply==EVoyagerItem::CookedMeat||Supply==EVoyagerItem::Medkit||Supply==EVoyagerItem::DemolitionCharge||Supply==EVoyagerItem::EnergyCell);
        Text(Held?(Usable?TEXT("LMB USE / Q NEXT"):TEXT("I CRAFT / Q NEXT")):LootGun?TEXT("LMB FIRE / RMB AIM"):Explorer->bWeaponMode?TEXT("LMB FIRE / RMB BLAST"):TEXT("LMB EXTRACT / V ARM"), VW - 305, VH - 111, .82f, White);
        const FString BlastState = LootGun ? FString(TEXT("R RELOAD")) : Explorer->BlasterReadyIn() > 0 ? FString::Printf(TEXT("BLAST %.1f s"), Explorer->BlasterReadyIn()) : FString(TEXT("BLAST READY"));
        Text(Held?FString::Printf(TEXT("%d IN PACK   /   V SIDEARM"),Expedition?Expedition->ItemCount(Supply):0):Explorer->bWeaponMode?(PC->ReloadRemaining>0?FString::Printf(TEXT("RELOADING  %.1f s"),PC->ReloadRemaining):FString::Printf(TEXT("%02d / %03d CELLS   %s"),PC->Magazine,Expedition?Expedition->ItemCount(EVoyagerItem::EnergyCell):0,*BlastState)):TEXT("F SCAN / I PACK / Q EQUIP"), VW - 305, VH - 76, .55f, Mint);

        if(!Explorer->bWeaponMode&&!Explorer->ExternalViewActive())
        {
            Action = TEXT("EXPLORE  /  SCAN  /  COLLECT");
            SubAction = TEXT("WASD move   -   SHIFT sprint   -   SPACE jump, hold to jetpack   -   F6 view   -   C lens");
        }
        float NearestShip = TNumericLimits<float>::Max();
        AVoyagerShip* ParkedShip = nullptr;
        for (TActorIterator<AVoyagerShip> It(GetWorld()); It; ++It)
        {
            const float D = FVector::DistSquared(Explorer->GetActorLocation(), It->GetActorLocation());
            if (It->bLanded && It->GetOwner() == PC && D < NearestShip)
            {
                NearestShip = D;
                ParkedShip = *It;
            }
        }
        if(InVault)
        {
            Action=Explorer->bWeaponMode?TEXT("LMB   FIRE     /     ALT   AIM     /     R   RELOAD"):TEXT("V   DRAW SIDEARM");
            SubAction=TEXT("Return to the lift marked SURFACE to leave the quarters.");
        }
        else if (ParkedShip && ParkedShip->BoardingDistance(Position)<ParkedShip->Reach())
        {
            Action = TEXT("E  PILOT SHIP     /     G  ENTER CABIN");
            SubAction = ParkedShip->ShipName();
        }
        else if (ParkedShip)
        {
            FVector2D ShipScreen;
            const FVector ShipUp = Voyager::SurfaceNormal(State->SystemSeed, NearestPlanet, ParkedShip->GetActorLocation());
            bool bAhead = PC->ProjectWorldLocationToScreen(ParkedShip->GetActorLocation() + ShipUp * 180.0, ShipScreen, true);
            float SX = ShipScreen.X / S, SY = ShipScreen.Y / S;
            if (!bAhead)
            {
                FVector ViewLocation; FRotator ViewRotation;
                PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
                const float Side = FVector::DotProduct(ParkedShip->GetActorLocation() - ViewLocation, FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y));
                SX = Side >= 0 ? VW - 110 : 110;
                SY = CY;
            }
            SX = FMath::Clamp(SX, 110.f, VW - 110.f);
            SY = FMath::Clamp(SY, 230.f, VH - 270.f);
            if(SX<505.f&&SY<395.f)SX=505.f;
            Stroke(SX - 8, SY + 6, SX, SY - 8, Mint, 1.5f);
            Stroke(SX, SY - 8, SX + 8, SY + 6, Mint, 1.5f);
            Stroke(SX + 8, SY + 6, SX - 8, SY + 6, Mint, 1.5f);
            Center(FString::Printf(TEXT("SHIP  /  %.0f m    L  RECALL"), FMath::Sqrt(NearestShip) / 100.f), SX, SY + 19, .50f, Mint);
        }
        if (Explorer->Camera)
        {
            FHitResult Hit;
            FCollisionQueryParams Params(SCENE_QUERY_STAT(VoyagerToolPrompt),true,Explorer);
            const FVector Start = Explorer->Camera->GetComponentLocation();
            if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Explorer->Camera->GetForwardVector() * 1800.f, ECC_Visibility, Params))
            {
                if (auto* Resource = Cast<AVoyagerResource>(Hit.GetActor()))
                {
                    if (Resource->CanCollect())
                    {
                        Center(Resource->ResourceName(), CX, CY + 42, .74f, Mint);
                        const bool Near = Hit.Distance <= 450.f;
                        const bool Tool = !Explorer->bWeaponMode && !Held;
                        const TCHAR* Hint = Tool ? (Near ? TEXT("E COLLECT  /  HOLD LMB EXTRACT") : TEXT("HOLD LMB EXTRACT"))
                            : (Near ? TEXT("E COLLECT") : TEXT("1  EXTRACTION TOOL"));
                        Center(Hint, CX, CY + 69, .53f, White);
                    }
                }
                else if (!Explorer->bWeaponMode && Cast<AVoyagerWorld>(Hit.GetActor()) && Hit.Distance <= 450.f)
                {
                    // D-048 A1 S7: the tool bores into the ground it faces within 4.5 m.
                    if (Explorer->DigProgressPermille > 0) Center(FString::Printf(TEXT("DIG %d%%"), Explorer->DigProgressPermille / 10), CX, CY + 42, .74f, Mint);
                    else Center(TEXT("HOLD LMB  /  DIG"), CX, CY + 42, .53f, White);
                }
            }
        }
        if (Explorer->ScanPulse > 0)
        {
            const float Time = GetWorld()->GetTimeSeconds();
            const float Radius = 100.f + FMath::Fmod(Time * 180.f, 250.f);
            const FLinearColor ScanColor(.37f, 1.f, .79f, .3f);
            for (int32 I = 0; I < 64; ++I)
            {
                const float A = 2.f * PI * I / 64.f, B = 2.f * PI * (I + 1) / 64.f;
                Stroke(CX + FMath::Cos(A) * Radius, CY + FMath::Sin(A) * Radius,
                       CX + FMath::Cos(B) * Radius, CY + FMath::Sin(B) * Radius, ScanColor, 1.3f);
            }
            Center(TEXT("PLANETARY SURVEY ACTIVE"), CX, CY - 125, .67f, Mint);
            TArray<AVoyagerResource*> Deposits;
            for(TActorIterator<AVoyagerResource> It(GetWorld());It;++It)if(It->bBuried&&!It->bExposed&&!It->bHarvested&&FVector::DistSquared(Position,It->GetActorLocation())<FMath::Square(120000.))Deposits.Add(*It);
            Deposits.Sort([&](const AVoyagerResource& A,const AVoyagerResource& B){return FVector::DistSquared(Position,A.GetActorLocation())<FVector::DistSquared(Position,B.GetActorLocation());});
            for(int32 I=0;I<FMath::Min(4,Deposits.Num());++I){auto* Deposit=Deposits[I];FVector2D P;if(!PC->ProjectWorldLocationToScreen(Deposit->GetActorLocation(),P,true))continue;
                const float X=P.X/S,Y=P.Y/S;const double Depth=FMath::Max(0.,-Voyager::SurfaceAltitude(State->SystemSeed,NearestPlanet,Deposit->GetActorLocation())/100.);
                if(X>60&&X<VW-60&&Y>120&&Y<VH-250){Stroke(X-7,Y,X,Y-7,Amber);Stroke(X,Y-7,X+7,Y,Amber);Stroke(X+7,Y,X,Y+7,Amber);Stroke(X,Y+7,X-7,Y,Amber);Center(FString::Printf(TEXT("BURIED ORE / %.0f m / DEPTH %.0f m"),FVector::Dist(Position,Deposit->GetActorLocation())/100.,Depth),X,Y+15,.47f,Amber);}}

        }
    }

    if (Ship)
    {
        const float TelemetryX = VW - 322;
        const double SpeedMeters = DisplayedSpeedCm / 100.0;
        const bool bKilometersPerSecond = SpeedMeters >= 1000.0;
        Panel(TelemetryX, VH - 224, 290, 178);
        const FString TelemetryTitle=Ship->bCruising?TEXT("AUTOPILOT  /  CRUISE"):
            Ship->IsInterceptor()?Ship->ShipName():TEXT("STARSHIP TELEMETRY");
        Text(TelemetryTitle, TelemetryX + 17, VH - 208, .57f, Muted);
        Text(bKilometersPerSecond ? FString::Printf(TEXT("%.1f"), SpeedMeters / 1000.0) : FString::Printf(TEXT("%.0f"), SpeedMeters), TelemetryX + 16, VH - 185, 1.5f, White);
        Text(bKilometersPerSecond ? TEXT("km/s") : TEXT("m/s"), TelemetryX + 183, VH - 163, .61f, Muted);
        Text(FString::Printf(TEXT("SHIELD  %03d"), FMath::CeilToInt(Ship->Shield)), TelemetryX + 17, VH - 125, .59f, Mint);
        Text(Ship->BlasterReadyIn() > 0 ? FString::Printf(TEXT("BLASTER %.1f s"), Ship->BlasterReadyIn()) : FString(TEXT("BLASTER READY")),
            TelemetryX + 150, VH - 125, .59f, Ship->BlasterReadyIn() > 0 ? Muted : Amber);
        Bar(TelemetryX + 17, VH - 101, 254, Ship->Shield / 100.f, Mint);
        Text(FString::Printf(TEXT("HULL     %03d"), FMath::CeilToInt(Ship->Hull)), TelemetryX + 17, VH - 88, .59f, Ship->Hull < 35 ? Red : White);
        FlareStatus(TelemetryX+150,VH-88);
        Bar(TelemetryX + 17, VH - 63, 254, Ship->Hull / 100.f, Ship->Hull < 35 ? Red : White);

        // Flight context always belongs to the closest physical body. Navigation
        // selection changes the destination only, never these altitude readings.
        Panel(Right, 185, 294, 179);
        Text(TEXT("ALTITUDE ABOVE LOCAL TERRAIN"), Right + 17, 199, .53f, Muted);
        Text(AltitudeCm < 100000.0 ? FString::Printf(TEXT("%.0f m"), AltitudeCm / 100.0) : FString::Printf(TEXT("%.2f km"), AltitudeKm), Right + 16, 226, 1.22f, White);
        Text(bReentry ? TEXT("REENTRY  /  DESCENDING") : Zone, Right + 17, 269, .65f, bReentry ? Amber : Mint);
        Text(FString::Printf(TEXT("AIR DENSITY  %.1f%%"), AirDensity * 100.f), Right + 17, 299, .53f, Muted);
        Bar(Right + 17, 326, 260, AirDensity, bReentry ? Amber : Mint);
        Text(TEXT("60 km  /  OUTER ATMOSPHERE"), Right + 17, 341, .47f, Muted);

        const int32 Target = FMath::Clamp(Ship->TargetPlanet, 0, Voyager::PlanetCount - 1);
        Panel(32, VH - 264, 337, 218);
        Text(System==Voyager::HomeSystem?TEXT("T   VESPER HOLLOW   /   ORBIT"):TEXT("SYSTEM NAVIGATION"), 49, VH - 249, .57f, Muted);
        Text(TEXT("TAB  SELECT DESTINATION"), 49, VH - 225, .52f, Mint);
        for (int32 I = 0; I < Voyager::PlanetCount; ++I)
        {
            const float Y = VH - 196 + I * 29.f;
            if (I == Target) { Rect(42, Y - 3, 317, 28, FLinearColor(.06f, .25f, .23f, .8f)); Rect(42, Y - 3, 2, 28, Mint); }
            Text(FString::Printf(TEXT("%02d"), I + 1), 52, Y, .57f, I == Target ? Mint : Muted);
            Text(Voyager::PlanetName(State->SystemSeed, I), 88, Y, .64f, I == Target ? White : Muted);
            if(Voyager::IsHostilePlanet(System,I))Text(TEXT("HOSTILE"),211,Y+2,.43f,Red);
            if (I == NearestPlanet) Text(TEXT("LOCAL"), 290, Y + 2, .43f, Mint);
        }

        const FVector Destination = Voyager::PlanetCenter(State->SystemSeed, Target);
        const double SurfaceDistance = FMath::Max(0.0, FVector::Dist(Position, Destination) - Voyager::PlanetRadius(State->SystemSeed, Target));
        if (Ship->bLanded)
        {
            Action = TEXT("SPACE  LAUNCH    /    E  DISEMBARK");
            SubAction = UVoyagerRush::CanEnter(Ship)?TEXT("R   SKYLINE RUSH     /     Fly eight gates for minerals"):
                TEXT("Your ship rises away from the planet beneath you.");
        }
        else if (Voyager::IsCityPlanet(State->SystemSeed,NearestPlanet)&&AVoyagerHangar::OverPad(Position))
        {
            Action=TEXT("K  DOCK IN HANGAR");
            SubAction=TEXT("Automatic berth assignment   /   SPACE rise");
        }
        else if (bNearGround)
        {
            Action = TEXT("E  LAND & DISEMBARK    /    SPACE  RISE");
            SubAction = TEXT("Brake below 5 m/s. Choose a clear, even slope with room to exit.");
        }
        else if (Ship->bCruising)
        {
            Action = TEXT("CRUISE TO ") + Voyager::PlanetName(State->SystemSeed, Target).ToUpper();
            SubAction = TEXT("Continuous flight to 90 km altitude  /  J cancel cruise");
        }
        else if (Bastion&&Contested&&AltitudeKm<3.&&FVector::DistSquared(Position,AVoyagerBastion::Center())<FMath::Square(260000.))
        {
            const bool Guns=(State->BastionMask&7)!=7;
            Action=Guns?TEXT("LMB   LASERS     /     RMB   BLASTER"):TEXT("CTRL   DESCEND     /     S   BRAKE");
            SubAction=Guns?TEXT("Aim for the turret heads. Strafe after the lock warning."):
                TEXT("Land below 10 m and 5 m/s with E. Draw your sidearm with V.");
        }
        else if (!bSpace)
        {
            Action = bReentry ? TEXT("REENTRY    /    CTRL  DESCEND    /    S  BRAKE") : TEXT("SPACE  CLIMB    /    CTRL  DESCEND");
            SubAction = UVoyagerRush::CanEnter(Ship)?TEXT("R   SKYLINE RUSH    /    Fly eight gates for minerals    /    SHIFT boost"):
                TEXT("SHIFT boosts ascent  /  Cruise becomes available above 60 km");
        }
        else
        {
            Action = TEXT("J  CRUISE TO SELECTED PLANET");
            SubAction = TEXT("TAB select world   -   CTRL descend   -   B outbound   -   Y return   -   H next star");
        }

        // A destination marker is useful in transit. Hide a selected local
        // planet's center below your feet while flying through its atmosphere.
        if ((Target != NearestPlanet || bSpace)&&(!Bastion||bSpace||Ship->bCruising||AltitudeKm>3.||!Contested))
        {
            FVector2D Projected;
            const bool bVisible = PC->ProjectWorldLocationToScreen(Destination, Projected, true);
            float PX = Projected.X / S, PY = Projected.Y / S;
            const float XMin = 420.f, XMax = VW - 380.f, YMin = 235.f, YMax = VH - 300.f;
            const bool bOnScreen = bVisible && PX > XMin && PX < XMax && PY > YMin && PY < YMax;
            if (!bOnScreen)
            {
                FVector ViewLocation; FRotator ViewRotation;
                PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
                const FVector Direction = (Destination - ViewLocation).GetSafeNormal();
                const FRotationMatrix Rotation(ViewRotation);
                float DX = FVector::DotProduct(Direction, Rotation.GetUnitAxis(EAxis::Y));
                float DY = -FVector::DotProduct(Direction, Rotation.GetUnitAxis(EAxis::Z));
                if (FMath::Abs(DX) + FMath::Abs(DY) < .05f) DX = 1.f;
                const float EdgeX = FMath::Max(80.f, (XMax - XMin) * .5f);
                const float EdgeY = FMath::Max(60.f, (YMax - YMin) * .5f);
                const float Factor = 1.f / FMath::Max(FMath::Abs(DX) / EdgeX, FMath::Abs(DY) / EdgeY);
                PX = (XMin + XMax) * .5f + DX * Factor;
                PY = (YMin + YMax) * .5f + DY * Factor;
            }
            const bool HostileTarget=Voyager::IsHostilePlanet(System,Target);
            const FLinearColor Marker = HostileTarget?Red:Ship->bCruising ? Mint : White;
            Stroke(PX, PY - 12, PX + 12, PY, Marker, 1.5f);
            Stroke(PX + 12, PY, PX, PY + 12, Marker, 1.5f);
            Stroke(PX, PY + 12, PX - 12, PY, Marker, 1.5f);
            Stroke(PX - 12, PY, PX, PY - 12, Marker, 1.5f);
            Center(Voyager::PlanetName(State->SystemSeed, Target).ToUpper()+(HostileTarget?TEXT("  /  HOSTILE"):TEXT("")), PX, PY + 24, .71f, Marker);
            Center(FString::Printf(TEXT("%.1f km TO SURFACE"), SurfaceDistance / 100000.0), PX, PY + 51, .52f, Muted);
            Center(FString::Printf(TEXT("DIAMETER %.0f km"), Voyager::PlanetRadius(State->SystemSeed, Target) * 2.0 / 100000.0), PX, PY + 72, .46f, Muted);
        }
    }

    if(Explorer)
    {
        const FString Use=InsideBuilding==INDEX_NONE?FString():Explorer->HomeUsePrompt();
        if(!Use.IsEmpty())
        {
            Action=Use;
            SubAction=TEXT("P  CITY PHONE / NEEDS AND HOUSEHOLD");
        }
        else if(auto* Animal=Explorer->FocusedAnimal())
        {
            Action=TEXT("E  HARVEST MEAT, HIDE AND BONE");
            SubAction=TEXT("I backpack / cook at your ship or a cafe / craft supplies");
        }
        else if(auto* Citizen=Explorer->FocusedCitizen())
        {
            Action=TEXT("E  TALK TO ")+Citizen->DisplayName().ToUpper();
            SubAction=Citizen->RoleName()+TEXT("  /  ")+Citizen->ActivityName();
        }
        else if(InsideBuilding!=INDEX_NONE)
        {
            Action=InteriorName.ToUpper();
            // D-051: an evacuated building holds supplies, not residents.
            SubAction=Siege?TEXT("Search for supply caches  /  the horde comes in by the door or through the wall"):TEXT("Explore the interior  /  E talk to residents");
        }
        else if(ClosestBuilding!=INDEX_NONE&&FVector::DistSquared(Position,ClosestDoor)<FMath::Square(8500.0))
        {
            FVector2D DoorScreen;
            if(PC->ProjectWorldLocationToScreen(ClosestDoor+Explorer->GetActorUpVector()*300,DoorScreen,true))
            {
                const float X=DoorScreen.X/S,Y=DoorScreen.Y/S;
                if(X>450&&X<VW-340&&Y>290&&Y<VH-250)
                    Center(TEXT("OPEN ENTRANCE"),X,Y,.46f,Amber);
            }
        }
    }
    if(Explorer)if(auto* Metro=AVoyagerMetro::Find(GetWorld())){const FString Transit=Metro->Prompt(Explorer);if(!Transit.IsEmpty()){Action=Transit;SubAction=TEXT("SOUTH GATE / NORTH GATE  -  CAPITAL LINE");}}
    if(Explorer)if(auto* Lift=AVoyagerLifts::ForPawn(Explorer)){Action=Lift->Prompt(Explorer);SubAction=TEXT("TWIN PASSENGER LIFTS / APARTMENTS AND SERVICES");}
    if(Explorer&&!Siege&&!Explorer->InHomeAction()&&!PC->bMenuVisible&&!PC->bCityPhoneVisible&&!State->bTransitioning)
    {
        const FString Drop=VoyagerDroppedWeapon::Prompt(Explorer);
        if(!Drop.IsEmpty())
        {
            Action=Drop;
            SubAction=TEXT("WHEEL  CHANGE GEAR     /     2  SIDEARM     /     R  RELOAD");
        }
        else if(const FString Vault=VaultPrompt();!Vault.IsEmpty())
        {
            Action=Vault;
            SubAction=InVault?TEXT("EMBER BASTION    /    SURFACE ACCESS"):TEXT("MILITARY QUARTERS    /    UNDERGROUND ACCESS");
        }
    }
    const bool AtHome=Voyager::IsCityPlanet(State->SystemSeed,NearestPlanet);
    if (!Action.IsEmpty())
    {
        const float ActionWidth = FMath::Min(790.f, VW - 760.f);
        const float Top=VH-(Explorer?174:Ship&&Ship->IsInterceptor()?111:149);
        Panel(CX - ActionWidth * .5f, Top, ActionWidth, 78);
        Center(Action, CX, Top+17, .77f, Mint, ActionWidth - 28);
        Center(SubAction, CX, Top+50, .48f, White, ActionWidth - 28);
    }
    if (PC->NoticeTime > 0 && !PC->Notice.IsEmpty())
    {
        const float Y=Explorer&&Explorer->ExternalViewActive()?36.f:VH-226.f;
        Panel(CX - 360, Y, 720, 52);
        Center(PC->Notice, CX, Y+16.f, .69f, White, 684);
    }
    if(Explorer&&!PC->bMenuVisible&&PC->ConversationTime<=0)
    {
        DrawQuickSlots();
    }
    const FString Footer = Ship&&Ship->IsInterceptor() ? TEXT("Z / X ROLL     C LOOP     Q GUIDED MISSILE     LMB / RMB FIRE     SHIFT BOOST     V COCKPIT     G CABIN     TAB TARGET     J CRUISE     B OUTBOUND     Y RETURN") : Ship ? TEXT("V COCKPIT   G WALK INSIDE   WASD THRUST   SHIFT BOOST   SPACE / CTRL VERTICAL   LMB / RMB FIRE   TAB TARGET   J CRUISE   B OUTBOUND   Y RETURN   H NEXT STAR") : TEXT("WASD MOVE   SHIFT SPRINT   SPACE JUMP / HOLD JETPACK   E INTERACT   1-0  -  =  /  WHEEL EQUIP   LMB USE   R RELOAD   I PACK   P PHONE");
    Center((Explorer?TEXT("L RECALL     "):FString())+(AtHome?FString(TEXT("K HANGAR     ")):FString())+Footer, CX, VH - 27, .48f, Muted);

    if (Ship && Ship->DamageFeedback > 0)
    {
        const FLinearColor DamageTint(1.f, .08f, .03f, FMath::Clamp(Ship->DamageFeedback, 0.f, 1.f) * .5f);
        Rect(0, 0, VW, 5, DamageTint);
        Rect(0, VH - 5, VW, 5, DamageTint);
        Rect(0, 0, 5, VH, DamageTint);
        Rect(VW - 5, 0, 5, VH, DamageTint);
    }

    ShowBastion(MissileThreat||Wanted||NearbyPirates?142.f:23.f);
    if(PC->bCityPhoneVisible)DrawCityPhone(PC);
    else DrawCityGuide(PC);

    DrawNavigation(PC);

    if (State->bTransitioning)
    {
        Rect(0, 0, VW, VH, FLinearColor(.005f, .012f, .026f, .95f));
        for (int32 I = 0; I < 22; ++I)
        {
            const float Y = FMath::Fmod(I * 91.f + GetWorld()->GetTimeSeconds() * (25.f + I), VH);
            const float X = FMath::Fmod(I * 263.f, VW);
            Rect(X, Y, 1.f, 18.f + I * 2.f, FLinearColor(.28f, .67f, .71f, .15f));
        }
        Center(TEXT("R I F T B O U N D   /   V O Y A G E R"), CX, VH * .31f, .67f, Muted);
        Center(State->TransitionLabel.ToUpper(), CX, VH * .44f, 1.6f, White);
        Center(TEXT("A NEW HORIZON IS FORMING"), CX, VH * .44f + 65, .65f, Mint);
        Bar(CX - 225, VH * .44f + 112, 450, 1.f - State->TransitionTime / 3.f, Mint);
        Center(Voyager::SystemName(State->SystemSeed), CX, VH * .44f + 139, .62f, Muted);
    }
}

FString AVoyagerHUD::DepthReadout(double SurfaceAltitudeCm)
{
    return FString::Printf(TEXT("UNDERGROUND  /  DEPTH %.0f m"), FMath::Max(0.0, -SurfaceAltitudeCm) / 100.0);
}
