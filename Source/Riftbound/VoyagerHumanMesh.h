#pragma once
#include "CoreMinimal.h"
#include "Components/SkeletalMeshComponent.h"
#include "VoyagerAttention.h"
#include "VoyagerHumanMesh.generated.h"

// AnimationSingleNode drives locomotion. Apply upper-body and wound overlays
// to the editable pose before sockets and skinning.
UCLASS()
class UVoyagerHumanMesh final : public USkeletalMeshComponent
{
    GENERATED_BODY()
public:
    virtual void FinalizeBoneTransform() override;
    void BindWeapon(USceneComponent* Gun,const FTransform& ChestSpace,uint8 Kind);
    void PresentWeapon();
    void ClearAttention() { Attention.Reset(); }
    void PresentAttention(float Delta,double Time,uint32 Seed,bool Talking,bool Walking,
                          const APawn* Partner,float ReplyRemaining,int32 ReplyCharacters,float SpeechOpening);
    bool IsAttending() const { return Attention.Attending; }
    float JawOpeningDegrees() const { return Attention.JawDegrees; }
private:
    FVoyagerAttention Attention;
    void ApplyWound(const struct FVoyagerTrauma& Hit);
    void ApplyWeaponPose();
    TWeakObjectPtr<USceneComponent> CarriedWeapon;
    FTransform IntoChest=FTransform::Identity;
    uint8 WeaponKind=0;
    float ReloadFraction=-1.f;
    bool bWeaponReady=false;
};
