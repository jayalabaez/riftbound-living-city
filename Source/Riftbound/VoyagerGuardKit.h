#pragma once

#include "CoreMinimal.h"

class USceneComponent;
class USkeletalMeshComponent;
enum class EVoyagerItem : uint8;

namespace VoyagerGuardKit
{
    // The same single, detachable mesh is carried, dropped and recovered.
    USceneComponent* Build(USkeletalMeshComponent* Body,FName Role);
    void Present(USkeletalMeshComponent* Body);
    void Reskin(USceneComponent* Gun,EVoyagerItem Kind);
}
