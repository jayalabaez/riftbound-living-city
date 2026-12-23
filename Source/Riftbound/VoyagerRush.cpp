#include "VoyagerRush.h"
#include "VoyagerBastion.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerData.h"
#include "VoyagerHangar.h"
#include "VoyagerSettlement.h"
#include "VoyagerHollowSite.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundWaveProcedural.h"
#include "livingcity/world/SkylineRush.h"

namespace
{
    namespace Trial=lc::rush;
    static_assert(Trial::gate_count==8);
    struct FSlalom
    {
        FString Name;
        int32 Y[Trial::gate_count]{},Z[Trial::gate_count]{};
    };

    struct FCourseSettings
    {
        Trial::Rules Rules;
        FSlalom Routes[Voyager::PlanetCount];
        int32 Lead=0,Gap=0,Floor=0,Roof=0,Ceiling=0,Cruise=0,Boost=0;
        bool Loaded=false;

        bool Read()
        {
            FString Content;
            TSharedPtr<FJsonObject> Data;
            if(!FFileHelper::LoadFileToString(Content,*(FPaths::ProjectContentDir()/TEXT("CityData/skyline_rush.json")))||
               !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content),Data)||!Data)return false;
            const auto Get=[&](const TCHAR* Key,int32& Value,int32 Min,int32 Max)
            {
                return Data->TryGetNumberField(Key,Value)&&Value>=Min&&Value<=Max;
            };
            if(!Get(TEXT("gate_radius_cm"),Rules.radius_cm,2400,6500)||
               !Get(TEXT("core_radius_cm"),Rules.center_cm,500,4000)||
               !Get(TEXT("approach_ms"),Rules.arm_ms,10000,180000)||
               !Get(TEXT("race_ms"),Rules.limit_ms,10000,180000)||
               !Get(TEXT("cruise_cm_s"),Cruise,7000,20000)||!Get(TEXT("boost_cm_s"),Boost,Cruise,35000)||
               !Get(TEXT("minimum_reward"),Rules.base_reward,1,100)||
               !Get(TEXT("maximum_reward"),Rules.max_reward,1,500)||!Trial::valid(Rules)||
               !Get(TEXT("first_gate_cm"),Lead,18000,80000)||!Get(TEXT("spacing_cm"),Gap,24000,64000)||
               !Get(TEXT("clearance_cm"),Floor,Rules.radius_cm+4000,40000)||
               !Get(TEXT("city_clearance_cm"),Roof,Floor,100000)||
               !Get(TEXT("max_start_altitude_cm"),Ceiling,Roof,400000))return false;
            const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
            if(!Data->TryGetArrayField(TEXT("routes"),Rows)||Rows->Num()!=Voyager::PlanetCount)return false;
            for(int32 I=0;I<Rows->Num();++I)
            {
                const TSharedPtr<FJsonObject>* Row=nullptr;
                FSlalom& Route=Routes[I];
                if(!(*Rows)[I]->TryGetObject(Row)||!(*Row)->TryGetStringField(TEXT("name"),Route.Name)||Route.Name.IsEmpty())return false;
                const auto ReadAxis=[Row](const TCHAR* Name,int32* Out)
                {
                    const TArray<TSharedPtr<FJsonValue>>* Values=nullptr;
                    if(!(*Row)->TryGetArrayField(Name,Values)||Values->Num()!=Trial::gate_count)return false;
                    for(int32 J=0;J<Values->Num();++J)
                    {
                        double M;
                        if(!(*Values)[J]->TryGetNumber(M)||!FMath::IsFinite(M)||FMath::Abs(M)>180.)return false;
                        Out[J]=FMath::RoundToInt(M*100.);
                    }
                    return Out[0]==0;
                };
                if(!ReadAxis(TEXT("side_m"),Route.Y)||!ReadAxis(TEXT("rise_m"),Route.Z))return false;
            }
            return true;
        }
    };

    const FCourseSettings& Settings()
    {
        static const FCourseSettings Spec=[]()
        {
            FCourseSettings Result;
            Result.Loaded=Result.Read();
            if(!Result.Loaded)UE_LOG(LogTemp,Error,TEXT("Skyline Rush disabled. Invalid CityData/skyline_rush.json"));
            return Result;
        }();
        return Spec;
    }

    // Local musical cues change pitch with the chain. No replicated sound or
    // timeline, just one short mono buffer on each acknowledged event.
    void Chime(UWorld* World,const FVoyagerRushView& V)
    {
        if(!World||!World->GetAudioDeviceRaw()||V.Phase==ERushPhase::Idle)return;
        const bool Win=V.Phase==ERushPhase::Won;
        const bool Low=V.bMiss||V.Phase==ERushPhase::Expired;
        constexpr double Notes[]={0.,2.,4.,7.,9.,12.,14.,16.,19.};
        const double Hz=Low?247.:329.63*FMath::Pow(2.,Notes[FMath::Clamp(V.Streak,0,8)]/12.);
        constexpr int32 Rate=24000;
        const float Duration=Win?.79f:Low?.31f:.235f;
        TArray<int16> PCM;
        PCM.SetNumUninitialized(FMath::RoundToInt(Rate*Duration));
        for(int32 I=0;I<PCM.Num();++I)
        {
            const double T=I/double(Rate);
            const auto Note=[&](double Start,double F)
            {
                const double Age=T-Start;
                if(Age<0)return 0.;
                const double A=UE_TWO_PI*Age*F;
                return (FMath::Sin(A)+.25*FMath::Sin(2.002*A))*FMath::Min(1.,Age*160.)*FMath::Exp(-Age*13.);
            };
            const double Sample=Win?Note(0,493.88)+Note(.09,622.25)+Note(.18,739.99)+Note(.32,987.77):
                Note(0,Hz)+(Low?Note(.10,174.61):V.bCenter?.45*Note(.055,Hz*1.5):0.);
            PCM[I]=int16(9000.*Sample*FMath::Clamp((Duration-T)*40.,0.,1.));
        }
        auto* Sound=NewObject<USoundWaveProcedural>();
        Sound->SetSampleRate(Rate);
        Sound->NumChannels=1;
        Sound->Duration=Duration;
        Sound->QueueAudio(reinterpret_cast<const uint8*>(PCM.GetData()),PCM.Num()*sizeof(int16));
        if(auto* Audio=UGameplayStatics::SpawnSound2D(World,Sound,.65f))Audio->StopDelayed(Duration+.04f);
    }
}

struct FVoyagerRushCourse
{
    TWeakObjectPtr<AVoyagerShip> Pilot;
    int32 Epoch=0,System=0,Planet=0;
    FVector Origin=FVector::ZeroVector,Right=FVector::RightVector;
    Trial::Run Run;
    int64 Key() const {return int64(System)*Voyager::PlanetCount+Planet;}

    bool Build(AVoyagerShip* Ship,int32 Seed,double Now,FVoyagerRushView& V)
    {
        const auto& Spec=Settings();
        if(!Spec.Loaded)return false;
        Pilot=Ship;
        Epoch=Ship->GetFlightEpoch();
        System=Seed;
        Planet=Ship->NearestPlanetIndex();
        const FVector Start=Ship->GetActorLocation();
        const auto& Route=Spec.Routes[Voyager::Biome(System,Planet)];
        V.Course=Route.Name;
        V.RadiusCm=Spec.Rules.radius_cm;
        V.CoreCm=Spec.Rules.center_cm;
        V.LimitMs=Spec.Rules.limit_ms;
        V.ArmMs=Spec.Rules.arm_ms;
        V.Up=Voyager::SurfaceNormal(System,Planet,Start);
        const FQuat Facing=Voyager::TangentRotation(V.Up,Ship->GetActorForwardVector()).Quaternion();
        // A wall of mountains late in the route can push the launch gate too
        // high. Try a bounded fan on either side before refusing the request.
        for(double Yaw:{0.,24.,-24.,48.,-48.,78.,-78.})
        {
            const FQuat Frame=FQuat(V.Up,FMath::DegreesToRadians(Yaw))*Facing;
            V.Forward=Frame.GetForwardVector();
            Right=Frame.GetRightVector();
            Origin=Start+V.Forward*Spec.Lead;
            if(!TryHeading(Now,Spec,Route,V))continue;
            if(Yaw!=0.)UE_LOG(LogTemp,Display,TEXT("Skyline Rush diverted around terrain system=%d planet=%d yaw=%.0f"),System,Planet,Yaw);
            return true;
        }
        UE_LOG(LogTemp,Display,TEXT("Skyline Rush no clear approach system=%d planet=%d start=%s"),System,Planet,*Start.ToString());
        return false;
    }

    bool TryHeading(double Now,const FCourseSettings& Spec,const FSlalom& Route,FVoyagerRushView& V)
    {
        // Keep the course low. Check the flight floor (including water), the
        // swept width and nearby roofs. Raise both ends of a leg for ridges
        // between gates, then smooth the climbs in both directions.
        const int32 Mirror=(Voyager::PlanetSeed(System,Planet)&1)?1:-1;
        Trial::Point Gates[Trial::gate_count]{};
        int32 PreviousY=0;
        for(int32 I=0;I<Trial::gate_count;++I)
        {
            auto& Gate=Gates[I];
            Gate.x=I*Spec.Gap;
            Gate.y=Mirror*Route.Y[I];
            const int32 From=I?Gate.x-Spec.Gap:-Spec.Lead;
            int32 High=0;
            for(int32 J=0;J<=8;++J)
            {
                const double T=J/8.;
                const FVector Center=Origin+V.Forward*FMath::Lerp(double(From),double(Gate.x),T)
                    +Right*FMath::Lerp(double(PreviousY),double(Gate.y),T);
                const bool City=AVoyagerSettlement::IsWithinSite(System,Planet,Voyager::SurfaceNormal(System,Planet,Center),V.RadiusCm+4500.);
                for(int32 L=-1;L<=1;++L)
                {
                    const FVector Probe=Center+Right*(L*V.RadiusCm);
                    const double Height=Voyager::FlightAltitude(System,Planet,Probe);
                    High=FMath::Max(High,FMath::CeilToInt((City?Spec.Roof:Spec.Floor)-Height));
                }
            }
            Gate.z=High+Route.Z[I];
            if(I)Gates[I-1].z=FMath::Max(Gates[I-1].z,High);
            PreviousY=Gate.y;
        }
        const int32 MaxStep=Spec.Gap/3;
        for(int32 I=Trial::gate_count-2;I>=0;--I)Gates[I].z=FMath::Max(Gates[I].z,Gates[I+1].z-MaxStep);
        if(Gates[0].z>Spec.Lead)return false;
        for(int32 I=0;I<Trial::gate_count;++I)
        {
            auto& G=Gates[I];
            if(I)G.z=FMath::Max(G.z,Gates[I-1].z-MaxStep);
            V.Gates[I]=Origin+V.Forward*G.x+Right*G.y+V.Up*G.z;
        }
        V.Phase=ERushPhase::Ready;
        V.Started=V.EventTime=Now;
        return Trial::arm(Run,Spec.Rules,Gates,{-Spec.Lead,0,0},FMath::RoundToInt64(Now*1000.));
    }
};

UVoyagerRush::UVoyagerRush()
{
    PrimaryComponentTick.bCanEverTick=false;
    SetIsReplicatedByDefault(true);
}

void UVoyagerRush::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(UVoyagerRush,View,COND_OwnerOnly);
}

double UVoyagerRush::Now()const
{
    const auto* State=GetWorld()->GetGameState();
    return State?State->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();
}

int32 UVoyagerRush::ElapsedMs()const
{
    return View.Active()?FMath::Max(View.ElapsedMs,FMath::RoundToInt((Now()-View.Started)*1000.)):View.ElapsedMs;
}

float UVoyagerRush::FeedbackAge()const{return float(FMath::Max(0.,Now()-View.EventTime));}
float UVoyagerRush::ResultAge()const
{
    return View.Phase==ERushPhase::Won||View.Phase==ERushPhase::Expired?FeedbackAge():1000.f;
}

bool UVoyagerRush::CanEnter(const AVoyagerShip* Ship)
{
    if(!Ship||Ship->bCruising||Ship->WalkingDeck()||Ship->Hull<=0)return false;
    const auto* State=Ship->GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||VoyagerHollow::Near(State->SystemSeed,Ship->GetActorLocation()))return false;
    if(Voyager::IsCityPlanet(State->SystemSeed,Ship->NearestPlanetIndex())&&AVoyagerHangar::Inside(Ship->GetActorLocation()))return false;
    const double Alt=Ship->SurfaceAltitude();
    return Alt>=0.&&Alt<=Settings().Ceiling;
}

float UVoyagerRush::ThrottleLimit(float Normal,bool Boost)const
{
    // Give pilots time to release boost at the finish before restoring
    // the much higher free-flight thrust above valleys.
    if(!View.Active()&&!(View.Phase==ERushPhase::Won&&FeedbackAge()<2.f))return Normal;
    const auto& Spec=Settings();
    return Spec.Loaded?FMath::Min(Normal,float(Boost?Spec.Boost:Spec.Cruise)):Normal;
}

void UVoyagerRush::Toggle()
{
    const auto* PC=Cast<AVoyagerController>(GetOwner());
    if(!PC||PC->bMenuVisible||PC->bCityPhoneVisible||PC->bNavigationOpen||PC->bBackpackVisible)return;
    ServerToggle();
}

void UVoyagerRush::ServerToggle_Implementation()
{
    const double Time=Now();
    if(Time-LastRequest<.5)return;
    LastRequest=Time;
    auto* PC=Cast<AVoyagerController>(GetOwner());
    if(!PC)return;
    if(View.Active()){Cancel(TEXT("Skyline Rush cancelled. Press R to set another course."));return;}
    auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
    auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
    if(!Ship||Ship->GetController()!=PC||!PS)return;
    // Racing never grants immunity. A pilot hovering inside the batteries
    // needs the threat HUD, and a chance to climb before starting the timer.
    if(const auto* State=GetWorld()->GetGameState<AVoyagerState>();
        State&&Voyager::IsHostilePlanet(State->SystemSeed,Ship->NearestPlanetIndex())&&
        (State->BastionMask&7)!=7&&FVector::Distance(Ship->GetActorLocation(),AVoyagerBastion::Center())<160000.&&
        Ship->SurfaceAltitude()+1.<AVoyagerBastion::RushClearanceCm())
    {
        PC->Notify(FString::Printf(TEXT("Active batteries. Climb to %.0f m or fly clear before racing."),
            AVoyagerBastion::RushClearanceCm()*.01));
        return;
    }
    if(!CanEnter(Ship))
    {
        PC->Notify(TEXT("Skyline Rush requires manual flight below 3 km, outside the hangar."));
        return;
    }
    auto NextCourse=MakeShared<FVoyagerRushCourse>();
    FVoyagerRushView Initial;
    const int32 System=GetWorld()->GetGameState<AVoyagerState>()->SystemSeed;
    if(!NextCourse->Build(Ship,System,Time,Initial))
    {
        PC->Notify(TEXT("No clear route ahead. Climb or turn toward open sky and press R."));
        return;
    }
    Initial.BestScore=PS->RushRecords.FindRef(NextCourse->Key());
    Course=MoveTemp(NextCourse);
    View=MoveTemp(Initial);
    Publish();
}

void UVoyagerRush::Publish()
{
    GetOwner()->ForceNetUpdate();
    if(CastChecked<AVoyagerController>(GetOwner())->IsLocalController())OnRep_View();
}

void UVoyagerRush::OnRep_View()
{
    Chime(GetWorld(),View);
}

void UVoyagerRush::Cancel(const TCHAR* Reason)
{
    View=FVoyagerRushView();
    Course.Reset();
    Publish();
    if(Reason)CastChecked<AVoyagerController>(GetOwner())->Notify(Reason);
}

void UVoyagerRush::Observe()
{
    if(!View.Active()||!Course)return;
    auto* PC=CastChecked<AVoyagerController>(GetOwner());
    auto* Ship=Course->Pilot.Get();
    auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!Ship||!PS||PC->GetPawn()!=Ship||!State||State->bTransitioning||Course->System!=State->SystemSeed||
       Ship->GetFlightEpoch()!=Course->Epoch||Ship->Hull<=0||Ship->bCruising||Ship->WalkingDeck()||
       (Ship->bLanded&&View.Phase==ERushPhase::Racing))
    {
        Cancel(TEXT("Skyline Rush ended. Return to manual flight to start another run."));
        return;
    }
    const double Time=Now();
    const FVector Delta=Ship->GetActorLocation()-Course->Origin;
    if(Delta.ContainsNaN()||Delta.SizeSquared()>FMath::Square(1000000.))
    {
        Cancel(TEXT("Left the course. Press R to chart a new route."));
        return;
    }
    const Trial::Point Position{FMath::RoundToInt(Delta.Dot(View.Forward)),FMath::RoundToInt(Delta.Dot(Course->Right)),
                                FMath::RoundToInt(Delta.Dot(View.Up))};
    auto& Run=Course->Run;
    const auto Event=Trial::sample(Run,Position,FMath::RoundToInt64(Time*1000.));
    if(Event==Trial::Event::none)return;
    if(Event==Trial::Event::invalid){Cancel(TEXT("Route interrupted. Press R to retry."));return;}
    View.Next=Run.next;
    View.Score=Run.score;
    View.Streak=Run.streak;
    View.BestStreak=Run.best_streak;
    View.Centers=Run.centers;
    View.bMiss=Event==Trial::Event::miss;
    View.bCenter=Event==Trial::Event::center;
    View.ElapsedMs=Run.elapsed_ms;
    View.Started=Run.started_ms*.001;
    View.EventTime=Time;
    if(Run.stage==Trial::Stage::racing)View.Phase=ERushPhase::Racing;
    if(Event==Trial::Event::finish)
    {
        // Set terminal state before granting cargo. A repeated input packet or
        // a later frame cannot collect an additional reward for this finish.
        View.Phase=ERushPhase::Won;
        View.bRecord=Run.score>View.BestScore;
        if(View.bRecord)PS->RushRecords.Add(Course->Key(),Run.score);
        const int32 Before=PS->Minerals;
        PS->AddMinerals(View.bRecord?Run.reward:Run.rules.base_reward);
        View.Reward=PS->Minerals-Before;
        Course.Reset();
    }
    if(Event==Trial::Event::timeout)
    {
        View.Phase=ERushPhase::Expired;
        Course.Reset();
    }
    Publish();
}
