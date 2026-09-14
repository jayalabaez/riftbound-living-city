#pragma once
#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "VoyagerMovement.generated.h"

/** Explorer movement with a jetpack. Holding jump while airborne thrusts away from the planet
 * until the fuel runs out; fuel refills on the ground. The input travels in the saved move's
 * compressed flags and the fuel is restored on replay, so the authority simulates exactly
 * what the owning client predicted instead of correcting it. */
UCLASS()
class RIFTBOUND_API UVoyagerMovementComponent : public UCharacterMovementComponent
{
    GENERATED_BODY()
public:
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

    bool bWantsJetpack = false;
    float JetpackFuel = 1.f;
private:
    bool bThrustedThisMove = false;
    bool bThrustedLastMove = false;
};
