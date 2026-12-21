#include "VoyagerMovement.h"
#include "VoyagerWorld.h"
#include "VoyagerHollow.h"
#include "Interfaces/MovementBaseInterface.h"
#include "VoyagerGear.h"
#include "GameFramework/Character.h"

namespace
{
    class FSavedMove_Voyager : public FSavedMove_Character
    {
    public:
        using Super = FSavedMove_Character;
        uint8 bSavedJetpack : 1 = 0;
        float SavedFuel = 1.f;

        virtual void Clear() override { Super::Clear(); bSavedJetpack = 0; SavedFuel = 1.f; }
        virtual uint8 GetCompressedFlags() const override
        {
            uint8 Flags = Super::GetCompressedFlags();
            if (bSavedJetpack) Flags |= FLAG_Custom_0;
            return Flags;
        }
        virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
        {
            if (bSavedJetpack != static_cast<const FSavedMove_Voyager*>(NewMove.Get())->bSavedJetpack) return false;
            return Super::CanCombineWith(NewMove, Character, MaxDelta);
        }
        virtual void SetMoveFor(ACharacter* Character, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override
        {
            Super::SetMoveFor(Character, InDeltaTime, NewAccel, ClientData);
            if (const auto* Movement = Cast<UVoyagerMovementComponent>(Character->GetCharacterMovement()))
                bSavedJetpack = Movement->bWantsJetpack;
        }
        virtual void SetInitialPosition(ACharacter* Character) override
        {
            Super::SetInitialPosition(Character);
            // Start state: the engine calls this for a new move and again after combining one.
            if (const auto* Movement = Cast<UVoyagerMovementComponent>(Character->GetCharacterMovement()))
                SavedFuel = Movement->JetpackFuel;
        }
        virtual void CombineWith(const FSavedMove_Character* OldMove, ACharacter* Character, APlayerController* PC, const FVector& OldStartLocation) override
        {
            Super::CombineWith(OldMove, Character, PC, OldStartLocation);
            // The engine rewinds the pawn to the pending move's start and replays both moves as one;
            // fuel rewinds with it, or every combined move would burn (or recharge) its first part twice.
            if (auto* Movement = Cast<UVoyagerMovementComponent>(Character->GetCharacterMovement()))
                Movement->JetpackFuel = static_cast<const FSavedMove_Voyager*>(OldMove)->SavedFuel;
        }
        virtual void PrepMoveFor(ACharacter* Character) override
        {
            Super::PrepMoveFor(Character);
            if (auto* Movement = Cast<UVoyagerMovementComponent>(Character->GetCharacterMovement()))
            {
                Movement->bWantsJetpack = bSavedJetpack;
                // A replay starts from the first unacknowledged move's fuel (the authority's, when the
                // correction carried it) and carries the result forward, like location and velocity,
                // recording it so a later correction replays the corrected history.
                const FNetworkPredictionData_Client_Character* ClientData = Movement->GetPredictionData_Client_Character();
                if (!ClientData || ClientData->SavedMoves.IsEmpty() || ClientData->SavedMoves[0].Get() == this) Movement->JetpackFuel = SavedFuel;
                else SavedFuel = Movement->JetpackFuel;
            }
        }
    };

    class FNetworkPredictionData_Client_Voyager : public FNetworkPredictionData_Client_Character
    {
    public:
        explicit FNetworkPredictionData_Client_Voyager(const UCharacterMovementComponent& Movement)
            : FNetworkPredictionData_Client_Character(Movement) {}
        virtual FSavedMovePtr AllocateNewMove() override { return FSavedMovePtr(new FSavedMove_Voyager()); }
    };
}

void FVoyagerMoveResponse::ServerFillResponseData(const UCharacterMovementComponent& Movement, const FClientAdjustment& PendingAdjustment)
{
    FCharacterMoveResponseDataContainer::ServerFillResponseData(Movement, PendingAdjustment);
    const auto* Voyager = Cast<const UVoyagerMovementComponent>(&Movement);
    bHasFuel = IsCorrection() && Voyager;
    if (bHasFuel) Fuel = uint16(FMath::RoundToInt(FMath::Clamp(Voyager->JetpackFuel, 0.f, 1.f) * MAX_uint16));
}

bool FVoyagerMoveResponse::Serialize(UCharacterMovementComponent& Movement, FArchive& Ar, UPackageMap* PackageMap)
{
    if (!FCharacterMoveResponseDataContainer::Serialize(Movement, Ar, PackageMap)) return false;
    if (IsCorrection())
    {
        Ar << Fuel;
        if (Ar.IsLoading()) bHasFuel = !Ar.IsError();
    }
    return !Ar.IsError();
}

UVoyagerMovementComponent::UVoyagerMovementComponent()
{
    SetMoveResponseDataContainer(MoveResponse);
}

bool UVoyagerMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
    // Replayed moves set the input they recorded; a press or release made this frame must survive.
    const bool bRealJetpack = bWantsJetpack;
    const bool bResult = Super::ClientUpdatePositionAfterServerUpdate();
    bWantsJetpack = bRealJetpack;
    return bResult;
}

void UVoyagerMovementComponent::OnClientCorrectionReceived(FNetworkPredictionData_Client_Character& ClientData, float TimeStamp, FVector NewLocation, FVector NewVelocity,
    FMovementBaseInterfaceData* NewMovementBaseInterfaceData, FName NewBaseBoneName, bool bHasBase, bool bBaseRelativePosition, uint8 ServerMovementMode,
    FVector ServerGravityDirection)
{
    ++Corrections;
    Super::OnClientCorrectionReceived(ClientData, TimeStamp, NewLocation, NewVelocity, NewMovementBaseInterfaceData, NewBaseBoneName, bHasBase, bBaseRelativePosition,
        ServerMovementMode, ServerGravityDirection);
    // Acknowledged moves are already gone: the authority's fuel is where the first unacknowledged move starts.
    if (!MoveResponse.bHasFuel) return;
    MoveResponse.bHasFuel = false;
    JetpackFuel = float(MoveResponse.Fuel) / float(MAX_uint16);
    if (!ClientData.SavedMoves.IsEmpty()) static_cast<FSavedMove_Voyager*>(ClientData.SavedMoves[0].Get())->SavedFuel = JetpackFuel;
}

void UVoyagerMovementComponent::SetBase(FMovementBaseInterfaceData* BaseData, FName BoneName, bool bNotifyActor)
{
    // Station slabs are static world geometry, generated independently per
    // viewer. Keep the walkable floor hit, but never send the local instance
    // component as a moving base. The lift owns passengers during travel.
    if (BaseData && BaseData->IsValid() && Cast<AVoyagerHollow>(BaseData->GetMovementBaseObjectOwner()))
    {
        Super::SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr), NAME_None, bNotifyActor);
        return;
    }
    Super::SetBase(BaseData, BoneName, bNotifyActor);
}

void UVoyagerMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
    Super::UpdateFromCompressedFlags(Flags);
    bWantsJetpack = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
}

FNetworkPredictionData_Client* UVoyagerMovementComponent::GetPredictionData_Client() const
{
    if (!ClientPredictionData)
    {
        auto* Self = const_cast<UVoyagerMovementComponent*>(this);
        Self->ClientPredictionData = new FNetworkPredictionData_Client_Voyager(*this);
    }
    return ClientPredictionData;
}

void UVoyagerMovementComponent::PhysFalling(float DeltaTime, int32 Iterations)
{
    const VoyagerGear::FJetpack& Jetpack = VoyagerGear::Settings().Jetpack;
    const float SavedAirControl = AirControl;
    if (bWantsJetpack && JetpackFuel > 0.f && DeltaTime > 0.f)
    {
        // Thrust points away from the planet, whatever direction gravity currently has.
        const FVector Up = -GetGravityDirection();
        Velocity += Up * (Jetpack.Acceleration * DeltaTime);
        const double Rise = FVector::DotProduct(Velocity, Up);
        if (Rise > Jetpack.MaxRise) Velocity -= Up * (Rise - Jetpack.MaxRise);
        JetpackFuel = FMath::Max(0.f, JetpackFuel - DeltaTime / Jetpack.Seconds);
        AirControl = Jetpack.AirControl;
        bThrustedThisMove = true;
    }
    Super::PhysFalling(DeltaTime, Iterations);
    AirControl = SavedAirControl;
}

void UVoyagerMovementComponent::OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity)
{
    UpdateExcavationHold();
    Super::OnMovementUpdated(DeltaSeconds, OldLocation, OldVelocity);
    if (!bThrustedThisMove && IsMovingOnGround())
        JetpackFuel = FMath::Min(1.f, JetpackFuel + DeltaSeconds / VoyagerGear::Settings().Jetpack.RechargeSeconds);
    bThrustedLastMove = bThrustedThisMove;
    bThrustedThisMove = false;
}

void UVoyagerMovementComponent::UpdateExcavationHold()
{
    const AVoyagerWorld* Terrain = GetOwner() ? AVoyagerWorld::Find(GetWorld()) : nullptr;
    const bool bHold = Terrain && Terrain->IsExcavationHold(GetActorLocation());
    const double Now = FPlatformTime::Seconds();
    if (!bHold) { HoldSince = 0; bHoldReleased = false; return; }
    if (HoldSince <= 0) HoldSince = Now;
    if (!bHoldReleased && Now - HoldSince > 10.0)
    {
        bHoldReleased = true;
        UE_LOG(LogTemp, Warning, TEXT("VOYAGER EXCAVATION HOLD RELEASED after 10 s; seals keep the pawn safe"));
    }
    if (IsExcavationHeld()) bWantsJetpack = false;
}
FVector UVoyagerMovementComponent::ScaleInputAcceleration(const FVector& InputAcceleration) const
{
    return IsExcavationHeld() ? FVector::ZeroVector : Super::ScaleInputAcceleration(InputAcceleration);
}
double UVoyagerMovementComponent::HeldSeconds() const { return HoldSince > 0 ? FPlatformTime::Seconds() - HoldSince : 0.0; }
