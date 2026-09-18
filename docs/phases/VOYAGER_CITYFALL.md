# Voyager Cityfall: a cooperative siege of the city

The owner's 2026-09-18 request: a mode "like Left 4 Dead" inside this engine. Monsters with
abilities, heads that burst, blood, weapons to collect starting from a handgun, escalating
monsters, weather that changes visibility, breaks buildings and hurts the players, shields and
health, a whole big city in multiplayer, and an enemy that attacks as an army and closes the
space around the players. The decision record is D-051. This page holds the design, the steps
and their evidence. Everything here is original: no franchise name, creature, map or asset.

## The design in one page

**Where it lives.** A third Voyager play mode, not a new game. It starts on Asterion Prime, in
Asterion Capital: the city already streams for four players, its settlement buildings already
have interiors and the D-046/D-050 destruction, and the skyline around them is already bounded
fabric. The mode is a flag (`-VoyagerCityfall`), a director actor and its own save slot; the
expedition, the economy and the excavation are untouched and the ordinary mode is unchanged.

**The rule lives in the pure core** (`Sim/include/livingcity/siege/Siege.h`, R1/R2/R3). Shield
and health, weapons and hit zones, the monster table, the weather and the director are integer,
seeded and allocation-free. Unreal presents and reports; it never decides a spawn, a phase or a
damage number.

**A run.** Four survivors start with a service pistol, 100 shield and 100 health. The director
moves through *calm → build-up → peak → relax* like a conductor: it spends a budget of monsters
that grows with the stage (one stage every three minutes, six stages), it reads stress (damage
taken, a friend down, loud weapons) to decide when the peak comes, and after a peak it lets
the team breathe. Weapons, ammunition, medkits and shield cells are found in the city's
buildings, better ones in later stages. The run ends at an extraction after the last stage,
with the Colossus between the team and the ship.

**The army.** The director never commands monsters one by one. It commands at most 32 *squads*
on a tangent-plane grid of 8 m cells baked from the building footprints:

- A flow field (breadth first from the players, rebuilt a few times a second) is the path of
  every squad and every monster: one grid, no per-monster pathfinding.
- Eight sectors around the players' centre. New squads are sent to the least held sector;
  runners split into a front and two flanks that walk to their sector's ring cell before they
  turn in; spitters and arc-casters hold four cells out; the shrieker hangs back and hastens
  squads within 48 m.
- The ring is 96 m in the build-up and closes to 8 m through a peak: that is "closing the
  space". One sector is always the **escape**: no squad is ever assigned to it and nothing
  spawns in it, and it moves at most every 30 s to the sector the horde holds least. Closing in
  never means a sealed box.
- Spawns are fair: never within 40 m of a player by walking distance, never in a line of sight
  unless the weather hides it (fog brings the horde closer because it can), never in the
  escape sector.

**Three tiers, one count.** A squad is a record (kind, role, sector, cell, members alive). Far
from every player it is only that record, moved by the core at its walking speed. Within 136 m
it is *mid*: the host may draw it as instanced bodies with no actors. Within 40 m it is
*close*: the host materialises its members as actors with hit zones, and reports their deaths
back. A thousand monsters in the city is a thousand in records, a hundred on screen and forty
with full behaviour, the same pattern that carries 54,000 residents with 72 embodied.

**Monsters** (original): *Ravager* the pack runner; *Stalker* the flanker that pounces;
*Breacher* the armoured one that opens walls and cover through the real destruction rule;
*Corroder* that spits acid pools, which eat shield and keep burning; *Screecher* that marks a
survivor and hastens the pack; *Tempest* that arcs at shields and is at home in storms;
*Colossus* the finale's boss, which the dice never place. Each is a row in `siege.json`.

**Heads and blood.** The authority traces the shot, resolves the zone from the component hit
(head, torso, limb) and applies the core's damage. A fatal head hit at or above the monster's
burst threshold replicates one small death cue (kind of death, direction, seed). Every client
builds the rest locally from the seed: the head is removed, a neck stump is shown, a burst of
droplets and fragments flies on simple ballistics from a pool, and splats are laid on the
ground and the wall behind. Nothing of it replicates, all of it is capped (decals and droplets
per client), and a gore setting offers full, reduced and off.

**Weapons** are rows, not code: pistol (endless reserve, precise, 2.5× head), pump shotgun
(eight pellets, staggers, opens doors), SMG, assault rifle (some armour pierce), arc rifle
(electric, chains to three), cryo projector (slows), grenade launcher (blast, real structural
damage), rail cannon (pierces all armour). The authority owns the magazine, the reserve and the
cadence in milliseconds with a small tolerance for a client's clock; the client plays recoil,
flash and sound at once.

**Shield and health.** The shield absorbs first and returns 6 s after the last damage at 20 a
second; health returns only from medkits. Electricity burns twice its amount of shield and half
on flesh; acid sends half past the shield and keeps burning for 3 s; a heavy impact staggers.
At zero health a survivor is down for 20 s and a friend revives in 3.5 s of uninterrupted help.

**Weather** is seeded and staged: clear, rain (90 m sight), fog (32 m sight, so spawns come
closer), storm (lightning every 3–11 s, most of it near the players; a bolt on a building is a
real blast through the structure rule, a bolt in the street is electric damage in 9 m; shields
return at a quarter rate), acid rain (no shield regeneration and a slow drain under open sky,
so interiors matter).

## Performance and multiplayer: how it has to be built

1. **Authority.** One authority per run, listen server first and a dedicated server build
   later; many runs are many processes. A single city is never split across servers: that is
   MMO hand-off technology and buys nothing for four players.
2. **No character movement component on monsters.** Monsters are plain actors with a compact
   replicated pose, the pattern the animals and police units already use; the authority moves
   them along the flow field with separation from a spatial hash (cells, never all pairs).
3. **Budgets, first guess, to be replaced by measurements:** 40 close actors, 80 mid bodies,
   1,000 in records; director 0.3 ms a tick at 20 Hz; monsters 1.5 ms of game thread at 40;
   field rebuild 0.4 ms at 96×96 four times a second; 150 blood splats and 200 droplets per
   client; pose replication under 20 KB/s per client at 40 close monsters.
4. **Replication.** Poses are quantised and sent at 10–15 Hz with client interpolation; death
   cues are one unreliable multicast; squads replicate only as HUD markers. Relevancy is by
   distance. Replication Graph and a dedicated server come with the scale step, after the
   vertical slice holds its budget; Iris is still experimental in 5.8 and is not used.
5. **Destruction stays bounded.** Only settlement buildings carry the storey and support
   record; the skyline is fabric. Breachers and lightning go through the existing rule, so
   damage saves, replicates and costs what it already costs.
6. **The city.** Asterion's skyline presenter already bounds streaming for four views. The
   arena grid is baked once per run from the settlement's footprints around the start.

## Steps

| Step | Content | Status |
|---|---|---|
| CF0 | Pure core: vitals, weapons, monsters, arena field, weather, director; 13 tests | Done (below) |
| CF1 | The mode flag and slot, `siege.json`, shield and health on the explorer, the pistol with hit zones, the Ravager, head burst and blood, the director driving close-tier actors, HUD, headless and networked audit | Not started |
| CF2 | Pickups and the other seven weapons; Stalker, Breacher (walls), Corroder (acid pools), Screecher | Not started |
| CF3 | Weather presentation and effects; Tempest; lightning through the structure rule | Not started |
| CF4 | Mid tier as instanced bodies, stress scene in the benchmark, budgets measured, packaged and networked soak | Not started |
| CF5 | Objectives, extraction and the Colossus; downed and revive presentation; gore setting | Not started |
| CF6 | Dedicated server target and Replication Graph, four-client soak with latency and loss | Not started |

## CF0 — the pure core, 2026-09-18

`Sim/include/livingcity/siege/Siege.h`, header only, with `Sim/tests/test_siege.cpp`:

| Test | What it pins |
|---|---|
| `siege_shield_absorbs_first_and_returns_after_the_delay` | shield before health, 6 s delay, 20 a second, weather's regeneration factor, invalid damage ignored |
| `siege_electric_acid_and_impact_behave_differently` | electricity 2× on shield and ½ on flesh, acid's bypass and burn, the stagger threshold |
| `siege_downed_bleeds_out_unless_revived_without_interruption` | 20 s bleed-out, an interrupted revive starts over, revive health, the dead stay dead |
| `siege_weapon_damage_by_zone_distance_and_armour` | zone multipliers, 40% at range, armour, pierce, the head-burst rule on a ravager and a stalker |
| `siege_fire_state_holds_cadence_reload_and_reserve` | cadence with tolerance, reload, the endless sidearm, reserve caps |
| `siege_shipped_tables_are_valid_and_start_with_the_pistol` | every shipped row valid; the Colossus is never rolled |
| `siege_field_walks_streets_and_never_cuts_a_corner` | breadth-first distances round blocks, flow descent, line of sight |
| `siege_director_spawns_hidden_far_and_never_in_the_escape` | nothing in the calm; every spawn open, 40 m away, out of sight, outside the escape; three or more sectors held; caps |
| `siege_director_closes_the_ring_in_a_peak_and_opens_it_after` | stress brings the peak, the ring reaches its end and resets, squads stand on walkable cells |
| `siege_director_is_deterministic_and_seed_sensitive` | same seed and reports give the same digest; another seed or other reports do not |
| `siege_kills_empty_squads_and_the_lost_are_retired` | kill reports, removal events, squads left behind are retired |
| `siege_weather_is_gated_by_stage_and_only_storms_strike` | stage gates, strikes only in storms, near players, on buildings too, deterministic |
| `siege_steps_allocate_nothing` | 1,500 ticks of director, field, weather, vitals and weapons allocate nothing |

Quick CI: 268 of 268.
