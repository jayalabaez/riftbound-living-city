// One remote shooter, ordinary sidearm RPCs. No test damage or hit
// information crosses the network. Both peers check the final presentation.
#include "VoyagerBastion.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerDroppedWeapon.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "livingcity/world/Injury.h"

namespace VoyagerTraumaNetAudit
{
    enum class EStage : uint8 { Wait,Park,Exit,Place,Arm,Aim,Replicate,Collect,Confirm,Done };

    struct FRun
    {
        EStage Stage=EStage::Wait;
        double Since=0.,LastAttempt=0.,FirstClaim=0.;
        int32 Rounds=0,Cells=0,Fired=0;
        const bool Bleeding=FParse::Param(FCommandLine::Get(),TEXT("TraumaNetBleed"));
        const bool Injury=FParse::Param(FCommandLine::Get(),TEXT("TraumaNetInjury"));
        bool Fell=false,Crawled=false,LegAid=false,Rose=false,Retreated=false,ArmAid=false;
        int32 LegHP=0,ArmHP=0;
        bool SawDrain=false;
        const bool Shotgun=FParse::Param(FCommandLine::Get(),TEXT("TraumaNetShotgun"));
        const bool Salvage=Shotgun||FParse::Param(FCommandLine::Get(),TEXT("TraumaNetSalvage"));
        const int32 GuardSlot=Shotgun?4:3;
        const int32 Killed=1<<GuardSlot;
        TArray<int32> HostPack,GuestPack;
        bool Sent=false;

        void RecordLoadout(const AVoyagerController* PC,const AVoyagerPlayerState* PS)
        {
            Rounds=PC->Magazine;
            Cells=PS->ItemCount(EVoyagerItem::EnergyCell);
            if(!Shotgun)return;
            GuestPack=PS->Items;
            if(!GuestPack.IsValidIndex(int32(EVoyagerItem::Shotgun))||PS->ItemCount(EVoyagerItem::Shotgun))
                return Fail(TEXT("INITIAL_SHOTGUN"));
            GuestPack[int32(EVoyagerItem::Shotgun)]=1;
            GuestPack[int32(EVoyagerItem::EnergyCell)]+=12-1; // One sidearm shot, one cell pack.
        }
        bool Received(AVoyagerController* PC,AVoyagerPlayerState* PS,AVoyagerCharacter* Pawn,AVoyagerBastion* Guard)const
        {
            if(Shotgun)
                return !Guard->Trauma.DropTime&&Guard->Trauma.bDisarmed&&Fatal(Guard)&&
                    PC->Magazine==Rounds-1&&PS->Items==GuestPack&&PS->Minerals==12&&!PS->WantedStars&&
                    Pawn->EquippedWeapon()==EVoyagerItem::Shotgun&&Pawn->QuickSlot()==VoyagerHotbar::WeaponSlot(EVoyagerItem::Shotgun);
            return !Guard->Trauma.DropTime&&Guard->Trauma.bDisarmed&&Fatal(Guard)&&
                PC->Magazine==Rounds-1&&PS->ItemCount(EVoyagerItem::Carbine)==1&&Pawn->IsCarbineEquipped()&&
                PS->ItemCount(EVoyagerItem::EnergyCell)==Cells+17&&PS->Minerals==12;
        }
        void Advance(EStage Next,double Now){Stage=Next;Since=Now;}
        void Complete()
        {
            Stage=EStage::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Fail(const TCHAR* Why)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER TRAUMA NET FAIL stage=%d reason=%s"),int32(Stage),Why);
            Complete();
        }

        static bool HeadHidden(AVoyagerBastion* Guard)
        {
            auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
            return Mesh&&Mesh->IsBoneHiddenByName(TEXT("head"));
        }
        bool Fatal(AVoyagerBastion* Guard)const
        {
            const auto& T=Guard->Trauma;
            if(Bleeding)return !Guard->Health&&!Guard->IsCharging()&&T.Serial==4&&T.SeverMask==0&&T.Part==0&&
                T.bFatal&&!T.bBlast&&!HeadHidden(Guard)&&T.Incoming.IsNearlyZero()&&SawDrain;
            return !Guard->Health&&!Guard->IsCharging()&&T.Serial==1&&T.SeverMask==2&&T.Part==1&&
                T.bFatal&&!T.bBlast&&HeadHidden(Guard);
        }
        bool Settled(AVoyagerController* Shooter,AVoyagerPlayerState* PS,AVoyagerState* State,AVoyagerBastion* Guard)const
        {
            const int32 Cost=Bleeding?3:1;
            return Fatal(Guard)&&State->BastionMask==Killed&&PS->Minerals==12&&!PS->WantedStars&&
                Shooter->Magazine==Rounds-Cost&&PS->ItemCount(EVoyagerItem::EnergyCell)==Cells-Cost;
        }

        // Observe ordinary replication independently on both peers. The guest
        // can fire again only after the prone patient has stood back up.
        void InjuryState(AVoyagerController* Shooter,AVoyagerPlayerState* PS,AVoyagerState* State,AVoyagerBastion* Guard,double Now)
        {
            const auto& T=Guard->Trauma;
            if(State->BastionMask||PS->Minerals||PS->WantedStars||T.bFatal||T.SeverMask||T.bBlast||
                Guard->Health<=0||T.Serial>2)return Fail(TEXT("INJURY_STATE"));
            // The owner's magazine and the target travel on separate channels.
            if(!T.Serial||(!Guard->HasAuthority()&&T.Serial<Fired))return;
            if(T.Serial==1)
            {
                if(T.Part!=4||T.bDisarmed)return Fail(TEXT("LEG_CLASS"));
                Fell|=T.Prone()&&T.Reaction==lc::injury::fall;
                Crawled|=Fell&&T.Prone()&&T.Reaction==lc::injury::crawl;
                LegAid|=Crawled&&T.Prone()&&T.Treating();
                if(T.Reacting())return;
                if(!LegAid||Guard->Health!=92||Shooter->Magazine!=Rounds-1||
                    PS->ItemCount(EVoyagerItem::EnergyCell)!=Cells-1)return Fail(TEXT("LEG_RECOVERY"));
                LegHP=Guard->Health;
                Rose=true;
                if(!Guard->HasAuthority()&&Fired==1)Advance(EStage::Aim,Now);
                return;
            }
            if(!Rose||T.Part!=2||!T.bDisarmed||T.Prone())return Fail(TEXT("ARM_CLASS"));
            Retreated|=T.Reaction==lc::injury::flee;
            ArmAid|=Retreated&&T.Treating();
            if(T.Reacting())return;
            // A sheltered subject may begin first aid a pulse earlier.
            ArmHP=Guard->Health;
            if(!ArmAid||Guard->IsCharging()||ArmHP<LegHP-27||ArmHP>LegHP-25||
                Shooter->Magazine!=Rounds-2||PS->ItemCount(EVoyagerItem::EnergyCell)!=Cells-2)
                return Fail(TEXT("DISARMED_RESULT"));
            Advance(EStage::Confirm,Now);
        }
        void ConfirmInjury(AVoyagerBastion* Guard,AVoyagerState* State,double Now)
        {
            const bool HostPeer=Guard->HasAuthority();
            if(Guard->Health!=ArmHP||Guard->IsCharging()||!Guard->Trauma.bDisarmed||Guard->Trauma.Reacting()||
               State->BastionMask)return Fail(TEXT("INJURY_RESET"));
            if(Now-Since<(HostPeer?3.8:2.2))return;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET %s INJURY PASS leg_hp=%d arm_hp=%d crawl=1 rise=1 aid=2 disarmed=1 cells=2 reward=0"),
                HostPeer?TEXT("HOST"):TEXT("CLIENT"),LegHP,ArmHP);
            Complete();
        }

        void Host(AVoyagerController* PC,AVoyagerState* State,AVoyagerBastion* Guard,double Now)
        {
            const auto* HostPS=PC->GetPlayerState<AVoyagerPlayerState>();
            const auto* HostShip=Cast<AVoyagerShip>(PC->GetPawn());
            if(!HostPS||!HostShip)return;
            if(HostPS->Minerals||HostPS->WantedStars||HostShip->Shield<100.f||HostShip->Hull<100.f)
                return Fail(TEXT("HOST_AFFECTED"));

            if(Salvage&&HostPS->ItemCount(EVoyagerItem::Carbine))return Fail(TEXT("HOST_GOT_GUEST_DROP"));
            if(Shotgun)
            {
                if(HostPack.IsEmpty())HostPack=HostPS->Items;
                if(HostPS->ItemCount(EVoyagerItem::Shotgun)||HostPack!=HostPS->Items)return Fail(TEXT("HOST_PACK_CHANGED"));
            }
            if(Stage==EStage::Confirm)
            {
                if(Injury)return ConfirmInjury(Guard,State,Now);
                // Leave time for the guest to observe normal property updates
                // and disconnect. Its controller may already have gone away.
                if(State->BastionMask!=Killed||!Fatal(Guard))return Fail(TEXT("HOST_RESET"));
                if(Now-Since<4.)return;
                if(Salvage)
                {
                    if(Guard->Trauma.DropTime)return Fail(TEXT("HOST_DUPLICATE_DROP"));
                    if(Shotgun)
                    {
                        UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET HOST SHOTGUN PASS equipped=1 shotguns=1 cells=12 reward=12 host=0"));
                        return Complete();
                    }
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET HOST SALVAGE PASS rifles=1 cells=18 host=0"));
                    return Complete();
                }
                if(Bleeding){UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET HOST BLEED PASS serial=4 mask=8 hp=0 host=0 guest=12"));}
                else {UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET HOST PASS serial=1 sever=2 hidden=1 mask=8 hp=0 host=0 guest=12"));}
                return Complete();
            }
            auto* World=PC->GetWorld();
            auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
            if(!GM)return;
            for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
            {
                auto* Guest=Cast<AVoyagerController>(It->Get());
                if(!Guest||Guest->IsLocalController())continue;
                auto* PS=Guest->GetPlayerState<AVoyagerPlayerState>();
                APawn* Pawn=Guest->GetPawn();
                if(!Pawn||!PS||Guest->AcknowledgedPawn!=Pawn)return;
                if(PS->WantedStars||PS->Minerals>12)return Fail(TEXT("GUEST_LAW_OR_PRIZE"));
                if(auto* Ship=Cast<AVoyagerShip>(Pawn))
                {
                    if(Stage==EStage::Wait)
                    {
                        if(State->BastionMask||PS->Minerals||Guard->Health!=Guard->MaxHealth||
                            Guard->Trauma.Serial||HeadHidden(Guard))return Fail(TEXT("INITIAL_STATE"));
                        Advance(EStage::Park,Now);
                    }
                    else if(Stage==EStage::Park&&Now-Since>2.)
                    {
                        Ship->ResetFlight(AVoyagerBastion::Center()+FVector(0,0,160),FRotator::ZeroRotator,true);
                        Advance(EStage::Exit,Now);
                    }
                    else if(Stage==EStage::Exit&&Now-Since>1.6&&Now-LastAttempt>.5)
                    {
                        LastAttempt=Now;
                        GM->LeaveShip(Ship);
                        if(Cast<AVoyagerCharacter>(Guest->GetPawn()))Advance(EStage::Place,Now);
                    }
                    return;
                }
                auto* Walker=Cast<AVoyagerCharacter>(Pawn);
                if(!Walker||Walker->Health<=0)return Fail(TEXT("GUEST_PAWN"));
                if(Stage==EStage::Collect)
                {
                    if(Received(Guest,PS,Walker,Guard))
                    {
                        // Keep checking the authoritative inventory while the
                        // duplicate interaction is in flight, before logout.
                        if(!FirstClaim)FirstClaim=Now;
                        if(!Shotgun||Now-FirstClaim>=.3)Advance(EStage::Confirm,Now);
                    }
                    else if(FirstClaim)return Fail(TEXT("HOST_DUPLICATE_LOOT"));
                    else if(Now-Since>8.)return Fail(TEXT("HOST_SALVAGE_MISSING"));
                    return;
                }
                if(Stage==EStage::Place)
                {
                    if(Now-Since<.4)return;
                    // The guard continues its normal patrol until it sees the
                    // guest on the open side of its tower. It stops to aim.
                    const FVector At=Guard->GetActorLocation();
                    const FVector Out=(At-AVoyagerBastion::Site(0)).GetSafeNormal2D();
                    const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At+Out*430.);
                    const FVector Start=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,91.);
                    const FRotator Facing=Voyager::TangentRotation(Up,-Out);
                    Walker->GetCharacterMovement()->StopMovementImmediately();
                    Walker->SetActorLocationAndRotation(Start,Facing,false,nullptr,ETeleportType::TeleportPhysics);
                    Walker->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
                    Guest->ClientSetLocation(Start,Facing);
                    Guest->ClientSetRotation(Facing,true);
                    Walker->ForceNetUpdate();
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET HOST DEPLOY slot=%d"),GuardSlot);
                    RecordLoadout(Guest,PS);
                    if(Stage==EStage::Done)return;
                    Advance(EStage::Replicate,Now);
                }
                else if(Stage==EStage::Replicate&&Guard->Health<Guard->MaxHealth)
                {
                    if(Injury)return InjuryState(Guest,PS,State,Guard,Now);
                    if(Bleeding&&Guard->Health>0)
                    {
                        if(Guard->Trauma.Part||Guard->Trauma.bFatal||PS->Minerals||State->BastionMask)
                            return Fail(TEXT("EARLY_CREDIT"));
                        if(Guard->Health<23&&Guard->Trauma.Serial==3)SawDrain=true;
                        return;
                    }
                    if(!Settled(Guest,PS,State,Guard))
                    {
                        UE_LOG(LogTemp,Error,TEXT("VOYAGER TRAUMA NET authority hp=%d part=%d serial=%d sever=%d hidden=%d mask=%d minerals=%d magazine=%d"),
                            Guard->Health,int32(Guard->Trauma.Part),int32(Guard->Trauma.Serial),int32(Guard->Trauma.SeverMask),
                            int32(HeadHidden(Guard)),State->BastionMask,PS->Minerals,Guest->Magazine);
                        return Fail(TEXT("AUTHORITY_RESULT"));
                    }
                    if(Salvage)
                    {
                        if(!Guard->Trauma.DropTime)return Fail(TEXT("MISSING_FATAL_DROP"));
                        if(World->GetTimeSeconds()-Guard->Trauma.DropTime<1.35f)return;
                        const FVector At=Guard->Trauma.DropAt;
                        const FVector Out=(At-Guard->GetActorLocation()).GetSafeNormal2D();
                        const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At+Out*115.);
                        const FVector Start=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,94.);
                        const auto Facing=Voyager::TangentRotation(Up,-Out);
                        Walker->GetCharacterMovement()->StopMovementImmediately();
                        Walker->SetActorLocationAndRotation(Start,Facing,false,nullptr,ETeleportType::TeleportPhysics);
                        Walker->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
                        Guest->ClientSetLocation(Start,Facing);
                        Walker->ForceNetUpdate();
                        Advance(EStage::Collect,Now);
                        return;
                    }
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET HOST RESOLVED slot=%d ammo=%d reward=12"),GuardSlot,Rounds-Guest->Magazine);
                    Advance(EStage::Confirm,Now);
                }
                return;
            }
        }

        void Client(AVoyagerController* PC,AVoyagerState* State,AVoyagerBastion* Guard,double Now)
        {
            auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
            auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
            if(!Walker||!Walker->IsLocallyControlled()||!PS)return;
            if(PS->WantedStars||PS->Minerals>12||Walker->Health<=0)return Fail(TEXT("CLIENT_STATE"));
            if(Stage==EStage::Wait)
            {
                if(!Walker->GetCharacterMovement()->IsMovingOnGround()||
                    FVector::DistSquared(Guard->GetActorLocation(),Walker->GetActorLocation())>FMath::Square(650.))return;
                auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
                if(!Mesh||Mesh->GetBoneIndex(TEXT("head"))==INDEX_NONE)return;
                if(HeadHidden(Guard)||Guard->Trauma.Serial||State->BastionMask||PS->Minerals)return Fail(TEXT("PRE_HIT_STATE"));
                Walker->DisableInput(PC);
                PC->SetIgnoreLookInput(true);
                PC->SetIgnoreMoveInput(true);
                if(!Walker->bWeaponMode)Walker->ToggleWeapon();
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET CLIENT ON FOOT"));
                Advance(EStage::Arm,Now);
                return;
            }
            if(Stage==EStage::Arm)
            {
                if(!Walker->bWeaponMode||!Walker->GetCharacterMovement()->IsMovingOnGround())return;
                // Patrols now cross the sightline during recovery. Take the
                // precision shot in their planted, telegraphed aiming window.
                if(!Guard->IsCharging()||Now-Since<.1)return;
                RecordLoadout(PC,PS);
                if(Stage==EStage::Done)return;
                const int32 Required=Bleeding?3:Injury?2:1;
                if(Rounds<Required||Cells<Required)return Fail(TEXT("NO_AMMO"));
                Advance(EStage::Aim,Now);
            }
            if(Stage==EStage::Aim)
            {
                if(!Fired&&!Guard->IsCharging()){Advance(EStage::Arm,Now);return;}
                if(Now-Since<(Fired?(Bleeding?.23:.36):.2)||!Walker->GetCharacterMovement()->IsMovingOnGround())return;
                if(Injury&&Fired&&!Guard->IsCharging())return;
                auto* Mesh=Guard->FindComponentByClass<USkeletalMeshComponent>();
                if(!Mesh)return Fail(TEXT("MISSING_MESH"));
                // A client-side trace finds the direction of the live pose.
                // ServerMine receives only that direction. It must independently
                // resolve the same body region from its own pose and occluders.
                const FVector Eye=Walker->GetPawnViewLocation();
                FVector Point=Bleeding?Guard->GetActorLocation()+Guard->GetActorUpVector()*106.:
                    Mesh->GetBoneLocation(TEXT("head"))+Guard->GetActorUpVector()*3.;
                const auto LimbPoint=[&]()
                {
                    return Fired?FMath::Lerp(Mesh->GetBoneLocation(TEXT("upperarm01_L")),Mesh->GetBoneLocation(TEXT("lowerarm01_L")),.55):
                        FMath::Lerp(Mesh->GetBoneLocation(TEXT("lowerleg01_L")),Mesh->GetBoneLocation(TEXT("foot_L")),.4);
                };
                if(Injury)Point=LimbPoint();
                const FVector Dir=(Point-Eye).GetSafeNormal();
                PC->SetControlRotation(Dir.Rotation());
                FCollisionQueryParams Q(SCENE_QUERY_STAT(TraumaNetSight),true,Walker);
                FHitResult Hit;
                if(!VoyagerBodyTrace::Trace(PC->GetWorld(),Hit,Eye,Eye+Dir*120000.,Q)||
                    Hit.GetActor()!=Guard||VoyagerBodyTrace::Part(Hit)!=(Injury?(Fired?2:4):Bleeding?0:1))return;
                if(Injury&&FVector::DistSquared(Point,LimbPoint())>4.)return;
                if(!Injury&&!Bleeding&&FVector::DistSquared(Point,Mesh->GetBoneLocation(TEXT("head"))+Guard->GetActorUpVector()*3.)>4.)return;
                Walker->ServerMine(FVector_NetQuantizeNormal(Dir));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET CLIENT FIRED slot=%d"),GuardSlot);
                ++Fired;
                Advance(Bleeding&&Fired<3?EStage::Aim:EStage::Replicate,Now);
                return;
            }
            if(Stage==EStage::Replicate)
            {
                if(Injury)return InjuryState(PC,PS,State,Guard,Now);
                if(Bleeding&&Guard->Health>0&&Guard->Health<23&&Guard->Trauma.Serial==3)SawDrain=true;
                if(Settled(PC,PS,State,Guard))Advance(Salvage?EStage::Collect:EStage::Confirm,Now);
                else if(Now-Since>5.)
                {
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER TRAUMA NET mismatch hp=%d part=%d serial=%d sever=%d hidden=%d mask=%d minerals=%d magazine=%d"),
                       Guard->Health,int32(Guard->Trauma.Part),int32(Guard->Trauma.Serial),int32(Guard->Trauma.SeverMask),
                       int32(HeadHidden(Guard)),State->BastionMask,PS->Minerals,PC->Magazine);
                    return Fail(TEXT("REPLICATION"));
                }
            }
            if(Stage==EStage::Collect)
            {
                if(Now-Since>8.)return Fail(TEXT("CLIENT_SALVAGE_MISSING"));
                if(!Sent&&Walker->GetCharacterMovement()->IsMovingOnGround()&&!VoyagerDroppedWeapon::Prompt(Walker).IsEmpty())
                {
                    // Two reliable interactions in one frame must consume the drop exactly once.
                    if(Shotgun&&!VoyagerDroppedWeapon::Prompt(Walker).Contains(TEXT("SHOTGUN + 12 CELLS")))
                        return Fail(TEXT("WRONG_SHOTGUN_PROMPT"));
                    Walker->ServerInteract();
                    Walker->ServerInteract();
                    Sent=true;
                }
                if(Sent&&Received(PC,PS,Walker,Guard))Advance(EStage::Confirm,Now);
                return;
            }
            if(Stage==EStage::Confirm&&Now-Since>.75)
            {
                if(Salvage)
                {
                    if(!Received(PC,PS,Walker,Guard)||!VoyagerDroppedWeapon::Prompt(Walker).IsEmpty())
                        return Fail(TEXT("DUPLICATE_LOOT"));
                    if(Shotgun)
                    {
                        UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET CLIENT SHOTGUN PASS equipped=1 shotguns=1 cells=12 reward=12 requests=2"));
                        return Complete();
                    }
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET CLIENT SALVAGE PASS rifles=1 cells=18 requests=2"));
                    return Complete();
                }
                if(Injury)return ConfirmInjury(Guard,State,Now);
                if(!Settled(PC,PS,State,Guard))return Fail(TEXT("CLIENT_RESET"));
                if(Bleeding){UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET CLIENT BLEED PASS serial=4 mask=8 hp=0 guest=12 shots=3"));}
                else {UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAUMA NET CLIENT PASS serial=1 sever=2 hidden=1 mask=8 hp=0 guest=12 shots=1"));}
                Complete();
            }
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerTraumaAudit"))&&
            FParse::Param(FCommandLine::Get(),TEXT("VoyagerTraumaNet"));
        if(!Enabled||!World||!World->IsGameWorld())return;
        const auto Mode=World->GetNetMode();
        if(Mode!=NM_ListenServer&&Mode!=NM_Client)return;
        static FRun Run;
        if(Run.Stage==EStage::Done)return;
        const double Now=FPlatformTime::Seconds();
        if(!Run.Since)Run.Since=Now;
        if(Now-Run.Since>40.)return Run.Fail(TEXT("TIMEOUT"));
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* State=World->GetGameState<AVoyagerState>();
        if(!PC||!PC->IsLocalController()||!State||State->SystemSeed!=Voyager::HomeSystem)return;
        for(TActorIterator<AVoyagerBastion> It(World);It;++It)
        {
            if(It->Slot!=Run.GuardSlot||It->MaxHealth<=0)continue;
            if(Mode==NM_ListenServer)Run.Host(PC,State,*It,Now);
            else Run.Client(PC,State,*It,Now);
            return;
        }
    }

    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
