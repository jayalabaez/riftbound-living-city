#pragma once

#include "livingcity/core/Core.h"

namespace lc::rush {
inline constexpr i32 gate_count = 8;

// Local centimetres. +X follows the course, Y and Z place the gate centres.
struct Point { i32 x = 0, y = 0, z = 0; };

struct Rules {
    i32 radius_cm = 5000, center_cm = 1700;
    i32 limit_ms = 65000, arm_ms = 90000;
    i32 base_reward = 30, max_reward = 100;
};

enum class Stage : u8 { idle, armed, racing, won, expired, invalid };
enum class Event : u8 { none, miss, gate, center, finish, timeout, invalid };

struct Run {
    Stage stage = Stage::idle;
    i32 next = 0, streak = 0, best_streak = 0, centers = 0;
    i32 elapsed_ms = 0, score = 0, reward = 0;
    Rules rules{};
    Point gates[gate_count]{};
    Point previous{};
    i64 previous_ms = 0, started_ms = 0;
};

constexpr bool valid(const Rules& r) {
    return r.center_cm > 0 && r.center_cm < r.radius_cm && r.radius_cm <= 100000
        && r.limit_ms > 0 && r.limit_ms <= 3600000 && r.arm_ms > 0 && r.arm_ms <= 3600000
        && r.base_reward >= 0 && r.base_reward <= r.max_reward && r.max_reward <= 10000;
}

namespace detail {
constexpr bool bounded(Point p) {
    constexpr i32 extent = 1000000;
    return p.x >= -extent && p.x <= extent && p.y >= -extent && p.y <= extent
        && p.z >= -extent && p.z <= extent;
}

// Exact circle inclusion at the gate plane. y/d and z/d are the signed
// transverse offsets. Squaring the raw numerators can overflow on long
// sweeps. Split into whole centimetres and remainders, then compare the
// squared distance times d, rounding only the last fraction upward.
constexpr bool inside(i64 y, i64 z, i64 d, i64 radius) {
    const i64 qy = y / d, qz = z / d;
    const i64 ry = y % d, rz = z % d;
    const i64 remaining = radius * radius - qy * qy - qz * qz;
    if (remaining < 0) return false;
    return 2 * (qy * ry + qz * rz) + (ry * ry + rz * rz + d - 1) / d <= remaining * d;
}

constexpr Event expire(Run& run, i32 limit) {
    run.stage = Stage::expired;
    run.elapsed_ms = limit;
    return Event::timeout;
}

constexpr Event finish(Run& run, i32 elapsed) {
    constexpr i32 completion = 100 * gate_count;
    constexpr i32 extra = 50 * gate_count * (gate_count + 1) / 2 + 1000;
    const Rules& r = run.rules;
    // Full time bonus through the first quarter of the allowed time.
    const i32 window = r.limit_ms - r.limit_ms / 4;
    const i32 left = r.limit_ms - elapsed;
    run.stage = Stage::won;
    run.elapsed_ms = elapsed;
    run.score += left >= window ? 1000 : i32(i64(left) * 1000 / window);
    run.reward = r.base_reward + (r.max_reward - r.base_reward) * (run.score - completion) / extra;
    return Event::finish;
}
} // namespace detail

inline bool arm(Run& run, const Rules& rules, const Point (&gates)[gate_count], Point start, i64 now_ms) {
    const i32 spacing = gates[1].x;
    bool ok = valid(rules) && now_ms >= 0 && detail::bounded(start) && start.x < 0 && spacing > 0;
    for (i32 i = 0; i < gate_count && ok; ++i)
        ok = detail::bounded(gates[i]) && gates[i].x == i64(i) * spacing;
    if (!ok) {
        run = {};
        run.stage = Stage::invalid;
        return false;
    }
    Run fresh{};
    fresh.stage = Stage::armed;
    fresh.rules = rules;
    for (i32 i = 0; i < gate_count; ++i) fresh.gates[i] = gates[i];
    fresh.previous = start;
    fresh.previous_ms = fresh.started_ms = now_ms;
    run = fresh;
    return true;
}

// Feed continuous authoritative movement only. The host cancels on warp,
// respawn or a change of pilot. Several gates may pass in one step. In that
// case return the final event and expose all progress through run.next.
// Only Event::finish authorizes a payout, never a poll of the won stage.
inline Event sample(Run& run, Point current, i64 now_ms) {
    if (run.stage != Stage::armed && run.stage != Stage::racing) return Event::none;
    if (now_ms < run.previous_ms || !detail::bounded(current)) {
        run.stage = Stage::invalid;
        return Event::invalid;
    }
    const Point from = run.previous;
    const i64 last_ms = run.previous_ms;
    run.previous = current;
    run.previous_ms = now_ms;
    const i64 dx = current.x - from.x;
    const i64 dt = now_ms - last_ms;
    const Rules& r = run.rules;
    i32 limit = run.stage == Stage::armed ? r.arm_ms : r.limit_ms;
    Event event = Event::none;
    while (run.next < gate_count) {
        const Point& gate = run.gates[run.next];
        // Strictly behind to on-or-beyond only. After a miss the pilot can
        // loop back without triggering another miss on the reverse crossing.
        if (from.x >= gate.x || current.x < gate.x) break;
        const i64 travel = gate.x - from.x;
        const i64 crossing = last_ms + (dt / dx) * travel + ((dt % dx) * travel + dx / 2) / dx;
        if (crossing - run.started_ms > limit) return detail::expire(run, limit);
        const i64 y = (from.y - gate.y) * (dx - travel) + (current.y - gate.y) * travel;
        const i64 z = (from.z - gate.z) * (dx - travel) + (current.z - gate.z) * travel;
        if (!detail::inside(y, z, dx, r.radius_cm)) {
            run.streak = 0;
            event = Event::miss;
            break;
        }
        if (run.stage == Stage::armed) {
            run.stage = Stage::racing;
            run.started_ms = crossing;
            limit = r.limit_ms;
        }
        const bool center = detail::inside(y, z, dx, r.center_cm);
        event = center ? Event::center : Event::gate;
        if (center) ++run.centers;
        run.streak = center ? run.streak + 1 : 0;
        if (run.streak > run.best_streak) run.best_streak = run.streak;
        run.score += 100 + 50 * run.streak;
        if (++run.next == gate_count) return detail::finish(run, i32(crossing - run.started_ms));
    }
    if (now_ms - run.started_ms >= limit) return detail::expire(run, limit);
    run.elapsed_ms = i32(now_ms - run.started_ms);
    return event;
}
} // namespace lc::rush
