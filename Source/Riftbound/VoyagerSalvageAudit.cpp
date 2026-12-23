// The observer can move between encounters. All hits, withdrawals, disarms,
// recoveries, interaction requests and saves use the ordinary gameplay paths.
#include "VoyagerBastion.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerDroppedWeapon.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace VoyagerSalvageAudit
{
    enum class EStep : uint8
    {
        Park, Exit, FirstArm, Recover, SecondArm, Loose, TakeRifle, Keep, Unarmed,
        Torso, Head, Fatal, TakeAmmo, Verify, Done
    };

    struct FRun
    {
        EStep Stage=EStep::Park;
        TWeakObjectPtr<AVoyagerCharacter> Walker;
        TWeakObjectPtr<AVoyagerBastion> Guard;
        FString Folder;
        FVector Drop=FVector::ZeroVector;
        int32 Rounds=0,Cells=0,Balance=0,Shots=0,Claims=0;
        double Since=0.,LastTry=0.,Farthest=0.,Previous=0.;
        bool Timed=false,Withdrawn=false,Treated=false,Photo=false,CheckedWall=false;
        TArray<double> Frames;

        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER SALVAGE AUDIT FAIL stage=%d shots=%d claims=%d hp=%d reason=%s"),
                int32(Stage),Shots,Claims,Guard.IsValid()?Guard->Health:-1,Reason);
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Advance(EStep Next,double Now){Stage=Next;Since=Now;Photo=false;}
        void Capture(const TCHAR* Name)
        {
            if(!Timed)FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),false,false);
            Photo=true;
        }
        void Place(AVoyagerController* PC,FVector At,FVector Target)
        {
            const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At);
            const FVector Start=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,94.);
            Walker->SetActorLocationAndRotation(Start,Voyager::TangentRotation(Up,Target-Start),
                false,nullptr,ETeleportType::TeleportPhysics);
            PC->SetControlRotation((Target-Walker->GetPawnViewLocation()).Rotation());
        }
        void WaitAtPole(AVoyagerController* PC)
        {
            // Keep the encounter streamed without drawing fire from the other sentry.
            Place(PC,AVoyagerBastion::Center()+FVector(4500.,0.,0.),Guard->AimPoint());
        }
        void Approach(AVoyagerController* PC,EStep Next,double Now)
        {
            const FVector At=Guard->GetActorLocation();
            const FVector Out=(At-AVoyagerBastion::Site((Guard->Slot-3)/2)).GetSafeNormal2D();
            Place(PC,At+Out*370.,Guard->AimPoint());
            Advance(Next,Now);
        }
        void Select(AVoyagerController* PC,int32 Slot,EStep Next,double Now)
        {
            for(TActorIterator<AVoyagerBastion> It(PC->GetWorld());It;++It)
            {
                if(It->Slot!=Slot)continue;
                if(It->Health!=125||It->Trauma.bDisarmed)return Fail(TEXT("INITIAL_HEALTH"));
                Guard=*It;
                Approach(PC,Next,Now);
                return;
            }
            Fail(TEXT("MISSING_GUARD"));
        }

        // Search a small patch around the current animated joint. Don't write a
        // synthetic damage event or grant an item outside of ServerInteract.
        bool Fire(AVoyagerController* PC,uint8 Part)
        {
            auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
            if(!Mesh||!Mesh->GetSkeletalMeshAsset())return false;
            const FName Bone(Part==2?TEXT("lowerarm01_L"):Part==1?TEXT("head"):TEXT("spine03"));
            const FVector Eye=Walker->GetPawnViewLocation();
            const FVector At=Mesh->GetBoneLocation(Bone);
            const FVector Forward=(At-Eye).GetSafeNormal();
            const FVector Side=Guard->GetActorUpVector().Cross(Forward).GetSafeNormal();
            const FVector Up=Forward.Cross(Side);
            FCollisionQueryParams Q(SCENE_QUERY_STAT(VoyagerSalvageSight),true,Walker.Get());
            for(double Z:{0.,5.,-5.,10.,-10.,15.,-15.})for(double Y:{0.,5.,-5.,10.,-10.})
            {
                const FVector Ray=(At+Z*Up+Y*Side-Eye).GetSafeNormal();
                FHitResult Hit;
                if(!VoyagerBodyTrace::Trace(PC->GetWorld(),Hit,Eye,Eye+Ray*120000.,Q)||
                   Hit.GetActor()!=Guard.Get()||VoyagerBodyTrace::Part(Hit)!=Part)continue;
                PC->SetControlRotation(Ray.Rotation());
                Walker->ServerMine(FVector_NetQuantizeNormal(Ray));
                ++Shots;
                return true;
            }
            return false;
        }
        // An interaction must fail through solid scenery even within arm's reach.
        bool Blocked(AVoyagerController* PC,AVoyagerPlayerState* PS,const FVector& At)
        {
            auto* Shape=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
            if(!Shape)return false;
            auto* Wall=NewObject<UStaticMeshComponent>(PC->GetWorld()->GetWorldSettings());
            Wall->SetMobility(EComponentMobility::Static);
            Wall->SetStaticMesh(Shape);
            Wall->SetWorldTransform(FTransform(FQuat::Identity,(Walker->GetPawnViewLocation()+At)*.5,FVector(.30)));
            Wall->SetCollisionProfileName(TEXT("BlockAll"));
            Wall->SetGenerateOverlapEvents(false);
            Wall->RegisterComponent();
            const bool Hidden=VoyagerDroppedWeapon::Prompt(Walker.Get()).IsEmpty();
            Walker->ServerInteract();
            Wall->DestroyComponent();
            return Hidden&&Pack(PC,PS)&&Guard->Trauma.DropTime>0.f;
        }
        bool Pack(const AVoyagerController* PC,const AVoyagerPlayerState* PS)const
        {
            const int32 Expected=(Stage==EStep::Verify&&PC->ReloadRemaining<=0.f)?24:Rounds-Shots;
            return PC->Magazine==Expected&&PS->ItemCount(EVoyagerItem::EnergyCell)==Cells+18*Claims-Shots&&
                PS->ItemCount(EVoyagerItem::Carbine)==FMath::Min(1,Claims);
        }

        void Update(AVoyagerController* PC,AVoyagerGameMode* GM,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            const double Now=PC->GetWorld()->GetTimeSeconds();
            if(!Since)
            {
                Since=Now;
                if(!FParse::Value(FCommandLine::Get(),TEXT("SalvageOutput="),Folder))return Fail(TEXT("FOLDER"));
                Timed=FParse::Param(FCommandLine::Get(),TEXT("SalvageNoCaptures"));
                PC->SetIgnoreLookInput(true);
                PC->SetIgnoreMoveInput(true);
                Balance=PS->Minerals;
            }
            const double Age=Now-Since;
            if(Age>15.)return Fail(TEXT("TIMEOUT"));
            if(!Voyager::IsHostilePlanet(State->SystemSeed,State->PlanetIndex)||PS->WantedStars)return Fail(TEXT("WORLD"));
            if(Stage<=EStep::Exit)
            {
                auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
                if(!Ship)return Fail(TEXT("SHIP"));
                if(Stage==EStep::Park)
                {
                    if(Age<2.)return;
                    Ship->DisableInput(PC);
                    Ship->ResetFlight(AVoyagerBastion::Center()+FVector(0,0,160),FRotator::ZeroRotator,true);
                    Advance(EStep::Exit,Now);
                    return;
                }
                if(Age<1.5||Now-LastTry<.5)return;
                LastTry=Now;
                GM->LeaveShip(Ship);
                Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
                if(!Walker.IsValid())return;
                Walker->DisableInput(PC);
                if(!Walker->bWeaponMode)Walker->ToggleWeapon();
                Rounds=PC->Magazine;
                Cells=PS->ItemCount(EVoyagerItem::EnergyCell);
                Walker->ServerSelectQuickSlot(8);
                if(!Pack(PC,PS)||Rounds<5||!Walker->bWeaponMode||Walker->IsCarbineEquipped())return Fail(TEXT("UNEARNED_GEAR"));
                Select(PC,3,EStep::FirstArm,Now);
                return;
            }
            if(Timed)
            {
                const double Wall=FPlatformTime::Seconds();
                if(Previous)Frames.Add(1000.*(Wall-Previous));
                Previous=Wall;
            }
            if(!Walker.IsValid()||!Guard.IsValid()||Walker->Health<=0||PC->GetPawn()!=Walker.Get())return Fail(TEXT("ACTORS"));
            if(!Pack(PC,PS))return Fail(TEXT("PACK"));
            const auto& Hit=Guard->Trauma;
            if(Stage==EStep::FirstArm||Stage==EStep::SecondArm)
            {
                const int32 Before=Guard->Health;
                if(Age<.56||!Fire(PC,2))return;
                if(Hit.Part!=2||Hit.bFatal||!Hit.bDisarmed||Guard->Health!=Before-24)return Fail(TEXT("ARM"));
                Advance(Stage==EStep::FirstArm?EStep::Recover:EStep::Loose,Now);
                return;
            }
            const FVector At=VoyagerDroppedWeapon::Location(Guard.Get());
            if(Stage==EStep::Recover)
            {
                if(Hit.Treating())Treated=true;
                if(Hit.bDisarmed)
                {
                    if(Guard->IsCharging())return Fail(TEXT("FIRE_DISARMED"));
                    if(Age<1.)return;
                    if(At.IsNearlyZero())return Fail(TEXT("NO_DROP"));
                    if(!Withdrawn)
                    {
                        Drop=At;
                        Walker->ServerInteract();
                        if(!Pack(PC,PS))return Fail(TEXT("DISTANT_PICKUP"));
                        WaitAtPole(PC);
                        Withdrawn=true;
                    }
                    Farthest=FMath::Max(Farthest,FVector::Distance(Guard->GetActorLocation(),Drop));
                    return;
                }
                const double Distance=FVector::Distance(Guard->GetActorLocation(),Drop);
                UE_LOG(LogTemp,Display,TEXT("VOYAGER SALVAGE AUDIT recovery_s=%.2f far_cm=%.1f take_cm=%.1f"),Age,Farthest,Distance);
                if(!Treated||Age<5.||!At.IsNearlyZero()||Distance>100.||Farthest<Distance+65.)return Fail(TEXT("REMOTE_REARM"));
                const auto* Weapon=Cast<USceneComponent>(Guard->FindComponentByTag(USceneComponent::StaticClass(),TEXT("VoyagerWeapon")));
                if(!Weapon||!Weapon->IsVisible()||!Weapon->GetAttachParent()||Weapon->ComponentHasTag(TEXT("VoyagerDroppedWeapon")))
                    return Fail(TEXT("NOT_REATTACHED"));
                Approach(PC,EStep::SecondArm,Now);
                return;
            }
            if(Stage==EStep::Loose||Stage==EStep::Fatal)
            {
                if(Age<1.)return;
                if(At.IsNearlyZero())return Fail(TEXT("MISSING_LOOT"));
                const FVector Out=(At-Guard->GetActorLocation()).GetSafeNormal2D();
                Place(PC,At+Out*115.,At);
                Advance(Stage==EStep::Loose?EStep::TakeRifle:EStep::TakeAmmo,Now);
                return;
            }
            if(Stage==EStep::TakeRifle||Stage==EStep::TakeAmmo)
            {
                if(Age<.25)return;
                if(At.IsNearlyZero()||VoyagerDroppedWeapon::Prompt(Walker.Get()).IsEmpty())return Fail(TEXT("NO_PROMPT"));
                if(!CheckedWall)
                {
                    if(!Blocked(PC,PS,At))return Fail(TEXT("PICKUP_THROUGH_WALL"));
                    CheckedWall=true;
                    return;
                }
                if(!Photo){Capture(Claims?TEXT("Ammo"):TEXT("Rifle"));return;}
                if(Age<.56||FScreenshotRequest::IsScreenshotRequested())return;
                Walker->ServerInteract();
                ++Claims;
                if(!Pack(PC,PS)||!VoyagerDroppedWeapon::Location(Guard.Get()).IsNearlyZero()||
                   !Walker->IsCarbineEquipped()||Walker->QuickSlot()!=8)return Fail(TEXT("CLAIM"));
                Walker->ServerInteract();
                if(!Pack(PC,PS))return Fail(TEXT("DUPLICATE_PICKUP"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER SALVAGE AUDIT pickup=%d carbines=1 cells=%d magazine=%d"),
                    Claims,PS->ItemCount(EVoyagerItem::EnergyCell),PC->Magazine);
                if(Claims==1)WaitAtPole(PC);
                else
                {
                    // A partial shared magazine must actually reload. A trigger
                    // in the middle of the reload cannot consume another cell.
                    PC->ServerReload();
                    if(PC->ReloadRemaining<=0)return Fail(TEXT("RELOAD_START"));
                    Walker->ServerMine(FVector_NetQuantizeNormal(Walker->GetActorForwardVector()));
                    if(!Pack(PC,PS))return Fail(TEXT("FIRED_WHILE_RELOADING"));
                }
                Advance(Claims==1?EStep::Keep:EStep::Verify,Now);
                return;
            }
            if(Stage==EStep::Keep)
            {
                if(!Hit.bDisarmed||Guard->IsCharging()||!At.IsNearlyZero())return Fail(TEXT("REARM_AFTER_PICKUP"));
                if(Age<12.)return;
                Walker->ServerSelectQuickSlot(1);
                if(Walker->IsCarbineEquipped()||!Walker->bWeaponMode)return Fail(TEXT("SWAP_SIDEARM"));
                Walker->ServerSelectQuickSlot(8);
                if(!Walker->IsCarbineEquipped())return Fail(TEXT("SWAP_CARBINE"));
                Approach(PC,EStep::Unarmed,Now);
                return;
            }
            if(Stage==EStep::Unarmed)
            {
                if(!Hit.bDisarmed||Guard->IsCharging())return Fail(TEXT("REARM_NEAR_PLAYER"));
                if(Age<.5)return;
                if(!Photo){Capture(TEXT("Carbine"));return;}
                if(Age<.8||FScreenshotRequest::IsScreenshotRequested()||!Fire(PC,1))return;
                if(!Hit.bFatal||Guard->Health||Hit.Part!=1||!VoyagerDroppedWeapon::Location(Guard.Get()).IsNearlyZero())
                    return Fail(TEXT("UNARMED_REDROP"));
                Select(PC,5,EStep::Torso,Now);
                return;
            }
            if(Stage==EStep::Torso)
            {
                if(Age<.55||!Fire(PC,0))return;
                if(Hit.bFatal||Hit.Part||Guard->Health!=85)return Fail(TEXT("CARBINE_DAMAGE"));
                Advance(EStep::Head,Now);
                return;
            }
            if(Stage==EStep::Head)
            {
                if(Age<.23||!Fire(PC,1))return;
                if(!Hit.bFatal||Hit.Part!=1||Guard->Health)return Fail(TEXT("HEADSHOT"));
                Advance(EStep::Fatal,Now);
                return;
            }
            if(Age<1.65)return;
            if(PC->Magazine!=24||PC->ReloadRemaining>0.f||!CheckedWall)return Fail(TEXT("RELOAD_FINISH"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER SALVAGE AUDIT wall_blocked=1 reattached=1 magazine=24 cells=151"));
            if(Shots!=5||Claims!=2||PS->Minerals!=Balance+24||State->BastionMask!=40||!GM->SaveExpedition(true))
                return Fail(TEXT("OUTCOME"));
            const auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Salvage"),0));
            if(!Save||Save->bInvalidCityPayload||Save->BastionMask!=40||Save->Minerals!=Balance+24||Save->Items!=PS->Items)
                return Fail(TEXT("READBACK"));
            if(Timed&&Frames.Num()>1)
            {
                Frames.Sort();
                double Total=0.;
                for(double Ms:Frames)Total+=Ms;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER SALVAGE AUDIT TIMING frames=%d fps=%.2f p95=%.2fms max=%.2fms"),
                    Frames.Num(),1000.*Frames.Num()/Total,Frames[Frames.Num()*95/100],Frames.Last());
            }
            UE_LOG(LogTemp,Display,TEXT("VOYAGER SALVAGE AUDIT COMPLETE recovered=1 denied=1 claims=2 carbine_shots=3 cells_gained=36 save=1"));
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerSalvageAudit"));
        if(!Enabled||!World||!World->IsGameWorld()||World->GetNetMode()!=NM_Standalone||World->GetTimeSeconds()<5.)return;
        static FRun Run;
        if(Run.Stage==EStep::Done)return;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(!PC||!GM||!State||!PS||!PC->GetPawn())return;
        static const bool Reload=FParse::Param(FCommandLine::Get(),TEXT("SalvageReload"));
        if(Reload)
        {
            if(State->BastionMask!=40||PS->ItemCount(EVoyagerItem::Carbine)!=1||
               PS->ItemCount(EVoyagerItem::EnergyCell)!=151)return Run.Fail(TEXT("RELOAD"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER SALVAGE RELOAD PASS mask=40 rifles=1 cells=151"));
            Run.Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
            return;
        }
        Run.Update(PC,GM,State,PS);
    }
    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
