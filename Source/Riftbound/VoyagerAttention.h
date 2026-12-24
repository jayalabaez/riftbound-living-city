#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;

// Cosmetic only. One small state on the existing mesh, no extra animation
// instance, queries, timeline or replicated state.
struct FVoyagerAttention
{
    void Reset();
    void Sample(float Delta,double Time,uint32 Seed,bool Talking,bool Walking,
                const FVector& PartnerInMesh,float ReplyRemaining,int32 ReplyCharacters,float SpeechOpening);
    void Apply(const USkeletalMesh& Asset,TArray<FTransform>& Pose) const;
    bool Active=false,Attending=false;
    float JawDegrees=0.f;
private:
    double HeadYaw=0.,HeadPitch=0.,Lean=0.;
    double EyeYaw=0.,EyePitch=0.,Convergence=0.;
    float Age=0.f,Duration=0.f,LastReply=0.f;
};
