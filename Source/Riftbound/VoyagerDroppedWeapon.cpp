#include "VoyagerDroppedWeapon.h"
#include "VoyagerTrauma.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace VoyagerDroppedWeapon
{
namespace
{
    const FName Released(TEXT("VoyagerDroppedWeapon"));
    const FName Sling(TEXT("VoyagerSlung"));
    const FName Chest(TEXT("spine02"));

    USceneComponent* Weapon(AActor* Owner)
    {
        if(!IsValid(Owner)||Owner->GetNetMode()==NM_DedicatedServer)return nullptr;
        auto* Rifle=Cast<USceneComponent>(Owner->FindComponentByTag(USceneComponent::StaticClass(),TEXT("VoyagerWeapon")));
        return Rifle&&Rifle->IsRegistered()&&!Rifle->ComponentHasTag(Released)?Rifle:nullptr;
    }

    // Existing non-colliding components stay owned by the NPC. The two
    // traces happen once, then the short drop and rebound are analytical.
    struct FToss
    {
        TWeakObjectPtr<USceneComponent> Rifle;
        FVector Origin,Floor,Up;
        FQuat Start,Rest;
        double Flight=0.,Age=0.;
        bool Grounded=false;

        bool Advance(double Dt)
        {
            auto* Gun=Rifle.Get();
            if(!Gun||!Gun->IsRegistered())return false;
            Age+=Dt;
            if(Age>=15.||(!Grounded&&Age>=Flight))
            {
                Gun->SetVisibility(false,true);
                return false;
            }
            if(Age<Flight)
            {
                const double T=Age/Flight;
                const FVector Point=FMath::Lerp(Origin,Floor,T)+Up*(490.*Age*(Flight-Age));
                Gun->SetWorldLocationAndRotation(Point,FQuat::Slerp(Start,Rest,T));
            }
            else if(Age<Flight+.22)
            {
                const double T=Age-Flight;
                const double Lift=490.*T*(.22-T);
                Gun->SetWorldLocationAndRotation(Floor+Up*Lift,FQuat(Rest.GetAxisX(),.032*Lift)*Rest);
            }
            else if(!Gun->ComponentHasTag(TEXT("VoyagerDroppedRest")))
            {
                Gun->SetWorldLocationAndRotation(Floor,Rest);
                Gun->ComponentTags.Add(TEXT("VoyagerDroppedRest"));
            }
            return true;
        }
    };

    struct FDrops
    {
        TMap<UWorld*,TArray<FToss>> Scenes;
        FDelegateHandle Step,End;
        FDrops()
        {
            Step=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FDrops::Update);
            End=FWorldDelegates::OnWorldCleanup.AddRaw(this,&FDrops::Clear);
        }
        ~FDrops()
        {
            FWorldDelegates::OnWorldPostActorTick.Remove(Step);
            FWorldDelegates::OnWorldCleanup.Remove(End);
        }
        void Clear(UWorld* World,bool,bool){Scenes.Remove(World);}
        void Update(UWorld* World,ELevelTick Mode,float Dt)
        {
            auto* Items=Scenes.Find(World);
            if(!Items||Dt<=0||Mode==LEVELTICK_PauseTick)return;
            for(int32 I=Items->Num()-1;I>=0;--I)
                if(!(*Items)[I].Advance(Dt))Items->RemoveAtSwap(I);
            if(Items->IsEmpty())Scenes.Remove(World);
        }
    };
}

void Drop(AActor* Owner)
{
    auto* Gun=Weapon(Owner);
    if(!Gun||!Owner->GetWorld())return;
    auto* World=Owner->GetWorld();
    Gun->ComponentTags.Add(Released);
    Gun->ComponentTags.Remove(Sling);
    Gun->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
    Gun->SetVisibility(true,true);
    static FDrops Pool;
    auto& Items=Pool.Scenes.FindOrAdd(World);
    if(Items.Num()>=16)
    {
        if(auto* Old=Items[0].Rifle.Get())Old->SetVisibility(false,true);
        Items.RemoveAt(0);
    }
    auto& Shot=Items.AddDefaulted_GetRef();
    Shot.Rifle=Gun;
    Shot.Start=Gun->GetComponentQuat();
    Shot.Origin=Gun->GetComponentLocation();
    Shot.Up=Owner->GetActorUpVector();
    const FVector Right=Owner->GetActorRightVector();
    const FVector Forward=Owner->GetActorForwardVector();
    const auto* Trauma=VoyagerTrauma::Find(Owner);
    const double Side=Trauma&&Trauma->Part==2?-1.:1.;
    FVector Drift=Right*Side*88.+Forward*24.;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerDisarm),false,Owner);
    const FCollisionObjectQueryParams Static(ECC_WorldStatic);
    FHitResult Hit;
    if(World->LineTraceSingleByObjectType(Hit,Shot.Origin,Shot.Origin+Drift,Static,Query))
        Drift*=FMath::Max(0.,double(Hit.Time)-.36);
    const FVector Over=Shot.Origin+Drift;
    Shot.Grounded=World->LineTraceSingleByObjectType(Hit,Over+Shot.Up*15.,Over-Shot.Up*650.,Static,Query)
        &&Hit.ImpactNormal.Dot(Shot.Up)>.42;
    const FVector Normal=Shot.Grounded?Hit.ImpactNormal:Shot.Up;
    const bool Officer=Gun->ComponentHasTag(TEXT("VoyagerOfficerCarbine"));
    Shot.Floor=Shot.Grounded?Hit.ImpactPoint+Normal*(Officer?9.8:3.7):Over-Shot.Up*650.;
    Shot.Rest=FRotationMatrix::MakeFromYX(Normal,Forward+Right*Side*.48).ToQuat();
    const double Height=FMath::Max(0.,(Shot.Origin-Shot.Floor).Dot(Shot.Up));
    Shot.Flight=(64.+FMath::Sqrt(4096.+1960.*Height))/980.;
}

void Stow(AActor* Owner,bool Stowed)
{
    auto* Gun=Weapon(Owner);
    if(!Gun||Gun->ComponentHasTag(Sling)==Stowed)return;
    const auto* Trauma=VoyagerTrauma::Find(Owner);
    if(!Trauma||Trauma->bFatal||Trauma->bDisarmed)return;
    auto* Body=Owner->FindComponentByClass<USkeletalMeshComponent>();
    if(!Body||!Body->GetSkeletalMeshAsset())return;
    const auto& Bones=Body->GetSkeletalMeshAsset()->GetRefSkeleton();
    const int32 Joint=Bones.FindBoneIndex(Chest);
    if(Joint==INDEX_NONE)return;
    FTransform Bind=FTransform::Identity;
    for(int32 I=Joint;I!=INDEX_NONE;I=Bones.GetParentIndex(I))Bind=Bind*Bones.GetRefBonePose()[I];
    const FTransform Shoulder(FRotator(-65,90,0),FVector(-20,-6,129));
    const bool City=Gun->ComponentHasTag(TEXT("VoyagerCityCarbine"));
    if(Stowed)
    {
        Gun->ComponentTags.Add(Sling);
        if(City)Gun->AttachToComponent(Body,FAttachmentTransformRules::KeepRelativeTransform,Chest);
    }
    else
    {
        Gun->ComponentTags.Remove(Sling);
        if(City&&Body->GetAttachParent())
        {
            Gun->AttachToComponent(Body->GetAttachParent(),FAttachmentTransformRules::KeepRelativeTransform);
            Gun->SetRelativeTransform(Shoulder);
            return;
        }
    }
    const bool Aim=!Stowed&&Gun->ComponentHasTag(TEXT("VoyagerOfficerCarbine"));
    const FTransform Position=Aim?FTransform(FVector(28,13,133)):Shoulder;
    Gun->SetRelativeTransform(Position*FTransform(FRotator(0,-90,0)).Inverse()*Bind.Inverse());
}
}
