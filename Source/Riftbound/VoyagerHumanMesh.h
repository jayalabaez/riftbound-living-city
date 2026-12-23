#pragma once
#include "CoreMinimal.h"
#include "Components/SkeletalMeshComponent.h"
#include "VoyagerHumanMesh.generated.h"

// AnimationSingleNode still drives normal locomotion. Override the current
// editable pose only during a living wound, before sockets and skinning.
UCLASS()
class UVoyagerHumanMesh final : public USkeletalMeshComponent
{
    GENERATED_BODY()
public:
    virtual void FinalizeBoneTransform() override;
private:
    void ApplyWound(const struct FVoyagerTrauma& Hit);
};
