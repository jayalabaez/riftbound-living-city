#pragma once
#include "livingcity/core/Core.h"
#include "livingcity/core/Rng.h"
#include <algorithm>
#include <span>

namespace lc {
// Cityfall (D-051): a cooperative siege of a city by a directed horde. This header owns the
// rules and nothing else: shields and health, weapons and hit zones, the monster table, the
// weather, and the director that spawns squads out of sight, assigns them sectors around the
// players, closes the ring during a peak and always leaves one sector open. The host owns the
// arena grid, the actors and every array; everything here is integer, seeded and
// allocation-free, so the same seed and the same reports give the same siege on every machine.
//
// Units: centi-points (cp) for shield, health and damage, so a 20 points-per-second regeneration
// is exact at the 20 Hz tick; centimetres and cells for space; milliseconds for weapon timing,
// which is finer than a tick.
constexpr i32 SiegeTicksPerSecond = 20;

// ---------------------------------------------------------------- shield and health
enum class SiegeDamage : u8 { Kinetic = 0, Acid = 1, Electric = 2, Impact = 3, Count };
enum class SiegeLife : u8 { Alive = 0, Downed = 1, Dead = 2 };
struct SiegeVitalsRules {
    i32 maxShieldCp = 10000, maxHealthCp = 10000;
    i32 regenDelayTicks = 120;       // 6 s without damage before the shield returns
    i32 regenCpPerTick = 100;        // 20 points a second
    i32 bleedOutTicks = 400;         // 20 s downed
    i32 reviveTicks = 70;            // 3.5 s of uninterrupted help
    i32 reviveHealthCp = 3000;
    i32 acidTicks = 60, acidCpPerTick = 15;
    i32 staggerCp = 1500;            // an impact at least this large staggers
};
struct SiegeVitals {
    i32 shieldCp = 10000, healthCp = 10000;
    i32 sinceDamageTicks = 0, bleedTicks = 0, reviveTicks = 0, acidTicksLeft = 0;
    SiegeLife life = SiegeLife::Alive;
};
struct SiegeDamageResult { i32 shieldLostCp = 0, healthLostCp = 0; bool downed = false, staggered = false; };
inline bool ValidSiegeVitalsRules(const SiegeVitalsRules& r) {
    return r.maxShieldCp >= 0 && r.maxShieldCp <= 1000000 && r.maxHealthCp >= 100 && r.maxHealthCp <= 1000000 &&
        r.regenDelayTicks >= 0 && r.regenCpPerTick >= 0 && r.bleedOutTicks >= 1 && r.reviveTicks >= 1 &&
        r.reviveHealthCp >= 100 && r.reviveHealthCp <= r.maxHealthCp && r.acidTicks >= 0 && r.acidCpPerTick >= 0 && r.staggerCp >= 1;
}
inline SiegeVitals FreshSiegeVitals(const SiegeVitalsRules& r) {
    SiegeVitals v; v.shieldCp = r.maxShieldCp; v.healthCp = r.maxHealthCp; return v;
}
// The shield absorbs first. Electricity burns twice its amount of shield and halves on flesh;
// acid sends half past the shield and keeps burning; an impact staggers.
inline SiegeDamageResult ApplySiegeDamage(SiegeVitals& v, const SiegeVitalsRules& rules, i32 amountCp, SiegeDamage type) {
    SiegeDamageResult out;
    if (!ValidSiegeVitalsRules(rules) || amountCp <= 0 || v.life != SiegeLife::Alive || static_cast<i32>(type) >= static_cast<i32>(SiegeDamage::Count)) return out;
    const i64 amount = std::min<i64>(amountCp, 100000000);
    i64 toShield = amount, toHealth = 0;
    if (type == SiegeDamage::Acid) { toHealth = amount / 2; toShield = amount - toHealth; v.acidTicksLeft = rules.acidTicks; }
    const i64 shieldRate = type == SiegeDamage::Electric ? 2 : 1;
    const i64 burned = std::min<i64>(v.shieldCp, toShield * shieldRate);
    i64 through = toShield - burned / shieldRate;
    if (type == SiegeDamage::Electric) through /= 2;
    toHealth += through;
    const i64 hurt = std::min<i64>(v.healthCp, toHealth);
    v.shieldCp -= static_cast<i32>(burned); v.healthCp -= static_cast<i32>(hurt);
    v.sinceDamageTicks = 0;
    out.shieldLostCp = static_cast<i32>(burned); out.healthLostCp = static_cast<i32>(hurt);
    out.staggered = type == SiegeDamage::Impact && amount >= rules.staggerCp;
    if (v.healthCp <= 0) { v.healthCp = 0; v.life = SiegeLife::Downed; v.bleedTicks = rules.bleedOutTicks; v.reviveTicks = 0; v.acidTicksLeft = 0; out.downed = true; }
    return out;
}
inline i32 HealSiege(SiegeVitals& v, const SiegeVitalsRules& rules, i32 cp) {
    if (cp <= 0 || v.life != SiegeLife::Alive) return 0;
    const i32 healed = std::min(cp, std::max(0, rules.maxHealthCp - v.healthCp));
    v.healthCp += healed; return healed;
}
// One 20 Hz tick. shieldRegenPermille is the weather's word on regeneration.
inline void TickSiegeVitals(SiegeVitals& v, const SiegeVitalsRules& rules, i32 shieldRegenPermille, bool beingRevived) {
    if (!ValidSiegeVitalsRules(rules)) return;
    if (v.life == SiegeLife::Alive) {
        if (v.acidTicksLeft > 0) {
            --v.acidTicksLeft;
            v.healthCp -= std::min(v.healthCp, rules.acidCpPerTick);
            v.sinceDamageTicks = 0;
            if (v.healthCp <= 0) { v.life = SiegeLife::Downed; v.bleedTicks = rules.bleedOutTicks; v.reviveTicks = 0; v.acidTicksLeft = 0; return; }
        }
        if (v.sinceDamageTicks < 1000000) ++v.sinceDamageTicks;
        if (v.sinceDamageTicks > rules.regenDelayTicks && v.shieldCp < rules.maxShieldCp) {
            const i64 regen = i64(rules.regenCpPerTick) * std::clamp(shieldRegenPermille, 0, 4000) / 1000;
            v.shieldCp = static_cast<i32>(std::min<i64>(rules.maxShieldCp, v.shieldCp + regen));
        }
    } else if (v.life == SiegeLife::Downed) {
        if (beingRevived) {
            if (++v.reviveTicks >= rules.reviveTicks) { v.life = SiegeLife::Alive; v.healthCp = rules.reviveHealthCp; v.shieldCp = 0; v.sinceDamageTicks = 0; v.reviveTicks = 0; v.bleedTicks = 0; }
        } else {
            v.reviveTicks = 0;
            if (--v.bleedTicks <= 0) { v.bleedTicks = 0; v.life = SiegeLife::Dead; }
        }
    }
}

// ---------------------------------------------------------------- weapons
enum class SiegeWeapon : u8 { Pistol = 0, Shotgun, Smg, Rifle, ArcRifle, Cryo, Launcher, Rail, Count };
constexpr i32 SiegeWeaponCount = static_cast<i32>(SiegeWeapon::Count);
enum class SiegeZone : u8 { Head = 0, Torso = 1, Limb = 2 };
struct SiegeWeaponRule {
    i32 damageCp = 2400, pellets = 1, intervalMs = 280, magazine = 12, reloadMs = 1400;
    i32 rangeCm = 6000, falloffStartCm = 2500, spreadMilliRad = 8;
    SiegeDamage type = SiegeDamage::Kinetic;
    i32 headPermille = 2500, limbPermille = 700, piercePermille = 0;
    i32 staggerCp = 0, structureDamage = 0, blastRadiusCm = 0, chainTargets = 0, slowPermille = 0;
    i32 reserveMax = -1;             // -1: the sidearm never runs dry
    i32 stage = 0;                   // the director stage from which it is found
};
inline bool ValidSiegeWeaponRule(const SiegeWeaponRule& r) {
    return r.damageCp >= 1 && r.damageCp <= 10000000 && r.pellets >= 1 && r.pellets <= 16 && r.intervalMs >= 20 && r.intervalMs <= 10000 &&
        r.magazine >= 1 && r.magazine <= 500 && r.reloadMs >= 100 && r.reloadMs <= 20000 && r.rangeCm >= 100 && r.rangeCm <= 1000000 &&
        r.falloffStartCm >= 0 && r.falloffStartCm <= r.rangeCm && r.spreadMilliRad >= 0 && r.spreadMilliRad <= 500 &&
        static_cast<i32>(r.type) < static_cast<i32>(SiegeDamage::Count) && r.headPermille >= 1000 && r.headPermille <= 10000 &&
        r.limbPermille >= 100 && r.limbPermille <= 1000 && r.piercePermille >= 0 && r.piercePermille <= 1000 && r.staggerCp >= 0 &&
        r.structureDamage >= 0 && r.blastRadiusCm >= 0 && r.chainTargets >= 0 && r.chainTargets <= 8 && r.slowPermille >= 0 && r.slowPermille <= 900 &&
        r.reserveMax >= -1 && r.stage >= 0;
}
// The shipped table; siege_weapons.json overrides any field. Pistol first: it is what a
// survivor starts with, precise and patient, and the only weapon with endless reserve.
inline SiegeWeaponRule DefaultSiegeWeapon(SiegeWeapon weapon) {
    SiegeWeaponRule r;
    switch (weapon) {
    case SiegeWeapon::Pistol: break;
    case SiegeWeapon::Shotgun: r = {1500, 8, 850, 6, 2600, 2200, 600, 70, SiegeDamage::Impact, 1600, 800, 0, 2200, 60, 0, 0, 0, 48, 0}; break;
    case SiegeWeapon::Smg: r = {1300, 1, 75, 32, 1900, 4500, 1500, 28, SiegeDamage::Kinetic, 1800, 750, 0, 0, 0, 0, 0, 0, 320, 1}; break;
    case SiegeWeapon::Rifle: r = {2600, 1, 110, 30, 2300, 9000, 4000, 12, SiegeDamage::Kinetic, 2200, 750, 300, 0, 0, 0, 0, 0, 240, 1}; break;
    case SiegeWeapon::ArcRifle: r = {2200, 1, 320, 18, 2600, 5000, 3000, 10, SiegeDamage::Electric, 1500, 900, 500, 600, 0, 0, 3, 0, 108, 2}; break;
    case SiegeWeapon::Cryo: r = {700, 1, 60, 80, 3000, 1600, 900, 40, SiegeDamage::Kinetic, 1000, 1000, 0, 0, 0, 0, 0, 600, 240, 2}; break;
    case SiegeWeapon::Launcher: r = {9000, 1, 1300, 4, 3400, 8000, 8000, 6, SiegeDamage::Impact, 1000, 1000, 600, 3000, 450, 600, 0, 0, 16, 3}; break;
    case SiegeWeapon::Rail: r = {16000, 1, 1800, 3, 3800, 30000, 30000, 0, SiegeDamage::Kinetic, 3000, 900, 1000, 2500, 120, 0, 0, 0, 15, 4}; break;
    default: break;
    }
    return r;
}
// Damage of one pellet on a zone at a distance against armour. Full to the falloff start, then
// linear down to 40% at the range, nothing beyond; a head hit ignores half the armour.
inline i32 SiegeWeaponDamageCp(const SiegeWeaponRule& rule, SiegeZone zone, i32 distanceCm, i32 armourPermille) {
    if (!ValidSiegeWeaponRule(rule) || distanceCm < 0 || distanceCm > rule.rangeCm) return 0;
    i64 damage = rule.damageCp;
    if (distanceCm > rule.falloffStartCm && rule.rangeCm > rule.falloffStartCm)
        damage = damage * (1000 - i64(600) * (distanceCm - rule.falloffStartCm) / (rule.rangeCm - rule.falloffStartCm)) / 1000;
    damage = damage * (zone == SiegeZone::Head ? rule.headPermille : zone == SiegeZone::Limb ? rule.limbPermille : 1000) / 1000;
    i64 armour = i64(std::clamp(armourPermille, 0, 950)) * (1000 - rule.piercePermille) / 1000;
    if (zone == SiegeZone::Head) armour /= 2;
    damage = damage * (1000 - armour) / 1000;
    return static_cast<i32>(std::clamp<i64>(damage, 1, 100000000));
}
// The head bursts when the fatal hit lands on it and is at least the monster's burst threshold.
inline bool SiegeHeadBursts(SiegeZone zone, i32 damageCp, i32 healthBeforeCp, i32 burstCp) {
    return zone == SiegeZone::Head && damageCp >= healthBeforeCp && damageCp >= burstCp && healthBeforeCp > 0;
}
struct SiegeFireState { i32 magazine = 0, reserve = 0, cooldownMs = 0, reloadMs = 0; };
inline SiegeFireState FreshSiegeFireState(const SiegeWeaponRule& rule) {
    SiegeFireState s; s.magazine = rule.magazine; s.reserve = rule.reserveMax < 0 ? 0 : rule.reserveMax / 2; return s;
}
inline void FinishSiegeReload(SiegeFireState& s, const SiegeWeaponRule& rule) {
    const i32 want = rule.magazine - s.magazine;
    const i32 take = rule.reserveMax < 0 ? want : std::min(want, s.reserve);
    s.magazine += take; if (rule.reserveMax >= 0) s.reserve -= take;
}
inline void AdvanceSiegeFire(SiegeFireState& s, const SiegeWeaponRule& rule, i32 dtMs) {
    if (dtMs <= 0) return;
    s.cooldownMs = std::max(0, s.cooldownMs - dtMs);
    if (s.reloadMs > 0) { s.reloadMs -= dtMs; if (s.reloadMs <= 0) { s.reloadMs = 0; FinishSiegeReload(s, rule); } }
}
inline bool StartSiegeReload(SiegeFireState& s, const SiegeWeaponRule& rule) {
    if (s.reloadMs > 0 || s.magazine >= rule.magazine || (rule.reserveMax >= 0 && s.reserve <= 0)) return false;
    s.reloadMs = rule.reloadMs; return true;
}
// toleranceMs forgives a client whose clock runs a little ahead of the server's.
inline bool TrySiegeFire(SiegeFireState& s, const SiegeWeaponRule& rule, i32 toleranceMs) {
    if (!ValidSiegeWeaponRule(rule) || s.reloadMs > 0 || s.magazine <= 0 || s.cooldownMs > std::max(0, toleranceMs)) return false;
    --s.magazine; s.cooldownMs = rule.intervalMs; return true;
}
inline i32 AddSiegeAmmo(SiegeFireState& s, const SiegeWeaponRule& rule, i32 rounds) {
    if (rule.reserveMax < 0 || rounds <= 0) return 0;
    const i32 added = std::min(rounds, std::max(0, rule.reserveMax - s.reserve)); s.reserve += added; return added;
}

// ---------------------------------------------------------------- what a cache holds
// A cache is rolled when it is opened, so a later stage finds better things in the same city.
// A survivor missing a weapon the stage allows is likely to find one; otherwise rounds for a
// weapon it carries, a medkit or a shield cell. The pistol needs nothing, so a survivor with only
// the pistol never rolls rounds.
enum class SiegeLoot : u8 { Rounds = 0, Medkit = 1, ShieldCell = 2, Weapon = 3 };
struct SiegeLootRoll { SiegeLoot kind = SiegeLoot::Medkit; SiegeWeapon weapon = SiegeWeapon::Pistol; i32 amount = 1; };
struct SiegeLootRules { i32 weaponPermille = 450, roundsWeight = 50, medkitWeight = 30, shieldWeight = 20, roundsMagazines = 2; };
inline bool ValidSiegeLootRules(const SiegeLootRules& r) {
    return r.weaponPermille >= 0 && r.weaponPermille <= 1000 && r.roundsWeight >= 0 && r.medkitWeight >= 1 && r.shieldWeight >= 0 && r.roundsMagazines >= 1 && r.roundsMagazines <= 20;
}
inline SiegeLootRoll RollSiegeLoot(Rng& rng, const SiegeLootRules& rules, i32 stage, u8 ownedMask, std::span<const SiegeWeaponRule> weapons) {
    SiegeLootRoll out;
    if (!ValidSiegeLootRules(rules) || weapons.size() != static_cast<std::size_t>(SiegeWeaponCount)) return out;
    i32 missing[SiegeWeaponCount], missingCount = 0, carried[SiegeWeaponCount], carriedCount = 0;
    for (i32 w = 0; w < SiegeWeaponCount; ++w) {
        const bool owned = (ownedMask & (1u << w)) != 0;
        if (!owned && weapons[static_cast<std::size_t>(w)].stage <= stage) missing[missingCount++] = w;
        if (owned && weapons[static_cast<std::size_t>(w)].reserveMax > 0) carried[carriedCount++] = w;
    }
    if (missingCount > 0 && static_cast<i32>(rng.Range(1000)) < rules.weaponPermille) {
        out.kind = SiegeLoot::Weapon; out.weapon = static_cast<SiegeWeapon>(missing[rng.Range(static_cast<u32>(missingCount))]);
        out.amount = weapons[static_cast<std::size_t>(static_cast<i32>(out.weapon))].magazine; return out;
    }
    const i32 roundsWeight = carriedCount > 0 ? rules.roundsWeight : 0, total = roundsWeight + rules.medkitWeight + rules.shieldWeight;
    i32 pick = rng.RangeI(0, total);
    if (pick < roundsWeight) {
        out.kind = SiegeLoot::Rounds; out.weapon = static_cast<SiegeWeapon>(carried[rng.Range(static_cast<u32>(carriedCount))]);
        out.amount = weapons[static_cast<std::size_t>(static_cast<i32>(out.weapon))].magazine * rules.roundsMagazines; return out;
    }
    pick -= roundsWeight;
    out.kind = pick < rules.medkitWeight ? SiegeLoot::Medkit : SiegeLoot::ShieldCell; out.amount = 1;
    return out;
}
inline i32 RefillSiegeShield(SiegeVitals& v, const SiegeVitalsRules& rules) {
    if (v.life != SiegeLife::Alive) return 0;
    const i32 added = std::max(0, rules.maxShieldCp - v.shieldCp); v.shieldCp += added; return added;
}

// ---------------------------------------------------------------- monsters
enum class SiegeMonster : u8 { Ravager = 0, Stalker, Breacher, Corroder, Screecher, Tempest, Colossus, Count };
constexpr i32 SiegeMonsterCount = static_cast<i32>(SiegeMonster::Count);
enum class SiegeRole : u8 { Front = 0, FlankLeft, FlankRight, Ranged, Breach, Reserve };
struct SiegeMonsterRule {
    i32 healthCp = 6000, speedCmS = 520, attackCp = 900, attackIntervalMs = 900, attackRangeCm = 170;
    SiegeDamage attackType = SiegeDamage::Kinetic;
    i32 armourPermille = 0, headBurstCp = 2000;
    i32 squadSize = 8, weight = 100, stage = 0, maxSquads = 32;
    i32 abilityRangeCm = 0, abilityCooldownMs = 0, abilityCp = 0;   // spit, shriek, arc, slam
    i32 structureDamage = 0;                                        // what a breach does to a wall
    SiegeRole role = SiegeRole::Front;
};
inline bool ValidSiegeMonsterRule(const SiegeMonsterRule& r) {
    return r.healthCp >= 100 && r.speedCmS >= 50 && r.speedCmS <= 3000 && r.attackCp >= 0 && r.attackIntervalMs >= 100 && r.attackRangeCm >= 50 &&
        static_cast<i32>(r.attackType) < static_cast<i32>(SiegeDamage::Count) && r.armourPermille >= 0 && r.armourPermille <= 950 && r.headBurstCp >= 1 &&
        r.squadSize >= 1 && r.squadSize <= 64 && r.weight >= 0 && r.stage >= 0 && r.maxSquads >= 0 && r.abilityRangeCm >= 0 && r.abilityCooldownMs >= 0 &&
        r.abilityCp >= 0 && r.structureDamage >= 0;
}
inline SiegeMonsterRule DefaultSiegeMonster(SiegeMonster kind) {
    SiegeMonsterRule r;
    switch (kind) {
    case SiegeMonster::Ravager: break;                                  // the common runner: fast, fragile, in packs
    case SiegeMonster::Stalker: r = {9000, 640, 1600, 1100, 190, SiegeDamage::Kinetic, 0, 3500, 4, 35, 1, 6, 1200, 6000, 0, 0, SiegeRole::FlankLeft}; break;          // flanks, pounces
    case SiegeMonster::Breacher: r = {60000, 330, 3200, 1600, 260, SiegeDamage::Impact, 450, 16000, 1, 14, 2, 3, 0, 0, 0, 900, SiegeRole::Breach}; break;          // opens walls and cover
    case SiegeMonster::Corroder: r = {12000, 360, 800, 1500, 200, SiegeDamage::Acid, 100, 5000, 2, 16, 2, 3, 2600, 3500, 1800, 0, SiegeRole::Ranged}; break;       // spits acid pools
    case SiegeMonster::Screecher: r = {8000, 480, 600, 1500, 170, SiegeDamage::Kinetic, 0, 3000, 1, 8, 3, 1, 4800, 9000, 0, 0, SiegeRole::Reserve}; break;         // marks players, hastens the pack
    case SiegeMonster::Tempest: r = {16000, 420, 1400, 1800, 220, SiegeDamage::Electric, 200, 7000, 1, 8, 4, 2, 2200, 5000, 2600, 0, SiegeRole::Ranged}; break;     // arcs at shields in storms
    case SiegeMonster::Colossus: r = {600000, 300, 6000, 2200, 380, SiegeDamage::Impact, 600, 1000000, 1, 0, 5, 1, 900, 7000, 4500, 2600, SiegeRole::Breach}; break; // the boss: spawned by the finale only
    default: break;
    }
    return r;
}

// ---------------------------------------------------------------- the arena
// A tangent-plane grid the host bakes from building footprints: 1 is blocked. Squads, spawn
// rules and the flow field live on it; actors steer by it.
constexpr i32 SiegeMaxGridSide = 160;
constexpr i32 SiegeUnreachable = 0x3fffffff;
constexpr i32 SiegeMaxPlayers = 4;
struct SiegeArena { i32 width = 0, height = 0, cellCm = 800; std::span<const u8> blocked; };
struct SiegePlayer {
    i32 x = 0, y = 0; // Walkable destination, usually the door when sheltered.
    bool active = false;
    i32 indoorX = -1, indoorY = -1; // Actual position on a blocked cell.
};
inline bool ValidSiegeArena(const SiegeArena& a) {
    return a.width >= 8 && a.height >= 8 && a.width <= SiegeMaxGridSide && a.height <= SiegeMaxGridSide && a.cellCm >= 100 && a.cellCm <= 5000 &&
        a.blocked.size() == static_cast<std::size_t>(a.width) * static_cast<std::size_t>(a.height);
}
inline bool SiegeInside(const SiegeArena& a, i32 x, i32 y) { return x >= 0 && y >= 0 && x < a.width && y < a.height; }
inline bool SiegeOpen(const SiegeArena& a, i32 x, i32 y) { return SiegeInside(a, x, y) && a.blocked[static_cast<std::size_t>(y * a.width + x)] == 0; }
// A diagonal never cuts a building corner.
inline bool SiegeCanStep(const SiegeArena& a, i32 x, i32 y, i32 dx, i32 dy) {
    if (!SiegeOpen(a, x + dx, y + dy)) return false;
    return dx == 0 || dy == 0 || (SiegeOpen(a, x + dx, y) && SiegeOpen(a, x, y + dy));
}
// Steps to the nearest active player over open cells (4-connected breadth first). dist and queue
// are host arrays of width*height.
inline bool BuildSiegeField(const SiegeArena& a, std::span<const SiegePlayer> players, std::span<i32> dist, std::span<i32> queue) {
    if (!ValidSiegeArena(a) || dist.size() != a.blocked.size() || queue.size() != a.blocked.size()) return false;
    std::fill(dist.begin(), dist.end(), SiegeUnreachable);
    i32 head = 0, tail = 0;
    for (const SiegePlayer& p : players) {
        if (!p.active || !SiegeOpen(a, p.x, p.y)) continue;
        const i32 index = p.y * a.width + p.x;
        if (dist[static_cast<std::size_t>(index)] == 0) continue;
        dist[static_cast<std::size_t>(index)] = 0; queue[static_cast<std::size_t>(tail++)] = index;
    }
    static constexpr i32 DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
    while (head < tail) {
        const i32 index = queue[static_cast<std::size_t>(head++)];
        const i32 x = index % a.width, y = index / a.width, next = dist[static_cast<std::size_t>(index)] + 1;
        for (i32 n = 0; n < 4; ++n) {
            const i32 nx = x + DX[n], ny = y + DY[n];
            if (!SiegeOpen(a, nx, ny)) continue;
            const std::size_t ni = static_cast<std::size_t>(ny * a.width + nx);
            if (dist[ni] <= next) continue;
            dist[ni] = next; queue[static_cast<std::size_t>(tail++)] = static_cast<i32>(ni);
        }
    }
    return tail > 0;
}
// The neighbour a walker takes toward the players: lowest field value, fixed tie order.
inline bool SiegeFlowStep(const SiegeArena& a, std::span<const i32> dist, i32 x, i32 y, i32& dx, i32& dy) {
    dx = 0; dy = 0;
    if (!SiegeOpen(a, x, y) || dist.size() != a.blocked.size()) return false;
    static constexpr i32 DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    i32 best = dist[static_cast<std::size_t>(y * a.width + x)];
    for (i32 n = 0; n < 8; ++n) {
        if (!SiegeCanStep(a, x, y, DX[n], DY[n])) continue;
        const i32 value = dist[static_cast<std::size_t>((y + DY[n]) * a.width + x + DX[n])];
        if (value < best) { best = value; dx = DX[n]; dy = DY[n]; }
    }
    return dx != 0 || dy != 0;
}
// Grid line of sight: every cell of the Bresenham line between the two is open.
inline bool SiegeLineOfSight(const SiegeArena& a, i32 x0, i32 y0, i32 x1, i32 y1) {
    if (!SiegeInside(a, x0, y0) || !SiegeInside(a, x1, y1)) return false;
    i32 dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y1 - y0 : y0 - y1;
    const i32 sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    i32 err = dx - dy, x = x0, y = y0;
    for (i32 guard = 0; guard < 4 * SiegeMaxGridSide; ++guard) {
        if (!(x == x0 && y == y0) && !(x == x1 && y == y1) && !SiegeOpen(a, x, y)) return false;
        if (x == x1 && y == y1) return true;
        const i32 e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x += sx; }
        if (e2 < dx) { err += dx; y += sy; }
    }
    return false;
}

// ---------------------------------------------------------------- weather
enum class SiegeWeather : u8 { Clear = 0, Rain, Fog, Storm, AcidRain, Count };
constexpr i32 SiegeWeatherCount = static_cast<i32>(SiegeWeather::Count);
struct SiegeWeatherRules {
    i32 minTicks[SiegeWeatherCount] = {1200, 900, 900, 700, 500};
    i32 maxTicks[SiegeWeatherCount] = {2400, 1800, 1600, 1300, 900};
    i32 visibilityCm[SiegeWeatherCount] = {40000, 9000, 3200, 6000, 7000};
    i32 shieldRegenPermille[SiegeWeatherCount] = {1000, 1000, 1000, 250, 0};
    i32 monsterSpeedPermille[SiegeWeatherCount] = {1000, 950, 1000, 1100, 1000};
    i32 weight[SiegeWeatherCount] = {40, 25, 20, 15, 10};
    i32 stage[SiegeWeatherCount] = {0, 0, 1, 2, 3};
    i32 strikeMinTicks = 60, strikeMaxTicks = 220;   // lightning, in a storm
    i32 strikeNearCells = 12;                        // most strikes land this close to a player
    i32 strikeCp = 3500, strikeRadiusCm = 900, strikeStructureDamage = 420;
    i32 acidCpPerTick = 8;                           // under open sky in acid rain, to the shield first
};
inline bool ValidSiegeWeatherRules(const SiegeWeatherRules& r) {
    for (i32 k = 0; k < SiegeWeatherCount; ++k)
        if (r.minTicks[k] < 20 || r.maxTicks[k] < r.minTicks[k] || r.visibilityCm[k] < 500 || r.shieldRegenPermille[k] < 0 ||
            r.monsterSpeedPermille[k] < 100 || r.monsterSpeedPermille[k] > 3000 || r.weight[k] < 0 || r.stage[k] < 0) return false;
    return r.weight[0] > 0 && r.stage[0] == 0 && r.strikeMinTicks >= 5 && r.strikeMaxTicks >= r.strikeMinTicks && r.strikeNearCells >= 1 &&
        r.strikeCp >= 0 && r.strikeRadiusCm >= 0 && r.strikeStructureDamage >= 0 && r.acidCpPerTick >= 0;
}
struct SiegeWeatherState { SiegeWeather kind = SiegeWeather::Clear; i32 ticksLeft = 1200, strikeTicks = 0; };
struct SiegeStrike { i32 x = 0, y = 0; bool onBuilding = false; };
struct SiegeWeatherStep { bool changed = false, strike = false; SiegeStrike at; };
inline SiegeWeatherStep StepSiegeWeather(SiegeWeatherState& w, const SiegeWeatherRules& rules, Rng& rng, i32 stage, const SiegeArena& arena, std::span<const SiegePlayer> players) {
    SiegeWeatherStep out;
    if (!ValidSiegeWeatherRules(rules) || !ValidSiegeArena(arena)) return out;
    if (--w.ticksLeft <= 0) {
        i32 total = 0;
        for (i32 k = 0; k < SiegeWeatherCount; ++k) if (rules.stage[k] <= stage && k != static_cast<i32>(w.kind)) total += rules.weight[k];
        SiegeWeather next = SiegeWeather::Clear;
        if (total > 0) {
            i32 pick = rng.RangeI(0, total);
            for (i32 k = 0; k < SiegeWeatherCount; ++k) {
                if (rules.stage[k] > stage || k == static_cast<i32>(w.kind)) continue;
                if (pick < rules.weight[k]) { next = static_cast<SiegeWeather>(k); break; }
                pick -= rules.weight[k];
            }
        }
        out.changed = next != w.kind; w.kind = next;
        const i32 k = static_cast<i32>(next);
        w.ticksLeft = rng.RangeI(rules.minTicks[k], rules.maxTicks[k] + 1);
        w.strikeTicks = next == SiegeWeather::Storm ? rng.RangeI(rules.strikeMinTicks, rules.strikeMaxTicks + 1) : 0;
    }
    if (w.kind == SiegeWeather::Storm && --w.strikeTicks <= 0) {
        w.strikeTicks = rng.RangeI(rules.strikeMinTicks, rules.strikeMaxTicks + 1);
        i32 px = arena.width / 2, py = arena.height / 2, active = 0;
        for (const SiegePlayer& p : players) if (p.active) ++active;
        if (active > 0) {
            i32 chosen = rng.RangeI(0, active);
            for (const SiegePlayer& p : players) { if (!p.active) continue; if (chosen-- == 0) { px = p.x; py = p.y; break; } }
        }
        const i32 reach = rules.strikeNearCells;
        out.at.x = std::clamp(px + rng.RangeI(-reach, reach + 1), 0, arena.width - 1);
        out.at.y = std::clamp(py + rng.RangeI(-reach, reach + 1), 0, arena.height - 1);
        out.at.onBuilding = !SiegeOpen(arena, out.at.x, out.at.y);
        out.strike = true;
    }
    return out;
}

// ---------------------------------------------------------------- the director
enum class SiegePhase : u8 { Calm = 0, BuildUp = 1, Peak = 2, Relax = 3 };
enum class SiegeTier : u8 { Far = 0, Mid = 1, Close = 2 };
constexpr i32 SiegeMaxSquads = 48;
constexpr i32 SiegeSectors = 8;
struct SiegeSquad {
    u32 id = 0;
    SiegeMonster kind = SiegeMonster::Ravager;
    SiegeRole role = SiegeRole::Front;
    SiegeTier tier = SiegeTier::Far;
    u8 sector = 0;
    i16 x = 0, y = 0, targetX = 0, targetY = 0;
    i32 alive = 0, moveMilli = 0, stuckSteps = 0;
    bool hastened = false;
};
struct SiegeDirectorRules {
    SiegeMonsterRule monsters[SiegeMonsterCount] = {DefaultSiegeMonster(SiegeMonster::Ravager), DefaultSiegeMonster(SiegeMonster::Stalker),
        DefaultSiegeMonster(SiegeMonster::Breacher), DefaultSiegeMonster(SiegeMonster::Corroder), DefaultSiegeMonster(SiegeMonster::Screecher),
        DefaultSiegeMonster(SiegeMonster::Tempest), DefaultSiegeMonster(SiegeMonster::Colossus)};
    i32 maxSquads = 32;
    i32 aliveCapBase = 24, aliveCapPerPlayer = 10, aliveCapPerStage = 28, aliveCapMax = 1000;
    i32 spawnMinCells = 5, spawnMaxCells = 22, spawnTries = 24, despawnCells = 60;
    i32 closeCells = 5, midCells = 17, tierSlackCells = 2;
    i32 ringStartCells = 12, ringEndCells = 1, rangedRingCells = 4;
    i32 calmTicks = 300, buildUpMaxTicks = 1500, peakTicks = 500, relaxTicks = 400;
    i32 peakIntensity = 700, intensityDecayPerTick = 2;
    i32 stageTicks = 3600, maxStage = 5;
    i32 decisionTicks = 20, escapeHoldTicks = 600;
    i32 hastenCells = 6, hastenPermille = 1250;
    i32 flankGiveUpSteps = 40;
};
inline bool ValidSiegeDirectorRules(const SiegeDirectorRules& r) {
    for (const SiegeMonsterRule& m : r.monsters) if (!ValidSiegeMonsterRule(m)) return false;
    return r.maxSquads >= 1 && r.maxSquads <= SiegeMaxSquads && r.aliveCapBase >= 1 && r.aliveCapPerPlayer >= 0 && r.aliveCapPerStage >= 0 && r.aliveCapMax >= 1 &&
        r.spawnMinCells >= 2 && r.spawnMaxCells > r.spawnMinCells && r.spawnTries >= 1 && r.spawnTries <= 128 && r.despawnCells > r.spawnMaxCells &&
        r.closeCells >= 1 && r.midCells > r.closeCells && r.tierSlackCells >= 0 && r.ringStartCells > r.ringEndCells && r.ringEndCells >= 0 && r.rangedRingCells >= 1 &&
        r.calmTicks >= 0 && r.buildUpMaxTicks >= 20 && r.peakTicks >= 20 && r.relaxTicks >= 20 && r.peakIntensity >= 1 && r.peakIntensity <= 1000 &&
        r.intensityDecayPerTick >= 0 && r.stageTicks >= 20 && r.maxStage >= 0 && r.maxStage <= 20 && r.decisionTicks >= 1 && r.escapeHoldTicks >= 20 &&
        r.hastenCells >= 0 && r.hastenPermille >= 1000 && r.hastenPermille <= 3000 && r.flankGiveUpSteps >= 1;
}
struct SiegeHorde {
    Rng rng;
    u64 tick = 0;
    SiegePhase phase = SiegePhase::Calm;
    i32 phaseTicks = 0, stage = 0, stageTicks = 0;
    i32 intensityPermille = 0, ringCells = 12;
    i32 escapeSector = 0, escapeTicks = 0;
    i32 centreX = 0, centreY = 0;
    u32 nextId = 1;
    i32 squadCount = 0, spawnedTotal = 0, killedTotal = 0, droppedEvents = 0;
    SiegeSquad squads[SiegeMaxSquads];
};
enum class SiegeEventKind : u8 { SquadSpawned = 0, SquadRemoved, PhaseChanged, StageChanged, EscapeMoved };
struct SiegeEvent { SiegeEventKind kind = SiegeEventKind::SquadSpawned; u32 id = 0; i32 a = 0, b = 0; };

inline void StartSiegeHorde(SiegeHorde& h, u64 seed, const SiegeDirectorRules& rules) {
    h = SiegeHorde(); h.rng.Seed(seed); h.ringCells = rules.ringStartCells; h.escapeSector = static_cast<i32>(h.rng.Range(SiegeSectors));
}
// Unit directions of the eight sectors, east first, counter-clockwise, in thousandths.
inline void SiegeSectorDirection(i32 sector, i32& dx, i32& dy) {
    static constexpr i32 X[SiegeSectors] = {1000, 707, 0, -707, -1000, -707, 0, 707}, Y[SiegeSectors] = {0, 707, 1000, 707, 0, -707, -1000, -707};
    const i32 s = ((sector % SiegeSectors) + SiegeSectors) % SiegeSectors; dx = X[s]; dy = Y[s];
}
inline i32 SiegeSectorOf(i32 dx, i32 dy) {
    if (dx == 0 && dy == 0) return 0;
    i32 best = 0; i64 bestDot = -(i64(1) << 60);
    for (i32 s = 0; s < SiegeSectors; ++s) { i32 sx, sy; SiegeSectorDirection(s, sx, sy); const i64 dot = i64(dx) * sx + i64(dy) * sy; if (dot > bestDot) { bestDot = dot; best = s; } }
    return best;
}
inline i32 SiegeAliveTotal(const SiegeHorde& h) { i32 total = 0; for (i32 i = 0; i < h.squadCount; ++i) total += std::max(0, h.squads[i].alive); return total; }
inline i32 SiegeAliveCap(const SiegeDirectorRules& rules, i32 stage, i32 activePlayers) {
    return std::min(rules.aliveCapMax, rules.aliveCapBase + rules.aliveCapPerPlayer * std::max(0, activePlayers - 1) + rules.aliveCapPerStage * std::max(0, stage));
}
inline SiegeSquad* FindSiegeSquad(SiegeHorde& h, u32 id) { for (i32 i = 0; i < h.squadCount; ++i) if (h.squads[i].id == id) return &h.squads[i]; return nullptr; }
// The host reports what happened to the actors it materialised.
inline bool ReportSiegeKills(SiegeHorde& h, u32 squadId, i32 kills) {
    SiegeSquad* squad = FindSiegeSquad(h, squadId);
    if (!squad || kills <= 0) return false;
    const i32 applied = std::min(kills, squad->alive); squad->alive -= applied; h.killedTotal += applied; return applied > 0;
}
// A close squad is actors the host moves; it tells the record where they are, on an open cell.
inline bool ReportSiegeSquadCell(SiegeHorde& h, const SiegeArena& arena, u32 squadId, i32 x, i32 y) {
    SiegeSquad* squad = FindSiegeSquad(h, squadId);
    if (!squad || !SiegeOpen(arena, x, y)) return false;
    squad->x = static_cast<i16>(x); squad->y = static_cast<i16>(y); return true;
}
// Damage the players took, a loud weapon, a downed friend: what makes a peak arrive.
inline void ReportSiegeStress(SiegeHorde& h, i32 permille) { if (permille > 0) h.intensityPermille = std::min(1000, h.intensityPermille + permille); }

namespace siege_detail {
inline void Emit(SiegeHorde& h, std::span<SiegeEvent> events, i32& count, SiegeEventKind kind, u32 id, i32 a, i32 b) {
    if (count < static_cast<i32>(events.size())) { events[static_cast<std::size_t>(count++)] = {kind, id, a, b}; } else ++h.droppedEvents;
}
inline i64 NearestPlayerSq(std::span<const SiegePlayer> players, i32 x, i32 y) {
    i64 best = i64(1) << 60;
    for (const SiegePlayer& p : players) {
        if (!p.active) continue;
        const i64 dx = p.x - x, dy = p.y - y;
        best = std::min(best, dx * dx + dy * dy);
        // Keep the entrance relevant and also cover the occupied side of deep lots.
        if (p.indoorX >= 0 && p.indoorY >= 0) {
            const i64 ix = p.indoorX - x, iy = p.indoorY - y;
            best = std::min(best, ix * ix + iy * iy);
        }
    }
    return best;
}
inline bool Hidden(const SiegeArena& a, std::span<const SiegePlayer> players, i32 x, i32 y, i32 visibilityCells) {
    for (const SiegePlayer& p : players) {
        if (!p.active) continue;
        const i64 dx = p.x - x, dy = p.y - y;
        if (dx * dx + dy * dy > i64(visibilityCells) * visibilityCells) continue;   // the weather hides it
        if (SiegeLineOfSight(a, p.x, p.y, x, y)) return false;
    }
    return true;
}
inline SiegeMonster PickKind(SiegeHorde& h, const SiegeDirectorRules& rules) {
    i32 counts[SiegeMonsterCount] = {};
    for (i32 i = 0; i < h.squadCount; ++i) ++counts[static_cast<i32>(h.squads[i].kind)];
    i32 total = 0;
    for (i32 k = 0; k < SiegeMonsterCount; ++k) if (rules.monsters[k].stage <= h.stage && counts[k] < rules.monsters[k].maxSquads) total += rules.monsters[k].weight;
    if (total <= 0) return SiegeMonster::Ravager;
    i32 pick = h.rng.RangeI(0, total);
    for (i32 k = 0; k < SiegeMonsterCount; ++k) {
        if (rules.monsters[k].stage > h.stage || counts[k] >= rules.monsters[k].maxSquads) continue;
        if (pick < rules.monsters[k].weight) return static_cast<SiegeMonster>(k);
        pick -= rules.monsters[k].weight;
    }
    return SiegeMonster::Ravager;
}
// The least held sector that is not the escape.
inline i32 NeededSector(const SiegeHorde& h) {
    i32 held[SiegeSectors] = {};
    for (i32 i = 0; i < h.squadCount; ++i) held[h.squads[i].sector % SiegeSectors] += std::max(1, h.squads[i].alive);
    i32 best = -1;
    for (i32 s = 0; s < SiegeSectors; ++s) { if (s == h.escapeSector) continue; if (best < 0 || held[s] < held[best]) best = s; }
    return best < 0 ? 0 : best;
}
inline bool RingCell(const SiegeArena& a, std::span<const i32> dist, const SiegeHorde& h, i32 sector, i32 radiusCells, i32& outX, i32& outY) {
    i32 dx, dy; SiegeSectorDirection(sector, dx, dy);
    // Walk inward along the sector's ray until an open, reachable cell is found.
    for (i32 r = radiusCells; r >= 1; --r) {
        const i32 x = h.centreX + dx * r / 1000, y = h.centreY + dy * r / 1000;
        if (SiegeOpen(a, x, y) && dist[static_cast<std::size_t>(y * a.width + x)] < SiegeUnreachable) { outX = x; outY = y; return true; }
    }
    return false;
}
} // namespace siege_detail

// One 20 Hz tick of the director. dist is the current flow field (BuildSiegeField); events
// receives what the host must act on. visibilityCm is the weather's; speedPermille too.
inline void StepSiegeHorde(SiegeHorde& h, const SiegeDirectorRules& rules, const SiegeArena& arena, std::span<const SiegePlayer> players,
                           std::span<const i32> dist, i32 visibilityCm, i32 speedPermille, std::span<SiegeEvent> events, i32& eventCount) {
    using namespace siege_detail;
    eventCount = 0;
    if (!ValidSiegeDirectorRules(rules) || !ValidSiegeArena(arena) || dist.size() != arena.blocked.size()) return;
    ++h.tick;
    i32 active = 0; i64 sumX = 0, sumY = 0;
    for (const SiegePlayer& p : players) if (p.active) { ++active; sumX += p.x; sumY += p.y; }
    if (active > 0) { h.centreX = static_cast<i32>(sumX / active); h.centreY = static_cast<i32>(sumY / active); }

    // Squads the host emptied, or that the players left far behind, go.
    for (i32 i = h.squadCount - 1; i >= 0; --i) {
        const SiegeSquad& s = h.squads[i];
        const bool lost = active > 0 && NearestPlayerSq(players, s.x, s.y) > i64(rules.despawnCells) * rules.despawnCells;
        if (s.alive > 0 && !lost) continue;
        Emit(h, events, eventCount, SiegeEventKind::SquadRemoved, s.id, s.alive, lost ? 1 : 0);
        h.squads[i] = h.squads[--h.squadCount];
    }

    // Stage and phase.
    if (++h.stageTicks >= rules.stageTicks && h.stage < rules.maxStage) { h.stageTicks = 0; ++h.stage; Emit(h, events, eventCount, SiegeEventKind::StageChanged, 0, h.stage, 0); }
    h.intensityPermille = std::max(0, h.intensityPermille - rules.intensityDecayPerTick);
    ++h.phaseTicks;
    SiegePhase next = h.phase;
    if (h.phase == SiegePhase::Calm && h.phaseTicks >= rules.calmTicks) next = SiegePhase::BuildUp;
    else if (h.phase == SiegePhase::BuildUp && (h.intensityPermille >= rules.peakIntensity || h.phaseTicks >= rules.buildUpMaxTicks)) next = SiegePhase::Peak;
    else if (h.phase == SiegePhase::Peak && h.phaseTicks >= rules.peakTicks) next = SiegePhase::Relax;
    else if (h.phase == SiegePhase::Relax && h.phaseTicks >= rules.relaxTicks) next = SiegePhase::BuildUp;
    if (next != h.phase) { h.phase = next; h.phaseTicks = 0; Emit(h, events, eventCount, SiegeEventKind::PhaseChanged, 0, static_cast<i32>(next), h.stage); }
    // The ring closes through a peak and opens again afterwards.
    h.ringCells = h.phase == SiegePhase::Peak
        ? rules.ringStartCells - (rules.ringStartCells - rules.ringEndCells) * std::min(h.phaseTicks, rules.peakTicks) / rules.peakTicks
        : rules.ringStartCells;

    const bool decide = h.tick % static_cast<u64>(rules.decisionTicks) == 0;
    if (decide && active > 0) {
        // The escape moves, rarely, to the sector the horde holds least.
        if (++h.escapeTicks * rules.decisionTicks >= rules.escapeHoldTicks) {
            h.escapeTicks = 0;
            i32 held[SiegeSectors] = {};
            for (i32 i = 0; i < h.squadCount; ++i) held[h.squads[i].sector % SiegeSectors] += std::max(1, h.squads[i].alive);
            i32 best = h.escapeSector;
            for (i32 s = 0; s < SiegeSectors; ++s) if (held[s] < held[best]) best = s;
            if (best != h.escapeSector) { h.escapeSector = best; Emit(h, events, eventCount, SiegeEventKind::EscapeMoved, 0, best, 0); }
        }
        // Spawn: out of sight, at walking distance, never in the escape sector.
        const bool spawning = h.phase == SiegePhase::BuildUp || h.phase == SiegePhase::Peak;
        if (spawning && h.squadCount < rules.maxSquads && SiegeAliveTotal(h) < SiegeAliveCap(rules, h.stage, active)) {
            const SiegeMonster kind = PickKind(h, rules);
            const SiegeMonsterRule& monster = rules.monsters[static_cast<i32>(kind)];
            const i32 visibilityCells = std::max(1, visibilityCm / arena.cellCm);
            for (i32 attempt = 0; attempt < rules.spawnTries; ++attempt) {
                const i32 sector = attempt < rules.spawnTries / 2 ? NeededSector(h) : static_cast<i32>(h.rng.Range(SiegeSectors));
                if (sector == h.escapeSector) continue;
                i32 dx, dy; SiegeSectorDirection(sector, dx, dy);
                const i32 radius = h.rng.RangeI(rules.spawnMinCells, rules.spawnMaxCells + 1);
                const i32 x = h.centreX + dx * radius / 1000 + h.rng.RangeI(-3, 4), y = h.centreY + dy * radius / 1000 + h.rng.RangeI(-3, 4);
                if (!SiegeOpen(arena, x, y)) continue;
                const i32 steps = dist[static_cast<std::size_t>(y * arena.width + x)];
                if (steps >= SiegeUnreachable || steps < rules.spawnMinCells) continue;
                if (NearestPlayerSq(players, x, y) < i64(rules.spawnMinCells) * rules.spawnMinCells) continue;
                if (!Hidden(arena, players, x, y, visibilityCells)) continue;
                SiegeSquad& s = h.squads[h.squadCount++];
                s = SiegeSquad(); s.id = h.nextId++; s.kind = kind; s.sector = static_cast<u8>(sector);
                s.x = static_cast<i16>(x); s.y = static_cast<i16>(y); s.targetX = s.x; s.targetY = s.y; s.alive = monster.squadSize;
                s.role = monster.role;
                if (kind == SiegeMonster::Ravager) s.role = (s.id % 3 == 0) ? SiegeRole::FlankLeft : (s.id % 3 == 1 ? SiegeRole::Front : SiegeRole::FlankRight);
                if (s.role == SiegeRole::FlankLeft) s.sector = static_cast<u8>((sector + 2) % SiegeSectors);
                if (s.role == SiegeRole::FlankRight) s.sector = static_cast<u8>((sector + SiegeSectors - 2) % SiegeSectors);
                if (s.sector == h.escapeSector) s.sector = static_cast<u8>(sector);
                h.spawnedTotal += s.alive;
                Emit(h, events, eventCount, SiegeEventKind::SquadSpawned, s.id, static_cast<i32>(kind), s.alive);
                break;
            }
        }
        // Flank targets follow the players; a shrieker within reach hastens a squad.
        for (i32 i = 0; i < h.squadCount; ++i) {
            SiegeSquad& s = h.squads[i];
            if (s.role == SiegeRole::FlankLeft || s.role == SiegeRole::FlankRight) {
                i32 tx, ty; if (RingCell(arena, dist, h, s.sector, rules.ringStartCells, tx, ty)) { s.targetX = static_cast<i16>(tx); s.targetY = static_cast<i16>(ty); }
            }
            s.hastened = false;
            for (i32 j = 0; j < h.squadCount && !s.hastened; ++j) {
                const SiegeSquad& o = h.squads[j];
                if (o.kind != SiegeMonster::Screecher || o.id == s.id) continue;
                const i64 dx = o.x - s.x, dy = o.y - s.y;
                s.hastened = dx * dx + dy * dy <= i64(rules.hastenCells) * rules.hastenCells;
            }
        }
    }

    // Movement and tiers.
    for (i32 i = 0; i < h.squadCount; ++i) {
        SiegeSquad& s = h.squads[i];
        const i64 nearSq = NearestPlayerSq(players, s.x, s.y);
        const i64 close = rules.closeCells, mid = rules.midCells, slack = rules.tierSlackCells;
        if (nearSq <= close * close) s.tier = SiegeTier::Close;
        else if (s.tier == SiegeTier::Close && nearSq <= (close + slack) * (close + slack)) s.tier = SiegeTier::Close;
        else if (nearSq <= mid * mid || (s.tier != SiegeTier::Far && nearSq <= (mid + slack) * (mid + slack))) s.tier = SiegeTier::Mid;
        else s.tier = SiegeTier::Far;
        if (active == 0 || s.tier == SiegeTier::Close) continue;          // close squads are actors; the host moves them
        const SiegeMonsterRule& monster = rules.monsters[static_cast<i32>(s.kind)];
        i64 speed = i64(monster.speedCmS) * std::clamp(speedPermille, 100, 3000) / 1000;
        if (s.hastened) speed = speed * rules.hastenPermille / 1000;
        s.moveMilli += static_cast<i32>(speed * 1000 / (i64(SiegeTicksPerSecond) * arena.cellCm));
        const i32 hold = (s.role == SiegeRole::Ranged || s.role == SiegeRole::Reserve) ? std::max(h.ringCells, rules.rangedRingCells) : h.ringCells;
        while (s.moveMilli >= 1000) {
            i32 dx = 0, dy = 0; bool moved = false;
            const bool flanking = (s.role == SiegeRole::FlankLeft || s.role == SiegeRole::FlankRight) && (s.x != s.targetX || s.y != s.targetY);
            if (flanking) {
                // Greedy toward the sector's ring cell; a street grid rarely traps it, and a squad
                // that is trapped gives the flank up and comes straight.
                static constexpr i32 DX[8] = {1, -1, 0, 0, 1, 1, -1, -1}, DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
                i64 best = (i64(s.targetX) - s.x) * (i64(s.targetX) - s.x) + (i64(s.targetY) - s.y) * (i64(s.targetY) - s.y);
                for (i32 n = 0; n < 8; ++n) {
                    if (!SiegeCanStep(arena, s.x, s.y, DX[n], DY[n])) continue;
                    const i64 ex = i64(s.targetX) - (s.x + DX[n]), ey = i64(s.targetY) - (s.y + DY[n]);
                    if (ex * ex + ey * ey < best) { best = ex * ex + ey * ey; dx = DX[n]; dy = DY[n]; moved = true; }
                }
                if (!moved) {
                    if (++s.stuckSteps < rules.flankGiveUpSteps) { s.moveMilli = 0; break; }
                    s.role = SiegeRole::Front;
                }
            }
            if (!moved) {
                if (dist[static_cast<std::size_t>(s.y * arena.width + s.x)] <= hold) { s.moveMilli = 0; break; }   // holding the ring
                if (!SiegeFlowStep(arena, dist, s.x, s.y, dx, dy)) { s.moveMilli = 0; break; }
            }
            const i32 cost = (dx != 0 && dy != 0) ? 1414 : 1000;
            if (s.moveMilli < cost) break;
            s.moveMilli -= cost; s.x = static_cast<i16>(s.x + dx); s.y = static_cast<i16>(s.y + dy);
            if ((s.role == SiegeRole::FlankLeft || s.role == SiegeRole::FlankRight) && s.x == s.targetX && s.y == s.targetY) s.role = SiegeRole::Front;   // in place: now close in
        }
    }
}
inline u64 SiegeHordeDigest(const SiegeHorde& h) {
    Hasher hasher; h.rng.HashInto(hasher);
    hasher.U64(h.tick); hasher.U8(static_cast<u8>(h.phase)); hasher.I32(h.phaseTicks); hasher.I32(h.stage); hasher.I32(h.stageTicks);
    hasher.I32(h.intensityPermille); hasher.I32(h.ringCells); hasher.I32(h.escapeSector); hasher.I32(h.escapeTicks); hasher.I32(h.centreX); hasher.I32(h.centreY);
    hasher.U32(h.nextId); hasher.I32(h.squadCount); hasher.I32(h.spawnedTotal); hasher.I32(h.killedTotal);
    for (i32 i = 0; i < h.squadCount; ++i) {
        const SiegeSquad& s = h.squads[i];
        hasher.U32(s.id); hasher.U8(static_cast<u8>(s.kind)); hasher.U8(static_cast<u8>(s.role)); hasher.U8(static_cast<u8>(s.tier)); hasher.U8(s.sector);
        hasher.I32(s.x); hasher.I32(s.y); hasher.I32(s.targetX); hasher.I32(s.targetY); hasher.I32(s.alive); hasher.I32(s.moveMilli); hasher.I32(s.stuckSteps); hasher.Bool(s.hastened);
    }
    return hasher.Value();
}
} // namespace lc
