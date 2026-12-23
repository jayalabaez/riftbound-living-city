#pragma once
#include "livingcity/core/Core.h"

namespace lc::arsenal {
// Damage is per ray. A trigger pull spends one NPC round or cell_cost
// player cells, independent of the number of intersections.
struct Profile {
    i32 player_damage, player_ticks, cell_cost, pellets, spread_mdeg, range_cm, zoom_deg;
    i32 magazine, reload_ticks, drop_cells;
    i32 npc_damage, npc_range_cm, charge_ticks, cooldown_ticks, flank_cm;
};

constexpr bool valid(const Profile& p) {
    return p.player_damage>0 && p.player_damage<=500 && p.player_ticks>=2 && p.player_ticks<=120 &&
        p.cell_cost>0 && p.cell_cost<=24 && p.pellets>0 && p.pellets<=9 &&
        p.spread_mdeg>=0 && p.spread_mdeg<=12000 && (p.pellets==1)==(p.spread_mdeg==0) &&
        p.range_cm>=500 && p.range_cm<=300000 && p.zoom_deg>=15 && p.zoom_deg<=90 &&
        p.magazine>0 && p.magazine<=64 && p.reload_ticks>=10 && p.reload_ticks<=200 &&
        p.drop_cells>=p.cell_cost && p.drop_cells<=100 && p.npc_damage>0 && p.npc_damage<=60 &&
        p.npc_range_cm>=500 && p.npc_range_cm<=p.range_cm && p.charge_ticks>0 &&
        p.charge_ticks<=100 && p.cooldown_ticks>=5 && p.cooldown_ticks<=120 &&
        p.flank_cm>=120 && p.flank_cm<=800;
}

// Server only. Absolute 20 Hz deadlines work at either the patrol or
// reduced city update rate. Sight loss must never refill a partial mag.
struct Magazine {
    i32 shots=0, used=0, reload_until=0, next_shot=0;
    constexpr bool reloading(i32 now) const { return now<reload_until; }
    constexpr bool can_fire(i32 now) const { return now>=next_shot && !reloading(now); }
    constexpr bool fire(const Profile& p,i32 now) {
        if (!can_fire(now) || !valid(p)) return false;
        ++shots;
        next_shot=now+p.cooldown_ticks;
        if (++used>=p.magazine) {
            used=0;
            reload_until=now+p.reload_ticks;
        }
        return true;
    }
};

// Mirrored by patrol slot. Prefer protected reloads, otherwise take an
// exposed angle. Alternate sweeps before drifting too far from the post.
constexpr i32 side(i32 slot,i32 shots) { return ((slot+(shots/3))&1)?1:-1; }
enum class Move : u8 { idle, flank, hide, return_to_fire };
constexpr Move select(bool reloading, bool screen, bool lane) {
    if (reloading && screen) return Move::hide;
    return lane?Move::flank:Move::idle;
}
constexpr Move advance(Move move, bool reloading, bool arrived, bool blocked) {
    if (blocked) return Move::idle;
    if (move==Move::hide) return reloading?move:Move::return_to_fire;
    return arrived?Move::idle:move;
}
} // namespace lc::arsenal
