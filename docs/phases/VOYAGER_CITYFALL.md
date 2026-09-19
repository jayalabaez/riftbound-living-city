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
on a tangent-plane grid of 4 m cells baked from the building footprints:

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
| CF1 | The mode flag and slot, `siege.json`, shield and health on the explorer, the pistol with hit zones, the Ravager, head burst and blood, the director driving close-tier actors, HUD, headless and networked audit | Done: 20 audit checks headless, 25 rendered, 27 networked (below) |
| CF2 | Pickups and the other seven weapons; Stalker, Breacher (walls), Corroder (acid pools), Screecher | Done: 30 audit checks headless, 34 rendered with four captures, networked with five peer checks (below). The Tempest arc came forward from CF3 |
| CF3 | Weather presentation and effects; Tempest; lightning through the structure rule | Done: 36 audit checks headless, rendered with seven captures, networked with seven peer checks (below) |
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

## CF1 — the vertical slice, 2026-09-18

Play it: `Play Cityfall.cmd` (solo) or `Host Cityfall.cmd` and `Join Co-op.cmd`. The flag is
`-VoyagerCityfall` with `-VoyagerHomeBase`; the run keeps its own slot, `Voyager-Cityfall`.

- **The director actor** (`AVoyagerCityfall`, `VoyagerCityfall.cpp`) exists only under the
  flag, registers itself so `Find` is a pointer compare, and on the authority bakes the arena
  once: 120 × 120 cells of 4 m over Asterion Capital, a cell blocked when its centre or an inset
  corner stands in a settlement footprint or outside the streets. It steps the core at 20 Hz,
  rebuilds the flow field four times a second from the survivors' cells (a survivor indoors is
  approached through the building's door), materialises close squads two bodies a tick up to 40,
  and moves every body in one loop: along the field toward the next cell's centre, straight at
  a survivor it can see within 16 m, with separation from a 2 m spatial hash.
- **Survivors.** Shield and health are the core's `SiegeVitals` per controller; the pawn's
  `TakeDamage` routes there, a medkit heals there, `CanAct` asks the siege whether the survivor
  is down (the city core keeps writing resident health into the pawn, so the pawn's own number
  cannot be the gate). A downed survivor is helped up with E by a friend who stays within
  2.8 m and is not hit. With nobody standing the run is lost and a new one starts after 8 s.
- **Weapons.** The armed trigger (`ServerMine` in weapon mode) belongs to the siege: the
  authority advances the held weapon's clock every tick, refuses a pull inside the cadence (80 ms
  tolerance), traces each pellet with seeded spread, resolves the zone from the component hit
  (the head sphere, else height on the body), applies the core's damage, chains the arc rifle,
  blasts the launcher through `Explode`, and passes structure damage to the real destruction
  rule. All eight weapons are rows; CF1 hands out only the pistol (`GrantWeapon` is what CF2's
  pickups call). X and Z step through owned weapons, R reloads; the explorer's own blaster is
  off in a siege.
- **The monster** (`AVoyagerMonster`, `VoyagerMonster.cpp`) is a plain actor: a body capsule
  that blocks pawns and shots, a head sphere, a replicated pose at 12 Hz interpolated on every
  machine, and an articulated body of about 35 basic-shape parts sharing five material
  instances, with a run, an attack, a stagger and a fall. All seven kinds have a look; only the
  Ravager spawns at stage 0.
- **Heads and blood.** A kill replicates one `FVoyagerSiegeDeathCue` (dead, head burst, zone,
  direction, seed, time). Every machine hides the head parts, shows the neck stump, and builds
  the rest from the seed out of three instanced pools that never allocate in play: 220 droplets
  that fly as streaks under gravity and land as stains, 48 bone fragments that come to rest,
  150 stains in a ring that replaces the oldest; the wall behind a burst head takes a large
  stain and a few small ones. `voyager.Gore` 0/1/2 is off, reduced, full. Tracers are a
  stretched instance for 70 ms.
- **HUD.** Shield and health bars, the held weapon with magazine and reserve, kills and
  headshots, the director's stage, phase, weather, horde, near count and ring, the way out
  relative to where the survivor looks, team bars, downed and bleed-out timers.

### Changes from the plan

- The audit's hold keeps the director in its calm rather than skipping its step, because tiers
  and movement are computed in the same step a squad needs to materialise.
- A weapon's reload finishes on the core tick, not on the next trigger pull: the first version
  advanced the fire state only when firing, so an empty magazine stayed empty.
- Bodies are built two a tick and timed apart from the director: with a material instance per
  part a tick that built four bodies cost 4.4 ms; with five shared instances a body costs
  0.54 ms and the worst tick 1.3 ms.
- Interiors: a monster follows a survivor through a door and then walks straight at it on the
  ground floor, through interior partitions; upper floors and proper indoor paths are CF2.
- Citizens carry on with their day in a siege. They are not targets yet (CF2).
- A close squad appears at 40 m with no mid-tier stand-in yet, so bodies can be seen arriving
  into existence down a long street (CF4).

### Evidence

Headless editor, seed 42, **20 audit checks in 97 s** (script 23 of 23):

| Check | Result |
|---|---|
| `CITYFALL_MODE_READY`, `ARENA_MATCHES_THE_CAPITALS_FOOTPRINTS` | 120 × 120 cells baked in 60 ms, 9,879 open (69%); all 60 buildings' interiors blocked, all 60 doors open and reachable, 81 of 81 street nodes open |
| `SURVIVOR_STARTS_WITH_PISTOL_SHIELD_AND_HEALTH` | pistol only, 12 rounds, endless reserve, 100 shield, 100 health, armed |
| `CLOSE_SQUAD_MATERIALISES` | a three-runner squad placed in a visible street is three actors with bodies in 0.05 s |
| `PISTOL_TORSO_HIT_DAMAGES`, `FIRE_CADENCE_ENFORCED_BY_THE_AUTHORITY` | 60.00 → 36.00 health for the 24-point round; a second pull in the same frame refused and harmless |
| `PISTOL_HEADSHOT_KILLS_AND_BURSTS_THE_HEAD`, `HEAD_BURST_BUILDS_LOCAL_GORE` | one round to a fresh runner's head: dead, cue says burst, head parts hidden, the squad's record 3 → 2; 113 droplets in flight and a new stain |
| `MONSTER_ATTACK_DRAINS_THE_SHIELD_FIRST` | first contact after 2.2 s: shield 91, health 100 |
| `MAGAZINE_EMPTIES_AND_RELOADS`, `WEAPON_PICKUP_AND_SWITCH` | twelve rounds, a reload no faster than 1.4 s; a granted rifle is owned, held and loaded, and X returns to the pistol |
| `SHIELD_RETURNS_AFTER_SIX_SECONDS`, `DAMAGE_PAST_THE_SHIELD_REACHES_HEALTH`, `MEDKIT_RESTORES_HEALTH_ONLY` | a 20-point dent sits untouched for the delay and is full 7.0 s after it; 130 points leave shield 0 and health 70; a medkit restores health and no shield |
| `DIRECTOR_SPAWNS_FAR_AND_OUT_OF_SIGHT` | three squads at 61–167 m, 22–45 field steps, never in the escape sector, never in a line of sight from the survivor's eye |
| `PEAK_CLOSES_THE_RING`, `THE_HORDE_REACHES_THE_SURVIVOR` | the peak came 69 s after release with 24 alive, the ring reached 16 m, 16 bodies close |
| `SURVIVOR_GOES_DOWN_AT_ZERO_HEALTH`, `LOST_RUN_STARTS_OVER` | left alone, down at zero; with nobody standing the run is lost and seed 43 starts with fresh vitals and no bodies |
| `DIRECTOR_FIELD_AND_MONSTERS_WITHIN_BUDGET` | director 0.001 ms a tick (worst 0.57), field 0.058 ms (worst 0.10), sixteen monsters 0.054 ms a frame (worst 0.47), a body 0.54 ms (worst tick 1.27) |

Rendered: 25 of 25 with `CityfallHorde` and `CityfallHeadBurst` captured while the survivor
looks where it shoots. Networked: **27 of 27**; the peer saw the director and its own survivor
replicate, the monsters with bodies, and built the head burst from the cue (110 droplets, 3
stains); host director worst 0.02 ms with two survivors.

Packaged (`Package.ps1`, 8 archived files, 0 errors, 0 warnings): the audit passed solo (20 audit
checks in 97 s; director worst 0.32 ms, sixteen monsters 0.033 ms a frame, a body 0.27 ms, worst
body-building tick 0.68 ms) and networked. Regressions on the CF1 build: gear, hunt, survival,
police, home and destruction audits passed.

## CF2 — caches, the other weapons, five abilities, an evacuated city, 2026-09-18

- **Caches.** `AVoyagerSiegeCache` is a small replicated crate with a lit band, stood a step inside
  the door of a building and off to one side. A run starts with 14 in 14 different buildings and
  every new stage restocks 6 (`siege.json` `loot`). What a crate holds is decided when it is
  opened, by the pure rule `RollSiegeLoot` (tested in `test_siege.cpp`): a weapon the stage allows
  and the survivor lacks at 45%, otherwise rounds for a weapon it carries, a medkit, or a shield
  cell by weight. So the same city gives better things later, the pistol never rolls rounds, and
  nothing rolls a weapon the stage has not reached. E beside a crate opens it (`ServerInteract`
  tries a revive, then a crate, then everything else E did). A medkit goes into the backpack
  (Q to hold, LMB to use); a shield cell fills the shield; a weapon is granted loaded and held.
  The HUD marks crates within 90 m and prompts beside one. Where crates stand and what they hold
  are two seeded streams, so frame timing never reorders the draws.
- **Abilities**, in the director's one monster loop, each on the cooldown and range of its row:
  - *Stalker* — with a clear line between 3.2 m and 12 m it leaps (pose state 4, flat out, claws
    first) and the leap lands one and a half times its claws as impact.
  - *Corroder* — spits where a survivor stands: a replicated `FVoyagerSiegePool` that starts to
    burn after 0.6 s and lasts 7 s, 18 points a second as acid (half of acid goes past the
    shield). At most 12 pools; every machine draws them from two instanced discs, a dark wet
    slick with a dim core, skewed by the pool's own place so no two look stamped.
  - *Screecher* — needs no line of sight: within 48 m it marks a survivor for 6 s. A marked
    survivor is preferred by every body choosing whom to hunt, and its HUD says so. The pack near
    a screecher already runs faster in the core; the bodies now run at the same pace.
  - *Tempest* — an electric arc at 22 m, twice as often in a storm. Electric damage takes double
    from a shield and half past it, by the vitals rule. It draws with the arc rifle's tracer.
  - *Breacher* — when its target hides indoors and a wall is within arm's reach on the line
    between them, it strikes the wall through `AVoyagerDestruction::DamageHit`: the real opening
    and support rule (D-046), saved and replicated like any other damage. It still walks to the
    door if no wall is in reach.
- **An evacuated city.** Under a siege `AVoyagerCitizenManager` clears its population and places
  nobody: the capital's streets belong to the survivors and the horde. The 54,000 records of the
  planetary city core keep running; only embodied citizens are withheld.
- **HUD.** Crate markers and the open prompt, the marked warning, and indoors the panel speaks of
  caches and walls instead of residents.

### Changes from the plan

- A Breacher's blow was 900 structure damage, a 2.1 m opening in one strike, and cost 4.2–6.0 ms
  of present-and-emit in the editor — at or over the 5.6 ms first-hit gate the destruction audit
  applies. It is now 450 (a 1.2 m opening) every 1.6 s, so a wall is opened in several blows:
  2.9 ms present-and-emit, 4.0 ms for the whole call, and it reads better.
- Crates were first spawned all at once inside the director's tick (3.0 ms worst). They are now
  queued and built two a tick, never in a tick that built bodies: 0.21 ms a crate, 0.51 ms worst.
- A lost run starting over destroys every body and crate once. That one-off is timed apart from
  the director's tick (1.2 ms headless) and answers to the frame's 5.6 ms headroom, as the wall
  strike does. In a rendered editor those two are reported, not gated: the game thread shares
  its time with the editor's own rendering (10 ms wall strike there).
- The Tempest's arc was planned for CF3 with the weather; its rule sits with the other abilities,
  so it came forward. Its storm visuals stay in CF3.
- Not done in CF2: monsters still cross interior partitions once past a door, and a Breacher
  does not yet walk through the hole it made (the arena grid keeps interiors blocked; CF4 adds
  dynamic cells with the mid tier). Weapons are found only in crates, not on the ground.

### Evidence

Headless editor, seed 42, **30 audit checks in 124 s**. New in CF2:

| Check | Result |
|---|---|
| `CITIZENS_EVACUATED` | no citizen actor exists in the capital under a siege |
| `CACHES_PLACED_IN_BUILDINGS` | 14 standing, 14 inside the footprint of the building they name, 14 different buildings |
| `CACHE_GIVES_STAGE_APPROPRIATE_LOOT` | three crates at stage 0 through the E key's RPC: a medkit, a shield cell, a medkit; nothing above stage 0 |
| `LATER_STAGES_FIND_BETTER_WEAPONS` | at stage 4 the next crate held the cryo projector |
| `STALKER_POUNCES` | pose state 4 seen, then 24 points off the survivor 1.9 s after the stalker appeared |
| `CORRODER_POOL_BURNS` | a pool within 2.6 m of a survivor, drawn, burning health (100.00 → 99.40 in the first polls) past a full shield, gone on time |
| `SCREECHER_MARKS_A_SURVIVOR` | marked 0.6 s after it appeared; the mark faded on its 6 s |
| `TEMPEST_ARC_BURNS_SHIELD_DOUBLE` | a 26-point arc took exactly 52 off a full shield and nothing off health |
| `BREACHER_BREAKS_INTO_A_BUILDING` | the survivor indoors and marked; from 16 m behind the building the breacher's first blow left one opening in the building's saved record after 1.2 s |
| `DIRECTOR_FIELD_AND_MONSTERS_WITHIN_BUDGET` | director 0.001 ms a tick (worst 0.02), field 0.058 ms, monsters 0.052 ms a frame (worst 0.59), a body 0.65 ms, a crate 0.21 ms (worst tick 0.51) |
| `WALL_STRIKE_AND_RESTART_WITHIN_FRAME_HEADROOM` | wall strike 2.9 ms present-and-emit (4.0 ms whole call), restart 1.2 ms, against 5.6 ms |

Rendered: all checks with `CityfallCache` and `CityfallAcidPool` captured beside the two CF1
captures. Networked: 29 host checks and five on the peer, which now also stays to see the crates (REMOTE_SEES_CACHES) and a burning pool drawn from the replicated array (REMOTE_SEES_THE_ACID_POOL); host checks read the worst-off survivor, so a peer leaving is never read as damage.

Packaged (Package.ps1, 0 errors, 0 warnings): solo 30 audit checks in 124 s (director worst 0.02 ms, monsters 0.031 ms a frame, a body 0.30 ms, a crate 0.09 ms, wall strike 2.2 ms present-and-emit and 2.8 ms whole, restart 0.6 ms) and networked 29 host checks with the five peer checks. Regressions on the CF2 build, one at a time: city life, crime, police, hunt, home, survival, gear and destruction audits passed; normal expedition saves unchanged.

Process note: the CF2 editor builds were first made with `Scripts/Build.ps1`, which also reruns
every content bootstrap and rewrote 146 art assets byte-differently. None of that was intended;
those files were restored to their committed state, and the headless and packaged solo audits
were rerun on the restored assets with a compile-only build (30 checks each, the figures above
within noise). Code-only iteration uses the plain UBT build line.

## CF3 — weather you can see, and a Breacher that comes through the wall, 2026-09-18

What the weather *does* was already the pure core's (CF0): how long each lasts and at which
stage it may come, how far anyone can see in it (which is also how near the director may spawn
unseen), what it does to a shield's recharge and to the horde's pace, acid under open sky, and
where lightning lands. CF3 shows it, on every machine, from the replicated weather byte and one
unreliable strike cue (`VoyagerCityfallWeather.cpp`). Nothing here decides anything.

- **Mist.** Voyager had no distance fog at all: its worlds are spheres, and height fog has no
  height to fall off along. The mist is an exponential fog with the smallest falloff the engine
  takes, carried with the local camera, so over a street it is uniform. Its density is derived
  from the rule, not tuned by eye: transmittance e^-3 at the weather's `visibility_m`, so what
  stands that far off keeps about a twentieth of its contrast (fog 32 m, storm 60 m, acid rain
  70 m, rain 90 m, clear none). It thins under a roof and is lit by what day there is.
- **A darker sky.** Fog can only add light, so a storm was pale. `AVoyagerWorld::SetSkyDimming`
  (presentation only, zero outside a siege) takes a share of the sun, the skylight and the fill:
  storm 0.9, acid rain 0.6, rain 0.45, fog 0.3, eased over four seconds and halved indoors.
- **Rain.** 420 pooled streaks fall through a 10 m column around the eye, none under a roof and
  none against the lens. The first version (1.2 cm wide, unlit) was invisible: thin fast geometry
  is erased by temporal anti-aliasing and unlit grey reads black under a dimmed sky. Streaks are
  now 1.9 cm by 1.6 m and lit a little from within; acid rain is a sick green.
- **Lightning.** A strike replicates as one cue. Every machine builds a twelve-segment bolt from
  the cloud base (seeded by where it lands, so it is the same bolt everywhere), a cold flash that
  flickers out in 0.4 s, and thunder that arrives when sound would (343 m/s). On open ground a
  bolt is electric damage by distance through the vitals rule; on a roof it is a real blast
  through the structure rule, saved and replicated like any other damage.
- **HUD.** One line says what the sky means: sight in metres, that the horde arrives unseen in
  fog, that shields recharge slowly in a storm, and in acid rain to get under a roof.
- **The Breacher, fixed.** The networked run exposed that CF2's Breacher only struck a wall when
  it happened to materialise within reach of one; otherwise it followed the street's shared flow
  field (toward whichever survivor is nearest by path) and never reached its indoor prey's wall.
  Now a Breacher whose prey hides indoors within 26 m leaves the flow and walks straight at it
  until the wall stops it, opens the wall, widens the opening with a blow to the rim beside it,
  and goes in through it. The audit watches it do so: two blows, two openings in the saved
  record, and the survivor indoors is hit 6.2 s after the first blow.

### Evidence

Headless editor, seed 42, **36 audit checks in 174 s**. New in CF3:

| Check | Result |
|---|---|
| `BREACHER_COMES_THROUGH_THE_WALL` | 2 blows, 2 openings, the survivor indoors hit (200.00 → 168.00) 6.2 s after the first blow |
| `FOG_MIST_MATCHES_THE_RULES_VISIBILITY` | mist settled within 5% of 0.938 (32 m) in 12 s; no rain in fog |
| `ACID_RAIN_BURNS_ONLY_UNDER_OPEN_SKY` | three seconds outdoors took 4.96 off the shield under 191 streaks; 2.5 s indoors took nothing and showed none |
| `LIGHTNING_STRIKES_A_SURVIVOR_AND_IS_SHOWN` | a bolt in the survivor's cell: shield 100 → 45.74, health untouched, the cue presented once, the flash alight, sky dimming 0.66 and rising |
| `LIGHTNING_DAMAGES_A_BUILDING_THROUGH_THE_STRUCTURE_RULE` | a bolt on the nearest undamaged roof left a saved record, integrity 1200 → 780 |
| `THE_SKY_CLEARS` | mist, rain and dimming all back to nothing 19 s after the weather cleared |
| budget | weather 0.007 ms a frame (worst 0.12); a wall strike 2.1 ms present-and-emit (3.0 whole); a bolt on a roof 6.7 ms whole call — a one-off blast, reported, the same cost any blast pays (D-047) |

Rendered: all checks with seven captures (`CityfallFog`, `CityfallAcidRain`, `CityfallStorm` new).
Networked: 35 host checks and seven on the peer, which now stays to see the weather
(`REMOTE_SEES_THE_WEATHER`: its own mist and streaks from the replicated byte) and a strike
(`REMOTE_SEES_LIGHTNING`). Packaged (Package.ps1, 0 errors, 0 warnings): solo 36 checks in 173 s (weather 0.006 ms a frame, worst 0.04; a wall strike 1.5 ms present-and-emit and 1.9 whole; a bolt on a roof 3.4 ms, inside the headroom; restart 0.6 ms) and networked 35 host checks with the seven peer checks.

Regressions on the CF3 build, one at a time: excavation, surface, destruction, gear, police and city life audits passed (the first two because the world's lighting gained the dimming factor); normal expedition saves unchanged.

Known limits after CF3: no wet ground, puddles or wind; thunder reuses the explosion sound at a
low pitch; rain does not yet fall through a breached roof; a bolt on a roof is above the 5.6 ms
headroom in the editor build and should be measured again under CF4's stress scene.
