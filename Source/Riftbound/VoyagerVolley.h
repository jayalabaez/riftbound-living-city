#pragma once
#include "Engine/DamageEvents.h"

// Pellet groups still hit individual body regions. Only the final group
// for this victim (or an earlier lethal group) should report the crime.
struct FVoyagerVolleyHit final : FPointDamageEvent
{
    using FPointDamageEvent::FPointDamageEvent;
    static constexpr int32 Id=0x56534c56;
    virtual int32 GetTypeID() const override{return Id;}
    virtual bool IsOfType(int32 Other) const override{return Other==Id||FPointDamageEvent::IsOfType(Other);}
};
