#include "VoyagerGameMode.h"
#include "VoyagerRush.h"
#include "VoyagerBastion.h"
#include "VoyagerCityfall.h"
#include "VoyagerCityPlan.h"
#include "VoyagerLaw.h"
#include "VoyagerHangar.h"
#include "VoyagerLanding.h"
#include "VoyagerHollowSite.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerWorld.h"
#include "VoyagerSettlement.h"
#include "VoyagerHUD.h"
#include "VoyagerData.h"
#include "VoyagerCosmos.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Misc/CommandLine.h"
#include "Async/Async.h"
#include "Misc/DateTime.h"
#include "VoyagerCityPayload.h"

namespace
{
    bool IsVoyagerTest()
    {
        static const TCHAR* Flags[]={TEXT("VoyagerPresenceAudit"),TEXT("VoyagerArsenalAudit"),TEXT("VoyagerSalvageAudit"),TEXT("VoyagerInjuryAudit"),TEXT("VoyagerBleedAudit"),TEXT("VoyagerTraumaAudit"),TEXT("VoyagerBastionAudit"),TEXT("VoyagerRushAudit"),TEXT("VoyagerHollowAudit"),TEXT("VoyagerWildAudit"),TEXT("VoyagerHangarAudit"),TEXT("VoyagerDogfightAudit"),TEXT("VoyagerDeckAudit"),TEXT("VoyagerLiftAudit"),TEXT("VoyagerUXAudit"),TEXT("VoyagerMetroNetAudit"),TEXT("VoyagerMetroAudit"),TEXT("VoyagerCityfallAudit"),TEXT("VoyagerHomeAudit"),TEXT("VoyagerSafetyAudit"),TEXT("VoyagerBenchmark"),TEXT("VoyagerPoliceAudit"),TEXT("VoyagerHuntAudit"),TEXT("VoyagerCosmosAudit"),TEXT("VoyagerDestructionAudit"),TEXT("VoyagerSurvivalAudit"),
            TEXT("VoyagerCityLifeAudit"),TEXT("VoyagerCrimeAudit"),TEXT("VoyagerBuildingAudit"),TEXT("VoyagerRealismAudit"),TEXT("VoyagerAITest"),TEXT("LivingCityIsolationAudit"),
            TEXT("VoyagerCityNetAudit"),TEXT("VoyagerCityAudit"),TEXT("VoyagerLifeAudit"),TEXT("VoyagerTest"),TEXT("VoyagerNetTest"),TEXT("VoyagerSurfaceAudit"),TEXT("VoyagerGearAudit"),TEXT("VoyagerReplicationAudit"),TEXT("VoyagerExcavationAudit"),TEXT("VoyagerBreakageAudit")};
        for(const TCHAR* Flag:Flags)if(FParse::Param(FCommandLine::Get(),Flag))return true;
        return false;
    }
    int32 ArrivalPlanet(int32 System,int32 SavedPlanet)
    {
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionVisit"))||FParse::Param(FCommandLine::Get(),TEXT("VoyagerFirefight")))return Voyager::BastionPlanet;
        int32 AuditPlanet=0;
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerRushAudit"))&&FParse::Value(FCommandLine::Get(),TEXT("RushPlanet="),AuditPlanet))
            return FMath::Clamp(AuditPlanet,0,4);
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerExcavationAudit"))&&FParse::Value(FCommandLine::Get(),TEXT("VoyagerExcavationPlanet="),AuditPlanet))return FMath::Clamp(AuditPlanet,0,4);
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerHomeBase")))return Voyager::HomePlanet;
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerNatureVisit")))
            for(int32 Planet=0;Planet<5;++Planet)if(Voyager::Biome(System,Planet)==0)return Planet;
        return SavedPlanet;
    }
    FString SaveSlot()
    {
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerFirefight")))return TEXT("Voyager-Firefight");
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerMetroNetAudit")))return TEXT("Voyager-Automation-MetroNetwork");
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerMetroAudit")))return TEXT("Voyager-Automation-Metro");
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerHomeAudit")))return TEXT("Voyager-Automation-Home");
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerSafetyAudit")))return TEXT("Voyager-Automation-Safety");
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerBenchmark")))return TEXT("Voyager-Automation-Benchmark");
        static const TCHAR* NewAudits[]={TEXT("Presence"),TEXT("Arsenal"),TEXT("Salvage"),TEXT("Injury"),TEXT("Bleed"),TEXT("Trauma"),TEXT("Bastion"),TEXT("Rush"),TEXT("Hollow"),TEXT("Wild"),TEXT("Hangar"),TEXT("Dogfight"),TEXT("Deck"),TEXT("Lift"),TEXT("UX"),TEXT("Police"),TEXT("Hunt"),TEXT("Cosmos"),TEXT("Destruction"),TEXT("Survival"),TEXT("CityLife"),TEXT("Surface"),TEXT("Gear"),TEXT("Replication"),TEXT("Excavation"),TEXT("Breakage"),TEXT("Cityfall")};
        for(const TCHAR* Audit:NewAudits)if(FParse::Param(FCommandLine::Get(),*FString::Printf(TEXT("Voyager%sAudit"),Audit)))return FString::Printf(TEXT("Voyager-Automation-%s"),Audit);
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerNetTest")))return TEXT("Voyager-Automation-Network");
        // D-051: a siege run keeps its own slot; the expedition's is never touched by it.
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCityfall")))return TEXT("Voyager-Cityfall");
        return IsVoyagerTest()?TEXT("Voyager-Automation"):TEXT("Voyager-Expedition");
    }
    TArray<int32> SafeInventory(const TArray<int32>& Input,bool bLegacy=false)
    {
        if(bLegacy||Input.IsEmpty())return VoyagerItems::StartingInventory();
        TArray<int32> Items;Items.Init(0,int32(EVoyagerItem::Count));
        for(int32 I=0;I<Items.Num()&&I<Input.Num();++I)Items[I]=FMath::Clamp(Input[I],0,999);
        // Older inventories end at EnergyCell or Carbine. New ownership flags default to zero.
        for(int32 I=VoyagerItems::SupplyCount;I<Items.Num();++I)Items[I]=FMath::Min(1,Items[I]);
        return Items;
    }
    bool ValidSavedCustody(const UVoyagerSave*)
    {return false;} // Version 0.9.1 discards legacy sentences on load.
    bool InCustody(AController* C)
    {if(C)if(auto Law=AVoyagerLaw::Find(C->GetWorld()))return Law->IsJailed(C);return false;}
    void Tell(AController* C,const FString& Message){if(auto PC=Cast<AVoyagerController>(C))PC->Notify(Message);}
    FVector NorthSite(int32 System,int32 Planet,double X,double Y,double Height)
    {return Voyager::SurfacePoint(System,Planet,FVector(X,Y,Voyager::PlanetRadius(System,Planet)).GetSafeNormal(),Height);}
}
AVoyagerState::AVoyagerState(){bReplicates=true;SetNetUpdateFrequency(10);}
void AVoyagerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerState,SystemSeed);DOREPLIFETIME(AVoyagerState,PlanetIndex);DOREPLIFETIME(AVoyagerState,Mode);DOREPLIFETIME(AVoyagerState,Revision);DOREPLIFETIME(AVoyagerState,BastionMask);
    DOREPLIFETIME(AVoyagerState,bWormholeTransit);
    DOREPLIFETIME(AVoyagerState,bReturnTransit);
    DOREPLIFETIME(AVoyagerState,bTransitioning);DOREPLIFETIME(AVoyagerState,TransitionTime);DOREPLIFETIME(AVoyagerState,TransitionLabel);
}
void AVoyagerPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    DOREPLIFETIME(AVoyagerPlayerState,Items);
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerPlayerState,Minerals);DOREPLIFETIME(AVoyagerPlayerState,Discoveries);DOREPLIFETIME(AVoyagerPlayerState,PirateKills);DOREPLIFETIME(AVoyagerPlayerState,Upgrades);DOREPLIFETIME(AVoyagerPlayerState,WantedStars);DOREPLIFETIME(AVoyagerPlayerState,bLawSearching);DOREPLIFETIME(AVoyagerPlayerState,WantedSearchSeconds);
}
void AVoyagerPlayerState::AddMinerals(int32 Amount)
{
    if(!HasAuthority()||Amount<=0)return;Minerals=FMath::Min(Minerals+Amount,100000000);ForceNetUpdate();
    if(auto PC=Cast<AVoyagerController>(GetOwner()))PC->Notify(FString::Printf(TEXT("+%d EXOTIC MINERALS  /  %d in cargo"),Amount,Minerals));
    if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->SaveExpedition();
}
bool AVoyagerPlayerState::DiscoverPlanet(int32 System,int32 Planet)
{
    return RecordDiscovery(int64(System)*Voyager::PlanetCount+Planet);
}
bool AVoyagerPlayerState::RecordDiscovery(int64 Key)
{
    if(!HasAuthority()||Visited.Contains(Key))return false;
    Visited.Add(Key);
    Discoveries=Visited.Num();
    AddMinerals(30);
    return true;
}

AVoyagerGameMode::AVoyagerGameMode()
{
    PrimaryActorTick.bCanEverTick=true;DefaultPawnClass=AVoyagerCharacter::StaticClass();PlayerControllerClass=AVoyagerController::StaticClass();
    PlayerStateClass=AVoyagerPlayerState::StaticClass();GameStateClass=AVoyagerState::StaticClass();HUDClass=AVoyagerHUD::StaticClass();
}
void UVoyagerSave::Serialize(FArchive& Ar)
{
    Super::Serialize(Ar);
    if (!Ar.IsLoading()) return;
    if (Ar.IsError()) { bInvalidCityPayload=true; return; }
    if (DeferredCityCount == 0) return;
    // LoadGameFromMemory returns the object even if the reader reports an error.
    // Publish only a complete payload and block writes on an invalid load.
    if (WrittenSchema != 10 || !CityArchives.IsEmpty() ||
        !VoyagerCityPayload::Read(Ar, DeferredCityCount, CityArchives))
    {
        bInvalidCityPayload=true;
        Ar.SetError();
    }
    DeferredCityCount=0;
}

void UVoyagerSave::ResetAsterion()
{
    CityArchives.RemoveAll([](const auto& A){return A.System==Voyager::HomeSystem&&A.Planet<Voyager::PlanetCount;});
    BuildingDamage.RemoveAll([](const auto& A){return A.System==Voyager::HomeSystem&&A.Planet==Voyager::HomePlanet;});
    Broken.RemoveAll([](const auto& A){return A.System==Voyager::HomeSystem&&A.Planet==Voyager::HomePlanet;});
    // A surface reset preserves orbital tenants and their accounts until
    // the normal district transfer brings them back to the capital.
    for(int32& Key:CityResidentLocations)
        if(SystemSeed!=Voyager::HomeSystem||Key!=Voyager::SystemCityCount)Key=0;
    SystemSeed=Voyager::HomeSystem;PlanetIndex=Voyager::HomePlanet;
    ++AsterionResetSerial;
}
void AVoyagerGameMode::InitGame(const FString& MapName,const FString& Options,FString& ErrorMessage)
{
    Super::InitGame(MapName,Options,ErrorMessage);
    // The direct visit starts aboard a ship. Do not spawn a temporary
    // falling surface pawn while the world and the pilot's ship initialize.
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowVisit"))||
       FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionVisit"))||
       FParse::Param(FCommandLine::Get(),TEXT("VoyagerRushVisit")))bStartPlayersAsSpectators=true;
    const bool ReplayBastion=FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionAudit"))&&
        FParse::Param(FCommandLine::Get(),TEXT("BastionReload"))&&SaveSlot()==TEXT("Voyager-Automation-Bastion");
    const bool ReplaySalvage=FParse::Param(FCommandLine::Get(),TEXT("VoyagerSalvageAudit"))&&
        FParse::Param(FCommandLine::Get(),TEXT("SalvageReload"))&&SaveSlot()==TEXT("Voyager-Automation-Salvage");
    if((!IsVoyagerTest()||ReplayBastion||ReplaySalvage)&&!FParse::Param(FCommandLine::Get(),TEXT("VoyagerFresh"))&&
       !FParse::Param(FCommandLine::Get(),TEXT("VoyagerFirefight")))LoadedSave=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(SaveSlot(),0));
    if(LoadedSave && (LoadedSave->bInvalidCityPayload || LoadedSave->WrittenSchema>UVoyagerSave::CurrentSchema))
    {
        bSaveReadOnly=true;
        UE_LOG(LogTemp,Error,TEXT("VOYAGER SAVE invalid or unsupported city payload. Writes disabled to preserve the expedition."));
        return;
    }
    if(LoadedSave&&!IsVoyagerTest()&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerResetAsterion")))
    {
        TArray<uint8> Original;
        const FString Backup=TEXT("Voyager-PreAsterionReset-")+FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S"));
        if(UGameplayStatics::LoadDataFromSlot(Original,SaveSlot(),0)&&UGameplayStatics::SaveDataToSlot(Original,Backup,0))
        {
            LoadedSave->ResetAsterion();
            // Persist the requested reset through the normal ordered save pipeline once
            // the host and city service have initialized; no manual F5 is required.
            bSaveRequested=true;NextAutosaveTime=FPlatformTime::Seconds()+15;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER ASTERION RESET serial=%d backup=%s cargo_and_other_worlds_preserved=1"),LoadedSave->AsterionResetSerial,*Backup);
        }
        else UE_LOG(LogTemp,Error,TEXT("VOYAGER ASTERION RESET refused: could not preserve the original save."));
    }
}
void AVoyagerGameMode::BeginPlay()
{
    Super::BeginPlay();auto State=GetGameState<AVoyagerState>();
    GetWorld()->GetWorldSettings()->bEnableWorldBoundsChecks=false;
    if(State&&IsVoyagerTest()){
        int32 AuditSeed=1;if(FParse::Value(FCommandLine::Get(),TEXT("VoyagerAuditSeed="),AuditSeed))State->SystemSeed=FMath::Max(1,AuditSeed);
    }
    if(LoadedSave&&State){State->SystemSeed=FMath::Max(1,LoadedSave->SystemSeed);State->PlanetIndex=FMath::Clamp(LoadedSave->PlanetIndex,0,4);CapturedBuildingDamage=LoadedSave->BuildingDamage;CapturedBroken=LoadedSave->Broken;}
    if(State&&((!LoadedSave&&!IsVoyagerTest())||FParse::Param(FCommandLine::Get(),TEXT("VoyagerHomeBase")))){State->SystemSeed=Voyager::HomeSystem;State->PlanetIndex=Voyager::HomePlanet;State->Mode=0;}
    if(LoadedSave)EosLosses=LoadedSave->EosLosses;
    if(State&&LoadedSave)State->BastionMask=LoadedSave->BastionMask&AVoyagerBastion::All;
    if(State&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionVisit")))
    {State->SystemSeed=Voyager::HomeSystem;State->PlanetIndex=Voyager::BastionPlanet;State->Mode=0;}
    if(State&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowVisit")))
    {State->SystemSeed=Voyager::HomeSystem;State->PlanetIndex=Voyager::HomePlanet;State->Mode=1;}
    if(State)State->PlanetIndex=ValidSavedCustody(LoadedSave)?LoadedSave->JailPlanet:ArrivalPlanet(State->SystemSeed,State->PlanetIndex);
    // Excavation records restore before the world builds, so the first patches already know them.
    if(auto* Excavation=UVoyagerExcavationSubsystem::Find(GetWorld())){Excavation->RestoreFrom(LoadedSave,State?State->SystemSeed:1);Excavation->CaptureSaveInput(CapturedExcavation);}
    HostModel=LoadedSave&&LoadedSave->ActiveShipModel<AVoyagerShip::ModelCount?LoadedSave->ActiveShipModel:0;
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionAudit"))&&FParse::Param(FCommandLine::Get(),TEXT("BastionSortie")))HostModel=3;
    WorldBuilder=GetWorld()->SpawnActor<AVoyagerWorld>(FVector::ZeroVector,FRotator::ZeroRotator);
    GetWorld()->SpawnActor<AVoyagerLaw>();
    if(auto Destruction=GetWorld()->SpawnActor<AVoyagerDestruction>())Destruction->RestoreFrom(LoadedSave);
    if(auto Breakage=GetWorld()->SpawnActor<AVoyagerBreakage>())Breakage->RestoreFrom(LoadedSave);
    if(auto CityLife=GetWorld()->SpawnActor<AVoyagerCityLife>())CityLife->RestoreFrom(LoadedSave);
    SyncHangar();
    if(VoyagerSiege::IsRequested())GetWorld()->SpawnActor<AVoyagerCityfall>();
    UE_LOG(LogTemp,Display,TEXT("VOYAGER READY system=%d planet=%d mode=%d"),State->SystemSeed,State->PlanetIndex,State->Mode);
}
void AVoyagerGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
    // Capture the newest authority state before service actors retire. CityLife also
    // supplies its final source during its own EndPlay; cached additions survive that gap.
    SaveExpedition(true);
    bEndingPlay=true;
    // Jobs own only copied state/bytes. Join the single writer before another world
    // can create a newer save pipeline for the same slot.
    PumpSave(true);
    Super::EndPlay(Reason);
}
void AVoyagerGameMode::PreLogin(const FString& Options,const FString& Address,const FUniqueNetIdRepl& UniqueId,FString& ErrorMessage)
{
    Super::PreLogin(Options,Address,UniqueId,ErrorMessage);if(ErrorMessage.IsEmpty()&&GetNumPlayers()>=4)ErrorMessage=TEXT("This expedition already has four explorers.");
}
AActor* AVoyagerGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
    int32 System=LoadedSave?FMath::Max(1,LoadedSave->SystemSeed):1;
    if(IsVoyagerTest()){int32 AuditSeed=1;if(FParse::Value(FCommandLine::Get(),TEXT("VoyagerAuditSeed="),AuditSeed))System=FMath::Max(1,AuditSeed);}
    if((!LoadedSave&&!IsVoyagerTest())||FParse::Param(FCommandLine::Get(),TEXT("VoyagerHomeBase")))System=Voyager::HomeSystem;
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionVisit")))System=Voyager::HomeSystem;
    const int32 Planet=ValidSavedCustody(LoadedSave)?LoadedSave->JailPlanet:ArrivalPlanet(System,LoadedSave?FMath::Clamp(LoadedSave->PlanetIndex,0,4):0);
    if(Starts.IsEmpty())for(int32 I=0;I<4;++I)
    {
        FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Starts.Add(GetWorld()->SpawnActor<APlayerStart>(NorthSite(System,Planet,-420,-450+I*260,115),FRotator(0,30,0),Params));
    }
    return Starts[StartIndex++%Starts.Num()];
}
void AVoyagerGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    const bool bRestoreHost=LoadedSave&&NewPlayer->IsLocalController()&&!bLoadedHost;
    if(auto PS=NewPlayer->GetPlayerState<AVoyagerPlayerState>())
    {
        if(bRestoreHost)
        {
            PS->Minerals=FMath::Clamp(LoadedSave->Minerals,0,100000000);PS->PirateKills=FMath::Max(0,LoadedSave->PirateKills);PS->Upgrades=FMath::Clamp(LoadedSave->Upgrades,0,5);
            PS->RushRecords=LoadedSave->RushRecords;
            PS->Visited=LoadedSave->Visited;PS->Discoveries=PS->Visited.Num();PS->Items=SafeInventory(LoadedSave->Items,LoadedSave->Schema()<4);bLoadedHost=true;
            CapturedJailSeconds=ValidSavedCustody(LoadedSave)?LoadedSave->JailSeconds:0;
            CapturedJailSystem=0;CapturedJailPlanet=0;CapturedJailSite=0;
            PS->ForceNetUpdate();
        }
        else PS->Items=SafeInventory(PS->Items);
    }
    FTimerHandle Handle;TWeakObjectPtr<APlayerController> PlayerRef=NewPlayer;
    GetWorldTimerManager().SetTimer(Handle,FTimerDelegate::CreateWeakLambda(this,[this,PlayerRef]()
    {
        if(!PlayerRef.IsValid())return;auto PC=PlayerRef.Get();auto Ship=ShipFor(PC);auto State=GetGameState<AVoyagerState>();
        if(!IsValid(Ship))return;
        if(State&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerFirefight"))&&Voyager::IsHostilePlanet(State->SystemSeed,State->PlanetIndex))
        {
            if(auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn()))
            {
                // Both practice starts use the same protected landing area.
                const bool Raid=FParse::Param(FCommandLine::Get(),TEXT("VoyagerEosRaid"));
                const FVector Forward=Raid?FVector(17400,-8100,0).GetSafeNormal2D():
                    (AVoyagerBastion::Site(0)-AVoyagerBastion::Center()).GetSafeNormal2D();
                const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,State->PlanetIndex,AVoyagerBastion::Center()+Forward*8000.);
                const FRotator Facing=Voyager::TangentRotation(Up,Forward);
                Walker->SetActorLocationAndRotation(Voyager::SurfacePoint(State->SystemSeed,State->PlanetIndex,Up,102.),Facing,false,nullptr,ETeleportType::TeleportPhysics);
                PC->SetControlRotation(Facing);
                PC->ClientSetRotation(Facing,true);
                if(!Walker->bWeaponMode)Walker->ToggleWeapon();
                Tell(PC,Raid?TEXT("EOS RAID  /  Advance to the fighter. Stop the pilot or dodge his attack. Find the Cinder Vault lift."):
                    TEXT("FIREFIGHT  /  Advance toward the tower. Hold Alt to aim. LMB fire, RMB blast, R reload."));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER FIREFIGHT READY armed=%d mask=%d slot=%s"),int32(Walker->bWeaponMode),int32(State->BastionMask),*SaveSlot());
                return;
            }
        }
        if(State&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionVisit"))&&Voyager::IsHostilePlanet(State->SystemSeed,State->PlanetIndex))
        {
            if(APawn* Old=PC->GetPawn())if(Old!=Ship){PC->UnPossess();Old->Destroy();}
            const FVector Start=AVoyagerBastion::Center()+FVector(-65000.,(Ships.Num()-1)*3900.,96000.);
            int32 Target=0;
            while(Target<2&&(State->BastionMask&(1<<Target)))++Target;
            const FVector Aim=AVoyagerBastion::Site(Target)+FVector(0,0,2700);
            Ship->ResetFlight(Start,FRotationMatrix::MakeFromXZ(Aim-Start,FVector::UpVector).Rotator(),false);
            PC->Possess(Ship);
            Tell(PC,State->BastionMask==AVoyagerBastion::All?TEXT("North batteries down. Eos remains hostile. Check the map for Cinder Vault."):
                TEXT("EMBER BASTION  /  W to approach. Strafe when the towers lock. LMB lasers, RMB blaster."));
            return;
        }
        // Direct quick start is opt-in like Vesper Hollow. The pilot enters
        // a hover with a full approach window and keeps their normal cargo.
        if(State&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerRushVisit")))
        {
            if(APawn* Old=PC->GetPawn())if(Old!=Ship){PC->UnPossess();Old->Destroy();}
            const int32 System=State->SystemSeed,Planet=State->PlanetIndex;
            const FVector Up=FVector(-65000.,-13000.+(Ships.Num()-1)*4500.,Voyager::PlanetRadius(System,Planet)).GetSafeNormal();
            const double Height=Voyager::IsHostilePlanet(System,Planet)?AVoyagerBastion::RushClearanceCm():10000.;
            Ship->ResetFlight(Voyager::SurfacePoint(System,Planet,Up,Height),Voyager::TangentRotation(Up),false);
            PC->Possess(Ship);
            if(auto* Pilot=Cast<AVoyagerController>(PC))
            {
                Pilot->Rush->Toggle();
                const auto& Course=Pilot->Rush->View;
                if(Course.Active())Ship->SetActorRotation(FRotationMatrix::MakeFromXZ(Course.Gates[0]-Ship->GetActorLocation(),Course.Up).Rotator());
            }
            return;
        }
        if(State&&State->SystemSeed==Voyager::HomeSystem&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowVisit")))
        {
            if(APawn* Old=PC->GetPawn())if(Old!=Ship){PC->UnPossess();Old->Destroy();}
            const double Lanes[]={0.,2400.,-2400.,0.};
            const int32 Slot=FMath::Clamp(Ships.Num()-1,0,3);
            Ship->ResetFlight(VoyagerHollow::Approach+FVector(0.,Lanes[Slot],Slot==3?3100.:0.),FRotator::ZeroRotator,false);
            PC->Possess(Ship);
            return;
        }
        if(State&&State->Mode==1)
        {
            if(APawn* Old=PC->GetPawn())if(Old!=Ship){PC->UnPossess();Old->Destroy();}
            PC->Possess(Ship);const FVector Position=NorthSite(State->SystemSeed,State->PlanetIndex,0,Ships.Num()*1850,Voyager::AtmosphereHeight*1.5);
            Ship->ResetFlight(Position,FRotator::ZeroRotator,false);
        }
        else if(State&&PC->GetPawn())
        {
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCityVisit"))||Voyager::IsCityPlanet(State->SystemSeed,State->PlanetIndex))
            {
                FVoyagerBuildingInfo Arrival;
                if(AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,State->PlanetIndex,0,8,Arrival))
                {
                    const FVector PlazaUp=AVoyagerSettlement::SiteDirection(State->SystemSeed,State->PlanetIndex);
                    FRotator Facing=Voyager::TangentRotation(Arrival.Up,Arrival.Right);
                    FVector At=Arrival.DoorOutside-Arrival.Right*750+Arrival.Up*115;
                    // A street-level arrival beside the public square. Keep the ship
                    // on the pad and leave the centre of the avenue free.
                    if(!IsVoyagerTest()||FParse::Param(FCommandLine::Get(),TEXT("VoyagerHomeAudit"))||FParse::Param(FCommandLine::Get(),TEXT("VoyagerPresenceAudit")))
                    {
                        const FQuat Basis=Voyager::TangentRotation(PlazaUp).Quaternion();
                        const auto Market=VoyagerCityPlan::StallPoint(1,-1120.,735.);
                        const FVector Up=(PlazaUp+Basis.RotateVector(FVector(Market,0))/Voyager::PlanetRadius(State->SystemSeed,State->PlanetIndex)).GetSafeNormal();
                        At=Voyager::SurfacePoint(State->SystemSeed,State->PlanetIndex,Up,130.);
                        Facing=Voyager::TangentRotation(Up,Basis.RotateVector(FVector(1,.43,0)));
                    }
                    PC->GetPawn()->SetActorLocationAndRotation(At,Facing);
                    PC->SetControlRotation(Facing);PC->ClientSetRotation(Facing,true);
                    const FQuat PadFrame=Voyager::TangentRotation(PlazaUp).Quaternion();
                    const int32 Slot=Ships.Num()-1;
                    const double PadY=Slot==1?-1850.:Slot==2?1850.:0.;
                    const double PadX=Slot==3?-2690.:0.;
                    const FVector PadUp=(PlazaUp+(PadFrame.GetRightVector()*PadY+PadFrame.GetForwardVector()*PadX)/Voyager::PlanetRadius(State->SystemSeed,State->PlanetIndex)).GetSafeNormal();
                    Ship->ResetFlight(Voyager::SurfacePoint(State->SystemSeed,State->PlanetIndex,PadUp,160),Voyager::TangentRotation(PadUp),true);
                    Tell(PC,TEXT("Welcome to the city. Walk through a signed entrance. Look at a resident and press E to talk. Your ship is on the plaza."));
                    return;
                }
            }
            const FVector NearShip=Ship->GetActorLocation()+FVector(-972+Ship->HullShift()*2,-340,0);
            const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,State->PlanetIndex,NearShip);
            const FRotator Facing=Voyager::TangentRotation(Up,FRotator(0,30,0).Vector());
            PC->GetPawn()->SetActorLocationAndRotation(Voyager::SurfacePoint(State->SystemSeed,State->PlanetIndex,Up,115),Facing);
            PC->SetControlRotation(Facing);
        }
        Tell(PC,TEXT("Welcome, Voyager. F scans this planet. E boards your ship. Your expedition autosaves."));
    }),.6f,false);

}
AVoyagerShip* AVoyagerGameMode::ShipFor(AController* Pilot)
{
    if(!Pilot)return nullptr;if(auto Found=Ships.Find(Pilot))if(IsValid(*Found))return *Found;
    FActorSpawnParameters Params;Params.Owner=Pilot;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto State=GetGameState<AVoyagerState>();const int32 System=State?State->SystemSeed:1;const int32 Planet=State?State->PlanetIndex:0;
    const FTransform Spawn(FQuat::Identity,NorthSite(System,Planet,400,Ships.Num()*1950,160));
    Params.bDeferConstruction=true;
    auto* Ship=GetWorld()->SpawnActor<AVoyagerShip>(AVoyagerShip::StaticClass(),Spawn,Params);
    if(Ship)
    {
        Ship->Model=Pilot->IsLocalController()?HostModel:0;
        Ship->FinishSpawning(Spawn);
        Ships.Add(Pilot,Ship);Ship->SetParked(true);
    }
    return Ship;
}
void AVoyagerGameMode::Logout(AController* Exiting)
{
    SaveExpedition(true);if(auto Found=Ships.Find(Exiting))if(IsValid(*Found))(*Found)->Destroy();Ships.Remove(Exiting);Super::Logout(Exiting);
}
void AVoyagerGameMode::BoardShip(AVoyagerCharacter* Explorer,bool Cabin)
{
    if(!IsValid(Explorer)||!Explorer->GetController())return;auto State=GetGameState<AVoyagerState>();if(!State||State->bTransitioning)return;
    auto Pilot=Explorer->GetController();if(InCustody(Pilot)||(bPendingCustodyRestore&&CustodyRestoreController.Get()==Pilot)){Tell(Pilot,TEXT("Ship access is locked until Civic Security releases you."));return;}auto Ship=ShipFor(Pilot);if(!Ship)return;
    if(Hangar&&AVoyagerHangar::Inside(Explorer->GetActorLocation()))
    {
        auto* Chosen=AVoyagerHangar::Closest(Explorer);
        if(!Chosen){Tell(Pilot,TEXT("Walk to the rear hatch of the ship you want."));return;}
        if(Ship!=Chosen)
        {
            if(Ship->GetController()||!Ship->bLanded)return;
            if(AVoyagerHangar::Berth(Ship)==INDEX_NONE&&!Hangar->Dock(Ship))
            {Tell(Pilot,TEXT("Clear your assigned berth before changing ships."));return;}
            Ship->SetOwner(nullptr);
            Ship=Chosen;
            Ship->SetOwner(Pilot);
            Ships.Add(Pilot,Ship);
            if(Pilot->IsLocalController())HostModel=Ship->Model;
        }
    }
    if(!Ship->bLanded||Ship->GetController()||Ship->BoardingDistance(Explorer->GetActorLocation())>Ship->Reach())
    {
        const bool Port=VoyagerHollow::Near(State->SystemSeed,Explorer->GetActorLocation());
        Tell(Pilot,Port?TEXT("Follow the ship bearing back to the west pad."):TEXT("Press L to recall your ship to a nearby clearing."));
        return;
    }
    Pilot->Possess(Ship);Explorer->Destroy();
    if(Cabin)Ship->ClientEnterDeck();
    // The helm and hatch display contextual controls as the pilot moves.
    Tell(Pilot,FString());
    UE_LOG(LogTemp,Display,TEXT("VOYAGER BOARDED ship=%s"),*Ship->GetName());
}
void AVoyagerGameMode::LeaveShip(AVoyagerShip* Ship)
{
    if(!Ship||!Ship->GetController())return;auto State=GetGameState<AVoyagerState>();if(!State||State->bTransitioning)return;
    if(!Ship->bLanded)return;auto Pilot=Ship->GetController();if(InCustody(Pilot))return;FVector Position;
    if(Hangar&&AVoyagerHangar::Berth(Ship)!=INDEX_NONE)
    {
        Position=AVoyagerHangar::Bay(Ship->Model)+Hangar->GetActorForwardVector()*(Ship->HullShift()*2-1050)-Hangar->GetActorUpVector()*48;
    }
    else if(!VoyagerLanding::FindExit(Ship,Ship->GetActorLocation(),Ship->GetActorRotation(),Position))
    {Tell(Pilot,TEXT("Exit blocked. Move the ship to a clear landing area."));return;}
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,Position);
    const bool InHollow=VoyagerHollow::Near(State->SystemSeed,Position);
    const FVector Up=InHollow?FVector::UpVector:Voyager::SurfaceNormal(State->SystemSeed,Planet,Position);
    FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    auto Explorer=GetWorld()->SpawnActor<AVoyagerCharacter>(Position,Voyager::TangentRotation(Up,Ship->GetActorForwardVector()),Params);
    if(Explorer){Pilot->Possess(Explorer);Ship->SetOwner(Pilot);Tell(Pilot,InHollow?TEXT("Lumen Reach   /   F scan the asteroid   /   E board your ship"):TEXT("F scan the planet  /  hold left click on veined rocks  /  E return to your ship."));UE_LOG(LogTemp,Display,TEXT("VOYAGER DISEMBARKED"));}
    else Tell(Pilot,TEXT("Exit clearance changed. Wait or choose another landing area."));
}
void AVoyagerGameMode::BeginTravel(int32 Mode,int32 System,int32 Planet,const FString& Label,float Duration,bool WarpOnly)
{
    auto State=GetGameState<AVoyagerState>();if(!State||State->bTransitioning)return;
    PendingMode=Mode;PendingSystem=System;PendingPlanet=FMath::Clamp(Planet,0,4);bPendingWarp=WarpOnly;
    State->bTransitioning=true;State->TransitionTime=Duration;State->TransitionLabel=Label;State->ForceNetUpdate();
    ClearPirates();UE_LOG(LogTemp,Display,TEXT("VOYAGER TRAVEL %s -> system=%d planet=%d mode=%d"),*Label,System,Planet,Mode);
}
void AVoyagerGameMode::EnterSpace(AController* Pilot)
{
    // Atmosphere crossings are continuous flight. This legacy entry point never
    // resets the ship, changes possession, rebuilds scenery, or begins travel.
    Tell(Pilot,TEXT("Fly upward to leave the atmosphere. No entry gate or loading screen."));
}
void AVoyagerGameMode::LandOnPlanet(AController* Pilot,int32 Planet)
{
    Tell(Pilot,TEXT("Fly into the atmosphere directly. CTRL descends; E deploys landing gear below 10 m."));
}
void AVoyagerGameMode::WarpToPlanet(AController* Pilot,int32 Planet)
{
    if(InCustody(Pilot))return;
    auto State=GetGameState<AVoyagerState>();auto Ship=Cast<AVoyagerShip>(Pilot?Pilot->GetPawn():nullptr);
    if(!State||State->bTransitioning||!Ship||Planet<0||Planet>=5)return;
    if(Ship->SurfaceAltitude()<Voyager::AtmosphereHeight){Tell(Pilot,TEXT("Climb above 60 km to engage interplanetary cruise. Hold SPACE + SHIFT to ascend."));return;}
    Ship->StartCruise(Planet);
}
bool AVoyagerGameMode::CanJump(AController* Pilot)
{
    auto* State=GetGameState<AVoyagerState>();
    auto* Ship=Cast<AVoyagerShip>(Pilot?Pilot->GetPawn():nullptr);
    if(!State||State->bTransitioning||!Ship||Ship->Hull<=0)return false;
    if(bPendingCustodyRestore){Tell(Pilot,TEXT("Shared hyperspace is unavailable while a crew member is in custody."));return false;}
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
        if(InCustody(It->Get())){Tell(Pilot,TEXT("Shared hyperspace is unavailable while a crew member is in custody."));return false;}
    if(Ship->bLanded||Ship->SurfaceAltitude()<Voyager::AtmosphereHeight)
    {Tell(Pilot,TEXT("Reach space above 60 km before jumping to another star."));return false;}
    return true;
}

void AVoyagerGameMode::NextSystem(AController* Pilot)
{
    if(!CanJump(Pilot))return;
    const int32 Seed=GetGameState<AVoyagerState>()->SystemSeed;
    const int32 Next=Seed==MAX_int32?1:Seed+1;
    BeginTravel(1,Next,0,FString::Printf(TEXT("HYPERSPACE / %s"),*Voyager::SystemName(Next)),3.f);
}

void AVoyagerGameMode::CrossWormhole(AVoyagerShip* Ship,const FVector& Previous)
{
    auto* State=GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||!Ship||!Ship->IsPlayerControlled()||Ship->bLanded)return;
    const int32 System=State->SystemSeed;
    const bool Reverse=VoyagerCosmos::Crosses(System,Previous,Ship->GetActorLocation(),true);
    if(!Reverse&&!VoyagerCosmos::Crosses(System,Previous,Ship->GetActorLocation()))return;
    if(!CanJump(Ship->GetController()))return;
    const int32 Next=Reverse?VoyagerCosmos::Source(System):VoyagerCosmos::Destination(System);
    const int32 Target=Reverse?Voyager::NearestPlanet(Next,VoyagerCosmos::SurveyPoint(Next)):0;
    State->bReturnTransit=Reverse;
    State->bWormholeTransit=true;
    BeginTravel(1,Next,Target,Voyager::SystemName(Next),VoyagerCosmos::TransitSeconds,true);
}

void AVoyagerGameMode::ReturnHome(AController* Pilot)
{
    auto* State=GetGameState<AVoyagerState>();auto* Ship=Cast<AVoyagerShip>(Pilot?Pilot->GetPawn():nullptr);
    if(!State||State->bTransitioning||!Ship){Tell(Pilot,TEXT("Board your ship and reach space to return home."));return;}
    if(Ship->SurfaceAltitude()<Voyager::AtmosphereHeight){Tell(Pilot,TEXT("Climb above 60 km before jumping home."));return;}
    if(State->SystemSeed==Voyager::HomeSystem){WarpToPlanet(Pilot,Voyager::HomePlanet);return;}
    BeginTravel(1,Voyager::HomeSystem,Voyager::HomePlanet,TEXT("HOMEBOUND / ASTERION PRIME"),3.f);
}
void AVoyagerGameMode::FinishTravel()
{
    auto State=GetGameState<AVoyagerState>();if(!State)return;
    State->Mode=PendingMode;State->SystemSeed=PendingSystem;State->PlanetIndex=PendingPlanet;++State->Revision;
    SyncHangar();
    if(WorldBuilder)WorldBuilder->RebuildNow();
    int32 I=0;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        auto Pilot=It->Get();if(!Pilot)continue;auto Ship=ShipFor(Pilot);if(!Ship)continue;
        if(APawn* Old=Pilot->GetPawn())if(Old!=Ship){Pilot->UnPossess();Old->Destroy();}
        Pilot->Possess(Ship);Ship->TargetPlanet=PendingPlanet;
        FVector Position;FRotator Facing;
        if(PendingMode==1)
        {
            Position=NorthSite(PendingSystem,PendingPlanet,0,I*1850,Voyager::AtmosphereHeight*1.5);
            Facing=FRotator::ZeroRotator;
        }
        else {Position=NorthSite(PendingSystem,PendingPlanet,400,I*1850,160);Facing=FRotator::ZeroRotator;}
        if(State->bWormholeTransit)
        {
            // Exit in the same frame used to project the far sky. Give each
            // pilot a parallel path clear of the paired mouth and other ships.
            Facing=VoyagerCosmos::ExitAxis(PendingSystem,State->bReturnTransit).Rotation();
            Position=State->bReturnTransit?VoyagerCosmos::SurveyPoint(PendingSystem):VoyagerCosmos::ArrivalPoint(PendingSystem);
            Position+=FRotationMatrix(Facing).GetUnitAxis(EAxis::Y)*(I*2400.);
        }
        Ship->ResetFlight(Position,Facing,PendingMode==0);
        if(!State->bWormholeTransit){Ship->Hull=100;Ship->Shield=100;}
        if(State->bWormholeTransit)
            Tell(Pilot,State->bReturnTransit?TEXT("Back at the outer mouth    /    J cruise to planet    /    B re-enter"):
                TEXT("Linked orbit    /    Y return    /    B onward    /    CTRL descend"));
        else Tell(Pilot,PendingMode==0?TEXT("Touchdown. Press E to step outside and F to record your discovery."):TEXT("System reached. CTRL + SHIFT descends / TAB target / J cruise / H next star."));
        ++I;
    }
    const bool Wormhole=State->bWormholeTransit;
    State->bWormholeTransit=false;
    State->bReturnTransit=false;
    State->bTransitioning=false;State->TransitionTime=0;State->ForceNetUpdate();
    if(PendingMode==1&&!bPendingWarp)SpawnPirates();PirateTimer=90;
    // Let the new city worker refresh first. Normal shutdown still flushes the save.
    SaveExpedition(!Wormhole);UE_LOG(LogTemp,Display,TEXT("VOYAGER ARRIVED system=%d planet=%d mode=%d"),State->SystemSeed,State->PlanetIndex,State->Mode);
}
void AVoyagerGameMode::Tick(float D)
{
    Super::Tick(D);
    PumpSave(false);
    if(bSaveRequested&&!bEndingPlay&&!SaveEncoding.IsValid()&&!SaveWriting.IsValid()&&FPlatformTime::Seconds()>=NextAutosaveTime)
    {
        if(StartSave(false))bSaveRequested=false;
        else NextAutosaveTime=FPlatformTime::Seconds()+.05;
    }
    auto State=GetGameState<AVoyagerState>();if(!State)return;
    if(State->bTransitioning){State->TransitionTime=FMath::Max(0.f,State->TransitionTime-D);if(State->TransitionTime<=0)FinishTravel();return;}
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        auto PC=It->Get();if(!PC||!PC->IsLocalController()||!PC->GetPawn())continue;
        const FVector Position=PC->GetPawn()->GetActorLocation();State->PlanetIndex=Voyager::NearestPlanet(State->SystemSeed,Position);
        State->Mode=Voyager::SurfaceAltitude(State->SystemSeed,State->PlanetIndex,Position)>=Voyager::AtmosphereHeight?1:0;break;
    }
    StreamBastion(D);
    PirateTimer-=D;if(PirateTimer<=0){SpawnPirates();PirateTimer=20;}
}
void AVoyagerGameMode::ClearPirates(){for(TActorIterator<AVoyagerPirate> It(GetWorld());It;++It)It->Destroy();}
void AVoyagerGameMode::SpawnPirates()
{
    int32 Occupied=0,Remaining=3;
    bool Deployed=false;
    for(TActorIterator<AVoyagerPirate> It(GetWorld());It;++It)
    {
        Deployed|=It->ActorHasTag(TEXT("BastionWing"));
        Occupied|=1<<It->Lane();
        if(--Remaining==0)return;
    }
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        auto Ship=Cast<AVoyagerShip>(It->Get()->GetPawn());if(!Ship||Ship->bCruising)continue;
        if(Ship->SurfaceAltitude()<Voyager::AtmosphereHeight)
        {
            if(Deployed||!AVoyagerBastion::InPatrolZone(Ship))continue;
            // Use a single existing corsair slot, on a tangent to the sphere
            // so an inbound dive cannot put the intercept under the terrain.
            const FVector At=Ship->GetActorLocation();
            const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,At);
            const FQuat Frame=Voyager::TangentRotation(Up,Ship->GetActorForwardVector()).Quaternion();
            const FVector Offset=Frame.RotateVector({27700.,-8100.,5600.});
            if(Voyager::FlightAltitude(Voyager::HomeSystem,Voyager::BastionPlanet,At+Offset)<6000.)continue;
            if(auto* Interceptor=GetWorld()->SpawnActor<AVoyagerPirate>(At+Offset,(-Offset).Rotation()))
            {
                int32 Lane=0;
                while(Occupied&(1<<Lane))++Lane;
                Interceptor->Tags.Add(TEXT("BastionWing"));
                Interceptor->AssignLane(Lane,Frame);
                Tell(It->Get(),TEXT("EOS INTERCEPTOR   /   Drop below 150 m or destroy the patrol."));
            }
            break;
        }
        if(const auto* State=GetGameState<AVoyagerState>();State&&VoyagerHollow::Near(State->SystemSeed,Ship->GetActorLocation(),1100000.))continue;
        // One lead, two staggered wingmen. Replace only a missing lane.
        const FVector Stations[]={{17100,0,1000},{19500,-8500,-3250},{22100,9700,4000}};
        for(int32 I=0;I<UE_ARRAY_COUNT(Stations)&&Remaining>0;++I)
        {
            if(Occupied&(1<<I))continue;
            const FVector Offset=Ship->GetActorQuat().RotateVector(Stations[I]);
            if(auto* Raider=GetWorld()->SpawnActor<AVoyagerPirate>(Ship->GetActorLocation()+Offset,(-Offset).Rotation()))
            {
                Raider->AssignLane(I,Ship->GetActorQuat());
                --Remaining;
            }
        }
        Tell(It->Get(),TEXT("CORSAIRS INBOUND   /   Break away from the red aiming beam."));break;
    }
}
void AVoyagerGameMode::RecoverShip(AVoyagerShip* Ship)
{
    if(!Ship)return;auto State=GetGameState<AVoyagerState>();if(!State)return;
    if(auto Law=AVoyagerLaw::Find(GetWorld()))Law->Resolve(Ship->GetController(),false);
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,Ship->GetActorLocation());
    if(Ship->SurfaceAltitude()>=Voyager::AtmosphereHeight)
    {
        const FVector P=NorthSite(State->SystemSeed,Planet,0,0,Voyager::AtmosphereHeight*1.5);
        Ship->ResetFlight(P,FRotator::ZeroRotator,false);
    }
    else Ship->ResetFlight(NorthSite(State->SystemSeed,Planet,400,0,160),FRotator::ZeroRotator,true);
    Ship->Hull=100;Ship->Shield=100;ClearPirates();PirateTimer=100;Tell(Ship->GetController(),TEXT("Emergency recovery complete. Hull repaired; cargo preserved."));
}
void AVoyagerGameMode::UpgradeShip(AController* Pilot)
{
    if(!Pilot||InCustody(Pilot))return;auto PS=Pilot->GetPlayerState<AVoyagerPlayerState>();if(!PS)return;
    if(PS->Upgrades>=5){Tell(Pilot,TEXT("Your ship is fully upgraded."));return;}
    if(PS->Minerals<75){Tell(Pilot,TEXT("Upgrade requires 75 minerals. Scan planets and mine ore to earn more."));return;}
    auto Ship=ShipFor(Pilot);if(!Ship)return;
    if(Pilot->GetPawn()!=Ship&&(!Pilot->GetPawn()||FVector::Dist(Pilot->GetPawn()->GetActorLocation(),Ship->GetActorLocation())>1300)){Tell(Pilot,TEXT("Return to your ship to install an upgrade."));return;}
    PS->Minerals-=75;++PS->Upgrades;Ship->Hull=100;Ship->Shield=100;PS->ForceNetUpdate();Tell(Pilot,TEXT("Laser array upgraded. Hull and shields restored."));SaveExpedition();
}
bool AVoyagerGameMode::SaveExpedition(bool bImmediate,AVoyagerCityLife* SaveSource)
{
    if(!HasAuthority()||bSaveReadOnly)return false;
    if(!bImmediate)
    {
        if(bEndingPlay)return false;
        // A burst of extraction or purchases requests one fresh snapshot; later input
        // during an in-flight save requests a subsequent snapshot instead of racing it.
        if(!bSaveRequested)NextAutosaveTime=FPlatformTime::Seconds()+.25;
        bSaveRequested=true;return true;
    }
    PumpSave(true);
    bSaveRequested=false;
    if(!StartSave(true,SaveSource)){bSaveRequested=true;return false;}
    return PumpSave(true);
}
bool AVoyagerGameMode::StartSave(bool bWaitForCommands,AVoyagerCityLife* SaveSource)
{
    if(bSaveReadOnly||SaveEncoding.IsValid()||SaveWriting.IsValid())return false;
    const double CaptureStarted=FPlatformTime::Seconds();
    auto State=GetGameState<AVoyagerState>();if(!State)return false;
    AVoyagerPlayerState* HostProgress=nullptr;AController* HostController=nullptr;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        auto PC=It->Get();if(PC&&PC->IsLocalController())
            if(auto PS=PC->GetPlayerState<AVoyagerPlayerState>()){HostProgress=PS;HostController=PC;break;}
    }
    if(!HostProgress&&!bHaveCapturedHost)return false;
    auto Save=Cast<UVoyagerSave>(UGameplayStatics::CreateSaveGameObject(UVoyagerSave::StaticClass()));if(!Save)return false;
    Save->WrittenSchema=UVoyagerSave::CurrentSchema;
    Save->ActiveShipModel=HostModel;
    Save->BastionMask=State->BastionMask;
    Save->EosLosses=EosLosses;
    Save->AsterionResetSerial=LoadedSave?LoadedSave->AsterionResetSerial:0;
    TUniqueFunction<TArray<FVoyagerCityArchive>()> Encode;
    if(auto CityLife=SaveSource?SaveSource:AVoyagerCityLife::Find(GetWorld()))
    {
        if(!CityLife->TryPrepareSave(Save,Encode,bWaitForCommands))return false;
    }
    else return false; // Never overwrite persistent cities with a teardown/initialization gap.
    // City command results/refunds were settled by TryPrepareSave. The game thread is
    // the sole producer, so these cargo fields match the cloned city transaction boundary.
    Save->SystemSeed=State->SystemSeed;Save->PlanetIndex=State->PlanetIndex;
    if(auto Destruction=AVoyagerDestruction::Find(GetWorld())){Destruction->SaveTo(Save);CapturedBuildingDamage=Save->BuildingDamage;}
    else Save->BuildingDamage=CapturedBuildingDamage;
    if(auto Breakage=AVoyagerBreakage::Find(GetWorld())){Breakage->SaveTo(Save);CapturedBroken=Save->Broken;}
    else Save->Broken=CapturedBroken;
    // Shared references only: the packed cells and the other systems' archives, at microsecond cost.
    if(auto* Excavation=UVoyagerExcavationSubsystem::Find(GetWorld()))Excavation->CaptureSaveInput(CapturedExcavation);
    FVoyagerExcavationSaveInput ExcavationInput=CapturedExcavation;
    if(HostProgress)
    {
        CapturedMinerals=HostProgress->Minerals;CapturedPirateKills=HostProgress->PirateKills;
        CapturedUpgrades=HostProgress->Upgrades;CapturedVisited=HostProgress->Visited;CapturedRushRecords=HostProgress->RushRecords;bHaveCapturedHost=true;
        CapturedItems=SafeInventory(HostProgress->Items);
        if(auto Law=bPendingCustodyRestore?nullptr:AVoyagerLaw::Find(GetWorld()))
        {
            Law->CaptureCustody(HostController,Save);CapturedJailSeconds=Save->JailSeconds;CapturedJailSystem=Save->JailSystem;
            CapturedJailPlanet=Save->JailPlanet;CapturedJailSite=Save->JailSite;
        }
    }
    Save->Minerals=CapturedMinerals;Save->PirateKills=CapturedPirateKills;
    Save->Upgrades=CapturedUpgrades;Save->Visited=CapturedVisited;Save->RushRecords=CapturedRushRecords;
    Save->Items=CapturedItems;Save->JailSeconds=0;Save->JailSystem=0;Save->JailPlanet=0;Save->JailSite=0;
    PendingSave=Save;ActiveSaveSerial=++NextSaveSerial;ActiveSaveSlot=SaveSlot();
    if(!bSaveSystemPrimed)
    {
        // Resolve the platform save module on the game thread. Subsequent worker IO
        // uses its initialized byte-only API and cannot lazily load a module off-thread.
        UGameplayStatics::DoesSaveGameExist(ActiveSaveSlot,0);bSaveSystemPrimed=true;
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER SAVE SNAPSHOT serial=%llu capture_gt_ms=%.3f immediate=%d"),ActiveSaveSerial,(FPlatformTime::Seconds()-CaptureStarted)*1000.,bWaitForCommands);
    SaveEncoding=Async(EAsyncExecution::ThreadPool,[Encode=MoveTemp(Encode),ExcavationInput=MoveTemp(ExcavationInput)]() mutable
    {
        FVoyagerEncodedSave Out;Out.Cities=Encode();Out.Excavations=UVoyagerExcavationSubsystem::Encode(ExcavationInput);return Out;
    });
    return true;
}
bool AVoyagerGameMode::PumpSave(bool bWait)
{
    if(SaveEncoding.IsValid())
    {
        if(!bWait&&!SaveEncoding.IsReady())return false;
        if(bWait)SaveEncoding.Wait();
        FVoyagerEncodedSave Encoded=SaveEncoding.Consume();
        PendingSave->DeferredCityCount=Encoded.Cities.Num();
        PendingSave->ExcavationArchives=MoveTemp(Encoded.Excavations);
        int32 ExcavationBytes=0;for(const FVoyagerExcavationArchive& Archive:PendingSave->ExcavationArchives)ExcavationBytes+=Archive.Packed.Len();
        TArray<uint8> Bytes;
        const double Started=FPlatformTime::Seconds();
        const bool Serialized=UGameplayStatics::SaveGameToMemory(PendingSave,Bytes);
        PendingSave->DeferredCityCount=0;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER SAVE SERIALIZE serial=%llu header_bytes=%d excavation_bytes=%d serialize_gt_ms=%.3f"),ActiveSaveSerial,Bytes.Num(),ExcavationBytes,(FPlatformTime::Seconds()-Started)*1000.0);
        if(!Serialized)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER SAVE FAIL serialization serial=%llu"),ActiveSaveSerial);
            PendingSave=nullptr;bSaveRequested=true;NextAutosaveTime=FPlatformTime::Seconds()+2;return false;
        }
        const FString Slot=ActiveSaveSlot;
        // Match Unreal's save-game serialization but write immutable bytes on a
        // joinable worker. No callback requires the game thread while an explicit
        // save/quit waits, and no UObject is accessed by this job.
        SaveWriting=Async(EAsyncExecution::ThreadPool,[Bytes=MoveTemp(Bytes),Cities=MoveTemp(Encoded.Cities),Slot,Serial=ActiveSaveSerial]() mutable
        {
            const double Start=FPlatformTime::Seconds();
            if(!VoyagerCityPayload::Append(Bytes,Cities))return false;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER SAVE PAYLOAD serial=%llu bytes=%d cities=%d pack_worker_ms=%.3f"),Serial,Bytes.Num(),Cities.Num(),(FPlatformTime::Seconds()-Start)*1000.);
            return UGameplayStatics::SaveDataToSlot(Bytes,Slot,0);
        });
    }
    if(SaveWriting.IsValid())
    {
        if(!bWait&&!SaveWriting.IsReady())return false;
        if(bWait)SaveWriting.Wait();
        const bool Saved=SaveWriting.Consume();
        if(Saved)
        {
            check(ActiveSaveSerial>LastWrittenSaveSerial);LastWrittenSaveSerial=ActiveSaveSerial;
        }
        else {bSaveRequested=true;NextAutosaveTime=FPlatformTime::Seconds()+2;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER SAVE %s system=%d planet=%d minerals=%d discoveries=%d serial=%llu slot=%s"),Saved?TEXT("PASS"):TEXT("FAIL"),PendingSave->SystemSeed,PendingSave->PlanetIndex,PendingSave->Minerals,PendingSave->Visited.Num(),ActiveSaveSerial,*ActiveSaveSlot);
        PendingSave=nullptr;return Saved;
    }
    return true;
}

void AVoyagerGameMode::RecoverExplorer(AVoyagerCharacter* Explorer)
{
    if(!IsValid(Explorer)||!Explorer->GetController())return;
    auto C=Explorer->GetController();auto State=GetGameState<AVoyagerState>();if(!State)return;
    if(auto Law=AVoyagerLaw::Find(GetWorld()))
    {
        Law->Resolve(C,false);
    }
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,Explorer->GetActorLocation());
    const FVector Up=AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet);
    Explorer->GetCharacterMovement()->StopMovementImmediately();
    const FRotator Frame=Voyager::TangentRotation(Up);
    const FVector Rescue=Voyager::SurfacePoint(State->SystemSeed,Planet,Up,130.f)+Frame.Vector()*900+FRotationMatrix(Frame).GetScaledAxis(EAxis::Y)*450;
    Explorer->SetActorLocationAndRotation(Rescue,Frame,false,nullptr,ETeleportType::TeleportPhysics);
    Explorer->Health=100.f;Explorer->ForceNetUpdate();
    if(auto Life=AVoyagerCityLife::Find(GetWorld()))Life->RecoverPlayer(C);
    Tell(C,TEXT("RESCUED / Emergency medics restored your suit. Press L to recall your ship. Cargo preserved."));
}
