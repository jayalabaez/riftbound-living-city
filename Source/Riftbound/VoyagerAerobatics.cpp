#include "VoyagerAerobatics.h"
#include "VoyagerShip.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace VoyagerAerobatics
{
const FTuning& Settings()
{
    static const FTuning Tuning=[]
    {
        FTuning Out;
        FString Text;
        TSharedPtr<FJsonObject> Json;
        if(!FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/peregrine_flight.json")))||
           !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json.IsValid())
        {
            UE_LOG(LogTemp,Warning,TEXT("VOYAGER using fallback Peregrine tuning. Check peregrine_flight.json"));
            return Out;
        }
        auto Read=[&](const TCHAR* Key,float& Field,double Low,double High,double Unit=1.)
        {
            double Value;
            if(Json->TryGetNumberField(Key,Value)&&FMath::IsFinite(Value))
                Field=float(FMath::Clamp(Value,Low,High)*Unit);
        };
        Read(TEXT("roll_seconds"),Out.RollTime,.7,3.);
        Read(TEXT("loop_seconds"),Out.LoopTime,1.5,6.);
        Read(TEXT("recovery_seconds"),Out.Recovery,.5,8.);
        Read(TEXT("entry_clearance_m"),Out.EntryHeight,25.,500.,100.);
        Read(TEXT("roll_offset_m"),Out.RollOffset,20.,150.,100.);
        Read(TEXT("maneuver_minimum_m_s"),Out.MinSpeed,75.,350.,100.);
        Read(TEXT("combat_forward_m_s"),Out.CombatSpeed,80.,500.,100.);
        Read(TEXT("combat_strafe_lift_m_s"),Out.CombatLateral,25.,250.,100.);
        Read(TEXT("combat_braking_seconds"),Out.BrakeTime,.05,.5);
        return Out;
    }();
    return Tuning;
}

double Bank(uint8 Kind,double Phase)
{
    const double Direction=Kind==Left?1.:-1.;
    return Direction*(2.*UE_PI)*Phase*Phase*(3.-2.*Phase);
}

FVector Advance(FVoyagerManeuver& State,float Seconds,float Speed,FQuat& Orientation)
{
    const FTuning& T=Settings();
    const double Duration=T.Duration(State.Kind);
    const double A=State.Elapsed/Duration;
    State.Elapsed+=Seconds;
    const double B=FMath::Min(1.,State.Elapsed/Duration);
    const double ForwardSpeed=FMath::Max(Speed,T.MinSpeed);
    const double Tau=2.*UE_PI;
    FVector Delta;
    if(State.Kind==Loop)
    {
        // Difference of two exact arc positions. No Euler pitch singularity
        // at the verticals or accumulated integration error over the circle.
        const double Radius=ForwardSpeed*Duration/Tau;
        Delta={Radius*(FMath::Sin(Tau*B)-FMath::Sin(Tau*A)),0,
               Radius*(FMath::Cos(Tau*A)-FMath::Cos(Tau*B))};
        Orientation=State.Basis*FQuat(FVector::RightVector,-Tau*B);
    }
    else
    {
        const double Side=State.Kind==Left?-1.:1.;
        // Cycloid in the transverse plane. Lateral velocity vanishes at
        // either endpoint, with the largest dodge at the inverted apex.
        const double R=T.RollOffset/Tau;
        const double Bend=FMath::Sin(Tau*B);
        Delta={ForwardSpeed*Duration*(B-A),Side*R*(Tau*(B-A)-Bend+FMath::Sin(Tau*A)),
               R*(FMath::Cos(Tau*A)-FMath::Cos(Tau*B))};
        const FQuat Pitch(FVector::RightVector,-.16*Bend);
        const FQuat Yaw(FVector::UpVector,Side*.11*(1.-FMath::Cos(Tau*B)));
        Orientation=State.Basis*Yaw*Pitch*FQuat(FVector::ForwardVector,Bank(State.Kind,B));
    }
    if(B>=1.-1.e-5)
    {
        State.Kind=0;
        Orientation=State.Basis;
    }
    return State.Basis.RotateVector(Delta);
}
}
