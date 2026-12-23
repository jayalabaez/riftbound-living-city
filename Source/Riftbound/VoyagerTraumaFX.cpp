#include "VoyagerTraumaFX.h"
#include "VoyagerTrauma.h"
#include "livingcity/world/Injury.h"
#include "VoyagerFragments.h"
#include "VoyagerAirframe.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"

namespace VoyagerTraumaFX
{
int32 Level()
{
    const auto* Value=IConsoleManager::Get().FindConsoleVariable(TEXT("voyager.Gore"));
    return Value?FMath::Clamp(Value->GetInt(),0,2):2;
}

namespace
{
    using namespace VoyagerDeck::Geometry;
    constexpr int32 MaxDrops=192,MaxStains=160,MaxParts=20,MaxBleeds=12;
    // Visible seepage is independent of the server's pulse timer and local FX level.
    constexpr float SeepSeconds=5.1f;
    const FLinearColor Blood(.205f,.0025f,.006f);
    const FLinearColor Marrow(.71f,.49f,.28f);
    const FLinearColor Coal(.035f,.026f,.022f);

    struct FDrop
    {
        FVector At,Velocity,Up,Ground,Normal;
        float Life=0,Size=0;
        bool CanStain=false;
    };
    struct FStain
    {
        FTransform Transform;
        float Life=0,Growth=0;
    };
    struct FSeep
    {
        TWeakObjectPtr<USkeletalMeshComponent> Body;
        FName Socket;
        FVector LocalPoint,LocalDirection,Up,Ground,Normal;
        float Remaining=0.f,Interval=0.f;
        bool Grounded=false;
    };
    struct FPart
    {
        TWeakObjectPtr<UProceduralMeshComponent> View;
        TWeakObjectPtr<USkeletalMeshComponent> Body;
        FName Socket;
        FTransform Offset;
        FVector Position,Velocity,Up,Spin;
        FQuat Rotation;
        double Radius=0;
        float Life=0;
        float ContactTimer=0;
        FVector LastProbe;
        int32 Bounces=0;
        bool Sleeping=false;
    };

    // An irregular shroud around the exposed centre, shared by the joint
    // cap and the matching end of its detached piece. Local +X runs outwards.
    void EndCap(FBuilder& B,double R)
    {
        constexpr int32 N=13;
        for(int32 I=0;I<N;++I)
        {
            auto P=[R](int32 K)
            {
                const double A=K*UE_TWO_PI/N;
                return FVector(2.6+1.4*FMath::Cos(A*5.),R*FMath::Cos(A),R*FMath::Sin(A));
            };
            const FVector A=P(I),C=P(I+1),D(-5.,C.Y*.92,C.Z*.92),E(-5.,A.Y*.92,A.Z*.92);
            B.Face(Teal,E,D,C,A,FVector(0.,A.Y+C.Y,A.Z+C.Z));
            B.Face(Teal,A,C,C*.29,A*.29,FVector::ForwardVector);
            B.Face(Teal,E,D,FVector(-5.,0,0),FVector(-5.,0,0),-FVector::ForwardVector);
        }
        B.Ring(Ivory,{-.5,0,0},4.6,R*.35,R*.24,9);
        B.Ring(Ivory,{4.1,0,0},.25,R*.24,0.,9);
    }

    // Profiles run from the joint to the hand/foot. Reuse the fleet mesh
    // builder so each fragment is just one component with no cooked collision.
    void Fragment(FBuilder& B,int32 Part,bool Helmet,double R,double Half)
    {
        EndCap(B,R);
        for(auto& Batch:B.Parts)
        {
            for(auto& V:Batch.V){V.X=-V.X-Half;V.Y=-V.Y;}
            for(auto& N:Batch.N){N.X=-N.X;N.Y=-N.Y;}
            for(auto& T:Batch.T){T.TangentX.X=-T.TangentX.X;T.TangentX.Y=-T.TangentX.Y;}
        }
        if(Part==0)return; // Only the raw joint when the original surfaces are available.
        auto Ring=[&](EFinish M,double X,double End,double A,double C)
        { B.Ring(M,{X-Half,0,0},End-X,A,C,12); };
        if(Part==1)
        {
            Ring(Teal,0,4,6,6.4);
            Ring(Alloy,4,10,6.8,10.6);
            Ring(Alloy,10,17,10.6,10.1);
            Ring(Charcoal,17,23,10.4,8.5);
            Ring(Charcoal,23,26,8.5,0);
            if(Helmet)
            {
                Ring(Charcoal,3,16,11.5,14.);
                Ring(Brass,16,22,14.,11.5);
                Ring(Charcoal,22,27,11.5,0.);
                B.Block(Charcoal,{0.,0.,11.5},{8,19,5});
                B.Block(Brass,{1.,0.,14.},{2,17,1});
            }
            else
            {
                B.Block(Alloy,{-1.,0.,9.8},{4.,2.4,3.4});
                for(double S:{-1.,1.})
                    B.Block(Charcoal,{1.,3.4*S,9.75},{.75,3.,1.4});
            }
            return;
        }
        const bool Leg=Part>3;
        const double Length=Half*2.;
        Ring(Seat,0,Length*.14,R,R*1.03);
        Ring(Seat,Length*.14,Length*.41,R*1.03,R*.75);
        Ring(Charcoal,Length*.41,Length*.48,R*.79,R*.84);
        Ring(Seat,Length*.48,Length*.63,R*.84,R*.91);
        Ring(Seat,Length*.63,Length*.83,R*.91,R*.56);
        Ring(Charcoal,Length*.83,Length*.90,R*.61,R*.60);
        if(Leg)
        {
            Ring(Charcoal,Length*.9,Length,R*.60,R*.69);
            B.Block(Charcoal,{Half-4.,0.,6.},{10,12,25});
            B.Block(Seat,{Half+1.,0.,6.},{2.4,12.4,25.5});
        }
        else
        {
            Ring(Alloy,Length*.90,Length,R*.57,R*.41);
            for(int32 J=0;J<4;++J)
                B.Beam(Alloy,{Half-2.,J*1.62-2.5,0.},{Half+4.-FMath::Abs(J-1.),J*1.62-2.5,1.6},1.54,1.75);
            B.Beam(Alloy,{Half-5.,-2.,1.},{Half,-4.,2.},2,2);
        }
    }

    UMaterialInstanceDynamic* Tint(UObject* Outer,FLinearColor Color,float Roughness)
    {
        auto* M=RiftVisual::Material(Outer,Color);
        if(M)M->SetScalarParameterValue(TEXT("Roughness"),Roughness);
        return M;
    }

    void CreateView(AActor* Owner,FPart& P,FBuilder& B,FLinearColor Cloth,FLinearColor Skin)
    {
        auto* View=P.View.Get();
        if(!View)
        {
            View=NewObject<UProceduralMeshComponent>(Owner);
            View->SetCanEverAffectNavigation(false);
            View->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            View->SetGenerateOverlapEvents(false);
            View->SetCullDistance(16000.f);
            Owner->AddInstanceComponent(View);
            P.View=View;
        }
        else View->ClearAllMeshSections();
        for(int32 I=0;I<Count;++I)
        {
            auto& G=B.Parts[I];
            if(G.V.IsEmpty())continue;
            View->CreateMeshSection_LinearColor(I,G.V,G.Tri,G.N,G.UV,TArray<FLinearColor>(),G.T,false);
            const FLinearColor Color=I==Teal?Blood:I==Ivory?Marrow:I==Seat?Cloth:
                I==Alloy?Skin:I==Brass?FLinearColor(.82f,.09f,.02f):Coal;
            if(auto* Existing=Cast<UMaterialInstanceDynamic>(View->GetMaterial(I)))
            {
                Existing->SetVectorParameterValue(TEXT("Tint"),Color);
                Existing->SetVectorParameterValue(TEXT("Color"),Color);
            }
            else View->SetMaterial(I,Tint(View,Color,I==Teal?.2f:.66f));
        }
        View->SetWorldLocationAndRotation(P.Position,P.Rotation);
        if(!View->IsRegistered())View->RegisterComponent();
        View->SetVisibility(true);
    }

    struct FPool
    {
        TWeakObjectPtr<UInstancedStaticMeshComponent> Spray,Marks;
        FDrop Drops[MaxDrops];
        FStain Stains[MaxStains];
        FPart Pieces[MaxParts],Wounds[MaxParts];
        FSeep Bleeds[MaxBleeds];
        FVector Origin=FVector::ZeroVector;
        int32 NextDrop=0,NextStain=0,NextPart=0,NextBleed=0;
        float Idle=0;
        FRandomStream Noise{1219};
        FTransform Hide()const{return FTransform(FQuat::Identity,Origin,FVector::ZeroVector);}
        void Init(UWorld* World,FVector At)
        {
            Origin=At;
            auto Batch=[&](const TCHAR* Path,int32 Size,FLinearColor Color)
            {
                auto* Owner=World->GetWorldSettings();
                auto* V=NewObject<UInstancedStaticMeshComponent>(Owner);
                Owner->AddInstanceComponent(V);
                V->SetWorldLocation(At);
                V->SetCanEverAffectNavigation(false);
                V->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                V->SetGenerateOverlapEvents(false);
                V->SetCastShadow(false);
                V->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,Path));
                V->SetMaterial(0,Tint(V,Color,.17f));
                V->SetCullDistances(13500,18000);
                TArray<FTransform> Empty;
                Empty.Init(FTransform(FQuat::Identity,FVector::ZeroVector,FVector::ZeroVector),Size);
                V->AddInstances(Empty,false,false,false);
                V->RegisterComponent();
                return V;
            };
            Spray=Batch(TEXT("/Engine/BasicShapes/Sphere.Sphere"),MaxDrops,Blood);
            Marks=Batch(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"),MaxStains,{.062f,.001f,.003f});
        }
        void Release()
        {
            auto Retire=[](UActorComponent* C)
            {
                if(!C)return;
                if(C->GetOwner())C->GetOwner()->RemoveInstanceComponent(C);
                C->DestroyComponent();
            };
            Retire(Spray.Get());Retire(Marks.Get());
            for(auto& P:Pieces)Retire(P.View.Get());
            for(auto& P:Wounds)Retire(P.View.Get());
        }
        void Stain(FVector Point,FVector Normal,double Radius)
        {
            auto& S=Stains[NextStain];
            NextStain=(NextStain+1)%MaxStains;
            const FQuat Spin(Normal,Noise.FRandRange(-3.14f,3.14f));
            S.Transform=FTransform(Spin*FRotationMatrix::MakeFromZ(Normal).ToQuat(),Point+Normal*Noise.FRandRange(.34f,.52f),
                FVector(Radius*.02,Radius*Noise.FRandRange(.008f,.018f),.001));
            S.Life=16.f;
            S.Growth=0;
        }
        void Burst(FVector At,FVector Dir,FVector Up,FVector Ground,FVector Normal,int32 Number,float Force,bool StainFloor)
        {
            for(int32 I=0;I<Number;++I)
            {
                auto& D=Drops[NextDrop];
                NextDrop=(NextDrop+1)%MaxDrops;
                D.At=At+FVector(Noise.VRand())*2.;
                D.Velocity=(Dir+FVector(Noise.VRand())*(I%5?.42:1.12))*Force*Noise.FRandRange(.27f,1.f)+Up*83.;
                D.Up=Up;D.Ground=Ground;D.Normal=Normal;
                D.Life=Noise.FRandRange(.82f,1.5f);
                D.Size=Noise.FRandRange(.011f,.036f);
                D.CanStain=StainFloor&&I%3==0;
            }
        }

        // Store one wound in the surviving joint frame. A fresh hit on the
        // same joint extends it instead of stacking emitters on automatic fire.
        void Bleed(USkeletalMeshComponent* Mesh,FName Socket,FVector At,FVector Dir,
                   FVector Up,FVector Ground,FVector Normal,bool Grounded)
        {
            if(Socket.IsNone())return;
            int32 Slot=INDEX_NONE;
            for(int32 I=0;I<MaxBleeds;++I)
                if(Bleeds[I].Remaining>0&&Bleeds[I].Body.Get()==Mesh&&Bleeds[I].Socket==Socket)
                {Slot=I;break;}
            if(Slot==INDEX_NONE)
            {
                Slot=NextBleed;
                NextBleed=(NextBleed+1)%MaxBleeds;
            }
            auto& B=Bleeds[Slot];
            const FTransform Frame=Mesh->GetSocketTransform(Socket);
            B.Body=Mesh;B.Socket=Socket;
            B.LocalPoint=Frame.InverseTransformPosition(At);
            B.LocalDirection=Frame.InverseTransformVectorNoScale(Dir);
            B.Up=Up;B.Ground=Ground;B.Normal=Normal;B.Grounded=Grounded;
            B.Remaining=SeepSeconds;B.Interval=.13f;
        }
        void Drip(float Dt)
        {
            for(auto& B:Bleeds)
            {
                if(B.Remaining<=0)continue;
                B.Remaining-=Dt;B.Interval-=Dt;
                if(B.Interval>0||B.Remaining<=0)continue;
                auto* Mesh=B.Body.Get();
                if(!Mesh||!Mesh->IsRegistered()||!Mesh->IsVisible()||!Mesh->GetOwner()||Mesh->GetOwner()->IsHidden())
                {B.Remaining=0;continue;}
                const auto* Trauma=VoyagerTrauma::Find(Mesh->GetOwner());
                if(Trauma&&!Trauma->bFatal&&(!Trauma->Reacting()||
                   Trauma->Reaction==lc::injury::rest||Trauma->Reaction==lc::injury::rise))
                {B.Remaining=0;continue;}
                const FTransform Frame=Mesh->GetSocketTransform(B.Socket);
                if(Frame.GetScale3D().IsNearlyZero()){B.Remaining=0;continue;}
                const FVector Direction=Frame.TransformVectorNoScale(B.LocalDirection);
                const FVector At=Frame.TransformPosition(B.LocalPoint)+Direction*3.;
                // Only use the original contact plane locally. A running NPC
                // can cross steps or leave a balcony before the bleed stops.
                const bool Near=B.Grounded&&FVector::VectorPlaneProject(At-B.Ground,B.Up).SizeSquared()<14400.;
                // Strong at the impact, then single, widely spaced drops.
                const float Strength=FMath::Square(B.Remaining/SeepSeconds);
                Burst(At,Direction,B.Up,Near?B.Ground:At-B.Up*220.,Near?B.Normal:B.Up,
                    Strength>.6f?3:1,55.f+145.f*Strength,Near);
                B.Interval=Noise.FRandRange(.11f,.18f)+.58f*(1.f-Strength);
            }
        }

        void BreakOff(USkeletalMeshComponent* Mesh,int32 Part,FVector Dir,FVector Up,bool Blast,
                      FVector Ground,FVector Normal,bool Grounded)
        {
            static const FName Names[]={NAME_None,TEXT("neck01"),TEXT("upperarm01_L"),TEXT("upperarm01_R"),TEXT("upperleg01_L"),TEXT("upperleg01_R")};
            FName Joint=Names[Part];
            if(Mesh->GetBoneIndex(Joint)==INDEX_NONE)
                Joint=FName(*Joint.ToString().Replace(TEXT("_"),TEXT(".")));
            if(Mesh->GetBoneIndex(Joint)==INDEX_NONE)return;
            const FName Parent=Mesh->GetParentBone(Joint);
            const FVector Start=Mesh->GetSocketLocation(Joint);
            const FVector Side=Mesh->GetOwner()->GetActorRightVector()*(Part%2?1.:-1.);
            const FVector Forward=Mesh->GetOwner()->GetActorForwardVector();
            // Read the posed arm/leg axis before the parent hides the branch.
            // A second impact can strike a body already resting on its side.
            static const FName Ends[]={NAME_None,TEXT("head"),TEXT("wrist_L"),TEXT("wrist_R"),TEXT("foot_L"),TEXT("foot_R")};
            FName End=Ends[Part];
            if(Mesh->GetBoneIndex(End)==INDEX_NONE)End=FName(*End.ToString().Replace(TEXT("_"),TEXT(".")));
            const FVector Fallback=Part==1?Up:Part>3?-Up:(Side*.55-Up*.84).GetSafeNormal();
            const FVector Axis=Part==1?Mesh->GetUpVector():Mesh->GetBoneIndex(End)!=INDEX_NONE?
                (Mesh->GetSocketLocation(End)-Start).GetSafeNormal(UE_SMALL_NUMBER,Fallback):Fallback;
            const FVector Exit=Part==1?Axis:Part>3?(Axis+Side*.2).GetSafeNormal():Side;
            const double R=Part==1?6.9:Part>3?9.8:6.4;
            const double Half=VoyagerFragments::HalfLength(Part);
            auto& P=Pieces[NextPart];
            auto& W=Wounds[NextPart];
            NextPart=(NextPart+1)%MaxParts;
            const bool Helmet=Mesh->GetOwner()->GetClass()->GetName().Contains(TEXT("Bastion"));
            FLinearColor Cloth=Helmet?FLinearColor(.053f,.073f,.091f):FLinearColor(.14f,.18f,.21f);
            const bool Guard=Mesh->GetSkeletalMeshAsset()->GetName().Contains(TEXT("Guard"));
            FLinearColor Skin=Guard?FLinearColor(.18f,.071f,.028f):FLinearColor(.38f,.173f,.083f);
            for(int32 I=0;I<Mesh->GetNumMaterials();++I)
            {
                const auto* Material=Mesh->GetMaterial(I);
                if(!Material)continue;
                FLinearColor Dye;
                if(!Material->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")),Dye))continue;
                const FString Name=Mesh->GetSkeletalMeshAsset()->GetMaterials().IsValidIndex(I)?
                    Mesh->GetSkeletalMeshAsset()->GetMaterials()[I].MaterialSlotName.ToString():FString();
                if(Name.Contains(TEXT("Cloth")))Cloth*=Dye;
                if(Name.Contains(TEXT("Skin")))Skin*=Dye;
            }
            W.Body=Mesh;W.Socket=Parent;W.Position=Start;W.Rotation=FRotationMatrix::MakeFromX(Exit).ToQuat();W.Life=17.f;
            W.Offset=FTransform(W.Rotation,W.Position).GetRelativeTransform(Mesh->GetSocketTransform(Parent));
            P.Body=Mesh;P.Position=Start+Axis*Half;
            if(Grounded)P.Position+=Normal*FMath::Max(0.,R+1.-(P.Position-Ground).Dot(Normal));
            P.Rotation=FRotationMatrix::MakeFromXZ(Axis,Forward).ToQuat();
            P.Up=Up;P.Spin=FVector(Noise.VRand())*Noise.FRandRange(6.f,12.f);
            P.Velocity=(Dir*.5+Exit*.25+FVector(Noise.VRand())*.49)*(Blast?590.:320.)+Up*(Blast?460.:255.);
            P.Radius=Part==1?(Helmet?13.:10.):R;P.Life=13.f;P.Sleeping=false;P.Bounces=0;
            P.LastProbe=P.Position;P.ContactTimer=0;
            FBuilder Cap,Detached;
            EndCap(Cap,R*1.1);Fragment(Detached,0,Helmet,R,Half);
            auto* Host=Mesh->GetWorld()->GetWorldSettings();
            CreateView(Host,W,Cap,Cloth,Skin);
            CreateView(Host,P,Detached,Cloth,Skin);
            if(!VoyagerFragments::Mount(P.View.Get(),Mesh,Part))
            {
                FBuilder Profile;
                Fragment(Profile,Part,Helmet,R,Half);
                CreateView(Host,P,Profile,Cloth,Skin);
            }
            Burst(Start,Exit,Up,Ground,Normal,17,295.f,Grounded);
            Bleed(Mesh,Parent,Start,Exit,Up,Ground,Normal,Grounded);
        }

        void MovePieces(UWorld* World,float Dt)
        {
            for(auto& W:Wounds)
            {
                if(W.Life<=0||!W.View.IsValid())continue;
                W.Life-=Dt;
                if(W.Life<=0||!W.Body.IsValid()||!W.Body->IsRegistered()||!W.Body->IsVisible())
                {
                    W.Life=0;W.View->SetVisibility(false);
                    continue;
                }
                W.View->SetWorldTransform(W.Offset*W.Body->GetSocketTransform(W.Socket));
            }
            for(auto& P:Pieces)
            {
                if(P.Life<=0||!P.View.IsValid())continue;
                P.Life-=Dt;
                if(P.Life<=0){P.View->SetVisibility(false);continue;}
                if(P.Sleeping)continue;
                P.Velocity-=P.Up*980.*Dt;
                P.Position+=P.Velocity*Dt;
                P.Rotation=(FQuat(P.Spin.GetSafeNormal(),P.Spin.Size()*Dt)*P.Rotation).GetNormalized();
                P.ContactTimer-=Dt;
                if(P.ContactTimer<=0)
                {
                    // One swept segment per contact interval, independent of how
                    // many triangles make up the visual. No collision bodies.
                    FHitResult Hit;
                    FCollisionQueryParams Params(SCENE_QUERY_STAT(TraumaPart),false,P.Body.IsValid()?P.Body->GetOwner():nullptr);
                    if(World->LineTraceSingleByChannel(Hit,P.LastProbe,P.Position-P.Up*P.Radius,ECC_WorldStatic,Params))
                    {
                        const FVector N=Hit.ImpactNormal;
                        P.Position=Hit.ImpactPoint+N*(P.Radius+.5);
                        P.Velocity=P.Velocity.MirrorByVector(N)*.33;
                        P.Spin*=.45;
                        if(N.Dot(P.Up)>.45&&(++P.Bounces>=2||P.Velocity.SizeSquared()<900.))
                        {
                            P.Sleeping=true;
                            P.Rotation=FRotationMatrix::MakeFromZX(N,P.Rotation.GetAxisX()).ToQuat();
                            Stain(Hit.ImpactPoint,N,P.Radius*1.55);
                        }
                    }
                    P.LastProbe=P.Position;
                    P.ContactTimer=.043f;
                }
                P.View->SetWorldLocationAndRotation(P.Position,P.Rotation);
            }
        }
        void Step(UWorld* World,float Dt)
        {
            Idle+=Dt;
            MovePieces(World,Dt);
            Drip(Dt);
            bool Dropped=false,Marked=false;
            for(int32 I=0;I<MaxDrops;++I)
            {
                auto& P=Drops[I];
                if(P.Life<=0)continue;
                Dropped=true;
                P.Life-=Dt;
                P.Velocity-=P.Up*980.*Dt;
                P.At+=P.Velocity*Dt;
                const double Above=(P.At-P.Ground).Dot(P.Normal);
                if(Above<=0||P.Life<=0)
                {
                    if(Above<=0&&P.CanStain)Stain(P.At-P.Normal*Above,P.Normal,P.Size*164.);
                    P.Life=0;
                    Spray->UpdateInstanceTransform(I,Hide(),true,false,true);
                    continue;
                }
                const double Length=FMath::Clamp(P.Velocity.Size()/145.,1.,5.)*P.Size;
                const FTransform Shape(FRotationMatrix::MakeFromZ(P.Velocity.GetSafeNormal(UE_SMALL_NUMBER,P.Up)).ToQuat(),P.At,FVector(P.Size,P.Size,Length));
                Spray->UpdateInstanceTransform(I,Shape,true,false,true);
            }
            for(int32 I=0;I<MaxStains;++I)
            {
                auto& S=Stains[I];
                if(S.Life<=0)continue;
                S.Life-=Dt;
                if(S.Growth>=1&&S.Life>1)continue;
                S.Growth=FMath::Min(1.f,S.Growth+Dt*3.f);
                FTransform T=S.Transform;
                T.SetScale3D(T.GetScale3D()*FMath::Clamp(FMath::Min(S.Growth,S.Life),0.f,1.f));
                Marks->UpdateInstanceTransform(I,S.Life>0?T:Hide(),true,false,true);
                Marked=true;
            }
            if(Dropped)Spray->MarkRenderStateDirty();
            if(Marked)Marks->MarkRenderStateDirty();
        }
    };

    struct FLocalEffects
    {
        TMap<const UWorld*,TUniquePtr<FPool>> Pools;
        FDelegateHandle Post,Cleanup;
        FLocalEffects()
        {
            Post=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FLocalEffects::Tick);
            Cleanup=FWorldDelegates::OnWorldCleanup.AddRaw(this,&FLocalEffects::Clear);
        }
        ~FLocalEffects()
        {
            FWorldDelegates::OnWorldPostActorTick.Remove(Post);
            FWorldDelegates::OnWorldCleanup.Remove(Cleanup);
        }
        void Clear(UWorld* World,bool,bool){Pools.Remove(World);}
        void Tick(UWorld* World,ELevelTick,float Dt)
        {
            auto* Entry=Pools.Find(World);
            if(!Entry||Dt<=0)return;
            auto& Pool=**Entry;
            if(Pool.Idle>17.2f||Level()==0||!Pool.Marks.IsValid()||!Pool.Spray.IsValid())
            {
                Pool.Release();
                Pools.Remove(World);
                return;
            }
            Pool.Step(World,FMath::Min(Dt,.08f));
        }
    };
    FLocalEffects& Local()
    {
        static FLocalEffects Effects;
        return Effects;
    }
}

FStats Stats(const UWorld* World)
{
    FStats Out;
    const auto* Entry=Local().Pools.Find(World);
    if(!Entry)return Out;
    const FPool& Pool=**Entry;
    for(const auto& V:Pool.Drops)Out.Drops+=V.Life>0;
    for(const auto& V:Pool.Stains)Out.Stains+=V.Life>0;
    for(const auto& V:Pool.Pieces)Out.Pieces+=V.Life>0;
    for(const auto& V:Pool.Wounds)Out.Wounds+=V.Life>0;
    return Out;
}

void Impact(AActor* Victim,USkeletalMeshComponent* Mesh,FVector Point,FVector Incoming,
            uint8 Part,uint8 SeverMask,bool Fatal,bool Blast)
{
    if(!IsValid(Victim)||Victim->GetNetMode()==NM_DedicatedServer||Point.ContainsNaN())return;
    auto* World=Victim->GetWorld();
    const int32 Quality=Level();
    if(!World||!World->IsGameWorld()||Quality==0)return;
    auto& Entry=Local().Pools.FindOrAdd(World);
    if(Entry&&(Entry->Origin-Point).SizeSquared()>FMath::Square(100000.))
    {
        Entry->Release();
        Entry.Reset();
    }
    if(!Entry){Entry=MakeUnique<FPool>();Entry->Init(World,Point);}
    FPool& Pool=*Entry;
    Pool.Idle=0;
    const FVector Up=Victim->GetActorUpVector();
    const FVector Dir=Incoming.GetSafeNormal(UE_SMALL_NUMBER,Up);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(TraumaGround),false,Victim);
    FHitResult Floor;
    const bool Grounded=World->LineTraceSingleByChannel(Floor,Point+Up*7.,Point-Up*450.,ECC_Visibility,Params)&&Floor.ImpactNormal.Dot(Up)>.35;
    const FVector Ground=Grounded?Floor.ImpactPoint:Point-Up*480.;
    const FVector Normal=Grounded?Floor.ImpactNormal:Up;
    const int32 Number=Quality==1?8:Blast?62:Part==1?42:Fatal?35:18;
    Pool.Burst(Point,Dir,Up,Ground,Normal,Number,Blast?600.f:355.f,Grounded);
    Pool.Burst(Point,-Dir,Up,Ground,Normal,Number/3,190.f,Grounded);
    if(Quality==2)
    {
        FHitResult Wall;
        if(World->LineTraceSingleByChannel(Wall,Point,Point+Dir*280.,ECC_WorldStatic,Params))
            Pool.Stain(Wall.ImpactPoint,Wall.ImpactNormal,Fatal?21.:8.);
        if(Fatal&&Grounded)
        {
            for(int32 I=0;I<9;++I)
            {
                const FVector Offset=FVector::VectorPlaneProject(FVector(Pool.Noise.VRand()),Normal);
                const FVector Bias=FVector::VectorPlaneProject(Dir,Normal)*22.;
                Pool.Stain(Ground+Bias+Offset*I*3.7,Normal,19.-I*1.9);
            }
        }
        if(IsValid(Mesh)&&Mesh->GetOwner()&&Mesh->GetSkeletalMeshAsset())
        {
            if(Fatal&&SeverMask)
            {
                for(int32 I=1;I<=5;++I)if(SeverMask&(1<<I))
                    Pool.BreakOff(Mesh,I,Dir,Up,Blast,Ground,Normal,Grounded);
            }
            else
            {
                FVector Joint=Point;
                const FName Socket=Mesh->FindClosestBone(Point,&Joint,.001f);
                if(!Socket.IsNone()&&FVector::DistSquared(Point,Joint)<2500.)
                    Pool.Bleed(Mesh,Socket,Point,-Dir,Up,Ground,Normal,Grounded);
            }
        }
    }
}
}
