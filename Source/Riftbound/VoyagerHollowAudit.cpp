#include "VoyagerHollow.h"
#include "VoyagerHollowSite.h"
#include "VoyagerShip.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Kismet/GameplayStatics.h"

namespace
{
// Relocate only the orbital departure and the on-foot inspection points.
// The gate, passage, docking and exit all use ship controls.
struct FHollowAudit
{
    FDelegateHandle Handle;
    int32 Step=0,Epoch=0,FirstCount=0,FirstMinerals=0;
    int32 Excursion=0;
    double PauseUntil=0;
    bool Done=false,Cavern=false,ExitGate=false;
    double At=0,PreviousFrame=0;
    FVector Last=FVector::ZeroVector,Door=FVector::ZeroVector;
    TWeakObjectPtr<AVoyagerHollow> City;
    TArray<float> FlightFrames,StreetFrames;

    FHollowAudit(){Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FHollowAudit::Tick);}
    ~FHollowAudit(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}

    void Fail(const TCHAR* Why)
    {
        UE_LOG(LogTemp,Error,TEXT("VOYAGER HOLLOW FAIL step=%d %s last=%s"),Step,Why,*Last.ToString());
        Done=true;
        FPlatformMisc::RequestExit(false);
    }
    void Capture(const TCHAR* Name)
    {
        if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))return;
        FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("HollowAudit")/(FString(Name)+TEXT(".png")),true,false);
        PreviousFrame=0; // Omit readback from frame measurements.
    }
    void Sample(TArray<float>& Frames)
    {
        const double Clock=FPlatformTime::Seconds();
        if(PreviousFrame>0&&!FScreenshotRequest::IsScreenshotRequested())Frames.Add(float((Clock-PreviousFrame)*1000.));
        PreviousFrame=Clock;
    }
    bool Report(const TCHAR* Scene,TArray<float>& Frames)
    {
        double Total=0;
        for(float Ms:Frames)Total+=Ms;
        const int32 Count=Frames.Num();
        if(Count<100||Total<=0)return false;
        Frames.Sort();
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW TIMING {\"scene\":\"%s\",\"frames\":%d,\"fps\":%.2f,\"p95_ms\":%.3f,\"worst_ms\":%.3f}"),
            Scene,Count,Count*1000./Total,Frames[FMath::CeilToInt(Count*.95)-1],Frames.Last());
        return true;
    }
    bool Collision(UWorld* W,AVoyagerShip* Ship)
    {
        const FVector Origin=VoyagerHollow::Origin;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(HollowAudit),false,Ship);
        FHitResult Hit;
        // An outer crust and an interior ceiling must enclose the chamber.
        const FVector Above=Origin+FVector(0,0,200000);
        if(!W->LineTraceSingleByChannel(Hit,Above,Origin,ECC_Visibility,Query))return false;
        City=Cast<AVoyagerHollow>(Hit.GetActor());
        const double Skin=Hit.ImpactPoint.Z-Origin.Z;
        if(!City.IsValid()||Skin<96000.)return false;
        if(!W->LineTraceSingleByChannel(Hit,Origin+FVector(0,0,13500),Above,ECC_Visibility,Query)||
            Hit.GetActor()!=City.Get()||Hit.ImpactPoint.Z-Origin.Z<66000.||Hit.ImpactPoint.Z-Origin.Z>=Skin)return false;
        // Check the physical deck and both open throats with a ship-sized sweep.
        if(!W->LineTraceSingleByChannel(Hit,VoyagerHollow::Berth,VoyagerHollow::Berth-FVector(0,0,1200),ECC_Visibility,Query)||
           Hit.GetActor()!=City.Get()||FMath::Abs(Hit.ImpactPoint.Z-Origin.Z)>10.||Hit.ImpactNormal.Z<.98)return false;
        return !W->SweepSingleByChannel(Hit,Origin+FVector(-205000,0,13500),Origin+FVector(205000,0,13500),
            FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(1100.f),Query);
    }
    void Tick(UWorld* W,ELevelTick,float Delta)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowAudit"));
        if(!Enabled||Done||!W||!W->IsGameWorld()||W->GetNetMode()!=NM_Standalone)return;
        const double Now=W->TimeSeconds,T=Now-At;
        if(Now<7.)return;
        auto* PC=W->GetFirstPlayerController();
        auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=W->GetGameState<AVoyagerState>();
        auto* Ship=GM&&PC?GM->ShipFor(PC):nullptr;
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(!Ship||!PS||!PC->GetPawn()||!State||State->SystemSeed!=Voyager::HomeSystem||State->bTransitioning)
        {Fail(TEXT("missing Asterion pilot or system changed"));return;}
        const FVector Here=PC->GetPawn()->GetActorLocation()-VoyagerHollow::Origin;
        if(T>85.||Now>190.){Last=Here;Fail(TEXT("timeout"));return;}
        auto Next=[&](const TCHAR* Name)
        {
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW PASS step=%d %s elapsed=%.3f local=%s"),Step,Name,T,*Here.ToString());
            ++Step;At=Now;PreviousFrame=0;
        };
        if(Step==0)
        {
            if(PC->GetPawn()!=Ship||!Ship->GetActorLocation().Equals(VoyagerHollow::Approach,30.))
            {Fail(TEXT("wrong initial arrival"));return;}
            PC->SetIgnoreMoveInput(true);
            PC->SetIgnoreLookInput(true);
            Ship->SetFlightTestInput(0,0,false);
            Ship->ResetFlight({0,0,9900000},FRotator::ZeroRotator,false);
            Epoch=Ship->GetFlightEpoch();
            Ship->ServerHollow();
            if(!Ship->bCruising){Fail(TEXT("orbit course refused"));return;}
            Next(TEXT("orbital departure"));return;
        }
        if(Step<=5||Step>=10)
        {
            if(PC->GetPawn()!=Ship||Ship->Hull<=0||Ship->GetFlightEpoch()!=Epoch)
            {Fail(TEXT("flight or possession discontinuity"));return;}
        }
        if(Step==1)
        {
            if(Ship->bCruising)return;
            if(!Ship->GetActorLocation().Equals(VoyagerHollow::Approach,30.)||Ship->GetActorForwardVector().X<.995)
            {Last=Here;Fail(TEXT("orbital arrival position or heading"));return;}
            Next(TEXT("arrived at west mouth"));return;
        }
        if(Step==2)
        {
            if(T<1.7)return;
            if(!Collision(W,Ship)){Fail(TEXT("crust, vault, deck or gate collision"));return;}
            Capture(TEXT("Outside"));Next(TEXT("collision traces and open passage"));return;
        }
        if(Step==3)
        {
            if(T<.5)return;
            Last=Here;
            Ship->ServerHollow();
            if(!Ship->HollowDocking()){Fail(TEXT("gate entry refused"));return;}
            Next(TEXT("enter west gate"));return;
        }
        if(Step==4||Step==10)
        {
            if(Here.ContainsNaN()||Here.X<Last.X-100.||
               FVector::Distance(Last,Here)>500.+28000.*FMath::Min(.26,double(Delta)+.009))
            {Fail(TEXT("jump in flight corridor"));return;}
            Last=Here;
            Sample(FlightFrames);
        }
        if(Step==4)
        {
            if(!Cavern&&Here.X>=-76000.)
            {
                Cavern=true;
                Capture(TEXT("Cavern"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW cavern entry local=%s"),*Here.ToString());
            }
            if(Ship->bCruising)return;
            if(!Cavern||!Ship->GetActorLocation().Equals(VoyagerHollow::Berth,250.))
            {Fail(TEXT("autopilot stopped short of port"));return;}
            Next(TEXT("berth approach"));return;
        }
        if(Step==5)
        {
            if(T<1.5)return;
            Capture(TEXT("Port"));Next(TEXT("port view"));return;
        }
        if(Step==6)
        {
            if(T<.6)return;
            Ship->ServerInteract();
            if(!Ship->bLanded||!Cast<AVoyagerCharacter>(PC->GetPawn())){Fail(TEXT("berth disembark"));return;}
            Next(TEXT("disembark"));return;
        }
        if(Step==7||Step==8)
        {
            auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
            if(!Walker||Walker->Health<=0||Walker->RescueCount()||!City.IsValid()||!Ship->bLanded)
            {Fail(TEXT("lost walking pawn or deck"));return;}
            auto* Move=Walker->GetCharacterMovement();
            if(Step==7)
            {
                if(T<.6)return;
                if(!Move->IsMovingOnGround()||!VoyagerHollow::Apron(Walker->GetActorLocation()))
                {Last=Here;Fail(TEXT("no stable landing deck"));return;}
                if(Door.IsZero())
                {
                    Door=Walker->GetActorLocation();
                    const int32 Before=PS->Discoveries,Ore=PS->Minerals;
                    Walker->ServerScan();
                    FirstCount=PS->Discoveries;
                    FirstMinerals=PS->Minerals;
                    if(FirstCount!=Before+1||FirstMinerals!=Ore+30||!PS->Visited.Contains(VoyagerHollow::Discovery))
                    {Fail(TEXT("asteroid scan"));return;}
                }
                // Walk away from the hull and confirm actual ground movement.
                if(T<1.8)
                {
                    const FVector Away=(Door-Ship->GetActorLocation()).GetSafeNormal2D();
                    Walker->AddMovementInput(Away,1.f,true);
                    return;
                }
                if(FVector::Dist2D(Walker->GetActorLocation(),Door)<160.){Fail(TEXT("walk on apron"));return;}
                Move->StopMovementImmediately();
                const FRotator Look(5.,12.,0.);
                Walker->SetActorLocationAndRotation(VoyagerHollow::Origin+FVector(-15700,11400,150),Look,false,nullptr,ETeleportType::TeleportPhysics);
                PC->SetControlRotation(Look);
                Next(TEXT("walk and discover"));return;
            }
            if(T<.8)return;
            if(!Move->IsMovingOnGround()||FMath::Abs(Here.Z-95.)>30.)
            {Last=Here;Fail(TEXT("market floor"));return;}
            Sample(StreetFrames);
            if(T<5.)return;
            Walker->ServerScan();
            if(PS->Discoveries!=FirstCount||PS->Minerals!=FirstMinerals){Fail(TEXT("duplicate scan reward"));return;}
            int32 Count=0;
            TInlineComponentArray<USkeletalMeshComponent*> People(City.Get());
            for(auto* Body:People)
                if(Body->ComponentHasTag(TEXT("HollowPedestrian"))&&Body->IsVisible()&&Body->GetSingleNodeInstance()&&
                    Body->GetSingleNodeInstance()->GetAnimationAsset())++Count;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW MARKET pedestrians=%d discoveries=%d"),Count,FirstCount);
            if(Count<3||Count>20){Fail(TEXT("unpopulated market or exceeded crowd budget"));return;}
            Capture(TEXT("Market"));Next(TEXT("market residents and duplicate scan"));return;
        }
        if(Step==9)
        {
            if(T<.6)return;
            auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
            if(!Walker){Fail(TEXT("missing explorer before reboarding"));return;}
            if(Now<PauseUntil)return;
            Walker->GetCharacterMovement()->StopMovementImmediately();
            Last=Walker->GetActorLocation()-VoyagerHollow::Origin;
            if(Excursion<4)
            {
                if(Excursion==0)
                {
                    Walker->SetActorLocation(VoyagerHollow::Origin+FVector(-13500,13050,110));
                    const auto* Meal=VoyagerHollow::CounterAt(Walker->GetActorLocation());
                    if(!Meal||Meal->Item!=EVoyagerItem::CookedMeat){Fail(TEXT("missing food vendor"));return;}
                    const int32 Meals=PS->ItemCount(Meal->Item);
                    Walker->ServerInteract();Walker->ServerInteract();
                    if(PS->ItemCount(Meal->Item)!=Meals+Meal->Amount||PS->Minerals!=FirstMinerals-Meal->Price)
                    {Fail(TEXT("market purchase or duplicate transaction"));return;}
                    // Trace the whole pedestrian axis through the rail openings.
                    FCollisionQueryParams Query(SCENE_QUERY_STAT(HollowWalk),false,Walker);
                    for(double Sign:{-1.,1.})
                    {
                        FHitResult Hit;
                        for(int Y=48600;Y<=63600;Y+=300)
                        {
                            const FVector P=VoyagerHollow::Origin+FVector(0,Sign*Y,0);
                            if(!W->LineTraceSingleByChannel(Hit,P+FVector(0,0,50),P-FVector(0,0,15),ECC_Pawn,Query)
                                ||Hit.ImpactNormal.Z<.9)
                            {Last=P-VoyagerHollow::Origin;Fail(TEXT("missing grotto floor"));return;}
                        }
                        if(W->SweepSingleByChannel(Hit,VoyagerHollow::Origin+FVector(0,0,150),
                            VoyagerHollow::Origin+FVector(0,Sign*63500.,150),FQuat::Identity,ECC_Pawn,
                            FCollisionShape::MakeCapsule(38,89),Query))
                        {Last=Hit.ImpactPoint-VoyagerHollow::Origin;Fail(TEXT("blocked grotto path"));return;}
                    }
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW market trade and grotto approaches PASS"));
                    PauseUntil=Now+1.8;
                }
                else if(Excursion==2)
                {
                    if(!Walker->GetCharacterMovement()->IsMovingOnGround()){Fail(TEXT("north floor"));return;}
                    Walker->ServerScan();Capture(TEXT("Tideglass"));
                    if(!PS->Visited.Contains(VoyagerHollow::Discovery-1)){Fail(TEXT("north discovery"));return;}
                    PauseUntil=Now+.7;
                }
                else
                {
                    const double Side=Excursion==1?1.:-1.;
                    Walker->SetActorLocation(VoyagerHollow::Origin+FVector(0,Side*60500.,142));
                    if(Excursion==1)
                    {
                        const int32 Balance=PS->Minerals;
                        Walker->ServerInteract();
                        if(PS->Minerals!=Balance||PC->GetPawn()!=Walker){Fail(TEXT("remote interact"));return;}
                    }
                    PC->SetControlRotation(FRotator(9.,Side*90.,0.));
                    PauseUntil=Now+2.5;
                }
                ++Excursion;return;
            }
            if(Excursion==4)
            {
                if(!Walker->GetCharacterMovement()->IsMovingOnGround()){Fail(TEXT("south floor"));return;}
                Walker->ServerScan();Capture(TEXT("Amethyst"));
                if(!PS->Visited.Contains(VoyagerHollow::Discovery-2)||PS->Discoveries!=FirstCount+2)
                {Fail(TEXT("south discovery"));return;}
                UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW grotto discoveries PASS"));
                ++Excursion;PauseUntil=Now+.7;return;
            }
            Walker->SetActorLocationAndRotation(Door,FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
            Walker->ServerInteract();
            if(PC->GetPawn()!=Ship){Fail(TEXT("reboard"));return;}
            Epoch=Ship->GetFlightEpoch();
            Ship->SetFlightTestInput(0,1,false);
            Last=Ship->GetActorLocation()-VoyagerHollow::Origin;
            Next(TEXT("reboard and lift"));return;
        }
        if(Step==10)
        {
            if(Here.Z<12800.&&Here.X<-22000.)return;
            if(Ship->bLanded||!VoyagerHollow::InLane(Ship->GetActorLocation())){Fail(TEXT("exit altitude or alignment"));return;}
            Ship->SetFlightTestInput(1,0,true);
            if(!ExitGate&&Here.X>116000.){ExitGate=true;Capture(TEXT("Exit"));}
            if(Here.X<230000.)return;
            if(!ExitGate||!Report(TEXT("flight"),FlightFrames)||!Report(TEXT("market"),StreetFrames))
            {Fail(TEXT("exit or insufficient samples"));return;}
            Ship->ClearFlightTestInput();
            Next(TEXT("east gate cleared"));return;
        }
        if(Step==11&&T>.6&&!FScreenshotRequest::IsScreenshotRequested())
        {
            const auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Hollow"),0));
            if(!Save||Save->Items!=PS->Items||Save->Minerals!=PS->Minerals||Save->Visited!=PS->Visited)
            {Fail(TEXT("market and discoveries disk round trip"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW COMPLETE"));
            Done=true;
            FPlatformMisc::RequestExit(false);
        }
    }
} HollowAudit;
}
