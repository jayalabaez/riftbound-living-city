#pragma once
#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "VoyagerMovement.generated.h"

/** A correction also carries the authority's fuel, so a tank that drifted (a client hitch the
 * server filled in, a lost move) is set right with the position instead of until it refills. */
struct FVoyagerMoveResponse : public FCharacterMoveResponseDataContainer
{
    virtual void ServerFillResponseData(const UCharacterMovementComponent& Movement, const FClientAdjustment& PendingAdjustment) override;
    virtual bool Serialize(UCharacterMovementComponent& Movement, FArchive& Ar, UPackageMap* PackageMap) override;
    uint16 Fuel = MAX_uint16;
    bool bHasFuel = false;
};

/** Explorer movement with a jetpack. Holding jump while airborne thrusts away from the planet
 * until the fuel runs out; fuel refills on the ground. The input travels in the saved move's
 * compressed flags. Fuel rewinds with combined moves, a replay starts from the authority's fuel
 * and carries it forward, so the authority simulates the thrust the owning client predicted. */
UCLASS()
class RIFTBOUND_API UVoyagerMovementComponent : public UCharacterMovementComponent
{
    GENERATED_BODY()
public:
    UVoyagerMovementComponent();
    void SetJetpackInput(bool bHeld) { bWantsJetpack = bHeld; }
    bool WantsJetpack() const { return bWantsJetpack; }
    /** Remaining thrust, 0 empty to 1 full. */
    float GetJetpackFuel() const { return JetpackFuel; }
    /** Thrust was applied during the most recent move. */
    bool IsJetpackThrusting() const { return bThrustedLastMove; }
    virtual void UpdateFromCompressedFlags(uint8 Flags) override;
    virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
    virtual void PhysFalling(float DeltaTime, int32 Iterations) override;
    virtual void OnMovementUpdated(float DeltaSeconds, const FVector& OldLocation, const FVector& OldVelocity) override;
    virtual bool ClientUpdatePositionAfterServerUpdate() override;
    using UCharacterMovementComponent::OnClientCorrectionReceived;
    virtual void OnClientCorrectionReceived(class FNetworkPredictionData_Client_Character& ClientData, float TimeStamp, FVector NewLocation, FVector NewVelocity,
        FMovementBaseInterfaceData* NewMovementBaseInterfaceData, FName NewBaseBoneName, bool bHasBase, bool bBaseRelativePosition, uint8 ServerMovementMode,
        FVector ServerGravityDirection) override;

    bool bWantsJetpack = false;
    float JetpackFuel = 1.f;
private:
    FVoyagerMoveResponse MoveResponse;
    bool bThrustedThisMove = false;
    bool bThrustedLastMove = false;
};
