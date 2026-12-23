#include "VoyagerRagdoll.h"
#include "VoyagerRagdollRig.h"
#include "VoyagerTraumaFX.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"

namespace VoyagerRagdoll
{
namespace
{
    // Upper bound on allocated rigs per local world, including sleeping bodies.
    TAutoConsoleVariable<int32> Budget(TEXT("voyager.Ragdolls"),8,TEXT("Local Chaos corpse limit, 0 uses animation. Range 0-12."));
    const FName Tag(TEXT("VoyagerRagdoll"));

    struct FFall
    {
        TWeakObjectPtr<USkeletalMeshComponent> Body;
        FVector Up;
        float Time=0.f,Quiet=0.f,Probe=0.f;
        bool Sleeping=false;
    };
    using FList=TArray<FFall>;

    void Park(USkeletalMeshComponent* Mesh)
    {
        // Stop evaluation before removing the solver bodies. Keep the last
        // blended pose and the socket attachments until normal NPC retirement.
        if(!Mesh||!Mesh->IsRegistered())return;
        Mesh->SetComponentTickEnabled(false);
        Mesh->bNoSkeletonUpdate=true;
        Mesh->SetSimulatePhysics(false);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }

    bool InRange(UWorld* World,FVector At,double Range)
    {
        for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
        {
            const auto* PC=It->Get();
            if(!PC||!PC->IsLocalController())continue;
            const auto* Viewer=PC->GetViewTarget();
            if(Viewer&&FVector::DistSquared(Viewer->GetActorLocation(),At)<Range*Range)return true;
        }
        return false;
    }

    // Running on the game thread immediately before physics, never a tick
    // on every NPC. A sleeping rig needs only a coarse support check.
    struct FScene
    {
        TMap<const UWorld*,FList> Pools;
        FDelegateHandle Pre,Cleanup;
        FScene()
        {
            Pre=FWorldDelegates::OnWorldPreActorTick.AddRaw(this,&FScene::Update);
            Cleanup=FWorldDelegates::OnWorldCleanup.AddRaw(this,&FScene::Clear);
        }
        ~FScene()
        {
            FWorldDelegates::OnWorldPreActorTick.Remove(Pre);
            FWorldDelegates::OnWorldCleanup.Remove(Cleanup);
        }
        void Clear(UWorld* World,bool,bool){Pools.Remove(World);}
        void Update(UWorld* World,ELevelTick TickType,float Dt)
        {
            auto* Items=Pools.Find(World);
            if(!Items||Dt<=0||TickType==LEVELTICK_PauseTick)return;
            for(int32 I=Items->Num()-1;I>=0;--I)
            {
                auto& Move=(*Items)[I];
                auto* Mesh=Move.Body.Get();
                if(!Mesh||!Mesh->IsRegistered()||!IsValid(Mesh->GetOwner()))
                {
                    Items->RemoveAtSwap(I);
                    continue;
                }
                Move.Time+=Dt;
                Move.Probe-=Dt;
                if(Move.Probe<=0)
                {
                    Move.Probe=Move.Sleeping?.42f:.11f;
                    const FVector At=Mesh->GetBoneLocation(TEXT("root"));
                    if(Move.Time>12.f||Items->Num()>FMath::Clamp(Budget.GetValueOnGameThread(),0,12)||
                       !InRange(World,At,14500.)||FVector::DistSquared(At,Mesh->GetOwner()->GetActorLocation())>FMath::Square(7000.))
                    {
                        Park(Mesh);
                        Items->RemoveAtSwap(I);
                        continue;
                    }
                    bool Still=true;
                    if(!Move.Sleeping)
                    {
                        for(auto* BI:Mesh->Bodies)
                        {
                            if(!BI||!BI->IsValidBodyInstance())continue;
                            if(BI->GetUnrealWorldVelocity().SizeSquared()>225.||
                               BI->GetUnrealWorldAngularVelocityInRadians().SizeSquared()>.78)
                            {Still=false;break;}
                        }
                        Move.Quiet=Still?Move.Quiet+.11f:0.f;
                    }
                    if(Move.Sleeping||Move.Quiet>.44f||Move.Time>4.f)
                    {
                        FHitResult Ground;
                        const FCollisionQueryParams Query(SCENE_QUERY_STAT(CorpseSupport),false,Mesh->GetOwner());
                        const bool Supported=World->LineTraceSingleByObjectType(Ground,At+Move.Up*6.,At-Move.Up*40.,
                            FCollisionObjectQueryParams(ECC_WorldStatic),Query);
                        // Never freeze a fast body just because it crossed a ledge.
                        const auto* Hip=Mesh->GetBodyInstance(TEXT("root"));
                        const bool Slow=Still||(Hip&&Hip->GetUnrealWorldVelocity().SizeSquared()<FMath::Square(75.));
                        if(Supported&&!Move.Sleeping&&Slow)
                        {
                            Mesh->PutAllRigidBodiesToSleep();
                            Mesh->SetComponentTickEnabled(false);
                            Mesh->RegisterEndPhysicsTick(false);
                            Move.Sleeping=true;
                        }
                        else if(!Supported&&Move.Sleeping)Wake(Move,Mesh);
                    }
                }
                if(!Move.Sleeping)
                {
                    const FVector Gravity=-Move.Up*980.;
                    for(auto* BI:Mesh->Bodies)
                        if(BI&&BI->IsValidBodyInstance())BI->AddForce(Gravity,true,true);
                }
            }
            if(Items->IsEmpty())Pools.Remove(World);
        }
        static void Wake(FFall& Move,USkeletalMeshComponent* Mesh)
        {
            Move.Sleeping=false;
            Move.Time=Move.Quiet=0.f;
            Move.Probe=.12f;
            Mesh->SetComponentTickEnabled(true);
            Mesh->RegisterEndPhysicsTick(true);
            Mesh->WakeAllRigidBodies();
        }
    };

    FScene& Scene(){static FScene Local;return Local;}

    FBodyInstance* AtBone(USkeletalMeshComponent* Mesh,FName Bone)
    {
        auto* BI=Mesh->GetBodyInstance(Bone);
        return BI&&BI->IsValidBodyInstance()?BI:nullptr;
    }
    void Launch(USkeletalMeshComponent* Mesh,FVector Up,FVector Dir,double Strength)
    {
        const FVector Fallback=FVector::VectorPlaneProject(Mesh->GetRightVector(),Up).GetSafeNormal();
        const FVector Away=FVector::VectorPlaneProject(Dir,Up).GetSafeNormal(UE_SMALL_NUMBER,Fallback);
        const FVector Velocity=(Away*665.+Up*(420.+145.*FMath::Max(0.,Dir.Dot(Up))))*Strength;
        // Rotating only the chest loses almost all its momentum as the joints
        // pull it back. Start every link in the same rotating velocity field.
        const auto* Hips=AtBone(Mesh,TEXT("root"));
        if(!Hips)return;
        const FVector Pivot=Hips->GetCOMPosition();
        const FVector Spin=Up.Cross(Away)*(3.45*Strength);
        for(auto* BI:Mesh->Bodies)if(BI&&BI->IsValidBodyInstance())
        {
            const FVector Radius=(BI->GetCOMPosition()-Pivot).GetClampedToMaxSize(115.);
            BI->SetLinearVelocity(Velocity+Spin.Cross(Radius),true);
            BI->SetAngularVelocityInRadians(Spin,true);
        }
    }

    void Strike(USkeletalMeshComponent* Mesh,FVector Up,FVector Contact,FVector Dir,uint8 Part,bool Blast,bool First)
    {
        if(Blast){Launch(Mesh,Up,Dir,First?1.:.72);return;}
        // A bleed-out buckles at the hips without the force of another shot.
        if(Dir.IsNearlyZero())
        {
            if(auto* Hips=AtBone(Mesh,TEXT("root")))Hips->SetLinearVelocity(-Up*92.-Mesh->GetRightVector()*33.,true);
            if(auto* Chest=AtBone(Mesh,TEXT("spine01")))Chest->SetLinearVelocity(Mesh->GetRightVector()*53.,true);
            return;
        }
        const bool Removed=Part>0&&VoyagerTraumaFX::Level()>=2;
        const bool Lower=Part>=4;
        const FName Parent=Lower?FName(TEXT("root")):FName(TEXT("spine01"));
        // On a sever the impulse transfers at the remaining joint. On intact
        // limbs choose the closest actual body and hit off-centre for torque.
        FBodyInstance* Target=AtBone(Mesh,Parent);
        if(!Removed)
        {
            double Best=DBL_MAX;
            for(auto* BI:Mesh->Bodies)if(BI&&BI->IsValidBodyInstance())
            {
                const double D=FVector::DistSquared(BI->GetCOMPosition(),Contact);
                if(D<Best){Target=BI;Best=D;}
            }
        }
        if(!Target)return;
        const FVector Center=Target->GetCOMPosition();
        const FVector Arm=(Contact-Center).GetClampedToMaxSize(Lower?15.:12.);
        const double Power=FMath::Clamp(double(Target->GetBodyMass()),2.,12.)*(First?315.:150.);
        Target->AddImpulseAtPosition((Dir+Up*.13)*Power,Center+Arm);
        // Encourage the unsupported side to fold on knee and hip hits.
        if(First&&Lower)if(auto* Hip=AtBone(Mesh,TEXT("root")))Hip->SetLinearVelocity(-Up*98.,true);
    }
}

int32 Active(const UWorld* World)
{
    const auto* List=Scene().Pools.Find(World);
    if(!List)return 0;
    int32 Count=0;
    for(const auto& M:*List)if(!M.Sleeping&&M.Body.IsValid())++Count;
    return Count;
}

bool Fall(USkeletalMeshComponent* Mesh,FVector Contact,FVector Incoming,uint8 Part,bool Blast,float Age)
{
    UWorld* World=Mesh->GetWorld();
    auto* Owner=Mesh->GetOwner();
    if(!World||!Owner||!World->GetPhysicsScene()||!Mesh->GetSkeletalMeshAsset())return false;
    if(Mesh->ComponentHasTag(Tag))
    {
        if(auto* List=Scene().Pools.Find(World))for(auto& M:*List)if(M.Body.Get()==Mesh)
        {
            FScene::Wake(M,Mesh);
            Strike(Mesh,M.Up,Contact,Incoming,Part,Blast,false);
            break;
        }
        return true;
    }
    const int32 Cap=FMath::Clamp(Budget.GetValueOnGameThread(),0,12);
    if(!Cap||Age>1.f||!InRange(World,Owner->GetActorLocation(),11500.))return false;
    auto* Asset=Rig(Mesh->GetSkeletalMeshAsset());
    if(!Asset)return false;
    auto& List=Scene().Pools.FindOrAdd(World);
    List.RemoveAll([](const FFall& M){return !M.Body.IsValid();});
    if(List.Num()>=Cap)
    {
        const int32 Available=List.IndexOfByPredicate([](const FFall& M){return M.Sleeping;});
        if(Available==INDEX_NONE)return false;
        Park(List[Available].Body.Get());
        List.RemoveAtSwap(Available);
    }
    const FVector Up=Owner->GetActorUpVector();
    Mesh->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
    Mesh->SetComponentTickEnabled(true);
    Mesh->SetComponentTickInterval(0.f);
    Mesh->bEnableUpdateRateOptimizations=false;
    Mesh->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Mesh->bPauseAnims=true;
    Mesh->SetEnableGravity(false);
    Mesh->SetCollisionObjectType(ECC_PhysicsBody);
    Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
    Mesh->SetCollisionResponseToChannel(ECC_WorldStatic,ECR_Block);
    // SetPhysicsAsset refreshes the pose once before creating its bodies.
    // Preserve a crawling or treating pose for this final sample.
    Mesh->ComponentTags.AddUnique(TEXT("VoyagerWoundTransfer"));
    Mesh->SetPhysicsAsset(Asset);
    Mesh->ComponentTags.Remove(TEXT("VoyagerWoundTransfer"));
    Mesh->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    Mesh->SetSimulatePhysics(true);
    Mesh->SetEnableGravity(false);
    if(Mesh->Bodies.Num()!=16||Mesh->Constraints.Num()!=15||!Mesh->IsSimulatingPhysics())
    {
        UE_LOG(LogTemp,Warning,TEXT("Voyager: could not activate ragdoll for %s (%d shapes, %d joints)"),
            *Owner->GetName(),Mesh->Bodies.Num(),Mesh->Constraints.Num());
        Mesh->SetSimulatePhysics(false);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->bPauseAnims=false;
        Mesh->AttachToComponent(Owner->GetRootComponent(),FAttachmentTransformRules::KeepWorldTransform);
        return false;
    }
    for(auto* BI:Mesh->Bodies)if(BI&&BI->IsValidBodyInstance())
    {
        BI->SetMaxAngularVelocityInRadians(18.f,false);
        BI->SetMaxDepenetrationVelocity(260.f);
    }
    Mesh->ComponentTags.AddUnique(Tag);
    auto& Move=List.AddDefaulted_GetRef();
    Move.Body=Mesh;
    Move.Up=Up;
    FScene::Wake(Move,Mesh);
    Strike(Mesh,Up,Contact,Incoming,Part,Blast,true);
    return true;
}

void Shockwave(UWorld* World,FVector Origin,float Radius)
{
    // The detonation multicast also reaches old bodies. Use current solver
    // positions only for cosmetic motion. Fresh kills already got a launch.
    auto* Items=Scene().Pools.Find(World);
    if(!Items)return;
    for(auto& Move:*Items)
    {
        auto* Mesh=Move.Body.Get();
        if(!Mesh||Move.Time<.12f)continue;
        const FVector At=Mesh->GetBoneLocation(TEXT("spine03"));
        const double D=FVector::Dist(At,Origin);
        if(D>=Radius)continue;
        FHitResult Wall;
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(CorpseBlast),false,Mesh->GetOwner());
        if(World->LineTraceSingleByObjectType(Wall,Origin,At,FCollisionObjectQueryParams(ECC_WorldStatic),Query))continue;
        FScene::Wake(Move,Mesh);
        Launch(Mesh,Move.Up,(At-Origin).GetSafeNormal(),1.-D/Radius);
    }
}
}
