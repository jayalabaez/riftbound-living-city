// Isolated Eos regression. Move only the observer and add one test baffle.
// Both wounds run through the live pose trace and ordinary sidearm RPC.
#include "VoyagerBastion.h"
#include "VoyagerBleed.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace VoyagerInjuryAudit
{
    enum class EStep : uint8 { Park,Exit,AimLeg,Leg,AimArm,Arm,Done };
    struct FRun
    {
        EStep Stage=EStep::Park;
        TWeakObjectPtr<AVoyagerCharacter> Walker;
        TWeakObjectPtr<AVoyagerBastion> Guard;
        TWeakObjectPtr<UStaticMeshComponent> Baffle;
        FVector Origin,Sight;
        FString Folder;
        int32 Rounds=0,Cells=0,Balance=0,Shots=0;
        double Since=0.,LastTry=0.,LastFrame=0.,AidTime=0.;
        double Crawl=0.,LowHip=999.,LowHead=999.,GripHigh=-999.,GripLow=999.;
        TArray<double> Frames;
        bool Timed=false,Falling=false,Grounded=false,Drop=false,Cover=false,Aid=false,Flank=false;

        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER INJURY AUDIT FAIL stage=%d shots=%d hp=%d reason=%s"),
                int32(Stage),Shots,Guard.IsValid()?Guard->Health:-1,Reason);
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Capture(const TCHAR* Name)
        {
            if(!Timed)FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),false,false);
        }
        void Place(AVoyagerController* PC,FVector At)
        {
            const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At);
            const FVector Start=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,94.);
            Walker->SetActorLocationAndRotation(Start,Voyager::TangentRotation(Up,Guard->GetActorLocation()-Start),
                false,nullptr,ETeleportType::TeleportPhysics);
            PC->SetControlRotation((Guard->AimPoint()-Walker->GetPawnViewLocation()).Rotation());
        }
        void Approach(AVoyagerController* PC,int32 Slot,double Now)
        {
            for(TActorIterator<AVoyagerBastion> It(PC->GetWorld());It;++It)
            {
                if(It->Slot!=Slot||It->Health!=125)continue;
                Guard=*It;
                const FVector At=Guard->GetActorLocation();
                const FVector Out=(At-AVoyagerBastion::Site((Slot-3)/2)).GetSafeNormal2D();
                Place(PC,At+Out*370.);
                Stage=Slot==3?EStep::AimLeg:EStep::AimArm;
                Since=Now;
                Aid=Flank=false;
                AidTime=0.;
                return;
            }
            Fail(TEXT("PATROL"));
        }

        // One waist-to-ceiling obstacle outside the direct line of fire. The
        // defender has a clear lateral path to either side and only one side hides it.
        bool InstallBaffle()
        {
            auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
            if(!Cube)return false;
            const FVector Up=Guard->GetActorUpVector();
            const FVector Axis=FVector::VectorPlaneProject(Origin-Sight,Up).GetSafeNormal();
            const FVector Center=Origin-Axis*188.-Up.Cross(Axis)*115.+Up*100.;
            auto* Wall=NewObject<UStaticMeshComponent>(Walker->GetWorld()->GetWorldSettings());
            Wall->SetMobility(EComponentMobility::Static);
            Wall->SetStaticMesh(Cube);
            Wall->SetWorldTransform(FTransform(Voyager::TangentRotation(Up,Axis),Center,FVector(.23,1.28,2.2)));
            Wall->SetCollisionProfileName(TEXT("BlockAll"));
            Wall->SetGenerateOverlapEvents(false);
            Wall->RegisterComponent();
            Baffle=Wall;
            return Wall->IsRegistered();
        }

        bool Aim(USkeletalMeshComponent* Mesh,bool Leg,FVector& Dir)const
        {
            const FVector Joint=Leg?FMath::Lerp(Mesh->GetBoneLocation(TEXT("lowerleg01_L")),Mesh->GetBoneLocation(TEXT("foot_L")),.42):
                Mesh->GetBoneLocation(TEXT("lowerarm01_L"));
            const FVector Forward=(Joint-Sight).GetSafeNormal();
            const FVector Side=Guard->GetActorUpVector().Cross(Forward).GetSafeNormal();
            const FVector Vertical=Forward.Cross(Side);
            FCollisionQueryParams Q(SCENE_QUERY_STAT(InjurySight),true,Walker.Get());
            for(double Z:{0.,6.,-6.,12.,-12.})for(double Y:{0.,5.,-5.,10.,-10.})
            {
                const FVector Ray=(Joint+Side*Y+Vertical*Z-Sight).GetSafeNormal();
                FHitResult Hit;
                if(VoyagerBodyTrace::Trace(Walker->GetWorld(),Hit,Sight,Sight+Ray*120000.,Q)&&
                   Hit.GetActor()==Guard.Get()&&VoyagerBodyTrace::Part(Hit)==(Leg?4:2))
                {Dir=Ray;return true;}
            }
            return false;
        }

        void Update(AVoyagerController* PC,AVoyagerGameMode* GM,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            auto* World=PC->GetWorld();
            const double Now=World->GetTimeSeconds();
            if(!Since)
            {
                Since=Now;
                if(!FParse::Value(FCommandLine::Get(),TEXT("InjuryOutput="),Folder))return Fail(TEXT("FOLDER"));
                Timed=FParse::Param(FCommandLine::Get(),TEXT("InjuryNoCaptures"));
                if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
                PC->SetIgnoreLookInput(true);
                PC->SetIgnoreMoveInput(true);
                Balance=PS->Minerals;
            }
            const double Age=Now-Since;
            if(Age>12.)return Fail(TEXT("TIMEOUT"));
            if(!Voyager::IsHostilePlanet(State->SystemSeed,State->PlanetIndex)||PS->WantedStars||
               State->BastionMask||PS->Minerals!=Balance)return Fail(TEXT("WORLD_OR_REWARD"));
            if(Stage<=EStep::Exit)
            {
                auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
                if(!Ship)return Fail(TEXT("SHIP"));
                if(Stage==EStep::Park)
                {
                    if(Age<2.)return;
                    Ship->DisableInput(PC);
                    Ship->ResetFlight(AVoyagerBastion::Center()+FVector(0,0,160),FRotator::ZeroRotator,true);
                    Stage=EStep::Exit;Since=Now;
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
                if(!Walker->bWeaponMode||Rounds<2||Cells<2)return Fail(TEXT("EQUIP"));
                Approach(PC,3,Now);
                return;
            }
            if(Timed)
            {
                const double Wall=FPlatformTime::Seconds();
                if(LastFrame)Frames.Add(1000.*(Wall-LastFrame));
                LastFrame=Wall;
            }
            if(!Guard.IsValid()||!Walker.IsValid()||Walker->Health<=0||PC->GetPawn()!=Walker.Get())return Fail(TEXT("ACTORS"));
            if(PC->Magazine!=Rounds-Shots||PS->ItemCount(EVoyagerItem::EnergyCell)!=Cells-Shots)return Fail(TEXT("AMMO"));
            auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
            if(!Mesh||!Mesh->GetSkeletalMeshAsset())return Fail(TEXT("MESH"));
            const auto& Hit=Guard->Trauma;
            const FVector At=Guard->GetActorLocation(),Up=Guard->GetActorUpVector();
            if(Stage==EStep::AimLeg||Stage==EStep::AimArm)
            {
                if(Age<.56)return;
                const bool Leg=Stage==EStep::AimLeg;
                Origin=At;
                Sight=Walker->GetActorLocation()+Walker->GetActorUpVector()*64.;
                if(!Leg&&!Baffle.IsValid()&&!InstallBaffle())return Fail(TEXT("BAFFLE"));
                FVector Dir;
                if(!Aim(Mesh,Leg,Dir))return;
                PC->SetControlRotation(Dir.Rotation());
                Walker->ServerMine(FVector_NetQuantizeNormal(Dir));
                ++Shots;
                if(Guard->Health!=(Leg?98:101)||Hit.Part!=(Leg?4:2)||Hit.bFatal)return Fail(TEXT("DIRECT_HIT"));
                Stage=Leg?EStep::Leg:EStep::Arm;
                Since=Now;
                return;
            }
            const bool Leg=Stage==EStep::Leg;
            if(!Guard->Health||Hit.bFatal||Hit.SeverMask||Hit.bDisarmed==Leg)return Fail(TEXT("SURVIVAL_OR_WEAPON"));
            if(Age>.12&&(Hit.Reacting()||Hit.bDisarmed)&&Guard->IsCharging())return Fail(TEXT("ATTACK_WHILE_DISABLED"));
            const double Hip=(Mesh->GetBoneLocation(TEXT("root"))-At).Dot(Up);
            const double Head=(Mesh->GetBoneLocation(TEXT("head"))-At).Dot(Up);
            if(!FMath::IsFinite(Hip)||!FMath::IsFinite(Head))return Fail(TEXT("BONE_TRANSFORM"));
            const double Travel=FVector::VectorPlaneProject(At-Origin,Up).Size();
            const FVector AimAt=(!Leg&&Age<.95?Origin:At)+Up*(Leg?FMath::Clamp(Head*.65,30.,105.):Age<.95?44.:83.);
            PC->SetControlRotation((AimAt-Walker->GetPawnViewLocation()).Rotation());
            if(Leg)
            {
                if(Age>.4&&!Falling){Capture(TEXT("Fall"));Falling=true;}
                if(Age>.85&&Hit.Prone()&&!Hit.Treating()&&Age<2.1)
                {
                    LowHip=FMath::Min(LowHip,Hip);
                    LowHead=FMath::Min(LowHead,Head);
                    Crawl=FMath::Max(Crawl,Travel);
                    if(Age>1.27&&!Grounded)
                    {
                        FCollisionQueryParams Query(SCENE_QUERY_STAT(InjuryOverhead),true,Walker.Get());
                        const FVector High=At+Up*138.;
                        const FVector Forward=(High-Sight).GetSafeNormal();
                        FHitResult Ray;
                        if(VoyagerBodyTrace::Trace(World,Ray,Sight,High+Forward*145.,Query)&&Ray.GetActor()==Guard.Get())
                            return Fail(TEXT("UPRIGHT_GHOST"));
                        const FVector Chest=Mesh->GetBoneLocation(TEXT("spine03"));
                        if(!VoyagerBodyTrace::Trace(World,Ray,Sight,Chest+(Chest-Sight).GetSafeNormal()*30.,Query)||
                           Ray.GetActor()!=Guard.Get())return Fail(TEXT("MISSED_CRAWLER"));
                        Capture(TEXT("Crawl"));
                        Grounded=true;
                    }
                }
            }
            else
            {
                auto* Gun=Cast<USceneComponent>(Guard->FindComponentByTag(USceneComponent::StaticClass(),TEXT("VoyagerDroppedWeapon")));
                if(!Gun||!Gun->IsVisible())return Fail(TEXT("MISSING_WEAPON"));
                const double Height=(Gun->GetComponentLocation()-Origin).Dot(Up);
                GripHigh=FMath::Max(GripHigh,Height);
                if(Gun->ComponentHasTag(TEXT("VoyagerDroppedRest")))GripLow=FMath::Min(GripLow,Height);
                if(Age>.79&&!Drop){Capture(TEXT("Dropped"));Drop=true;}
                if(Hit.Covered())
                {
                    FHitResult Wall;
                    FCollisionQueryParams Q(SCENE_QUERY_STAT(InjuryCover),false,Guard.Get());
                    if(World->LineTraceSingleByObjectType(Wall,Sight,At+Up*125.,FCollisionObjectQueryParams(ECC_WorldStatic),Q)&&
                       Wall.GetComponent()==Baffle.Get())Cover=true;
                }
                if(Cover&&!Flank&&Age>1.08)
                {
                    const FVector Axis=FVector::VectorPlaneProject(Origin-Sight,Up).GetSafeNormal();
                    Place(PC,At+Axis*300.);
                    Flank=true;
                }
            }
            if(Hit.Treating())
            {
                if(!AidTime)AidTime=Now;
                if(!Aid&&Now-AidTime>.66&&(!Leg||Hit.Prone()))
                {
                    Capture(Leg?TEXT("ProneAid"):TEXT("ArmAid"));
                    Aid=true;
                }
            }
            if(Age<(Leg?7.95:6.2)||FScreenshotRequest::IsScreenshotRequested())return;
            // Wait past the fifth deadline. A natural clot would leave 88 or
            // 96 HP respectively. Earlier treatment must save at least one pulse.
            const int32 HP=Guard->Health;
            const int32 Loss=(Leg?98:101)-HP;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER INJURY AUDIT slot=%d hp=%d loss=%d aid=%d travel_cm=%.1f covered=%d hip_cm=%.1f head_cm=%.1f grip_cm=%.1f..%.1f"),
                int32(Guard->Slot),HP,Loss,int32(Aid),Travel,int32(Cover),LowHip,LowHead,GripLow,GripHigh);
            if(!Aid||Loss<=0||Loss>=(Leg?10:5)||Guard->FindComponentByClass<UVoyagerBleed>()||Hit.Treating())
                return Fail(TEXT("AID_OR_CLOT"));
            if(Leg)
            {
                if(!Grounded||LowHip< -15.||LowHip>55.||LowHead>84.||Crawl<34.||Hit.Prone()||Head<125.)
                    return Fail(TEXT("CRAWL_OR_RISE"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER INJURY AUDIT PASS crawl_cm=%.1f recovered_head_cm=%.1f"),Crawl,Head);
                Approach(PC,5,Now);
                return;
            }
            if(!Cover||!Drop||GripHigh-GripLow<50.||GripLow< -18.||GripLow>40.)return Fail(TEXT("DROP_OR_COVER"));
            if(!GM->SaveExpedition(true))return Fail(TEXT("SAVE"));
            const auto* Saved=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Injury"),0));
            if(!Saved||Saved->bInvalidCityPayload||Saved->BastionMask||Saved->Minerals!=Balance||Saved->Items!=PS->Items)
                return Fail(TEXT("SAVE_READBACK"));
            if(Timed&&Frames.Num()>1)
            {
                Frames.Sort();
                double Total=0.;
                for(double Ms:Frames)Total+=Ms;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER INJURY AUDIT TIMING frames=%d fps=%.2f p95=%.2fms max=%.2fms"),
                    Frames.Num(),1000.*Frames.Num()/Total,Frames[Frames.Num()*95/100],Frames.Last());
            }
            UE_LOG(LogTemp,Display,TEXT("VOYAGER INJURY AUDIT COMPLETE shots=%d aid=2 disarmed=1 cover=1 kills=0 save=1"),Shots);
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerInjuryAudit"));
        if(!Enabled||!World||!World->IsGameWorld()||World->GetNetMode()!=NM_Standalone||World->GetTimeSeconds()<5.)return;
        static FRun Run;
        if(Run.Stage==EStep::Done)return;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(PC&&GM&&State&&PS&&PC->GetPawn())Run.Update(PC,GM,State,PS);
    }

    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
