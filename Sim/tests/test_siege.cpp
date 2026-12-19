#include "TestFramework.h"
#include "livingcity/siege/Siege.h"
#include <array>
#include <set>
#include <vector>
using namespace lc;

namespace {
// A street grid: 6x6-cell buildings between 2-cell streets, 96 cells a side (768 m at 8 m cells).
struct CityArena {
    static constexpr i32 Side = 96;
    std::vector<u8> blocked = std::vector<u8>(Side * Side, 0);
    std::vector<i32> dist = std::vector<i32>(Side * Side, 0), queue = std::vector<i32>(Side * Side, 0);
    SiegeArena arena;
    CityArena() {
        for (i32 y = 0; y < Side; ++y) for (i32 x = 0; x < Side; ++x) blocked[static_cast<std::size_t>(y * Side + x)] = (x % 8 >= 2 && y % 8 >= 2) ? 1 : 0;
        arena.width = Side; arena.height = Side; arena.cellCm = 800; arena.blocked = blocked;
    }
    bool Field(std::span<const SiegePlayer> players) { return BuildSiegeField(arena, players, dist, queue); }
};
}

LC_TEST(siege_shield_absorbs_first_and_returns_after_the_delay) {
    const SiegeVitalsRules rules; SiegeVitals v = FreshSiegeVitals(rules);
    SiegeDamageResult r = ApplySiegeDamage(v, rules, 4000, SiegeDamage::Kinetic);
    LC_CHECK_EQ(r.shieldLostCp, 4000); LC_CHECK_EQ(r.healthLostCp, 0); LC_CHECK_EQ(v.shieldCp, 6000); LC_CHECK_EQ(v.healthCp, 10000);
    r = ApplySiegeDamage(v, rules, 9000, SiegeDamage::Kinetic);
    LC_CHECK_EQ(r.shieldLostCp, 6000); LC_CHECK_EQ(r.healthLostCp, 3000); LC_CHECK_EQ(v.healthCp, 7000);
    for (i32 t = 0; t < rules.regenDelayTicks; ++t) TickSiegeVitals(v, rules, 1000, false);
    LC_CHECK_EQ(v.shieldCp, 0);                                   // six seconds of nothing
    TickSiegeVitals(v, rules, 1000, false); LC_CHECK_EQ(v.shieldCp, 100);
    for (i32 t = 0; t < 200; ++t) TickSiegeVitals(v, rules, 1000, false);
    LC_CHECK_EQ(v.shieldCp, rules.maxShieldCp); LC_CHECK_EQ(v.healthCp, 7000);   // health never returns by itself
    LC_CHECK_EQ(HealSiege(v, rules, 5000), 3000); LC_CHECK_EQ(v.healthCp, 10000);
    // A storm quarters the regeneration and acid rain stops it.
    ApplySiegeDamage(v, rules, 10000, SiegeDamage::Kinetic);
    for (i32 t = 0; t <= rules.regenDelayTicks; ++t) TickSiegeVitals(v, rules, 250, false);
    LC_CHECK_EQ(v.shieldCp, 25);
    for (i32 t = 0; t < 50; ++t) TickSiegeVitals(v, rules, 0, false);
    LC_CHECK_EQ(v.shieldCp, 25);
    LC_CHECK_EQ(ApplySiegeDamage(v, rules, 0, SiegeDamage::Kinetic).shieldLostCp, 0);
    LC_CHECK_EQ(ApplySiegeDamage(v, rules, -5, SiegeDamage::Kinetic).healthLostCp, 0);
    LC_CHECK_EQ(ApplySiegeDamage(v, rules, 100, static_cast<SiegeDamage>(9)).shieldLostCp, 0);
}
LC_TEST(siege_electric_acid_and_impact_behave_differently) {
    const SiegeVitalsRules rules;
    SiegeVitals v = FreshSiegeVitals(rules);
    SiegeDamageResult r = ApplySiegeDamage(v, rules, 3000, SiegeDamage::Electric);
    LC_CHECK_EQ(r.shieldLostCp, 6000); LC_CHECK_EQ(r.healthLostCp, 0);           // twice its amount of shield
    r = ApplySiegeDamage(v, rules, 4000, SiegeDamage::Electric);                  // 2000 burns the last 4000; 2000 left, halved on flesh
    LC_CHECK_EQ(r.shieldLostCp, 4000); LC_CHECK_EQ(r.healthLostCp, 1000);
    v = FreshSiegeVitals(rules);
    r = ApplySiegeDamage(v, rules, 2000, SiegeDamage::Acid);
    LC_CHECK_EQ(r.shieldLostCp, 1000); LC_CHECK_EQ(r.healthLostCp, 1000); LC_CHECK_EQ(v.acidTicksLeft, rules.acidTicks);
    for (i32 t = 0; t < rules.acidTicks; ++t) TickSiegeVitals(v, rules, 1000, false);
    LC_CHECK_EQ(v.healthCp, 10000 - 1000 - rules.acidTicks * rules.acidCpPerTick); LC_CHECK_EQ(v.acidTicksLeft, 0);
    v = FreshSiegeVitals(rules);
    LC_CHECK(ApplySiegeDamage(v, rules, 1500, SiegeDamage::Impact).staggered);
    LC_CHECK(!ApplySiegeDamage(v, rules, 1499, SiegeDamage::Impact).staggered);
    LC_CHECK(!ApplySiegeDamage(v, rules, 5000, SiegeDamage::Kinetic).staggered);
}
LC_TEST(siege_downed_bleeds_out_unless_revived_without_interruption) {
    const SiegeVitalsRules rules; SiegeVitals v = FreshSiegeVitals(rules);
    LC_CHECK(ApplySiegeDamage(v, rules, 50000, SiegeDamage::Kinetic).downed);
    LC_CHECK(v.life == SiegeLife::Downed); LC_CHECK_EQ(v.healthCp, 0);
    LC_CHECK_EQ(ApplySiegeDamage(v, rules, 1000, SiegeDamage::Kinetic).healthLostCp, 0);   // the downed take no more
    for (i32 t = 0; t < rules.reviveTicks - 1; ++t) TickSiegeVitals(v, rules, 1000, true);
    TickSiegeVitals(v, rules, 1000, false);                                                // the helper was hit
    LC_CHECK_EQ(v.reviveTicks, 0); LC_CHECK(v.life == SiegeLife::Downed);
    for (i32 t = 0; t < rules.reviveTicks; ++t) TickSiegeVitals(v, rules, 1000, true);
    LC_CHECK(v.life == SiegeLife::Alive); LC_CHECK_EQ(v.healthCp, rules.reviveHealthCp); LC_CHECK_EQ(v.shieldCp, 0);
    ApplySiegeDamage(v, rules, 50000, SiegeDamage::Kinetic);
    for (i32 t = 0; t < rules.bleedOutTicks; ++t) TickSiegeVitals(v, rules, 1000, false);
    LC_CHECK(v.life == SiegeLife::Dead);
    TickSiegeVitals(v, rules, 1000, true); LC_CHECK(v.life == SiegeLife::Dead);
    LC_CHECK_EQ(HealSiege(v, rules, 1000), 0);
}
LC_TEST(siege_weapon_damage_by_zone_distance_and_armour) {
    const SiegeWeaponRule pistol = DefaultSiegeWeapon(SiegeWeapon::Pistol);
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Torso, 1000, 0), 2400);
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Head, 1000, 0), 6000);
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Limb, 1000, 0), 1680);
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Torso, pistol.rangeCm, 0), 2400 * 400 / 1000);   // 40% at the range
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Torso, pistol.rangeCm + 1, 0), 0);
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Torso, -1, 0), 0);
    // A breacher's plate stops nearly half a torso shot, a quarter of a head shot, none of a rail slug.
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Torso, 1000, 450), 2400 * 550 / 1000);
    LC_CHECK_EQ(SiegeWeaponDamageCp(pistol, SiegeZone::Head, 1000, 450), 6000 * 775 / 1000);
    const SiegeWeaponRule rail = DefaultSiegeWeapon(SiegeWeapon::Rail);
    LC_CHECK_EQ(SiegeWeaponDamageCp(rail, SiegeZone::Torso, 5000, 600), 16000);
    // One pistol round to a ravager's head kills it and bursts the head; to a stalker's it does neither.
    const SiegeMonsterRule ravager = DefaultSiegeMonster(SiegeMonster::Ravager), stalker = DefaultSiegeMonster(SiegeMonster::Stalker);
    const i32 head = SiegeWeaponDamageCp(pistol, SiegeZone::Head, 1500, ravager.armourPermille);
    LC_CHECK(SiegeHeadBursts(SiegeZone::Head, head, ravager.healthCp, ravager.headBurstCp));
    LC_CHECK(!SiegeHeadBursts(SiegeZone::Torso, head, ravager.healthCp, ravager.headBurstCp));
    LC_CHECK(!SiegeHeadBursts(SiegeZone::Head, head, stalker.healthCp, stalker.headBurstCp));
    LC_CHECK(SiegeHeadBursts(SiegeZone::Head, head, 1000, stalker.headBurstCp));                        // the finishing shot
    SiegeWeaponRule bad = pistol; bad.pellets = 0;
    LC_CHECK(!ValidSiegeWeaponRule(bad)); LC_CHECK_EQ(SiegeWeaponDamageCp(bad, SiegeZone::Torso, 100, 0), 0);
}
LC_TEST(siege_fire_state_holds_cadence_reload_and_reserve) {
    const SiegeWeaponRule pistol = DefaultSiegeWeapon(SiegeWeapon::Pistol), shotgun = DefaultSiegeWeapon(SiegeWeapon::Shotgun);
    SiegeFireState s = FreshSiegeFireState(pistol);
    LC_CHECK(TrySiegeFire(s, pistol, 0)); LC_CHECK(!TrySiegeFire(s, pistol, 0));          // cadence
    AdvanceSiegeFire(s, pistol, pistol.intervalMs - 30); LC_CHECK(!TrySiegeFire(s, pistol, 0)); LC_CHECK(TrySiegeFire(s, pistol, 40));   // tolerance
    for (i32 n = 0; n < 20; ++n) { AdvanceSiegeFire(s, pistol, pistol.intervalMs); TrySiegeFire(s, pistol, 0); }
    LC_CHECK_EQ(s.magazine, 0); LC_CHECK(!TrySiegeFire(s, pistol, 0));
    LC_CHECK(StartSiegeReload(s, pistol)); LC_CHECK(!StartSiegeReload(s, pistol));
    AdvanceSiegeFire(s, pistol, pistol.reloadMs - 1); LC_CHECK(!TrySiegeFire(s, pistol, 0));
    AdvanceSiegeFire(s, pistol, 1); LC_CHECK_EQ(s.magazine, pistol.magazine); LC_CHECK_EQ(s.reserve, 0);                                  // endless sidearm
    SiegeFireState g = FreshSiegeFireState(shotgun);
    LC_CHECK_EQ(g.reserve, shotgun.reserveMax / 2);
    g.magazine = 0; g.reserve = 4; LC_CHECK(StartSiegeReload(g, shotgun)); AdvanceSiegeFire(g, shotgun, shotgun.reloadMs);
    LC_CHECK_EQ(g.magazine, 4); LC_CHECK_EQ(g.reserve, 0);
    g.magazine = 0; LC_CHECK(!StartSiegeReload(g, shotgun));                                                                              // dry
    LC_CHECK_EQ(AddSiegeAmmo(g, shotgun, 100), shotgun.reserveMax); LC_CHECK_EQ(AddSiegeAmmo(g, shotgun, 5), 0);
    LC_CHECK_EQ(AddSiegeAmmo(s, pistol, 50), 0);
}
LC_TEST(siege_shipped_tables_are_valid_and_start_with_the_pistol) {
    for (i32 w = 0; w < SiegeWeaponCount; ++w) LC_CHECK(ValidSiegeWeaponRule(DefaultSiegeWeapon(static_cast<SiegeWeapon>(w))));
    for (i32 m = 0; m < SiegeMonsterCount; ++m) LC_CHECK(ValidSiegeMonsterRule(DefaultSiegeMonster(static_cast<SiegeMonster>(m))));
    LC_CHECK_EQ(DefaultSiegeWeapon(SiegeWeapon::Pistol).stage, 0); LC_CHECK_EQ(DefaultSiegeWeapon(SiegeWeapon::Pistol).reserveMax, -1);
    for (i32 w = 1; w < SiegeWeaponCount; ++w) LC_CHECK(DefaultSiegeWeapon(static_cast<SiegeWeapon>(w)).reserveMax > 0);
    LC_CHECK_EQ(DefaultSiegeMonster(SiegeMonster::Ravager).stage, 0);
    LC_CHECK_EQ(DefaultSiegeMonster(SiegeMonster::Colossus).weight, 0);                      // the finale places it, the dice never do
    LC_CHECK(ValidSiegeDirectorRules(SiegeDirectorRules())); LC_CHECK(ValidSiegeWeatherRules(SiegeWeatherRules())); LC_CHECK(ValidSiegeVitalsRules(SiegeVitalsRules()));
    SiegeDirectorRules bad; bad.spawnMinCells = 1; LC_CHECK(!ValidSiegeDirectorRules(bad));
}
LC_TEST(siege_field_walks_streets_and_never_cuts_a_corner) {
    CityArena city; const std::array<SiegePlayer, 1> players = {SiegePlayer{48, 48, true}};
    LC_CHECK(city.Field(players));
    LC_CHECK_EQ(city.dist[48 * 96 + 48], 0); LC_CHECK_EQ(city.dist[48 * 96 + 58], 10);
    LC_CHECK_EQ(city.dist[50 * 96 + 50], SiegeUnreachable);                                  // inside a building
    LC_CHECK_EQ(city.dist[56 * 96 + 56], 16);                                                // round the block, not through it
    i32 x = 72, y = 80, steps = 0;
    while ((x != 48 || y != 48) && steps < 200) {
        i32 dx, dy; LC_CHECK(SiegeFlowStep(city.arena, city.dist, x, y, dx, dy));
        LC_CHECK(SiegeCanStep(city.arena, x, y, dx, dy)); x += dx; y += dy; ++steps; LC_CHECK(SiegeOpen(city.arena, x, y));
    }
    LC_CHECK_EQ(x, 48); LC_CHECK_EQ(y, 48);
    LC_CHECK(!SiegeCanStep(city.arena, 49, 49, 1, 1));                                       // the building's corner
    i32 dx, dy; LC_CHECK(!SiegeFlowStep(city.arena, city.dist, 50, 50, dx, dy));
    const std::array<SiegePlayer, 1> nobody = {SiegePlayer{48, 48, false}}; LC_CHECK(!city.Field(nobody));
    LC_CHECK(SiegeLineOfSight(city.arena, 48, 48, 48, 90)); LC_CHECK(!SiegeLineOfSight(city.arena, 48, 48, 60, 60));
    LC_CHECK(!SiegeLineOfSight(city.arena, 48, 48, 200, 48));
}
LC_TEST(siege_director_spawns_hidden_far_and_never_in_the_escape) {
    CityArena city; const SiegeDirectorRules rules; SiegeHorde h; StartSiegeHorde(h, 7, rules);
    const std::array<SiegePlayer, 2> players = {SiegePlayer{48, 48, true}, SiegePlayer{49, 56, true}};
    LC_CHECK(city.Field(players));
    std::array<SiegeEvent, 16> events; i32 count = 0, spawns = 0;
    for (i32 t = 0; t < rules.calmTicks - 1; ++t) { StepSiegeHorde(h, rules, city.arena, players, city.dist, 40000, 1000, events, count); LC_CHECK_EQ(h.squadCount, 0); }
    std::set<i32> sectors;
    for (i32 t = 0; t < 4000; ++t) {
        StepSiegeHorde(h, rules, city.arena, players, city.dist, 40000, 1000, events, count);
        for (i32 e = 0; e < count; ++e) {
            if (events[static_cast<std::size_t>(e)].kind != SiegeEventKind::SquadSpawned) continue;
            const SiegeSquad* s = FindSiegeSquad(h, events[static_cast<std::size_t>(e)].id); LC_CHECK(s != nullptr);
            ++spawns; LC_CHECK(SiegeOpen(city.arena, s->x, s->y));
            LC_CHECK(city.dist[static_cast<std::size_t>(s->y * 96 + s->x)] >= rules.spawnMinCells);
            for (const SiegePlayer& p : players) LC_CHECK(!SiegeLineOfSight(city.arena, p.x, p.y, s->x, s->y));
            LC_CHECK(s->sector != h.escapeSector); sectors.insert(s->sector);
        }
        LC_CHECK(SiegeAliveTotal(h) <= SiegeAliveCap(rules, h.stage, 2) + 8);
        LC_CHECK(h.squadCount <= rules.maxSquads);
    }
    LC_CHECK(spawns >= 6); LC_CHECK(sectors.size() >= 3);                                        // it surrounds, it does not queue
    LC_CHECK_EQ(h.droppedEvents, 0);
}
LC_TEST(siege_director_closes_the_ring_in_a_peak_and_opens_it_after) {
    CityArena city; SiegeDirectorRules rules; rules.calmTicks = 0; SiegeHorde h; StartSiegeHorde(h, 11, rules);
    const std::array<SiegePlayer, 1> players = {SiegePlayer{48, 48, true}}; LC_CHECK(city.Field(players));
    std::array<SiegeEvent, 16> events; i32 count = 0; bool sawPeak = false, sawRelax = false; i32 minRing = 1000, closeSquads = 0;
    for (i32 t = 0; t < 3000; ++t) {
        if (t == 200) ReportSiegeStress(h, 1000);                                               // the players are hurt: the peak comes
        StepSiegeHorde(h, rules, city.arena, players, city.dist, 40000, 1000, events, count);
        if (h.phase == SiegePhase::Peak) { sawPeak = true; minRing = std::min(minRing, h.ringCells); }
        if (h.phase == SiegePhase::Relax) { sawRelax = true; LC_CHECK_EQ(h.ringCells, rules.ringStartCells); }
        LC_CHECK(h.ringCells >= rules.ringEndCells && h.ringCells <= rules.ringStartCells);
    }
    for (i32 i = 0; i < h.squadCount; ++i) if (h.squads[i].tier == SiegeTier::Close) ++closeSquads;
    LC_CHECK(sawPeak); LC_CHECK(sawRelax); LC_CHECK(minRing <= rules.ringEndCells + 1); LC_CHECK(closeSquads >= 1);
    // Every squad stands on an open cell it could have walked to.
    for (i32 i = 0; i < h.squadCount; ++i) { LC_CHECK(SiegeOpen(city.arena, h.squads[i].x, h.squads[i].y)); LC_CHECK(city.dist[static_cast<std::size_t>(h.squads[i].y * 96 + h.squads[i].x)] < SiegeUnreachable); }
}
LC_TEST(siege_occupied_room_and_door_both_count_for_squad_distance) {
    const std::array<SiegePlayer, 2> players = {SiegePlayer{48, 48, true, 48, 53}, SiegePlayer{48, 57, false}};
    LC_CHECK_EQ(siege_detail::NearestPlayerSq(players, 48, 57), 16);
    LC_CHECK_EQ(siege_detail::NearestPlayerSq(players, 48, 47), 1);
    LC_CHECK_EQ(siege_detail::NearestPlayerSq(players, 48, 53), 0);
}
LC_TEST(siege_director_is_deterministic_and_seed_sensitive) {
    auto run = [](u64 seed, bool killSome) {
        CityArena city; SiegeDirectorRules rules; rules.calmTicks = 10; SiegeHorde h; StartSiegeHorde(h, seed, rules);
        std::array<SiegePlayer, 2> players = {SiegePlayer{48, 48, true}, SiegePlayer{40, 56, true}};
        std::array<SiegeEvent, 16> events; i32 count = 0;
        for (i32 t = 0; t < 2500; ++t) {
            if (t % 50 == 0) { players[0].x = 48 + (t / 50) % 8; city.Field(players); }
            if (killSome && t % 97 == 0 && h.squadCount > 0) ReportSiegeKills(h, h.squads[0].id, 3);
            if (t % 300 == 0) ReportSiegeStress(h, 400);
            StepSiegeHorde(h, rules, city.arena, players, city.dist, 9000, 950, events, count);
        }
        return SiegeHordeDigest(h);
    };
    LC_CHECK_EQ(run(42, true), run(42, true)); LC_CHECK_NE(run(42, true), run(43, true)); LC_CHECK_NE(run(42, true), run(42, false));
}
LC_TEST(siege_kills_empty_squads_and_the_lost_are_retired) {
    CityArena city; SiegeDirectorRules rules; rules.calmTicks = 0; SiegeHorde h; StartSiegeHorde(h, 3, rules);
    std::array<SiegePlayer, 1> players = {SiegePlayer{8, 8, true}}; LC_CHECK(city.Field(players));
    std::array<SiegeEvent, 16> events; i32 count = 0;
    for (i32 t = 0; t < 600 && h.squadCount == 0; ++t) StepSiegeHorde(h, rules, city.arena, players, city.dist, 40000, 1000, events, count);
    LC_CHECK(h.squadCount >= 1);
    const u32 id = h.squads[0].id; const i32 alive = h.squads[0].alive;
    LC_CHECK(!ReportSiegeKills(h, id + 1000, 1)); LC_CHECK(!ReportSiegeKills(h, id, 0));
    LC_CHECK(!ReportSiegeSquadCell(h, city.arena, id, 50, 50));                              // a building is no place to stand
    LC_CHECK(ReportSiegeSquadCell(h, city.arena, id, 16, 8)); LC_CHECK_EQ(FindSiegeSquad(h, id)->x, 16);
    LC_CHECK(ReportSiegeKills(h, id, alive + 50)); LC_CHECK_EQ(h.killedTotal, alive);
    StepSiegeHorde(h, rules, city.arena, players, city.dist, 40000, 1000, events, count);
    bool removed = false; for (i32 e = 0; e < count; ++e) removed |= events[static_cast<std::size_t>(e)].kind == SiegeEventKind::SquadRemoved && events[static_cast<std::size_t>(e)].id == id;
    LC_CHECK(removed); LC_CHECK(FindSiegeSquad(h, id) == nullptr);
    // The players leave for the far corner: whoever is left behind is retired, not teleported.
    for (i32 t = 0; t < 400; ++t) StepSiegeHorde(h, rules, city.arena, players, city.dist, 40000, 1000, events, count);
    players[0] = SiegePlayer{88, 88, true}; LC_CHECK(city.Field(players));
    StepSiegeHorde(h, rules, city.arena, players, city.dist, 40000, 1000, events, count);
    for (i32 i = 0; i < h.squadCount; ++i) { const i64 dx = h.squads[i].x - 88, dy = h.squads[i].y - 88; LC_CHECK(dx * dx + dy * dy <= i64(rules.despawnCells) * rules.despawnCells); }
}
LC_TEST(siege_weather_is_gated_by_stage_and_only_storms_strike) {
    CityArena city; const SiegeWeatherRules rules; const std::array<SiegePlayer, 1> players = {SiegePlayer{48, 48, true}};
    Rng rng(5); SiegeWeatherState w; i32 strikes = 0, onBuildings = 0; std::set<i32> seen;
    for (i32 t = 0; t < 60000; ++t) {
        const SiegeWeatherStep step = StepSiegeWeather(w, rules, rng, 0, city.arena, players);
        seen.insert(static_cast<i32>(w.kind)); LC_CHECK(!step.strike);
        LC_CHECK(w.kind == SiegeWeather::Clear || w.kind == SiegeWeather::Rain);                 // stage 0 knows only these
    }
    LC_CHECK_EQ(seen.size(), std::size_t(2));
    Rng late(5); w = SiegeWeatherState(); seen.clear();
    for (i32 t = 0; t < 200000; ++t) {
        const SiegeWeatherStep step = StepSiegeWeather(w, rules, late, 5, city.arena, players);
        seen.insert(static_cast<i32>(w.kind));
        if (!step.strike) continue;
        ++strikes; LC_CHECK(w.kind == SiegeWeather::Storm); LC_CHECK(SiegeInside(city.arena, step.at.x, step.at.y));
        LC_CHECK(step.at.onBuilding == !SiegeOpen(city.arena, step.at.x, step.at.y)); if (step.at.onBuilding) ++onBuildings;
        LC_CHECK(step.at.x >= 48 - rules.strikeNearCells && step.at.x <= 48 + rules.strikeNearCells);
    }
    LC_CHECK_EQ(seen.size(), std::size_t(SiegeWeatherCount)); LC_CHECK(strikes > 20); LC_CHECK(onBuildings > 5);   // lightning finds buildings
    Rng a(9), b(9); SiegeWeatherState wa, wb;
    for (i32 t = 0; t < 20000; ++t) { StepSiegeWeather(wa, rules, a, 3, city.arena, players); StepSiegeWeather(wb, rules, b, 3, city.arena, players); }
    LC_CHECK(wa.kind == wb.kind); LC_CHECK_EQ(wa.ticksLeft, wb.ticksLeft); LC_CHECK(a == b);
}
LC_TEST(siege_loot_respects_the_stage_and_what_a_survivor_carries) {
    std::array<SiegeWeaponRule, SiegeWeaponCount> weapons; for (i32 w = 0; w < SiegeWeaponCount; ++w) weapons[static_cast<std::size_t>(w)] = DefaultSiegeWeapon(static_cast<SiegeWeapon>(w));
    const SiegeLootRules rules; Rng rng(3); i32 weaponRolls = 0, rounds = 0, medkits = 0, shields = 0;
    for (i32 n = 0; n < 4000; ++n) {
        const SiegeLootRoll roll = RollSiegeLoot(rng, rules, 0, 1, weapons);          // stage 0, pistol only
        LC_CHECK(roll.kind != SiegeLoot::Rounds);                                      // the pistol needs none
        if (roll.kind == SiegeLoot::Weapon) { ++weaponRolls; LC_CHECK(roll.weapon == SiegeWeapon::Shotgun); LC_CHECK_EQ(roll.amount, weapons[1].magazine); }
        else if (roll.kind == SiegeLoot::Medkit) ++medkits; else ++shields;
    }
    LC_CHECK(weaponRolls > 1500 && weaponRolls < 2100); LC_CHECK(medkits > shields);
    std::set<i32> found;
    for (i32 n = 0; n < 4000; ++n) {
        const SiegeLootRoll roll = RollSiegeLoot(rng, rules, 4, 0x03, weapons);        // late, carrying pistol and shotgun
        if (roll.kind == SiegeLoot::Weapon) { found.insert(static_cast<i32>(roll.weapon)); LC_CHECK(weapons[static_cast<std::size_t>(static_cast<i32>(roll.weapon))].stage <= 4); LC_CHECK(roll.weapon != SiegeWeapon::Pistol && roll.weapon != SiegeWeapon::Shotgun); }
        if (roll.kind == SiegeLoot::Rounds) { ++rounds; LC_CHECK(roll.weapon == SiegeWeapon::Shotgun); LC_CHECK_EQ(roll.amount, weapons[1].magazine * rules.roundsMagazines); }
    }
    LC_CHECK_EQ(found.size(), std::size_t(6)); LC_CHECK(rounds > 500);
    for (i32 n = 0; n < 500; ++n) LC_CHECK(RollSiegeLoot(rng, rules, 9, 0xff, weapons).kind != SiegeLoot::Weapon);   // nothing left to find
    Rng a(8), b(8); for (i32 n = 0; n < 200; ++n) { const SiegeLootRoll x = RollSiegeLoot(a, rules, 2, 5, weapons), y = RollSiegeLoot(b, rules, 2, 5, weapons); LC_CHECK(x.kind == y.kind && x.weapon == y.weapon && x.amount == y.amount); }
    const SiegeVitalsRules vitals; SiegeVitals v = FreshSiegeVitals(vitals); ApplySiegeDamage(v, vitals, 6000, SiegeDamage::Kinetic);
    LC_CHECK_EQ(RefillSiegeShield(v, vitals), 6000); LC_CHECK_EQ(v.shieldCp, vitals.maxShieldCp); LC_CHECK_EQ(RefillSiegeShield(v, vitals), 0);
}
LC_TEST(siege_steps_allocate_nothing) {
    if (!AllocTrackingEnabled()) return;
    CityArena city; SiegeDirectorRules rules; rules.calmTicks = 0; SiegeHorde h; StartSiegeHorde(h, 1, rules);
    const SiegeWeatherRules weatherRules; SiegeWeatherState w; Rng rng(2); const SiegeVitalsRules vitalsRules; SiegeVitals v = FreshSiegeVitals(vitalsRules);
    const std::array<SiegePlayer, 1> players = {SiegePlayer{48, 48, true}}; std::array<SiegeEvent, 16> events; i32 count = 0;
    const SiegeWeaponRule rifle = DefaultSiegeWeapon(SiegeWeapon::Rifle); SiegeFireState fire = FreshSiegeFireState(rifle);
    {
        const NoAllocScope guard("siege director, field, weather, vitals and weapons");
        for (i32 t = 0; t < 1500; ++t) {
            if (t % 20 == 0) BuildSiegeField(city.arena, players, city.dist, city.queue);
            StepSiegeHorde(h, rules, city.arena, players, city.dist, 9000, 1000, events, count);
            StepSiegeWeather(w, weatherRules, rng, 4, city.arena, players);
            ApplySiegeDamage(v, vitalsRules, 50, SiegeDamage::Acid); TickSiegeVitals(v, vitalsRules, 1000, false);
            AdvanceSiegeFire(fire, rifle, 50); TrySiegeFire(fire, rifle, 0); if (fire.magazine == 0) StartSiegeReload(fire, rifle);
            SiegeWeaponDamageCp(rifle, SiegeZone::Head, 3000, 200);
        }
    }
    LC_CHECK(h.spawnedTotal > 0);
}
