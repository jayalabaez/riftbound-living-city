// Isolated on-foot precision regression. Move the observer between live
// patrols. Only the actual sidearm and blaster can alter a defender.
#include "VoyagerBastion.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerTraumaFX.h"
#include "VoyagerRagdoll.h"
#include "Animation/AnimationAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Camera/CameraComponent.h"
#include "InputKeyEventArgs.h"

namespace VoyagerTraumaAudit
{
    // Isolated solver load test. Stage nine real character meshes together
    // on the Eos landing field. The ordinary encounter below covers damage,
    // credit and weapon handling independently of this synthetic burst.
    struct FStress
    {
        TWeakObjectPtr<USkeletalMeshComponent> Bodies[9];
        FVector Field=FVector::ZeroVector;
        TArray<double> Times;
        int32 Phase=0,Peak=0;
        double Started=0.,Previous=0.;
        void Finish(const TCHAR* Reason)
        {
            if(Reason)UE_LOG(LogTemp,Error,TEXT("VOYAGER TRAUMA AUDIT FAIL stress=%s phase=%d"),Reason,Phase);
            Phase=-1;
            FPlatformMisc::RequestExit(false);
        }

        void Run(AVoyagerController* PC)
        {
            if(Phase<0)return;
            auto* World=PC->GetWorld();
            const double Now=World->GetTimeSeconds();
            const double Age=Now-Started;
            if(!Phase)
            {
                auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
                if(!Ship)return Finish(TEXT("CRAFT"));
                const FVector Base=AVoyagerBastion::Center();
                Ship->DisableInput(PC);
                Ship->ResetFlight(Base+FVector(0,0,160),FRotator::ZeroRotator,true);
                Field=Base+FVector(2100,0,0);
                const TCHAR* Names[]={TEXT("Guard"),TEXT("Male"),TEXT("Female")};
                for(int32 I=0;I<9;++I)
                {
                    const auto* Variant=Names[I%3];
                    const FString Folder=FString::Printf(TEXT("/Game/Characters/Import/%s/Citizen%s/SkeletalMeshes/Citizen%s"),Variant,Variant,Variant);
                    auto* Model=LoadObject<USkeletalMesh>(nullptr,*(Folder+TEXT(".Citizen")+Variant));
                    const FString Anim=FString::Printf(TEXT("Citizen%sA_Citizen%s_Idle"),Variant,Variant);
                    auto* Clip=LoadObject<UAnimationAsset>(nullptr,*(Folder+TEXT("A_Citizen")+Variant+TEXT("_Idle.")+Anim));
                    if(!Model||!Clip)return Finish(TEXT("MODEL"));
                    const FVector P=Field+FVector((I/3-1)*240.,(I%3-1)*240.,0.);
                    const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,P);
                    const FVector Ground=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,3.);
                    const auto Rotation=Voyager::TangentRotation(Up,-FVector::ForwardVector);
                    auto* Subject=World->SpawnActor<AActor>(Ground,Rotation);
                    if(!Subject)return Finish(TEXT("SPAWN"));
                    auto* Root=NewObject<USceneComponent>(Subject);
                    Subject->SetRootComponent(Root);
                    Root->RegisterComponent();
                    Subject->SetActorLocationAndRotation(Ground,Rotation);
                    auto* Mesh=NewObject<USkeletalMeshComponent>(Subject);
                    Mesh->SetupAttachment(Root);
                    Mesh->SetRelativeRotation(FRotator(0,-90,0));
                    Mesh->SetSkeletalMeshAsset(Model);
                    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
                    Mesh->RegisterComponent();
                    Mesh->PlayAnimation(Clip,true);
                    Bodies[I]=Mesh;
                }
                Started=Now;
                Phase=1;
                return;
            }
            if(Phase==1&&Age<2.5)return;
            const double Wall=FPlatformTime::Seconds();
            if(Previous)Times.Add(1000.*(Wall-Previous));
            Previous=Wall;
            if(Phase==1)
            {
                for(int32 I=0;I<9;++I)
                {
                    auto* Mesh=Bodies[I].Get();
                    if(!Mesh)return Finish(TEXT("LOST_MESH"));
                    const FVector Chest=Mesh->GetBoneLocation(TEXT("spine01"));
                    const bool Launched=VoyagerRagdoll::Fall(Mesh,Chest,(Chest-Field).GetSafeNormal(),0,true,0.f);
                    if(Launched!=(I<8))return Finish(TEXT("BUDGET"));
                    if(!Launched)
                    {
                        const auto* Variant=TEXT("Female");
                        const FString Name=TEXT("CitizenFemaleA_CitizenFemale_Death");
                        auto* Clip=LoadObject<UAnimationAsset>(nullptr,*(FString(TEXT("/Game/Characters/Import/"))+Variant+TEXT("/CitizenFemale/SkeletalMeshes/")+Name+TEXT(".")+Name));
                        if(!Clip)return Finish(TEXT("FALLBACK"));
                        Mesh->PlayAnimation(Clip,false);
                    }
                }
                Phase=2;
                Started=Now;
            }
            const int32 Active=VoyagerRagdoll::Active(World);
            Peak=FMath::Max(Peak,Active);
            if(Active>8)return Finish(TEXT("OVERRUN"));
            if(Phase==2&&Now-Started>5.8)
            {
                double Low=1.e5,High=-1.e5;
                for(int32 I=0;I<8;++I)
                {
                    auto* Mesh=Bodies[I].Get();
                    if(!Mesh||!Mesh->IsSimulatingPhysics())return Finish(TEXT("RETIRED_EARLY"));
                    const FVector Hip=Mesh->GetBoneLocation(TEXT("root"));
                    const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,Hip);
                    const double Height=(Hip-Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up)).Dot(Up);
                    Low=FMath::Min(Low,Height);
                    High=FMath::Max(High,Height);
                    if(Hip.ContainsNaN())return Finish(TEXT("NONFINITE"));
                }
                UE_LOG(LogTemp,Display,TEXT("VOYAGER STRESS rest awake=%d hip_cm=%.1f..%.1f"),Active,Low,High);
                if(Peak!=8||Active||Low< -40.||High>65.)return Finish(TEXT("SUPPORT"));
                VoyagerRagdoll::Shockwave(World,Field+FVector(0,0,130),1850.f);
                const int32 Woken=VoyagerRagdoll::Active(World);
                UE_LOG(LogTemp,Display,TEXT("VOYAGER STRESS reactivated=%d"),Woken);
                if(Woken<1||Woken>8)return Finish(TEXT("WAKE"));
                Started=Now;
                Phase=3;
            }
            if(Phase!=3||Now-Started<5.8)return;
            if(Active||Times.Num()<2)return Finish(TEXT("RESLEEP"));
            Times.Sort();
            double Total=0.;
            for(double Time:Times)Total+=Time;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER STRESS PASS peak=%d fallback=1 asleep=8 frames=%d fps=%.2f p95=%.2fms max=%.2fms"),
                Peak,Times.Num(),1000.*Times.Num()/Total,Times[Times.Num()*95/100],Times.Last());
            Finish(nullptr);
        }
    };

    enum class EStep : uint8 { Start,Exit,Head,Body,Second,Leg,Third,Chest,Blast,Verify,Done };

    struct FRun
    {
        EStep Stage=EStep::Start;
        TWeakObjectPtr<AVoyagerCharacter> Walker;
        TWeakObjectPtr<AVoyagerBastion> Guard;
        FString Folder;
        int32 Ammo=0,Cells=0,Balance=0,Shots=0,Kills=0,Mask=0;
        double Since=0.,LastShot=0.;
        bool Headless=false,Photo=false,NoCaptures=false;
        double Previous=0.;
        double BlastPeak=0.,BlastTravel=0.,BlastTilt=0.;
        int32 AwakePeak=0;
        bool FallPhoto=false,AirPhoto=false,ContactChecked=false;
        int32 PhysicsKills=0;

        FVector HipOffset()const
        {
            const auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
            return Mesh->GetBoneLocation(TEXT("root"))-Guard->GetActorLocation();
        }
        void Track()
        {
            if(Headless||NoCaptures)return;
            auto* PC=Cast<APlayerController>(Walker->GetController());
            if(PC)PC->SetControlRotation((Guard->GetActorLocation()+HipOffset()-Walker->GetPawnViewLocation()).Rotation());
        }
        TArray<double> Frames;
        VoyagerTraumaFX::FStats Peak;

        void Advance(EStep Next,double Now){Stage=Next;Since=Now;Photo=false;}
        void Fail(const TCHAR* Reason)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER TRAUMA AUDIT FAIL stage=%d shots=%d mask=%d reason=%s"),int32(Stage),Shots,Mask,Reason);
            Stage=EStep::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Capture(const TCHAR* Name)const
        {
            if(!Headless&&!NoCaptures)FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),false,false);
        }

        void Approach(AVoyagerController* PC,int32 Slot,EStep Next,double Now)
        {
            for(TActorIterator<AVoyagerBastion> It(PC->GetWorld());It;++It)
            {
                if(It->Slot!=Slot||It->Health!=125)continue;
                Guard=*It;
                const FVector At=Guard->GetActorLocation();
                const FVector Out=(At-AVoyagerBastion::Site((Slot-3)/2)).GetSafeNormal2D();
                const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At+Out*(Next==EStep::Chest?900.:310.));
                const FVector Start=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,91.);
                Walker->SetActorLocationAndRotation(Start,Voyager::TangentRotation(Up,-Out),false,nullptr,ETeleportType::TeleportPhysics);
                PC->SetControlRotation((Guard->AimPoint()-Walker->GetPawnViewLocation()).Rotation());
                Advance(Next,Now);
                return;
            }
            Fail(TEXT("MISSING_PATROL"));
        }

        // The free-flight regression needs clearance beyond the target.
        // A new battery baffle can correctly arrest the body after one metre.
        // Move only the observer and preserve the original physics thresholds.
        bool BlastLane(AVoyagerController* PC)
        {
            const FVector At=Guard->GetActorLocation(),Up=Guard->GetActorUpVector();
            const FVector Out=FVector::VectorPlaneProject(Walker->GetActorLocation()-At,Up).GetSafeNormal();
            const FCollisionQueryParams Q(SCENE_QUERY_STAT(TraumaLaunchLane),false,Guard.Get());
            const FCollisionObjectQueryParams Walls(ECC_WorldStatic);
            const FVector Chest=At+Up*123.;
            auto* World=PC->GetWorld();
            for(double Offset:{0.,65.,-65.,100.,-100.,135.,-135.,180.})
            {
                const FVector Axis=Out.RotateAngleAxis(Offset,Up);
                const FVector Pole=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At+Axis*900.);
                const FVector Start=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Pole,94.);
                if(World->SweepTestByObjectType(Chest,Chest-Axis*700.,FQuat::Identity,Walls,
                    FCollisionShape::MakeSphere(82.f),Q))continue;
                if(World->SweepTestByObjectType(Chest,Start+Pole*38.,FQuat::Identity,Walls,
                    FCollisionShape::MakeSphere(50.f),Q))continue;
                if(Offset!=0.)Walker->SetActorLocationAndRotation(Start,Voyager::TangentRotation(Pole,-Axis),
                    false,nullptr,ETeleportType::TeleportPhysics);
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT clear launch azimuth=%.0f"),Offset);
                PC->SetControlRotation((Guard->AimPoint()-Walker->GetPawnViewLocation()).Rotation());
                return true;
            }
            return false;
        }

        // Sweep candidate rays across a small patch of the live pose. Do not
        // write hit results, disable cover or move the actor into the shot.
        bool Aim(uint8 Part,FVector& Dir)const
        {
            const FVector Eye=Walker->GetPawnViewLocation();
            auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
            if(!Mesh||!Mesh->GetSkeletalMeshAsset())return false;
            const FName Bone(Part==1?TEXT("head"):Part==4?TEXT("lowerleg01_L"):Part==2?TEXT("lowerarm01_L"):TEXT("spine03"));
            if(Mesh->GetBoneIndex(Bone)==INDEX_NONE)return false;
            const FVector Joint=Part==4?FMath::Lerp(Mesh->GetBoneLocation(Bone),Mesh->GetBoneLocation(TEXT("foot_L")),.42):
                Mesh->GetBoneLocation(Bone);
            const FVector Fwd=(Joint-Eye).GetSafeNormal();
            const FVector Side=Guard->GetActorUpVector().Cross(Fwd).GetSafeNormal();
            const FVector Vertical=Fwd.Cross(Side);
            FCollisionQueryParams Q(SCENE_QUERY_STAT(VoyagerTraumaAim),true,Walker.Get());
            for(double Z:{0.,5.,-5.,10.,-10.,15.,-15.})for(double Y:{0.,5.,-5.,10.,-10.})
            {
                const FVector Test=(Joint+Z*Vertical+Y*Side-Eye).GetSafeNormal();
                FHitResult Hit;
                if(!VoyagerBodyTrace::Trace(Walker->GetWorld(),Hit,Eye,Eye+Test*120000.,Q))continue;
                if(Hit.GetActor()!=Guard.Get()||VoyagerBodyTrace::Part(Hit)!=Part)continue;
                Dir=Test;
                return true;
            }
            return false;
        }

        void ConfirmKill(AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            ++Kills;
            Mask|=1<<Guard->Slot;
            if(Guard->Health||!Guard->Trauma.bFatal||Guard->IsCharging()||!Guard->Trauma.SeverMask||
               State->BastionMask!=Mask||PS->Minerals!=Balance+12*Kills)
                return Fail(TEXT("DEATH_MASK_OR_PRIZE"));
            if(Headless)return;
            auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
            if(!Mesh)return Fail(TEXT("NO_MESH"));
            if(!Mesh->ComponentHasTag(TEXT("VoyagerRagdoll")))return;
            if(Mesh->Bodies.Num()!=16||Mesh->Constraints.Num()!=15||!Mesh->IsSimulatingPhysics()||
               Mesh->GetCollisionEnabled()!=ECollisionEnabled::PhysicsOnly||Mesh->IsGravityEnabled())
                return Fail(TEXT("SOLVER_SETUP"));
            ++PhysicsKills;
        }

        void Update(AVoyagerController* PC,AVoyagerGameMode* GM,AVoyagerState* State,AVoyagerPlayerState* PS)
        {
            UWorld* World=PC->GetWorld();
            const double Now=World->GetTimeSeconds();
            if(!Since)
            {
                Since=Now;
                if(!FParse::Value(FCommandLine::Get(),TEXT("TraumaOutput="),Folder))return Fail(TEXT("FOLDER"));
                NoCaptures=FParse::Param(FCommandLine::Get(),TEXT("TraumaNoCaptures"));
                Headless=FParse::Param(FCommandLine::Get(),TEXT("NullRHI"));
                if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
                PC->SetIgnoreLookInput(true);
                PC->SetIgnoreMoveInput(true);
                Balance=PS->Minerals;
            }
            if(!Headless)
            {
                if(Stage>=EStep::Head&&NoCaptures)
                {
                    const double T=FPlatformTime::Seconds();
                    if(Previous)Frames.Add(1000.*(T-Previous));
                    Previous=T;
                }
                AwakePeak=FMath::Max(AwakePeak,VoyagerRagdoll::Active(World));
                const auto Stats=VoyagerTraumaFX::Stats(World);
                Peak.Pieces=FMath::Max(Peak.Pieces,Stats.Pieces);
                Peak.Drops=FMath::Max(Peak.Drops,Stats.Drops);
                Peak.Stains=FMath::Max(Peak.Stains,Stats.Stains);
                Peak.Wounds=FMath::Max(Peak.Wounds,Stats.Wounds);
            }
            const double Age=Now-Since;
            if(Age>9.)return Fail(TEXT("TIMEOUT"));
            if(!Voyager::IsHostilePlanet(State->SystemSeed,State->PlanetIndex)||PS->WantedStars)
                return Fail(TEXT("LOCATION_OR_WANTED"));
            if(Stage==EStep::Start||Stage==EStep::Exit)
            {
                auto* Craft=Cast<AVoyagerShip>(PC->GetPawn());
                if(!Craft||State->BastionMask)return Fail(TEXT("FRESH_EXPEDITION"));
                if(Stage==EStep::Start)
                {
                    if(Age<2.)return;
                    Craft->DisableInput(PC);
                    Craft->ResetFlight(AVoyagerBastion::Center()+FVector(0,0,160),FRotator::ZeroRotator,true);
                    Advance(EStep::Exit,Now);
                    return;
                }
                if(Age<1.5||Now-LastShot<.5)return;
                LastShot=Now;
                GM->LeaveShip(Craft);
                Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
                if(!Walker.IsValid())return;
                Walker->DisableInput(PC);
                if(!Walker->bWeaponMode)Walker->ToggleWeapon();
                Ammo=PC->Magazine;
                Cells=PS->ItemCount(EVoyagerItem::EnergyCell);
                if(!Walker->bWeaponMode||Ammo<9||Cells<13)return Fail(TEXT("EQUIP"));
                Approach(PC,3,EStep::Head,Now);
                return;
            }
            if(!Walker.IsValid()||Walker->Health<=0||PC->GetPawn()!=Walker.Get()||!Guard.IsValid())
                return Fail(TEXT("LOST_DEFENDER_OR_WALKER"));

            if(Stage==EStep::Blast)
            {
                if(Guard->Health>0)
                {
                    if(Age>1.)return Fail(TEXT("BLAST_NOT_LETHAL"));
                    return;
                }
                if(!Guard->Trauma.bBlast||Guard->Trauma.SeverMask!=62)return Fail(TEXT("BLAST_CLASS"));
                ConfirmKill(State,PS);
                if(Stage==EStep::Done)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT PASS blast mask=%d"),int32(Guard->Trauma.SeverMask));
                Advance(EStep::Verify,Now);
                return;
            }
            if(PS->Minerals!=Balance+12*Kills||State->BastionMask!=Mask)return Fail(TEXT("DUPLICATE_PRIZE"));
            if(Stage==EStep::Verify)
            {
                if(!Headless)
                {
                    const FVector Delta=HipOffset();
                    if(Delta.ContainsNaN()||Delta.Size()>2500.)return Fail(TEXT("BLAST_DIVERGED"));
                    const FVector Up=Guard->GetActorUpVector();
                    if(Age<.65&&Delta.Dot(Up)>120.)
                    {
                        const auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
                        const FVector Spine=Mesh->GetBoneLocation(TEXT("spine01"))-Mesh->GetBoneLocation(TEXT("spine03"));
                        const double Cos=FMath::Clamp(Spine.GetSafeNormal().Dot(Up),-1.,1.);
                        BlastTilt=FMath::Max(BlastTilt,FMath::RadiansToDegrees(FMath::Acos(Cos)));
                    }
                    BlastPeak=FMath::Max(BlastPeak,Delta.Dot(Up));
                    BlastTravel=FMath::Max(BlastTravel,FVector::VectorPlaneProject(Delta,Up).Size());
                    Track();
                }
                if(Age<.22)return;
                if(!Photo){Capture(TEXT("BlastAfter"));Photo=true;return;}
                if(Age>.55&&!AirPhoto){Capture(TEXT("Airborne"));AirPhoto=true;return;}
                if(Age<1.85||FScreenshotRequest::IsScreenshotRequested())return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT CHAOS kills=%d peak_awake=%d blast_peak_cm=%.1f travel_cm=%.1f tilt_deg=%.1f"),
                    PhysicsKills,AwakePeak,BlastPeak,BlastTravel,BlastTilt);
                if(PhysicsKills==3&&(BlastPeak<120.||BlastTravel<100.||BlastTilt<32.))return Fail(TEXT("BLAST_MOTION"));
                if(Shots!=9||PC->Magazine!=Ammo-Shots||PS->ItemCount(EVoyagerItem::EnergyCell)!=Cells-Shots-4)
                    return Fail(TEXT("AMMUNITION"));
                if(Frames.Num()>1)
                {
                    double Total=0.;
                    for(double Ms:Frames)Total+=Ms;
                    Frames.Sort();
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT TIMING frames=%d fps=%.2f p95=%.2fms max=%.2fms"),
                        Frames.Num(),1000.*Frames.Num()/Total,Frames[Frames.Num()*95/100],Frames.Last());
                }
                if(!GM->SaveExpedition(true))return Fail(TEXT("SAVE"));
                const auto* Saved=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Trauma"),0));
                if(!Saved||Saved->bInvalidCityPayload||Saved->BastionMask!=Mask||Saved->Minerals!=Balance+36)
                    return Fail(TEXT("SAVE_READBACK"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT FX drops=%d stains=%d pieces=%d wounds=%d"),
                    Peak.Drops,Peak.Stains,Peak.Pieces,Peak.Wounds);
                if(!Headless&&VoyagerTraumaFX::Level()>=2&&(!Peak.Drops||!Peak.Pieces||!Peak.Stains))
                    return Fail(TEXT("EFFECTS"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT COMPLETE kills=%d mask=%d shots=%d cells=%d minerals=%d save=1"),
                    Kills,Mask,Shots,Cells-PS->ItemCount(EVoyagerItem::EnergyCell),PS->Minerals-Balance);
                Stage=EStep::Done;
                FPlatformMisc::RequestExit(false);
                return;
            }
            if(Stage==EStep::Body)
            {
                if(Age<.12)return;
                if(!Photo){Capture(TEXT("HeadAfter"));Photo=true;return;}
                Track();
                if(Age>.65&&!FallPhoto){Capture(TEXT("Falling"));FallPhoto=true;return;}
                if(Age<2.3)return;
                if(!Headless&&!ContactChecked&&PhysicsKills)
                {
                    ContactChecked=true;
                    const double Height=HipOffset().Dot(Guard->GetActorUpVector());
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT CONTACT hip_cm=%.1f"),Height);
                    if(!FMath::IsFinite(Height)||Height< -30.||Height>65.)return Fail(TEXT("GROUND_CONTACT"));
                }
            }
            if(Stage==EStep::Second||Stage==EStep::Third)
            {
                if(Age<.21)return;
                if(!Photo){Capture(Stage==EStep::Second?TEXT("Postmortem"):TEXT("LegAfter"));Photo=true;return;}
                if(Age<.85||FScreenshotRequest::IsScreenshotRequested())return;
                if(Stage==EStep::Second)Approach(PC,5,EStep::Leg,Now);
                else
                {
                    Approach(PC,7,EStep::Chest,Now);
                    if(!Headless)PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftAlt,IE_Pressed,1.f));
                }
                return;
            }

            if(Age<.33)return;
            const uint8 Part=Stage==EStep::Head?1:Stage==EStep::Chest?(Shots==8?2:0):4;
            FVector Dir;
            if(!Aim(Part,Dir))
            {
                if(Age>3.8)return Fail(TEXT("POSE_RAY"));
                return;
            }
            PC->SetControlRotation(Dir.Rotation());
            if(Stage!=EStep::Body)
            {
                if(Age<.55)return;
                if(!Photo)
                {
                    Capture(Part==1?TEXT("HeadBefore"):Part==4?TEXT("LegBefore"):TEXT("BlastBefore"));
                    Photo=true;
                    return;
                }
                if(Age<.83||FScreenshotRequest::IsScreenshotRequested())return;
            }
            if(Now-LastShot<.31)return;
            if(Stage==EStep::Chest&&Shots==9)
            {
                if(!BlastLane(PC))return Fail(TEXT("NO_FREE_LAUNCH_LANE"));
                Walker->ServerBlast(FVector_NetQuantizeNormal((Guard->AimPoint()-Walker->GetPawnViewLocation()).GetSafeNormal()));
                Advance(EStep::Blast,Now);
                return;
            }
            const int32 HP=Guard->Health;
            LastShot=Now;
            Walker->ServerMine(FVector_NetQuantizeNormal(Dir));
            ++Shots;
            if(PC->Magazine!=Ammo-Shots||Guard->Trauma.Part!=Part||Guard->Trauma.bBlast)
                return Fail(TEXT("TRIGGER_OR_HIT_ZONE"));
            if(Stage==EStep::Head)
            {
                if(Guard->Health||Guard->Trauma.SeverMask!=2)return Fail(TEXT("HEAD"));
                if(auto* Body=Guard->FindComponentByClass<USkeletalMeshComponent>())
                {
                    const bool Full=VoyagerTraumaFX::Level()>=2;
                    if(Body->IsBoneHiddenByName(TEXT("head"))!=Full)return Fail(TEXT("HEAD_VISIBILITY"));
                    for(const USceneComponent* Child:Body->GetAttachChildren())
                        if(Child&&Child->GetAttachSocketName()==TEXT("head")&&Child->IsVisible()==Full)
                            return Fail(TEXT("HELMET_VISIBILITY"));
                }
                ConfirmKill(State,PS);
                if(Stage==EStep::Done)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT PASS head fatal=1"));
                Advance(EStep::Body,Now);
                return;
            }
            if(Stage==EStep::Body)
            {
                if(Guard->Health||Guard->Trauma.SeverMask!=18||State->BastionMask!=Mask||PS->Minerals!=Balance+12)
                    return Fail(TEXT("POSTMORTEM"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT PASS postmortem rewards=1"));
                Advance(EStep::Second,Now);
                return;
            }
            if(Stage==EStep::Leg)
            {
                if(HP-Guard->Health!=FMath::Min(27,HP))return Fail(TEXT("LEG_DAMAGE"));
                if(Guard->Health>0)
                {
                    if(Guard->Trauma.SeverMask||Guard->Trauma.bFatal)return Fail(TEXT("EARLY_SEVER"));
                    if(Guard->Trauma.GaitScale(Guard.Get())>=1.f)return Fail(TEXT("GAIT"));
                    return;
                }
                if(Shots!=7||Guard->Trauma.SeverMask!=16)return Fail(TEXT("LEG_SEVER"));
                ConfirmKill(State,PS);
                if(Stage==EStep::Done)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT PASS leg damage=27 shots=5"));
                Advance(EStep::Third,Now);
                return;
            }
            if(Part==2)
            {
                if(HP-Guard->Health!=24||!Guard->Trauma.Suppressed(Guard.Get()))return Fail(TEXT("ARM"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT PASS arm damage=24 interrupt=1"));
                return;
            }
            if(!Headless)
            {
                const float Fov=Walker->Camera->FieldOfView;
                PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftAlt,IE_Released,0.f));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT FOCUS fov=%.1f"),Fov);
                if(Fov>52.f)return Fail(TEXT("FOCUS"));
            }
            if(HP-Guard->Health!=34||Guard->Trauma.SeverMask)return Fail(TEXT("TORSO"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA AUDIT PASS torso damage=34"));
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerTraumaAudit"));
        if(!Enabled||!World||!World->IsGameWorld()||World->GetNetMode()!=NM_Standalone||World->GetTimeSeconds()<5.)return;
        static FRun Run;
        if(Run.Stage==EStep::Done)return;
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
        auto* State=World->GetGameState<AVoyagerState>();
        auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(!PC||!GM||!State||!PS||!PC->GetPawn())return;
        static const bool Stress=FParse::Param(FCommandLine::Get(),TEXT("TraumaStress"));
        if(Stress)
        {
            static FStress Bench;
            Bench.Run(PC);
        }
        else Run.Update(PC,GM,State,PS);
    }

    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
