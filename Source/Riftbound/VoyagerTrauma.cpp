#include "VoyagerTrauma.h"
#include "VoyagerRagdoll.h"
#include "VoyagerBleed.h"
#include "VoyagerDroppedWeapon.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerBastion.h"
#include "VoyagerCitizen.h"
#include "VoyagerPolice.h"
#include "VoyagerTraumaFX.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "livingcity/world/Trauma.h"

namespace
{
    using FRules=lc::trauma::Rules;
    const FRules& WoundRules()
    {
        static const FRules Data=[](){
            FRules R{};
            FString Raw;
            TSharedPtr<FJsonObject> Row;
            if(FFileHelper::LoadFileToString(Raw,*(FPaths::ProjectContentDir()/TEXT("CityData/trauma.json")))&&
                FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Raw),Row)&&Row&&
                Row->TryGetNumberField(TEXT("head_pct"),R.head_pct)&&Row->TryGetNumberField(TEXT("arm_pct"),R.arm_pct)&&
                Row->TryGetNumberField(TEXT("citizen_hp"),R.citizen_hp)&&Row->TryGetNumberField(TEXT("officer_hp"),R.officer_hp)&&
                Row->TryGetNumberField(TEXT("leg_pct"),R.leg_pct)&&Row->TryGetNumberField(TEXT("blast_pct"),R.blast_pct)&&
                Row->TryGetNumberField(TEXT("limp_ticks"),R.limp_ticks)&&Row->TryGetNumberField(TEXT("interrupt_ticks"),R.interrupt_ticks)&&
                Row->TryGetNumberField(TEXT("limp_pct"),R.limp_pct)&&Row->TryGetNumberField(TEXT("blast_sever_min"),R.blast_sever_min)&&
                lc::trauma::valid(R))return R;
            UE_LOG(LogTemp,Error,TEXT("Invalid CityData/trauma.json. Falling back to unmodified damage."));
            return FRules{};
        }();
        return Data;
    }
    float Clock(const AActor* Owner)
    {
        const auto* State=Owner->GetWorld()->GetGameState();
        return State?float(State->GetServerWorldTimeSeconds()):float(Owner->GetWorld()->GetTimeSeconds());
    }
    FName Limb(USkeletalMeshComponent* Mesh,int32 Index)
    {
        static const FName Names[]={NAME_None,TEXT("neck01"),TEXT("upperarm01_L"),TEXT("upperarm01_R"),TEXT("upperleg01_L"),TEXT("upperleg01_R")};
        static const FName Alternate[]={NAME_None,TEXT("head"),TEXT("upperarm01.L"),TEXT("upperarm01.R"),TEXT("upperleg01.L"),TEXT("upperleg01.R")};
        return Mesh->GetBoneIndex(Names[Index])!=INDEX_NONE?Names[Index]:Alternate[Index];
    }
}

int32 VoyagerTrauma::OfficerHealth(){return WoundRules().officer_hp;}

const FVoyagerTrauma* VoyagerTrauma::Find(const AActor* Owner)
{
    if(!Owner)return nullptr;
    if(const auto* B=Cast<AVoyagerBastion>(Owner))return B->IsTower()?nullptr:&B->Trauma;
    if(const auto* C=Cast<AVoyagerCitizen>(Owner))return &C->Trauma;
    if(const auto* P=Cast<AVoyagerPoliceUnit>(Owner))return P->IsVehicle()||P->IsDrone()?nullptr:&P->Trauma;
    return nullptr;
}

void VoyagerTrauma::Blast(AActor* Target,FVector Center,float Radius,float BaseDamage,AController* Instigator,AActor* Source)
{
    if(BaseDamage<=0.f||Radius<=0.f||FVector::DistSquared(Target->GetActorLocation(),Center)>FMath::Square(double(Radius)+210.))return;
    const auto* Previous=Find(Target);
    // A dead actor stays at the kill location. Further explosions are local
    // shockwaves at the body's actual position, never a new damage event.
    if(Previous&&Previous->bFatal)return;
    const FVector Chest=Target->GetActorLocation()+Target->GetActorUpVector()*(Previous?Previous->AimHeight():110.f);
    const double D=FVector::Distance(Chest,Center);
    if(D>=Radius)return;
    // Exclude solid partitions and blast barriers, including a disabled gun's base.
    FCollisionQueryParams Q(SCENE_QUERY_STAT(VoyagerBlastSight),false,Target);
    Q.AddIgnoredActor(Source);
    FHitResult Wall;
    // A nearby pawn must not mask a wall further along the segment.
    if(Target->GetWorld()->LineTraceSingleByObjectType(Wall,Center,Chest,FCollisionObjectQueryParams(ECC_WorldStatic),Q))return;
    FRadialDamageEvent Event;
    Event.Origin=Center;
    Target->TakeDamage(float(BaseDamage*(1.-D/Radius)),Event,Instigator,Source);
}

float FVoyagerTrauma::Resolve(AActor* Owner,float Damage,float Health,const FDamageEvent& Event)
{
    if(!Owner->HasAuthority()||!FMath::IsFinite(Damage)||Damage<.5f)return 0;
    const bool Radial=Event.IsOfType(FRadialDamageEvent::ClassID);
    const bool Point=Event.IsOfType(FPointDamageEvent::ClassID);
    if(!Point&&!Radial)
    {
        if(Health<=0)return 0;
        if(Damage>=Health&&!bFatal)
        {
            // A delayed death has no second projectile. Zero direction
            // replicates a loss of support instead of a second impact.
            Time=ImpactTime=Clock(Owner);
            if(!VoyagerBleed::IsPulse(Event)){Part=0;LocalPoint=FVector(0.,0.,106.);}
            FallPart=Part;
            Incoming=FVector::ZeroVector;
            FallDirection=-Owner->GetActorForwardVector();
            bFatal=true;
            bBlast=false;
            ReleaseWeapon(Owner,Time);
            if(++Serial==0)++Serial;
            Owner->ForceNetUpdate();
            Present(Owner);
        }
        return Damage;
    }
    const float Now=Clock(Owner);
    if(Health<=0&&(!bFatal||Now-Time>12.f))return 0;
    const auto& R=WoundRules();
    if(!R.head_pct)return Health>0?Damage:0;
    FVector Contact=Owner->GetActorLocation()+Owner->GetActorUpVector()*(bFatal?22.:AimHeight());
    FVector Dir;
    uint8 Region=0;
    if(Point)
    {
        const auto& Shot=static_cast<const FPointDamageEvent&>(Event);
        Region=VoyagerBodyTrace::Part(Shot.HitInfo);
        Contact=Shot.HitInfo.ImpactPoint;
        Dir=Shot.ShotDirection;
    }
    else Dir=Contact-static_cast<const FRadialDamageEvent&>(Event).Origin;
    if(Dir.ContainsNaN()||Contact.ContainsNaN())return 0;
    const auto Result=lc::trauma::resolve(R,FMath::CeilToInt(Health),FMath::RoundToInt(FMath::Min(Damage,100000.f)),
        Region,SeverMask,Radial,Owner->IsA<AVoyagerCitizen>());
    // A follow-up torso hit can disturb a fallen body without health,
    // crime or reward consequences.
    if(!Result.damage&&!Result.detached&&!(bFatal&&Point&&Region==0))return 0;
    if(Result.limp)LimpUntil=Now+.05f*Result.limp;
    if(Result.interrupt)StaggerUntil=Now+.05f*Result.interrupt;
    Part=Region;
    ImpactTime=Now;
    Incoming=Dir.GetSafeNormal(UE_SMALL_NUMBER,Owner->GetActorForwardVector());
    LocalPoint=Owner->GetActorTransform().InverseTransformPosition(Contact).GetClampedToMaxSize(bFatal?7000.:450.);
    if(!bFatal)
    {
        Time=Now;
        bFatal=Health<=Result.damage;
        if(bFatal){FallDirection=Incoming;FallPart=Part;}
        if(bFatal||lc::injury::arm(Part))ReleaseWeapon(Owner,Now);
    }
    if(!bFatal)
    {
        const FVector Origin=Point?static_cast<const FPointDamageEvent&>(Event).HitInfo.TraceStart:
            static_cast<const FRadialDamageEvent&>(Event).Origin;
        StartResponse(Owner,Origin,Now);
    }
    bBlast=Radial;
    SeverMask|=Result.detached;
    if(++Serial==0)++Serial;
    Owner->ForceNetUpdate();
    Present(Owner);
    return float(Result.damage);
}

float FVoyagerTrauma::GaitScale(const AActor* Owner)const
{
    return LimpUntil>0&&Clock(Owner)<LimpUntil?WoundRules().limp_pct*.01f:1.f;
}
bool FVoyagerTrauma::Suppressed(const AActor* Owner)const
{
    return bDisarmed||Reacting()||(StaggerUntil>0&&Clock(Owner)<StaggerUntil);
}

void FVoyagerTrauma::Present(AActor* Owner)
{
    if(!Active()||Owner->GetNetMode()==NM_DedicatedServer)return;
    if(!Seen.IsValid()||ShownReaction!=Reaction||Presented!=Serial||bShownDisarmed!=bDisarmed||ShownDrop!=DropTime)
    {
        if(bDisarmed||bShownDisarmed)VoyagerDroppedWeapon::Synchronize(Owner);
        bShownDisarmed=bDisarmed;
        ShownDrop=DropTime;
        if(!bDisarmed&&!bFatal)VoyagerDroppedWeapon::Stow(Owner,Prone()||Treating());
        ShownReaction=Reaction;
    }
    if(Presented==Serial&&bSettled&&Seen.IsValid())return;
    auto* Mesh=Seen.Get();
    if(!Mesh)
    {
        Mesh=Owner->FindComponentByClass<USkeletalMeshComponent>();
        if(!Mesh||!Mesh->IsRegistered())return;
        Seen=Mesh;
        Rest=Mesh->GetRelativeTransform();
        HiddenMask=0;
    }
    const float Now=Clock(Owner);
    const float Age=FMath::Max(0.f,Now-Time);
    const float Since=FMath::Max(0.f,Now-ImpactTime);
    const FVector Up=Owner->GetActorUpVector();
    if(Presented!=Serial)
    {
        Presented=Serial;
        bSettled=false;
        const uint8 NewBits=SeverMask&~HiddenMask;
        const FVector Contact=Owner->GetActorTransform().TransformPosition(LocalPoint);
        if(Since<1.f&&!Incoming.IsNearlyZero())
            VoyagerTraumaFX::Impact(Owner,Mesh,Contact,Incoming,Part,NewBits,bFatal,bBlast);
        const bool Physical=bFatal&&VoyagerRagdoll::Fall(Mesh,Contact,Incoming,Part,bBlast,Age);
        if(VoyagerTraumaFX::Level()>=2)
        {
            for(int32 I=1;I<=5;++I)if(NewBits&(1<<I))
            {
                const FName Bone=Limb(Mesh,I);
                if(Mesh->GetBoneIndex(Bone)!=INDEX_NONE)Mesh->HideBoneByName(Bone,Physical?PBO_Term:PBO_None);
                // Hiding a skeletal chain does not hide a separate socket attachment.
                if(I==1)for(USceneComponent* Child:Mesh->GetAttachChildren())
                    if(Child&&Child->GetAttachSocketName()==TEXT("head"))Child->SetVisibility(false,true);
            }
        }
        HiddenMask=SeverMask;
        if(Physical)
        {
            bSettled=true;
            return;
        }
        if(bFatal&&Age<.15f)
        {
            // Sweep once at death. Keep the authored ground contact, shorten the
            // slide at a wall or ledge. Never move the authoritative actor.
            const FVector Drag=FVector::VectorPlaneProject(FallDirection,Up).GetSafeNormal();
            const FVector A=Owner->GetActorLocation()+Up*46.;
            const double Reach=bBlast?186.:FallPart==1?44.:FallPart>=4?12.:30.;
            FCollisionQueryParams Q(SCENE_QUERY_STAT(FallTravel),false,Owner);
            FHitResult Wall,Floor;
            const bool Hit=Owner->GetWorld()->SweepSingleByChannel(Wall,A,A+Drag*Reach,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeSphere(28.f),Q);
            const FVector Shift=Drag*(Hit?FMath::Max(0.,Reach*Wall.Time-6.):Reach);
            if(Owner->GetWorld()->LineTraceSingleByChannel(Floor,A+Shift,A+Shift-Up*68.,ECC_Visibility,Q)&&
                FMath::Abs((Floor.ImpactPoint-A).Dot(Up)+46.)<16.)
                FallTravel=Owner->GetActorQuat().UnrotateVector(Shift);
        }
    }
    // Vary the direction and cadence of the existing grounded collapse.
    // All offsets use the local radial frame. Nothing simulates on resting bodies.
    const FVector Local=Owner->GetActorQuat().UnrotateVector(bFatal?FVector(FallDirection):FVector(Incoming));
    const float Side=(bFatal?FallPart:Part)%2?1.f:-1.f;
    FTransform Pose=Rest;
    if(bFatal)
    {
        const float Rate=bBlast?1.52f:FallPart==1?1.29f:FallPart>=4?1.12f:.94f;
        const float Phase=FMath::Clamp(Age*Rate,0.f,1.f);
        const float Ease=FMath::SmoothStep(0.f,1.f,Phase);
        const double Yaw=FMath::Clamp(FMath::Atan2(-Local.Y,-Local.X),-1.8,1.8)*.72+Side*.13;
        const float Kick=FMath::Sin(Phase*UE_PI);
        const FRotator R(-Local.X*Kick*7.,FMath::RadiansToDegrees(Yaw)*Ease,Local.Y*Kick*8.);
        Pose.SetRotation(R.Quaternion()*Rest.GetRotation());
        Pose.AddToTranslation(FallTravel*Ease+FVector(0,0,bBlast?Kick*56.:Kick*3.));
        // Resample from replicated server time so late arrivals see a body
        // resting on the ground and follow-up hits never restart the fall.
        if(auto* Clip=Mesh->GetSingleNodeInstance())
        {
            const auto* Asset=Clip->GetAnimationAsset();
            if(Asset&&Asset->GetName().EndsWith(TEXT("_Death")))
            {
                const float Length=Clip->GetLength();
                Clip->SetPlaying(false);
                Clip->SetPosition(FMath::Min(Length,Age*Rate),false);
                bSettled=Phase>=1.f&&Age*Rate>=Length;
            }
        }
    }
    else
    {
        const float Pulse=Since<.24f?FMath::Sin(Since*UE_PI/.24f):0.f;
        const FRotator Flinch(-Local.X*2.4*Pulse,Side*(Part==2||Part==3?6.:1.)*Pulse,Local.Y*2.6*Pulse);
        Pose.SetRotation(Flinch.Quaternion()*Rest.GetRotation());
        Pose.AddToTranslation(FVector(0,0,Part>=4?-6.*Pulse:0.));
        bSettled=Since>=.24f;
    }
    if(bFatal&&ImpactTime>Time&&Since<.3f)
    {
        const FVector Impulse=Owner->GetActorQuat().UnrotateVector(Incoming);
        const double Pulse=FMath::Sin(Since*UE_PI/.3f)*(1.-Since/.3f);
        Pose.AddToTranslation(FVector(Impulse.X*5.,Impulse.Y*5.,bBlast?17.:3.)*Pulse);
        bSettled=false;
        Owner->SetActorTickEnabled(true);
    }
    Mesh->SetRelativeTransform(Pose);
    if(bFatal&&bSettled&&Owner->IsA<AVoyagerBastion>())Owner->SetActorTickEnabled(false);
}
