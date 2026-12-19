#include "VoyagerHomeMotion.h"
#include "VoyagerSettlement.h"
#include "VoyagerResidential.h"
#include "RiftVisual.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "livingcity/sim/PlanetaryCity.h"

namespace
{
    using Fixture = lc::HomeFixture;
    const TCHAR* ClipName(uint8 Kind)
    {
        switch (Fixture(Kind))
        {
        case Fixture::Bed: return TEXT("Sleep");
        case Fixture::Seat: case Fixture::Terminal: return TEXT("Sit");
        case Fixture::Fridge: return TEXT("Eat");
        case Fixture::Tap: return TEXT("Drink");
        default: return nullptr;
        }
    }
}

bool FVoyagerHomeMotion::Resting() const
{
    return Fixture(Kind)==Fixture::Seat || Fixture(Kind)==Fixture::Terminal || Fixture(Kind)==Fixture::Bed;
}

bool FVoyagerHomeMotion::Begin(const FVoyagerBuildingInfo& B,int32 Apartment,uint8 FixtureId,uint8 Place,float Now,float Hold)
{
    if (!ClipName(FixtureId) || B.Role!=4 || Apartment<0 || Apartment/8>=B.FloorCount) return false;
    const auto U=VoyagerResidential::Unit(B.Width,B.Depth,Apartment%8);
    const double Wall=(U.MaxX-U.MinX)*.5-10., D=U.MaxY-U.MinY, Sign=U.Index<4?-1.:1.;
    const FVector Along=B.Right*Sign;
    const FVector Door=B.Floor+B.Forward*U.X()+B.Right*U.DoorY()+B.Up*(B.FloorHeight*(Apartment/8));
    Kind=FixtureId; Start=Now;
    FVector Front;
    if (Fixture(Kind)==Fixture::Bed)
    {
        const int32 Side=(Place&1)?1:-1;
        Anchor=Door+B.Forward*(Side*(Wall-56.))+Along*(D-130.)+B.Up*(63.+132.*((Place>>1)&1));
        Front=-Along;
    }
    else if (Resting())
    {
        if (Place==4) // reading sofa
        {
            Anchor=Door+B.Forward*(-Wall+60.)+Along*(493.+(D-760.)*.5);
            Front=B.Forward;
        }
        else
        {
            Anchor=Door+B.Forward*(Wall-69.)+Along*(VoyagerResidential::Table(D)-86.);
            Front=Along;
        }
    }
    else
    {
        // Stand just clear of the galley and leave room to raise the right elbow.
        Anchor=Door+B.Forward*(-Wall+151.)+Along*(Fixture(Kind)==Fixture::Tap?231.:148.);
        Front=-B.Forward;
    }
    Facing=FRotationMatrix::MakeFromXZ(Front,B.Up).Rotator();
    const FVector Right=Facing.Quaternion().GetAxisY();
    Aisle=FVector::DotProduct(Right,Door+Along*(D*.5)-Anchor)>0 ? 1 : -1;
    End=Now+(Resting()?Hold:Fixture(Kind)==Fixture::Fridge?4.f:3.6f);
    return true;
}

float FVoyagerHomeMotion::Sample(float Now) const
{
    const float Age=FMath::Max(0.f,Now-Start);
    if (!Resting()) return Age;
    const bool Bed=Fixture(Kind)==Fixture::Bed;
    const float Entry=Bed?2.f:1.5f;
    const float Remaining=FMath::Max(0.f,End-Now);
    if (Remaining<Entry) return FMath::Min(Age,Remaining);
    return Age<Entry?Age:Entry+FMath::Fmod(Age-Entry,Bed?4.f:3.5f);
}

void FVoyagerHomeMotion::Leave(float Now)
{
    End=FMath::Min(End,Now+(Resting()?FMath::Min(Sample(Now),Fixture(Kind)==Fixture::Bed?2.f:1.5f):0.f));
}

FTransform FVoyagerHomeMotion::View(float Now) const
{
    const FQuat R=Facing.Quaternion();
    FVector Eye, Look;
    if (Fixture(Kind)==Fixture::Bed)
    {
        Eye=FVector(43,170*Aisle,94);
        Look=FVector(-8,0,26);
    }
    else if (Resting())
    {
        const double Raise=1.-FMath::SmoothStep(0.f,1.2f,Sample(Now));
        Eye=FVector(76,181*Aisle,131+Raise*27);
        Look=FVector(8,0,88+Raise*34);
    }
    else
    {
        // Across the worktop, looking down the galley.
        Eye=FVector(52,Aisle*141,164);
        Look=FVector(8,0,133);
    }
    return FTransform(R*FRotationMatrix::MakeFromXZ(Look-Eye,FVector::UpVector).ToQuat(),Anchor+R.RotateVector(Eye));
}

void FVoyagerHomeVisual::Clear()
{
    if (Prop) Prop->SetVisibility(false,true);
    Sequence=nullptr;
    LastKind=0;
}

bool FVoyagerHomeVisual::Apply(USkeletalMeshComponent* Body,const TCHAR* Variant,const FVoyagerHomeMotion& Motion,float Now)
{
    if (!Body || !Motion.Active() || Now>=Motion.End) return false;
    UAnimSingleNodeInstance* Anim=Body->GetSingleNodeInstance();
    if (!Anim) return false;
    if (LastKind!=Motion.Kind)
    {
        Clear();
        LastKind=Motion.Kind;
        const FString Name=FString::Printf(TEXT("Citizen%sA_Citizen%s_%s"),Variant,Variant,ClipName(LastKind));
        const FString Path=FString::Printf(TEXT("/Game/Characters/Import/%s/Citizen%s/SkeletalMeshes/%s.%s"),Variant,Variant,*Name,*Name);
        Sequence=LoadObject<UAnimationAsset>(nullptr,*Path);
        if (Prop)
        {
            Prop->DestroyComponent();
            Prop=nullptr;
        }
        if (!Sequence) UE_LOG(LogTemp,Error,TEXT("VOYAGER HOME missing clip %s"),*Path);
    }
    if (!Sequence) return false;
    if (Anim->GetAnimationAsset()!=Sequence) Anim->SetAnimationAsset(Sequence,false,0.f);
    const float T=Motion.Sample(Now);
    Anim->SetPlaying(false);
    Anim->SetPosition(FMath::Min(T,Anim->GetLength()),false);
    if (Fixture(Motion.Kind)==Fixture::Bed)
    {
        // A soft fabric mask follows the actual head tilt on all three skeletons.
        if (!Prop)
        {
            Prop=RiftVisual::Mesh(Body->GetOwner(),Body,NAME_None,TEXT("Sphere"),FVector::ZeroVector,
                FVector(.08,.18,.073),FLinearColor(.018f,.032f,.052f));
            Prop->SetAbsolute(true,true,true);
        }
        const FVector Eyes=(Body->GetSocketLocation(TEXT("eye_R"))+Body->GetSocketLocation(TEXT("eye_L")))*.5;
        const FVector Across=(Body->GetSocketLocation(TEXT("eye_R"))-Body->GetSocketLocation(TEXT("eye_L"))).GetSafeNormal();
        const FVector Up=(Body->GetSocketLocation(TEXT("head"))-Body->GetSocketLocation(TEXT("neck01"))).GetSafeNormal();
        const FQuat Frame=FRotationMatrix::MakeFromYZ(Across,Up).ToQuat();
        Prop->SetWorldTransform(FTransform(Frame,Eyes+Frame.GetAxisX()*.9,FVector(.092,.183,.077)));
        Prop->SetVisibility(T>.12f);
    }
    else if (!Motion.Resting())
    {
        const bool Drink=Fixture(Motion.Kind)==Fixture::Tap;
        const bool Show=T>.36f && T<(Drink?3.12f:3.55f);
        if (!Prop && Show)
        {
            Prop=RiftVisual::Mesh(Body->GetOwner(),Body,NAME_None,Drink?TEXT("Cylinder"):TEXT("Sphere"),FVector::ZeroVector,
                FVector(.08,.08,.11),Drink?FLinearColor(.16f,.35f,.35f):FLinearColor(.69f,.295f,.065f));
            Prop->SetAbsolute(true,true,true);
            Prop->SetCanEverAffectNavigation(false);
        }
        if (Prop)
        {
            if (Show)
            {
                const FQuat R=Motion.Facing.Quaternion();
                const float Tilt=FMath::SmoothStep(1.16f,1.77f,T)*(1.f-FMath::SmoothStep(2.08f,2.44f,T));
                const FVector Grip=Body->GetSocketLocation(TEXT("finger3-1_R"));
                const FVector At=Grip+R.RotateVector(FVector(Drink?2.0:-1.7,-3.8,Drink?-3.65:-.3));
                Prop->SetWorldTransform(FTransform(R*FQuat(FVector::RightVector,Drink?-.65*double(Tilt):-.4),
                    At,Drink?FVector(.081,.081,.123):FVector(.081,.066,.052)));
            }
            Prop->SetVisibility(Show);
        }
    }
    return true;
}
