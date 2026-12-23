#include "VoyagerCitizen.h"
#include "VoyagerHumanMesh.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace VoyagerCitizenVisual
{
    constexpr uint8 TalkActivity=8;
    enum EClip : int32 { Idle,Walk,Run,Talk,Death,Aim,Count };
    const TCHAR* ClipNames[]={TEXT("Idle"),TEXT("Walk"),TEXT("Run"),TEXT("Talk"),TEXT("Death"),TEXT("Aim")};
}

void AVoyagerCitizen::ClearVisuals()
{
    if(HomeVisual.Prop)HomeVisual.Prop->DestroyComponent();
    HomeVisual={};
    for(int32 I=Parts.Num()-1;I>=0;--I)
        if(IsValid(Parts[I]))Parts[I]->DestroyComponent();
    Parts.Empty();Materials.Empty();DetailParts.Empty();
    Hips.Empty();Knees.Empty();Shoulders.Empty();Elbows.Empty();
    CharacterAnimations.Empty();CitizenMesh=nullptr;GuardWeapon=nullptr;
    BodyRoot=nullptr;HeadPivot=nullptr;bVisualsBuilt=false;
}

void AVoyagerCitizen::BuildVisuals()
{
    if(!Identity.bInitialized||GetNetMode()==NM_DedicatedServer)return;
    ClearVisuals();
    const TCHAR* Variant=Identity.Role==4?TEXT("Guard"):(Identity.Seed%3==0?TEXT("Female"):TEXT("Male"));
    const FString MeshPath=FString::Printf(TEXT("/Game/Characters/Import/%s/Citizen%s/SkeletalMeshes/Citizen%s.Citizen%s"),Variant,Variant,Variant,Variant);
    auto* Mesh=LoadObject<USkeletalMesh>(nullptr,*MeshPath);
    if(!Mesh)
    {
        UE_LOG(LogTemp,Error,TEXT("VOYAGER CHARACTER MISSING %s; run character asset bootstrap"),*MeshPath);
        return;
    }
    VisualRoot->SetWorldScale3D(FVector(Identity.Scale));
    VisualRoot->SetWorldLocationAndRotation(GetActorLocation(),GetActorQuat());
    CitizenMesh=NewObject<UVoyagerHumanMesh>(this,TEXT("ClothedCitizen"));
    AddInstanceComponent(CitizenMesh);CitizenMesh->SetupAttachment(VisualRoot);
    CitizenMesh->SetSkeletalMeshAsset(Mesh);
    // glTF +Z forward imports as Unreal +Y; the actor's radial frame uses +X.
    CitizenMesh->SetRelativeRotation(FRotator(0,-90,0));
    CitizenMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    CitizenMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CitizenMesh->SetGenerateOverlapEvents(false);
    CitizenMesh->SetCanEverAffectNavigation(false);
    CitizenMesh->SetCastShadow(true);
    CitizenMesh->SetCullDistance(48000.f);
    CitizenMesh->bEnableUpdateRateOptimizations=true;
    CitizenMesh->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
    CitizenMesh->ComponentTags.Add(TEXT("VoyagerHumanoid"));
    CitizenMesh->RegisterComponent();CitizenMesh->AddTickPrerequisiteActor(this);
    Parts.Add(CitizenMesh);BodyRoot=CitizenMesh;
    FRandomStream Appearance(Identity.Seed);
    static const FLinearColor UniformTints[]={FLinearColor(.91f,1.f,1.03f),FLinearColor(1.05f,.96f,.86f),
        FLinearColor(.94f,.90f,1.04f),FLinearColor(1.04f,1.05f,1.04f),FLinearColor(.56f,.70f,.86f),FLinearColor(.89f,1.f,.87f)};
    for(int32 I=0;I<CitizenMesh->GetNumMaterials();++I)
        if(UMaterialInterface* Base=CitizenMesh->GetMaterial(I))
        {
            auto* Material=UMaterialInstanceDynamic::Create(Base,this);
            const FString Name=Base->GetName();
            FLinearColor Tint=FLinearColor::White;
            if(Name.EndsWith(TEXT("_Cloth")))Tint=UniformTints[FMath::Clamp(Identity.Role,0,5)]*Appearance.FRandRange(.89f,1.08f);
            else if(Name.EndsWith(TEXT("_Hair")))Tint=FLinearColor(Appearance.FRandRange(.65f,1.f),Appearance.FRandRange(.64f,.93f),Appearance.FRandRange(.61f,.88f));
            else if(Name.EndsWith(TEXT("_Skin")))Tint=FLinearColor(Appearance.FRandRange(.95f,1.03f),Appearance.FRandRange(.94f,1.02f),Appearance.FRandRange(.93f,1.02f));
            Material->SetVectorParameterValue(TEXT("Tint"),Tint);
            if(Name.EndsWith(TEXT("_Eyes")))Material->SetScalarParameterValue(TEXT("Roughness"),.24f);
            CitizenMesh->SetMaterial(I,Material);Materials.Add(Material);
        }
    for(int32 I=0;I<VoyagerCitizenVisual::Count;++I)
    {
        const FString Name=FString::Printf(TEXT("Citizen%sA_Citizen%s_%s"),Variant,Variant,VoyagerCitizenVisual::ClipNames[I]);
        const FString Path=FString::Printf(TEXT("/Game/Characters/Import/%s/Citizen%s/SkeletalMeshes/%s.%s"),Variant,Variant,*Name,*Name);
        UAnimationAsset* Clip=LoadObject<UAnimationAsset>(nullptr,*Path);
        CharacterAnimations.Add(Clip);
        if(!Clip)UE_LOG(LogTemp,Error,TEXT("VOYAGER CHARACTER MISSING ANIMATION %s"),*Path);
    }
    if(CharacterAnimations[VoyagerCitizenVisual::Idle])
        CitizenMesh->PlayAnimation(CharacterAnimations[VoyagerCitizenVisual::Idle],true);
    if(IsSecurityGuard()&&!Trauma.bDisarmed)
    {
        GuardWeapon=NewObject<USceneComponent>(this,TEXT("GuardCarbine"));GuardWeapon->SetupAttachment(VisualRoot);
        GuardWeapon->ComponentTags.Add(TEXT("VoyagerWeapon"));
        GuardWeapon->ComponentTags.Add(TEXT("VoyagerCityCarbine"));
        GuardWeapon->RegisterComponent();Parts.Add(GuardWeapon);
        UMaterialInterface* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_Surface.M_Surface"));
        auto Material=Base?UMaterialInstanceDynamic::Create(Base,this):nullptr;
        if(Material){Material->SetVectorParameterValue(TEXT("Tint"),FLinearColor(.06f,.075f,.09f));Material->SetScalarParameterValue(TEXT("Roughness"),.42f);Materials.Add(Material);}
        auto Part=[&](FVector Position,FVector Size)
        {
            auto MeshPart=NewObject<UStaticMeshComponent>(this);MeshPart->SetupAttachment(GuardWeapon);
            MeshPart->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
            MeshPart->SetRelativeLocation(Position);MeshPart->SetRelativeScale3D(Size/100.f);if(Material)MeshPart->SetMaterial(0,Material);
            MeshPart->SetCollisionEnabled(ECollisionEnabled::NoCollision);MeshPart->SetCanEverAffectNavigation(false);
            MeshPart->RegisterComponent();Parts.Add(MeshPart);
        };
        Part(FVector(10,0,0),FVector(33,6,9));Part(FVector(-15,0,-2),FVector(20,5,11));
        Part(FVector(38,0,1),FVector(30,3,3));Part(FVector(16,0,-10),FVector(7,4,16));
        Part(FVector(12,0,7),FVector(12,4,4));Part(FVector(52,0,1),FVector(5,5,5));
    }
    bVisualsBuilt=true;bDetailsVisible=true;
    InteractionCapsule->SetRelativeScale3D(FVector(Identity.Scale));
    Animate(0.f);
}

void AVoyagerCitizen::Animate(float D)
{
    if(!bVisualsBuilt||!CitizenMesh)return;
    const double Time=SynchronizedTime();
    if(HomeMotion.Active() && IsAlive() && !Pose.bAlarmed && !Pose.bArmed && NearestViewerDistance<4400.f)
    {
        const TCHAR* Variant=Identity.Role==4?TEXT("Guard"):(Identity.Seed%3==0?TEXT("Female"):TEXT("Male"));
        if(HomeVisual.Apply(CitizenMesh,Variant,HomeMotion,float(Time)))
        {
            const double Travel=FMath::Min(Time-HomeMotion.Start,HomeMotion.End-Time);
            const double Ease=FMath::SmoothStep(0.,.52,Travel);
            const double Scale=FMath::Lerp(double(Identity.Scale),1.,Ease);
            VisualRoot->SetWorldScale3D(FVector(Scale));
            VisualRoot->SetWorldLocationAndRotation(FMath::Lerp(Pose.Location,HomeMotion.Anchor,Ease),HomeMotion.Facing);
            if(GuardWeapon&&!GuardWeapon->ComponentHasTag(TEXT("VoyagerDroppedWeapon")))GuardWeapon->SetVisibility(false,true);
            return;
        }
    }
    if(HomeVisual.LastKind)
    {
        HomeVisual.Clear();
        VisualRoot->SetWorldScale3D(FVector(Identity.Scale));
    }
    const float Speed=IsAlive()?float(Pose.Velocity.Size()):0.f;
    const float Extrapolation=IsAlive()?FMath::Clamp(float(Time)-Pose.ServerTime,0.f,.12f):0.f;
    const FVector RenderAt=Pose.Location+Pose.Velocity*Extrapolation;
    if(D<=0.f||FVector::DistSquared(VisualRoot->GetComponentLocation(),RenderAt)>FMath::Square(2000.f))
        VisualRoot->SetWorldLocation(RenderAt);
    else VisualRoot->SetWorldLocation(FMath::VInterpTo(VisualRoot->GetComponentLocation(),RenderAt,D,15.f));
    VisualRoot->SetWorldRotation(D<=0.f?Pose.Rotation.Quaternion():
        FQuat::Slerp(VisualRoot->GetComponentQuat(),Pose.Rotation.Quaternion(),1.f-FMath::Exp(-D*13.f)).GetNormalized());
    if(GuardWeapon&&!GuardWeapon->ComponentHasTag(TEXT("VoyagerDroppedWeapon"))&&
       !GuardWeapon->ComponentHasTag(TEXT("VoyagerSlung")))
    {
        GuardWeapon->SetVisibility(IsAlive(),true);
        // The Aim clip's hands are authored onto this armed placement: see CARBINE_GRIP and
        // CARBINE_FORE in Scripts/bootstrap_voyager_characters.py. Move them together.
        GuardWeapon->SetRelativeLocation(Pose.bArmed?FVector(28,13,133):FVector(-15,0,126));
        GuardWeapon->SetRelativeRotation(Pose.bArmed?FRotator::ZeroRotator:FRotator(-65,90,0));
    }
    const int32 Clip=!IsAlive()?VoyagerCitizenVisual::Death:Pose.bArmed?VoyagerCitizenVisual::Aim:
        Speed>185.f?VoyagerCitizenVisual::Run:Speed>12.f?VoyagerCitizenVisual::Walk:
        Pose.Activity==VoyagerCitizenVisual::TalkActivity?VoyagerCitizenVisual::Talk:VoyagerCitizenVisual::Idle;
    if(!CharacterAnimations.IsValidIndex(Clip)||!CharacterAnimations[Clip])return;
    UAnimSingleNodeInstance* Animation=CitizenMesh->GetSingleNodeInstance();
    if(!Animation)return;
    if(Animation->GetAnimationAsset()!=CharacterAnimations[Clip])
        Animation->SetAnimationAsset(CharacterAnimations[Clip],Clip!=VoyagerCitizenVisual::Death,0.f);
    Animation->SetPlaying(false);
    const float Length=FMath::Max(.01f,Animation->GetLength());
    float Position=0.f;
    if(Clip==VoyagerCitizenVisual::Death)
        Position=FMath::Clamp(float(Time)-DeathTime,0.f,Length);
    else if(Clip==VoyagerCitizenVisual::Walk||Clip==VoyagerCitizenVisual::Run)
    {
        const float Stride=(Clip==VoyagerCitizenVisual::Run?210.f:124.f)*Identity.Scale;
        Position=FMath::Fmod((Pose.GaitDistance+Speed*Extrapolation)/Stride+float(Identity.Seed%101)*.01f,1.f)*Length;
    }
    else
    {
        // A stable tempo and phase per person. When idle outdoors, turn toward
        // nearby activity occasionally. Never steer an aimed weapon or a conversation.
        const double Rate=.88+.015*(Identity.Seed%17);
        Position=float(FMath::Fmod(Time*Rate+double(Identity.Seed%109)*.37,double(Length)));
        if(Clip==VoyagerCitizenVisual::Idle && !Pose.bAlarmed && !IsIndoors() && CrowdTier==0)
        {
            const double Phase=Time*Rate+Identity.Seed%91;
            const double Look=FMath::Max(0.,FMath::Sin(Phase*.69)) * FMath::Sin(Phase*.31);
            const FQuat Glance=Pose.Rotation.Quaternion()*FQuat(FVector::UpVector,Look*.44);
            VisualRoot->SetWorldRotation(FQuat::Slerp(VisualRoot->GetComponentQuat(),Glance,1.-FMath::Exp(-D*11.)).GetNormalized());
        }
    }
    // Authoritative gait distance and death timestamp keep all clients on the
    // same skinned pose without replicating bones or simulating local ragdolls.
    Animation->SetPosition(Position,false);
}
