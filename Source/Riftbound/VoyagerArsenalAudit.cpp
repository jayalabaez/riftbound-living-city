// Encounter regression. Only the observer is teleported. Actor damage, loadout,
// tactics, pickups, ammunition and saves pass through ordinary gameplay code.
#include "VoyagerArsenal.h"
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

namespace VoyagerArsenalAudit
{
    enum class EStep : uint8
    {
        Park, Exit, Observe, Fire, Settle, Collect, Verify, Done
    };
    struct FEncounter
    {
        int32 Slot;
        EVoyagerItem GuardGun;
        EVoyagerItem PlayerGun; // Count is the starting sidearm.
        const TCHAR* Photo;
    };
    constexpr FEncounter Route[]={
        {4,EVoyagerItem::Shotgun,EVoyagerItem::Count,nullptr},
        {3,EVoyagerItem::Carbine,EVoyagerItem::Shotgun,TEXT("Shotgun")},
        {6,EVoyagerItem::Sniper,EVoyagerItem::Count,nullptr},
        {7,EVoyagerItem::Pistol,EVoyagerItem::Sniper,TEXT("Sniper")},
        {5,EVoyagerItem::Carbine,EVoyagerItem::Pistol,TEXT("Pistol")}
    };
    struct FRun
    {
        EStep Stage=EStep::Park;
        TWeakObjectPtr<AVoyagerCharacter> Walker;
        TWeakObjectPtr<AVoyagerBastion> Guard;
        TWeakObjectPtr<UStaticMeshComponent> Barrier;
        FString Folder;
        FVector First=FVector::ZeroVector,LateralAxis=FVector::ZeroVector;
        int32 Rounds=0,Cells=0,Balance=0,Shots=0,Claims=0,Index=0;
        int32 ReadyFrames=0,ReloadFrames=0;
        double Since=0.,LastTry=0.,Previous=0.,Lateral=0.,ReloadStart=0.,ReloadDuration=0.;
        bool Timed=false,Photo=false,Cooling=false,Reloading=false,Concealed=false;
        TArray<double> Frames;

        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER ARSENAL AUDIT FAIL stage=%d index=%d shots=%d claims=%d enemy_shots=%d hp=%d player=%.1f reason=%s"),
                int32(Stage),Index,Shots,Claims,Guard.IsValid()?Guard->ShotsFired():-1,Guard.IsValid()?Guard->Health:-1,
                Walker.IsValid()?Walker->Health:-1.f,Reason);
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
        void Approach(AVoyagerController* PC,double Distance)
        {
            const FVector At=Guard->GetActorLocation();
            const FVector Out=(At-AVoyagerBastion::Site((Guard->Slot-3)/2)).GetSafeNormal2D();
            Place(PC,At+Out*Distance,Guard->AimPoint());
        }
        void Select(AVoyagerController* PC,double Now)
        {
            const auto& Step=Route[Index];
            Walker->ServerSelectQuickSlot(Step.PlayerGun==EVoyagerItem::Count?1:VoyagerHotbar::WeaponSlot(Step.PlayerGun));
            if(!Walker->bWeaponMode||Walker->EquippedWeapon()!=Step.PlayerGun)return Fail(TEXT("EQUIP"));
            for(TActorIterator<AVoyagerBastion> It(PC->GetWorld());It;++It)
            {
                if(It->Slot!=Step.Slot)continue;
                Guard=*It;
                if(It->Health!=125||It->Trauma.bDisarmed||VoyagerArsenal::Weapon(*It)!=Step.GuardGun)
                    return Fail(TEXT("INITIAL_GUARD"));
                Approach(PC,Step.PlayerGun==EVoyagerItem::Sniper?1150.:380.);
                Advance(Step.Slot==3?EStep::Observe:EStep::Fire,Now);
                return;
            }
            Fail(TEXT("MISSING_GUARD"));
        }

        // Search a small patch around the current animated joint. Don't write a
        // synthetic damage event or grant an item outside of ServerInteract.
        bool Headshot(AVoyagerController* PC)
        {
            auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
            if(!Mesh||!Mesh->GetSkeletalMeshAsset())return false;
            const FName Bone(TEXT("head"));
            const FVector Eye=Walker->GetPawnViewLocation();
            const FVector At=Mesh->GetBoneLocation(Bone);
            const FVector Forward=(At-Eye).GetSafeNormal();
            const FVector Side=Guard->GetActorUpVector().Cross(Forward).GetSafeNormal();
            const FVector Up=Forward.Cross(Side);
            FCollisionQueryParams Q(SCENE_QUERY_STAT(VoyagerArsenalSight),true,Walker.Get());
            for(double Z:{0.,5.,-5.,10.,-10.,15.,-15.})for(double Y:{0.,5.,-5.,10.,-10.})
            {
                const FVector Ray=(At+Z*Up+Y*Side-Eye).GetSafeNormal();
                FHitResult Hit;
                if(!VoyagerBodyTrace::Trace(PC->GetWorld(),Hit,Eye,Eye+Ray*120000.,Q)||
                   Hit.GetActor()!=Guard.Get()||VoyagerBodyTrace::Part(Hit)!=1)continue;
                PC->SetControlRotation(Ray.Rotation());
                Walker->ServerMine(FVector_NetQuantizeNormal(Ray));
                ++Shots;
                return true;
            }
            return false;
        }
        bool Pack(const AVoyagerController* PC,const AVoyagerPlayerState* PS)const
        {
            return PC->Magazine==Rounds&&PS->ItemCount(EVoyagerItem::EnergyCell)==Cells;
        }
        // The patrol can be in open ground by the fourth shot. Provide one
        // obstruction off the firing line without moving the defender or
        // choosing its goal. Verify actual occlusion and return to fire.
        void AddCover()
        {
            auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
            if(!Cube)return Fail(TEXT("NO_COVER_MESH"));
            const FVector At=Guard->GetActorLocation();
            const FVector Up=Guard->GetActorUpVector();
            const FVector Forward=FVector::VectorPlaneProject(Walker->GetActorLocation()-At,Up).GetSafeNormal();
            auto* Wall=NewObject<UStaticMeshComponent>(Guard->GetWorld()->GetWorldSettings());
            Wall->SetMobility(EComponentMobility::Static);
            Wall->SetStaticMesh(Cube);
            const FVector Side=Forward.Cross(Up);
            const FVector Center=FMath::Lerp(At,Walker->GetActorLocation(),.45)+Side*205.+Up*94.;
            Wall->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZX(Up,Forward).ToQuat(),Center,FVector(.65,1.45,3.2)));
            Wall->SetCollisionProfileName(TEXT("BlockAll"));
            Wall->SetGenerateOverlapEvents(false);
            Wall->RegisterComponent();
            Barrier=Wall;
        }
        void Observe(AVoyagerController* PC,double Now)
        {
            const int32 Fired=Guard->ShotsFired();
            const auto& Gun=VoyagerArsenal::Profile(EVoyagerItem::Carbine);
            const FVector At=Guard->GetActorLocation();
            PC->SetControlRotation((Guard->AimPoint()-Walker->GetPawnViewLocation()).Rotation());
            if(!Fired)return;
            const auto* Weapon=Cast<USceneComponent>(Guard->FindComponentByTag(USceneComponent::StaticClass(),TEXT("VoyagerWeapon")));
            if(!Weapon||!Weapon->IsVisible()||!Weapon->GetAttachParent()||Weapon->ComponentHasTag(TEXT("VoyagerSlung"))||
               Weapon->ComponentHasTag(TEXT("VoyagerDroppedWeapon")))return Fail(TEXT("LOST_WEAPON"));
            const float Reload=VoyagerArsenal::Reload(Guard.Get());
            if(Fired==Gun.magazine-1&&Guard->IsCharging()&&!Barrier.IsValid())return AddCover();
            if(Reload>=0.f)
            {
                if(Fired!=Gun.magazine||Guard->IsCharging())return Fail(TEXT("NPC_RELOAD_FIRE"));
                if(!ReloadFrames)ReloadStart=Now;
                ++ReloadFrames;
                if(!Concealed&&Guard->CoverMoves()>0)
                {
                    FHitResult Screen;
                    const FCollisionQueryParams Q(SCENE_QUERY_STAT(ArsenalCover),false,Walker.Get());
                    Concealed=PC->GetWorld()->LineTraceSingleByObjectType(Screen,Walker->GetPawnViewLocation(),
                        At+Guard->GetActorUpVector()*146.,FCollisionObjectQueryParams(ECC_WorldStatic),Q);
                }
                if(!Reloading&&Reload>.18f&&Reload<.46f)
                {
                    Capture(TEXT("Reload"));
                    Reloading=true;
                }
            }
            else if(ReloadFrames&&!ReloadDuration)ReloadDuration=Now-ReloadStart;
            else if(Fired<Gun.magazine&&!Guard->IsCharging())
            {
                if(!VoyagerArsenal::Ready(Guard.Get()))return Fail(TEXT("HOLSTER_DURING_COOLDOWN"));
                if(!ReadyFrames)
                {
                    First=At;
                    LateralAxis=Guard->GetActorUpVector().Cross(Walker->GetActorLocation()-At).GetSafeNormal();
                }
                ++ReadyFrames;
                Lateral=FMath::Max(Lateral,FMath::Abs((At-First).Dot(LateralAxis)));
                // Check the actual rendered attachment, not only the replicated combat flag.
                const double Facing=Weapon->GetForwardVector().Dot((Walker->GetActorLocation()-At).GetSafeNormal());
                if(!Cooling&&Lateral>30.&&Facing>.45)
                {
                    Capture(TEXT("Cooldown"));
                    Cooling=true;
                }
            }
            if(Fired<=Gun.magazine)return;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER ARSENAL AUDIT npc_shots=%d ready_frames=%d reload_frames=%d reload_s=%.2f tactical_moves=%d cover_moves=%d lateral_cm=%.1f concealed=%d"),
                Fired,ReadyFrames,ReloadFrames,ReloadDuration,Guard->TacticalMoves(),Guard->CoverMoves(),Lateral,int32(Concealed));
            if(!Cooling||!Reloading||ReloadDuration<Gun.reload_ticks*.05-.2||Guard->TacticalMoves()<1||!Concealed)
                return Fail(TEXT("NPC_TACTICS"));
            if(Barrier.IsValid())Barrier->DestroyComponent();
            Approach(PC,325.);
            Advance(EStep::Fire,Now);
        }

        void Update(AVoyagerController* PC,AVoyagerGameMode* GM,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            const double Now=PC->GetWorld()->GetTimeSeconds();
            if(!Since)
            {
                Since=Now;
                if(!FParse::Value(FCommandLine::Get(),TEXT("ArsenalOutput="),Folder))return Fail(TEXT("FOLDER"));
                Timed=FParse::Param(FCommandLine::Get(),TEXT("ArsenalNoCaptures"));
                PC->SetIgnoreLookInput(true);
                PC->SetIgnoreMoveInput(true);
                Balance=PS->Minerals;
            }
            const double Age=Now-Since;
            if(Age>22.)return Fail(TEXT("TIMEOUT"));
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
                for(const auto Item:{EVoyagerItem::Shotgun,EVoyagerItem::Sniper,EVoyagerItem::Pistol})
                {
                    Walker->ServerSelectQuickSlot(VoyagerHotbar::WeaponSlot(Item));
                    if(PS->ItemCount(Item)||Walker->EquippedWeapon()!=EVoyagerItem::Count)return Fail(TEXT("UNEARNED_WEAPON"));
                }
                Select(PC,Now);
                return;
            }
            if(Timed)
            {
                const double Wall=FPlatformTime::Seconds();
                if(Previous)Frames.Add(1000.*(Wall-Previous));
                Previous=Wall;
            }
            if(!Walker.IsValid()||!Guard.IsValid()||Walker->Health<=0||PC->GetPawn()!=Walker.Get())return Fail(TEXT("ACTORS"));
            if(Stage!=EStep::Verify&&!Pack(PC,PS))return Fail(TEXT("PACK"));
            const auto& Step=Route[Index];
            if(Stage==EStep::Observe)return Observe(PC,Now);
            if(Stage==EStep::Fire)
            {
                PC->SetControlRotation((Guard->AimPoint()-Walker->GetPawnViewLocation()).Rotation());
                if(Age<.22)return;
                if(Step.Photo&&!Photo){Capture(Step.Photo);return;}
                if(Age<.31||FScreenshotRequest::IsScreenshotRequested())return;
                if(Step.PlayerGun==EVoyagerItem::Shotgun)Approach(PC,125.);
                if(!Headshot(PC))return;
                const int32 Cost=VoyagerItems::IsWeapon(Step.PlayerGun)?VoyagerArsenal::Profile(Step.PlayerGun).cell_cost:1;
                Rounds-=Cost;
                Cells-=Cost;
                if(!Pack(PC,PS)||Guard->Health||!Guard->Trauma.bFatal)return Fail(TEXT("FIRE"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER ARSENAL AUDIT defeated=%d weapon=%s cells_spent=%d magazine=%d"),
                    Step.Slot,Step.Photo?Step.Photo:TEXT("Sidearm"),Cost,Rounds);
                // An immediate swap to the sidearm must not bypass recovery.
                Walker->ServerSelectQuickSlot(1);
                Walker->ServerMine(FVector_NetQuantizeNormal(Walker->GetActorForwardVector()));
                if(!Pack(PC,PS))return Fail(TEXT("CADENCE"));
                if(Step.Slot==5)
                {
                    Place(PC,AVoyagerBastion::Center()+FVector(4500.,0.,0.),Guard->AimPoint());
                    PC->ServerReload();
                    if(PC->ReloadRemaining<=0.f)return Fail(TEXT("RELOAD_START"));
                    Advance(EStep::Verify,Now);
                }
                else Advance(EStep::Settle,Now);
                return;
            }
            const FVector At=VoyagerDroppedWeapon::Location(Guard.Get());
            if(Stage==EStep::Settle)
            {
                if(Age<1.)return;
                if(At.IsNearlyZero())return Fail(TEXT("NO_DROP"));
                Place(PC,At+(At-Guard->GetActorLocation()).GetSafeNormal2D()*115.,At);
                Advance(EStep::Collect,Now);
                return;
            }
            if(Stage==EStep::Collect)
            {
                if(Age<.22)return;
                if(At.IsNearlyZero()||VoyagerDroppedWeapon::Prompt(Walker.Get()).IsEmpty())return Fail(TEXT("NO_PROMPT"));
                Walker->ServerInteract();
                ++Claims;
                Cells+=VoyagerArsenal::Profile(Step.GuardGun).drop_cells;
                if(!Pack(PC,PS)||PS->ItemCount(Step.GuardGun)!=1||Walker->EquippedWeapon()!=Step.GuardGun||
                    Walker->QuickSlot()!=VoyagerHotbar::WeaponSlot(Step.GuardGun)||!VoyagerDroppedWeapon::Location(Guard.Get()).IsNearlyZero())
                    return Fail(TEXT("CLAIM"));
                Walker->ServerInteract();
                if(!Pack(PC,PS)||PS->ItemCount(Step.GuardGun)!=1)return Fail(TEXT("DUPLICATE_PICKUP"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER ARSENAL AUDIT pickup=%s cells=%d magazine=%d"),
                    VoyagerItems::Name(Step.GuardGun),Cells,Rounds);
                ++Index;
                Select(PC,Now);
                return;
            }
            if(Age<1.65)return;
            if(PC->Magazine!=24||PC->ReloadRemaining>0.f||PS->ItemCount(EVoyagerItem::EnergyCell)!=Cells)return Fail(TEXT("RELOAD_FINISH"));
            for(const auto Item:{EVoyagerItem::Carbine,EVoyagerItem::Shotgun,EVoyagerItem::Sniper,EVoyagerItem::Pistol})
                if(PS->ItemCount(Item)!=1)return Fail(TEXT("MISSING_GEAR"));
            constexpr int32 ExpectedMask=(1<<3)|(1<<4)|(1<<5)|(1<<6)|(1<<7);
            if(Shots!=5||Claims!=4||PS->Minerals!=Balance+60||State->BastionMask!=ExpectedMask||!GM->SaveExpedition(true))
                return Fail(TEXT("OUTCOME"));
            const auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Arsenal"),0));
            if(!Save||Save->bInvalidCityPayload||Save->BastionMask!=ExpectedMask||Save->Minerals!=PS->Minerals||Save->Items!=PS->Items)
                return Fail(TEXT("READBACK"));
            if(Timed&&Frames.Num()>1)
            {
                Frames.Sort();
                double Total=0.;
                for(double Ms:Frames)Total+=Ms;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER ARSENAL AUDIT TIMING frames=%d fps=%.2f p95=%.2fms max=%.2fms"),
                    Frames.Num(),1000.*Frames.Num()/Total,Frames[Frames.Num()*95/100],Frames.Last());
            }
            UE_LOG(LogTemp,Display,TEXT("VOYAGER ARSENAL AUDIT COMPLETE shots=%d pickups=%d cells=%d save=1 player_hp=%.1f"),
                Shots,Claims,Cells,Walker->Health);
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerArsenalAudit"));
        if(!Enabled||!World||!World->IsGameWorld()||World->GetNetMode()!=NM_Standalone||World->GetTimeSeconds()<5.)return;
        static FRun Run;
        if(Run.Stage==EStep::Done)return;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(!PC||!GM||!State||!PS||!PC->GetPawn())return;
        Run.Update(PC,GM,State,PS);
    }
    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
