#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/SaveGame.h"
#include "Async/Future.h"
#include "VoyagerCityLife.h"
#include "VoyagerItems.h"
#include "VoyagerDestruction.h"
#include "VoyagerBreakage.h"
#include "VoyagerExcavation.h"
#include "VoyagerGameMode.generated.h"
class AVoyagerCharacter;
class AVoyagerShip;
class AVoyagerWorld;
class AVoyagerHangar;
class AVoyagerBastion;
class AVoyagerGarrison;
class AVoyagerRedoubt;

struct FVoyagerPost
{
    TWeakObjectPtr<AVoyagerBastion> Battery, Pilot, Bunks[2];
    TWeakObjectPtr<AVoyagerGarrison> Fighter, Hunter;
    TWeakObjectPtr<AVoyagerRedoubt> Vault;
    double LastActive=0.;
};

UCLASS()
class RIFTBOUND_API AVoyagerState : public AGameStateBase
{
    GENERATED_BODY()
public:
    AVoyagerState();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(Replicated) int32 SystemSeed=1;
    UPROPERTY(Replicated) int32 PlanetIndex=0;
    UPROPERTY(Replicated) int32 Mode=0;
    UPROPERTY(Replicated) int32 Revision=0;
    UPROPERTY(Replicated) int32 BastionMask=0;
    UPROPERTY(Replicated) bool bTransitioning=false;
    UPROPERTY(Replicated) bool bWormholeTransit=false;
    UPROPERTY(Replicated) bool bReturnTransit=false;
    UPROPERTY(Replicated) float TransitionTime=0;
    UPROPERTY(Replicated) FString TransitionLabel;
};

UCLASS()
class RIFTBOUND_API AVoyagerPlayerState : public APlayerState
{
    GENERATED_BODY()
public:
    UPROPERTY(Replicated) TArray<int32> Items=VoyagerItems::StartingInventory();
    int32 ItemCount(EVoyagerItem Item) const;
    bool AddItem(EVoyagerItem Item,int32 Quantity);
    bool TakeItem(EVoyagerItem Item,int32 Quantity);
    bool GrantSalvage(EVoyagerItem Weapon,int32 Cells);
    bool GrantHuntLoot(int32 Meat,int32 Hide,int32 Bone);
    UPROPERTY(Replicated) int32 Minerals=0;
    UPROPERTY(Replicated) int32 Discoveries=0;
    UPROPERTY(Replicated) int32 PirateKills=0;
    UPROPERTY(Replicated) int32 Upgrades=0;
    UPROPERTY(Replicated) int32 WantedStars=0;
    UPROPERTY(Replicated) bool bLawSearching=false;
    UPROPERTY(Replicated) float WantedSearchSeconds=0;
    float CrimeHeat=0,LastLawContact=0,NextLawDispatch=0;
    FVector LastKnownPosition=FVector::ZeroVector;
    UPROPERTY() TArray<int64> Visited;
    // Authoritative only. Send one local record to the pilot at race start.
    UPROPERTY() TMap<int64,int32> RushRecords;
    void AddMinerals(int32 Amount);
    bool DiscoverPlanet(int32 System,int32 Planet);
    bool RecordDiscovery(int64 Key);
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
};

UCLASS()
class RIFTBOUND_API UVoyagerSave : public USaveGame
{
    GENERATED_BODY()
public:
    // 6: building damage stores local breaches; integrity no longer removes whole storeys.
    // 7: broken world instances (trees, boulders, shrubs, street fixtures, landmarks) and scorches.
    // 8: planetary excavation archives (VEX1), one per visited system.
    // 10: production writes append packed city data after the reflected fields.
    static constexpr int32 CurrentSchema=10;
    virtual void Serialize(FArchive& Ar) override;
    // Only set on the short-lived header passed to SaveGameToMemory.
    UPROPERTY() int32 DeferredCityCount=0;
    bool bInvalidCityPayload=false;
    // Save serialization skips properties equal to the class default, so a schema field with a
    // default never reaches disk; StartSave writes this one. 0 marks a file from before the marker.
    UPROPERTY() int32 WrittenSchema=0;
    /** Files written before the marker cannot tell schema 5 from 6 apart; readers decide per record. */
    bool IsUnmarked() const{return WrittenSchema<=0;}
    int32 Schema() const{return IsUnmarked()?5:WrittenSchema;}
    // An explicit player reset increments this; ordinary launches never wipe a world.
    UPROPERTY() int32 AsterionResetSerial=0;
    UPROPERTY() int32 BastionMask=0;
    UPROPERTY() TMap<int32,uint8> EosLosses;
    UPROPERTY() uint8 ActiveShipModel=0;
    void ResetAsterion();
    UPROPERTY() TArray<int32> Items=VoyagerItems::StartingInventory();
    UPROPERTY() TArray<FVoyagerBuildingDamage> BuildingDamage;
    UPROPERTY() TArray<FVoyagerBrokenRecord> Broken;
    UPROPERTY() float JailSeconds=0;
    UPROPERTY() int32 JailSystem=0;
    UPROPERTY() int32 JailPlanet=0;
    UPROPERTY() int32 JailSite=0;
    UPROPERTY() TArray<FVoyagerCityArchive> CityArchives;
    UPROPERTY() TArray<FVoyagerExcavationArchive> ExcavationArchives;
    UPROPERTY() TArray<int32> CityResidentLocations;
    UPROPERTY() int32 SystemSeed=1;
    UPROPERTY() int32 PlanetIndex=0;
    UPROPERTY() int32 Minerals=0;
    UPROPERTY() int32 PirateKills=0;
    UPROPERTY() int32 Upgrades=0;
    UPROPERTY() TArray<int64> Visited;
    UPROPERTY() TMap<int64,int32> RushRecords;
};

/** What the save encode worker returns: the city deltas and the excavation archives. */
struct FVoyagerEncodedSave
{
    TArray<FVoyagerCityArchive> Cities;
    TArray<FVoyagerExcavationArchive> Excavations;
};

UCLASS()
class RIFTBOUND_API AVoyagerGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AVoyagerGameMode();
    void EosLost(int32 Site,uint8 Unit,bool Airborne=false);
    virtual void InitGame(const FString& MapName,const FString& Options,FString& ErrorMessage) override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void PostLogin(APlayerController* NewPlayer) override;
    virtual void Logout(AController* Exiting) override;
    virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
    virtual void PreLogin(const FString& Options,const FString& Address,const FUniqueNetIdRepl& UniqueId,FString& ErrorMessage) override;
    void VisitHangar(AController* Pilot);
    void BoardShip(AVoyagerCharacter* Explorer,bool Cabin=false);
    void LeaveShip(AVoyagerShip* Ship);
    void EnterSpace(AController* Pilot);
    void LandOnPlanet(AController* Pilot,int32 Planet);
    void WarpToPlanet(AController* Pilot,int32 Planet);
    void NextSystem(AController* Pilot);
    void CrossWormhole(AVoyagerShip* Ship,const FVector& Previous);
    void ReturnHome(AController* Pilot);
    void RecoverShip(AVoyagerShip* Ship);
    void RecoverExplorer(AVoyagerCharacter* Explorer);
    bool SaveExpedition(bool bImmediate=false,AVoyagerCityLife* SaveSource=nullptr);
    void UpgradeShip(AController* Pilot);
    AVoyagerShip* ShipFor(AController* Pilot);
private:
    UPROPERTY() TObjectPtr<AVoyagerWorld> WorldBuilder;
    UPROPERTY() TObjectPtr<AVoyagerHangar> Hangar;
    void SyncHangar();
    uint8 HostModel=0;
    UPROPERTY() TObjectPtr<UVoyagerSave> LoadedSave;
    UPROPERTY() TObjectPtr<UVoyagerSave> PendingSave;
    UPROPERTY() TMap<TObjectPtr<AController>,TObjectPtr<AVoyagerShip>> Ships;
    UPROPERTY() TArray<TObjectPtr<AActor>> Starts;
    int32 StartIndex=0;
    int32 PendingMode=0,PendingSystem=1,PendingPlanet=0;
    bool bPendingWarp=false;
    bool bLoadedHost=false;
    float PirateTimer=2.f;
    void StreamBastion(float D);
    float BastionCheck=0;
    void StreamPosts();
    TMap<int32,FVoyagerPost> Posts;
    TMap<int32,uint8> EosLosses;
    TWeakObjectPtr<AVoyagerBastion> Defenders[9];
    TFuture<FVoyagerEncodedSave> SaveEncoding;
    TFuture<bool> SaveWriting;
    bool bSaveRequested=false,bEndingPlay=false,bSaveSystemPrimed=false,bSaveReadOnly=false;
    double NextAutosaveTime=0;
    uint64 NextSaveSerial=0,ActiveSaveSerial=0,LastWrittenSaveSerial=0;
    FString ActiveSaveSlot;
    // Map travel destroys the local controller before city EndPlay. Keep only the
    // last settled expedition fields so that final city snapshots retain its cargo.
    bool bHaveCapturedHost=false;
    int32 CapturedMinerals=0,CapturedPirateKills=0,CapturedUpgrades=0;
    TArray<int64> CapturedVisited;
    TMap<int64,int32> CapturedRushRecords;
    TArray<int32> CapturedItems=VoyagerItems::StartingInventory();
    TArray<FVoyagerBuildingDamage> CapturedBuildingDamage;
    TArray<FVoyagerBrokenRecord> CapturedBroken;
    FVoyagerExcavationSaveInput CapturedExcavation;
    float CapturedJailSeconds=0;
    int32 CapturedJailSystem=0,CapturedJailPlanet=0,CapturedJailSite=0;
    bool bPendingCustodyRestore=false;
    TWeakObjectPtr<APlayerController> CustodyRestoreController;
    bool StartSave(bool bWaitForCommands,AVoyagerCityLife* SaveSource=nullptr);
    bool PumpSave(bool bWait);
    void BeginTravel(int32 Mode,int32 System,int32 Planet,const FString& Label,float Duration,bool WarpOnly=false);
    bool CanJump(AController* Pilot);
    void FinishTravel();
    void SpawnPirates();
    void ClearPirates();
};
