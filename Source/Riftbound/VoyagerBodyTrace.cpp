#include "VoyagerBodyTrace.h"
#include "VoyagerWorld.h"
#include "VoyagerBastion.h"
#include "VoyagerCitizen.h"
#include "VoyagerPolice.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "livingcity/world/BodyTrace.h"
#include "livingcity/world/Injury.h"

namespace VoyagerBodyTrace
{
    namespace
    {
        // Joint names match all three imported citizen skeletons. The
        // fallback positions in actor space are for servers without meshes.
        enum EJoint : uint8 { Root, Belly, Chest, Neck, Head, ShoulderL, ElbowL, WristL, PalmL,
            ShoulderR, ElbowR, WristR, PalmR, HipL, KneeL, FootL, HipR, KneeR, FootR, Count };
        struct FJoint { FName Name; uint8 Region; FVector Rest; };
        const FJoint Joints[Count]={
            {TEXT("spine05"),0,{0,0,96}}, {TEXT("spine03"),0,{0,0,113}},
            {TEXT("spine01"),0,{0,0,134}}, {TEXT("neck01"),0,{0,0,154}}, {TEXT("head"),1,{4,0,163}},
            {TEXT("upperarm01_L"),2,{0,-19,143}}, {TEXT("lowerarm01_L"),2,{0,-25,114}},
            {TEXT("wrist_L"),2,{6,-25,89}}, {TEXT("finger3-1_L"),2,{8,-25,78}},
            {TEXT("upperarm01_R"),3,{0,19,143}}, {TEXT("lowerarm01_R"),3,{0,25,114}},
            {TEXT("wrist_R"),3,{6,25,89}}, {TEXT("finger3-1_R"),3,{8,25,78}},
            {TEXT("upperleg01_L"),4,{0,-11,96}}, {TEXT("lowerleg01_L"),4,{3,-12,53}},
            {TEXT("foot_L"),4,{0,-12,9}}, {TEXT("upperleg01_R"),5,{0,11,96}},
            {TEXT("lowerleg01_R"),5,{3,12,53}}, {TEXT("foot_R"),5,{0,12,9}}
        };

        bool Human(AActor* Actor)
        {
            if(!Actor)return false;
            if(auto* Unit=Cast<AVoyagerBastion>(Actor))return !Unit->IsTower();
            if(auto* Officer=Cast<AVoyagerPoliceUnit>(Actor))return !Officer->IsDrone()&&!Officer->IsVehicle();
            return Actor->IsA<AVoyagerCitizen>();
        }
        bool Alive(const AVoyagerCitizen* Actor){return Actor->IsAlive();}
        bool Alive(const AVoyagerPoliceUnit* Actor){return Actor->GetHealth()>0;}
        bool Alive(const AVoyagerBastion* Actor){return Actor->Health>0;}

        struct FShot
        {
            const FVector Start,End;
            const FQuat Frame;
            const double Length,Now;
            const FCollisionQueryParams& Query;
            FHitResult& Out;
            double Best;

            lc::bodytrace::Point Local(const FVector& Position)const
            {
                const FVector P=Frame.UnrotateVector(Position-Start)*10.;
                return {FMath::RoundToInt32(P.X),FMath::RoundToInt32(P.Y),FMath::RoundToInt32(P.Z)};
            }

            template<class T>
            void Check(T* Actor,bool Corpses)
            {
                if(!Human(Actor)||Query.GetIgnoredSourceObjects().Contains(Actor->GetUniqueID()))return;
                const bool Living=Alive(Actor);
                if(Living==Corpses)return;
                const auto& Wound=Actor->Trauma;
                if(Living&&FMath::PointDistToSegmentSquared(Actor->GetActorLocation()+Actor->GetActorUpVector()*85.,Start,End)>FMath::Square(310.))return;
                if(!Living && (!Wound.bFatal||Now-Wound.Time>12.||
                   (Wound.SeverMask&62)==62))return;
                auto* Mesh=Actor->template FindComponentByClass<USkeletalMeshComponent>();
                const bool Skinned=Mesh&&Mesh->IsRegistered()&&Mesh->GetSkinnedAsset()&&Mesh->GetBoneIndex(TEXT("head"))!=INDEX_NONE;
                const bool Physical=!Living&&Skinned&&Mesh->ComponentHasTag(TEXT("VoyagerRagdoll"));
                if(!Living)
                {
                    const FVector Near=Physical?Mesh->GetBoneLocation(TEXT("root")):Actor->GetActorLocation();
                    if(FMath::PointDistToSegmentSquared(Near,Start,End)>FMath::Square(310.))return;
                }
                if(Skinned&&!Physical&&!Mesh->WasRecentlyRendered(.2f)&&!Mesh->IsRunningParallelEvaluation())
                {
                    // Offscreen animation normally sleeps. Refresh only a
                    // candidate for this shot, without advancing its clip.
                    if(!Living)if(auto* Clip=Mesh->GetSingleNodeInstance())
                        Clip->SetPosition(FMath::Clamp(float(Now-Wound.Time),0.f,Clip->GetLength()),false);
                    Mesh->TickAnimation(0.f,false);
                    Mesh->RefreshBoneTransforms();
                }
                const double Scale=Skinned?FMath::Clamp(Mesh->GetComponentScale().GetAbsMax(),.5,1.5):1.;
                FVector Pose[Count];
                for(int32 I=0;I<Count;++I)
                {
                    const auto& Joint=Joints[I];
                    const bool HasBone=Skinned&&Mesh->GetBoneIndex(Joint.Name)!=INDEX_NONE;
                    if(HasBone)Pose[I]=Mesh->GetBoneLocation(Joint.Name);
                    else
                    {
                        const FVector P=Joint.Rest;
                        // A dedicated server may have no rendered skeleton. Use
                        // a grounded profile while crawling so a standing-height
                        // shot still misses. Rendered hosts use the posed bones.
                        FVector LocalAt=Living?P:FVector(-P.Z*.94,P.Y,12.+P.X);
                        if(Living&&Wound.Prone())
                        {
                            const FVector Low(P.Z-96.,P.Y,FMath::Clamp(17.+(P.Z-96.)*.22-P.X,9.,43.));
                            double Weight=FMath::SmoothStep(.08,.60,Now-Wound.DownTime);
                            if(Wound.Reaction==lc::injury::rise)Weight=1.-FMath::SmoothStep(.08,.72,Now-Wound.PhaseTime);
                            LocalAt=FMath::Lerp(P,Low,Weight);
                        }
                        Pose[I]=Actor->GetActorTransform().TransformPosition(LocalAt);
                    }
                }
                const auto Capsule=[&](EJoint Joint,const FVector& A,const FVector& B,int32 Radius)
                {
                    if((Wound.SeverMask&(1<<Joints[Joint].Region))!=0||A.ContainsNaN()||B.ContainsNaN())return;
                    const int32 Entry=lc::bodytrace::intersect(Local(A),Local(B),FMath::RoundToInt(Scale*Radius),
                                                               FMath::FloorToInt(Best*10.));
                    if(Entry<0||Entry*.1>=Best)return;
                    Best=Entry*.1;
                    const FVector Point=Start+Frame.GetAxisX()*Best;
                    const FVector Closest=A.Equals(B)?A:FMath::ClosestPointOnSegment(Point,A,B);
                    const FVector Normal=(Point-Closest).GetSafeNormal(UE_SMALL_NUMBER,-Frame.GetAxisX());
                    UPrimitiveComponent* Component=Skinned?static_cast<UPrimitiveComponent*>(Mesh):
                        Actor->template FindComponentByClass<UPrimitiveComponent>();
                    Out=FHitResult(Actor,Component,Point,Normal);
                    Out.bBlockingHit=true;
                    Out.TraceStart=Start;Out.TraceEnd=End;
                    Out.Time=float(Best/Length);Out.Distance=float(Best);
                    Out.Location=Out.ImpactPoint=Point;
                    Out.Normal=Out.ImpactNormal=Normal;
                    Out.BoneName=Joints[Joint].Name;
                };
                const FVector Up=(Pose[Head]-Pose[Neck]).GetSafeNormal(UE_SMALL_NUMBER,Actor->GetActorUpVector());
                Capsule(Head,Pose[Head],Pose[Head]+Up*(5.*Scale),106);
                if(!(Wound.SeverMask&2))Capsule(Neck,Pose[Neck],Pose[Head],63);
                Capsule(Chest,Pose[Belly],FMath::Lerp(Pose[Chest],Pose[Neck],.38),146);
                Capsule(Root,Pose[Root],Pose[Belly],137);
                for(int32 I=0;I<2;++I)
                {
                    const EJoint Arm=I?ShoulderR:ShoulderL, Elbow=I?ElbowR:ElbowL;
                    const EJoint Wrist=I?WristR:WristL, Palm=I?PalmR:PalmL;
                    const EJoint Hip=I?HipR:HipL, Knee=I?KneeR:KneeL, Ankle=I?FootR:FootL;
                    Capsule(Arm,Pose[Arm],Pose[Elbow],74);
                    Capsule(Elbow,Pose[Elbow],Pose[Wrist],58);
                    Capsule(Wrist,Pose[Wrist],Pose[Palm],49);
                    Capsule(Hip,Pose[Hip],Pose[Knee],91);
                    Capsule(Knee,Pose[Knee],Pose[Ankle],70);
                    const FVector Toe=Skinned?Mesh->GetBoneQuaternion(Joints[Ankle].Name).RotateVector(FVector(0,15.*Scale,0)):
                        Actor->GetActorForwardVector()*15.;
                    Capsule(Ankle,Pose[Ankle],Pose[Ankle]+Toe,65);
                }
            }
        };
    }

    uint8 Part(const FHitResult& Hit)
    {
        for(const auto& Joint:Joints)if(Joint.Name==Hit.BoneName)return Joint.Region;
        return 0;
    }

    bool Trace(UWorld* World,FHitResult& Out,const FVector& Start,const FVector& End,const FCollisionQueryParams& Query,bool IncludeBodies)
    {
        Out=FHitResult(Start,End);
        if(!World||Start.ContainsNaN()||End.ContainsNaN())return false;
        const double Length=FVector::Distance(Start,End);
        if(Length<.001||Length>1000000.)return World->LineTraceSingleByChannel(Out,Start,End,ECC_Visibility,Query);
        // A wide interaction capsule cannot block a gap between limbs. Walk
        // past these capsules to the first wall, prop or non-human target.
        FCollisionQueryParams Solids=Query;
        while(World->LineTraceSingleByChannel(Out,Start,End,ECC_Visibility,Solids))
        {
            if(!Human(Out.GetActor()))break;
            if(Solids.GetIgnoredSourceObjects().Contains(Out.GetActor()->GetUniqueID()))break;
            Solids.AddIgnoredActor(Out.GetActor());
            Out=FHitResult(Start,End);
        }
        const auto* State=World->GetGameState();
        const double Now=State?State->GetServerWorldTimeSeconds():World->GetTimeSeconds();
        const FQuat Frame=FRotationMatrix::MakeFromX(End-Start).ToQuat();
        FShot Shot{Start,End,Frame,Length,Now,Query,Out,Out.bBlockingHit?double(Out.Distance):Length+.001};
        // Include outstretched arms and fallen bodies outside interaction
        // capsules. No per-limb physics objects or persistent collision cost.
        // Resolve gameplay first. A local Chaos pose can only receive a
        // cosmetic follow-up on a ray with no living or interactive target.
        const auto Test=[&](bool Corpses)
        {
            for(TActorIterator<AVoyagerBastion> It(World);It;++It)Shot.Check(*It,Corpses);
            for(TActorIterator<AVoyagerCitizen> It(World);It;++It)Shot.Check(*It,Corpses);
            for(TActorIterator<AVoyagerPoliceUnit> It(World);It;++It)Shot.Check(*It,Corpses);
        };
        Test(false);
        if(IncludeBodies&&(!Out.GetActor()||Out.GetActor()->IsA<AVoyagerWorld>()))Test(true);
        return Out.bBlockingHit;
    }
}
