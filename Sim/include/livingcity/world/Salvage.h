#pragma once
#include "livingcity/world/Injury.h"

namespace lc::salvage {
struct Rules {
    i32 cells, reach_cm, recovery_cm, settle_ticks, grace_ticks, return_ticks, lifetime_ticks;
};
constexpr bool valid(Rules r) {
    return r.cells>0 && r.cells<=100 && r.reach_cm>=100 && r.reach_cm<=300 &&
           r.recovery_cm>=50 && r.recovery_cm<=r.reach_cm && r.settle_ticks>0 &&
           r.settle_ticks<=40 && r.grace_ticks>=r.settle_ticks && r.grace_ticks<=400 &&
           r.return_ticks>=20 && r.return_ticks<=240 &&
           r.lifetime_ticks>r.grace_ticks+r.return_ticks && r.lifetime_ticks<=2400;
}
enum class Transfer : u8 { none, recover, collect };
struct Result {
    Transfer action=Transfer::none;
    i32 cells=0;
    bool give_carbine=false;
};
// One decision per interaction, consumed immediately by the authority. Age
// and distances come from the world, never from a client or a physics prop.
constexpr Result claim(Rules r, i32 age, i32 cm, bool available, bool clear,
                       bool original_owner, i32 after_aid, bool has_carbine, i32 cells) {
    if (!available || !clear || !valid(r) || age<r.settle_ticks ||
        age>=r.lifetime_ticks || cm<0) return {};
    if (original_owner) {
        if (after_aid<r.grace_ticks || after_aid>=r.grace_ticks+r.return_ticks ||
            cm>r.recovery_cm) return {};
        return {Transfer::recover};
    }
    if (cm>r.reach_cm || cells<0 || cells>999 || (cells==999 && has_carbine)) return {};
    return {Transfer::collect, cells>999-r.cells?999-cells:r.cells, !has_carbine};
}
}
