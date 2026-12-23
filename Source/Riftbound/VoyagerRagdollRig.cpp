#include "VoyagerRagdollRig.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/SphylElem.h"
#include "UObject/StrongObjectPtr.h"

namespace VoyagerRagdoll
{
namespace
{
    // The original glTF physics assets have three disconnected islands:
    // neither half of the pelvis is constrained to the spine. Build a single
    // connected tree using only analytical shapes. No runtime cook or mesh IO.
    enum ELink { Hip, Waist, Chest, Head,
                 UpperL, ForeL, HandL, ThighL, ShinL, FootL,
                 UpperR, ForeR, HandR, ThighR, ShinR, FootR, LinkCount };

    constexpr const TCHAR* Names[LinkCount]={
        TEXT("root"),TEXT("spine03"),TEXT("spine01"),TEXT("head"),
        TEXT("upperarm01_L"),TEXT("lowerarm01_L"),TEXT("wrist_L"),TEXT("upperleg01_L"),TEXT("lowerleg01_L"),TEXT("foot_L"),
        TEXT("upperarm01_R"),TEXT("lowerarm01_R"),TEXT("wrist_R"),TEXT("upperleg01_R"),TEXT("lowerleg01_R"),TEXT("foot_R")
    };

    UPhysicsAsset* Build(USkeletalMesh* Mesh)
    {
        const auto& Ref=Mesh->GetRefSkeleton();
        FTransform Bind[LinkCount];
        FVector P[LinkCount];
        for(int32 I=0;I<LinkCount;++I)
        {
            const int32 Joint=Ref.FindBoneIndex(FName(Names[I]));
            if(Joint==INDEX_NONE)return nullptr;
            Bind[I]=FTransform::Identity;
            for(int32 Bone=Joint;Bone!=INDEX_NONE;Bone=Ref.GetParentIndex(Bone))
                Bind[I]=Bind[I]*Ref.GetRefBonePose()[Bone];
            P[I]=Bind[I].GetTranslation();
            if(Bind[I].ContainsNaN())return nullptr;
        }

        // Component-space coordinates, before the actors' -90 degree yaw.
        // The root joint sits behind the actual hips. Centre the pelvis on
        // the two femurs instead of using the origin of the root bone.
        const FVector HipCenter=(P[ThighL]+P[ThighR])*.5;
        const FVector Up=(P[Head]-HipCenter).GetSafeNormal();
        const FVector Side=(P[UpperR]-P[UpperL]).GetSafeNormal();
        const FVector Front=FVector::RightVector; // glTF +Z imports as UE +Y
        if(Up.IsNearlyZero()||Side.IsNearlyZero()||FVector::Distance(P[Head],HipCenter)<40.)return nullptr;

        UPhysicsAsset* Asset=NewObject<UPhysicsAsset>(GetTransientPackage(),NAME_None,RF_Transient);
        Asset->SkeletalBodySetups.Reserve(LinkCount);
        Asset->ConstraintSetup.Reserve(LinkCount-1);

        auto Capsule=[&](int32 I,FVector Center,FVector Axis,double Radius,double Length,float Kg)
        {
            auto* Body=NewObject<USkeletalBodySetup>(Asset,NAME_None,RF_Transient);
            Body->BoneName=FName(Names[I]);
            Body->PhysicsType=PhysType_Default;
            Body->CollisionTraceFlag=CTF_UseSimpleAsComplex;
            Body->bNeverNeedsCookedCollisionData=true;
            Body->bConsiderForBounds=true;
            Body->DefaultInstance.SetMassOverride(Kg);
            Body->DefaultInstance.LinearDamping=.23f;
            Body->DefaultInstance.AngularDamping=2.65f;
            // The skeletal component applies bone and character scale on spawn.
            const double Scale=FMath::Max(.001,Bind[I].GetScale3D().GetAbsMax());
            FKSphylElem Shape(float(Radius/Scale),float(Length/Scale));
            Shape.Center=Bind[I].InverseTransformPosition(Center);
            Shape.Rotation=FRotationMatrix::MakeFromZ(Bind[I].InverseTransformVectorNoScale(Axis)).Rotator();
            Shape.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
            Body->AggGeom.SphylElems.Add(Shape);
            Asset->SkeletalBodySetups.Add(Body);
        };
        auto Segment=[&](int32 I,int32 End,double R,float Kg)
        {
            const FVector Axis=P[End]-P[I];
            Capsule(I,(P[End]+P[I])*.5,Axis,R,FMath::Max(Axis.Size()-1.65*R,2.),Kg);
        };
        Capsule(Hip,HipCenter+Up*2.,Side,10.6,14.,13.f);
        Capsule(Waist,(P[Waist]+P[Chest])*.5+Front*2.,Up,11.,9.,9.f);
        Capsule(Chest,P[Chest]+Up*3.+Front*4.,Side,12.,16.,16.f);
        Capsule(Head,P[Head]+Up*4.,Up,9.3,4.2,5.f);
        for(int32 A:{int32(UpperL),int32(UpperR)})
        {
            Segment(A,A+1,5.2,2.6f);
            Segment(A+1,A+2,4.6,1.8f);
            const FVector Palm=(P[A+2]-P[A+1]).GetSafeNormal();
            Capsule(A+2,P[A+2]+Palm*7.,Palm,4.,8.,.9f);
            Segment(A+3,A+4,8.,7.8f);
            Segment(A+4,A+5,6.,4.3f);
            Capsule(A+5,P[A+5]+Front*6.-Up*4.,Front,5.,15.,1.35f);
        }
        Asset->UpdateBodySetupIndexMap();
        Asset->UpdateBoundsBodiesArray();
        for(int32 I=0;I<LinkCount;++I)
            for(int32 J=0;J<I;++J)Asset->DisableCollision(I,J);

        // The posed axes follow the character generator's rule: local X
        // points down the long bone, Y towards the anatomical front. Bias
        // the parent frame to centre the natural range of a joint. Elbows
        // flex forward and knees back. The capsule's own rotation does not
        // define the axes used by the constraint.
        auto Link=[&](int32 Child,int32 Parent,FVector Pivot,FVector ChildAxis,FVector ParentAxis,
                      double Bias,float Flex,float Abduct,float Twist)
        {
            auto* Template=NewObject<UPhysicsConstraintTemplate>(Asset,NAME_None,RF_Transient);
            auto& Joint=Template->DefaultInstance;
            Joint.JointName=FName(Names[Child]);
            Joint.ConstraintBone1=FName(Names[Child]);
            Joint.ConstraintBone2=FName(Names[Parent]);
            const FQuat Local=FRotationMatrix::MakeFromXY(ChildAxis,Front).ToQuat();
            const FQuat Base=FRotationMatrix::MakeFromXY(ParentAxis,Front).ToQuat()*
                FQuat(FVector::UpVector,FMath::DegreesToRadians(Bias));
            auto Frame=[&](int32 I,FQuat Axes){
                return FTransform(Bind[I].GetRotation().Inverse()*Axes,Bind[I].InverseTransformPosition(Pivot));
            };
            Joint.SetRefFrame(EConstraintFrame::Frame1,Frame(Child,Local));
            Joint.SetRefFrame(EConstraintFrame::Frame2,Frame(Parent,Base));
            Joint.SetLinearXLimit(LCM_Locked,0.f);
            Joint.SetLinearYLimit(LCM_Locked,0.f);
            Joint.SetLinearZLimit(LCM_Locked,0.f);
            Joint.SetAngularSwing1Limit(ACM_Limited,Flex);
            Joint.SetAngularSwing2Limit(ACM_Limited,Abduct);
            Joint.SetAngularTwistLimit(ACM_Limited,Twist);
            Joint.SetDisableCollision(true);
            Joint.SetProjectionParams(true,.28f,.04f,12.f,65.f);
#if WITH_EDITOR
            Template->SetDefaultProfile(Joint);
#endif
            Asset->ConstraintSetup.Add(Template);
        };
        Link(Waist,Hip,P[Waist],Up,Up,7.,26,19,21);
        Link(Chest,Waist,P[Chest]-Up*6.,Up,Up,4.,22,18,22);
        Link(Head,Chest,P[Head]-Up*9.,Up,Up,3.,40,33,45);
        for(int32 A:{int32(UpperL),int32(UpperR)})
        {
            const FVector Arm=P[A+1]-P[A],Forearm=P[A+2]-P[A+1];
            const FVector Thigh=P[A+4]-P[A+3],Shin=P[A+5]-P[A+4];
            Link(A,Chest,P[A],Arm,-Up,37.,92,82,65);
            Link(A+1,A,P[A+1],Forearm,Arm,67.,69,7,14);
            Link(A+2,A+1,P[A+2],Forearm,Forearm,0.,39,25,33);
            Link(A+3,Hip,P[A+3],Thigh,-Up,37.,60,37,32);
            Link(A+4,A+3,P[A+4],Shin,Thigh,-66.,68,6,10);
            Link(A+5,A+4,P[A+5],-Up,Shin,0.,31,18,18);
        }
        return Asset;
    }
}

UPhysicsAsset* Rig(USkeletalMesh* Mesh)
{
    check(IsInGameThread());
    if(!IsValid(Mesh))return nullptr;
    // Three shipped humanoids, no actor or world retained. A reimport
    // changes the weak key and builds a fresh rig on the next request.
    struct FEntry { TWeakObjectPtr<USkeletalMesh> Model; TStrongObjectPtr<UPhysicsAsset> Asset; };
    static FEntry Cache[3];
    const FName Key=Mesh->GetFName();
    static const FName Guard(TEXT("CitizenGuard")),Female(TEXT("CitizenFemale")),Male(TEXT("CitizenMale"));
    const int32 Index=Key==Guard?0:Key==Female?1:Key==Male?2:INDEX_NONE;
    if(Index==INDEX_NONE)return nullptr;
    auto& Entry=Cache[Index];
    if(Entry.Model.Get()!=Mesh)
    {
        Entry.Model=Mesh;
        Entry.Asset.Reset(Build(Mesh));
        if(!Entry.Asset.IsValid())UE_LOG(LogTemp,Warning,TEXT("Voyager: incompatible skeleton on %s. Using animated fall."),*Mesh->GetName());
    }
    return Entry.Asset.Get();
}
}
