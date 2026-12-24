#include "VoyagerCharacter.h"
#include "VoyagerHUD.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerResidential.h"
#include "VoyagerLifts.h"
#include "VoyagerCityLife.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerData.h"
#include "VoyagerMetroLayout.h"
#include "Components/InputComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace
{
FString CityCredits(int64 Minor)
{
    const int64 Absolute=Minor<0?-Minor:Minor;
    return FString::Printf(TEXT("%s%lld.%02lld"),Minor<0?TEXT("-"):TEXT(""),Absolute/100,Absolute%100);
}
const TCHAR* CityGuideName(int32 Target)
{
    static const TCHAR* Names[]={TEXT("OFF"),TEXT("HOME"),TEXT("WORK"),TEXT("MARKET"),TEXT("CIVIC SECURITY")};
    return Names[FMath::Clamp(Target,0,4)];
}
}

void AVoyagerController::ClientOpenHollowDesk_Implementation(int32 Page)
{
    if(bMenuVisible||bCityPhoneVisible||!GetPawn())return;
    CityPhonePage=FMath::Clamp(Page,1,3);
    ToggleCityPhone();
}

void AVoyagerController::ToggleCityPhone()
{
    if(bBackpackVisible&&bCityPhoneVisible){bBackpackVisible=false;return;}
    if(bCityPhoneVisible){CloseCityPhone();return;}
    if(!IsLocalController()||bMenuVisible||!GetPawn())return;
    CloseConversation();
    CityPhonePawn=GetPawn();
    // Release held tools, jumping and boost before removing the pawn's input.
    // The controller keeps receiving the phone keys while both pawn types are gated.
    if(UInputComponent* PawnInput=GetPawn()->InputComponent)
    {
        for(int32 Index=0;Index<PawnInput->GetNumActionBindings();++Index)
        {
            const auto& Binding=PawnInput->GetActionBinding(Index);
            if(Binding.KeyEvent==IE_Released)Binding.ActionDelegate.Execute(EKeys::Invalid);
        }
        for(auto& Axis:PawnInput->AxisBindings)Axis.AxisDelegate.Execute(0.f);
    }
    FlushPressedKeys();
    bCityPhoneVisible=true;bMenuVisible=true;
    GetPawn()->DisableInput(this);
    SetIgnoreMoveInput(true);SetIgnoreLookInput(true);
}

void AVoyagerController::CloseCityPhone()
{
    bBackpackVisible=false;
    if(!bCityPhoneVisible)return;
    if(CityPhonePawn.IsValid()&&CityPhonePawn.Get()==GetPawn())CityPhonePawn->EnableInput(this);
    CityPhonePawn.Reset();bCityPhoneVisible=false;bMenuVisible=false;
    SetIgnoreMoveInput(false);SetIgnoreLookInput(false);
    FlushPressedKeys();
}

void AVoyagerController::CityPhonePreviousPage(){if(bNavigationOpen)MapYaw=FMath::Fmod(MapYaw-10.f,360.f);else if(bCityPhoneVisible&&!bBackpackVisible)CityPhonePage=(CityPhonePage+5)%6;}
void AVoyagerController::CityPhoneNextPage(){if(bNavigationOpen)MapYaw=FMath::Fmod(MapYaw+10.f,360.f);else if(bCityPhoneVisible&&!bBackpackVisible)CityPhonePage=(CityPhonePage+1)%6;}
void AVoyagerController::CityPhoneFour(){if(bCityPhoneVisible)CityPhoneAction(4);else if(ConversationTime>0)BeginQuestion();else SelectQuickSlot(3);}
void AVoyagerController::CityPhoneFive(){if(bCityPhoneVisible)CityPhoneAction(5);else SelectQuickSlot(4);}
void AVoyagerController::CityPhoneSix(){if(bCityPhoneVisible)CityPhoneAction(6);else SelectQuickSlot(5);}
void AVoyagerController::CityPhoneSeven(){if(bCityPhoneVisible)CityPhoneAction(7);else SelectQuickSlot(6);}
void AVoyagerController::CityPhoneEight(){if(bCityPhoneVisible)CityPhoneAction(8);else SelectQuickSlot(7);}
void AVoyagerController::CycleCityGuide()
{
    if(bMenuVisible&&!bCityPhoneVisible)return;
    CityGuideTarget=(CityGuideTarget+1)%5;
    Notice=FString::Printf(TEXT("City guide: %s. N cycles home, work, market, Civic Security and off."),CityGuideName(CityGuideTarget));NoticeTime=8.f;
}
void AVoyagerController::ClientReceiveCityLife_Implementation(const FVoyagerCityLifeView& View){CityLifeView=View;}
void AVoyagerController::ServerCityAction_Implementation(uint8 Action,int32 Argument)
{
    if(auto* City=AVoyagerCityLife::Find(GetWorld()))City->HandleAction(this,Action,Argument);
}
void AVoyagerController::CityPhoneAction(int32 Number)
{
    if(!bCityPhoneVisible||Number<1||Number>8)return;
    if(bBackpackVisible){ServerSurvivalAction(uint8(Number));return;}
    if(!CityLifeView.bAvailable)return;
    auto Send=[this](EVoyagerCityAction Action,int32 Argument=0){ServerCityAction(static_cast<uint8>(Action),Argument);};
    switch(CityPhonePage)
    {
    case 0:
        switch(Number)
        {
        case 1:Send(EVoyagerCityAction::ConsumeGood,0);break;
        case 2:Send(EVoyagerCityAction::ConsumeGood,1);break;
        case 3:Send(EVoyagerCityAction::ConsumeGood,7);break;
        case 4:Send(EVoyagerCityAction::Rest);break;
        case 5:Send(EVoyagerCityAction::Wash);break;
        case 6:Send(EVoyagerCityAction::Leisure);break;
        case 7:Send(EVoyagerCityAction::ConsumeGood,6);break;
        case 8:Send(EVoyagerCityAction::Recycle);break;
        }
        break;
    case 1:Send(EVoyagerCityAction::BuyGood,Number-1);break;
    case 2:
        switch(Number)
        {
        case 1:Send(EVoyagerCityAction::ApplyJob);break;
        case 2:Send(EVoyagerCityAction::StartWork);break;
        case 3:Send(EVoyagerCityAction::StopWork);break;
        case 4:Send(EVoyagerCityAction::RentHome);break;
        case 5:Send(EVoyagerCityAction::PayBills);break;
        case 6:Send(EVoyagerCityAction::SellMinerals,10);break;
        case 7:Send(EVoyagerCityAction::Recycle);break;
        case 8:CycleCityGuide();break;
        }
        break;
    case 3:if(Number==1)Send(EVoyagerCityAction::PayFine);break;
    case 5:
        if(Number==1)DirectoryCity=(DirectoryCity+14)%15;
        else if(Number==2)DirectoryCity=(DirectoryCity+1)%15;
        else if(Number==3){DirectoryWaypoint=DirectoryCity;Notice=TEXT("City destination pinned. Follow the marker on foot or aboard your ship.");NoticeTime=6;}
        else if(Number==4)DirectoryWaypoint=INDEX_NONE;
        else if((Number==5||Number==6)&&GetWorld()->GetGameState<AVoyagerState>()->SystemSeed==Voyager::HomeSystem){DirectoryWaypoint=15+Number-5;Notice=TEXT("Metro entrance pinned. Walk down the stairs, wait on the platform and press E to board.");NoticeTime=8;}
        break;
    default:break;
    }
}

void AVoyagerHUD::DrawCityPhone(AVoyagerController* PC)
{
    if(!PC||!Canvas||!GEngine)return;
    if(PC->bBackpackVisible){DrawBackpack(PC);return;}
    const float Scale=FMath::Max(.1f,FMath::Min(Canvas->SizeX/1600.f,Canvas->SizeY/900.f));
    const float ViewWidth=Canvas->SizeX/Scale,ViewHeight=Canvas->SizeY/Scale;
    const float Width=1180,Height=760,Left=(ViewWidth-Width)*.5f,Top=(ViewHeight-Height)*.5f;
    const FLinearColor White(.91f,.96f,.97f),Muted(.51f,.66f,.71f),Mint(.40f,.96f,.82f);
    const FLinearColor Amber(1.f,.73f,.39f),Red(1.f,.38f,.30f),Line(.15f,.29f,.34f);
    const FLinearColor Card(.018f,.041f,.057f,.98f),Track(.09f,.16f,.20f);
    auto Rect=[&](float X,float Y,float W,float H,FLinearColor Color){DrawRect(Color,X*Scale,Y*Scale,W*Scale,H*Scale);};
    auto Text=[&](const FString& Value,float X,float Y,float Size,FLinearColor Color,float MaxWidth=0.f)
    {
        float Actual=Size,TW=0,TH=0;
        GetTextSize(Value,TW,TH,GEngine->GetMediumFont(),Size*Scale*1.8f);
        if(MaxWidth>0&&TW>MaxWidth*Scale)Actual*=MaxWidth*Scale/TW;
        DrawText(Value,Color,X*Scale,Y*Scale,GEngine->GetMediumFont(),Actual*Scale*1.8f,false);
    };
    auto Wrap=[&](const FString& Value,float X,float Y,float MaxWidth,int32 MaxLines,FLinearColor Color,float Size=.67f)
    {
        TArray<FString> Words;Value.ParseIntoArrayWS(Words);
        FString LineText;int32 Count=0;
        for(const FString& Word:Words)
        {
            const FString Candidate=LineText.IsEmpty()?Word:LineText+TEXT(" ")+Word;
            float TW=0,TH=0;GetTextSize(Candidate,TW,TH,GEngine->GetMediumFont(),Size*Scale*1.8f);
            if(TW>MaxWidth*Scale&&!LineText.IsEmpty())
            {
                if(Count>=MaxLines-1){Text(LineText+TEXT("..."),X,Y,Size,Color,MaxWidth);return;}
                Text(LineText,X,Y,Size,Color,MaxWidth);Y+=25;LineText=Word;++Count;
            }
            else LineText=Candidate;
        }
        if(!LineText.IsEmpty())Text(LineText,X,Y,Size,Color,MaxWidth);
    };
    auto Rule=[&](float Y){Rect(Left+28,Y,Width-56,1,Line);};
    const auto& V=PC->CityLifeView;
    Rect(0,0,ViewWidth,ViewHeight,FLinearColor(.002f,.007f,.014f,.69f));
    Rect(Left,Top,Width,Height,FLinearColor(.006f,.018f,.028f,.985f));
    Rect(Left,Top,Width,2,Mint);Rect(Left,Top,3,78,Mint);
    Text(TEXT("R I F T B O U N D   /   C I T Y   L I F E"),Left+30,Top+20,.79f,White);
    Text(V.bAvailable?V.CityName:TEXT("Connecting to city services..."),Left+30,Top+57,.78f,Mint,650);
    Text(TEXT("AVAILABLE BALANCE"),Left+870,Top+15,.49f,Muted);
    Text(CityCredits(V.CreditsMinor)+TEXT("  CREDITS"),Left+870,Top+36,1.02f,White,280);
    Text(TEXT("City money / separate from expedition minerals"),Left+870,Top+69,.43f,Muted,280);
    const FString Location=V.bOnFoot&&V.bAtCity?(V.CurrentBuildingName.IsEmpty()?TEXT("City streets"):V.CurrentBuildingName):TEXT("Remote access / land to use city services");
    Text(Location,Left+30,Top+95,.55f,Muted,810);
    Text(V.ClockText,Left+1010,Top+95,.56f,Mint,140);
    static const TCHAR* Pages[]={TEXT("OVERVIEW"),TEXT("MARKET"),TEXT("WORK & HOME"),TEXT("JUSTICE"),TEXT("NEWS"),TEXT("DIRECTORY")};
    for(int32 Page=0;Page<6;++Page)
    {
        const float X=Left+28+Page*188;
        if(Page==PC->CityPhonePage){Rect(X,Top+123,178,39,Card);Rect(X,Top+160,178,2,Mint);}
        Text(Pages[Page],X+14,Top+133,.63f,Page==PC->CityPhonePage?Mint:Muted,161);
    }
    const float X=Left+30,Y=Top+185;
    if(!V.bAvailable)
    {
        Text(TEXT("Your city account is loading"),X,Y+30,.96f,White);
        Wrap(TEXT("The city keeps its own residents, shops and records. Your phone will update when its current state arrives."),X,Y+84,740,3,Muted);
    }
    else if(PC->CityPhonePage==0)
    {
        Text(TEXT("YOUR DAILY LIFE"),X,Y,.67f,Muted);
        Text(V.bWorking?TEXT("On shift"):V.bEmployed?TEXT("Employed"):TEXT("Seeking work"),X,Y+30,1.05f,White);
        Wrap(V.ShiftStatus,X,Y+72,660,2,Muted);
        Text(TEXT("HOME"),X,Y+132,.50f,Muted);
        Text(V.HomeName,X,Y+153,.70f,White,625);
        Text(TEXT("RESIDENT LINE  ")+V.PhoneNumber,X,Y+204,.50f,Muted,625);
        Text(V.bRented?TEXT("Tenancy active"):TEXT("Visit your residence to arrange tenancy"),X,Y+183,.55f,V.bRented?Mint:Amber,625);
        Text(TEXT("WORKPLACE"),X,Y+220,.50f,Muted);
        Text(V.WorkName,X,Y+241,.76f,White,625);
        Text(TEXT("PERSONAL CARE  /  USE ITEMS FROM YOUR BAG"),X,Y+295,.53f,Muted);
        const FString Care[]={TEXT("1  Eat food"),TEXT("2  Drink water"),TEXT("3  Take medicine"),TEXT("4  Rest at home"),TEXT("5  Use bathroom / wash"),FString::Printf(TEXT("6  Entertainment / %s cr"),V.Goods.IsValidIndex(5)?*CityCredits(V.Goods[5].PriceMinor):TEXT("--")),TEXT("7  Use electronics"),TEXT("8  Recycle waste")};
        for(int32 I=0;I<8;++I)
        {
            const float AX=X+(I%2)*330,AY=Y+326+(I/2)*35;
            Rect(AX,AY-4,312,30,Card);Text(Care[I],AX+10,AY,.60f,Mint,288);
        }
        const float NX=Left+756;
        Text(TEXT("WELLBEING"),NX,Y,.67f,Muted);
        Text(TEXT("Higher is better"),NX,Y+27,.52f,Muted);
        static const TCHAR* Needs[]={TEXT("Nourishment"),TEXT("Hydration"),TEXT("Hygiene"),TEXT("Rest"),TEXT("Health"),TEXT("Energy"),TEXT("Social"),TEXT("Safety"),TEXT("Comfort")};
        for(int32 I=0;I<9;++I)
        {
            const float NY=Y+67+I*44;
            const float Value=V.Needs.IsValidIndex(I)?1.f-FMath::Clamp(V.Needs[I]/1000.f,0.f,1.f):1.f;
            const FLinearColor Color=Value<.25f?Red:Value<.5f?Amber:Mint;
            Text(Needs[I],NX,NY,.60f,White);
            Text(FString::Printf(TEXT("%d%%"),FMath::RoundToInt(Value*100)),NX+319,NY,.58f,Color);
            Rect(NX,NY+26,364,4,Track);Rect(NX,NY+26,364*Value,4,Color);
        }
    }
    else if(PC->CityPhonePage==1)
    {
        Text(TEXT("LOCAL MARKET"),X,Y,.77f,White);
        Text(TEXT("1-8  Buy one item at a shop / prices follow available stock"),X,Y+33,.60f,Muted,1110);
        Text(TEXT("ITEM"),X+14,Y+77,.51f,Muted);
        Text(TEXT("ON SHELF"),X+570,Y+77,.51f,Muted);
        Text(TEXT("PRICE / CREDITS"),X+760,Y+77,.51f,Muted);
        Text(TEXT("IN YOUR BAG"),X+978,Y+77,.51f,Muted);
        for(int32 I=0;I<FMath::Min(8,V.Goods.Num());++I)
        {
            const auto& Good=V.Goods[I];const float RowY=Y+105+I*43;
            Rect(X,RowY-6,1118,39,Card);
            Text(FString::Printf(TEXT("%d"),I+1),X+14,RowY,.66f,Mint);
            Text(Good.Name,X+53,RowY,.67f,White,480);
            Text(FString::FromInt(Good.Stock),X+580,RowY,.65f,Good.Stock>0?White:Amber);
            Text(CityCredits(Good.PriceMinor),X+762,RowY,.65f,V.CreditsMinor>=Good.PriceMinor?White:Amber);
            Text(FString::FromInt(Good.Owned),X+998,RowY,.65f,Mint);
        }
        Text(TEXT("Use food, water, medicine and household items from Overview. Materials support local production."),X,Y+467,.54f,Muted,1115);
    }
    else if(PC->CityPhonePage==2)
    {
        Text(TEXT("WORK & HOME"),X,Y,.77f,White);
        Text(TEXT("WORKPLACE"),X,Y+47,.50f,Muted);
        Text(V.WorkName,X,Y+70,.75f,White,655);
        Wrap(V.ShiftStatus,X,Y+106,655,2,Muted);
        Text(TEXT("HOME ADDRESS"),X,Y+177,.50f,Muted);
        Text(V.HomeName,X,Y+200,.75f,White,655);
        Text(FString::Join(V.Household,TEXT("   |   ")),X,Y+236,.45f,Muted,655);
        const float RX=Left+780;
        Text(TEXT("WAGE / PER SHIFT HOUR"),RX,Y+8,.50f,Muted);
        Text(CityCredits(V.WageMinor)+TEXT(" cr"),RX,Y+32,.96f,White);
        Text(TEXT("RENT"),RX,Y+88,.50f,Muted);
        Text(CityCredits(V.RentMinor)+TEXT(" cr"),RX,Y+111,.79f,White);
        Text(TEXT("OUTSTANDING BILLS"),RX,Y+161,.50f,Muted);
        Text(CityCredits(V.BillsMinor)+TEXT(" cr"),RX,Y+184,.79f,V.BillsMinor>0?Amber:Mint);
        Text(V.bUtilitiesConnected?TEXT("Utilities connected"):TEXT("Utilities disconnected"),RX,Y+226,.57f,V.bUtilitiesConnected?Mint:Red,330);
        Text(TEXT("SERVICES  /  VISIT THE RELEVANT BUILDING"),X,Y+286,.53f,Muted);
        const FString Actions[]={TEXT("1  Apply at this workplace"),TEXT("2  Begin your shift"),TEXT("3  End your shift"),TEXT("4  Rent your residence"),TEXT("5  Pay outstanding bills at home"),TEXT("6  Sell 10 expedition minerals"),TEXT("7  Recycle carried waste"),FString(TEXT("8  Navigation: "))+CityGuideName(PC->CityGuideTarget)+TEXT(" / cycle")};
        for(int32 I=0;I<8;++I)
        {
            const float AX=X+(I%2)*570,AY=Y+319+(I/2)*39;
            Rect(AX,AY-4,549,33,Card);Text(Actions[I],AX+10,AY,.61f,Mint,528);
        }
    }
    else if(PC->CityPhonePage==3)
    {
        Text(TEXT("CITY JUSTICE"),X,Y,.77f,White);
        Wrap(V.LegalStatus,X,Y+44,1060,2,V.FineMinor>0?Amber:Mint,.83f);
        Rect(X,Y+121,536,135,Card);Rect(X+566,Y+121,552,135,Card);
        Text(TEXT("OUTSTANDING FINE"),X+20,Y+138,.52f,Muted);
        Text(CityCredits(V.FineMinor)+TEXT(" CREDITS"),X+20,Y+174,1.25f,V.FineMinor>0?Amber:White,488);
        Text(TEXT("RECORDED OFFENSES"),X+586,Y+138,.52f,Muted);
        Text(FString::FromInt(V.CriminalRecord),X+586,Y+174,1.25f,White);
        Text(TEXT("1  PAY OUTSTANDING FINE"),X,Y+295,.77f,Mint);
        Wrap(TEXT("Payments transfer credits from your account into the city budget. Settling a fine does not erase your record."),X,Y+337,1030,3,Muted);
        Text(TEXT("CITY BUDGET"),X,Y+428,.50f,Muted);
        Text(CityCredits(V.GovernmentMinor)+TEXT(" credits"),X,Y+450,.67f,White);
    }
    else if(PC->CityPhonePage==4)
    {
        Text(TEXT("CITY BULLETIN"),X,Y,.77f,White);
        Text(TEXT("Reports from the current city ledger"),X,Y+32,.57f,Muted);
        if(V.Bulletin.IsEmpty())Wrap(TEXT("No new reports. Market prices, employment and public finances continue to update."),X,Y+96,1040,3,Muted);
        for(int32 I=0;I<FMath::Min(5,V.Bulletin.Num());++I)
        {
            const float NY=Y+84+I*72;
            Rect(X,NY,1118,63,Card);Rect(X,NY,3,63,Mint);
            Wrap(V.Bulletin[I],X+19,NY+12,1072,2,White,.64f);
        }
        Text(FString::Printf(TEXT("%s residents in this city   /   %s in this star system"),*FString::FromInt(V.Population),*FString::FromInt(V.SystemPopulation)),X,Y+467,.55f,Muted,1100);
    }
    else
    {
        const auto* State=GetWorld()->GetGameState<AVoyagerState>();
        if(State)
        {
            Text(State->SystemSeed==Voyager::HomeSystem?TEXT("ASTERION / FIFTEEN LIVING CITIES"):TEXT("SYSTEM CITY DIRECTORY"),X,Y,.77f,White);
            Text(TEXT("Select a city to pin its destination. Land there to use its shops, jobs and homes."),X,Y+39,.53f,Muted,1100);
            for(int32 Key=0;Key<Voyager::SystemCityCount;++Key)
            {
                const int32 Planet=Voyager::CityPlanet(State->SystemSeed,Key),Site=Voyager::CitySite(State->SystemSeed,Key);
                const float DX=X+(Key/5)*374,DY=Y+87+(Key%5)*62;
                Rect(DX,DY,360,53,Key==PC->DirectoryCity?FLinearColor(.04f,.16f,.18f):Card);
                Text(FString::Printf(TEXT("%02d  %s"),Key+1,*AVoyagerSettlement::SiteName(State->SystemSeed,Planet,Site)),DX+9,DY+7,.56f,Key==PC->DirectoryCity?Mint:White,340);
                Text(Voyager::PlanetName(State->SystemSeed,Planet),DX+9,DY+32,.43f,Muted,340);
            }
            Text(TEXT("1 PREVIOUS CITY    2 NEXT CITY    3 PIN DESTINATION    4 CLEAR PIN"),X,Y+423,.59f,Mint,1100);
            Text(State->SystemSeed==Voyager::HomeSystem?TEXT("5 PIN SOUTH METRO ENTRANCE    6 PIN NORTH METRO ENTRANCE"):TEXT("Residents retain their schedules and accounts when a district is out of view."),X,Y+462,.51f,Muted,1100);
        }
    }
    Rule(Top+683);
    if(PC->NoticeTime>0&&!PC->Notice.IsEmpty())Wrap(PC->Notice,Left+30,Top+694,1120,1,Amber,.58f);
    else Text(TEXT("Your world keeps running while the phone is open."),Left+30,Top+695,.54f,Muted);
    Text(TEXT("LEFT / RIGHT  CHANGE PAGE     1-8  SELECT ACTION     P / ESC / BACKSPACE  CLOSE"),Left+30,Top+731,.56f,Mint,1120);
}

void AVoyagerHUD::DrawCityGuide(AVoyagerController* PC)
{
    if(!PC||!Canvas||!GEngine||PC->bMenuVisible)return;
    if(PC->DirectoryWaypoint>=0&&PC->DirectoryWaypoint<17&&PC->GetPawn())
    {
        if(const auto* S=GetWorld()->GetGameState<AVoyagerState>())
        {
            const bool bMetro=PC->DirectoryWaypoint>=15; if(bMetro&&S->SystemSeed!=Voyager::HomeSystem)return;
            const int32 P=Voyager::CityPlanet(S->SystemSeed,bMetro?0:PC->DirectoryWaypoint),Site=Voyager::CitySite(S->SystemSeed,bMetro?0:PC->DirectoryWaypoint);
            const FVector Up=AVoyagerSettlement::SiteDirection(S->SystemSeed,P,Site);
            const FVector Dest=bMetro?VoyagerMetroLayout::Point(VoyagerMetroLayout::Stairs(PC->DirectoryWaypoint-15,0)):Voyager::SurfacePoint(S->SystemSeed,P,Up,250);
            const double Km=FVector::Dist(PC->GetPawn()->GetActorLocation(),Dest)/Voyager::CentimetersPerKm;
            const float UI=FMath::Max(.1f,FMath::Min(Canvas->SizeX/1600.f,Canvas->SizeY/900.f));
            const FLinearColor Tint(.4f,.9f,1.f);
            const FString Name=bMetro?(PC->DirectoryWaypoint==15?TEXT("SOUTH GATE METRO"):TEXT("NORTH GATE METRO")):AVoyagerSettlement::SiteName(S->SystemSeed,P,Site);
            DrawText(FString::Printf(TEXT("DESTINATION  %s / %.1f km"),*Name,Km),Tint,32*UI,276*UI,GEngine->GetMediumFont(),.85f*UI);
            FVector2D Screen;
            if(PC->ProjectWorldLocationToScreen(Dest,Screen,true)&&Screen.X>30&&Screen.X<Canvas->SizeX-180&&Screen.Y>90&&Screen.Y<Canvas->SizeY-180)
            {DrawLine(Screen.X-8,Screen.Y,Screen.X+8,Screen.Y,Tint,2);DrawLine(Screen.X,Screen.Y-8,Screen.X,Screen.Y+8,Tint,2);DrawText(Name,Tint,Screen.X+13,Screen.Y,GEngine->GetMediumFont(),.8f*UI);}
        }
    }
    if(PC->CityGuideTarget==0)return;
    auto* Pawn=Cast<AVoyagerCharacter>(PC->GetPawn());
    auto* State=GetWorld()->GetGameState<AVoyagerState>();
    const auto& V=PC->CityLifeView;
    if(!Pawn||!State||State->bTransitioning||!V.bAvailable||!V.bAtCity||V.CityKey<0||(V.CityKey>=15&&!VoyagerHollow::IsDistrict(State->SystemSeed,V.CityKey)))return;
    const FVector Position=Pawn->GetActorLocation();
    const float Scale=FMath::Max(.1f,FMath::Min(Canvas->SizeX/1600.f,Canvas->SizeY/900.f));
    const float W=Canvas->SizeX/Scale,H=Canvas->SizeY/Scale;
    const FLinearColor White(.91f,.97f,1.f),Muted(.49f,.65f,.71f),Mint(.37f,1.f,.79f),Amber(1.f,.70f,.30f);
    const FLinearColor Color=PC->CityGuideTarget==4?Amber:Mint;
    const double Now=GetWorld()->GetTimeSeconds();
    if(Now>=NextGuideSample||GuideSystem!=State->SystemSeed||GuideCity!=V.CityKey||GuideMode!=PC->CityGuideTarget)
    {
        NextGuideSample=Now+.5;GuideSystem=State->SystemSeed;GuideCity=V.CityKey;GuideMode=PC->CityGuideTarget;
        GuideBuilding=INDEX_NONE;GuideBuildingName.Empty();
        const int32 Requested=GuideMode==1?V.HomeBuilding:GuideMode==2?V.WorkplaceBuilding:INDEX_NONE;
        double Best=DBL_MAX;
        const bool Port=VoyagerHollow::IsDistrict(GuideSystem,GuideCity);
        const int32 Count=Port?VoyagerHollow::BuildingCount():AVoyagerSettlement::BuildingCount();
        for(int32 I=0;I<Count;++I)
        {
            const int32 Index=Port&&GuideMode==1?VoyagerHollow::Residence(I):I;
            if(GuideMode<=2&&Index!=Requested)continue;
            FVoyagerBuildingInfo Info;
            if(!AVoyagerSettlement::GetBuildingInfo(GuideSystem,Voyager::CityPlanet(GuideSystem,GuideCity),Voyager::CitySite(GuideSystem,GuideCity),Index,Info))continue;
            if(GuideMode==3&&Info.Role!=2&&!(Port&&Info.Role==0))continue;
            if(GuideMode==4&&Info.Role!=5)continue;
            const double Distance=FVector::DistSquared(Position,Info.DoorOutside);
            if(Distance>=Best)continue;
            Best=Distance;GuideBuilding=Index;GuideDoor=Info.DoorOutside;GuideUp=Info.Up;GuideBuildingName=Port&&GuideMode==1?V.HomeName:Info.Name;
        }
    }
    auto Text=[&](const FString& Value,float X,float Y,float Size,FLinearColor C,float MaxWidth=0.f)
    {
        float TW=0,TH=0;GetTextSize(Value,TW,TH,GEngine->GetMediumFont(),Size*Scale*1.8f);
        if(MaxWidth>0&&TW>MaxWidth*Scale)Size*=MaxWidth*Scale/TW;
        DrawText(Value,C,X*Scale,Y*Scale,GEngine->GetMediumFont(),Size*Scale*1.8f,false);
    };
    auto Center=[&](const FString& Value,float X,float Y,float Size,FLinearColor C,float MaxWidth)
    {
        float TW=0,TH=0;GetTextSize(Value,TW,TH,GEngine->GetMediumFont(),Size*Scale*1.8f);
        if(TW>MaxWidth*Scale){Size*=MaxWidth*Scale/TW;TW=MaxWidth*Scale;}
        DrawText(Value,C,X*Scale-TW*.5f,Y*Scale,GEngine->GetMediumFont(),Size*Scale*1.8f,false);
    };
    auto Line=[&](float X1,float Y1,float X2,float Y2){DrawLine(X1*Scale,Y1*Scale,X2*Scale,Y2*Scale,Color,1.6f*Scale);};
    DrawRect(FLinearColor(.008f,.018f,.033f,.88f),16*Scale,296*Scale,420*Scale,86*Scale);
    DrawRect(Color,16*Scale,296*Scale,2*Scale,86*Scale);
    bool bArrived=GuideBuilding!=INDEX_NONE&&V.CurrentBuilding==GuideBuilding;
    FVector Destination=GuideDoor;
    FString Leg;
    const bool Orbital=VoyagerHollow::IsDistrict(GuideSystem,GuideCity);
    if(Orbital&&GuideBuilding>=0)
    {
        int32 Level;
        const int32 Current=VoyagerHollow::FindTower(Position,Level);
        if(const auto* Tower=VoyagerHollow::Tower(Current))
        {
            const bool InTarget=Current==VoyagerHollow::TowerIndex(GuideBuilding);
            const int32 Apartment=V.HomeSlot/VoyagerResidential::TenanciesPerUnit;
            const int32 GoalFloor=InTarget&&GuideMode==1?1+Apartment/VoyagerResidential::UnitsPerFloor:0;
            const FVector Local=Tower->Rotation.UnrotateVector(Position-Tower->Floor);
            const auto Point=[&](double X,double Y){return Tower->Floor+Tower->Rotation.RotateVector({X,Y,Level*Tower->FloorHeight});};
            if(Level!=GoalFloor)
            {
                bArrived=false;
                Leg=GoalFloor?FString::Printf(TEXT("Lift to level %02d"),GoalFloor):TEXT("Lift to lobby");
                if(Level>0&&Local.Y> -Tower->Depth*.5+385.)
                    Destination=Point(VoyagerResidential::Spine(Tower->Width),0);
                else Destination=Point(Local.X<0?-AVoyagerLifts::Axis:AVoyagerLifts::Axis,-Tower->Depth*.5+300.);
            }
            else if(InTarget&&GoalFloor>0)
            {
                const int32 Number=Apartment%VoyagerResidential::UnitsPerFloor;
                const auto Unit=VoyagerResidential::Unit(Tower->Width,Tower->Depth,Number);
                bArrived=VoyagerResidential::UnitAt(Tower->Width,Tower->Depth,Local)==Number;
                Leg=TEXT("Door ")+VoyagerResidential::Address(V.HomeSlot);
                Destination=Point(Unit.X(),Unit.DoorY());
                const double Spine=VoyagerResidential::Spine(Tower->Width);
                if(Local.Y< -Tower->Depth*.5+400.&&FMath::Abs(Local.X-Spine)>115.)
                    Destination=Point(Spine,-Tower->Depth*.5+305.);
                else if(Local.Y< -145.&&FMath::Abs(Local.X-Spine)<=150.)Destination=Point(Spine,0);
            }
            else if(!InTarget)
            {
                Destination=Tower->DoorOutside;
                Leg=TEXT("Leave through the main entrance");
            }
        }
    }
    Text(FString(TEXT("CITY GUIDE / "))+CityGuideName(PC->CityGuideTarget)+(bArrived?TEXT(" / ARRIVED"):TEXT("")),32,308,.49f,Color,387);
    if(GuideBuilding==INDEX_NONE)
    {
        Text(TEXT("No assigned destination"),32,331,.65f,White,387);
        Text(TEXT("P phone to find work / N next destination"),32,359,.47f,Muted,387);return;
    }
    const double Meters=FVector::Dist(Position,Destination)/100.0;
    Text(GuideBuildingName,32,331,.65f,White,387);
    const FString Next=Leg.IsEmpty()?FString::Printf(TEXT("%.0f m to entrance / N next destination"),Meters):Leg;
    Text(bArrived?TEXT("P phone for services / N next destination"):Next,32,359,.47f,Muted,387);
    if(Orbital)
        if(const auto* Lift=AVoyagerLifts::ForPawn(Pawn);Lift&&Lift->HasPassenger(Pawn))return;
    if(bArrived||PC->ConversationTime>0)return;
    FVector2D Projected;
    const bool bAhead=PC->ProjectWorldLocationToScreen(Destination+GuideUp*(Orbital?155.:230.),Projected,true);
    const float XMin=585,XMax=W-470,YMin=390,YMax=H-310;
    float X=Projected.X/Scale,Y=Projected.Y/Scale;
    const bool bVisible=bAhead&&X>XMin&&X<XMax&&Y>YMin&&Y<YMax;
    float DX=0,DY=0;
    if(!bVisible)
    {
        const float CX=(XMin+XMax)*.5f,CY=(YMin+YMax)*.5f;
        if(bAhead){DX=X-CX;DY=Y-CY;}
        else
        {
            FVector View;FRotator Rotation;PC->GetPlayerViewPoint(View,Rotation);
            const FVector Direction=(Destination-View).GetSafeNormal();
            DX=FVector::DotProduct(Direction,FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y));
            DY=-FVector::DotProduct(Direction,FRotationMatrix(Rotation).GetUnitAxis(EAxis::Z));
        }
        if(FMath::Abs(DX)+FMath::Abs(DY)<.01f)DX=1;
        const float Factor=1.f/FMath::Max(FMath::Abs(DX)/((XMax-XMin)*.5f),FMath::Abs(DY)/((YMax-YMin)*.5f));
        X=CX+DX*Factor;Y=CY+DY*Factor;
        const FVector2D Direction=FVector2D(DX,DY).GetSafeNormal(),Side(-Direction.Y,Direction.X);
        const FVector2D Point(X,Y),A=Point+Direction*12,B=Point-Direction*8+Side*7,C=Point-Direction*8-Side*7;
        Line(A.X,A.Y,B.X,B.Y);Line(B.X,B.Y,C.X,C.Y);Line(C.X,C.Y,A.X,A.Y);
    }
    else{Line(X,Y-11,X+10,Y);Line(X+10,Y,X,Y+11);Line(X,Y+11,X-10,Y);Line(X-10,Y,X,Y-11);}
    Center(FString::Printf(TEXT("%s / %.0f m"),CityGuideName(PC->CityGuideTarget),Meters),X,Y+19,.57f,Color,276);
    Center(Leg.IsEmpty()?GuideBuildingName:Leg,X,Y+44,.47f,White,276);
}
