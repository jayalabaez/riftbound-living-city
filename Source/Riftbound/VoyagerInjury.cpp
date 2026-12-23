#include "VoyagerTrauma.h"
#include "VoyagerBleed.h"
#include "VoyagerDroppedWeapon.h"
#include "VoyagerCitizen.h"
#include "VoyagerData.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "livingcity/world/Injury.h"

namespace
{
    namespace Injury=lc::injury;
    const Injury::Rules& ResponseRules()
    {
        static const auto Rules=[](){
            Injury::Rules R{};
            FString Raw;
            TSharedPtr<FJsonObject> Root;
            const TSharedPtr<FJsonObject>* Item=nullptr;
            if(FFileHelper::LoadFileToString(Raw,*(FPaths::ProjectContentDir()/TEXT("CityData/trauma.json")))&&
               FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Raw),Root)&&Root&&
               Root->TryGetObjectField(TEXT("response"),Item)&&
               (*Item)->TryGetNumberField(TEXT("fall_ticks"),R.fall_ticks)&&
               (*Item)->TryGetNumberField(TEXT("crawl_ticks"),R.crawl_ticks)&&
               (*Item)->TryGetNumberField(TEXT("flee_ticks"),R.flee_ticks)&&
               (*Item)->TryGetNumberField(TEXT("aid_ticks"),R.aid_ticks)&&
               (*Item)->TryGetNumberField(TEXT("rest_ticks"),R.rest_ticks)&&
               (*Item)->TryGetNumberField(TEXT("rise_ticks"),R.rise_ticks)&&
               (*Item)->TryGetNumberField(TEXT("crawl_cm_s"),R.crawl_cm_s)&&
               (*Item)->TryGetNumberField(TEXT("flee_cm_s"),R.flee_cm_s)&&
               (*Item)->TryGetNumberField(TEXT("severe_extra_ticks"),R.severe_extra_ticks)&&Injury::valid(R))return R;
            UE_LOG(LogTemp,Error,TEXT("Invalid CityData/trauma.json response. Using the original stagger."));
            return Injury::Rules{};
        }();
        return Rules;
    }

    struct FRetreat
    {
        UWorld* World;
        FVector Up;
        FCollisionQueryParams Query;
        FCollisionObjectQueryParams Static{ECC_WorldStatic};
        explicit FRetreat(AActor* Owner): World(Owner->GetWorld()),Up(Owner->GetActorUpVector()),
            Query(SCENE_QUERY_STAT(VoyagerWoundCover),false,Owner){}
        bool Occluded(FVector From,FVector At,bool Down)const
        {
            FHitResult Wall;
            return World->LineTraceSingleByObjectType(Wall,From,At+Up*(Down?32.:125.),Static,Query)
                &&!Wall.bStartPenetrating&&Wall.Time<.995f;
        }
        bool Floor(FVector& At,double Height)const
        {
            FHitResult Hit;
            if(!World->LineTraceSingleByObjectType(Hit,At+Up*Height,At-Up*Height,Static,Query)||
               Hit.bStartPenetrating||Hit.ImpactNormal.Dot(Up)<.76)return false;
            At=Hit.ImpactPoint+Up*2.;
            return true;
        }
        bool Free(FVector From,FVector To,bool Down)const
        {
            const FVector Lift=Up*(Down?35.:90.);
            FHitResult Wall;
            return !World->SweepSingleByChannel(Wall,From+Lift,To+Lift,FQuat::FindBetweenNormals(FVector::UpVector,Up),
                ECC_Visibility,FCollisionShape::MakeCapsule(26.f,Down?27.f:72.f),Query);
        }
        FVector Select(FVector From,FVector Threat,bool Down,double Reach)const
        {
            const FVector Away=FVector::VectorPlaneProject(From-Threat,Up).GetSafeNormal();
            FVector Fallback=From;
            // One finite fan when struck, not per-frame navigation. Prefer a
            // nearby solid screen. In open terrain retreat along a clear ray.
            for(double Range:{Reach*.51,Reach})
            for(double Yaw:{0.,38.,-38.,72.,-72.,104.,-104.})
            {
                const FVector Axis=Away.RotateAngleAxis(Yaw,Up);
                FVector Spot=From+Axis*Range;
                if(!Floor(Spot,52.)||!Free(From,Spot+Axis*(Down?74.:0.),Down))continue;
                if(Occluded(Threat,Spot,Down))return Spot;
                if(Fallback.Equals(From,1.)||Yaw==0.)Fallback=Spot;
            }
            return Fallback;
        }
    };
}

bool FVoyagerTrauma::Treating()const{return Reacting()&&Reaction==Injury::pressure;}
float FVoyagerTrauma::AimHeight()const{return Prone()?31.f:110.f;}

void FVoyagerTrauma::StartResponse(AActor* Owner,FVector Origin,float Now)
{
    const auto& R=ResponseRules();
    if(!Injury::valid(R))return;
    const bool Down=Prone();
    const bool Pending=Owner->FindComponentByClass<UVoyagerBleed>()!=nullptr;
    const FVector At=Owner->GetActorLocation();
    Threat=Origin.ContainsNaN()||Origin.IsNearlyZero()||FVector::DistSquared(At,Origin)<100.?
        At-FVector(Incoming)*700.:Origin;
    bSevere=Pending;
    RearmAt=0.f;
    bSheltered=false;
    const auto Next=Injury::struck(Part,Down,Injury::Phase(Reaction));
    if(Next==Injury::fall&&Reaction!=Injury::fall)
    {
        DownTime=FMath::Max(.001f,Now);
        if(Injury::leg(Part))LowerSide=Part;
    }
    if(Next!=Injury::fall||Reaction!=Injury::fall)PhaseTime=Now;
    Reaction=Next;
    MotionDebt=0.f;
    const double Reach=Prone()?R.crawl_cm_s*R.crawl_ticks*.05:
        Owner->IsA<AVoyagerCitizen>()?220.:470.;
    Escape=FRetreat(Owner).Select(At,Threat,Prone(),Reach);
}

bool FVoyagerTrauma::Respond(AActor* Owner,float Dt)
{
    if(!Responding()||!Owner->HasAuthority())return false;
    const auto& R=ResponseRules();
    MotionDebt=FMath::Min(MotionDebt+Dt,.2f);
    if(MotionDebt<.0499f)return false;
    const float D=MotionDebt;
    MotionDebt=0.f;
    const float Now=Owner->GetWorld()->GetTimeSeconds();
    const int32 Ticks=FMath::Max(0,FMath::FloorToInt((Now-PhaseTime)*20.f+.01f));
    const FRetreat Scene(Owner);
    if(Retrieving())
    {
        // The owner stays at cover during the grace period. Follow the
        // previously swept retreat back towards the original firing point.
        const auto& Loot=VoyagerDroppedWeapon::Settings();
        const int32 Elapsed=FMath::Max(0,FMath::FloorToInt((Now-RearmAt)*20.f));
        if(Elapsed<Loot.grace_ticks)return true;
        if(Elapsed>=Loot.grace_ticks+Loot.return_ticks)
        {
            RearmAt=0.f;
            return true;
        }
        const FVector Here=Owner->GetActorLocation();
        const int32 Cm=FMath::CeilToInt(FVector::Distance(Here,DropAt));
        const int32 Age=FMath::FloorToInt((Now-DropTime)*20.f);
        const bool Close=Cm<=Loot.recovery_cm;
        const bool Clear=Close&&!Scene.Occluded(DropAt+Scene.Up*8.,Here,false);
        if(lc::salvage::claim(Loot,Age,Cm,true,Clear,true,Elapsed,false,0).action==lc::salvage::Transfer::recover)
        {
            RetireWeapon(Owner,true);
            return true;
        }
        const bool NearStart=FVector::DistSquared(Here,ReleasePoint)<40.*40.;
        const FVector Delta=FVector::VectorPlaneProject((NearStart?DropAt:ReleasePoint)-Here,Scene.Up);
        const FVector Heading=Delta.GetSafeNormal();
        if(!Heading.IsNearlyZero())
        {
            FVector Next=Here+Heading*FMath::Min(Delta.Size(),double(D*R.flee_cm_s));
            if(Scene.Floor(Next,29.)&&Scene.Free(Here,Next,false))
            {
                const FQuat Goal=Voyager::TangentRotation(Scene.Up,Heading).Quaternion();
                Owner->SetActorLocationAndRotation(Next,FQuat::Slerp(Owner->GetActorQuat(),Goal,1.-FMath::Exp(-D*9.)).GetNormalized(),false);
            }
        }
        return true;
    }
    const bool Down=Prone();
    bool Arrived=false;
    if(Reaction==Injury::crawl||Reaction==Injury::flee||Reaction==Injury::fall)
    {
        const FVector Here=Owner->GetActorLocation();
        const FVector Delta=FVector::VectorPlaneProject(Escape-Here,Scene.Up);
        const FVector Heading=Delta.GetSafeNormal();
        const bool Delay=Reaction==Injury::fall||(Reaction==Injury::flee&&Ticks<5);
        Arrived=Delta.SizeSquared()<9.;
        if(!Arrived)
        {
            const FQuat Goal=Voyager::TangentRotation(Scene.Up,Heading).Quaternion();
            const auto Facing=FQuat::Slerp(Owner->GetActorQuat(),Goal,1.-FMath::Exp(-D*9.)).GetNormalized();
            FVector Next=Here;
            if(!Delay)
            {
                const double Speed=Down?R.crawl_cm_s:R.flee_cm_s;
                Next+=Heading*FMath::Min(Delta.Size(),D*Speed);
                if(!Scene.Floor(Next,29.)||!Scene.Free(Here,Next,Down)){Next=Here;Arrived=true;}
            }
            Owner->SetActorLocationAndRotation(Next,Facing,false);
        }
        if(!Delay)bSheltered=Scene.Occluded(Threat,Owner->GetActorLocation(),Down);
        Arrived=!Delay&&(Arrived||bSheltered);
    }
    const auto Result=Injury::step(R,Injury::Phase(Reaction),Ticks,Down,bSevere,Arrived);
    if(Result.stop_bleeding)
        if(auto* Wound=Owner->FindComponentByClass<UVoyagerBleed>())Wound->DestroyComponent();
    if(Result.phase!=Reaction)
    {
        Reaction=Result.phase;
        PhaseTime=Now;
        if(!Reaction)
        {
            DownTime=0.f;bSheltered=false;LowerSide=0;
            if(DropTime>0.f)RearmAt=Now;
        }
        Owner->ForceNetUpdate();
    }
    return true; // A response step completed, including the final recovery step.
}
