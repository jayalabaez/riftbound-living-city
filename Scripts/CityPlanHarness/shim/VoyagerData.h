// Host-compile shim: the one symbol VoyagerCityPlan.h needs, copied verbatim from
// Source/Riftbound/VoyagerData.h. Kept byte-identical so the test stream matches the game.
#pragma once
#include "CoreMinimal.h"
namespace Voyager
{
    inline uint32 Hash(uint32 Value){Value^=Value>>16;Value*=0x7feb352d;Value^=Value>>15;Value*=0x846ca68b;return Value^(Value>>16);}
}
