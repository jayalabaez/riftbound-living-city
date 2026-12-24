# Riftbound: Voyager

An original procedural space-adventure prototype made in Unreal Engine 5.8.2. Begin beside your scout ship, explore and mine a spherical planet, fly through its atmosphere into space, fight corsairs, cruise to another world, and descend to its surface without a scene transition.

## Play

**[Play Firefight.cmd](Play%20Firefight.cmd)** starts a fresh solo fight on foot at Ember Bastion on Eos c. Your sidearm is ready. Press **W** toward the tower to leave the recovery zone. Restart this shortcut to reset the encounter. It uses a separate profile and leaves your expedition alone.

* **V** draws or stows the sidearm in ordinary exploration. Hold **Left Alt** or **middle mouse** to steady the sight. **LMB** fires, **R** reloads and **RMB** launches an explosive bolt costing four energy cells. Aim away from your feet. The blast can hurt you too.
* **Leg hits** can knock a surviving NPC down. They pull themselves along the ground, try to reach cover, press on the wound and stand up if they survive. Aim low during the crawl. **Arm hits** make armed humans drop their weapon. After finishing first aid they wait five seconds, then try to get close enough to reclaim it. A blocked route or a new wound can delay them. Taking it first leaves them unarmed for the encounter.
* **E** picks up an armed opponent's dropped weapon when you have a clear view within 2.2 m. Give it a moment to land. The first of each type equips automatically. Duplicates replenish cells up to 999. A drop lasts up to 45 seconds and can disappear when its owner despawns. If the NPC gets there first, they can reclaim the weapon.
* **LMB** fires, **RMB** aims a recovered weapon, **R** reloads the shared 24-cell magazine and **2** returns to the sidearm with its explosive alternate fire. Use the wheel or the keys below to select owned weapons. Your host expedition keeps collected weapons. Firefight resets on restart.

| Key | Weapon | Cells per shot | Cells in drop | Best use |
| --- | --- | ---: | ---: | --- |
| **9** | Patrol carbine | 1 | 18 | Sustained automatic fire |
| **0** | Breach shotgun | 3 | 12 | Seven pellets spread around the center dot. Get close so several connect. |
| **-** | Marksman sniper rifle | 4 | 16 | Aim down the scope for long sightlines. Allow time between shots. |
| **=** | Service pistol | 1 | 14 | Compact, precise fire at short range |

* **Watch the shooter.** The patrol keeps its gun up between shots and tries to change the angle on you. Paired guards at each battery favor opposite sides. A shotgunner tries to close to 22 m while a sniper can open fire at 140 m. Watch for the support hand to leave the gun during a reload. Guards look for nearby hard cover and step back out to shoot. On exposed terrain they can only change position.
* **Cover and first aid** use the direction of the last hit. NPCs try to break the line of sight behind nearby solid scenery. On open ground they back away and treat the wound where they can. Applying pressure can stop future blood loss without restoring lost HP. Another hit interrupts treatment and stacked wounds take longer to control.
* Bastion guards have 125 HP and foot officers have 140 HP. Against either, the sidearm deals 34 base damage and the carbine deals 40. Headshots deal 4.2 times base damage, leg hits 80% and arm hits 70%, rounded to whole points and capped at remaining HP. Gaps between limbs and solid cover matter. A short red arc points toward an incoming hit. A white hit marker confirms a hit and a red one confirms a kill.
* **Bleeding** affects residents, security officers on foot and Bastion patrols. A surviving torso hit adds 3 HP of blood loss per pulse, a leg hit adds 2 and an arm hit adds 1. Blast wounds scale with damage. The first pulse comes after 1.1 seconds. An untreated wound clots after five pulses about a second apart. Further hits refresh that count and stack up to 8 HP per pulse. Healing at least 10 HP between checks stops the drain. You can disengage and let the wound take effect. A death pays only once.
* **Chaos falls** follow your shot and the nearby terrain. A leg hit can buckle a knee, a high hit can tip the torso and an explosion can throw a body into cover. A later explosion can lift a recently fallen body again. For a lower physics cost, use `voyager.Ragdolls 4` in the development console. The default is 8 nearby bodies. Use `voyager.Ragdolls 0` to use animated falls. This setting is local and independent of damage and blood effects.
* **Graphic violence** is on by default. Fatal hits to a head, arm or leg sever that part. A strong lethal blast can sever multiple parts. Fresh bodies respond to follow-up hits for up to 12 seconds without additional rewards. In the development console, enter `voyager.Gore 1` for reduced blood, `voyager.Gore 0` to disable blood and visible dismemberment, or `voyager.Gore 2` for full effects. These local settings apply to new impacts and do not change damage.

**[Play Eos Raid.cmd](Play%20Eos%20Raid.cmd)** starts a fresh solo raid on foot facing the enemy flight line. It uses a separate profile under `Saved/EosRaid`. Press **W** to advance beyond the protected landing area. Watch for the **PILOT** marker beside the fighter. Stop the pilot or destroy the fighter before launch to prevent the air attack. A hunter robot can attack even if the fighter never launches.

**Eos c** is the second planet in Asterion. In your regular expedition, select it with **Tab**, press **J** to cruise to orbit and **Ctrl** to descend. Hostile posts extend around the planet, including the far pole. Clearing Ember Bastion only clears its local defenders. **M** shows nearby batteries and the blue diamond for **Cinder Vault** at the north fort.

* Approach the north fort from above. Its three anti-air towers and six infantry guard the landing zone. Watch for a red beam and **ANTI-AIR LOCK** inside 900 m. Each gun takes two seconds to charge. Strafe with **A/D** after it locks, break sight or back out of range. Towers ignore parked ships.
* Aim at a turret. **LMB** fires lasers and **RMB** launches a heavy blaster bolt. If you brought the Peregrine, hold aim until **Q FIRE** appears, then press **Q** to launch a seeker. Missiles can lock before you enter cannon range.
* Descend with **Ctrl** over a clear patch. Brake with **S**, release thrust below 10 m, then press **E** at less than 5 m/s to land and exit. Two soldiers patrol each site. Draw your sidearm with **V**, fire with **LMB**, and reload with **R**. The armored barriers and wrecks can block shots. Keep moving between shots. The central 90 m around the recovery point is clear of infantry attacks.
* At the blue diamond, walk up to the lift entrance and press **E** to descend 18.6 m into **Cinder Vault**. Two armed residents patrol between the bunks and armory. Use the partitions for cover. The surface guns and fliers cannot target you through the rock. Return to the lift and press **E** to go back up.
* Elsewhere, the nearest outpost can scramble its pilot when you come into view. The fighter climbs before lining up a pass. Change direction after the lock warning or get behind solid cover. Beyond 3.3 km from the fort, an additional patrol can intercept flights between 150 m and 3.6 km above terrain. Flying lower still exposes you to local defenses.
* A tower pays 45 minerals, an infantry defender 12, a hunter 9 and a fighter 32. The host keeps a record of defeated defenders. A piloted fighter takes its pilot with it. Surviving crews can return to their posts at full health after you leave the area. Attacking the garrison carries no crime penalty. Other laws still apply.

**[Play Skyline Rush.cmd](Play%20Skyline%20Rush.cmd)** starts in a hover over the garden planet in your current system, with a course ready. It changes your starting planet and uses the normal expedition save. To race where you are instead, point your ship toward open sky below 3 km, outside the hangar, and press **R** from the pilot seat. **R** cancels a live run. On foot it still reloads.

* Aim the white sight at the first gold circle. Hold **W** and steer with the mouse. Use **Space** to take off if parked. The 65-second clock starts when you fly through gate one. You have 90 seconds to line up.
* Fly through eight rings in order. Follow the faint rings to plan your turns. **S** brakes, **Space** climbs, **Ctrl** descends and **Shift** boosts. Forward speed during a run tops out at 105 m/s normally or 185 m/s with boost. Try a clean run before adding boost.
* Each gate is worth 100 points. Hit consecutive gold cores for an extra 50, 100, 150 and so on. Missing a gate breaks the streak. Follow the turn marker back past it, turn around and cross in the original direction. Finish quickly for up to 1,000 more points. **3,600 is a perfect run.**
* First finishes and new personal bests pay 30–100 minerals. Other finishes pay 30. Press **U** aboard with 75 minerals to upgrade the ship's lasers. Press **R** to chart the next run along your heading. Try all five biome layouts and set a separate record on each planet. The host's records and cargo persist. Guest progress lasts for the session.

**[Play Voyager Home.cmd](Play%20Voyager%20Home.cmd)** takes you to Asterion Prime. **[Play Voyager City.cmd](Play%20Voyager%20City.cmd)** visits a settlement on your saved planet when one is available. Your ship waits on the central plaza.

**Fly into Vesper Hollow.** [Play Vesper Hollow.cmd](Play%20Vesper%20Hollow.cmd) starts your current expedition at the west entrance in the Asterion system. It changes your starting location and uses the normal save. To fly there from Asterion Prime instead, climb above 60 km, press **T** and wait for the ship to face the illuminated aperture.

* At the entrance, press **T** for a guided flight to the pad or fly manually between the cyan lights. **T** cancels guidance. Keep the deck reading near **+135 m** in the passage.
* When the ship hovers over the circle, press **E** to land and step out in Lumen Reach. **F** records the asteroid. At the covered market counters, use **E** to spend minerals on meals, medkits or energy cells.
* From the central crossing walk out along either side bridge. Look for the cyan lights of Tideglass Grotto and the violet lights of Amethyst Vault. Each cave has its own **F** discovery. The first scan of each site earns 30 minerals.
* Follow the ship bearing back to the pad. Press **E** to board, hold **Space** to rise to +135 m, then fly forward through the opposite gate with **W** and **Shift**. **J** resumes planetary cruise once clear.

**Live in Lumen Reach.** Follow the brass paths to the numbered entrances. All 44 towers have two passenger lifts. The signs identify the service on the ground floor. Tower **19 / Mica** sells provisions. The covered outdoor stalls still use minerals. Indoor shops take city credits.

* Press **P** to check your apartment, job, household and balance. Press **N** to cycle through home, work, market, Civic Security and off. The home guide points to the entrance, lift and apartment door. In an address like **16-04**, go to level 16 and look for door 04.
* At a lift, press **E** to call it if needed and **E** to board. Scroll to choose a floor, or hold **Shift** while scrolling for ten floors. Press **E** to travel. When the doors open, press **E** again to step out. To return, board upstairs and use the default lobby destination.
* Approach the central counter and press **E** to open the relevant service. Use **Left / Right** to switch phone pages. On the work page, **1** applies at this workplace, **2** starts a shift and **3** ends it. Leave the lift before transacting. Going upstairs takes you out of the workplace.
* Use **E** while looking at furniture in your own home to sit, eat, drink, wash, use a terminal or sleep. Meals and drinks use supplies from your city inventory. The tower and unit appear on your phone after landing. Regular starts use planetary spawns. The Vesper launcher returns to the approach and keeps your saved city records.

**Explore the capital.** Press **M** to see the three curved streets around the market. The east ridge rises above the west gardens. Four avenues lead to the arch bridges and the outer boulevard. The streets appear on your next launch without a reset.

Look for the zigzag braces and staggered ledges on residential towers. The first two digits of an apartment address give the floor and the last two give the door. Each floor has eight homes. A galley, private washroom and four berths fit around a clear central aisle. Some residents have a computer desk, others a breakfast bench. Use **P** to find your building and apartment. Inside your own unit, aim at a fixture from within 2.95 metres and press **E** when the prompt appears.

| Fixture | Effect |
| --- | --- |
| Refrigerator | Eat one food from your city inventory |
| Kitchen counter | Drink one water from your city inventory |
| Bathroom vanity | Wash if utilities are connected |
| Berth | Lie down, then wake with **E** |
| Bench, table or sofa seat | Take a break to reduce comfort and social needs |
| Computer monitor where fitted | Browse the community network to reduce social need with connected utilities |

The camera switches to a clothed third-person view during a meal, drink, seat or bunk action. Press **E** again to finish early, stand up or wake. A seat or bunk session ends automatically after two minutes. Meals and water come from the city inventory when the action is accepted. Interrupting the animation does not give the item back.

Nearby residents can use their apartment fixtures on their own schedules. Books, cookware, plants and art remain decorative. The bathroom sink, phone services and field supplies retain their existing instant actions.

On Windows, if packaging finishes while the previous copy is running, save and exit it. Your next launch through **Play Voyager Home.cmd** installs the queued build before opening the game. The installer skips the Saved directory.

Walk the outer edge of the landing plaza to find four striped market stalls. During the day, residents leave work at different times, stop at counters and walk to another stall or back to work. Look at a nearby resident and press **E** to talk. The outdoor counters are meeting spots. Use the signed indoor shops to trade. The passing hovercars and ships are ambient traffic and cannot be boarded.

Double-click **[Play Voyager.cmd](Play%20Voyager.cmd)**, **[Play Riftbound.cmd](Play%20Riftbound.cmd)**, or the **VOYAGER** desktop shortcut. The launcher uses the standalone Windows build when present, otherwise the compiled game through the installed Unreal executable. The previous forest horde game is still available through **[Play Survival.cmd](Play%20Survival.cmd)**; see the [survival guide](SURVIVAL.md).

Look for veins in the exposed faces of rocks. Azurite runs blue-green, Solarite gold and Void Quartz violet. Aim at any part of the ore-bearing rock and hold **left mouse** with the extraction tool. **F** records a new planet for 30 minerals. Near your ship, **E** boards it.

The settlement marker leads to a city about **320 metres** from the landing site. Follow a signed entrance ramp to walk directly into a cafe, clinic, market, workshop, residence or security office. Approach a resident and look at them to talk. Watch for roaming animals outside the city; the HUD identifies a nearby species.

## On foot

Open **Escape → Graphics** to cycle Low, Medium and High. The selection is saved locally;
all three use full display resolution. Texture budgets are 1, 2 and 4 GB, limited by VRAM.
These settings change rendering quality, not simulation populations or collision.

- **WASD** walk; **mouse** look; **Shift** sprint; **Space** jump. Hold **Space** after jumping to fly with the jetpack: it climbs at up to 9.5 m/s for four seconds of thrust, steers well in the air, and refills in five seconds on the ground. The HUD shows the remaining fuel.
- **F** scan and record this planet. A first discovery earns 30 minerals.
- **Left mouse** mines an ore-bearing rock within 18 metres. **V** switches to the pulse sidearm; left mouse then fires out to 1,200 metres. Both tools can hurt residents, so aim carefully.
- **E** talks to the resident you are looking toward within 4 metres, or boards your own ship within 11.9 metres. **G** enters the cabin by the aft hatch.
- Face a resident and press **E**. **1** greets, **2** asks about daily life and **3** asks for local advice. Press **4** to type a short question in English, **Enter** to ask or **Esc** to cancel. **Backspace** outside the text box ends the conversation. Walking away also ends it.
- During a planetary citizen conversation, **hold T** and speak English into the default Windows microphone. Release to ask, up to eight seconds. Your question appears above the reply. **F7** toggles the resident's voice for this session. Pressing T or 4 interrupts a reply. T retains its plotting function in flight.
- Ask “Where do you work?”, “How do I get a job?”, “Where can I buy food?” or “How do I call my ship?” Residents use their actual address, shift and needs, and point to nearby market, clinic and security entrances. Try “What do you do for fun?” for a stable personal detail, or say “Do you like music?” for optional Ollama small talk. Recognition and topic matching can make mistakes. Try again or press 4 to type.
- The optional Windows voice pack uses [KittenTTS and Parakeet](Art/Voice/PROVENANCE.md) on the CPU. On a new PC with 64-bit Python 3.12, run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Scripts\Install-VoyagerVoice.ps1` once from the checkout with the game closed. Repeat after changes to the worker. The installer downloads verified models into `%LOCALAPPDATA%\Riftbound\Voice-en-v1`. The first exchange can take several seconds to load the models. Use headphones to avoid feedback. Check Windows desktop microphone permissions if input is unavailable.
- Only the topic number goes to the game host. Spoken questions are transcribed locally and the transcript goes to Ollama at `127.0.0.1:11434` if enabled. Voyager keeps no recordings or transcript files. Install the optional `llama3.2:3b` model in Ollama for intent recognition and short free-form social replies. With `-NoVoyagerLocalAI` or an unreachable model the local topic search and spoken game answers still work. With `-NoVoyagerVoice` or a missing pack, use the original text dialogue. The old optional greeting rewrite remains available for text. The separate Vesper Hollow desk and background crowd do not get voice channels.
- **F6** switches between first person and the right shoulder on foot. Aim down sights for first person. The camera pulls forward in tight spaces and eases back when clear. The suit, pack, gun and held items are visible to other explorers. The shoulder preference lasts for this on-foot pawn.
- On foot, **C** switches between the bodycam-style walking view and a steady camera. The bodycam view uses a wider field of view, restrained movement and subtle grain; the mining tool appears while used.
- **U** upgrades your ship's lasers for 75 minerals when aboard or within 13 metres. Five upgrades are available; each also restores hull and shields.
- **P** opens the city phone. **Left/Right** changes pages, **1–8** selects a displayed action, and **P**, **Escape** or **Backspace** closes it. Movement and weapons are held while using the phone; the world continues running.
- **N** cycles the city entrance guide: home, workplace, nearest market, nearest Civic Security, then off. It appears on foot near a city with the phone closed. The marker names the building, measures entrance distance and points toward offscreen entrances.
- **F5** saves the expedition. **Escape** opens the menu.
- **I** opens the backpack; **1–8** selects food, crafting and equipment actions. **I**, **Escape** or **Backspace** closes it; **P** switches to the city phone.
- **Q** cycles owned supplies and returns to the extraction tool at the end. **Left mouse** uses held food, medicine or a charge through the same backpack actions. Hide, bone and energy cells are crafting/ammunition supplies. **V** puts the supply away and equips the sidearm.
- **R** reloads the shared 24-cell magazine in 1.4 seconds. Primary fire costs one cell for the sidearm, pistol and carbine, three for the shotgun and four for the sniper rifle. You can craft more in the backpack.
- With the sidearm armed, **right mouse** fires an explosive blaster bolt for four energy cells, every 0.7 seconds. It detonates on the first thing it hits with a 7 m blast that opens buildings, loads their supports and throws nearby rubble.

## Recall and the underground fleet hangar

Open **Esc** for clickable map, fleet and hangar controls. Press **L** on foot to bring your current ship to nearby clear terrain, including after
respawning. Recall relocates the existing ship. It preserves its condition. If the area
is obstructed, move outside or away from structures and try again.

On Asterion Prime press **K** to transfer to the hangar with your ship. This is a
fast travel shortcut. Finish any pursuit or cruise first. **K** again on foot inside
takes you to the capital plaza. From another system use **Home** in space first.

| Bay | Ship | Role |
| --- | --- | --- |
| 01 | Kestrel | Survey ship with a teal compass and pale ceramic hull |
| 02 | Odyssey | 23.2 m liveaboard with an extended aft cabin and amber sunrise emblem |
| 03 | Swift | Fast-accelerating courier with swept blue wings and a slipstream emblem |
| 04 | Peregrine | Twin-engine interceptor with a narrow cockpit, a falcon emblem and faster steering |

To fly **Peregrine**, follow the chevrons to bay 04 on the far right as you
face the ships' noses from the rear walkway. Enter between the twin engines.
Use **V** to switch views and the left mouse button to fire the paired guns.
Compared with Kestrel, Peregrine turns 24% faster for the same steering input
and has 40% more lateral speed. Swift still has the quickest forward acceleration.

Approach the rear of the ship you want. Press **G** to walk inside or **E** to pilot.
The previous ship stays in its bay. **O** opens and closes the split roof. Hold **Space**
to open it automatically and rise straight out of the hangar. Keep holding until clear.
**K** docks you again. The host's selected model carries over on load. The bays are
shared during co-op and a berth can be occupied.

In Odyssey, walk down the aft aisle and look toward a fixture. Press **E** at the
bunk to rest, at the galley to cook one raw meat with one mineral, or at the
washroom to improve hygiene. Rest and washing affect your city character's needs.
Press **E** again to end the rest or wash view early.

## Walking aboard the survey ship

The 16.8 m survey ship has an aft airlock, a windowed gallery and a pilot station.
At your parked ship, press **G** for the deck or **E** for direct piloting.

- Walk with **WASD**, look around with the mouse, and hold **Shift** to move faster.
  Walk through the lit arch to the seat and press **E** to fly in first person.
- **V** switches between the cockpit and chase camera. The gauges sit low in
  the windshield to keep the flight path clear. Hold **Left Alt** and look
  down to see the full row of six controls. The key under the crosshair lights
  up. Left-click or press **E**.
  Release **Left Alt** to center the view and steer again.
  **MAP** opens navigation. **TARGET** selects the next planet. **CRUISE** engages
  above 60 km and becomes **CANCEL** during travel. **CHASE** returns to the external
  camera. **SYS / FLIGHT** switches pages and **DIM / BRT** changes screen brightness.
  During cruise, **AUTO** replaces **TARGET**. Cancel cruise before selecting
  a new planet from the panel or with **Tab**.
  Moving the mouse up looks up in the cabin and raises the nose while piloting.
  Turning follows the ship's axes in both views, even upside down or climbing
  straight up. Horizon assist fades out as you leave the atmosphere.
- To watch a transfer, climb above 60 km, select another planet with **Tab** and engage
  cruise with **J**. Press **G** to stand up. Walk to either window while autopilot flies.
  Press **G** again to return to the helm. Walking does not steer or shoot.
- Return to the aft hatch and press **E** while parked to step outside.
  Each pilot explores their own ship. The cabin is a local first-person experience.

### Reading the flight instruments

| Bridge | Flight page | Systems page |
| --- | --- | --- |
| Kestrel | Horizon and altitude, destination bearing and range, speed and climb | Hull and shield, approach data, mineral and energy-cell counts and discoveries |
| Odyssey | Speed and climb, destination bearing and range, hull and shield | Integrity, approach data, food and medical supplies |
| Swift | Integrity, speed and target, horizon and altitude | Integrity, navigation and cargo |
| Peregrine | Incoming threats and flares, horizon and missile lock, weapon and roll cooldowns | Integrity, navigation, horizon and altitude |

The bearing dial points toward the target relative to the nose. EL is elevation
in degrees. Paired chevrons mean the target is almost directly overhead
or below. Planet range uses the reference sphere. The horizon, altitude and
climb indicators use the nearest planet. Negative climb means descent.

## Flying Peregrine in combat

Board **Peregrine in bay 04** at Asterion Prime. Launch, clear the roof and climb
above **35 m** in manual flight. Both pilot cameras support these controls.

| Input | Action |
| --- | --- |
| **Z** / **X** | Roll left / right over 1.1 seconds, moving 50 m sideways as you advance. |
| **C** | Fly a full 2.4-second vertical loop, returning to the original course. |
| **Q** | Fire one guided missile at a confirmed target. Reload takes five seconds. |
| **F** | Deploy flares at the helm. The dispenser reloads in eight seconds. |
| **Shift + W** | Boost out of a close encounter. Release Shift to resume combat speed. |

Aim the nose at a hostile ship 40–1,400 m away. Keep it near the reticle for
0.8 seconds. The amber ring fills and turns green when **Q FIRE** appears.
A missile steers toward that specific ship and deals 65 damage on direct impact.
A blocking object stops it. There is no splash damage. The rack tracks live
corsairs and hostile patrol ships actively pursuing this pilot. Friendly ships,
civilians and other pilots are excluded. Rolls and loops interrupt acquisition.
The rack reloads automatically and doesn't consume inventory.

**ENEMY LOCK** means a corsair has you in sight. The amber bar fills over
1.4 seconds. Break line of sight or roll to interrupt it. **MISSILE INBOUND**
shows the missile's range and direction relative to your view. FWD places it
in front of you, AFT behind you. Listen for the faster double beep.

Press **F** to draw the missile toward an outbound flare and prevent another
lock for 1.65 seconds. Or roll with **Z** or **X** to make it fly straight
along its last heading. Act early. You can still collide with a diverted round
or take laser fire. A direct missile hit deals 24 damage. Other ships also get
the warnings and can use boost or cover. If you're walking, **G** returns you
to the helm.

Above 60 km the interceptor limits normal thrust to 180 m/s and lateral or
vertical thrust to 90 m/s when corsairs come within 2.2 km. After the last
corsair dies or passes 3 km, normal flight resumes. Watch the red charge
warning. A corsair commits to the predicted line for 0.8 seconds before firing.
Change course or roll out of that line. The ship stays vulnerable throughout
the maneuver and needs 1.5 seconds to recover before the next one.
Loop size depends on entry speed, so brake before attempting one near terrain.

## Flying

- **Space** lifts off and rises away from the nearest planet. **Left Ctrl** descends toward it. These directions follow local gravity as you move around a spherical world.
- **W** increases forward speed. **S** brakes to a stop. **A/D** strafe. **Mouse** steers.
- **Shift** boosts forward flight and ascent/descent. **Left mouse** fires twin lasers. **Right mouse** fires the ship's heavy explosive blaster at the reticle, every 1.1 seconds, with a 15 m blast; it only fires in flight.
- Keep climbing to fly through the **60 km** atmosphere into space. The planet stays beneath you throughout the flight; crossing the atmosphere never teleports the ship.
- On a planet, descend below 10 metres, release thrust and brake to 5 m/s or slower,
  then press **E** over an open clearing. The ship tilts to match smooth slopes up to
  about 25 degrees. Sharp ridges, excavations and obstructed exits can still prevent landing.
  If terrain collision is still streaming, wait briefly and try again. You stay aboard
  when no safe exit exists; a blocked left side can use another clear side.

The ship HUD identifies the nearest planet and measures clearance above terrain or the water surface, whichever is higher. Find dry land to park. It shows metres near the ground, kilometres higher up, actual speed in m/s or km/s, atmospheric density, and a reentry indicator while descending quickly. Selecting a different navigation target does not change these local flight readings.

## Visiting more worlds

Every system contains five planets. Above **60 km** altitude, **Tab** selects a planet and **J** starts continuous autopilot cruise to it. The ship travels through the system and finishes above that planet's north pole at **90 km** altitude. Press **J** again, steer with the mouse, or use the movement controls to cancel cruise and take over.

Hold **Left Ctrl** to descend, with **Shift** for faster descent. Atmospheric entry happens as you fly downward; **E** from the pilot seat requests landing near the ground. You can also fly around a planet and choose another landing location manually.

**H**, available above **60 km**, jumps to the next procedurally generated star system through a short transition. There is no fuel cost. System and planet seeds generate their appearance consistently. Five biome families produce gardens, crystal deserts, frozen frontiers, ember wastes, and violet fungal landscapes.

Planets are original compact worlds with **600–900 km radii** and **1,200–1,800 km diameters**, comparable in size to smaller moons. Their terrain and gravity follow spherical surfaces. They are not replicas of Earth, and flight speeds and atmospheric behavior are tuned for a playable adventure.

The system index supports over two billion system seeds, with five destinations per system, and wraps back to the first system at its limit. Detailed terrain is generated near players while the spherical planets remain visible at a distance. Ascent, descent, and travel between planets share one continuous scene; only travel to another star system uses a transition.

### Flying the wormhole

1. Climb above **60 km**. Open **M** to see both ends of the route. Press
   **B** to cruise to the outbound mouth. The ship stops facing the sphere.
2. Press **B** again to enter or fly through it with **W + Shift**. Pressing
   a route key during cruise cancels the course. **Tab** and **J** still
   select a planet and plot a planetary cruise.
3. You emerge in orbit above the first planet of the linked system. Turn
   around to see the way back. Fly through it, or press **Y**, wait for
   the ship to stop, then press **Y** again. You return to the original
   observation point. **B** continues the chain from any system.
4. **H** jumps to the next numbered star. **Home** returns to Asterion from space.

The mouth bends the current sky around a view of the other system. Its planets
use their generated locations, sizes and biomes. The preview uses simplified
surfaces. Detailed terrain appears as the ship emerges. Distant galaxies are
part of the sky. The two marked spheres are navigable.

Crossing takes the whole co-op expedition along. Pilots near the mouth keep
their camera. Distant crew see a shared view and board their ships on arrival.
The game saves the new system, ship condition and cargo automatically.

Above 18 km orbital cloud fronts begin to replace local volumetric clouds.
The change finishes at 82 km. Both layers follow the spherical planet.
Use **Play Voyager.cmd** to resume. **Play Voyager Home.cmd** starts at home.

## Finding the wilderness

Press **M** near a planet to open the surface map. The amber arrow points toward
the local high country. A turquoise arrow marks **Tidal Bay** on ocean worlds.
Distances follow the planet's curvature. Follow the bearing when a landmark is
off the map and check the distance as you fly.

| Asterion destination | What to look for |
| --- | --- |
| Asterion Prime | Fly past the outer districts to Ice Range or the cold coast at Tidal Bay. |
| Eos c | Approach Caldera above the rim to see cracked lava, ash and airborne cinders. |
| Talos d | Follow the violet foothills to Spore Ridge, or find schools of fish off the beach. |
| Ilyra e | Look for grazers and reed lynxes in the meadow, then fly low over the bay to see swimmers. |
| Amethyst f | Red Mesa has terraced sandstone cliffs and a high table above the dunes. |

The same climate families occur in other systems in a different order.
The new relief can change the depth of old wilderness tunnels. Excavations keep
their absolute locations, so an old cut can be buried or exposed. City addresses,
expedition slots and inventory use the existing save format.

## Cities, wildlife, and landscapes

The volume weather material is `MI_CosmosWeather`, a project instance of Unreal's installed `m_SimpleVolumetricCloud_Inst`. Native atmosphere and cloud components render it. The wormhole and distant orbital cloud materials are original project work; the engine parent is credited separately in [Art/Cosmos/PROVENANCE.md](Art/Cosmos/PROVENANCE.md).

Outside the home system each planet has three deterministic settlement sites, one near the north landing area and two remote sites. In the home system all fifteen districts are on Asterion Prime. Each city is roughly 400 metres across, with **60 fully enterable buildings**, terrain foundations, roads, roof equipment, antennae, and a central landing plaza. The city palette follows the planet's biome. Street ramps, open doorways, rooms and the surrounding planet share the same coordinates and collision. There are no interior loading screens. Buildings have 3–18 occupied floors with 4.8-metre floor spacing. Switchback stairs connect every floor to an accessible roof. Window openings have glass and frames; entrance doors stand open. Smooth ramp collision under visible steps lets characters walk naturally. No elevator is required for access.

Six furnished layouts provide cafe seating and counters, clinic beds, market shelves, workshop benches, residential lounges and security dispatch desks. Original procedural materials add plaster, wood, metal, fabric and ceramic finishes. Nearby rooms receive warm lighting from a pool of at most eight active lights, with four more lights illuminating nearby streets. The multitool is lowered while you explore a city; using it brings it back up.

The 15 planetary districts hold **54,000 persistent resident records**. Asterion also has 3,600 in Lumen Reach, including four visitor slots. The planetary crowd has a shared **72-person visual cap** across co-op players. Each Vesper client shows at most 20 nearby people. Their schedules and transactions run in the same simulation, with travel between distant addresses and floor changes handled abstractly. The following street routing and conversations apply to the planetary crowd. Residents retain names, homes, employment, money, inventory, needs and health while offscreen. Their utility goals come from the city simulation; visible actors take real street and doorway routes and report arrivals before location-dependent actions can complete. Occupations and guard clothing match actual workplaces. Mining tools and nearby ship weapons can make civilians seek shelter and guards investigate. Conversations use the resident's actual address, shift, balance, needs and destination; optional local Ollama rewrites remain validated. The default clock advances one game minute per real second. This is a routine/economy clock, not a planetary day/night lighting simulation. City archives preserve dead residents across streaming and save/load; active patrol pursuit remains session state.

Every surface climate supports a pair of huntable species. The mix varies
with elevation and planet seed. Explore away from paved sites and avoid the
volcanic vent itself. Look for the following combinations in the home system.

| Planet | Native land animals | Look for among the ground cover |
| --- | --- | --- |
| Asterion Prime | Tundra tuskbeast and snowveil stag | Snow tuft |
| Eos c | Ashwing strider and basalt shieldback | Ember pod |
| Talos d | Lanternback browser and orchid stilt | Violet parasol |
| Ilyra e | Crestback grazer and reed lynx | Sunrose |
| Amethyst f | Dune sailrunner and mesa ram | Spire aloe |

Browse, stride, ear and tail shapes vary between species. The legs follow
travel distance. When hit fatally, the animal buckles, tips to one side and
settles on the ground. Approach and use **E** to harvest it. Larger animals
can take more hits and yield more supplies. The server aims for 16 live
animals near a lone explorer and caps the shared population at 24 bodies,
including carcasses. Individuals stream out at a distance.

Nearby flocks bank and glide over the landscape. Schools of fish and rays swim
under the waves and occasionally breach. These are ambient wildlife. The existing
hunting and harvest actions apply to the ground animals. Vent ash, ejecta and
moving lava are visual effects with no damage or loot attached.

The spherical terrain uses folded ridges, valleys, eroded escarpments and coastal
shelves. Slope, climate and elevation vary snow, rock, sand and vegetation.
See the [nature credits](Art/Nature/PROVENANCE.md) and
[ocean credits](Art/Cosmos/PROVENANCE.md).

In woodland climates, open meadows give way to denser sheltered stands.
Look for broad oaks, slender firs, weathered conifers, hazel stools and patches
of flowering grass. The [woodland](Art/Nature/Woodland/PROVENANCE.md) and
[understory](Art/Nature/Understory/PROVENANCE.md) art use authored mesh
tiers. During flight, a sample of those same trees continues across the
landscape beyond the local forest. The crowns fade with viewing distance
and reach up to 2.1 km under default settings. Steep slopes, timberlines,
coastlines and city clearings still limit where trees grow.

Run `Scripts/Test-VoyagerWilderness.ps1` against a packaged build to check twenty
generated planets and capture eleven scenes. Add `-ForestOnly` for just the
clearing, overhead canopy and 1.15 km flyover. Compare `CanopyApproach.png`
and `Canopy.png` during the climb from 45 to 320 m, then inspect `HighForest.png`
for crowns beyond 650 m. The log records game-thread vegetation tick costs
and the number of distant trees inside the camera frustum before occlusion.
Add `-Timing` to skip screenshots or `-Seed 42` to change the system.
`-Headless` checks streaming without graphics. `-SoftwareRender` captures
800 by 450 images with D3D12 WARP. Both omit frame times from the CSV.
Find the log and results in `Saved/VoyagerWildAudit`.

### Forest flight and landing

For a repeatable flight over the trees, run
`Scripts/Test-VoyagerForestFlight.ps1 -GamePacing` after packaging. The pilot
crosses about 650 m at treetop altitude, brakes over a clearing, lands and
steps out. This uses an automation save. It checks the expedition file before
and after, and records frame times in `Saved/VoyagerForestFlight`. The test
expects a Radeon RX 7900 XT, 1920×1080 High, full resolution and VSync off.
Use `-ExpectedAdapter` for another GPU, `-Width` and `-Height` for other window
sizes and `-Seed 42` for another forest. Omit `-GamePacing` to measure uncapped
throughput. `-RequireSerialCompute` verifies both the startup and render graph
settings on the affected Windows driver.

Normal play uses the project's 90 FPS ceiling when no positive user limit is
set. You can pass `-VoyagerUncapped` to the executable for uncapped play.
On an RX 7900 XT with driver 32.0.32031.5009, launch through **Play Voyager.cmd**
to apply the DX12 workaround before the first frame. It keeps the same
resolution, shadows and vegetation. For a diagnostic comparison use
`Scripts/Play.ps1 -DefaultQueues`. See [the measurements](docs/benchmarks/forest-flight-20261222/README.md).

## Living in a planetary city

Open **P** for the city phone's **Overview**, **Market**, **Work & Home**, **Justice** and **News** pages. Use **Left/Right** to select a page and the numbered actions shown on it. Your city credit account is separate from expedition minerals. The phone works aboard your ship and away from town; supplies can be consumed remotely, while most services require entering the appropriate building on foot.

Inside a cafe or market, the Market page buys one of eight goods: food, water, fuel, raw materials, building materials, consumer goods, electronics or medicine. Stock changes prices, which include sales tax. The Overview page uses food, water, medicine and household goods from your bag. Its nine wellbeing bars show nourishment, hydration, hygiene, rest, health, energy, social, safety and comfort; higher bars are better. Neglect can damage health, so carry supplies when exploring.

The Work & Home page shows your actual employer and residential building. Enter a workplace and choose **1** to apply; enter your employer and choose **2** to begin work. Wages accrue for time actually spent working there, with income tax transferred to the city. **3** ends work. **4** rents a residence, **5** pays utility bills at home, **6** sells ten expedition minerals at a shop, and **7** recycles carried waste. **8** cycles the same entrance guide as **N**. An unemployed resident has no work destination until taking a job. The Overview page offers rest and washing at home. Unpaid utilities can disconnect service. Rent and bills follow the accelerated city day; the phone shows current obligations.

Justice shows citations and recorded offenses. Pay an outstanding fine inside a Civic Security building; credits transfer to the public treasury and the record remains. Hiding from a patrol does not pay a citation. News reports real population, employment, stock, money and sanitation totals. It uses rules and current city data, so no AI service is required.

Relocation preserves resident identity, possessions and needs while assigning a real local home and job. It does not create cross-planet property ownership. The eight-good economy now sits alongside a bounded police pursuit system and destructible procedural buildings. Full civilian traffic, public transit, mortgages, trials, voxel terrain destruction and economic disasters remain future work.

## Field supplies and demolition

Hunt wildlife with the sidearm, approach an unharvested carcass, and press **E** for meat, hide and bone. The server validates range, sight and stack capacity and grants each carcass only once. Collected supplies save with the host's expedition; individual animal deaths remain session state. Citizen eyes and walking clips have been regenerated, including foot placement and a guard aiming pose.

The **I** backpack has seven supply stacks, four weapon slots and eight actions. **1** eats raw meat, restoring 20 nourishment while costing 8 health. **2** cooks one raw meat with one mineral beside your landed ship (within 12 m), or inside a cafe or residence. **3** eats cooked meat for 50 nourishment, 8 hydration and 8 health. **4** crafts a medkit from two hide, two bone and five minerals; **5** uses one to restore up to 35 health. **6** crafts a demolition charge from two bone and twelve minerals. **7** attaches a charge to the building surface you aim at within 30 m. **8** crafts thirty energy cells from eight minerals. Recipes validate ingredients and output capacity before charging the inventory.

Charges detonate after three seconds with a 22 m damage radius. A shot opens a hole where it lands, knocking out chunks of wall, glass or floor, and further hits on the same spot widen it to about 5 m. A broken window clears only the pane that was hit. Each floor rests on four corner support regions; losing two brings that floor and everything above it down. A region is lost when about half of its walls have been shot away, or when a blast overloads it: a charge attached to a wall brings that storey down, one set off across the street only scars it. Services stop in fully collapsed buildings, even when their aggregate integrity remains positive.

There is no damage ceiling. Walls, glass, slabs, stairs, railings, doors, furniture, rooftop plant and foundations all break, and a building keeps reacting to fire until its foundation is shot apart. A record full of openings merges its two closest ones rather than refusing the next hit.

A maximum of 96 temporary fragments use Unreal's native Chaos rigid-body simulation and radial gravity. Knocked-out chunks keep the size and finish of the wall, glass or slab they came from, and fallen storeys come down as wall panels and slab sections that pile onto what still stands. Explosions throw nearby rubble. Rubble is fully simulated within 30 m of a player, settles sooner out to 120 m, and small pieces are not kept or spawned beyond that. Glass and concrete have different density, friction, bounce, damping and mass-dependent impulse response. At capacity, debris actors are reused. Openings, integrity and support damage are saved; rubble motion never decides the structure. This is a coarse perimeter-and-storey model with cuboid fragments, not Geometry Collection fracture, voxel excavation, fire propagation or an engineering load solver. Schema 6 stores openings; loading an older save keeps exactly the floors its integrity had already removed.

## Combat and progression

Ground response includes one Vesper hover cruiser, up to four armed officers and one to three Sentinel attack drones per suspect, alongside civic guards and patrol ships. Drones arrive at two or more stars near the surface, follow observed positions and fire after a warning. Opaque cover blocks sight; glass stops shots. Drones can be shot down. The cruiser has a shaped automotive body, windows, emergency lights and four lift pods. Jail and surrender are removed: incapacitation uses ordinary medical recovery, and old saved sentences are discarded. Citations remain payable at Civic Security.

**V** equips a pulse sidearm. Residents have authoritative health, react to assault, and can die; their non-graphic collapse, stopped routine and closed conversations replicate to co-op players. Skin, fitted clothing, hair, eyes and skeletal animation use documented CC0 MakeHuman assets and original clips.

Observed attacks and property damage trigger emergency reports and **one to five wanted stars**. Repeated assault, homicide and attacks on law enforcement escalate the response. Cases are independent for co-op players. Sensors follow the last observed position when a suspect is hidden, and stand down after 35–75 seconds without contact. Opaque walls and roofs break sight; window glass stops shots but allows vision. Patrol shots have a short targeting warning so movement can evade them. Units can be damaged and destroyed; doing so escalates the case. Escape in your ship, hide inside a building, or leave the star system. Emergency recovery preserves cargo and returns you to the landing area without a jail sentence.

The player flies a larger survey ship with an enclosed flight deck. Corsairs and patrols use the original Kestrel airframe with separate liveries, a framed canopy, recessed engines, retracting landing gear, streamed PBR materials and three mesh detail levels. Patrols have flashing beacons and a search light.

Up to three corsairs approach in staggered lanes in orbit. Wingmen flank you, damaged fighters pull away and the firing interval shortens as your pirate kill count rises toward ten. Move or boost to evade their telegraphed shots. Your scout has shields and hull integrity; shields start recharging after six seconds without damage. Defeating a corsair awards 25 minerals. Each laser upgrade adds five damage. Emergency recovery repairs your ship if it is destroyed and preserves cargo.

Solo and host progression save automatically on rewards, upgrades, travel and successful city transactions. The save contains the current system and planet, the host's minerals and field item stacks, upgrades, pirate kills, discoveries, building damage and city archives. City archives preserve resident accounts, inventory, needs, employment, citations and deaths as deterministic deltas. **F5**, **Escape → Save Expedition**, and **Save and Quit** also request a save. A resumed expedition starts on foot at the last selected planet's landing site; exact walking and flight positions are not saved. Old jail sentences are ignored and cleared when saving. Legacy saves receive 120 starting energy cells.

The save is `Voyager-Expedition.sav` under the running game's `Saved/SaveGames` folder. For the supplied standalone layout, that folder is `Packaged/Riftbound/Windows/Riftbound/Saved/SaveGames`. The editor-run game and packaged game use separate Saved folders. Development tests use a separate `Voyager-Automation` slot. A client's save command saves the host's expedition; it does not create persistent client progression.

Routine autosaves combine bursts of rewards and city transactions into one request. City state is copied at a settled transaction boundary, encoded in the background and written in order; newer activity requests a subsequent save. Explicit saves and normal shutdown wait for pending work, so a successful save message means the write completed. This reduces routine save work on the game thread; cloning and Unreal save-object serialization still happen there and remain measured costs.

## Co-op

Choose **Escape → Host Co-op Expedition**, or use **[Host Co-op.cmd](Host%20Co-op.cmd)**. Up to three friends with the same build can use **[Join Co-op.cmd](Join%20Co-op.cmd)** or enter the host's LAN IP in the menu and select **Connect to Expedition**. Use `127.0.0.1` for a second instance on this computer. The default port is UDP 7777. To copy the standalone game to another Windows computer, copy the entire `Packaged/Riftbound/Windows` folder.

The host runs one shared star system. Players have separate ships and cargo and can fly, cross atmospheres, and land independently. **H** changes the system for the whole expedition, so coordinate that jump with the host and other explorers. Persistent saves preserve the host's progression; joining players' inventories, upgrades, and discoveries are session-only. This is direct IP/LAN co-op, without EOS/Steam matchmaking or NAT traversal. Internet play needs a reachable host and suitable network routing/firewall settings.

## Build and test

Version **0.9.2** validation is tracked in [VOYAGER_PRODUCTION.md](docs/phases/VOYAGER_PRODUCTION.md).
The [world audit](docs/VOYAGER_WORLD_AUDIT.md) distinguishes existing systems from remaining
production work. Earlier results below are historical.

- `Scripts/Test-VoyagerPolice.ps1`: warnings, attributed officer/drone damage, cover, dispatch, drone death and replication, innocent peer independence, legacy sentence removal and medical recovery. Supports `-Network`, `-Render` and `-Packaged`.
- `Scripts/Test-VoyagerHunt.ps1`: animal damage/death, harvest validation and inventory. Supports `-Network`, `-Render` and `-Packaged`.
- `Scripts/Test-VoyagerSurvival.ps1`: recipes, food/medical effects, inventory transactions and charge placement. Supports `-Render` and `-Packaged`.
- `Scripts/Test-VoyagerCosmos.ps1`: verifies atmosphere, orbit, map navigation, approach cancellation, two jumps and both arrival saves. Use `-Packaged -Render -FromOrbit -Seed 700001` for a full Asterion flight or add `-WormholeOnly` to skip weather checks. Add `-RoundTrip` to turn at the arrival berth and boost back manually or `-GuideReturn` to test both Y presses. For arrival timings, add `-NoCapture` to a rendered run or to a separate `-Packaged -Network -WormholeOnly -Seed 42` run. See the [paired flight results](docs/benchmarks/paired-wormholes-20261219/README.md) for timings and the [earlier benchmark](docs/benchmarks/wormhole-20261219/README.md) for historical comparisons.

These new audits use distinct `Voyager-Automation-Police`, `-Hunt`, `-Survival`, `-Cosmos` and `-Destruction` slots. Normal expedition saves are checked for preservation.

- `Scripts/Build.ps1`: compile the Unreal editor module, import the original terrain texture, and create materials, cloud assets, and audio.
- `Scripts/bootstrap_voyager_cosmos.py`: generate the original cosmos materials and the project instance of installed native weather. `Build.ps1` includes this pass and records `Saved/VoyagerCosmosMaterialsReport.json`.
- `Scripts/bootstrap_voyager_materials.py`: import terrain albedo and generate terrain, planet, atmosphere, architecture, and animal materials in Unreal's Python environment.
- `Scripts/bootstrap_voyager_clouds.py`: generate the volumetric and distant cloud materials.
- `Scripts/bootstrap_voyager_city_materials.py`: generate the interior and citizen materials.
- `Scripts/bootstrap_voyager_characters.py`: import the clothed skeletal characters, six animation clips per variant (including Aim) and three LODs.
- `Scripts/bootstrap_voyager_ships.py`: import the original Kestrel meshes, LODs and PBR materials.
- `Scripts/bootstrap_voyager_building_materials.py`: build clear architectural glazing.
- `Scripts/Test-VoyagerArsenal.ps1` checks armed cooldown and flanking, cover behind a test barrier, return fire, four matching drops, weapon swaps, ammunition and expedition save readback. Use `-NoCaptures` to measure frame times without screenshots.
- `Scripts/Test-VoyagerTraumaNetwork.ps1 -Shotgun` tests a guest collecting a shotgun and sending a duplicate pickup request.
- `Scripts/Test-VoyagerSalvage.ps1` checks that a wounded patrol can get its rifle back, that you can beat it to the weapon and that an unarmed corpse cannot pay out another rifle. It checks carbine damage, ammo, switching and a save readback. Add `-NoCaptures` for timing.
- `Scripts/Test-VoyagerTraumaNetwork.ps1 -Salvage` sends two guest pickup requests for one rifle and checks both inventories.
- `Scripts/Test-VoyagerInjury.ps1` fires at two Eos patrols and saves five images. It checks the fall, crawl, raised and lowered shot paths, return to standing, dropped rifle, a solid obstruction between shooter and target, blood loss and first aid. Add `-NoCaptures` for frame timings or `-Gore 0` to exercise the same gameplay without blood effects.
- `Scripts/Test-VoyagerTraumaNetwork.ps1 -Injury` checks a remote player's leg shot and later arm hit against the same guard. Host and guest must agree on damage, recovery, disarm, ammunition and rewards. Use `-Bleed` separately for the fatal case.
- `Scripts/Test-VoyagerCrime.ps1`: actual sidearm hits, deaths, patrol arrival/fire, hiding, search expiry and recovery. Add `-Network` for replicated cases/deaths and an innocent peer, `-Render` for game captures, `-Packaged` for the standalone build.
- `Scripts/Test-VoyagerBuildings.ps1`: walk ordinary stairs through every floor and roof in four buildings and check collision across two complete cities.
- `Scripts/Test-VoyagerCityLife.ps1`: city phone input, real purchases/consumption, a full paid shift, mining-cargo trades, observed citations and city saves. Add `-Network` for distinct co-op accounts, `-Render` for the five phone pages, or `-Packaged` for the standalone build. A shift takes 60 real seconds at the shipped clock rate; the script uses its own `Voyager-Automation-CityLife` save slot.
- `Scripts/Package.ps1`: build/cook the standalone Windows game.
- `Scripts/Test-Voyager.ps1`: automated solo exploration test.
- `Scripts/Test-VoyagerHollow.ps1 -Packaged -Render` checks a continuous orbital approach, collision, landing, walking, trading, the ground along both cave routes, three discoveries, reboarding, the east exit and saved inventory. The audit repositions the explorer at market and cave inspection points. It also checks all 44 entrances, unique tenancies, shop staff, purchases, job changes, a lift ride, home use and archive recovery. It writes ten screenshots and frame timing to `Saved/HollowValidation` using a separate save slot.
- `Scripts/Test-VoyagerHollowNetwork.ps1 -Packaged` checks a remote pilot approaching from the west entrance. Both peers must observe docking, disembarkation, a single scan reward, lift boarding, travel, exit at an apartment level and reboarding. The client must receive the lobby workers.
- `Scripts/Test-VoyagerDogfight.ps1 -Packaged -Render` checks airborne lock, occlusion, impact, reload, both roll paths, loop closure, evasion and combat throttle, then samples three attacking corsairs. It compares a direct hit with flares, a roll and a flight reset, and checks blocked locks and flare cooldowns. Add `-Audio` to run with the sound mixer enabled. Frame measurements skip screenshot readback.
- `Scripts/Test-VoyagerDogfightNetwork.ps1 -Packaged` runs a listen host and one remote pilot on loopback. Both check the roll, single outgoing hit, incoming warning, flare diversion and cooldown.
- `Scripts/Test-VoyagerHangar.ps1 -Packaged -Render -HelmOnly` boards all four ships,
  checks forward visibility and key framing, tests all six switches and verifies
  both pages, brightness and cabin texture bindings.
  Add `-Render` to the deck test below to verify the speed readout changes after takeoff.
  Use `-BaselineLog <earlier Deck.log>` with the same seed and 1080p/60 cap to
  compare elapsed time and frame count over the same ascent.
- `Scripts/Test-VoyagerHangar.ps1 -Packaged -Render` checks all four berths, the roof, Peregrine boarding, cockpit flight, paired guns, docking, saved selection, Odyssey amenities and landing. It writes screenshots and a report under `Saved/HangarValidation` and checks that the regular expedition save is unchanged.
- `Scripts/Test-VoyagerDeck.ps1 -Packaged -Render -Seed 700001` checks the cabin, console, flight, walking during cruise and mouse directions after changing views while banked, inverted and vertical.
- `Scripts/Test-Voyager.ps1 -Network`: separate listen host and client, including client-driven boarding, flight, travel, mining, and discovery.
- `Scripts/Test-VoyagerSurface.ps1`: walk and verify collision at three distant locations on a spherical planet.
- `Scripts/Test-VoyagerLife.ps1`: audit settlements, animals, and all five biomes. Add `-Packaged` to run this audit against the standalone build.
- `Scripts/Test-VoyagerCity.ps1 -Render`: physically walk into and out of six room types and a remote planetary settlement, climb stairs, and check population, movement, conversations, validation and danger reactions. Add `-Packaged` for the standalone build. Both normal expedition saves are checked for preservation.
- `Scripts/Test-VoyagerCityNetwork.ps1`: two real processes test city populations on different planets, replicated citizen identities/movement, dialogue and alarm RPCs. Add `-Packaged` to test the standalone build.
- `Scripts/Test-VoyagerPresence.ps1` checks the explorer, shoulder obstruction, citizen attention, typed questions and save readback at the Asterion market. Use `-NoCaptures` for timings or `-Editor` to test the editor binary.
- `Scripts/Test-VoyagerRealism.ps1`: renders natural ground cover, atmosphere fixtures and a remote planet, checks streaming, radial collision and materials, and preserves normal saves. Add `-AI` for a real local Ollama conversation, or `-Packaged` for the standalone build. The altitude fixtures supplement the continuous flight test above.
- Add `-Render` to an audit/test script to create rendered screenshots.
- Test reports/logs are retained in `Saved`; tests stop only their own processes.

Open `Riftbound.uproject` in Unreal Engine to edit the project. The saved Forest map is intentionally empty: the selected game mode builds its scenery at runtime. Build scripts currently target `C:\Program Files\Epic Games\UE_5.8` and require Visual Studio C++ Build Tools and a Windows SDK. Test commands describe the available checks; consult the generated reports for the result of a particular build.

Version **0.8.0** adds the planetary resident/economy core and city phone. Final audits passed **47/47 standalone checks** in **136.812 seconds** and **55/55 editor multiplayer checks** in **137.428 seconds**, including packed-save corruption rejection, NPC death persistence and controller-teardown cargo preservation. Both normal expedition saves were preserved. The pure CI gate passed **205/205 invariants**, determinism and replay; network flight passed **24/24 checks** in **133.63 seconds**. The standalone audit averaged **59.86 FPS**, with an **89.665 ms** worst frame including captures, streaming and saves; this is a measured audit result, not a sustained frame-rate guarantee. See [VOYAGER_CITY_LIFE.md](docs/phases/VOYAGER_CITY_LIFE.md) for coverage and save timings. No additional Unreal plugin is needed for this integration.

Version **0.7.0** added textured skeletal residents, killable NPCs, pulse-sidearm and per-player wanted cases, searching patrol ships, original Kestrel airframes and fully connected tower interiors. Validation included 21 solo exploration/flight checks, 24 co-op flight checks, rendered crime/replication checks, and 120-building collision audits with four complete roof round trips. Rendered audits also verified material assignments and glazing; death motion was checked for ground contact. Those results describe that release, not the new city economy. Reports are generated locally under `Saved` and are not distributed as source assets.

Version **0.5.0** passed **26 city checks** in both the editor and packaged game, including real character movement through seven entrances, six furnished room types, stairs and a remote spherical settlement. Both builds also passed **15 city network checks** using two real processes on planets about 6,326 km apart: identities, motion, dialogue topics, ending conversations, and alarm replication. The existing **24 co-op exploration/flight checks** passed again. Both normal Expedition files retained their original SHA256 hashes during the city audits. See [packaged city results](Saved/VoyagerCityPackagedReport.json), [packaged city network results](Saved/VoyagerCityNetworkPackagedReport.json), [flight regression results](Saved/VoyagerNetworkReport.json), and [release evidence](Saved/VoyagerCityRelease.json).

Version 0.4.0 previously passed 21 solo checks, 24 host/client checks, three distant surface walking checks, five-biome city/wildlife and ship-clearance audits, and rendered surface/15 km/65 km atmosphere checks. Those older reports are retained in `Saved`. Hidden-window frame cadence, including the new audit logs, is not a benchmark of sustained visible gameplay frame rate.

## Implementation

`VoyagerWorld` renders spherical planets and generates detailed terrain near players. `VoyagerData` defines deterministic system geometry, radial terrain height, gravity direction, atmosphere density, names, and biomes. Local flight readings are derived from position instead of a shared surface/space mode.

`VoyagerSettlement` generates deterministic cities and interiors with instanced components, local origins for large-world precision, and separate distance limits for visual detail and collision. `VoyagerCitizenManager` allocates bounded city populations; citizens follow a street/door graph with server-authoritative routines and double-precision replicated poses. `VoyagerWildlifeManager` streams the shared animal population. These systems do not use atmosphere or planet-selection changes to reset the scene.

`VoyagerCityLife` adapts those real buildings to the engine-independent `PlanetaryCity` core in `LivingCitySim`. One worker advances 15 cities at a fixed 20 Hz, with ordered commands for presence, transactions, damage and legal observations. Pure city state drives resident utility goals and the authoritative phone views. The separate `LivingCityGame` mode does not run in the background. Simulation records are distinct from the nearby visual population.

`VoyagerShip` uses client prediction with authoritative input replay and reconciliation; weapons, resources, travel, rewards and upgrades are resolved by the server. `VoyagerGameMode` coordinates the shared expedition and save file. `VoyagerCharacter` and `VoyagerHUD` provide walking, extraction, scanning, menus, navigation and flight telemetry.

This remains a prototype with natural ground assets, clothed skeletal residents and procedural buildings and animals. Shops, persistent accounts and medicine consumption are implemented; staffed clinical treatment, base building and crafting are not. Resource deposits can refresh when their scene is regenerated; mined terrain is not permanently deformed. See the integration checklist for the precise implemented slice of the larger Living City brief.

## Asterion home world and navigation

Use **Play Voyager Home.cmd** to visit Asterion Prime with your current cargo and archives.
New expeditions begin there. Fifteen districts share one capital region surrounded by snowy wilderness.
**M** opens a local street map on a planet and a perspective 3D system map in
space. Use **arrows** to rotate the system view, **+/-** or the wheel to zoom, **1–5** or **[ / ]** to
select a world and **Enter** to request cruise. **Home** requests a return to Asterion from
space. Surface flight itself remains continuous. See
[home-world scope and validation](docs/phases/VOYAGER_HOME_WORLD.md).

## Asterion city consolidation — 2026-09-21

The home system's fifteen cities now live on Asterion Prime. The capital, Meridian Port and
Helix Commons keep their locations; twelve relocated boroughs retain their citizen identities,
accounts, shops, roles, jobs and saved damage. Other star systems retain their colonies.

Open **P**, use Left/Right to **Directory**, select a city with **1/2**, and press **3** to pin
its destination. **4** clears the pin. The marker works on foot and aboard the ship. The existing
**M** surface/space map remains available. The capital has a curved boulevard, connecting roads,
eight parks and scheduled hovercar/air traffic. Civilian traffic is ambient and cannot be driven;
security vehicles retain their existing combat behavior.

Run **Benchmark Voyager City.cmd** after packaging for the isolated five-scene 1080p stress test.
Measurements and screenshots are written under `Saved/VoyagerProduction`. The test never writes
the normal expedition save. See D-058–D-060 and `docs/phases/VOYAGER_HOME_WORLD.md` for scope and
validation. The game remains a procedural prototype; this pass does not claim photorealistic
architecture, city-wide passenger logistics, or four-player performance qualification.

## Apartments, venues and capital metro — 2026-09-22

Asterion service-city residences have eight apartments per floor and eighteen floors. Four
persistent tenants can share each apartment, with independent accounts. Your phone's Overview
shows your apartment and resident line; Work & Home lists the actual household. Residents use
corridors and stairs to reach their own apartment. Existing identities and home buildings survive
migration from core save version 2 to version 3.

Cafes/social bars retain actual food/water stock and transactions. Overview **6** buys a venue
entertainment service at the displayed consumer-service price; it consumes stock and lowers
social need. **5** washes at home, a shop or civic building. These remain building-level service
interactions. Uncontrolled citizens can visit venues outside their work shift.

The capital has a **520 m underground metro** connecting South Gate and North Gate. In **P →
Directory**, **5** pins the south entrance and **6** pins the north entrance. Cyan markers and the
line appear on the surface map. Follow the stairs, wait on the platform and press **E** during a
stop. Press **E** at the next stop to leave. There are four player places; each end has a ten-second
stop. Trains run on a fixed schedule. Other cities do not yet have metro connections. You cannot
walk between moving carriages or drive the train.

The new concrete texture is original generated artwork; interiors and vehicles remain procedural
prototype art. Tests: `Scripts/Test-VoyagerMetro.ps1 -Render`, `Scripts/Test-VoyagerMetroNetwork.ps1`
and the existing city, city-life, home and production checks. See D-061/D-062 and the home-world
phase notes for current validation and limitations.


### Excavation, quick slots and high-rise access

- **1–8 / mouse wheel:** select extraction tool, sidearm, cooked food, raw meat, medicine,
  demolition charge, ammunition or hide. **LMB** uses the selection; **I** opens recipes.
- **F** briefly marks nearby buried ore. Dig with the extraction tool until
  the veined rock is exposed. Aim at it and press **E** within 4.5 metres
  to collect it. Buried deposits reward three times their base value.
  Asterion reserves its underground for transit. Search other planets for deep ore.
- In Asterion high-rises with twin lifts, go through the main entrance and turn left or right.
  Both brass doors face into the lobby. Press **E** to call an absent car and **E** to board
  when it arrives. The first passenger selects a floor with the **wheel** (**Shift** for ten
  floors at a time). Press **E** to travel and **E** on arrival to leave. Each car holds four.
  Severe damage to one shaft can take that lift out of service. Try the second lift or the
  stairs. Lift damage follows the building's saved structural openings.
- The fifteen city districts are now grouped around the capital. The phone directory follows their
  new positions; residents, household numbers, accounts and existing progress are retained.

### Compact Asterion (D-070)

All fifteen districts fit inside a 5 km radius. The map shows the connected roads and
service buildings. Fly away from the capital for open terrain, trees and wildlife. The
planet-wide skyline and the giant towers have been removed.

Buildings have three to eighteen floors. Apartment furnishings stream in on foot as you
approach a residence and move between floors. Stairs and both passenger lifts remain
available. Up to 72 citizens are active at once across players, with full-rate animation
for the closest 24. The city keeps its 54,000 resident records.

Normal play requires no reset. Use **Play Voyager Home.cmd** to visit the capital.
Only use `Scripts/Play.ps1 -ResetAsterion` to deliberately restore the local city archives
and damage state to defaults. It backs up the expedition first.

### Destruction and long expeditions (D-071)

The game saves wall damage automatically. City history now packs on a worker.
F5, travel and closing the game still wait for the write to finish. Existing
saves load normally. Keep a pre-update backup for downgrades because older
builds cannot read the new city block. See the
[wall shot measurements](docs/benchmarks/destruction-20261218/README.md).

## Checking the flight transition

On the plaza, board with **E**. Hold **Space + Shift** to climb through the
60 km atmosphere. At 90 km, use **Ctrl + Shift** to descend over the same
pad, or select another planet with **Tab**, engage cruise with **J** and
descend on arrival. A direct return keeps one district ready. When you
leave its footprint, collision streams out in groups.

For reproducible frame measurements see [the flight report](docs/benchmarks/orbit-20261219/README.md).
The tests use an isolated benchmark save. Normal expedition progress stays separate.
