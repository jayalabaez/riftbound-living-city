#include "VoyagerAttention.h"
#include "Engine/SkeletalMesh.h"

namespace VoyagerFace
{
    // Angles in degrees. The imported meshes face +Y, with +X on their left.
    FQuat Turn(double Yaw,double Pitch)
    {
        return FQuat(FVector::UpVector,FMath::DegreesToRadians(Yaw))*
               FQuat(FVector::ForwardVector,FMath::DegreesToRadians(Pitch));
    }

    double Pulse(double Time,double Start,double Peak,double End)
    {
        return FMath::SmoothStep(Start,Peak,Time)*(1.-FMath::SmoothStep(Peak,End,Time));
    }

    struct FRig
    {
        TWeakObjectPtr<const USkeletalMesh> Mesh;
        int32 Head=INDEX_NONE,Left=INDEX_NONE,Right=INDEX_NONE,Jaw=INDEX_NONE;
        bool Valid=false;

        void Bind(const USkeletalMesh& Asset)
        {
            Mesh=&Asset;
            const auto& Ref=Asset.GetRefSkeleton();
            Head=Ref.FindBoneIndex(TEXT("head"));
            Left=Ref.FindBoneIndex(TEXT("eye_L"));
            Right=Ref.FindBoneIndex(TEXT("eye_R"));
            Jaw=Ref.FindBoneIndex(TEXT("jaw"));
            Valid=Head!=INDEX_NONE&&Left!=INDEX_NONE&&Right!=INDEX_NONE&&Jaw!=INDEX_NONE&&
                  Ref.GetParentIndex(Left)==Head&&Ref.GetParentIndex(Right)==Head&&Ref.GetParentIndex(Jaw)==Head;
        }
    };
}

void FVoyagerAttention::Reset()
{
    if(Active)*this={};
}

void FVoyagerAttention::Sample(float Delta,double Time,uint32 Seed,bool Talking,bool Walking,
                              const FVector& PartnerInMesh,float ReplyRemaining,int32 ReplyCharacters,float SpeechOpening)
{
    using VoyagerFace::Pulse;
    const double Dt=FMath::Clamp(double(Delta),0.,.15);
    const double Hand=Seed&1u?1.:-1.;
    const double Phase=Time+double(Seed%997)*.17;
    const double Pace=.92+.017*(Seed%11);
    // Each new topic restarts the brief response, including when two lines
    // have equal lengths. Text enrichment alone must not replay the gesture.
    if(Talking&&(!Attending||ReplyRemaining>LastReply+.01f))
    {
        Age=0.f;
        Duration=ReplyCharacters>0?FMath::Clamp(ReplyCharacters*.029f,1.75f,4.8f):1.45f;
    }
    else if(Talking)Age+=float(Dt);
    LastReply=ReplyRemaining;
    Active=true;
    Attending=Talking;

    double Yaw=0.,Pitch=0.,Nod=0.,Roll=0.,Vergence=0.,Opening=0.;
    if(Talking)
    {
        // The eyes sit about 167 cm above the feet on all three variants.
        // A close side approach leads the turn; avoid tracking behind the skull.
        const FVector Sight=PartnerInMesh-FVector(0,12,167);
        if(Sight.Y>12.&&Sight.SizeSquared()<FMath::Square(620.))
        {
            Yaw=FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(-Sight.X,Sight.Y)),-38.,38.);
            Pitch=FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Sight.Z,Sight.Size2D())),-22.,19.);
            Vergence=FMath::Min(2.6,FMath::RadiansToDegrees(FMath::Atan2(3.,Sight.Size())));
        }
        const double T=Age,Listen=T-Duration;
        const double Beat=T*Pace;
        // Acknowledge, respond in short groups, then relax into a listening
        // tilt. The jaw is the only mouth joint on these rigs.
        Nod=-4.6*Pulse(T,.02,.23,.50)-2.9*Pulse(Listen,-.24,.01,.36);
        Roll=Hand*(1.4*Pulse(T,.15,.72,1.40)+3.5*Pulse(Listen,.09,.79,3.5));
        const double Voice=FMath::SmoothStep(.17,.36,T)*(1.-FMath::SmoothStep(-.26,0.,Listen));
        if(Voice>0.)
        {
            const double Phrase=FMath::Fmod(Beat,1.26);
            const double Accent=FMath::SmoothStep(.015,.11,Phrase)*(1.-FMath::SmoothStep(.88,1.14,Phrase));
            Opening=Voice*Accent*(2.5+1.35*FMath::Sin(25.*Beat+.7*FMath::Sin(9.*Beat))+.55*FMath::Sin(13.*Beat));
            Nod+=Voice*.95*FMath::Sin(7.5*Beat);
        }
        // A nonnegative value belongs to the local audio renderer. Zero
        // includes silence, thinking, and the time between utterances.
        if(SpeechOpening>=0.f)Opening=7.5*FMath::Clamp(double(SpeechOpening),0.,1.);
        // Break eye contact briefly between phrases and again while listening.
        const double Away=Pulse(Beat,.93,1.12,1.47)+Pulse(FMath::Fmod(FMath::Max(Listen,0.)*Pace,4.6),1.8,2.14,2.52);
        Yaw+=Hand*8.*Away;
        Pitch-=4.5*Away;
    }
    else
    {
        const double Scan=FMath::Fmod(Phase*Pace,11.4);
        const double Scale=Walking?.42:1.;
        Yaw=Hand*Scale*(21.*Pulse(Scan,.7,1.18,2.76)-14.*Pulse(Scan,6.4,6.78,7.56));
        Pitch=Scale*(1.45*FMath::Sin(Phase*1.16)-5.1*Pulse(Scan,5.9,6.71,7.72));
        Roll=Scale*1.85*FMath::Sin(Phase*.78);
    }
    // Orient the eyes first, then let the head catch up. Preserve the
    // authored breathing, arm gesture and stride beneath this overlay.
    const double HeadMix=1.-FMath::Exp(-8.*Dt),EyeMix=1.-FMath::Exp(-32.*Dt);
    const double Shift=Pulse(FMath::Fmod(Phase*Pace,2.19),.47,.54,.94);
    HeadYaw=FMath::Lerp(HeadYaw,.73*Yaw,HeadMix);
    HeadPitch=FMath::Lerp(HeadPitch,.72*Pitch+Nod,HeadMix);
    Lean=FMath::Lerp(Lean,Roll,HeadMix);
    EyeYaw=FMath::Lerp(EyeYaw,Yaw+Hand*1.45*Shift,EyeMix);
    EyePitch=FMath::Lerp(EyePitch,Pitch-.9*Shift,EyeMix);
    Convergence=FMath::Lerp(Convergence,Vergence,EyeMix);
    JawDegrees=float(FMath::Lerp(double(JawDegrees),Opening,EyeMix));
}

void FVoyagerAttention::Apply(const USkeletalMesh& Asset,TArray<FTransform>& Pose) const
{
    using namespace VoyagerFace;
    // Called only on the game thread after evaluation, before socket updates.
    static FRig Rigs[3];
    const FName Name=Asset.GetFName();
    auto& Rig=Rigs[Name==TEXT("CitizenMale")?0:Name==TEXT("CitizenFemale")?1:2];
    if(Rig.Mesh.Get()!=&Asset)Rig.Bind(Asset);
    if(!Rig.Valid||Pose.Num()!=Asset.GetRefSkeleton().GetNum())return;
    auto& Head=Pose[Rig.Head];
    const FQuat Shift=Turn(HeadYaw,HeadPitch)*FQuat(FVector::RightVector,FMath::DegreesToRadians(Lean));
    const FVector Pivot=Head.GetLocation();
    // Body traces use the head and neck centres. Keep both exactly fixed.
    Head.SetRotation(Shift*Head.GetRotation());
    for(int32 Index:{Rig.Left,Rig.Right,Rig.Jaw})
    {
        auto& Child=Pose[Index];
        Child.SetLocation(Pivot+Shift.RotateVector(Child.GetLocation()-Pivot));
        Child.SetRotation(Shift*Child.GetRotation());
    }
    auto& Jaw=Pose[Rig.Jaw];
    Jaw.SetRotation(Jaw.GetRotation()*Turn(0.,-JawDegrees));
    // Counter the animated Talk clip's head sway to keep the gaze on target.
    const FQuat Frame=Attending?Head.GetRotation():Shift;
    const FVector Local=Frame.UnrotateVector(Turn(EyeYaw,EyePitch).GetAxisY());
    const double Horizontal=FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(-Local.X,Local.Y)),-11.,11.);
    const double Vertical=FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Local.Z,Local.Size2D())),-9.,9.);
    for(int32 Eye:{Rig.Left,Rig.Right})
    {
        const double Inward=Eye==Rig.Left?Convergence:-Convergence;
        Pose[Eye].SetRotation(Pose[Eye].GetRotation()*Turn(Horizontal+Inward,Vertical));
    }
}
