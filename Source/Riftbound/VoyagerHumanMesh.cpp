#include "VoyagerHumanMesh.h"
#include "VoyagerTrauma.h"
#include "VoyagerGuardKit.h"
#include "VoyagerArsenal.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "livingcity/world/Injury.h"

namespace
{
    constexpr int32 Limit=80;
    enum {Fall,Crawl,ProneAid,Aid,ProneIdle,ArmAid,Clips};
    struct FTrack
    {
        int32 Frames=0;
        float Duration=0;
        TArray<float> Data;
    };
    struct FMotion
    {
        int32 Count=0;
        FName Joint[Limit];
        FTrack Models[3][Clips];
        bool Load()
        {
            TArray<uint8> Bytes;
            if(!FFileHelper::LoadFileToArray(Bytes,*(FPaths::ProjectContentDir()/TEXT("CityData/wounded_motion.bin")))||
                Bytes.Num()<16||Bytes.Num()>2000000)return false;
            FMemoryReader Read(Bytes);
            int32 Magic=0,N=0,C=0;
            Read<<Magic<<N<<C<<Count;
            if(Magic!=0x31444e57||N!=3||C!=Clips||Count<=0||Count>Limit)return false;
            for(int32 I=0;I<Count;++I)
            {
                ANSICHAR Name[33]={};
                Read.Serialize(Name,32);
                if(Read.IsError()||!*Name)return false;
                Joint[I]=FName(ANSI_TO_TCHAR(Name));
            }
            for(auto& Model:Models)for(auto& Track:Model)
            {
                Read<<Track.Frames<<Track.Duration;
                if(Read.IsError()||Track.Frames<2||Track.Frames>200||!(Track.Duration>.1f&&Track.Duration<8.f))return false;
                Track.Data.SetNumUninitialized(Track.Frames*(3+Count*4));
                Read.Serialize(Track.Data.GetData(),Track.Data.Num()*sizeof(float));
                if(Read.IsError())return false;
                for(float V:Track.Data)if(!FMath::IsFinite(V))return false;
            }
            return Read.AtEnd()&&Joint[0]==TEXT("root");
        }
        FMotion()
        {
            if(!Load())
            {
                Count=0;
                UE_LOG(LogTemp,Error,TEXT("Invalid Voyager wounded motion data. Rebuild with bake_voyager_wounded.py."));
            }
        }
    };

    struct FSample
    {
        const float *A,*B;
        float T;
        FSample(const FMotion& Set,int32 Model,int32 Index,double Time,bool Loop=true)
        {
            const auto& Clip=Set.Models[Model][Index];
            double Weight=FMath::Max(0.,Time)/Clip.Duration;
            Weight=Loop?FMath::Frac(Weight):FMath::Min(Weight,1.);
            const double Frame=Weight*(Clip.Frames-1);
            const int32 I=FMath::Min(Clip.Frames-2,FMath::FloorToInt(Frame));
            T=float(Frame-I);
            const int32 Step=3+Set.Count*4;
            A=Clip.Data.GetData()+I*Step;
            B=A+Step;
        }
        FVector Root()const{return FMath::Lerp(FVector(A[0],A[1],A[2]),FVector(B[0],B[1],B[2]),double(T));}
        FQuat Rotation(int32 I)const
        {
            const int32 J=3+I*4;
            return FQuat::Slerp(FQuat(A[J],A[J+1],A[J+2],A[J+3]),FQuat(B[J],B[J+1],B[J+2],B[J+3]),T);
        }
    };
    struct FBinding
    {
        TWeakObjectPtr<USkeletalMesh> Model;
        int32 Map[2][Limit]={};
        bool Valid=false;
        void Bind(const FMotion& Set,USkeletalMesh* Asset)
        {
            Model=Asset;
            Valid=false;
            const auto& Ref=Asset->GetRefSkeleton();
            if(Ref.GetNum()>Limit)return;
            for(auto& Side:Map)for(auto& Key:Side)Key=INDEX_NONE;
            for(int32 I=0;I<Set.Count;++I)
            {
                FString Name=Set.Joint[I].ToString();
                if(Name.EndsWith(TEXT("_L")))Name[Name.Len()-1]='R';
                else if(Name.EndsWith(TEXT("_R")))Name[Name.Len()-1]='L';
                const int32 J=Ref.FindBoneIndex(Set.Joint[I]);
                const int32 Other=Ref.FindBoneIndex(FName(*Name));
                if(J==INDEX_NONE||Other==INDEX_NONE)
                {
                    UE_LOG(LogTemp,Error,TEXT("Missing wound joint %s in %s"),*Name,*Asset->GetName());
                    return;
                }
                Map[0][J]=I;
                Map[1][Other]=I;
            }
            Valid=true;
        }
    };
}

void UVoyagerHumanMesh::FinalizeBoneTransform()
{
    // The animation worker has handed this buffer back to the game thread.
    // Finish before Super flips buffers so traces and socket props see it too.
    if(IsInGameThread()&&!IsSimulatingPhysics()&&GetSkeletalMeshAsset())
    {
        const auto* Hit=VoyagerTrauma::Find(GetOwner());
        if(Hit&&Hit->Reaction&&(!Hit->bFatal||ComponentHasTag(TEXT("VoyagerWoundTransfer")))&&
           (Hit->DownTime>0.f||Hit->Reaction==lc::injury::pressure))ApplyWound(*Hit);
        else if(bWeaponReady&&(!Hit||(!Hit->bFatal&&!Hit->bDisarmed&&!Hit->Reacting())))ApplyWeaponPose();
        else if(Attention.Active&&!bWeaponReady&&Hit&&!Hit->bFatal&&!Hit->Responding())
            Attention.Apply(*GetSkeletalMeshAsset(),GetEditableComponentSpaceTransforms());
    }
    Super::FinalizeBoneTransform();
}

void UVoyagerHumanMesh::PresentAttention(float Delta,double Time,uint32 Seed,bool Talking,bool Walking,
                                        const APawn* Partner,float ReplyRemaining,int32 ReplyCharacters,float SpeechOpening)
{
    // Keep all directions in the mesh's radial frame. An observer without
    // a local conversation partner follows the replicated body heading.
    const FVector Target=Partner?GetComponentTransform().InverseTransformPosition(Partner->GetPawnViewLocation()):FVector::ZeroVector;
    Attention.Sample(Delta,Time,Seed,Talking,Walking,Target,ReplyRemaining,ReplyCharacters,SpeechOpening);
}

void UVoyagerHumanMesh::BindWeapon(USceneComponent* Gun,const FTransform& ChestSpace,uint8 Kind)
{
    IntoChest=ChestSpace;
    CarriedWeapon=Gun;
    WeaponKind=Kind;
    PresentWeapon();
}

void UVoyagerHumanMesh::PresentWeapon()
{
    bWeaponReady=false;
    auto* Gun=CarriedWeapon.Get();
    if(!Gun)return;
    const AActor* Host=GetOwner();
    const auto Kind=VoyagerArsenal::Weapon(Host);
    if(uint8(Kind)!=WeaponKind)
    {
        VoyagerGuardKit::Reskin(Gun,Kind);
        WeaponKind=uint8(Kind);
    }
    if(Gun->GetAttachParent()!=this||Gun->ComponentHasTag(TEXT("VoyagerSlung")))return;
    ReloadFraction=VoyagerArsenal::Reload(Host);
    bWeaponReady=VoyagerArsenal::Ready(Host)||ReloadFraction>=0.f;
    const bool Low=bWeaponReady&&VoyagerArsenal::Moving(Host);
    FTransform Pose(FRotator(-65,90,0),FVector(-20,-6,129));
    if(bWeaponReady)
    {
        // A low carry while advancing, then tip the receiver in towards the
        // support hand for the entire magazine change, even during a run.
        const double T=ReloadFraction;
        const double Tilt=FMath::SmoothStep(0.,.23,T)*(1.-FMath::SmoothStep(.78,1.,T));
        const FVector Start=Low?FVector(24,14,128):FVector(28,13,133);
        Pose=FTransform(FRotator(FMath::Lerp(Low?7.:0.,17.,Tilt),-22.*Tilt,32.*Tilt),
                        FMath::Lerp(Start,FVector(20,16,125),Tilt));
    }
    const FTransform Local=Pose*IntoChest;
    if(!Gun->GetRelativeTransform().Equals(Local))Gun->SetRelativeTransform(Local);
}

namespace
{
    // All three guard roles share the CitizenGuard bind rig. Cache its
    // parent chains once, including the twist joints and every finger.
    struct FGuardRig
    {
        TWeakObjectPtr<USkeletalMesh> Asset;
        int32 Chest=INDEX_NONE,Arm[2][3]{};
        int8 Segment[Limit]{};
        FQuat Neutral[4];
        bool Valid=false;

        void Bind(USkeletalMesh* Mesh)
        {
            Asset=Mesh;
            Valid=false;
            const auto& Ref=Mesh->GetRefSkeleton();
            Chest=Ref.FindBoneIndex(TEXT("spine02"));
            if(Chest==INDEX_NONE||Ref.GetNum()>Limit)return;
            FTransform Rest[Limit];
            for(int32 I=0;I<Ref.GetNum();++I)
            {
                const int32 Parent=Ref.GetParentIndex(I);
                Rest[I]=Ref.GetRefBonePose()[I];
                if(Parent!=INDEX_NONE)Rest[I]=Rest[I]*Rest[Parent];
                Segment[I]=-1;
            }
            const FName Names[2][3]={
                {TEXT("upperarm01_R"),TEXT("lowerarm01_R"),TEXT("wrist_R")},
                {TEXT("upperarm01_L"),TEXT("lowerarm01_L"),TEXT("wrist_L")}};
            for(int32 S=0;S<2;++S)
            {
                for(int32 J=0;J<3;++J)
                {
                    Arm[S][J]=Ref.FindBoneIndex(Names[S][J]);
                    if(Arm[S][J]==INDEX_NONE)return;
                }
                for(int32 J=0;J<2;++J)
                {
                    const int32 Key=S*2+J,Index=Arm[S][J];
                    Segment[Index]=int8(Key);
                    const FVector Axis=Rest[Arm[S][J+1]].GetLocation()-Rest[Index].GetLocation();
                    const auto Basis=FRotationMatrix::MakeFromXY(Axis,FVector::RightVector).ToQuat();
                    Neutral[Key]=Basis.Inverse()*Rest[Index].GetRotation();
                }
            }
            for(int32 I=0;I<Ref.GetNum();++I)
                if(Segment[I]<0&&Ref.GetParentIndex(I)!=INDEX_NONE)Segment[I]=Segment[Ref.GetParentIndex(I)];
            Valid=true;
        }
    };
}

void UVoyagerHumanMesh::ApplyWeaponPose()
{
    auto* Gun=CarriedWeapon.Get();
    if(!Gun||Gun->GetAttachParent()!=this)return;
    static FGuardRig Rig;
    auto* GuardModel=GetSkeletalMeshAsset();
    if(Rig.Asset.Get()!=GuardModel)Rig.Bind(GuardModel);
    auto& Out=GetEditableComponentSpaceTransforms();
    if(!Rig.Valid||Out.Num()!=GuardModel->GetRefSkeleton().GetNum())return;
    const FTransform Torso=IntoChest*Out[Rig.Chest];
    const FTransform Weapon=Gun->GetRelativeTransform()*Out[Rig.Chest];
    const auto Kind=EVoyagerItem(WeaponKind);
    const bool Pistol=Kind==EVoyagerItem::Pistol;
    FTransform Delta[4];
    for(int32 S=0;S<2;++S)
    {
        // Targets and elbow poles match arm_reach in bootstrap_voyager_characters.py.
        const auto* Chain=Rig.Arm[S];
        const FVector Shoulder=Out[Chain[0]].GetLocation();
        const FVector Elbow=Out[Chain[1]].GetLocation();
        const FVector Wrist=Out[Chain[2]].GetLocation();
        const FVector Support=Pistol?FVector(12,-6,-8):FVector(17,-5,-8);
        FVector Target=Weapon.TransformPosition(S?Support:FVector(9,.5,-4));
        if(S&&ReloadFraction>=0.f)
        {
            // Reach to belt, insert the cell, then return to the handguard.
            const double T=ReloadFraction;
            const FVector Belt=Torso.TransformPosition({15,-21,103});
            const double Well=Kind==EVoyagerItem::Sniper?8.:Pistol?15.:22.;
            const FVector Cell=Weapon.TransformPosition({Well-6.,-6.,-16.});
            Target=FMath::Lerp(Target,Belt,FMath::SmoothStep(.05,.35,T));
            Target=FMath::Lerp(Target,Cell,FMath::SmoothStep(.36,.65,T));
            Target=FMath::Lerp(Target,Weapon.TransformPosition(Support),FMath::SmoothStep(.71,.93,T));
        }
        const double A=(Elbow-Shoulder).Size(),B=(Wrist-Elbow).Size();
        const FVector Direction=(Target-Shoulder).GetSafeNormal();
        if(A<1.||B<1.||Direction.IsNearlyZero())return;
        const double D=FMath::Clamp((Target-Shoulder).Size(),FMath::Abs(A-B)+.1,A+B-.1);
        const double Along=(A*A-B*B+D*D)/(2.*D);
        const FVector Pole=Torso.TransformVectorNoScale(S?FVector(.05,-.35,-1.):FVector(-.25,.7,-1.));
        const FVector Outward=FVector::VectorPlaneProject(Pole,Direction).GetSafeNormal();
        const FVector Bend=Shoulder+Direction*Along+Outward*FMath::Sqrt(FMath::Max(0.,A*A-Along*Along));
        const FVector Upper=Bend-Shoulder,Fore=Shoulder+Direction*D-Bend;
        if(Outward.IsNearlyZero())return;
        for(int32 J=0;J<2;++J)
        {
            const auto& Old=Out[Chain[J]];
            const int32 Key=S*2+J;
            const auto Basis=FRotationMatrix::MakeFromXY(J?Fore:Upper,J?-Upper:Fore).ToQuat();
            const FQuat Q=Basis*Rig.Neutral[Key]*Old.GetRotation().Inverse();
            Delta[Key]=FTransform(Q,(J?Bend:Shoulder)-Q.RotateVector(Old.GetLocation()));
        }
    }
    for(int32 I=0;I<Out.Num();++I)
        if(Rig.Segment[I]>=0)Out[I]=Out[I]*Delta[Rig.Segment[I]];
}

void UVoyagerHumanMesh::ApplyWound(const FVoyagerTrauma& Hit)
{
    namespace I=lc::injury;
    static const FMotion Set;
    if(!Set.Count)return;
    auto* Asset=GetSkeletalMeshAsset();
    const FName Name=Asset->GetFName();
    const int32 Model=Name==TEXT("CitizenMale")?1:Name==TEXT("CitizenFemale")?2:0;
    static FBinding Bindings[3];
    auto& Bones=Bindings[Model];
    if(Bones.Model.Get()!=Asset)Bones.Bind(Set,Asset);
    auto& Output=GetEditableComponentSpaceTransforms();
    const auto& Ref=Asset->GetRefSkeleton();
    if(!Bones.Valid||Output.Num()!=Ref.GetNum())return;
    const auto* GS=GetWorld()->GetGameState();
    const double Now=GS?GS->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();
    const double Age=FMath::Max(0.,Now-Hit.PhaseTime);
    const bool Down=Hit.DownTime>0.f;
    const bool Mirror=Down?Hit.LowerSide==lc::trauma::right_leg:Hit.Part==lc::trauma::right_arm;
    int32 Clip=ProneIdle;
    double Time=Age,Alpha=1.;
    if(Hit.Reaction==I::fall){Clip=Fall;Alpha=FMath::SmoothStep(0.,.12,Age);}
    else if(Hit.Reaction==I::rise)
    {
        Clip=Fall;
        Time=.65*FMath::Clamp(1.-Age/.8,0.,1.);
        Alpha=1.-FMath::SmoothStep(.62,.8,Age);
    }
    else if(Hit.Reaction==I::crawl)Clip=Crawl;
    else if(Hit.Reaction==I::pressure)
    {
        Clip=Down?ProneAid:I::arm(Hit.Part)?ArmAid:Aid;
        if(!Down)Alpha=FMath::SmoothStep(0.,.24,Age);
    }
    const FSample Sample(Set,Model,Clip,Time,Clip!=Fall);
    // Ease into the alternating arm pulls and back to a braced position
    // before treating the leg or reversing the descent.
    const FSample Brace(Set,Model,ProneIdle,0.);
    const double Mix=Down&&Clip!=Fall&&Clip!=ProneIdle?FMath::SmoothStep(0.,.18,Age):1.;
    // Convert current animated transforms before overwriting their parents.
    FTransform Local[Limit];
    for(int32 J=0;J<Ref.GetNum();++J)
    {
        const int32 Parent=Ref.GetParentIndex(J);
        Local[J]=Parent==INDEX_NONE?Output[J]:Output[J].GetRelativeTransform(Output[Parent]);
    }
    for(int32 J=0;J<Ref.GetNum();++J)
    {
        const int32 Key=Bones.Map[Mirror?1:0][J],Parent=Ref.GetParentIndex(J);
        auto& Transform=Local[J];
        if(Key!=INDEX_NONE)
        {
            FQuat Q=Sample.Rotation(Key);
            if(Mix<1.)Q=FQuat::Slerp(Brace.Rotation(Key),Q,Mix);
            if(Mirror){Q.Y=-Q.Y;Q.Z=-Q.Z;}
            Transform.SetRotation(FQuat::Slerp(Transform.GetRotation(),Q,Alpha));
            if(Key==0)
            {
                FVector Root=Sample.Root();
                if(Mix<1.)Root=FMath::Lerp(Brace.Root(),Root,Mix);
                if(Mirror)Root.X=-Root.X;
                Transform.SetTranslation(FMath::Lerp(Transform.GetTranslation(),Root,Alpha));
                RootBoneTranslation=Transform.GetTranslation()-Ref.GetRefBonePose()[J].GetTranslation();
            }
        }
        Output[J]=Parent==INDEX_NONE?Transform:Transform*Output[Parent];
    }
}
