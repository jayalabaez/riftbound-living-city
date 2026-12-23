#pragma once

#include "livingcity/core/Core.h"

namespace lc::bodytrace {

// Endpoints in millimetres in the shot frame. The shot follows +X from
// the origin. Keep large planet coordinates out of all distance products.
struct Point { i32 x, y, z; };
inline constexpr i32 miss = -1;

// Earliest whole millimetre inside a swept sphere. Project the capsule axis
// onto the transverse plane to find a point inside, then bisect the convex
// interval back to its front face. Includes both rounded ends and spheres.
constexpr i32 intersect(Point a, Point b, i32 radius, i32 length) {
    if (radius <= 0 || radius > 500 || length < 0 || length > 10000000) return miss;
    const i64 dx = i64(b.x) - a.x, dy = i64(b.y) - a.y, dz = i64(b.z) - a.z;
    if (dx < -3000 || dx > 3000 || dy < -3000 || dy > 3000 || dz < -3000 || dz > 3000) return miss;
    if ((a.x < -radius && b.x < -radius) || (a.x > length + radius && b.x > length + radius) ||
        (a.y < -radius && b.y < -radius) || (a.y > radius && b.y > radius) ||
        (a.z < -radius && b.z < -radius) || (a.z > radius && b.z > radius)) return miss;

    const i64 transverse = dy*dy + dz*dz, squared = transverse + dx*dx;
    const i64 side = -(a.y*dy + a.z*dz);
    const i64 r2 = i64(radius)*radius;
    const auto inside = [&](i32 x) {
        const i64 offset = i64(x) - a.x;
        const i64 dot = offset*dx + side;
        const i64 q = offset*offset + i64(a.y)*a.y + i64(a.z)*a.z - r2;
        if (dot <= 0) return q <= 0;
        if (dot >= squared) return q - 2*dot + squared <= 0;
        return q*squared <= dot*dot;
    };
    const i32 first = a.x < b.x ? a.x : b.x;
    i32 lo = first > radius ? first - radius : 0;
    if (inside(lo)) return lo;
    const i64 t = side < 0 ? 0 : side > transverse ? transverse : side;
    const i32 mid = transverse ? a.x + i32((dx*t)/transverse) : first;
    i32 hi = mid < 0 ? 0 : mid > length ? length : mid;
    if (!inside(hi)) {
        hi += dx < 0 ? -1 : 1;
        if (hi < lo || hi > length || !inside(hi)) return miss;
    }
    while (hi - lo > 1) {
        const i32 probe = lo + (hi - lo)/2;
        if (inside(probe)) hi = probe;
        else lo = probe;
    }
    return hi;
}

} // namespace lc::bodytrace
