#include "VoyagerLanding.h"
#include "VoyagerHollowSite.h"
#include "VoyagerExcavationField.h"
#include "VoyagerShip.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "VoyagerWorld.h"
#include "livingcity/world/Landing.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace VoyagerLanding {
namespace {
const lc::LandingLimits& Limits() {
    static const lc::LandingLimits Value=[] {
        lc::LandingLimits L;FString Text;TSharedPtr<FJsonObject> Json;
        if(FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/flight_safety.json")))&&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)&&Json.IsValid()) {
            auto Read=[&](const TCHAR* Key,int32& V,int32 Low,int32 High){double N;if(Json->TryGetNumberField(Key,N)&&FMath::IsFinite(N))V=FMath::Clamp(int32(FMath::Clamp(N,double(Low),double(High))),Low,High);};
            Read(TEXT("maximum_landing_altitude_cm"),L.maxAltitudeCm,200,2000);
            Read(TEXT("maximum_landing_speed_cm_per_second"),L.maxSpeedCmPerSecond,50,1000);
            Read(TEXT("maximum_support_relief_cm"),L.maxReliefCm,0,150);
            Read(TEXT("minimum_surface_up_dot_milli"),L.minimumUpDotMilli,900,1000);
        } else UE_LOG(LogTemp,Warning,TEXT("VOYAGER LANDING using default safety limits: flight_safety.json unavailable"));
        return L;
    }();return Value;
}
FVector Ground(int32 System,int32 Planet,const FVector& At) {
    if(VoyagerHollow::Near(System,At))return FVector(At.X,At.Y,VoyagerHollow::Origin.Z);
    return Voyager::SurfacePoint(System,Planet,Voyager::SurfaceNormal(System,Planet,At));
}
int32 Quantize(double Value) {return int32(FMath::Clamp(Value,-2147483647.0,2147483647.0));}
}
static bool TestSite(const AVoyagerShip* Ship,FVector At,FVector Ahead,bool Calling,FVector& Location,FRotator& Rotation,FString& Reason) {
    if(!Ship||!Ship->HasAuthority())return false;
    auto W=Ship->GetWorld();auto State=W?W->GetGameState<AVoyagerState>():nullptr;if(!State)return false;
    const int32 System=State->SystemSeed,Planet=Voyager::NearestPlanet(System,At);
    const bool Port=VoyagerHollow::Near(System,At);
    if(Port&&(!VoyagerHollow::Apron(At)||At.Z<VoyagerHollow::Origin.Z+65.))
    {Reason=TEXT("Land on the marked apron at Lumen Reach.");return false;}
    const FVector Up=Port?FVector::UpVector:Voyager::SurfaceNormal(System,Planet,At);
    lc::LandingObservation Observation;
    Observation.finite=!At.ContainsNaN()&&!Ship->GetVelocity().ContainsNaN();
    if(!Observation.finite){Reason=TEXT("Landing unavailable: invalid flight state.");return false;}
    Observation.altitudeCm=Calling?160:Quantize(Port?At.Z-VoyagerHollow::Origin.Z:Ship->SurfaceAltitude());
    Observation.speedCmPerSecond=Calling?0:Quantize(Ship->GetVelocity().Size());
    Rotation=Voyager::TangentRotation(Up,Ahead);
    const FVector Base=Ground(System,Planet,At);Location=Base+Up*160;
    const double Half=Ship->HalfLength(),Shift=Ship->HullShift();
    const FVector Grid=Base+Rotation.Vector()*Shift;
    int32 Index=0;
    for(int32 X=-1;X<=1;++X)for(int32 Y=-1;Y<=1;++Y) {
        const FVector Sample=Grid+Rotation.RotateVector(FVector(X*Half,Y*VoyagerDeck::Width*.5,0));
        const FVector G=Ground(System,Planet,Sample);
        if(Voyager::HasOcean(System,Planet)&&
            FVector::Dist(G,Voyager::PlanetCenter(System,Planet))<=Voyager::PlanetRadius(System,Planet)+Voyager::SeaLevel+80.)
        {Reason=TEXT("Open water. Find dry ground above the surf.");return false;}
        Observation.supportHeightsCm[Index++]=Quantize(FVector::DotProduct(G-Base,Up));
        const FVector GX=Ground(System,Planet,Sample+Rotation.Vector()*50);
        const FVector GY=Ground(System,Planet,Sample+Rotation.RotateVector(FVector(0,50,0)));
        const FVector Normal=FVector::CrossProduct(GX-G,GY-G).GetSafeNormal();
        Observation.minimumUpDotMilli=FMath::Min(Observation.minimumUpDotMilli,Quantize(FVector::DotProduct(Normal,Up)*1000));
    }
    // D-048 A1 S6: excavated ground under the footprint (plus 1 m) refuses the landing.
    if(const AVoyagerWorld* Terrain=AVoyagerWorld::Find(W);!Port&&Terrain)
    {
        const FVector Centre=Voyager::PlanetCenter(System,Planet);
        for(int32 X=-1;X<=1&&Observation.groundIntact;++X)for(int32 Y=-1;Y<=1;++Y)
        {
            const FVector Sample=Grid+Rotation.RotateVector(FVector(X*(Half+100),Y*(VoyagerDeck::Width*.5+100),0));
            if(Terrain->IsColumnCovered(VoyagerExcavation::ColumnOf(Planet,(Sample-Centre).GetSafeNormal()))){Observation.groundIntact=false;break;}
        }
    }
    const auto Plane=lc::FitLandingPlane(Observation);
    if(lc::EvaluateLanding(Observation,Limits())==lc::LandingDecision::Safe)
    {
        const FVector Normal=(Up-Rotation.Vector()*(Plane.riseX/Half)-
            Rotation.Quaternion().GetRightVector()*(Plane.riseY/(VoyagerDeck::Width*.5))).GetSafeNormal();
        Rotation=Voyager::TangentRotation(Normal,Ahead);
        Location=Base+Up*((160.+Plane.clearance-Plane.riseX*Shift/Half)/FMath::Max(.85,Normal.Dot(Up)));
    }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerLandingFootprint),false,Ship);
    // The analytical support samples above include terrain even while its collision LOD streams.
    for(TActorIterator<AVoyagerWorld> It(W);It;++It)Query.AddIgnoredActor(*It);
    const FCollisionShape Hull=FCollisionShape::MakeBox(FVector(Half,VoyagerDeck::Width*.5,192));
    const FVector Offset=Rotation.RotateVector({Shift,0,75});
    FHitResult Hit;
    Observation.footprintClear=!W->OverlapBlockingTestByChannel(Location+Offset,Rotation.Quaternion(),ECC_Pawn,Hull,Query)&&
        !W->SweepSingleByChannel(Hit,(Calling?Location+Up*500:At)+Offset,Location+Offset,Rotation.Quaternion(),ECC_Pawn,Hull,Query);
    switch(lc::EvaluateLanding(Observation,Limits())) {
    case lc::LandingDecision::Safe:return true;
    case lc::LandingDecision::TooHigh:Reason=TEXT("Descend below 10 m to land.");break;
    case lc::LandingDecision::TooFast:Reason=TEXT("Brake and release thrust: landing requires less than 5 m/s.");break;
    case lc::LandingDecision::Steep:case lc::LandingDecision::Uneven:Reason=TEXT("Ground is too steep or uneven. Find a level clearing.");break;
    case lc::LandingDecision::Obstructed:Reason=TEXT("Landing area blocked. Move clear of structures, rocks and trees.");break;
    case lc::LandingDecision::Excavated:Reason=TEXT("Ground is excavated here. Land on intact ground.");break;
    default:Reason=TEXT("Landing unavailable: unsafe ground observation.");break;
    }
    return false;
}
bool FindLanding(const AVoyagerShip* Ship,FVector& Location,FRotator& Rotation,FString& Reason)
{
    return Ship&&TestSite(Ship,Ship->GetActorLocation(),Ship->GetActorForwardVector(),false,Location,Rotation,Reason);
}

bool Recall(AVoyagerShip* Ship,const APawn* Walker,FVector& Parked,FRotator& Facing)
{
    if(!Ship||!Walker||!Ship->HasAuthority()||Ship->GetController()||!Ship->bLanded)return false;
    const auto* State=Walker->GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning)return false;
    const int32 System=State->SystemSeed,Planet=Voyager::NearestPlanet(System,Walker->GetActorLocation());
    const FVector Up=Voyager::SurfaceNormal(System,Planet,Walker->GetActorLocation());
    const FVector Forward=Voyager::TangentRotation(Up,Walker->GetActorForwardVector()).Vector();
    FString Reason;FVector Exit;
    for(int32 I=0;I<32;++I)
    {
        const FVector Dir=FQuat(Up,(I%8)*UE_PI/4.+(I/8)*.27).RotateVector(Forward);
        const FVector At=Ground(System,Planet,Walker->GetActorLocation()+Dir*(1120.-2*Ship->HullShift()+(I/8)*950.))+Up*160;
        if(TestSite(Ship,At,Dir,true,Parked,Facing,Reason)&&FindExit(Ship,Parked,Facing,Exit))return true;
    }
    return false;
}
bool FindExit(const AVoyagerShip* Ship,const FVector& Location,const FRotator& Rotation,FVector& Exit) {
    if(!Ship||!Ship->HasAuthority())return false;
    auto W=Ship->GetWorld();auto State=W?W->GetGameState<AVoyagerState>():nullptr;if(!State)return false;
    const int32 System=State->SystemSeed,Planet=Voyager::NearestPlanet(System,Location);
    const bool Port=VoyagerHollow::Near(System,Location);
    const FVector Up=Port?FVector::UpVector:Voyager::SurfaceNormal(System,Planet,Location);
    const double Tail=2*Ship->HullShift()-965.;
    const FVector Offsets[]={FVector(Tail,0,0),FVector(Tail+20,-210,0),FVector(Tail+20,210,0),FVector(955,0,0),
        FVector(0,-910,0),FVector(0,910,0),FVector(510,-640,0),FVector(510,640,0)};
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerExitClearance),false,Ship);
    const FCollisionShape Capsule=FCollisionShape::MakeCapsule(36,90);
    const auto Upright=Voyager::TangentRotation(Up,Rotation.Vector()).Quaternion();
    for(const FVector& Offset:Offsets) {
        const FVector Candidate=Ground(System,Planet,Location+Rotation.RotateVector(Offset));
        const FVector Normal=Rotation.Quaternion().GetUpVector();
        if(FMath::Abs((Candidate-Location).Dot(Normal)+160.)>130)continue;
        // A covered column must be presented before anyone steps out onto it.
        if(const AVoyagerWorld* Terrain=AVoyagerWorld::Find(W);!Port&&Terrain)
        {
            const uint64 Column=VoyagerExcavation::ColumnOf(Planet,(Candidate-Voyager::PlanetCenter(System,Planet)).GetSafeNormal());
            if(Terrain->IsColumnCovered(Column)&&!Terrain->IsColumnPresented(Column))continue;
        }
        FVector Floor=Candidate;FHitResult Hit;
        // A valid analytical height alone does not mean collision has finished streaming.
        if(!W->LineTraceSingleByChannel(Hit,Candidate+Up*220,Candidate-Up*120,ECC_Visibility,Query))continue;
        if(FVector::DotProduct(Hit.ImpactNormal,Up)<.9||FMath::Abs(FVector::DotProduct(Hit.ImpactPoint-Candidate,Up))>100)continue;
        Floor=Hit.ImpactPoint;
        const FVector Center=Floor+Up*110;
        if(W->OverlapBlockingTestByChannel(Center,Upright,ECC_Pawn,Capsule,Query))continue;
        if(W->SweepSingleByChannel(Hit,Location+Up*50,Center,Upright,ECC_Pawn,Capsule,Query))continue;
        Exit=Center;return true;
    }
    return false;
}
}
