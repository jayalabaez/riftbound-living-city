#pragma once

#include "livingcity/core/Core.h"

namespace lc::bastion {

// One step per 20 Hz sim tick. Zero initialization leaves an unconfigured
// emplacement inert. Weapon ranges, health and timings come from city data.
struct Rules {
    i32 hp = 0, damage = 0, range_cm = 0;
    i32 charge_ticks = 0, cooldown_ticks = 0, reward = 0;
    i32 patrol_cm_s = 0, memory_ticks = 0;
};

constexpr bool valid(const Rules& r) {
    return r.hp > 0 && r.hp <= 100000 && r.damage > 0 && r.damage <= 10000
        && r.range_cm > 0 && r.range_cm <= 1000000
        && r.charge_ticks > 0 && r.charge_ticks <= 1200
        && r.cooldown_ticks > 0 && r.cooldown_ticks <= 1200
        && r.reward >= 0 && r.reward <= 10000
        && r.patrol_cm_s >= 0 && r.patrol_cm_s <= 3000
        && r.memory_ticks >= 0 && r.memory_ticks <= 1200;
}

struct State {
    i32 hp = 0, target = -1;
    i32 charge_left = 0, cooldown_left = 0, memory_left = 0;
};

enum class Move : u8 { hold, patrol, chase, search };
struct Decision {
    bool begin = false, fire = false;
    Move move = Move::hold;
};
struct Hit {
    i32 applied = 0, reward = 0;
    bool killed = false;
};

constexpr State spawn(const Rules& r) {
    State s;
    if (valid(r)) s.hp = r.hp;
    return s;
}

// Pass a stable target ID on clear sight, -1 when occluded. Record the
// observed position for pursuit, and freeze a separate aim point on begin.
// Fire authorizes one trace to that point. Only a clear intersection with
// the original target can deal damage, so movement can evade a live lock.
constexpr Decision step(State& s, const Rules& r, bool tower, i32 visible_id, i32 distance_cm) {
    Decision out;
    if (s.hp <= 0 || !valid(r)) {
        s = State{s.hp > 0 ? s.hp : 0};
        return out;
    }
    if (s.cooldown_left > 0) --s.cooldown_left;
    if (visible_id < 0 || distance_cm < 0) {
        s.charge_left = 0;
        s.target = -1;
        if (!tower && s.memory_left > 0) {
            --s.memory_left;
            out.move = Move::search;
        } else if (!tower) {
            out.move = Move::patrol;
        }
        return out;
    }

    if (s.target != visible_id) s.charge_left = 0;
    s.target = visible_id;
    s.memory_left = tower ? 0 : r.memory_ticks;
    if (distance_cm > r.range_cm) {
        s.charge_left = 0;
        if (!tower) out.move = Move::chase;
        return out;
    }
    if (s.cooldown_left > 0) return out;
    if (s.charge_left == 0) {
        s.charge_left = r.charge_ticks;
        out.begin = true;
    } else if (--s.charge_left == 0) {
        s.cooldown_left = r.cooldown_ticks;
        out.fire = true;
    }
    return out;
}

// Only the live-to-dead transition can issue a reward. Clear pending
// shots as part of the same transition, including a last-tick interruption.
constexpr Hit hit(State& s, const Rules& r, i32 damage) {
    if (s.hp <= 0 || damage <= 0 || !valid(r)) return {};
    if (damage < s.hp) {
        s.hp -= damage;
        return {damage, 0, false};
    }
    const i32 applied = s.hp;
    s = {};
    return {applied, r.reward, true};
}

// The same address identifies the standing pilot and its seat. The ground
// actor disappears only after a live pilot completes an uninterrupted climb.
enum class Dispatch : u8 { waiting, running, boarding, flying, grounded };
struct Crew {
    Dispatch phase = Dispatch::waiting;
    i32 memory = 0, climb = 0;
};
constexpr Dispatch dispatch(Crew& c, bool craft, bool pilot, bool mobile,
                            bool sees_enemy, bool at_ladder, i32 memory, i32 climb) {
    if (!craft || c.phase == Dispatch::grounded) return c.phase = Dispatch::grounded;
    if (c.phase == Dispatch::flying) return c.phase;
    if (!pilot) return c.phase = Dispatch::grounded;
    if (sees_enemy) c.memory = memory;
    else if (c.memory > 0) --c.memory;
    if (!mobile || c.memory <= 0 || !at_ladder) {
        c.climb = 0;
        return c.phase = mobile && c.memory > 0 ? Dispatch::running : Dispatch::waiting;
    }
    if (++c.climb >= climb) return c.phase = Dispatch::flying;
    return c.phase = Dispatch::boarding;
}

// Per-post save delta. The original nine polar defenders retain their own
// save field. A lost airborne craft consumes its pilot in the same event.
enum Loss : u8 { battery = 1, pilot = 2, fighter = 4, hunter = 8, bunk_a = 16, bunk_b = 32 };
constexpr u8 loss(u8 previous, u8 unit, bool airborne) {
    return static_cast<u8>(previous | unit | (unit == fighter && airborne ? pilot : 0));
}

} // namespace lc::bastion
