#include "VoyagerMovement.h"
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
            {
                bSavedJetpack = Movement->bWantsJetpack;
                SavedFuel = Movement->JetpackFuel;
            }
        }
        virtual void PrepMoveFor(ACharacter* Character) override
        {
            Super::PrepMoveFor(Character);
            // Replaying a move after a correction starts from the fuel it originally had.
            if (auto* Movement = Cast<UVoyagerMovementComponent>(Character->GetCharacterMovement()))
            {
                Movement->bWantsJetpack = bSavedJetpack;
                Movement->JetpackFuel = SavedFuel;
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
    Super::OnMovementUpdated(DeltaSeconds, OldLocation, OldVelocity);
    if (!bThrustedThisMove && IsMovingOnGround())
        JetpackFuel = FMath::Min(1.f, JetpackFuel + DeltaSeconds / VoyagerGear::Settings().Jetpack.RechargeSeconds);
    bThrustedLastMove = bThrustedThisMove;
    bThrustedThisMove = false;
}
