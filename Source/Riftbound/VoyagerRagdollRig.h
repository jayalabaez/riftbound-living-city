#pragma once

class USkeletalMesh;
class UPhysicsAsset;

namespace VoyagerRagdoll
{
    // Game thread only. Shared immutable rig, independent of bodies in each world.
    UPhysicsAsset* Rig(USkeletalMesh* Mesh);
}
