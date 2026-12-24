# DECISIONS — LIVING CITY

Append-only log. What was chosen, what was rejected, and why.
Each entry is `DECIDED` (settled, change requires a new entry) or `OPEN` (waiting on the
project owner — do not start work that depends on it).

Current integration boundary: **D-030** supersedes the alongside-only restrictions in
D-000 and D-029. Historical entries below retain their original wording.

---

## D-000 — Engine and host project — DECIDED — 2026-09-09

**Chosen:** Unreal Engine **5.8.2**, building LIVING CITY as new modules inside the existing
`Riftbound.uproject` in this repository.

**Rejected — Godot 4.4 + C#.** The first brief specified it; the owner overrode to Unreal.
No further consideration.

**Rejected — Unreal 5.5.** The second brief specified 5.5. It is **not installed** on this
machine, and the only engine present is 5.8.2. Installing 5.5 alongside would cost ~100 GB, and
the existing project is already associated with 5.8. The owner then confirmed "latest version".
5.5 is not revisited.

**Rejected — a separate `.uproject` for LIVING CITY.** The owner explicitly said to build on top
of the existing project. Two `.uproject` files sharing one `Source/` and `Content/` tree is a
known source of UBT confusion. One project, separate modules, is cleaner and keeps the working
Riftbound launchers, build scripts, and packaging intact.

**Rejected — renaming `Riftbound.uproject` to `LivingCity.uproject`.** The project name is baked
into target names, binary names, `Scripts/Play.ps1`, `Scripts/Build.ps1`, `Scripts/Package.ps1`,
the `.cmd` launchers, and a 332 MB shipped `Riftbound.exe`. A rename breaks all of it for a
cosmetic gain. Revisit only if LIVING CITY is ever split into its own repository, at which point
the module layout makes the split cheap.

**Consequence:** strict non-interference. No module dependency in either direction between
`Riftbound` and `LivingCity*`. See `CLAUDE.md` §9.

---

## D-001 — What role Mass actually plays — **OPEN**

**The conflict.** The brief says two things that cannot both be true:

- Rule 1: the sim core is engine-agnostic C++ with zero Unreal types, and Rule 3: it is
  deterministic, bit for bit, same seed same result.
- Stack: "MassEntity / MassAI / MassCrowd — ECS-based agent representation and LOD. This is the
  single biggest reason we chose Unreal. Do not hand-roll an agent system."

Mass processors are Unreal types, run on the engine tick, and are **multithreaded with
non-deterministic execution order**. If Mass is the agent representation, then agents are not in
the pure sim, the sim is not deterministic, and none of I1, I3, I5, I6, I7 or I11 can be tested
headlessly. Determinism and Mass-as-agent-system are mutually exclusive.

Verified status also matters here: MassGameplay, MassAI and MassCrowd are all
`IsExperimentalVersion: true`, v0.4, off by default. MassEntity itself is now a stable engine
module.

### Options

| | Approach | Cost | Consequence |
|---|---|---|---|
| **A** | Mass is the agent system, as the brief literally reads | Lowest up-front code | Determinism dies. Headless testing dies. The replay harness, the money-conservation test, and save/load equality all become untestable. Locked to three Experimental v0.4 plugins that churn every engine upgrade. |
| **B** | **Sim owns agents; Mass is the crowd *rendering* layer** | ~2–3 weeks writing our own SoA agent store — which R1/R3 require anyway | All 50k citizens live in `LivingCitySim` as deterministic SoA rows. MassEntity holds only the transient *visual* representation of the 5k–15k currently visible: transform, velocity, anim state, LOD. Fed from the sim each frame, never writes back. "Do not hand-roll an agent system" is honoured where it actually pays — instanced crowd rendering and visual LOD, which is the genuinely hard part Mass solves. |
| **C** | No Mass at all; HISM/ISM plus our own batching | ~1–2 weeks more than B | Zero Experimental dependency. Loses Mass's LOD and visualisation machinery. Viable as the escape hatch if Mass churns badly on an engine upgrade. |

**Recommendation: B**, with C kept as a named fallback behind an `ICrowdRenderer` interface we
own. B is the only option that keeps the determinism the rest of the plan is built on, and the
"hand-rolled" part is a flat array of structs, not an ECS framework.

**Blocks:** Phase 2. Does not block Phase 0 or Phase 1.

---

## D-002 — Traffic, given that MassTraffic does not exist — **OPEN**

**The finding.** MassTraffic is **not in Unreal Engine 5.8.2**. A full scan of
`UE_5.8/Engine/Plugins` returns no `MassTraffic.uplugin` and no MassTraffic module anywhere in
the engine. It has never been an engine plugin — it ships inside Epic's **City Sample** project
(the Matrix Awakens demo). The brief treats it as a given; it is not one.

ZoneGraph *does* ship, but as an Experimental v0.5 plugin oriented toward **editor-authored**
lane graphs. LIVING CITY generates its road network procedurally from a seed, so the authoring
half of ZoneGraph is of little use to us.

### Options

| | Approach | Cost | Consequence |
|---|---|---|---|
| **A** | Port MassTraffic out of City Sample | Weeks. It is tightly coupled to City Sample's assets and conventions, targets an older engine version, and drags in the Experimental Mass stack | Large, opaque, third-party surface area that we did not write and cannot easily debug, sitting on the critical path of Phases 4 and 6 |
| **B** | **Own the lane graph and car-following in `LivingCitySim`; render through Mass/ISM** | ~2 weeks for a 1D lane-queue model with car-following and lane-changing | Deterministic, headless-testable, and congestion feeds the economy through the same event bus as everything else. We generate the graph anyway. Traffic is 1D per lane — this is genuinely not hard. |
| **C** | ZoneGraph as the lane data format, custom processors on top | ~1.5 weeks | Buys an Experimental v0.5 dependency for a data structure we could define in a header |

**Recommendation: B.** Optionally emit a ZoneGraph representation on the presentation side later
if MassCrowd pathing turns out to want one — but the authoritative graph stays in the sim.

**Blocks:** Phase 4. Does not block Phases 0–3.

---

## D-003 — Nanite, Lumen, and runtime voxel meshes — DECIDED — 2026-09-09

**The trade-off the brief already anticipated:** runtime-generated voxel meshes cannot use
Nanite. Nanite requires an offline-built cluster hierarchy; there is no runtime Nanite build path
for geometry generated during play.

**The part the brief did not anticipate, and it is worse:** Lumen's *software* ray tracing
resolves geometry through **Mesh Distance Fields**, which are also built offline. Runtime-
generated voxel meshes have no distance field. The consequence is not "slightly lower quality" —
it is that **voxel terrain is invisible to software Lumen entirely**: no bounce light off the
ground, no ambient occlusion from terrain, and objects sitting in a dug pit lit as if the pit
were not there.

**Decision:**

1. Nanite and Lumen carry the **static** content — buildings, vehicles, props, interiors. These
   are conventional static meshes and behave normally.
2. Voxel terrain gets conventional LOD chains and aggressive chunk culling. **Budget terrain
   triangles explicitly. Nanite will not bail us out.**
3. For terrain in Lumen, the choice is made in Phase 1 once there is something to measure:
   - **Lumen hardware ray tracing** — correct, sees dynamic geometry, costs materially more GPU
     and requires an RT-capable card. The dev 7900 XT has RT, so this will look fine here and
     may not on the mid-range target (see R-07).
   - **Global Distance Field only** — coarse, cheap, better than nothing.
   - **Accept terrain not contributing to GI** — cheapest, and with a flat-shaded art direction
     and strong directional lighting it may genuinely be acceptable. Test before assuming not.
4. Art direction helps here rather than hurting: flat-shaded low-poly with a tight palette does
   not depend on subtle bounce lighting.

---

## D-004 — Voxel mesh component — **OPEN**

**The finding.** `RealtimeMeshComponent` is **not installed** and is not part of the engine. It
is a third-party GitHub dependency that must be fetched. Its licensing has changed over time and
the brief's "free, open source" description **must be re-verified against the current upstream
license before we take the dependency** — this cannot be checked offline from here.
`ProceduralMeshComponent` v1.0 ships with the engine, is production (not Beta), and is **already
enabled in `Riftbound.uproject`**.

### Options

| | Approach | Cost | Consequence |
|---|---|---|---|
| **A** | RealtimeMeshComponent | Fetch, vendor, verify license, maintain a third-party dep | Purpose-built for exactly this, best update path for streaming chunks |
| **B** | **ProceduralMeshComponent** | Zero — already present and enabled | Heavier per-section update cost and more churn on remesh. Fine for Phase 1 correctness, may not hold the 4 ms streaming budget at scale |
| **C** | Custom `UPrimitiveComponent` with a static-mesh-style render proxy | ~1 week | Full control, no dependency, most work |

**Recommendation: start on B, keep the door open.** The greedy mesher produces plain vertex and
index buffers; the component is only the sink. Put an `IChunkMeshSink` interface between them in
Phase 1 M-early and the swap to A or C later costs a day. Decide with a profile, not a guess.

**Blocks:** nothing yet. Phase 1 starts on B regardless.

---

## D-005 — How `LivingCitySim` builds both with and without Unreal — DECIDED — 2026-09-09

R1 requires the sim to build as a standalone console executable with no Unreal, *and* it must
also be linked into the Unreal game module.

**Chosen: compile the same sources twice.**

- **CMake** (`Sim/CMakeLists.txt`) builds `livingcity_headless.exe` and `livingcity_tests.exe`
  using the MSVC toolchain at `C:\BuildTools`. This is the fast loop and what CI runs.
- **UBT** builds `Source/LivingCitySim/LivingCitySim.Build.cs`, which compiles the *same* files
  from `Sim/src` with `bUseUnity = false` and `PCHUsage = NoPCHs`.

**Rejected — build a static library with CMake and link it into Unreal as a third-party module.**
Architecturally cleaner, but it means matching UE's CRT, exception, RTTI and iterator-debug
settings exactly. Mismatches there produce link errors and heap corruption that cost days to
diagnose. Not worth it.

**Note on R1's letter vs its spirit.** `LivingCitySim.Build.cs` will list `Core` as a dependency,
because UBT requires every module to have one. **No sim source file includes any Unreal header.**
That is the invariant that matters (I2), and it is what `Check-SimPurity.ps1` enforces — it greps
the `.cpp`/`.h` files, not the `.Build.cs`.

---

## D-006 — Reconciling two conflicting briefs — DECIDED — 2026-09-09

Three briefs arrived: a Godot 4.4 version, an Unreal 5.5 version, and then the Godot text again
prefixed "use latest version or unreal".

**Resolution:** the **Unreal** brief is authoritative for stack, rules, and targets, because it
is the one written for this engine and it is strictly more complete — it adds the pure-C++ sim
module rule, the no-binary-game-data rule, the thin-Blueprints rule, Git LFS, the Chaos-is-
visuals-only rule, the ≥1000× headless throughput target, and the Mass-rendered crowd target.
Engine version is the **latest installed, 5.8.2**, not the 5.5 that brief named.

Items unique to the Godot brief that carry over unchanged because they are engine-agnostic: the
nine-need list, the goods list, the mineral list, the generation pipeline order, the violation
categories, the art direction, and the phase plan (identical in both).

---

## D-007 — Tier 2 keeps persistent identity — DECIDED — 2026-09-09

The brief describes Tier 2 citizens as aggregated into cohorts that behave "as distributions",
with individuals "re-materialised with full identity on approach".

**This breaks invariant I6.** If a Tier 2 citizen exists only as a statistic, then promoting them
has to *invent* their bank balance and criminal record. Promotion is then lossless only by
accident, and a player who follows a citizen across a district boundary and back can catch the
seam.

**Chosen:** every citizen keeps a persistent identity and ledger row for the entire run.
50,000 × ~200 bytes ≈ **10 MB**. This is nothing. What the tiers change is **tick frequency and
behavioural fidelity**, not existence. Tier 2 ticks the *cohort* and writes results back to
members as a shared delta plus a per-agent residual, so an individual's balance is always exact
and promotion is genuinely lossless rather than plausibly lossless.

**Rejected — true statistical-only Tier 2 with re-materialisation.** Saves ~10 MB of RAM and
costs the single most verifiable promise in the design.

---

## D-008 — Tick hierarchy, because the throughput targets contradict each other — DECIDED — 2026-09-09

The brief asks for "≥ 1000× real time" headless *and* "a simulated year in minutes". These are
not the same requirement. A year at 20 Hz is 365 × 86,400 × 20 = **630,720,000 ticks**. At 1000×
real time that run takes **8.8 hours**.

**Chosen:** the sim has a tick hierarchy, not one rate. Markets, taxes and demography do not need
20 Hz and never did.

| Rate | What runs |
|---|---|
| 20 Hz | embodied agents, physics-adjacent state, observation and law events |
| 1 Hz | Tier 1 needs |
| 1 tick / sim-minute | market clearing, wages, rents, utilities, demography |
| daily / monthly | taxes, budgets, mortgages, elections |

A simulated year is then ~525,600 coarse ticks ≈ **30 seconds**, which is what "a year in
minutes" actually wanted. The ≥1000× fine-tick target stands separately as the Tier-2 throughput
figure (≥ 20,000 ticks/s).

---

## D-009 — Git and LFS — DECIDED — 2026-09-09

This directory was **not** a git repository. It is now initialised, with LFS configured from the
first commit as the brief requires. Repository content excluding build artefacts is 17 MB with
14 `.uasset` and 1 `.umap`, so there is no large-binary history problem to unwind.

`.gitattributes` routes art and binaries to LFS and explicitly marks code, CSV, JSON and docs as
text so they stay diffable — which R6 depends on.

---

## D-010 — Build the sim core with `cl.exe` directly, not CMake — DECIDED — 2026-09-09

D-005 assumed CMake. **Neither CMake nor Ninja is installed on this machine.** MSVC 19.44 and
`vcvars64.bat` are, at `C:\BuildTools`.

**Chosen:** `Scripts/Build-Sim.ps1` invokes `cl.exe` directly through `vcvars64.bat`. It globs
`Sim/**/*.cpp`, compiles in sorted order for a deterministic link, and emits both binaries.
Zero external dependencies, and a clean build of the whole core takes 17 s.

**Rejected - install CMake.** It would buy nothing here. The sim core is a flat set of `.cpp`
files with no external dependencies, no generated code, and one platform. CMake's value is
managing complexity this project does not have. Revisit only if a second platform appears.

**Also dropped: `Source/LivingCityHeadless.Target.cs`.** It declared `LaunchModuleName =
LivingCitySim`, but that module has no `main()`, so a UE Program target could never link.
A working one would need an extra entry-point module, and it would duplicate what
`Build-Sim.ps1` already does faster and without the engine. What actually needed proving -
that `LivingCitySim` compiles under UE's toolchain - is proven when `LivingCityGame` builds.
Shipping a target that cannot link would leave the repo non-building, which CLAUDE.md forbids.

---

## D-011 — Every `.ps1` in this repository must be pure ASCII — DECIDED — 2026-09-09

**Found by breaking.** `Check-SimPurity.ps1` failed to parse with errors pointing at lines that
were syntactically perfect.

**Cause.** Windows PowerShell 5.1 decodes a `.ps1` without a BOM as Windows-1252, not UTF-8.
A UTF-8 em-dash is `E2 80 94`; read as Windows-1252 that is three characters ending in `"`
(U+201D, right double quotation mark). PowerShell 5.1 accepts curly quotes as **string
delimiters**, so the em-dash silently closed a string early and every construct after it
mis-parsed.

Em-dashes inside `#` comments are harmless - the comment ends at the newline either way - which
is why `Build-Sim.ps1` worked and made the failure look intermittent and confusing.

**Chosen:** all `.ps1` files, and the inline PowerShell inside `.github/workflows/ci.yml`, are
kept pure ASCII. Markdown and C++ are unaffected and keep their typography.

**Rejected - save `.ps1` as UTF-8 with BOM.** It works, but a BOM is easy to lose to any editor
or tool that rewrites the file, and the failure it reintroduces is this same baffling one.
ASCII cannot regress.

**Incident note:** the first automated fix pass opened files in `'w'` mode and then hit an
encode error on a character missing from its replacement table. `'w'` truncates on open, so
`Check-SimPurity.ps1` was left at 0 bytes and had to be rewritten. Encode first, write second.

---

## D-012 — `CommandQueue` counts rejections, not drops — DECIDED — 2026-09-09

The queue originally exposed `DroppedCount()` and logged a warning every time `Push` returned
false. A threaded test that retries on a full queue - losing nothing - still reported 81 "drops"
and emitted 81 warnings.

**The queue cannot know the caller's policy.** `Push` returning false means *not accepted*. A
producer that retries has lost nothing; one that discards has genuinely lost player intent.

**Chosen:** rename to `RejectedPushCount()`, and remove the per-rejection log. The caller that
chooses to discard is the one that logs it - `ULivingCitySubsystem::PushCommand` does exactly
that, because it does not retry. Logging inside `Push` would also spam once per spin of any
retrying producer.

`Push` still never overwrites an unread command. Overwriting would silently change the input log
and therefore the world (I1), which is far worse than refusing one keypress.

---

## D-013 — Event payloads must have no padding bytes — DECIDED — 2026-09-09

Queued events are hashed byte-for-byte into the world hash. Padding bytes inserted by the
compiler are **indeterminate**, so a struct with padding would make the world hash vary between
builds, or even between runs - silently breaking I1 in a way that looks like a heisenbug.

**Chosen:** `EventBus::Publish` static_asserts `std::has_unique_object_representations_v<T>`.
Event authors either order fields largest-first or add an explicit, always-zeroed pad member.
This caught the very first event type written against it (`TickBoundaryEvent`, 8 + 4 bytes,
padded to 16) at compile time rather than as a determinism failure weeks later.

The same reasoning drives the replay format: `InputLog::Serialise` writes every field explicitly
in little-endian order and never `memcpy`s a struct.

---

## D-014 — Smart App Control blocks our own build output — **OPEN, owner decision required**

**The finding.** Windows Smart App Control is **enforced** on this machine
(`HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy\VerifiedAndReputablePolicyState = 1`).
It blocked `livingcity_headless.exe` mid-session, after the same binary had run fine minutes
earlier:

```
Program 'livingcity_headless.exe' failed to run:
An Application Control policy has blocked this file
```

Code Integrity log (`Microsoft-Windows-CodeIntegrity/Operational`, events 3033 and 3077)
confirms it: the file "did not meet the Enterprise signing level requirements". The binary is
`NotSigned`, as every freshly compiled executable is.

**Why this matters more than one failed command.** Smart App Control is reputation-based and
per-binary. `livingcity_tests.exe` - equally unsigned, built in the same run - still executes,
while the headless host does not. So the failure is *intermittent and unpredictable*, and it
lands on exactly the thing this project does constantly: produce new unsigned executables. It
already broke the pre-commit gate at step 4.

**Options.**

| | Approach | Cost |
|---|---|---|
| **A** | **Turn Smart App Control off** (Windows Security -> App & browser control -> Smart App Control -> Off) | **Irreversible.** Microsoft provides no supported way to re-enable it; that requires reinstalling Windows. In exchange, self-compiled binaries run normally. |
| **B** | Code-sign every build | Does not reliably help. SAC wants a *reputable* signature; a self-signed certificate is not one, and an EV certificate is a paid annual product - which the brief rules out. |
| **C** | Leave it on and work around it | There is no exclusion list. Every rebuild is a coin flip. Not workable for daily development. |

**Recommendation: A**, with the irreversibility stated plainly because it is the whole cost.
Smart App Control and compiling your own C++ are fundamentally incompatible, and this project
will produce thousands of unsigned binaries.

**Not actioned.** Disabling SAC is a one-way security change to the owner's machine. That is
their decision, not the agent's, and nothing here touched it.

**Until it is decided:** `Scripts/Run-CI.ps1` may fail at step 4 or 5 with an Application
Control error. That is an environment failure, not a determinism failure - the giveaway is
`ApplicationFailedException` rather than a hash mismatch. Steps 1-3 (purity, build, 110 tests)
are unaffected and still meaningful.

### D-014 update - 2026-09-09, later the same session

The block is best described as **unpredictable** rather than intermittent or persistent.
`livingcity_headless.exe` was blocked through five consecutive retries AND a clean rebuild,
then ran normally after a later rebuild. Three further findings:

- A clean rebuild does not **reliably** clear it. The build is deterministic, so it usually
  reproduces the same bytes and therefore the same verdict - but a later rebuild did produce
  a binary that ran. Do not count on either outcome.
- Copying the binary to a different name and directory is **also** blocked, which proves the
  verdict follows the file contents rather than the path.
- `livingcity_tests.exe`, built in the same run from the same sources and equally unsigned,
  still runs. So this is a per-binary reputation judgement, not a blanket rule we can predict
  or design around.

Practical effect: any run may lose the determinism demo, the replay check and the benchmark,
and `Scripts/Run-CI.ps1` may be unable to complete steps 4-6. When that happens nothing was
verified either way - which is exactly why it must not be reported as a determinism failure.
`Scripts/Run-LivingCitySim.ps1` and `Run-CI.ps1` now both detect this and report it as an
environment block, distinct from a code failure, so it can never be mistaken for a
determinism bug.

This moves D-014 from an annoyance to a **blocker on running and gating the project**. The
recommendation stands and so does its cost: turning Smart App Control off is irreversible
without reinstalling Windows.

### D-014 update - 2026-09-14

The block now reaches Unreal. An unchanged `UnrealEditor-LivingCitySim.dll` that had loaded
the day before was refused (Code Integrity events 3033/3077, `GetLastError=4551`), and
single relinks cleared it twice. Later the same afternoon it was refused on more than
twelve consecutive relinks and again after a wait. Cooking loads the editor modules, so the
block stopped editor audits **and packaging** alike. No security setting was changed and no
binary was altered to evade the check. Until the owner decides, engine qualification of a
change may be impossible for hours; that is an environment block, not a test result.

---

## D-015 — The sim module must export its symbols, and implement a module — DECIDED — 2026-09-09

**Symptom.** `LivingCityGame` failed to link with 11 unresolved externals, every one of them
a sim function defined in a `.cpp`: `SnapshotRing::AcquireLatestPair`,
`Telemetry::LastTickTotalNs`, the whole of `SimThreadHost`. Anything header-only linked fine.

**Cause.** In an Unreal EDITOR build every module is a separate DLL, and a DLL exports
nothing unless it is told to. `dumpbin /EXPORTS` on `UnrealEditor-LivingCitySim.dll` returned
exactly one name: `ThisIsAnUnrealEngineModule`. The sim compiled perfectly and exported
nothing. Header-only code linked because it is compiled into the consumer, which is precisely
why the failures fell along that line.

This was a real hole in D-005. Compiling the same sources two ways was right; assuming both
ways *link* the same way was not.

**Chosen:** a portable `LC_API` macro in `Core.h`, driven by two defines from
`LivingCitySim.Build.cs` - `LC_SHARED_BUILD` public (consumers get `dllimport`) and
`LC_EXPORTS` private (the module gets `dllexport`). Neither is defined by
`Scripts/Build-Sim.ps1`, so `LC_API` vanishes in the standalone build and nothing changes
there. Applied to the seven classes with out-of-line members and the ten free functions.
Exports went from 1 to 136.

**Rejected - compile the sim directly into `LivingCityGame` and drop the module.** Simpler,
and it would have removed the DLL boundary entirely. But `LivingCityEditor` will want the sim
directly in Phase 1 for headless city-generation commandlets, and routing it through the game
module then would be worse than one macro now.

**R1 is untouched.** `LC_API` is plain MSVC/GCC visibility syntax. No source under `Sim/`
mentions Unreal, and `Check-SimPurity.ps1` - which scans `Sim/`, not `Source/` - stays clean.

### Two consequences worth writing down

**C4702, unreachable code.** UBT compiles the sim through one aggregate translation unit, so
MSVC can see `FailAssert`'s body, notices it ends in `abort()`, and correctly concludes it
never returns - making every statement after an `LC_FATAL` dead code, which Unreal treats as
an error. The standalone build compiles those files separately and cannot see it. The fix was
to declare the truth: `FailAssert` is now `[[noreturn]]` and the dead trailing `return`
statements are gone. The compiler was right and the code was lying to it.

**Every UE module needs `IMPLEMENT_MODULE`.** Without it the DLL loads and Unreal reports
*"The game module 'LivingCitySim' could not be successfully initialized after it was loaded"*.
`Source/LivingCitySim/Private/LivingCitySimModule.cpp` supplies it, using
`FDefaultModuleImpl` rather than `FDefaultGameModuleImpl` because the module carries no
gameplay and owns no UObjects.

---

## D-016 — Phase 0 needs no level asset of its own — DECIDED — 2026-09-09

The plan was to generate `/Game/LivingCity/Maps/L_LivingCity` with a Python commandlet. The
commandlet started the editor and exited without running the script, and rather than debug
editor scripting the requirement itself was questioned.

**Chosen:** launch the stock `/Engine/Maps/Entry` and have `ALivingCityGameMode::BuildScene`
spawn the ground, sun and sky in code. Verified working.

This is better than the original plan on every axis that matters here. A `.umap` is a binary
asset - undiffable, unreviewable, uneditable outside the editor - and rule R6 pushes hard
against adding one. Generating the scene in code also deletes a failure mode: no editor
commandlet has to succeed before the game will run, so the launcher cannot get stuck on a
step that has nothing to do with the simulation.

`Scripts/bootstrap_livingcity_map.py` is kept for Phase 1, when an authored city level is
actually wanted, but nothing depends on it now.

---

## D-017 — The sim restarts on level transition — **OPEN, not urgent**

Observed in the log during verification:

```
LIVING CITY simulation started on its own thread (seed 1337, 20 Hz).
LIVING CITY simulation stopped after 6 ticks.
LIVING CITY simulation started on its own thread (seed 1337, 20 Hz).
```

`ULivingCitySubsystem` is a `UWorldSubsystem`, so its lifetime is the world's. Browsing to a
map tears the simulation down and starts a fresh one. Correct for Phase 0 - the sim carries
nothing worth keeping yet - and it proves start/stop is clean, which is worth having verified.

It is wrong from Phase 1 onward: a city must survive a level transition. The fix is to move
ownership to a `UGameInstanceSubsystem` and leave only the view-sync in the world subsystem.
Cheap now, expensive once saves exist. Do it early in Phase 1.

---

## D-018 — Crowd scatter is a rendering concern, not a simulation one — DECIDED — 2026-09-09

The first populated build showed **one** citizen on a street holding 1,500 of them. The
simulation was right: fourteen people who live in the same building all stand at the same
doorway, so fourteen capsules occupied one coordinate and read as a single person.

**Chosen:** the view scatters citizens around their exact simulated position - a stable
per-index offset of 0.6 to 3.0 m. The sim position stays exact, so the invariant tests that
pin arrival to a precise coordinate keep their meaning, and `citizens_arrive_exactly_and_never_overshoot`
still means what it says.

**Rejected - jitter the position in the simulation.** It would have made a rendering problem
into a simulation one, weakened a real invariant, and put a cosmetic value into the world hash.

The offset is derived from the citizen index rather than randomised per frame: a citizen
shuffling around their doorway every tick would be worse than the stack.

**Also fixed here:** citizens were being placed at their building's CENTRE on the first tick -
inside the geometry, invisible and standing in a wall. Arrivals already used the kerb outside
the building; only the initial placement did not. Now both agree, so "at home" means one thing
everywhere.

### Staggered departures - tried, reverted, and why

Everyone on a shift still leaves on the same tick. Spreading departures across the hour is the
obvious next improvement and it was implemented, then reverted: the citizen tests model an
"hour" as 2,000 ticks (about 100 simulated seconds) rather than the real 72,000, so a departure
scheduled for minute 35 never fires inside the test window and every arrival invariant fails.

The honest fix is to give those tests a real clock first, not to loosen invariants around a
cosmetic improvement. Left out deliberately, with the reason recorded in `Citizens.cpp`.

---

## D-019 — `verify` replayed from tick zero — DECIDED — 2026-09-09

Adding `SimConfig::startHour` broke replay, and CI caught it.

`CmdVerify` stepped `for (t = 0; t < lastTick; ++t)`, which assumes the world begins at tick 0.
Once it opened at 07:00 - tick 504,000 - a run recorded over 20,000 ticks replayed 524,000
ticks instead, ran twenty-six times past anything that was ever recorded, and reported a
divergence entirely of the harness's own making.

**Fixed:** `while (sim.CurrentTick() < lastTick) sim.Step()` - replay *to* the recorded tick,
never *from* zero.

**Worth noting how it presented.** The first symptom was a PowerShell `NativeCommandError`,
which looked like the `2>&1` native-stderr trap the CI script already had elsewhere. That trap
was real and was fixed, but it was not this. Running the binary directly showed a genuine
`DETERMINISM FAILURE` underneath. A plausible explanation for a failure is not a diagnosis.

**Known gap:** the replay log persists only the world seed, not the whole `SimConfig`. A log
recorded under different defaults will not replay correctly against changed ones. Both `run`
and `verify` use the defaults today so they agree, but the format should carry the config -
worth doing before saves exist.

---

## D-020 — Never run a blanket literal substitution across a source file — DECIDED — 2026-09-09

Filling in a known-answer test's placeholder constants, a `str.replace` of
`LC_CHECK_EQ(city.Count(), 0u)` -> `109u` was applied to the whole file. It hit the intended
placeholder **and** the assertion inside `city_clear_empties_every_index_it_owns`, rewriting it
to claim that `Clear()` leaves 109 buildings behind - a test that could only pass against a
broken `Clear()`. The subagent that owned the file caught it and restored it.

A substitution keyed on a literal as ordinary as `0u` hits correct code as readily as
placeholders, and the damage is invisible: the suite still goes green, but one test now asserts
the opposite of what it was written to prove.

**Rule:** edit by anchor with surrounding context, or by explicit line, and never `replace_all`
on a short literal. Where a global change is genuinely wanted, print every site first.

---

## D-021 — Take Riftbound's atmosphere, not its planet — DECIDED — 2026-09-11

The owner asked to "modify Riftbound to be a real living game - the game already had an
atmosphere". Two readings, materially different work:

| | Reading | Cost |
|---|---|---|
| A | Put the living-city simulation INTO Riftbound's world | Riftbound's world is a **sphere**: radial gravity, `FaceRotation` overridden, settlements placed by unit direction on a planet. A street grid with 1,500 people walking L-shaped integer paths cannot live on a sphere without rewriting every coordinate in the sim, the pathing, the snapshot and the tests. Weeks, and it would put simulation logic back inside `AActor`s. |
| B | **Give LIVING CITY Riftbound's atmosphere** | Port the sky/cloud/fog/exposure recipe from `VoyagerWorld.cpp` (lines 495-555) into a flat-world actor, and reuse `M_VoyagerArchitecture` and `M_VoyagerTerrain` on our buildings and ground. Read-only reuse of existing assets. Days, not weeks. |

**Chosen: B.** What Riftbound has that is worth taking is the look. Its world model is the
wrong shape for a city. `Source/Riftbound/**` stays untouched, as CLAUDE.md §9 requires.

Two things could not be ported literally. `M_VoyagerCloudVolume` takes a `PlanetCenter`
parameter and assumes a sphere - the engine's default volumetric cloud material is used
instead. And `SkyAtmosphere` runs in `PlanetTop` mode, not Riftbound's
`PlanetCenterAtComponentTransform`.

A spherical LIVING CITY is not ruled out forever. It is a coordinate-system decision for the
voxel world in Phase 1, and it should be made then, on purpose, with the cost in view.

---

## D-022 — The first economy is one closed loop with one good — DECIDED — 2026-09-11

The brief's economy is large: eight goods, firms that hire and expand, labour and housing
markets, utilities, waste. Building all of it before any of it is verified is exactly the
"scaffold ten systems" failure CLAUDE.md warns against.

**Chosen:** the smallest economy that has every property the real one must have.

```
government --contracts--> firms --wages--> citizens --food--> shops
     ^                                                          |
     +--------------- wholesale food + sales tax ---------------+
```

- **One closed monetary loop.** The government is the central bank. It mints once at
  generation; every other movement is a `Ledger::Transfer`. Invariant I3 is asserted on every
  tick in the test, not sampled.
- **One good.** Food. Created from nothing by the wholesaler - goods are not money - sold to
  shops, eaten by citizens.
- **Two needs.** Hunger and fatigue, integer pressures 0-1000, moved on the 1 Hz schedule.
  Hunger drives shopping; fatigue is restored at home.
- **Prices emerge.** A shop's price is a function of its own stock. Cut the wholesale supply
  and prices must rise; there is a test that turns the supply off and checks.
- **The economy decides, citizens execute.** `Economy::Tick` calls `Citizens::SetPendingErrand`;
  Citizens walks there on its next departure. That keeps the layer graph acyclic: economy
  depends on agents, never the reverse.

Everything in the full brief - more goods, firms that hire, rent, utilities - is a widening
of this loop, not a replacement for it. Widen only after each ring is tested.

---

## D-023 — Terrain modification starts as a heightfield, not voxels — DECIDED — 2026-09-11

The brief specifies 32x32x32 voxel chunks with greedy meshing, caves, mineral seams and a
"clay" density field. That is Phase 1 in full and it is weeks of work. The owner asked for
terrain modification now.

**Chosen:** a chunked integer heightfield the player can dig into and pile up, on the SAME
command/replay path as every other input. A dig is a `CommandType::ModifyTerrain` in the log,
so a replayed world has the same holes in it. Chunk versions let the view rebuild only what
moved; a copy behind a lock is the one read the render thread may perform.

Every rule this establishes carries over to voxels unchanged: integer heights, chunked dirty
tracking, the sim owning the authoritative data, saves as seed-plus-deltas (R5 -
`ModifiedCellCount` is the delta list). What does not carry over is caves and overhangs, which
a heightfield cannot represent. That is the Phase 1 job, and it will replace this class
rather than extend it.

**Rejected - ProceduralMeshComponent as the source of truth.** Tempting, because the mesh is
right there. But then the terrain would live in an `AActor`, the replay log could not
reproduce it, and rule R2 would be broken on the first click.

---

## D-024 — `economy` may depend on `world` — DECIDED — 2026-09-11

The layer DAG in `docs/ARCHITECTURE.md` §3 had `economy -> agents, core`. The economy needs the
city's building list to know where shops are and which buildings are firms. Added the edge
`economy -> world`; `Check-SimPurity.ps1` updated to match. No cycle: `world` depends only on
`core`.

---

## D-025 — Both builds write the UBT aggregate — DECIDED — 2026-09-11

**Found by breaking.** Two new sim sources (`Economy.cpp`, `Terrain.cpp`) built and passed
191 tests in the standalone build, then vanished from the Unreal link with ten unresolved
`Economy::*` symbols.

**Cause.** UBT compiles the sim through one generated aggregate,
`Source/LivingCitySim/Private/LivingCitySimUnity.cpp`, written by `LivingCitySim.Build.cs`.
UBT only re-evaluates module rules when a `.Build.cs` or `.Target.cs` changes. A new `.cpp`
under `Sim/src` changes neither, so the aggregate went stale and the old object was linked.

**Chosen:** `Scripts/Build-Sim.ps1` now writes the aggregate too - it already globs the same
sources, and it is the build everyone runs first. The two generators emit **byte-identical**
text (ASCII header, ordinal sort, CRLF, no BOM), verified by md5 before and after a UBT run,
so they never fight over the file. Whichever build runs first leaves it current.

**Rejected - touch the `.Build.cs` after adding a file.** A rule people have to remember is
not a fix.

---

## D-026 — Two shift bands, so the streets are busy all day — DECIDED — 2026-09-11

With every shift starting 06:00-10:00, the city had two rush hours and was otherwise still:
everyone at work at 10:00, everyone home by 19:00. The owner asked for a lot of people on
the street.

**Chosen:** 60% of citizens start in the morning (06:00-10:00), 40% in the afternoon
(11:00-14:00), all with 8-9 hour shifts. No shift crosses midnight - 14:00 + 9 h = 23:00 -
so the schedule stays a same-day comparison. The afternoon band's commute and evening errands
now fall in the hours the morning band is indoors, and vice versa.

Four tests pinned the old single-band schedule as if it were an invariant - "everyone at work
by 10:00", "21:00 is quiet for the whole city". Each was updated to assert the actual
invariant: everyone whose shift covers an hour is at work at that hour, nobody is still
walking to work, and samples of "everybody is home" are taken at 02:00-05:00, the only hours
that now hold. Staggered departures *within* an hour (D-018) remain deferred for the reason
given there.

**Also this round:** citizens who are AtWork or AtShop are no longer drawn. They are indoors;
the kerb position is where their walk ended, not where they stand. Drawing all 1,500 at ~35
workplace kerbs produced a solid wall of capsules at the centre intersection. AtHome stays
visible - 73 home kerbs spread the population thinly enough to read as people around their
houses.

## D-027 — The world hash is taken once per sim-second, and the terrain hashes by chunk — DECIDED — 2026-09-11

The first bench after the economy and terrain landed showed 2,360 ticks/s: 118x real time,
against a target of 1000x and a Phase 0 baseline of 119,411x. Zero allocations, so it was not
the usual suspect. It was `ComputeWorldHash`, called every tick by `PublishSnapshot`, walking
all 102,400 terrain cells - 400 KB of hashing per tick, more than everything else in the tick
put together.

**Options.** (a) Hash less often. (b) Make the terrain hash cheap. (c) Drop the hash from the
snapshot. (c) was rejected: the HUD hash is how a human notices a determinism break during
play, and the replay harness compares it. (a) and (b) are independent and both were taken.

**Chosen.**
- `PublishSnapshot` computes the hash on second boundaries (and once at start) and republishes
  the last value in between. Checkpoints, the replay log and `selfcheck` still hash whenever
  they need to - this changes only what the snapshot carries, and the snapshot is presentation.
- `Terrain` keeps one FNV digest per 16x16 chunk, computed in `Generate` and refreshed for each
  chunk a brush touches. `HashInto` folds the 400 digests instead of the 102,400 cells. The
  digest is a pure function of the heights, so I1 and I7 hold exactly as before; only the walk
  order changed, and the terrain known-answer test was re-captured in the same commit and
  says so.

**Result.** 55,520 ticks/s, 2,776x real time, 18 us/tick, 0 allocations. The headroom is 2.8x
over target with 1,500 citizens, an economy and a terrain; the remaining budget is what Phase 2
spends getting to 10,000.

**Lesson recorded.** Anything hashed every tick must be O(things that change), never O(world).
The same rule will apply to the voxel chunks that replace this heightfield.

## D-028 — Drain a bounded input batch without allocating — DECIDED — 2026-09-12

The live command ring accepts 256 commands, but `Simulation` reserved only 64 slots for its
per-tick batch. A valid burst could therefore allocate inside `Step`, violating I5. The drain
also kept popping until the ring was empty; a producer refilling freed slots could extend
that loop indefinitely and grow the vector beyond even a 256-slot reservation.

**Chosen:** reserve the ring's full capacity at construction, sample its pending count at
the start of the tick, and consume exactly that batch. Commands arriving during the drain
remain in FIFO order for the next tick. Accepted commands are neither discarded nor reordered.
The recorded consumption tick continues to be the replay authority.

Replay setup also reserves an upper bound from the log's command count, before ticking.
This permits a tool-spliced log with more than 256 commands on one tick without allocating
during replay. The tradeoff is a command scratch buffer proportional to the loaded input log;
reducing that to the busiest recorded tick is an optional setup-memory optimization later.

Two regressions verify full-ring live consumption and a larger, out-of-order replay fixture,
checking exact movement, pause state, exclusion of future commands and zero tick allocations.
The terrain cache now has a separate uncached full-height oracle for seam edits, saturation,
no-ops and object regeneration. Its existing known-answer value did not change.

The release benchmark on this machine ran 500,000 ticks in 8.9982 s: **55,566 ticks/s,
2,778x real time, 18.0 us/tick, zero allocations**. This verifies the 20,000 ticks/s target
for today's 1,500-citizen default workload only, not the planned full Tier-2 population.

## D-029 - Portable build gate and separate playable modes - DECIDED - 2026-09-12

The owner requested a public GitHub repository and confirmed Living City should remain
alongside Voyager. GitHub Actions now invokes the same Run-CI script as the local gate.
MSVC discovery supports developer shells, vswhere and an explicit toolchain override.
Both aggregate generators write the same relative includes, so a checkout can move between
machines. Determinism validation requires a valid hash and a successful exit from all runs.

The Living City simulation starts at OnWorldBeginPlay only for its own GameMode, before
the scene reads its layout. Other game modes no longer pay for an unused simulation thread.
The Windows package includes Entry as well as Forest, and Living City's launcher prefers
the package with current walking, terrain-editing and time controls.

Publication starts with a clean source snapshot while prior Git history stays local.
The old history contains save backups and an Android File Server development token;
neither belongs in the public repository. Android File Server is disabled, audio provenance
paths are relative, and personal saves and backups are ignored.

## D-030 — Put a bounded Living City economy into Voyager — DECIDED — 2026-09-13

The owner now explicitly requests that the Living City brief be added **to Riftbound**.
This supersedes the alongside-only choice in D-029 and CLAUDE section 9. Voyager's natural
art, enterable cities, seamless planetary flight, combat and co-op remain the game being
extended. The original Living City mode remains available independently.

**Chosen:** add `Riftbound` → `LivingCitySim` as a one-way dependency. A pure `PlanetaryCity`
core consumes Voyager's existing 60-building settlement layouts. Fifteen instances maintain
3,600 named resident records each, including reserved player resident slots. Each has a real
home, explicit employment status, account, inventory, nine needs and legal state. A 20 Hz
worker advances the core. Nearby actors execute its utility goals on the existing street
and doorway graph and report real arrivals; statistical residents retain the same records.
The current visual budget remains 36 residents per city and 72 globally, not 54,000 meshes.

The playable slice adds eight market goods, inventory-based prices, transfer-based wages
and taxes, rent and utility bills, consumption and recycling, mineral sales, and citations
connected to the existing wanted patrols. A keyboard city phone exposes authoritative
balances, needs, jobs, home, justice and factual bulletins. Residents and the player use the
same core accounts, action validation, needs and health rules. Existing optional Ollama
dialogue can vary truthful authored speech; it does not operate the economy or NPC utility AI.

**Persistence choice:** preserve resident identity, money, inventory, needs and records when
moving between settlement accounts. Assign valid local housing and employment on arrival.
This is not a property-ownership or mortgage simulation. The seed plus city deltas are saved
inside the expedition save; terrain remains Voyager's existing generated surface.

**Rejected:** coupling Voyager to `LivingCityGame` or loading its separate world behind the
planet scene. That would create two presentation owners and two unrelated cities, rather
than giving the existing streets an economy. Also rejected was claiming that enabling Mass,
ZoneGraph or StateTree completes traffic, crowds or behavior assets. Existing Unreal 5.8.2
facilities are sufficient for this bounded integration; no paid or third-party plugin is
required. The core remains independently buildable and testable through the direct MSVC
`Scripts/Build-Sim.ps1` workflow established in D-010; there is no CMake project.

**Scope:** full MassCrowd/Traffic representation, road vehicles and transit, mortgages,
eviction, courts and jail, destructible voxel terrain, hydrology and economic disasters
remain future work. The original brief is the roadmap, not the release checklist.
Validation and measured timings for this integration are tracked separately in
`docs/phases/VOYAGER_CITY_LIFE.md`; pending checks must not be reported as passed.

## D-031 — Bounded Voyager destruction, survival, police and cosmos — 2026-09-13

The owner's latest request extends the existing Riftbound planetary game with building
destruction, physical debris, police vehicles and armed officers, jail, hunting/crafting,
better NPC walking/eyes, atmosphere presentation and black-hole encounters. Version 0.9
implements these as a bounded extension of Voyager's existing authority and presentation.
It does not reorder or claim completion of the standalone Living City traffic/disaster phases.

The server owns building integrity and broken-glass flags. Saved damage drives which
procedural building levels remain; native Chaos rigid bodies provide at most 96 temporary
debris pieces with radial gravity. Physics does not feed the pure city simulation or decide
which persistent floors survive. This avoids a new paid dependency, while leaving the
full pure structural support solver and Geometry Collection fracture for future work.

Existing per-player wanted cases gain street-level hover cruisers, skinned officers,
armed civic guards and nearby patrol ships. Authority validates observation, weapon traces,
surrender and timed custody. The host's remaining sentence saves with the expedition;
joining-player cases remain session state. Shared hyperspace cannot carry a detained crew
member out of custody. Healthy surrender does not trigger paid medical recovery.

Field supplies use bounded replicated stacks and atomic server-side recipes. Hunting grants
each eligible carcass once after range, visibility and capacity checks; food and medicine
use the shared pure city health/needs path. The expedition wrapper now saves those item
stacks and building deltas alongside city archives, with caches for service/controller
teardown. Old saves keep their progress and receive starting energy cells.

Black-hole geometry and distant orbital cloud materials are original implementations.
Volume weather uses `MI_CosmosWeather`, a project instance of the installed Unreal cloud
material, alongside native atmosphere/cloud components. Engine content is credited
separately in `Art/Cosmos/PROVENANCE.md`. The anomaly's dark horizon, disk, halo and hazard are
gameplay/visual approximations, not general-relativistic ray tracing. No paid Fab assets
or plugins are purchased or redistributed for this pass. Existing CC0 character and nature
credits remain applicable. Current evidence and explicit exclusions live in
`docs/phases/VOYAGER_FRONTIERS.md`; prior release results do not validate the new features.


## D-032 — Remove Voyager custody; armed drones and original hover vehicles — 2026-09-13

The owner explicitly removed jail. Version 0.9.1 deletes cells, arrest transitions and
surrender input; old save fields and no-op law APIs remain for deserialization/call-site
compatibility. Restoring an old sentence never moves or restricts the player. Every new
save writes zero sentence fields, including controller teardown. Normal medical recovery
and citation balances remain; no replacement detention mechanic is introduced.

The existing authoritative police actor now also represents Sentinel drones. Two or more
stars dispatch up to three per suspect near the surface; movement sweeps avoid solid
geometry and weapon traces apply damage only to the assigned target. Peer clients render
replicated motion and health without applying damage locally. Fallen drones expire and
resolved cases retire their response actors. JSON controls shot damage and timing.

Original Vesper cruiser and Sentinel meshes replace primitive vehicle presentation. Both
use three authored LODs and existing project PBR material parents. Their source meshes,
reproducible import script and provenance ship with the public project. No marketplace
purchase is needed; this is an art and pursuit upgrade, not civilian traffic or a playable
car interior. Validation lives in `docs/phases/VOYAGER_SECURITY.md`.

## D-033 — Production audit, safe landing and measured graphics tiers — 2026-09-13

The owner's master production brief prioritizes a coherent, measured reference planet
over more disconnected features. `docs/VOYAGER_WORLD_AUDIT.md` is the baseline inventory;
`docs/phases/VOYAGER_PRODUCTION.md` tracks the first foundation slice and its limitations.
The independent Living City mode and existing Voyager architecture remain intact.

Landing suitability is a pure quantized observation rule in `LivingCitySim`. The host
samples spherical terrain and queries obstacles; the rule never reads Chaos or owns a
physics object. Persistent city state remains independent of rendering/physics. Landing
checks nine supports and the full airframe. Exit checks are bounded to eight floor-backed
capsule routes, with no forced spawn. JSON provides reviewed safety thresholds.

Modular builds alone define shared-library imports/exports. Graphics tiers use Unreal's
existing scalability and local user settings rather than another manager. They control
render cost without changing collision or authoritative population. The benchmark records
what the RHI actually measures; unavailable GPU information is not reported as zero cost.
Visual review and controlled-flight tests remain distinct from static scene timings.

## D-034 — Shared furniture frames, field supply presentation and bounded support failure — 2026-09-13

The immediate regressions were chairs facing away from tables, all-sided emissive
monitors and supplies represented only in menus. Furniture now composes in one local
frame from its seated user toward its table. The building's radial frame is applied
once. Whole assemblies reserve stair clearance, retaining existing instancing and
stable building IDs. Original supply geometry is shared by held equipment and placed
charges; it adds no new inventory type or parallel transaction path.

Q/V/held-use commands share the character's ordered RPC channel. The server checks
the expected selected item and its owned quantity before forwarding to the existing
atomic survival transaction. Backpack actions retain their normal availability.
Selection is temporary presentation; inventory remains saved by the existing system.

Aggregate integrity alone could not express a localized structural failure. The
chosen abstraction in `Sim/include/livingcity/destruct/BuildingStructure.h` is a
bounded chain of up to 18 storeys, with four quantized support regions per storey.
Integer damage and required support counts decide the surviving floor ceiling.
The host supplies quantized impacts; physics never supplies damage or collapse results.
JSON configures support strength, redundancy and bounded debris presentation.

A full beam/column engineering solver and runtime Geometry Collection fracture were
considered unnecessary for this slice. The coarse model preserves old aggregate
integrity thresholds while enabling local failure at otherwise high integrity. Its
tradeoff is whole-storey removal, not room-scale fracture or load redistribution.
Save schema 5 adds support deltas and a non-increasing collapse ceiling. Empty support
arrays from older saves preserve integrity/glass behavior; malformed arrays are rejected
with a diagnostic. Each affected record adds at most 72 uint16 values plus one int32.

Existing Chaos rigid bodies receive material density, friction, restitution, damping
and mass-dependent momentum. The 96-body cap and 45-second upper lifetime remain;
at capacity, actors are reused with a new replicated generation and reset pose.
Debris ignores pawn/dynamic and visibility collision, cannot change saved damage,
and clients present server poses without running their own rubble collision.
No paid plugin or new engine framework is required. Existing cuboid fragments are
the fallback presentation; this is not a Voronoi fracture implementation.

## D-035 — City zoning derives from district; role counts stay fixed — 2026-09-14

`GetBuildingInfo` set `Role = Index % 6`, so every block held one of everything and no
citizen had a reason to cross the city. Roles now come from `VoyagerCityPlan::AssignRoles`:
Chebyshev rings around the civic square give five districts, each district has a role wish
list, and districts are served in a fixed priority so the outer ring keeps its homes and
the core keeps its civic buildings.

The ten-per-role budget is unchanged and enforced by test on every seed. `VoyagerCityLife`
turns roles into `lc::PlanetaryBuildingKind`, so the role census is the city's housing and
job supply and feeds I4, I10 and I11. Moving a role is a layout change; changing how many
exist is an economy change that needs its own conservation and starvation runs. Rebalancing
the mix toward a realistic residential majority is deliberately left to that later slice.

Role placement reaches the pure core, so the generated city archive differs from the same
seed under the old rule: citizens are housed and employed in different buildings. This is a
world-generation change and needs an expedition save schema bump with regeneration of the
city archive on load of an older schema, not a per-citizen address migration. Building
indices do not move, so persisted structural damage records stay valid.

## D-036 — The 8x8 cell lattice and 81-node street graph are kept this phase — 2026-09-14

An organic street network was considered and rejected for this slice. Building indices are
save data for structural damage (`VoyagerDestruction`), and two routers hardcoded the
lattice: `VoyagerCitizen::BuildNavigation` built `N = Y*9 + X` directly and
`VoyagerPolice` walked it with `%9`. Regenerating the plot graph would have invalidated
every saved damage record and broken pursuit routing without failing a test.

Instead `AVoyagerSettlement` now owns the graph — `StreetNodeCount`, `StreetNodeAxes`,
`StreetNodeAt`, `GetStreetNode`, `GetStreetLinks`, `BuildingFrontageNodes` — and both
routers consume it. Behaviour is identical while the graph is a grid, proven by a test that
compares the link set against the original lattice node by node. The cost is that the plan
is still a lattice underneath; the benefit is that a later street network changes the
generator and these six functions rather than every consumer.

Plot spacing moved from 45 m to 52 m and the site half width with it, because a 45 m block
cannot carry a carriageway, two sidewalks, a foundation apron and a door approach at once.
Grid topology, index order and the 81 nodes are unchanged.

## D-037 — Road hierarchy is instanced ground geometry, not a new subsystem — 2026-09-14

Every axis drew an identical 9 m strip with no curb, sidewalk or marking. Roads now have
three classes: one primary avenue each way through the civic square, two secondary
arterials, six local streets. Each class carries its own carriageway width, sidewalk,
curb height and markings, all through the existing instanced components plus one new
sidewalk component. Carriageways stop at each crossing, which is paved once; raised
sidewalks meet in square corner pads, computed so segments abut exactly rather than
overlapping and z-fighting. Street furniture stands on the corner pad.

Measured cost is about +889 instances per site — roughly +549 core road, +292 markings,
+48 net facade — inside one component each, against the +2,500 budget this phase set.
There is no intersection, signal or right-of-way logic here; that belongs with traffic.
Pedestrians still walk the carriageway centreline: sidewalk-accurate walking needs
edge-based paths rather than node-based ones, and is deferred rather than faked.

## D-038 — Plot placement is bounded so `FindBuildingAt` stays a cell lookup — 2026-09-14

Massing, setback, jitter and yaw all vary by district now, which is what breaks the
repeated-tower read. All of it is bounded so every footprint — and the 225 cm foundation
apron the presenter draws around it — stays strictly inside its own grid cell.
`FindBuildingAt` resolves a world position to a cell before testing local bounds, and
weapon hits, destruction targets and interaction all go through it, so a containment
failure would be a gameplay bug rather than a visual one.

The placement window is asymmetric: the entrance side also reserves a door apron, so the
approach point and every ground-floor facade element sit off the carriageway. Dimensions
are clamped to the window before placement and repaired deterministically if a configured
right of way ever leaves no buildable block; a plot that shrinks below a usable stair core
fails the plan test loudly instead of generating an unreachable interior.

District height bands are biased — the commercial spine leans tall, the housing ring leans
low — because uniform draws inside each band still produced sites where the skyline
flattened into an even field. A 6,045-site sweep put the worst storey-count standard
deviation at 2.60; with uniform draws it was 1.98, below the 2.0 floor the test asserts.

## D-039 — Additive city home world and contextual navigation — 2026-09-14

**Problem.** The player needs a stable city-world home and navigation that remains useful
from a street to interplanetary flight. Replacing an existing planet would reroll old saves;
spawning an actor for every building would exceed the frame and memory budgets.

**Choice.** Reserve system 700001 / planet 0 for original Asterion Prime. Existing saves
keep their destination; new expeditions begin here and an explicit launcher/Home jump can
visit it. Keep the existing five-planet, radial terrain, city economy and shared jump paths.
A cube-addressed terrain material presents continuous urban coverage, with bounded close
and coarse instanced exterior cells. Detailed settlements retain all authoritative services,
residents, destruction and archives. Physics collision is close-range; distant geometry is
presentation only. No population state is invented for decorative towers.

The map projects real streets/footprints in the local tangent frame, and actual world-space
planet centers/radii through a rotatable perspective camera in space. Navigation uses
60 km outward / 55 km inward hysteresis, not a fictitious zero-gravity boundary. It issues
existing validated authority travel commands and owns/relinquishes pawn input explicitly.

**Tradeoffs and fallback.** Exterior towers are not individually enterable/destructible;
coarse district massing is approximate. Limit the presenter to 48 cells, four instanced
components each, two installs per update and four observed players. Skyline textures and
terrain provide fallback beyond geometry range. Optional home assets fall back to existing
materials if missing; cook includes /Game/Urban explicitly. Mid-range hardware and
four-player streaming stress remain separate qualification tasks.

**Integration repair.** The incoming city-form row-house stoop stood 46 cm above the room,
while the ordinary character step limit is 45 cm. Walking in via its outer step succeeded
but walking out failed. Keep the porch at the floor datum instead of increasing movement
limits. City walkthroughs now resolve roles through generated data and use the connected
stair-route API, avoiding old role/index and mezzanine-index assumptions.
The stair core also starts 1 m farther behind the facade, leaving a capsule-width
cross aisle behind open door leaves. The walkthrough walks up and back down both
flights using ordinary movement, with precise corner waypoints.

**Archive compatibility.** A role census is insufficient: core delta archives hash each
building's kind at its index. Restrict the new role assignment to Asterion Prime and retain
the original assignments on all other planets. This avoids wiping cities or rewriting
resident addresses. Generated roles drive civic authorization, displayed shop prices,
phone building names, occupations and upper-floor furnishings. Native tests check 2,700
legacy plots and confirm the home planet actually uses the new zoning. This narrows the
initial city-form proposal; geometry and road improvements still apply generally.

## D-040 — City geometry follows the terrain it stands on — 2026-09-14

**Problem.** Settlement sites away from the polar landing clearing sit on unflattened
terrain, and a site can carry a 13% grade. Three pieces of city geometry assumed flat
ground, and the city-form change exposed all three. Regression gates on system 1, planet 1,
site 1 failed as a result.

- The planned door approach, 2.6–8.2 m from the facade, replaced a ramp that used to run to
  the street centreline. The foundation stands on its highest apron corner, so a downhill
  entrance could sit 4.9 m above a 5.6 m run. The seed-1 walkthrough could not climb it, and
  a sweep found 442 of 3,600 entrances steeper than 30 degrees.
- Roads and sidewalks were laid as single block-long boxes tangent to the sphere at their
  centre. On a slope their ends floated or buried by metres; captures show stair-stepped
  sidewalk slabs, and both carry collision.
- Decorative bridges ran cell centre to cell centre at 8.5 m, through the first-floor rooms
  of both buildings they joined. With plot setback and jitter, one crossed a stair landing.

**Choice.** Keep the foundation rule; terrain must never rise through a floor. Search the
approach outward: a ramp at 26.6 degrees or less inside the sidewalk, and only where that
cannot fit, steps of at most 35 degrees toward the centreline. Steeper than 20 degrees is
drawn as level treads over the ramp's continuous collider, the way interior stairs already
work. `Riftbound.Voyager.CityPlan.EntranceRampGrade` sweeps every entrance on seeds 1, 42,
9001 and the home world; the worst is 34.6 degrees. Each road, sidewalk, pad and paint strip
is now a plane through the ground at its four edge midpoints. Over one block the terrain
field is linear to well under a centimetre, so neighbours meet at one height without adding
instances. Lane paint sits 3 cm proud of the carriageway instead of 11. Skybridges now span
only the street between two facing walls, flush with the second-storey slab.

**Tradeoffs.** On a real hillside a flight of steps can cross the sidewalk and reach the
carriageway, which the old ramp always did. The steps are presentation over a sloped
collider, not individual collision treads. The building audit now reports the building,
level and blocking component of a geometry failure instead of only that one occurred.

## D-041 — Facades show a building's use; wall finishes balance per site — 2026-09-14

**Problem.** Facade modules followed the district alone. Established planets keep the
archived `Index % 6` role at every index (D-039), so a market could wear a row-house stoop
and a clinic a party wall. Even with home-world zoning, all ten cafes landed in the housing
ring with row-house fronts. Every building also shared one wall colour.

**Choice.** `FacadeFor(Role, District)`: cafes and markets get shopfronts, workshops sheds,
clinics and security buildings the civic module. Homes get terraces, except on the commercial
spine and in the civic core, where they stand over shops. Six muted wall finishes (limestone,
pale concrete, clay brick, ochre, blue-grey, off-white) come from a short list per module.
Each module cycles its list in plot order from a seed-chosen start. Independent random picks
let one colour cover 29 of 60 plots in the 6,045-site sweep; cycling holds the worst case to
15, every site uses all six, and same-kind neighbours differ. The presenter creates one wall
component per finish actually used, so the room material needs no per-instance data and no
binary asset changes. Roles, building indices and archive hashes are untouched.

## D-042 — Glass allows identification only at close range — 2026-09-14

**Problem.** Witnesses, guards, officers, drones and patrol craft each carried a copy of one
sightline loop that treated glass as fully transparent at any range. The crime audit's
shelter check failed because a security guard 132 m away saw the player through a rear
ground-floor window. The old layout had avoided that line only by chance. A later fixture
stage had been passing because a citizen could see into the same shelter the earlier stage
proves opaque.

**Choice.** `AVoyagerLaw::HasSightline` is the single rule. Opaque geometry always blocks,
and glass passes a sightline only when the observer is within `window_sight_range_cm`
(3,000, reviewed in `police.json`). The escalation fixture now reports from the open plaza
with an explicit patrol witness instead of relying on that leak.

**Tradeoffs.** A suspect standing at a window can still be identified from across a narrow
street; hiding deeper inside, or from anyone farther away, now works. The range is one
number, not a lighting, reflection or glazing-type model.

## D-043 — Entrances are animated, presentation-only automatic doors — 2026-09-14

**Problem.** Every doorway held two fixed leaves swung permanently open, with collision. That
kept the 4.2 m opening clear, so no player waited on a door, but no building ever had a door
that closed. It read as an unfinished shell.

**Choice.** Each entrance has real leaves that open for whoever stands within 4.2 m of the
doorway, and close 1.2 s after the last person leaves. Shops slide two glass leaves outward
along the facade on offset tracks. Homes, public buildings and workshops swing a pair of
leaves 88 degrees into the room: timber with glazed lights, framed glass with push bars, or
steel with vision panels. The leaves live in three small movable components per city and
have no collision. Each machine animates doors only near its own local players, for any
player character, living resident or officer on foot, so nothing replicates and no route,
movement sweep or sightline changes. A dedicated server does no door work and keeps the
quarter-second settlement tick. Clients now tick the settlement every frame, doing the
original streaming work at the same quarter-second cadence and only door animation in
between. Leaves are building pieces, so a collapsed building still hides them.

**Tradeoffs.** A door is not a barrier: it cannot be locked, shot shut or used as cover,
and a sprinting player can clip a leaf before it finishes opening. That is the price of
never blocking on network state. The city walkthrough now fails if an entrance does not
open for the player walking through it, or has not closed four seconds after they leave.

## D-044 — Facades use punched windows and solid trim — 2026-09-14

**Problem.** Every storey of every building was a continuous glass ribbon between a sill
band and a head band, with thin posts. Belts, pilasters and parapets used the windowed
architecture material, which drew miniature window grids on thin trim that read as grilles.
Street corners carried blank glowing panels instead of signs.

**Choice.** `VoyagerCityPlan::WindowBaysFor` puts a solid pier on every bay boundary and a
half pier at each wall end, so every bay centre is glass. The solid share is 42% for
terraces, 55% for workshops, 30% for public buildings and 26% above shops; shop ground
floors keep storefront glazing. A pier never narrows an opening below 1.2 m, and openings
over 2.9 m get a central mullion. Piers stand 10 cm proud outside and flush inside, hiding
the sill and head frames except within each opening. The existing glass pane and collision
are unchanged behind them. Trim now uses the plain room material, tinted toward neutral
stone. Avenue corners get two named green blade signs, lettered on both faces with names
that follow the road hierarchy. The generic 7 m entrance canopy slab gives way to the shop
awning, the civic colonnade roof, or a small hood.

**Tradeoffs.** Anything that must hit glass has to aim at a bay centre;
`NearestWindowCentreCm` is that API, and the destruction audit uses it. Punched windows
admit less daylight. Interiors keep their existing lights, and the exposure adaptation
covers the difference. Window rhythm follows the wall span, not the interior room layout
behind it.

## D-045 — Residents walk a sidewalk graph; vehicles keep the street graph — 2026-09-14

**Problem.** Residents routed over the 81 street nodes, the centres of intersections, and
snapped to 20 cm above the terrain between them. So every embodied resident walked down the
middle of the carriageway, even after D-037 built raised sidewalks on every street. D-037
deferred this, noting that sidewalk-accurate walking needs edge-based paths.

**Choice.** A pedestrian graph beside the street graph, rather than edges bolted onto it.
Each street node has four corner-pad nodes. A pad links along its sidewalk to the facing pad
of the next intersection, and across each of its two streets to the neighbouring pad of the
same corner. Residents therefore walk the sidewalks and cross only at corners, perpendicular
to the carriageway, where the avenue's crosswalks are painted. Each building gains a
sidewalk node opposite its door, so residents walk along the pavement and turn in rather
than cutting diagonally across the plot. While walking, a resident's height comes from
`AVoyagerSettlement::WalkingClearance`: the raised sidewalk top on a sidewalk, 20 cm on a
carriageway or bare ground. They step up at the kerb instead of sinking 20–26 cm into it.
The lateral passing offset drops from 80 to 38 cm to stay inside the narrowest 1.4 m sidewalk.
Police vehicles and officers keep the unchanged street graph, and the `StreetGraph` lattice
test still holds.

**Evidence.** `Riftbound.Voyager.CityPlan.SidewalkGraph` checks node identity, symmetric
links and full reachability. On three sites, including the steep one, it checks that every
pad and run is on a raised sidewalk and every crossing midpoint on the carriageway. It also
checks that every door is reached from its own sidewalk on the building side. The city
walkthrough now fails if fewer than half of the outdoor residents at the remote site stand
on sidewalks; the first rendered run measured 29 of 35.

**Tradeoffs.** Nothing yields at crossings, and there are still no vehicles to yield to.
Height steps at the kerb rather than easing up it. Residents on the outer ring can walk the
outside sidewalk of the city's edge streets, which exist but face open ground.

## D-046 — Shots open local breaches; fallen storeys come down as physical sections — 2026-09-14

**Problem.** The owner reported that shooting a building makes a whole floor disappear.
Two rules did it. Every structural hit, an 80-point sidearm shot included, lowered aggregate
integrity, and at 650 of 1,200 the top third of the building vanished: eight shots. Each
shot also loaded one of a storey's four support regions by 80, so three shots failed a
region and six across two regions deleted that storey and everything above. A window hit
set a per-storey flag that removed every pane on that level. Nothing broke where the shot
landed, because each facade band is one instance up to 34 m long. Fallen storeys vanished
rather than falling. D-034 had named whole-storey removal as the price of that model.

**Choice.**

- *Pure rule* (`BuildingStructure.h`). Up to 96 breaches per building, each a sphere in
  integer centimetres in the building frame, stored as four u16 save fields. A hit inside
  an opening widens it by 14 cm, up to 260 cm. Glass breaches clear glazing only. A support
  region now fails from support load *or* when 45% of its two wall halves is open, sampled
  every 50 cm on the wall centre planes. Opening one whole face of a storey takes both of
  its regions there to about half. Collapse stays monotonic, and openings wholly inside
  fallen storeys release their slots. A blast opens the nearest surviving surface and loads
  every region of that storey with quadratic falloff over half its 22 m damage radius.
  A charge attached to a wall demolishes; one set off across the street scars. Both
  operations are allocation-free.
- *Integrity* is now a load record. It no longer removes storeys. Save schema 6 stores
  breaches; loading an older record folds its integrity ceiling into `CollapsedFromFloor`
  once, so existing ruins neither repair nor fall further.
- *Presentation.* The settlement subdivides only pieces a breach touches. Walls, glass,
  frames, trim and slabs can break; stairs, foundations, railings and doors cannot. Cells of
  18–60 cm cover the two long axes. Cells inside the sphere go, with a deterministic ragged
  rim, and so do remnants no longer connected to the piece's edges. The rest merges into
  boxes in a per-building fragment component that copies the source's material, collision
  and tags. Slots are reused so instance indices stay stable. Newly removed cells become
  Chaos chunks with the source piece's size, room material and tint. Concrete chunks are at
  least 8 kg; glass shards are single panes. Fallen storeys spawn non-overlapping wall panels
  and slab sections at their real positions within a 72-body budget. They spawn after their
  collision is removed, so they pancake onto what stands and spill. Clients present on the
  replicated revision in the same frame and never simulate. Tuning lives in `destruction.json`.

**Tradeoffs.** Wall loss is measured on the perimeter rectangle. Windows and doorways count
as wall, and there are no interior walls or columns. This is not a load-path solver.
Island detection is per piece, so a remnant touching a neighbouring piece counts as held.
Fallen sections are bounded boxes, not the storey's real trim or furniture, and like chunks
they expire after at most 45 s. Rubble is not a lasting hazard, and only the server
collides with it. Slabs break, so a hole can drop a player one storey; residents' scripted
routes do not avoid holes. One contact charge can now bring down a whole building where it
previously removed a third. Presenting a hit costs 1.2–1.9 ms of game thread and emitting its
chunks 0.1–1.4 ms. A collapse costs 3.0–4.3 ms plus 1.4–2.3 ms, which uses the frame's
spike headroom (packaged and editor, RX 7900 XT).

**Fallback.** `LocalOpeningSaveVersion` gates the fold, so reverting the presenter leaves
saves loadable. Empty breach arrays reproduce support-only behaviour, and the cuboid
emitter remains for impacts on geometry that is not built on this machine.

## D-047 — No damage ceiling; explosive blasters, a predicted jetpack and physics LOD — 2026-09-14

**Problem.** After D-046 the owner found that a building eventually stopped reacting to fire.
Four limits caused it. A record held 96 openings and refused any hit that touched none of
them. A hit inside a full-size opening was refused. Stairs, foundations, railings, doors
and furniture never broke, so they absorbed shots. A fully fallen building refused every
hit. The owner also asked for explosive blasters on foot and on the ship, and a jetpack.
They pointed to a Chaos architecture: raycast bullets, rigid-body explosives, physics
level of detail, and Chaos only for relevant debris.

**Choice.**

- *Pure rule.* 256 openings, 1,024 u16 fields (2 KB saved; about 4 KB on the wire, where each
  array element carries a handle). The 2,048-element replicated array limit first cited here is
  an unused legacy default. What binds is Unreal 5.8.2's 64 KB cap on one actor update
  (`net.MaxConstructedPartialBunchSizeBytes`, `DataChannel.cpp`), which is still open (below). A full record replaces its two closest same-kind openings with
  the smallest sphere holding both, so nothing ever opened is restored, then takes the hit.
  A hit that can widen nothing opens a small opening where it landed, unless it is at the
  centre of a full-size opening where nothing is left. Glass widens the same way. Ruins
  keep openings within 40 cm of the fallen ceiling, so foundations and ground slabs stay
  destructible. Hits may land 9 m beside a building and 13 m above its standing storeys.
- *Presentation.* Every building component breaks. Large static cubes split into cells;
  door leaves, cylinders, spheres and boxes up to 1.5 m break whole and fall as one body.
  Piece boxes are cached per building on its first damage and openings are bucketed by
  storey, so a hit tests only nearby openings. Furniture fragments stream with the details
  they replace.
- *Blasters.* Bolts are replicated actors that fly a straight line. The authority sweeps
  them; every machine draws the same flight from the replicated origin and direction,
  so their motion never replicates. On impact the shared `Explode` runs with a blast
  profile. The sidearm bolt costs 4 energy cells with a 0.7 s cooldown, a 7 m radius and
  280 structure damage. The ship bolt has a 1.1 s cooldown, a 15 m radius and 650 damage,
  and fires only in flight. Explosions wake and shove nearby rubble.
- *Jetpack.* A `UCharacterMovementComponent` subclass sends held jump in a compressed
  saved-move flag. Fuel is captured in `SetInitialPosition` and rewound in `CombineWith`. The
  engine rewinds a combined move to the pending move's start, so without that rewind every
  combined move burned its first part twice; at about 1 kHz a client emptied its tank roughly
  ten times too fast. A correction's move response carries the authority's fuel, which becomes
  the first replayed move's start. A replay carries fuel forward like location, and records it
  on each move. Live jetpack input survives a replay. The authority therefore simulates the
  thrust the owning client predicted, and a tank that drifts is set right with the position.
  Thrust opposes the current radial gravity.
- *Physics LOD.* Rubble is fully simulated within 30 m of a player and settles after 4 s out
  to 120 m. Beyond that, bodies under 200 kg are released after 2 s and not spawned past
  250 m. Tuning lives in `destruction.json` and `explorer_gear.json`.

- *Presentation budget.* Only buildings whose opening content changed are visited, and a
  building's breakable pieces are listed and measured on its own first damage. Every machine
  ranks pieces by distance to the openings its record did not have before, so all rebuild the
  same pieces first. Pieces within 2.1 m of a fresh opening's centre (1.5 m of its edge when
  it is under 60 cm) rebuild at once, others for up to 2 ms, and the rest queue at 2 ms per
  frame. A dedicated server ticks every
  frame at 4 ms until its queue is empty, because its collision decides traces and movement.
  Only the authority knows the impact, so only it throws chunks, from pieces beside it.
  Instance edits mark just the changed render instances dirty; no component scene proxy is
  rebuilt. Hidden instances take a near-zero scale in place, so the engine releases their
  collision body instead of moving it 10 km down and rebuilding its shape at a 0.001 scale.
  That cut clearing 1,880 fragments when four storeys fell from 7.7 ms to within a 4.5 ms
  hit. When a heavily broken wall coarsens its grid, chunks come only from cells actually
  drawn open, so no body starts inside a remainder box.
- *Save schema marker.* `UVoyagerSave::Version` was never written to disk. Save serialization
  skips properties equal to the class default, so every file read back as the running build's
  version and the schema 5 integrity fold could not run for a real save. `StartSave` now writes
  a zero-default `WrittenSchema`. An unmarked file cannot say which schema wrote it, so the fold
  is decided per record. Only records with neither support loads nor openings are folded. The
  schema 5 impact rule already lowered the ceiling of every record it loaded, and schema 6 blasts
  load supports unless nothing stands.

**Tradeoffs.** A merged opening removes the gap between two openings as well, so heavy fire
leaves rounder holes than the shots themselves. Whole-piece breaks drop a table or door
leaf as one box. A queued piece keeps its previous remainder for a few frames under
sustained fire. The time budget depends on each machine's speed, so a slower client can
briefly lag the server on a distant rim. An unmarked schema 6 record would still be folded
once in one rare case: blasts beyond structural reach lowered its integrity, then a wall-loss
collapse released every one of its openings. The blaster self-damages inside its radius. Bolts
are swept, not Chaos rigid bodies. A straight bolt needs no solver, and the destruction is
what Chaos animates. Geometry Collections were not adopted: these buildings are runtime
instances with no authored fracture assets.

**Verification status (2026-09-14, Windows security settings unchanged).** Quick CI is green
with 225/225 pure tests. The destruction audit passed headless (50 checks), rendered (55),
networked (64) and packaged (50). The gear audit passed headless (22), rendered (25),
networked (31), packaged (22) and packaged networked (31).

- *Sustained fire.* 876 of 876 hits on one building were accepted. The 256-opening record
  filled, the fallen foundation kept taking hits, and deferred rebuilds drained. Counting
  presentation plus emission, an ordinary hit cost at most 3.2 ms packaged (4.2 ms rendered in
  the editor), and a hit that also brought storeys down cost at most 5.9 ms.
- *Destruction audit, packaged.* The city's first hit cost 1.3 ms plus 0.5 ms of emission,
  down from 3.2 ms before per-building listing. Collapses cost 2.0–2.1 ms plus 1.1–1.3 ms.
- *Jetpack prediction.* The networked peer's predicted fuel matched its thrust. When the host
  drained that explorer's server tank at takeoff, the peer's tank read empty within 0.25 s.
  An uncapped headless peer runs its world clock ahead of the wall clock, because each frame
  is clamped to the engine's 0.5 ms minimum, so the fuel check measures world time.
- *Captures.* Rendered captures were inspected after the scene-proxy rebuilds were removed.

Smart App Control blocks (D-014) cleared before these runs.

**Adversarial review before commit.** Four reviewers and two skeptics per finding confirmed 11
defects in the qualification diff. Ten are fixed above: machine-dependent rebuild ranking and
the dedicated server's quarter-second drain; chunks spawning inside coarsened remainder boxes;
redundant scene-proxy rebuilds; fuel never corrected, replays discarding fuel, and replays
overwriting live jetpack input; the openings-based schema heuristic, which could remove storeys
from an unmarked D-046/D-047 save; and a budget check that skipped the first hit and emission.

**Replication size (found by that review, fixed in the next commit).** `AVoyagerDestruction`
replicated every damage record of the active system in one actor update. A new
`Test-VoyagerDamageReplication.ps1` restores 40 buildings with full 256-opening records before
a peer joins. On that code the host hit `Ensure condition failed: !IsBunchTooLarge` and never
sent the update.

- *Shards.* The authority now keeps its records and publishes them to `AVoyagerDamageShard`
  actors: five per city, each holding at most twelve buildings. A commit republishes only its
  own slice, and a system change republishes every slice.
- *Wire format.* `FVoyagerBuildingDamage` has a `NetSerialize` that sends packed counts and raw
  values and refuses malformed counts. A full record is about 2.2 KB, so a full slice is about
  27 KB, under half the cap.
- *Clients.* They find damage through registered slices and present when a slice arrives.
- *Result.* The peer received all 40 records field for field, then an opening committed after
  it joined.

A system change while clients are connected republishes every slice, but no audit exercises it.

## D-048 — Volumetric destructible planets — **A chosen by the owner; A1 done (D-049), A2 and A3 open** — 2026-09-14

The owner asked for planets that can be tunnelled to the core and destroyed. Voyager terrain
is an analytic, single-valued radial heightfield (`VoyagerData.h`). It is meshed as a
cube-sphere quadtree of ProceduralMeshComponent patches and never saved. The player's gravity
and underground rescue, ship flight collision, landing, settlements, residents, police,
wildlife, resources and vegetation all read that function directly, so caves break far more
than the renderer. D-003 (runtime meshes have no distance fields for software Lumen), D-004
(the mesh component) and D-023 (heightfield first) bear on it. Planets are 600–900 km in
radius, so an excavation to the core at any playable voxel size can only exist as level of
detail. Nothing has been built.

| | Approach | Cost |
|---|---|---|
| **A** | **Local volumetric excavation.** The analytic planet stays the far field. Within about 300 m of players, patches are replaced by sparse voxel chunks of a pure, integer density function in `LivingCitySim` with rock layers by depth. Surface nets run on worker threads. Edits are sphere subtractions, saved and replicated as sparse deltas like breaches, and blasts dig craters. Gravity, rescue, landing and ground-snapping move to density or collision queries. | 2–3 milestones. Collision cooking hitches, no software-Lumen distance fields, chunk streaming and edit bandwidth. Tunnels reach a bounded depth (kilometres), not the core. |
| **B** | **Full planetary SDF octree.** The whole planet is volumetric, with LOD from surface to core, layered interiors, and staged fracture into Chaos chunks. | Many milestones. Rewrites terrain, oceans, atmosphere ground, vegetation and settlement placement. It is the highest-risk path to 60 FPS. |
| **C** | **Planet-destruction event.** A late-game weapon triggers an authoritative staged state: crust fracture, a bounded shell of large Chaos chunks, atmosphere loss, then a saved debris field. No digging. | 1 milestone, independent of A and B. A spectacle and a persistent state change, not voxel physics. |

**Recommendation: A, then C;** extend A toward B only once A holds its budget with four
players.

**Owner decision (2026-09-14): A.** The implementation plan is
[VOYAGER_EXCAVATION_A1_PLAN.md](docs/design/VOYAGER_EXCAVATION_A1_PLAN.md). It came from a
mapped codebase, three competing designs, three judges and a completeness review; the review's
defects are appended and are fixed in the step each names.

Two corrections to option A as written above:

- *The core cannot hold "a pure, integer density function".* `TerrainHeight` is double
  `FMath::PerlinNoise3D`, and the core bans floats and `FMath`. The core therefore owns the
  excavation records, their rules and integer point queries on subtractive capsules. It never
  evaluates the surface; the host passes quantized surface radii in.
- *Meshing is face-consistent marching cubes, not surface nets.* It samples the heightfield's
  own lattice, so voxel walls meet the terrain patches exactly.

A1 ("first crater, first tunnel") has nine steps, S0–S8:

- S0 measures component costs before any budget is fixed.
- S1 is the pure core.
- S2 is a standalone mesher.
- S3 covers records, saves and replication.
- S4 adds forced patches with asynchronous cooking.
- S5 is the voxel presenter with wall seals.
- S6 makes safety and ground consumers excavation-aware.
- S7 adds the triggers.
- S8 qualifies the milestone.

Its recommended defaults ship unless the owner overrides them:

- Settlement ground, the north-pole clearing and Asterion Prime are protected; tunnels may run
  beneath settlement slabs.
- The depth limit is 400 m below local ground.
- Tunnels are an escape from pursuit.
- Ships do not land over excavations.
- There is no mining yield yet.

Progress is tracked in [VOYAGER_EXCAVATION.md](docs/phases/VOYAGER_EXCAVATION.md).
D-049 records the qualified result.

**S1 amendment (2026-09-14): the merge rule.** As planned, merges ranked pairs by box gap and took
the first acceptable cover. That refused 2,882 of 10,000 stress cuts and grew covers to 60 m. The
core now ranks by the volume a pair's union box adds and takes the least-growing acceptable cover
of the best 64. No history tested refused a cut. A cell still over-carves once it is very busy:
×1.4 at 600 craters, ×2 at 3 km of tunnel. The record rule is frozen by a digest anchor, because
saves restore and continue through it. Smaller record cells or more slots per cell remain the
lever, and D-049 decides.

## D-049 — Excavation A1 qualified: local volumetric craters and tunnels — 2026-09-16

**Problem.** D-048 chose local volumetric excavation (option A) and left the qualified result,
the architecture as built, the measured numbers, the §9.2 decisions and the §9.3 owner defaults
to this record. A1 is "first crater, first tunnel": players can now blast, bore and blow
craters and tunnels into every wild planet, the result is saved, restored, replicated and
respected by every system that reads "the ground", and the frame budget of CLAUDE.md §4 holds.

**Architecture as built (S0–S7, commits `7c7a8ea` … `67ec4c1`).**

- *Pure core* (`Sim/include/livingcity/world/Excavation.h`, 21 tests). Records are level-13
  cube-sphere cells of at most 256 subtractive capsules of five integer fields; cuts chain,
  full cells merge by least added volume, and packing (`VEX1`) restores and continues through a
  digest anchor. The core never evaluates the surface: the host quantizes radii in.
- *Mesher* (`VoyagerExcavationMesher.h`, 19 checks on the host compiler and as an automation
  test). Face-consistent marching cubes over the heightfield's own lattice, so voxel walls meet
  terrain patches exactly; wall seals close a column that is only partly presented.
- *Records* (`UVoyagerExcavationSubsystem`, `AVoyagerExcavationCell`). A tickable world
  subsystem holds the cells, applies cuts through protection (settlement slabs, the pole cap,
  Asterion Prime, the 400 m floor) in a timed FIFO (8 cuts, 1 ms a frame), saves them under
  schema 8 as zlib+Base64 `VEX1` with a terrain signature, and publishes each cell through a
  dormant, distance-relevant actor (450 m) so late join, relevancy and resend are the engine's.
- *Presentation* (`AVoyagerWorld`, `VoyagerWorldExcavation.cpp`). Covered level-17 columns are
  pinned (192 per view within 30 m, stream-in 300 m), forced patch chains cook asynchronously
  and show only when ready, column voxel meshes build on workers from a snapshot, install under
  a budget, pre-show a frame early and commit as one group with bounded flips (12) and seals;
  presented-snapshot queries (`ExcavationSolidDepth`, `GroundBelow`, `TopSurface`,
  `IsExcavationHold`) are what the rescue, debris, landing, police, drones, wildlife, citizens,
  vegetation, crystals and the HUD read.
- *Triggers* (S7). Sidearm and ship bolts (140 / 300 cm craters), demolition charges on
  unprotected terrain (440 cm, three armed per explorer) and the mining tool (a 110 cm tunnel
  capsule every third pulse at a marched dig face). The pulse and the ship laser never dig.
- *Safety* (S6). Embedded pawns are rescued to the open-sky floor after 0.3 s; a pawn buried in
  a streamed fine patch is lifted after 0.5 s; a client holds input while a targeted column is
  not yet presented on its machine; underground the skylight, ambient and ocean shell answer to
  an enclosure factor and a local headlamp lights.

**Numbers.** S0 (2026-09-14, idle editor, rendered and packaged): a 4k-triangle PMC install
0.2–0.5 ms, async cook 10–40 ms latency with an inert cook finish, the show frame's proxy build
proportional to vertices, a burst of eight components in one frame within 4 ms. S8 (2026-09-16):
the presenter reads 0.055 ms a
frame over 7,506 frames (p95 0.37, max 1.26 ms) with 0.02 ms installs (max 0.73), 0.1 ms cuts
(max 0.41), 5.3 ms worker column builds (max 35 ms, the 100 m shaft), commits under 0.8 ms and
0.4 µs ground queries, all from an Insights capture exported headlessly; the audits pass 69
(headless), 79 (rendered, six captures, the headlamp-free tunnel at 33% of the surface
luminance), 81 (networked) and the same packaged; the benchmark's Excavation scene (284 cuts,
175 chunks, 496 forced nodes) reads 1.4–1.6 ms on the game thread with the presenter at 0.4 ms
p95, and exposed two scale defects fixed at once (a cook timeout that counted the forced chain's
streaming, and a 523-toggle reveal pass costing a 52–79 ms frame, now budgeted at 40 toggles a
pass). Chunk memory is measured at the scene's end from now on; the process grew about 480 MiB
with 175 chunks and 496 forced patches resident while the estimate read 56 MiB, so the estimate
constants are the next calibration.

**§9.2 decisions taken (the plan's list, as shipped).**
1. Risk design as the base: cross-column collision atomicity, liveness, measure-first budgets,
   analytic ship flight.
2. Seals as separate components, never cap slabs inside chunk content, so chunk content is
   peer-independent and commit groups split by construction.
3. Dormant per-cell actors instead of reliable-RPC interest sync: engine-native late join,
   relevancy and resend; no epochs, acks or token buckets.
4. Level-13 record cells with 256 five-field capsules: few actors, small worst-case join, fixed
   merge cost.
5. Chaining from stored data only, merge filtered by protection, floor and anchor cell:
   restore-then-continue determinism and I7 with no restored rock.
6. Whole-column presentation with the 400 m A1 depth limit; bands and lateral seals wait for A2
   with no record migration.
7. Async cooking for forced patch nodes only; ordinary LOD streaming unchanged.
8. Stream-in 300 m, relevancy 450 m, per-view nearest-N with pinning.
9. A listen server presents remote-only columns as hidden collision.
10. Inert collision with overlap events off, pre-show a frame early, frame-delta gates.
11. Dig target by an authoritative density march, never by collision that may still be cooking.
12. Consumers (S6) before triggers (S7); a standalone mesher harness (S2).
13. No blast occlusion, no pulse or laser digging, no yield in A1.
14. The store is a `UTickableWorldSubsystem` with a captured cache, restored before the world
    spawns.

Departures recorded step by step in the phase doc: the S1 merge rule ranks by added volume; no
level-15 coverage buckets (a per-cell coverage cache instead); chunk memory is estimated from
vertex and index counts because `GetResourceSizeBytes` costs 1–2 ms per component; the install
budget counts forced installs only; the tool applies its cut at once rather than queueing; the
charge helper lives on the controller.

**§9.3 owner defaults shipped (override any of them).**
- O1 (a): depth-aware protected slabs under settlements and the pole clearing; tunnels may run
  beneath them.
- O2 (a): Asterion Prime is fully protected; the HUD names the nearest wild planet.
- O3 (a): 400 m below local ground; A2 lowers the floor to R − 2.9 km without migration.
- O4 (a): tunnels are an escape; officers stop at mouths, drones stay in open sky.
- O5 (a): ships refuse to land over excavations; landed ships keep their position; flight is
  analytic.
- O6 (a): craters vanish beyond the stream-in range; far-field dents are A2.
- O7 (a): no mining yield.
- O8 (a): dry basins below sea level; the ocean shell hides underground.

**Owner-visible limits.** A system's record refuses cuts past 4,096 cells or 32,768 primitives
(`EXCAVATION RECORD FULL`), a cell past 256 capsules merges (so a very busy cell over-carves,
×1.4 at 600 craters), a corrupt archive is preserved and not loaded, and a save under an older
schema loads empty excavation. These are logged and noticed, never silent.

**Tradeoffs.** The planet is still a heightfield beyond 300 m: a crater field seen from orbit
is not there. Depth stops at 400 m; the core, flooding, undermining, far-field dents, yield and
client-predicted digging are A2 and A3 (D-048). Dormant cell actors cost one actor per touched
200 m cell per system. The 5% benchmark gate could not be decided on the owner's machine while
their browser and editors ran (S6 evidence); on the evening of S8 every baseline scene, orbit included, read 8–20% slower than 09-13 in three samples, so the gate is carried as an open item with the presenter's share (0.06 ms idle) recorded.

**Status.** D-048 A1 done and tagged `voyager-excavation-a1` (2026-09-17): the packaged rerun after the two scale fixes passed the full matrix, the Excavation scene reads 1.2 ms game thread with a 22 ms worst frame and no cook timeout, and measured chunk memory (53 MiB) matched the estimate while resident terrain patches (369 MiB) are the larger cost. A2 and A3 open.

## D-050 — Everything else breaks whole and stays broken; collapses leave rubble — 2026-09-16

**Problem.** The owner's instruction: everything is to be destroyable, the planet included, and
every destruction scale and fidelity problem fixed. After D-046/D-047 buildings broke, and after
D-048 A1 S1 the terrain had its record rules, but trees, boulders, shrubs, grass, street lamps,
signs, plaza lights, the landing pad and the archive could not be touched, and a building that
fell left nothing behind after its Chaos sections expired at 45 s. The debris pool of 96 bodies
was shared by everything, so a second collapse recycled the first mid-air.

| | Approach | Cost |
|---|---|---|
| **A** | **Whole-instance breakage.** Every non-building, non-terrain instance gets a deterministic 64-bit key; a pure rule decides when it breaks; broken keys are sorted records saved and replicated in bounded slices; ground cover burns in scorch discs recorded per blast; presenters hide instances and the debris pool animates the fall. | One new record system, presenters in three actors. No fracture assets. |
| B | Per-kind bespoke systems (a vegetation damage map, a fixture damage map, a landmark health list) | Three save formats, three replication paths, three audits. |
| C | Geometry Collections for trees and fixtures | Authored fracture assets the runtime generators do not have; clients would simulate. |

**Choice: A.**

- *Pure rule* (`Sim/include/livingcity/world/Breakage.h`, 8 tests). `BreakThreshold(kind,
  size)` is a base per kind plus a per-metre term; `BlastDamageAt` is the support rule's
  quadratic falloff over half the blast radius. Records are strictly ascending key arrays of at
  most 4,096 per (system, planet, kind, slice), 8 slices per kind, so a busy planet holds 32,768
  broken instances per kind before a break is refused and logged. Scorches are integer spheres,
  2,048 per planet; a full record merges its closest pair into their enclosing sphere, trying the
  64 closest pairs, so nothing burnt is unburnt. Everything is allocation-free over host spans.
- *Records* (`AVoyagerBreakage`). The authority applies damage, accumulating partial damage per
  instance for the session only, and on a break inserts the key, publishes that slice through an
  `AVoyagerBreakageShard` (packed counts and raw values, at most 32 KB), presents the break and
  emits the body. Saves carry `FVoyagerBrokenRecord`s under **schema 7**; restore validates every
  record with the pure rules and refuses malformed, duplicate or mis-sliced ones. Clients diff
  each arriving slice against their copy and present only the keys they had not seen; keys in the
  first copy of a slice are not "fresh", so a late joiner sees lying trunks at once.
- *Trees, boulders, shrubs* (`AVoyagerVegetation`). Placement ids are the keys. A broken
  placement is never drawn or given a trunk again; a felled tree leaves its trunk lying along a
  heading its key decides, laid after the debris lifetime for a fresh fall and at once otherwise.
  Trunk capsules now block `ECC_Visibility`, so shots and bolts hit trunks and trunks are cover.
  The felled tree falls as a wood box the trunk's size carrying the whole tree mesh, toppling
  away from the blast. A boulder shatters into five stone chunks. Grass, ferns and ground shrubs
  inside a scorch are hidden, at build and live, and a dark disc marks the ground.
- *Street fixtures* (`AVoyagerSettlement`). Lamps with their posts, sign blades with their
  lettering and plaza navigation lights are keyed by site, kind and ordinal. A broken lamp's
  street light no longer lights.
- *Landmarks* (`AVoyagerWorld`). The landing pad, its twelve lights and the archive's parts are
  keyed by planet and name. A broken part is hidden and loses collision; slabs shatter.
- *Rubble piles.* Every machine builds the same heap for a building's fallen storeys from a
  seeded rule: volume from the fallen walls and slabs bulked ×1.6, 12–96 concrete boxes with
  collision, crowded at the centre and spilling 2.5 m plus 0.6 m per storey. It appears 8 s after
  a fresh collapse, when the falling sections have landed, and at once when restored or joined.
- *Debris.* Bodies carry an optional riding mesh (a nature mesh or a basic shape) on the physics
  cube, four materials (concrete, glass, wood, metal), and the pool cap rises from 96 to 160 with
  the existing physics level of detail.

**Tradeoffs.** Partial damage is session state: a half-cut tree is whole again after a reload.
Boulder chunks and shrub bodies expire; only trees leave a lasting remnant. Ground cover hides by
instance position, so a scorch on a slope hides plants by straight-line distance. Roads,
sidewalks, plazas and skybridges still do not break: they are ground, and craters (A1 S7) are the
intended way to break ground. Asterion Prime's towers do not break: their parts are 60–420 m tall
and need a storey model of their own (TD3). Rubble piles are a seeded heap, not where the
physical sections came to rest, which is what R7 requires: Chaos animates a fall the record
already decided. Instance keys make a tree that stood on one planet's cell unique, but a planet
retune that moves placements would leave keys pointing at other trees; records are absolute.

**Fallback.** Absent records load as an intact world. `maximum_debris_bodies` clamps back to 96.
Every threshold, material, the scorch reach, rubble size and delay are in `destruction.json`.

**Verification status.** Verified 2026-09-16: the breakage audit passed headless, rendered,
networked, packaged solo and packaged networked; the destruction audit passed packaged with the
rubble-pile check; Quick CI 255/255. The worst blast, the nine-part archive, costs 4.5 ms in the
editor and 1.9 ms packaged, almost all of it spawning bodies into a pool that is still filling;
the gate is the frame's 5.6 ms spike headroom. Evidence, costs and captures:
`docs/phases/VOYAGER_TOTAL_DESTRUCTION.md`.

## D-051 — Cityfall: a cooperative siege mode with a directed horde — 2026-09-18

**Problem.** The owner asked for a mode like Left 4 Dead inside this engine: escalating monsters
with abilities, head bursts and blood, collectable weapons from a handgun up, shields and
health, weather that changes sight, breaks buildings and hurts players, a whole city in
multiplayer, and an enemy that attacks as an army and closes the space. A design drafted
elsewhere targeted the older Survival prototype (`RiftGameMode`, 6–21 enemies a wave, all-pairs
separation, a hard-coded rifle) on another branch.

| | Approach | Cost |
|---|---|---|
| **A** | **A third Voyager mode on Asterion Capital, rules in the pure core.** A director over squads on a baked street grid with one flow field; three tiers (record, instanced, actor); monsters as compact replicated actors like animals and police; weapons, monsters and weather as JSON rows; destruction through the existing structure and breakage rules. | Seven steps (CF0–CF6). Reuses streaming, destruction, networking, audits. |
| B | Grow the Survival prototype: more waves, more enemy classes. | Its enemies are all-pairs and per-actor; its map is a flat arena with no city, interiors or persistent destruction; none of the last months of work applies. |
| C | MassEntity crowd with StateTree per agent and a baked World Partition city. | Mass is non-deterministic and four of its plugins are experimental in 5.8 (R-02); the city is runtime-generated on a sphere, so World Partition cannot cell it; months before a first playable. |

**Choice: A.** The scale problem is solved the way CityLife solved it: most of the horde exists
only as records and the authority materialises what is near a player. Determinism and tests
come from R1: `Sim/include/livingcity/siege/Siege.h` decides every spawn, phase, ring radius,
weather change, damage number and head burst; Unreal reports and presents. Fairness is a rule,
not a tuning hope: spawn distance, line of sight, and an escape sector no squad may hold.

**Defaults shipped (override any of them).** Four players; 100 shield and 100 health; shield
returns after 6 s at 20 a second; downed 20 s, revive 3.5 s; pistol with endless reserve; six
stages of three minutes; at most 32 squads and a cap of 24 + 10 per extra player + 28 per stage
monsters alive; spawns at 40–176 m; close tier within 40 m, mid within 136 m; ring 96 m closing
to 8 m in a 25 s peak; escape sector held at least 30 s; gore full by default with reduced and
off. Listen server first; a dedicated server target and Replication Graph in CF6; no Iris.

**Tradeoffs.** Monsters are procedural articulated bodies like the animals, not skinned
characters: there is no skeletal monster art in the project and none is acquired. Interiors
above the ground floor are not in the arena grid at first, so the horde fights in streets,
plazas and ground floors. Asterion's skyline towers stay unbreakable (TD3). A single run lives
on one authority.

**Fallback.** The mode is a flag; without it nothing of Cityfall runs. Every number is a row in
`Content/CityData/siege.json`.

**Verification status.** CF0 verified 2026-09-18: 13 pure tests, Quick CI 268 of 268. CF1 verified
2026-09-18: the Cityfall audit passed headless (23 script checks), rendered (25) and networked
(27) on seed 42, with the gear, hunt, survival, police, home and destruction audits unchanged;
director 0.001 ms a tick, field 0.06 ms, sixteen monsters 0.05 ms a frame, a body 0.54 ms. Plan
and evidence: `docs/phases/VOYAGER_CITYFALL.md`.
 CF2 verified 2026-09-18: crates with staged loot from
the pure `RollSiegeLoot` rule (Quick CI 269 of 269), the stalker's pounce, the corroder's pools,
the screecher's mark, the tempest's arc, the breacher striking walls through the D-046 rule, and
an evacuated capital; 30 audit checks headless. A Breacher's blow was halved to 450 structure
damage so that a wall strike stays inside the destruction audit's 5.6 ms first-hit gate. CF3 verified 2026-09-18: weather
is shown on every machine from the replicated weather byte (camera-carried uniform mist whose
density is derived from the rule's visibility, a dimmed sky through the new presentation-only
`AVoyagerWorld::SetSkyDimming`, pooled rain, a seeded bolt with flash and delayed thunder) and the
Breacher now walks to its indoor prey's wall and comes through its own opening; 36 audit checks
headless, seven peer checks networked.

## D-052 — Three of four columns must fail before a storey goes, and it goes whole — 2026-09-20

The owner's complaint was that buildings collapsed "on certain areas" rather than taking the
complete floor, and the fix he asked for was "at least 3 columns to collapse".

`required_regional_supports` moves from 3 to 2, which is the count of columns that must still
stand: at 2, three of a storey's four columns have to fail before it goes. One blown-out corner
is now a hole in the building rather than a reason for the tower to come down, and a charge
against the middle of a wall — which loads all four regions — still takes the storey.

What a storey does when it goes was already whole and stays whole: `SettleStructure` sets
`collapsedFromFloor` to the failing level, so that storey and every storey above it fall
together. Collapse is never a quadrant. The default in `StructureLimits` moved with the JSON so
the sim tests and the game agree on one rule; five existing tests were rewritten around the new
threshold and `structure_wall_loss_in_two_regions_...` became `..._in_three_regions_...`.

The existing destruction audit still reaches collapse in both of its scenarios: the wall-loss
case opens two faces, which fails regions 0, 2 and then 3, and the ground blast loads all four
regions past their strength. Its `Opened` count rises; nothing it asserts changes.

## D-053 — Two tiers of collapse debris: bounded bodies, unbounded chips — 2026-09-20

A collapse used to choose the fewest sections that fit a 72-body budget, with no limit on how
many storeys one section could span. An eighteen-storey tower came apart into 63 bodies of
which the wall panels were 27 m tall: the owner's "same big rectangular particles".

Sections are now at most two storeys, panels are sized for about 3 m rather than 9, and the
budget is 96. The lowest storeys are emitted first, so when the budget runs out it is the
storeys furthest from the eye that go without bodies.

Underneath that sits a second tier, `AVoyagerRubbleBurst`: hundreds of small instanced chips
integrated ballistically in the burst's own tangent frame, with one bounce and a settle, no
collision, no physics bodies and no authority over anything (R7). One draw call, one batched
transform update a frame, and the integration stops entirely once everything has come to rest.
The server multicasts a seed rather than fragments, so a shower costs nothing on the wire.
A chip that lands inside the footprint rests on the ruin's top slab and one thrown clear of it
rests on the ground, which is two compares rather than a trace per chip.

Rejected: raising the Chaos body cap. Bodies are the tier a player can be hit by or stand on
and they scale badly when several buildings fall at once; chips are the tier that makes a
collapse look like masonry, and they are bounded by draw cost, not by physics.

## D-054 — The debris pool is pre-warmed and parked, never destroyed — 2026-09-20

`VOYAGER_TOTAL_DESTRUCTION.md` had already measured it: "Apply is almost entirely body
spawning: about 0.2 ms per body while the debris pool is still filling". It never stopped
filling, because every body carried `SetLifeSpan` and destroyed itself, and every reason a
body stopped representing rubble called `Destroy()`.

Bodies now `Park()`: physics and collision off, hidden, tick off, net dormancy on, and they
stay in the pool. `AcquireDebris` takes a parked body before it spawns anything, and the pool
fills four bodies a frame from the destruction actor's own tick, so it is full long before a
player can reach a city. At 96 bodies a collapse, this is the difference between paying about
19 ms of actor spawning and paying none.

Dormancy is what keeps a full pool of parked bodies off the replication consideration list,
the same mechanism the excavation cells already use. `DebrisCount()` still means what the
audits check — the pool's bound — and `ActiveDebrisCount()` is the new count of bodies
actually representing rubble.

## D-055 — Undermining reuses the support chain; nothing new is invented for it — 2026-09-20

Digging under a building had no effect on it: the terrain went, the tower stood.

`lc::ApplyGroundLoss` converts the share of one ground-floor quadrant that has been dug out
into load on that column, in proportion, so a fully undermined quadrant fails it and three
bring the whole building down through the ordinary chain in D-052. It is monotonic — filling a
hole back in repairs nothing, and re-reporting the same hole changes nothing — and it never
touches integrity, because it is a support rule and not a blast.

It is driven from `OnExcavationPresented`, the hook that already fires when excavation
geometry appears, so there is no polling and a planet nobody is digging costs nothing. Four
probes a quadrant, 500 cm under the ground datum, below the building's own 450 cm foundation.

What is **not** changed: the protected volume around a settlement. A city site is still
protected to `protected_slab_depth_cm` (40 m) below its footprint, so undermining is live
wherever digging is already legal and inert inside a protected city until that constant is
lowered. Opening cities up is a tuning change plus an audit, and it wants the protection
reshaped from the whole city square to per-footprint columns first, or the roads and plazas —
which are presentation on the analytic ground and belong to no building — will hang over the
hole.


## D-056 — Asterion's towers come from one pure plan; cyberpunk density on grounded materials — 2026-09-21

The skyline was six hardcoded arrangements of two or three primitives each, with no storey
model at all. `Source/Riftbound/VoyagerTowerPlan.h` replaces them: one block seed produces a
podium, up to five setback segments that step in and twist, one of six footprints, one of
six crowns, a programme stack and a floorplate, all storey-aligned so heights are whole
floors and a segment boundary is a slab.

It is pure and allocation-free, like `VoyagerCityPlan.h`, and verified the same way:
`Scripts/TowerPlanHarness`, 32.7 million checks over 24,000 towers on a host compiler. The
resulting skyline has a p50 of 26 storeys and a tail to 109, which is the point — a field of
equal blocks is what the six styles produced.

The floorplate is a double-loaded central-core plate. A ring-around-the-core plate was
written first and discarded: the corridor's runs do not reach the rooms at the ends of a
plate, so those rooms open onto nothing. With a corridor spanning the full width, every
door lands on it wherever its room sits, which is provable rather than tuned.

**Art direction.** The owner asked for cyberpunk; §60 of the master brief sets grounded
near-future and rules out neon-everywhere. Both are honoured by putting the cyberpunk in
density and verticality — setbacks, canyons, plant floors, sign blades, light spill at the
podium line — and leaving the materials physically believable. Only two of a close cell's
seven instanced components are emissive, and horizon impostors have none. §60 stands
unamended.

Cost, measured rather than estimated: 13.4 instances a fine tower against about 2.4 before,
roughly 29,600 across the streamed skyline against 7,400. Dressing is capped at eight parts
a tower to hold that line.

## D-057 — Any tower you walk up to is enterable; four at a time — 2026-09-21

"All the rooms available" cannot mean every tower: an ecumenopolis has more of them than
any budget survives, which is why the exterior fabric exists at all.

`AVoyagerTowerInterior` promotes up to four towers within 110 m of a player to real
geometry — floor slabs, a glazed perimeter with a street door on the plan's entrance face,
a stair core, a corridor and partitioned rooms — and demotes them on leaving. A nine-storey
window follows the player up the stairs and rebuilds when it has drifted by three. Both the
interior and the exterior read the same plan, so the floors land inside the silhouette the
player was looking at.

The exterior massing for a promoted block is hidden by shrinking its instances rather than
removing them, so instance indices stay stable. Everything the storey window does not build
is stood back up as solid fabric, one box per segment range, or a promoted tower would be a
floating slice with sky above and below it.

What a promoted tower is not: it has no citizens, no jobs, no shops, no furniture, no
support-damage record and no persistence. It is a walkable shell with rooms. Those
functions live in the three detailed settlements and stay there; giving them to the skyline
is a separate slice and a much larger one.

## D-058 — Home-system city addresses keep their identity when moved to Asterion — 2026-09-21

The owner requested that the home system's cities and phone services live on the city planet.
There are still fifteen city simulations and 54,000 resident records. Changing the archive stride
to fifteen would create seventy-five simulations and invalidate existing keys. Instead, the
permanent city key and serialized `(planet, site)` archive address retain the original three-site
stride. `CityPlanet`/`CitySite` map those keys to physical destinations: Asterion sites 0–14 in the
home system, the original three sites per planet everywhere else. `CitySeed` uses the canonical
source address. Exact building roles at each index are also preserved for moved cities, since
the pure economy hashes the layout when loading deltas. Visual citizen identity uses that same
source address. No account, job, home, inventory or resident record is rerolled.

The original three Asterion destinations remain fixed. Twelve former off-world cities become
boroughs six to eleven kilometres from the capital with seed-varied distances. Building damage
is readdressed on load without changing local breaches/supports. Broken street fixtures are
rekeyed and repartitioned into their new network slices; natural-world breakage stays put.
City archives retain their original serialization, so no new save schema is needed. These saves
should not be opened by an older build that does not understand relocated structural records.

The city phone gains a directory and destination pin. Navigation, citizen embodiment, services,
terrain protections, damage and population indexing use the same destination mapping. Distant
star systems keep their existing settlements. Consolidation does not increase the citizen actor
budget or introduce another city simulation.

## D-059 — A cooked excavation replaces its surface in one visible transaction — 2026-09-21

The presenter could show both generations for a frame and defer hiding the level-17 lid behind
the normal terrain visibility budget. A cooked chain could also still have a visible ancestor.
These paths can leave an opaque cap or coplanar depth/shading artifacts above a cut. The ready
predicate now waits for ancestor cover to retire. New chunks/seals remain hidden until commit;
that commit reveals their cooked meshes, hides old chunks, and swaps the lid's visibility and
collision together. Resource building and cooking remain asynchronous and bounded.

The presentation notification previously cleared its group before reading the planet key, so
it always notified planet zero. Capture the planet before clearing. Union each column's bounds
instead of expanding the entire accumulator once per column. This keeps undermining and debris
refresh tied to the correct local change; no global viewport or world rebuild is introduced.
Rendered excavation audits cover lids, seams, collision continuity, retirement, live digging and
survival. The audit also supports a nonzero planet and checks the notification's planet.

The nonzero-planet render exposed sunlight leaking through the tunnel roof even with
two-sided cavity shadows enabled. The existing view-local underground lighting fallback
now probes toward the sun at 10 Hz while enclosed and smoothly fades direct sunlight when
terrain blocks it. Open-sky cuts keep sunlight. This is a bounded presentation approximation
for runtime terrain without distance fields, not authoritative lighting or structural state.

## D-060 — Bounded city transit and a shared boulevard/park reserve — 2026-09-21

The capital gains a curved ring boulevard, four curved connections to its cardinal streets and
eight planted parks. The same spatial mask excludes both exterior towers and promoted interiors.
Roads, paths, benches and existing licensed broadleaf meshes are instanced into streamed cells.
Distant city blocks use nine single-mesh silhouettes with footprints tied to close-building
dimensions, rather than oversized district-wide boxes. The 24 coarse-cell budget is unchanged;
these noncolliding proxies cost more instances than the old boxes, but do not carry close
geometry, furniture, physics or extra actors. The final packaged benchmark measures the tradeoff.

Ambient hovercars follow four separated closed lanes in the nearest service city. Air traffic
uses three separate routes above the tower height band. Default limits are 40 cars and 12 ships;
`urban_transit.json` configures counts within 64/24 hard limits. The opt-in benchmark stress flag
uses those hard limits. The view has one actor and three mesh components, no per-vehicle actor,
physics body or replicated transform. Integer 20 Hz route phase lives in the pure core; the Unreal
layer interpolates and projects it onto the spherical ground. This is scheduled ambient transit,
not drivable traffic, passenger logistics, or authoritative collision/combat. It is suppressed in
the evacuated Cityfall mode. Existing security vehicles remain separate, authoritative combatants.

`Benchmark Voyager City.cmd` runs five isolated 1080p scenes, including the park and full traffic
budget, and records wall/game/render/GPU time, memory, draws, actors/components and vehicle count.
It preserves the expedition save. It is a repeatable local benchmark, not four-player or mid-range
hardware certification.

## D-061 — Persistent apartment tenancies and venue spending — 2026-09-22

A home building previously had hundreds of residents but only a generic room. Preserve each
resident's building index and identity, and give it a unique deterministic tenancy slot in that
building. Four slots share an apartment; eight apartments share a floor. Asterion's ten residential
buildings per service city now provide eighteen floors, with separate apartment portals, shared
cross corridors and the existing stairwell. Footprints are fitted inside the existing road,
foundation and entrance-apron bounds; role/index assignments and account ownership do not change.

The alternative of assigning every skyline room a new citizen would multiply the population and
break archive/economy assumptions. Skyline towers remain presentation/interior shells. The 54,000
existing residents inhabit the fifteen service cities, with the existing embodiment limits.
Apartment partitions, kitchens, bathrooms, beds and supported dining furniture are instanced and
join the existing building damage capture; no actor per apartment or object is created.

`PlanetaryCity` owns `homeSlot`, rental vacancy selection, money, needs and venue transactions.
The Unreal view derives the address and a four-entry household directory. Phone lines identify
city resident slots; this is an address directory, not a calling service or simulated telephone
network. Roommates retain separate accounts. Tenancy is not a property-title/deed market.
Embodied residents route through the front aisle, stairs, cross corridor and their assigned door.

Core save version 3 writes the slot. Version 2 is validated with its original hash before ordinal-
ordered slots are assigned to the saved building addresses. A fixture produced with a6048c5 tests
real v2 bytes after a rent transaction and simulation advancement. No outer expedition schema or
archive city key changes. Invalid saves remain transactional failures. Full homes reject rental
before charging; the existing initial population stays unchanged.

Entertainment consumes actual consumer-service stock using the same Purchase/Consume ledger
path as citizens. It pays the business and sales tax, lowers social pressure and creates waste.
Uncontrolled citizens choose a venue after work when social need and affordability justify it.
Food and water keep their existing stock/price/inventory flow. Washing is available at home
(subject to utilities) and at shops/civic facilities; it remains a coarse building-level service.

## D-062 — Capital metro uses reviewed seed-derived tunnel construction — 2026-09-22

The first transit slice is one 520 m line below the capital avenue, two edge stations and a
three-car shuttle. Stations have real descending stairs, platforms and map/phone markers.
The pure `MetroTransit.h` timetable uses integer 20 Hz phase, two ten-second dwells and two
28-second runs with bounded acceleration. This is not a planet-wide passenger simulation.

The existing excavation presenter supplies rock voids, collision cooking, lighting fallback,
streaming and replicated cells. `ConstructMetroSegment(index)` accepts only indices into a fixed
reviewed 121-cut plan; it has no arbitrary coordinate or client RPC input. Only authority may
construct it, on Asterion. Ordinary tools still reject edits on the protected city planet. Two
segments per 100 ms bound construction bursts. Seed-derived city infrastructure is excluded from
player excavation save deltas and rebuilt on return/load; other planets' dig records are unchanged.
Restore protection is retained, rather than trusting archived city cuts to bypass it.

One replicated actor has instanced station/train geometry, at most four rider references and
seven bounded lights. The server checks station position, dwell state, health and capacity before
boarding. Riders are carried in reserved standing positions; this slice does not support walking
between moving cars, train destruction, fares or autonomous citizen ridership. This follows the
foreground transport boundary already used by spacecraft; city economy and citizen decisions
remain in the core. A full network would need route scheduling and passenger demand in the core.

Rejected alternatives were teleport-only stations and disabling protected excavation globally.
Both obscure whether physical transit actually works. The solo audit walks the actual stairs,
boards, rides the whole line, exits and checks for rescue teleports and protected tool behavior.
The network audit uses one listen host and three remote processes issuing normal interaction RPCs.

Final visual validation found that ambient traffic lacked cooked instancing permutations in the
original Kestrel parents and security material instances. The authoring scripts now enable and
save those permutations; the packaged benchmark rejects that warning to catch regressions.


## D-063 – Excavation-safe scorch presentation and buried resource interaction – 2026-09-22

The remaining top-down black lid was independent of terrain collision: the vegetation presenter
replayed a solid black, noncolliding cylinder over each burn record at the original surface height.
Consequently collision probes could report an open hole while the player still saw a lid.
Scorch presentation now queries nearby authoritative excavation primitives before adding geometry.
A burn overlapping a cut retains its saved burn/vegetation state but omits its planar overlay.
The same predicate runs on streaming and save restoration. A tiled-disc alternative was rejected
after visual inspection because it left artificial black dots around a correct hole. A projected
material decal would allow shaped charred rims later; no new plugin or asset dependency is needed
for the current fix. Cost is bounded by the existing cells and burn records; no extra debris actors.

Each resource detail cell can generate a third, seed-derived deposit 5–20 m underground, within
the existing 80-resource cap. It is invisible and uncollectible until the authority's excavation
exposes its centre; presentation waits for the local terrain cook too. F scans mark buried deposits,
LMB excavates/mines and E performs a 4.5 m obstructable server trace to collect exposed ore once.
Random draws happen before harvested-slot rejection, keeping neighbouring deposits stable on
restream. The pre-existing bounded session harvest cache is not promoted to a new permanent
universe resource archive by this change.

A fixed eight-slot HUD routes number keys and mouse wheel through the existing server supply
commands. Empty/invalid slots cannot grant equipment; phone/conversation/map input retains
priority. Selecting cells and using them equips the sidearm and starts the existing reload path.
The UX audit inspects noncolliding scorch geometry, restores burn records, captures the hole
from outside above it, digs to a generated deposit, uses E, checks one reward, and tests hotbar
modal/invalid-selection/consumption/reload behavior. Its save slot is isolated.

## D-064 – Compact capital districts and bounded paired apartment lifts – 2026-09-22

Asterion's fifteen service districts now occupy a contiguous 5-by-3 capital region with 1.3 km
centre spacing. City keys, residents, building roles, apartment addresses, accounts and archives
are retained. This is a geometry/layout refresh, not deletion of the user's expedition. The
existing global 72-person embodiment budget can now concentrate in one city; it is still shared
across co-op viewpoints. Deferred citizen spawn completion preserves the initialized home pose.

Detailed high-rises (eight or more storeys and sufficient facade width) have two external lift
ports on each floor. Existing stairs and apartments remain intact. The settlement streamer
promotes at most four replicated lift pairs, one nearest pair per player, and retains occupied
pairs. Each pair uses instanced shafts, landing doors and cabins, with four passengers per car;
no per-floor actors. Distant skyline-only towers do not receive simulated households or lifts.

The pure integer 20 Hz LiftTransit journey defines acceleration and braking without Chaos.
Authority checks proximity, health, floor bounds, occupancy and who controls a car before
accepting call/selection/boarding commands. The first passenger selects a floor with the wheel;
E departs, then E exits on arrival. Remote passengers use the same character RPCs. Closed landing
doors have collision; idle cars open their own floor. Structural collapse trims shafts/doors to
surviving floors and returns riders to a surviving landing. Cabin motion is transient, like the
metro: no new save schema. Persistent residents/economy remain owned by LivingCitySim.

The pure regression checks monotonic/reversible bounded motion through 110-storey height ranges.
The engine audit rides both cars from street to floor 18 and back, calls the second car from above,
exits and resumes walking. The network audit uses one host and three independent clients. These
are foreground passenger elevators, not a building-wide NPC elevator scheduling simulation.

## D-065 — Citizen clips are posed as hinges, rolled on their soles and settled on the skinned mesh — 2026-09-23

The owner reported elbows bending 180 degrees the wrong way on walking humans, and wrong
death animations. Measured on the generated glTF, walking, running and talking flexed every
elbow backwards in every frame: the clip flexed the forearm about the upper arm's X axis
after the rest rotation from the bind A-pose had already turned that axis. The same
measurement found the walk to be a crouch (56 degrees of stance knee, pelvis 7-10 cm low),
planted feet sliding up to 8 mm a frame, arms a quarter cycle out of step, and a death that
toppled rigidly with the knees folding backwards, the shoes sliding and lifting 7 cm and the
hands left in the air. `Scripts/check_voyager_character_joints.py` reports 39 failures on
those clips.

The six procedural clips and their runtime contract stay: single-node playback, Walk and Run
phased from replicated gait distance at 124 and 210 cm a cycle, Death clamped at its end from
the replicated death time. What changes is how the clips are authored in
`Scripts/bootstrap_voyager_characters.py`:

- Every limb bone is posed by carrying its bind front along, so elbows and knees are hinges
  by construction: the elbow flexes towards the arm's front, the knee is two-bone IK with a
  pole. Measured roll is at most 5 degrees.
- The gait rolls the shoe's own sole (heel strike, foot flat, heel rise) about its lowest
  vertex while the ground carries that vertex back, then settles each planted shoe on the
  floor as skinned. The pelvis vaults over a walking leg and sinks into a running one, the
  run has a flight phase, the chest counter-rotates and the arms swing against the legs.
- Standing keeps the feet under the hips; hands curl; the aim reaches the carbine by arm IK.
- The collapse aims the pelvis through the floor and lifts the skinned body back onto it each
  frame, so hips, back or head land exactly; leg IK keeps shoes and calves grounded; heels
  peel up past 28 degrees of ankle bend.
- Police vest, badge and carbine ride the `spine02` bone, from the reference pose.

Alternatives. Motion capture or a marketplace pack would bring provenance and retargeting
work into a CC0-only pipeline for the same six clips. A runtime Animation Blueprint with
blend spaces and foot IK is the right next step for blending and speed-matched strides, but
it cannot be verified without the editor and would still play these clips. A ragdoll death
would let Chaos decide replicated presentation (R3, R7) where the design replicates one
death time.

Cost: authoring takes about 13 s for three variants instead of 7; the 30 finger tracks add
about 0.16 MB to each variant's buffer. Playback, bones and replication are unchanged; the
police gear is the same five components on a bone instead of the actor root.
`Scripts/check_voyager_character_geometry.py` now judges planted feet by the sole in contact
rather than the ankle, and exempts the run's flight frames from floor contact.

Fallback: the previous script and generated files in history restore the old clips; both
checkers identify the regression. Still open: blending between clips, per-citizen gait
variation, and finger motion within a clip. Evidence: `docs/phases/VOYAGER_CHARACTER_MOTION.md`.

## D-066 — Rubble comes to rest only on something, and falls when that goes — 2026-09-23

The owner reported destruction particles stuck in the air. Measured on a port of the shipped
presentation code (`Saved/ClaudeDebris` evidence, `docs/phases/VOYAGER_DEBRIS_REST.md`), four
different things left debris in the air:

- A blast that did not bring a storey down rested every one of its 90 fragments at the height
  of the opening: 5.4 m up for a blast on the second storey, 15 m for one near the roof.
- A collapse shower chose each fragment's rest height from where it started, not where it
  landed, and in a frame not turned with the building: 52 % of the fragments thrown past the
  walls lay at the ruin's roof height beside it.
- The lasting heap filled its volume at random, so 15-52 % of its concrete boxes, which carry
  collision, stood on nothing; on a slope the downhill spill floated further.
- A Chaos body froze after one slow frame with no look at what was under it, and nothing woke
  a frozen body when the storey, tree or heap under it went.

What changes, all presentation (R7); no record, rule or save changes:

- `FVoyagerRuinGround` states, without a query, where rubble lies around a building: the top
  of the storeys still standing inside its walls (or the floor of the storey something is
  already inside), the foundation apron, and the analytic ground beyond, the surface the
  city's roads are laid on. Every machine computes the same answer.
- Fragment showers are described in the building's own frame (`FVoyagerRubbleShower`, one
  multicast). A fragment falls to that surface under its current position, and where it first
  lands one line trace confirms what is really there: a hole in a slab or a drop lets it fall
  on, a kerb it sits on. It glances off the ruin's walls and off steps taller than 40 cm. A
  blast's masonry leaves along the opened face's normal instead of back into the rooms. When
  the ruin falls further, fragments on its old top fall with it. A long frame is flown in
  thirtieth-of-a-second steps, and anything still in flight after 8 s is laid on what a trace
  finds under it.
- The heap is stacked: each box drops on to a 40 cm height field of what is already there
  (standing storeys, apron, ground, openings through those floors, earlier boxes), rests on
  the highest point under its tilted bottom face, a little sunk in, and raises the field under
  its top face. Of three seeded places it takes the one furthest below a mound's profile. An
  older heap goes when the ruin falls further or a restore stands storeys back up.
- A body freezes only after staying still for `debris_rest_hold_seconds` (0.6 s) and only when
  a slimmer box swept down finds static geometry under it. A frozen body looks again every
  `debris_support_check_seconds` (1 s, phased) within the far range, and any damage to a
  building, any broken tree or fixture and any presented excavation wakes frozen bodies in
  its volume.

Alternatives. Collision on every fragment (Chaos or per-instance sweeps) would cost hundreds
of bodies or sweeps a frame for a cosmetic tier. A traced height field under the heap would
depend on each machine's streamed collision, and the heap is walked on. Keeping bodies
simulating instead of freezing them spends the physics budget the pool exists to protect.

Cost: about one landing trace per fragment, at most 48 a shower in a frame; one box sweep when
a body freezes and one per frozen body a second; the heap's height field is built once per heap.
The audit's collapse and blast present and emit times stay inside the frame's spike headroom.

Fallback: the previous presentation is in history; the audit's new checks
(`COLLAPSE_FRAGMENTS_REST_ON_SURFACES`, `BLAST_FRAGMENTS_REST_ON_SURFACES`,
`RESTING_DEBRIS_IS_SUPPORTED`, `FROZEN_DEBRIS_WAKES_WHEN_ITS_SUPPORT_FALLS`,
`WOKEN_DEBRIS_FALLS_WITH_THE_RUIN`, `RUBBLE_HEAP_BOXES_REST_ON_SUPPORT`) identify a regression.
Still open: fragments lying on a ruin top that a later opening holes stay for their 13 s; the
heap ignores neighbouring buildings and street furniture in its spill.

## D-067 — Digging and blasts leave the scatter around them standing; undermined crystals settle — 2026-09-24

The owner reported that every dig with the tool or blast from the ship "refreshes" the area:
stones, plants and minerals around it disappear and come back. Two record-change listeners did
exactly that:

- Vegetation answered every excavation change (`InvalidateRegion`, D-048 A1 S6) by dropping
  each cached and built cell whose centre lay within three quarters of a cell and 30 m of the
  change, for the amortised queue to rebuild two a tick. On the arrival planet a cell of trees,
  rocks and shrubs is 200 m wide and a ground-cover cell 50 m, so one 1.1 m dig tore down the
  scatter of every tree cell within about 180 m and every grass cell within about 67 m, and it
  streamed back over a second or two. A client heard each replicated change as its whole 200 m
  record cell, so there the area was wider still.
- A cut removed, without credit, every surface crystal whose centre lay within the cut radius
  plus 1.5 m of the cut centre: a dig 2 m beside a crystal deleted it although the hole never
  reached it, and a crater under it deleted it.

What changes. Records, saves, replication of records and the pure rules are unchanged; the
simulation stays deterministic.

- **In place.** An edit hides exactly the instances whose carve probe lies in what it newly
  carved: the probe `GeneratePlacements` already tests (50 cm under the analytic surface for a
  placement, 12 cm for a satellite tuft), recovered from the stored position, so a cell built
  later leaves out the same instances. Carved placements leave the obstacle cache with their
  trunk bodies and pending felled trunks; a felled trunk whose middle lies over carved ground is
  hidden and is no longer laid there; scorch discs the cut meets are removed by `AddScorchMark`'s
  own rule. No cell is torn down. A whole-record reset (a restore, an arriving system) still
  rebuilds every cell.
- **What changed, not the record cell.** The store tells listeners the bounds of the primitives
  a record newly holds (`NewPrimitiveBounds`): the cut, or a merge's cover, which the old cut
  bounds missed. The authority and replicas report the same thing.
- **Crystals settle.** A surface crystal is undermined only when the ground 4 cm under its
  footing is carved. It then drops along the local vertical to the first solid ground the
  records leave (10 cm steps, refined to 1 cm, sunk 6 cm), stays collectable and credits no
  one; only a crystal with nothing under it within 410 m is lost. The authority replicates its
  rest location; a resource cell rebuilt later places it at the same point from the records
  (the old rule skipped it). Buried crystals are unchanged. A merge's cover settles crystals too.

Alternatives. Rebuilding the dropped cells in the same frame hides the blink but costs a
placement pass and a HISM build per cell, several milliseconds each, for ten to twenty cells a
cut. Keeping crystal deletion but testing the footing would still lose every crystal under a
crater, which reads as a bug and takes away the reason to dig for them. Letting Chaos drop the
crystal would let physics decide where a collectable is (R7).

Cost. An edit tests the stored positions of the instances in cells within its reach (three
quarters of a cell and 15 m) with a box test first and a capsule test only inside the change;
the audit's 3 m crater beside 81 live cells, 7 of them reached, applied in 0.19 ms including
the store's own work. A settle marches at most 4,100 capsule tests against the primitives in a
column, once per undermined crystal.

Evidence ([VOYAGER_EXCAVATION.md](docs/phases/VOYAGER_EXCAVATION.md#scatter-kept-in-place-and-crystals-settle-d-067-2026-09-24)):
the excavation audit cuts a ship-bolt crater beside the explorer and, in the same frame, finds
every built cell the same build (`EDIT_REBUILDS_NO_VEGETATION_CELL`), all 7,969 instances
standing clear of it still standing (`SCATTER_BEYOND_CUT_STANDS`) and none standing in its
opening (`NOTHING_STANDS_IN_FRESH_CUT`); the peer never rebuilds a cell for an edit
(`REMOTE_EDITS_REBUILD_NO_CELL`); a crystal 2 m beside a dig stays put (`CRYSTAL_BESIDE_DIG_STAYS`)
and one with a crater under it drops 5.37 m onto the floor, collectable, crediting no one
(`CRYSTAL_UNDERMINED_SETTLES_NO_REWARD`, replacing `CRYSTAL_UNDERMINED_REMOVED_NO_REWARD`).

Fallback: the cell drop is in history. Still open: a hidden instance stays in its component
until the cell streams out; a trunk over a new hole vanishes rather than falling into it; a
settling crystal moves to the floor at once, with no fall; the terrain's forced LOD chain still
refines the ground around a newly targeted column (S4), which is a different, geometric change.

## D-068 — One connected Asterion capital, tall skyline and bounded crowd — 2026-09-25

The fifteen service districts occupied an obvious rectangular array surrounded by disconnected
skyline fabric. The user requested one larger irregular metropolis and an explicit Asterion reset.
Keep the existing district simulation/archive keys rather than merging economies or replacing the
population system. A shared spatial plan now places them asymmetrically across a roughly 6 km
capital, with eighteen curved links between existing road ends. Exterior reservation, road meshes
and navigation use the same curves. The sampled exclusion polylines are cached; coarse AABB rejection
avoids testing every segment for every skyline plot. Infrastructure meshes are tagged so the map
does not mistake road/sidewalk slabs for buildings. Road links are physical presentation and map
connections; they do not add cross-district citizen schedules or lane-based traffic routing.

The same seeded six-shape tower planner now permits 300-storey landmarks. Floors retain human
dimensions, height is biased toward shorter buildings, and cell/instance budgets stay bounded.
Coarse heights use the same band. Nearby tower promotion uses horizontal distance and the inverse
of actual podium/floor elevations, preventing high-floor demotion and out-of-range floor windows.
Ambient aircraft lanes clear the new skyline. The service-building structural limit remains 18
floors: silently raising it would break damage masks, breach coordinates and residential tenancy
addresses. Consequently kilometre skyline towers are NOT all simulated inhabited buildings; the
54,000 persistent people still have their real homes/jobs/accounts in the service districts.

The global embodied crowd is 144, shared between active cities/players. Only the nearest 48 receive
full-rate skeletal presentation and shadows; the next 48 use 15 Hz, the remainder approximately
7 Hz. Each peer ranks its own visual significance, while only authority spawns and advances NPCs.
Population remains data-only beyond embodiment range. This increases actor/memory cost; the render
benchmark now counts actual citizens and allows 28 seconds for street population to settle rather
than measuring a partially filled pool. It is still skeletal crowd LOD, not a VAT renderer.
The first benchmark exposed a 1.66 s streaming frame while several districts loaded furniture.
Asterion now enters detailed interior/prop presentation at 600 m and retains it to 900 m,
instead of 1.8/2.4 km. Distant exterior cores remain. This roughly halves street components in
the measured scene; individual cold detail builds still take about 0.7 s and need incremental
construction. Detail-build duration is now logged so that cost cannot hide inside core timings.

`-VoyagerResetAsterion` is an explicit host action, exposed by `Scripts/Play.ps1 -ResetAsterion`.
It first copies the original save bytes into a timestamped backup; failure refuses the reset. It
clears Asterion city archives and Asterion destruction only, resets the active city-resident bindings
and returns home. Items, cargo, upgrades, discoveries, other-system cities and other-world damage
remain. Excavation archives stay intact because an archive contains all planets of a system.
An additive serialized reset counter preserves compatibility; normal launches never reset saves.

Validation and measured costs: see the D-068 section in `docs/phases/VOYAGER_HOME_WORLD.md`.
Native regressions cover all district graph connections, plot clearance, all six tower shapes,
upper-floor selection, selective reset and save round-trip. Existing city network fixtures now
resolve remote cities through the canonical key mapping, including Asterion's relocated districts.
Fallback: restore the dated save backup and revert the spatial/crowd presentation change. No new
asset licenses or plugins are introduced.

## D-069 — Inhabited Asterion arcologies, not another decorative skyline (2026-09-25)

The former 18-storey service blocks looked miniature beside the exterior skyline. Expand
the existing 900 addressed buildings instead of adding a parallel city manager. Asterion
plots/rights of way scale by 2.5; canonical district/building IDs, business roles and household
addresses stay stable. Other planets retain their dimensions. Varied towers range from
24–256 storeys; the landmark reaches 1,228.8 m using ordinary 4.8 m floors. Curved exterior
ribs, balcony bands and walkable galleries at selected floors provide architectural relief.
Galleries have real side-wall portals and lose their deck when either supporting storey falls.

The pure structural model now has 256 storeys/four supports per storey. Breaches store
32-bit vertical centimetres in five packed words, with an explicit version and migration
from the four-word format. Schema 9 accepts old 72-support records and keeps them compact
until upper floors are damaged. Legacy glass masks remain restricted to their original
18 floors. Ten replication shards per city keep six worst-case records below 30 KB.
Chaos remains a bounded cosmetic debris pool; support loss and saved collapse are deterministic.

Detailed rooms/furniture are generated around up to four player floor windows; distant
storeys use coarse structural envelopes. Lift passengers prefetch the destination window
instead of rebuilding on every passed floor. Two existing cars support express travel and
Shift+wheel advances ten floors. This avoids thousands of new actors but whole-district
detail promotion still has measurable hitches; incremental per-building refresh remains work.

Ground floors zero/one stay detailed without upper-window churn. Refresh is deferred while
a player stands on a tagged stair ramp or half-storey landing, preserving the live movement
base during descent. Occupied ground-floor rooms retain detail at district edges.

This is not a claim of a million fully embodied residents. The city retains 54,000 persistent
residents and their existing lower-floor tenancies; upper-floor room programmes are not
all assigned households yet. The embodied cap is 240 with existing animation/update LOD.
Planetwide background towers remain a separate exterior representation and are not converted
to structural buildings in this slice. Original procedural façade shading supplies filtered
window detail; no marketplace assets or plugins were purchased. Reset retains the verified
backup flow and queues a normal save after initialization so the reset persists without F5.

Acceptance/evidence and remaining performance limits are recorded in the home-world phase
document and the arcology benchmark directory. Reverting the presentation plus restoring
the dated backup is the fallback; do not interpret old damaged support arrays as new heights.

## D-070 - Bound Asterion to a capital region (2026-12-15)

The giant buildings and viewer-relative towers made even a flight away from the
capital load city geometry. Lowering the resolution would leave the same instance,
physics and actor creation costs. Retire the global tower and shell presenters,
restore the 3-18 floor building plan and limit the active crowd to 72. Keep the
fifteen districts, their 900 buildings, residents and save codec. There is no
automatic reset. Damage above a restored roof has no corresponding visible floor
and old impacts may no longer line up with the smaller geometry.

Stream each district with separate entry and exit radii. During approach enable one
collision component per frame across the home region. Finish synchronously inside
440 m of the district centre or on a dedicated server. Keep the nearest loaded
district's detail during short climbs up to 825 m while directly overhead. This
spends memory on one visited district to avoid tearing it down and rebuilding
it on a quick return to street level. Build residential interiors
by floor near walkers using the same instanced meshes and damage capture as before.
Keep visited floors until district detail unload so physics and breakable instance
indices remain stable. The tradeoff is that exploring every apartment can still
accumulate a district's worth of furnishings. The cap reduces visible crowds, and
the smaller view distance makes district arrival visible from the air. If streaming
is revised again, retain the wilderness unload test and measure transition frames
separately from steady performance. The previous build and its matching save backup
are the fallback for investigating old structural damage.

## D-071 - Keep city history off the game thread during damage saves (2026-12-18)

A wall hit requests an expedition checkpoint. Prior to this change, background
encoding and disk writes still left a deep copy of retained cities and a second
pass over all packed city strings in Unreal's game-thread serializer. A 65 MB
fixture spent 109.879 ms in that serializer alone. Limiting debris would leave
this pause intact. Delaying checkpoints would widen the progress-loss window.

Keep the same checkpoint cadence, single writer, transaction boundary and
authoritative damage records. CityLife publishes immutable value snapshots and
replaces them on travel. Only the worker copies retained archives for encoding.
Schema 10 saves a small reflected object with a deferred count. The same writer
appends a VCA1 city block with bounded lengths and a CRC32 to the in-memory
buffer before issuing one slot write. Loading validates the block before
publishing any cities. A detected invalid payload disables writes for the session.
The game thread still serializes other fields, including building damage and
excavation. Manual save, travel and shutdown still wait for the ordered writer.

Old reflected city records remain readable. A schema 10 production save needs
this reader. Restore the matching pre-update backup before using an older build.
The large archive still costs CPU, memory and disk bandwidth on the worker.
The current approach avoids a second save file and its cross-file consistency
risks. See docs/benchmarks/destruction-20261218/README.md for measurements.

## D-072 - Give public breaks a place on the sidewalk (2026-12-19)

A full district could look empty once its commuters reached work. Adding more
actors would increase animation and replication cost without giving people a
reason to come back outside. LivingCitySim now staggers a 90-minute break by
identity within the existing nine-hour shift. A social goal with no building
represents a free walk. Shops and paid venues keep their arrival and payment
rules. Breaks can reduce paid time. Save layout and citizen identities stay
unchanged. Old snapshots pick up the new schedule at the next minute update.

The existing server citizen manager splits its budget of 72 across active
districts. Four leaf destinations connect to plaza sidewalks. Each resident has
a regular stall and a separate visiting slot. Returning to a district restores
the activity, without preserving the exact foot position. Pose playback varies
by identity. The renderer uses the existing animation clips and mesh instances.
This keeps the same path on AMD and NVIDIA hardware without another crowd plugin.

Ambient traffic follows the nearest settlement to each viewer. Integer timetable
offsets vary spacing and pace, with interpolation between 20 Hz samples. Cars
share the lane clock so the slowdown at a bend propagates through the queue.
These vehicles provide visual motion only. The server does not simulate traffic
collisions. Set the two vehicle counts in Content/CityData/urban_transit.json
to zero to turn ambient transit off. Leaving a district clears its instances.

## D-073 - Stream collision by flight path (2026-12-19)

A vertical launch crossed the distance cutoffs for interiors, static bodies,
then the entire settlement within a fraction of a second. Profiling in the
ship showed the worst frames near populated ground. Unreal creates or releases
all the Chaos bodies of an instanced component together. One component per
frame was still too coarse. Raising the global city radius would make a
low pass through the capital load several districts at once.

Keep at most one already detailed district under a climbing pilot within a
650 m lateral footprint up to 150 km. Use normal mesh distance culling and
the existing crowd and traffic rules. Keep the boulevard's static bodies while
directly above the capital. Crossing the city laterally or leaving the planet
still retires the district. Normal city slots take priority over retention.
For descent into a new city, start collision within 29 km over its footprint
and prepare furnishings within 20 km. Split large static instance groups
between buildings at about 400 instances, sharing materials and recording
the actual owning component for damage and hit tests. Stop after a 1.3 ms
slice between components. This is a soft limit since a single component must
finish. Approaches within 440 m, teleports into that range and dedicated
servers retain synchronous collision for safety.

The tradeoff is memory for a single return location and additional draw
calls. The continuous flight profile uses the existing ship controls and
records frame intervals without screenshot or resource queries during flight.
The original scene teleport test remains separate. The simulation, city
geometry, breach keys and save format are unchanged. For comparison use
af7370a with the flight recorder alone. Measurements and commands are in
[the flight report](docs/benchmarks/orbit-20261219/README.md).

## D-074 - Rebuild the capital on the existing addresses (2026-12-19)

Asterion repeated the same roof and floor perimeter across a flat plain.
Replacing the grid would invalidate addresses and archived damage. A separate
skyline mesh would diverge from the colliding and destructible buildings.

Use the district seed, plot index and role to choose one of six profiles.
Setbacks remove depth from the rear of each successive slab, wall and upper
workspace. Residences retain both rows of rooms, stairs and lift aisle.
Keep the floor count, structural model and building keys. Old breaches retain
their coordinates and may miss a receding wall. Other planets retain the old shell.

A local terrain cut runs from 308 to 536 metres from the capital centre.
The mesh, excavation and flight share the same height function. Four connectors
hold the original radial elevation over solid ice. Outbound routes leave the
boulevard so they never intersect a bridge rail. Existing district limits and
streaming distances still apply. Household effects use non-colliding instances
on the existing near-floor furnishing path with no new per-item actors or ticks.

Run Home and CityPlan automation and Scripts/Test-VoyagerHome.ps1 with
-Packaged -Render for terrain, addresses, apartment, bridge collision,
screenshots, district unloading and the isolated save round trip.

## D-075 - Curved districts and household interactions (2026-12-19)

The old grid coupled plot identity to physical location. Preserving that coupling
would keep the square skyline. Reassigning IDs would invalidate leases and jobs.
Asterion now maps the existing 60 addresses to 12, 20 and 28 plots on three
curved streets. Other planets keep the old layout. The seed, household slots,
building roles and structural records survive. Localized hits can appear in a
different place because the building dimensions and surroundings have changed.

The road builder, map, patrol paths, walking graph and cars sample the same
contours. There are still 324 pedestrian nodes per district. The radial terrain
height changes around the capital only. The ship pad and metro mouths stay
level. The Cityfall arena retains its cell count and uses five-metre cells to
cover the new footprint. This trades some routing precision for a fixed cost.

Furniture is indexed by mesh and instance when a nearby floor is furnished.
The host traces the first visible object and checks the apartment and floor.
LivingCitySim checks tenancy, supplies and utilities. It chooses household
goals for embodied residents, checks their arrival and applies the same
transaction as the player. Distant citizens retain coarse routines. Existing
phone commands remain available. No new per-prop actor, replicated inventory,
or persistent fixture field is needed. Only the resulting needs, stock, waste,
activity and sequence are saved through existing citizen deltas.

Validate with the Home and CityPlan tests, the packaged home audit (including
the kitchen tap and resident arrivals), lifts, metro, and the 1080p high-traffic
flight profile. Run Scripts/Run-CI.ps1 -Quick for sim and replay checks.

## D-076 - Household animation and furniture contact (2026-12-19)

The former player suit has no articulating joints. A local camera cut shows a
clothed explorer using the existing citizen skeleton while the original capsule
stays in the clear aisle. The session temporarily suppresses first-person tools.
This keeps the movement component and the return position stable on all floors.
The pose can be offset from the gameplay capsule during the action. There is no
ladder animation or mattress physics.

The worker accepts or rejects the household transaction before the host starts
an action. The host replicates the fixture, frame and server times on the existing
pawn or citizen. Local sampling handles joint motion and breathing. The host ends
a bed session through the Wake command. A save preserves needs and activity.
Camera, prop and clip phase are transient. A resident resumes the normal schedule
after the action or a disturbance.

Nearby residents use one existing skeletal mesh. At most one additional cosmetic
mesh per participant holds the drink, snack or eye mask. Beyond 44 metres NPCs
retain their ordinary crowd animation. Apartment details share instanced batches
and furniture surfaces fade their grain and weave with distance.

Run the geometry and joint checks, the standalone simulation tests and
Scripts/Test-VoyagerHome.ps1 -Packaged -Render. The latter traces furniture in
the owned unit, spends supplies, observes a resident and restores the player view.
Compare the high quality 1080p traffic benchmark on the same machine.

## D-077 - Frame pacing in the Windows game (2026-12-19)

A packaged 1080p run with a 60 Hz cap produced recurring 29 to 31 ms frames
even in orbit with short game, render and GPU busy times. Both the previous
and current apartments exhibited the same pattern. Raising the frame cap
would change the test and waste power. Spinning through the wait would keep
a CPU busy. Changing global Windows timer settings could affect other apps.

The packaged Windows game uses Unreal's IMaxTickRateHandlerModule to wait on
a private high-resolution one-shot timer until the requested frame deadline.
The engine retains control of elapsed time, the frame cap and simulation steps.
The wait is marked idle for CPU accounting. The handler returns control to
Unreal if another handler is present at startup, the timer is unavailable,
the requested rate lies outside 30 to 240 Hz, or the frame is already late.
Editor, commandlet, dedicated server and NullRHI runs keep their existing path.
Use -RiftDefaultWait to compare with the default engine wait on Windows.

Verify with the packaged production benchmark and flight profile, both
using -HomeBase -TrafficStress -Quality 2. Compare elapsed frame percentiles,
including the park transition, and time each scene for ten seconds.

On the RX 7900 XT at 1080p with 88 ambient vehicles, the installed build
before this change recorded 475 street and 473 interior frames in ten seconds.
The park transition peaked at 51.29 ms. With the timer, both ten-second
samples produced 590 frames, p95 was 17.73 ms and 17.89 ms respectively,
and the park transition peaked at 37.04 ms. Boosted ascent, descent and
near-ground flight peaked at 24.43 ms over 2,096 frames. These timings
measure reference scenes on one PC. They exclude the separate animation
walkthrough and give no performance guarantee on other systems.

## D-078 - Interior lift wells and damage (2026-12-19)

The nearest-tower presenter owned the old external shafts, so switching
towers removed the shaft walls and doors. Its height clip also stripped
intact roof caps. Increasing the number of active lift actors would cost
more and leave the facade dependent on network relevance.

Asterion's settlement shell now owns the two internal wells, slab cutouts,
continuous roof, stair partitions and closed landing doors. Captured parts
use the building's existing breakage and collision batches. Only the active
landing swaps its two leaves for cabin doors while occupied. A single
scene transform per moving car carries the finish batches, controls and
riders. The four-pair cap remains. Residential detail follows a rider's
destination so express trips skip furnishing intermediate storeys.

The host checks saved breach spheres against each guide envelope when
damage changes. The configured failure radius is in CityData/destruction.json.
Glass damage is excluded. A failed car releases passengers at the nearest
remaining level and goes out of service. The other car and stairs remain
independent. This uses existing structural deltas without a save migration.
Cars have no independent free-fall simulation. Physical debris comes from
the existing bounded structural damage system. Additional shell instances
trade some initial district build and collision cost for stable geometry
and no per-frame shaft reconstruction.

Use Test-VoyagerLifts.ps1 -Packaged -Render for the two-car ride, frame
samples, roof, cross aisle, damage and presenter reload. Use
Test-VoyagerLiftsNetwork.ps1 -Packaged for the shared four-player trip.

## D-079 - Moving ship interior (2026-12-19)

The original 7.4 m scout used a solid loft with no continuous aisle. The
player now uses a 16.8 m survey hull. Patrols and corsairs retain their
existing Kestrel meshes and LODs. The survey ship uses three procedural
batches for the hull, gear and cabin with the existing ship materials.
Cabin details and two short-range unshadowed lights are visible to the
pilot in interior modes. Flight instruments update at about 7 Hz.

Walking uses a bounded ship-local first-person position and an oriented
body clearance check against the lockers, partition, seat and consoles.
The pilot keeps possession of the flight pawn. Ship-local movement avoids
moving-base corrections and planet-scale velocity drift. This is a solo
interior per pilot. It does not model networked passengers or loose cargo.
Local movement contributes zero steering and thrust to the ordinary flight
input stream. Cruise continues, and manual flight keeps its ordinary
coasting and braking rules. The server validates boarding and uses one
of two fixed sight origins for weapons. No client world-space aim origin
is accepted. Switching view leaves the trip, flight epoch and save format
unchanged. The deck viewpoint is transient.

Use Scripts/Test-VoyagerDeck.ps1 -Packaged -Render for a boarding,
launch and transfer walkthrough. The same test accepts -Seed 700001
for the Asterion plaza. Test-VoyagerProduction.ps1 -Packaged verifies
landing and disembarkation independently.

## D-080 - Fleet berths, recall and hillside landings (2026-12-19)

A ship left behind after recovery could strand an explorer. Large flat hulls also
rejected graded ground because the relief test mixed slope with roughness.

* Reuse each pilot's flight pawn. L tests a bounded spiral of landing sites and
  moves that pawn to a verified site. No extra ship spawns on recall. Keep the
  refusal path if collision has not streamed or the exit is unsafe.
* Fit a plane to nine quantized support heights in the simulation. Check residual
  relief, local slope, intact terrain, the tilted hull sweep and upright exit
  separately. Use the actual fore/aft extent for the longer Odyssey. This lets the
  hull settle on a hillside without permitting cliff landings.
* Cut the hangar in the radial terrain field at a fixed site on Asterion Prime.
  A shared replicated actor drives the roof from server time. Static detailing is
  instanced. Guided vertical departure holds the ship until the roof clears.
  Reserved docking and a plaza transfer avoid autonomous approaches through city
  traffic. Transfers are instant. There is no simulated ferry route.
* The host model is an additive save field with the survey ship as the legacy
  default. Ownership and bay availability are session state. The game does not
  persist every parked ship's transform or the roof animation. Each pilot uses
  the local deck from D-079. The city worker applies rest and washing to the
  existing resident. Cooking uses the inventory recipe.

Run Scripts/Test-VoyagerHangar.ps1 -Packaged -Render for a save-isolated walkthrough.
The script checks recovery, fleet selection, roof collision, cabin use, launch,
return, model serialization, navigation keys and a hillside exit. Use
Scripts/Test-VoyagerProduction.ps1 -Packaged for unrelated landing seeds.

## D-081 - Traversable wormholes (2026-12-19)

B previously flew to a destructive survey anomaly. The new request replaces
that encounter with interstellar travel. H remains the sequential route, and
Home remains a way back from space.

* Use the existing anomaly centres and radii. The first B command ends 2.9
  mouth radii from the centre and faces the sphere. The final leg is opt-in.
  B within 3.3 radii guides the ship through. Manual flight works from any
  side. Crossing takes the shared expedition to the linked system.
* The host submits accepted local flight segments in integer metres to
  `livingcity/world/Wormhole.h`. This avoids trigger overlaps, half-second
  damage polling and false jumps across a teleport. A tangent or outward
  crossing does not trigger travel. A fixed stride coprime with the positive
  31-bit seed count avoids short cycles and needs no saved portal registry.
* Reuse replicated flight waypoints and the system transition. A replicated
  flag selects a 2.8 second lens effect. The existing arrival path places each
  pilot in a separate orbit slot, leaves ship damage intact, omits the initial
  pirate wave and queues an autosave after the city service refreshes.
  Manual H travel retains its previous rules. No save schema changes.
* The first two-player test rebuilt 698 full-detail patches using a crew
  member's old surface position. For orbital arrivals, build the 30 root
  faces first and let normal streaming refine them from the new ship views.
  During wormhole transit each peer prepares one set of root mesh data on a
  worker. A late peer can generate the 30 faces synchronously. Surface starts
  still install collision before spawning. The host prepares one inactive
  city district per service update during transit and finishes any remaining
  work at handoff. No destination simulation thread runs before the switch.
  After visitor transfer, a bounded worker job owns and compresses the
  retired cities. Autosaves retry until the snapshot is ready. Blocking
  saves and subsequent system changes join it before reading archives.
  This retains one extra set of cities briefly to keep compression off
  the arrival frame without changing the save schema.
* A single back-facing sphere uses a project shader to sample two procedural
  skies and bend apparent light paths. Its cost scales with projected size.
  No second world, scene captures, dynamic lights or per-star actors are
  required. This trades an exact view into a live second system for a preview
  with the destination's seed and first biome. The shader and its provenance
  live under Art/Cosmos.
* Run Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -FromOrbit -Seed 700001
  for screenshots and shared flight checks. The -WormholeOnly option skips
  weather fixtures. Use -Packaged -WormholeOnly -Network -Seed 42 to verify
  both system changes on a second local game process.

## D-082 - Prepare orbital arrivals during wormhole travel (2026-12-19)

D-081 moved terrain generation onto a worker. Uploading every root face,
rebuilding ocean geometry, and removing a passenger's ground collision
still stalled actual frames. Extending the transition alone would move
the pause to a later frame.

* Keep one sky, the native atmosphere, sun, skylight and postprocess
  components alive. Reposition and resize each planet's cloud and limb
  meshes. Reassign two ocean shells by biome, since a seeded permutation
  has at most two wet worlds. Preserve the 450 m sea depth, surface
  collision rules, planet centres and deterministic terrain.
* The worker owns plain mesh data. During the existing 2.8 s crossing the
  game thread stages up to two of the 30 root patches per world tick.
  Local controllers hide these renderable, collision-free components until
  the authoritative seed changes. This allows early GPU uploads. The price
  is temporary memory for one additional set of coarse meshes. A peer that
  misses preparation builds only the missing faces on arrival. Initial ground
  spawns still build collision synchronously.
* A committed crossing freezes walking passengers. Their cameras see the
  same lens while the old district, terrain and foliage retire in batches.
  Keep the old planet silhouettes until the switch. The authoritative seed,
  save pipeline, crew, fuel and damage rules are unchanged. A brief orbital
  view guard prevents old client pawn coordinates from requesting ground
  detail before the new ships replicate.
* With every observer in orbit, stream siblings together by level. In the
  previous distance-first order, completing one missing sibling could make
  several levels of child meshes visible at once. Keep distance-first
  priorities whenever anyone needs ground collision.
* An original direction-based sky replaces 1,200 individual star instances.
  A planet-local orbital cloud layer fades against native volume clouds.
  This bounds the cost of distant clouds without rendering a second system.
  These are visual models. Neither changes simulation or resource spawning.

The [arrival benchmark](docs/benchmarks/wormhole-20261219/README.md) records
the transition and first three seconds in orbit separately from screenshot
runs. The test also checks ocean assignment, atmosphere placement, save
contents and co-op travel.

## D-083 - Connect the two wormhole mouths (2026-12-19)

The outgoing sphere used a different sky and invented planet positions. The
player could arrive in orbit but turning around revealed no route home.
Keeping two full simulations and rendering a second scene into a texture
would duplicate streaming work during the most sensitive frame.

* Keep the existing seed stride and add its modular inverse operation by
  subtraction. Each system has an outer mouth and the previous system's
  matching orbital mouth. No travel history or save migration is required.
  The host validates inward motion against both spheres and replicates the
  direction of the crossing. Ordinary cruise plans avoid the mouths.
* Forward flight arrives facing away from the orbital mouth, 2.2 throat
  radii from its centre. Reverse flight exits facing the original system
  from its observation point. Both directions prepare terrain and city
  archives for the selected seed. The existing resume rule still starts a
  new session on the saved planet, which can be the nearest world to the
  outer mouth. Arrival in continuous play stays in space.
* Share one direction-based star and galaxy field between the sky and the
  lens. Approximate a zero-redshift spherical throat using the proper
  radial coordinate and two elliptic integrals. Bound work with four
  duplication steps and filter the critical curve at pixel scale.
  Five sphere intersections use the far system's actual planet centres,
  radii, seeds and biomes. Surface details are an orbital approximation.
  Ships, live weather and residents are absent from the preview.
* The pilot keeps the flight camera. As the destination takes over, reuse
  the departing projection for 0.48 seconds and fade it into the detailed
  terrain. This costs a temporary translucent pass. The existing world
  builder can still finish any missing coarse patches on arrival. Dedicated
  servers perform no lens rendering.

Use `Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -WormholeOnly -Seed 700001 -RoundTrip`
for the turn-in-place route. Add `-GuideReturn -NoCapture` to time a guided
round trip. Repeat with `-Network -NoCapture` to check a second process.
The default run still covers two successive forward links. See the
[paired flight measurements](docs/benchmarks/paired-wormholes-20261219/README.md).

## D-084 - Share wilderness geometry and separate ambient wildlife (2026-12-20)

The former low-relief terrain and broad exclusion around the capital made land
outside settlements feel empty. A visual-only height displacement would have
separated the surface from collision, excavation, plants and landing.

- Keep one radial height function in VoyagerData and VoyagerRelief. It combines
  warped folds, erosion, benches and a seed-derived local watershed. A soft limit
  inside 2,220 m protects flight and excavation bounds. Preserve grading around
  city and outpost anchors. A thread-local cache holds one region per planet and
  invalidates on system changes, including when an orbit is prepared in parallel.
- Keep the hard seabed for terrain queries. Flight uses the higher of that floor
  and sea level. Water prevents landing. Ocean meshes concentrate vertices under
  the viewer and reuse up to three shells across systems. Waves are optical and
  do not modify vehicle simulation. The new shell allocation uses fewer triangles
  across three seas than the previous pair of uniform spheres.
- Retain the shared 24-animal ground limit and authority checks for hunting. A
  client draws at most 20 flyers and 20 swimmers in one two-section procedural
  mesh at up to 30 Hz. Position, seed and server time select their paths. Skipping
  those draws leaves gameplay unchanged. A pair of world-owned instance batches
  displays 19 ash puffs and 32 cinders only near the active crater. No replicated
  bodies, per-particle actors, damage events or changes to Chaos authority.
- The terrain signature changes. Preserve absolute excavation records using the
  existing archive policy. Reprojecting edits against a new surface could shear
  tunnels across chunk boundaries. Old remote cuts and resource positions may
  change relative to the surface. No expedition save format changes.
- If assets are unavailable the existing terrain fallback remains, and the vent
  can omit its two visual batches. The wilderness audit checks the shared height
  contract, habitat boundaries, movement, sea-level flight and landing rejection.
  Timing runs omit screenshots and measure warm frame intervals per scene.

## D-085 - Add a fourth berth without renumbering the fleet (2026-12-20)

Peregrine occupies the fourth slot in the existing hangar. Keep the saved
model byte and the identifiers for Kestrel, Odyssey and Swift. A single berth
table supplies the names and offsets. Invalid saved IDs still select Kestrel.

The interceptor shares the flight controller, helm, procedural material batches
and landing envelope. Its narrower aisle and collision proxies follow the
new body. Both authority and prediction apply steering gain after clamping.
A separate pawn type would duplicate boarding and network handling. The
tradeoff is one additional stocked ship and two exhaust components. Hull,
cabin and gear are batched once per spawn, with no per-panel physics.

## D-086 - Predict aerobatics and confirm guided weapons on the server (2026-12-20)

Normal cruise speeds cross a close encounter in a fraction of a second. When
corsairs approach, Peregrine uses a lower thrust envelope until it disengages
or the pilot boosts. Separate entry and exit distances prevent rapid switching.
The server selects the envelope and checks movement credit. A client records
its predicted envelope for replay. The flight snapshot carries the maneuver
basis, elapsed time, recovery and kind. Rolls and loops advance along an
analytic path at the existing flight cadence with terrain and city sweeps.
A camera-only spin would not dodge fixed beams.

The server samples hostile contacts at up to 20 Hz on an airborne interceptor.
A wider retention cone reduces jitter. Lock, cooldown and combat range are
owner-only. Launch requests can name the expected contact but the server
validates it again. A short-lived seeker sweeps the flight segments and replicates
a double-precision position and normalized heading to nearby clients. A single
direct hit uses normal damage, reward and law handling. One launcher on a
five-second cycle bounds active projectiles at the shipped 3.5-second lifetime.
No inventory or persistent schema change is needed.

The existing flight and weapon tuning loaders use bounded defaults if data
is unavailable. See `Content/CityData/peregrine_flight.json` and
`Content/CityData/explorer_gear.json`. Since the movement packet changed, all
co-op pilots must run the same build.

## D-087 - Share a missile warning slot and steer in the pilot's frame (2026-12-20)

Independent corsair launch timers could give one pilot several overlapping
locks with no clear response. Each ship's existing rack now holds one threat.
The server checks range, angle and unobstructed sight, staggers attackers and
spaces launches against the same pilot by at least five seconds. Each corsair
reloads for twelve seconds. The other attackers can still charge their beams.
The owner receives the warning and cooldown. Nearby peers see the seeker and
a cosmetic flare burst. One reusable mesh batch draws the twelve sparks.

The server steers a diverted seeker toward an analytic decoy. Rolls break
guidance and leave the projectile on its current heading. Both paths still
sweep for impacts. A change of flight or pilot invalidates the shot. This
reuses the existing projectile and damage code and bounds guidance work.
Tuning falls back to the defaults in VoyagerGear if explorer_gear.json is
unavailable. Threats are transient. Co-op pilots need matching builds.

Planet-relative yaw reversed steering upside down and lost authority in a
vertical climb. Both pilot views now use the same local quaternion rotations
on client and host. Gravity and lift retain the planet normal. Horizon assist
fades to zero at orbital altitude. The ship converts the project's LookUp
axis once, including for walking and free look, and clears queued deltas
when changing views. The deck audit checks both directions after each switch.

## D-088 - Excavate a continuous flight corridor through Vesper Hollow (2026-12-20)

An asteroid with a vaulted interior and open ends cannot be expressed by a
single height per surface normal. Adding a sixth planet would also change
existing planet, terrain and archive addressing. A separate interior level
would interrupt the player's flight and remove the view through the far gate.

Use one fixed, roughly 3.2 km landmark in the Asterion system. The existing
world streams its procedural crust, 1 km port and skyline in successive
updates at 110, 42 and 27 km, releasing them beyond 135 km. The host uses the
nearest pilot or explorer. The shell and crystal caves cook their collision
asynchronously. The player has kilometres of approach time before the surface.
Reuse the cruise planner to reach the west approach, then sweep the actual hull
under guidance or manual control. An obstruction hands control back to the
pilot. Local up and a level landing apron apply only near the station.
Prediction holds the last guidance waypoint until the host releases the helm.
A loopback client offered landing 1.35 m before the host had finished the
descent. Requiring host confirmation avoids losing the first interaction.

The city shares instanced geometry by mesh, finish and collision. Twenty
nearby pedestrian slots provide ambient street life. Towers have exterior
geometry only. No planetary homes, payroll or police records are allocated.
Market purchases and scan rewards go through the server and existing player
inventory. Reserve discovery IDs -700001 through -700003 for the station and
two grottoes. The expedition retains those deltas without changing its schema.
The visit launcher places the player outside the gate on each visit. Normal
planet starts and other systems do not need the landmark loaded.

## D-089 - Give Lumen Reach its own addresses in the existing city simulation (2026-12-21)

**Problem.** The 44 towers in D-088 were solid scenery. The market figures
had no jobs, inventories or homes. A second city worker would split player
accounts, while copying the capital's full actor set into the cavern would
pay for residents and rooms the player cannot see.

**Decision.** Append district 15 to the Asterion system only. The archive
stores it at (5, 0) using the existing three-site stride. This is a save
address, never a sixth terrain planet. Old saves generate the missing district
from the system seed. The surface reset retains the orbital archive. A launch
shortcut that changes systems restores the departure ledger before transferring
visitors. Other star systems keep 15 districts.

A single tower plan supplies the shell, lift stops, dwelling addresses, guide,
furniture and simulation layout. Each lobby has an employer address from 0
through 43. The corresponding residence is 100 plus that index. Going upstairs
ends work and prevents purchases from the apartment. The simulation owns
household positions, wages, stock, spending, needs and sleep. Explicit home
floor counts participate in generation and save validation. Unspecified counts
preserve earlier hashes, schedules and assignments. The core distributes
tenancies across real floors, keeping four tenant slots per apartment. It rejects
a full building before charging rent. Staggered shifts prevent all staff at a
single counter arriving or leaving together.

**Costs and limits.** The host adds 3,600 records, four reserved for visitors.
The local crowd uses at most 20 skeletal mesh components. At most 64 selected
records are sent to a visitor's controller twice per second. Jobs and household
assignments come from the simulation. Local movement, service rounds and
furniture poses are presentation. Long commutes, floor changes and offscreen
transactions remain abstract. The orbital figures do not have the planetary
actor conversation or combat interfaces.

The skyline and entrances stay in the station batch. A nearby player requests
one pair of lifts, a lobby and at most one apartment floor. Players sharing a
floor share its instanced furniture. During a trip, stream the selected
destination and skip intermediate floors. Only the server confirms arrival
before offering exit. Local static floors contribute collision but do not
become replicated moving bases. An obstructed landing leaves the passenger
in the car for a retry. The simulation and save data survive eviction.

**Checks.** The simulation suite covers all 690 residential floors, sparse
assignments, payroll, sleep, replay and failed leases. The packaged Hollow
audits check entrances, apartment access, a real counter purchase, a rejected
upstairs purchase, a shift, home use, paired lift travel, bounded streaming,
the orbital archive and two-player boarding and exit. See VOYAGER.md for
controls, test commands and the distinction between the outdoor mineral stalls
and the indoor city economy.

## D-090 - Anchor hull finishes to aircraft coordinates (2026-12-21)

The shared Kestrel panel texture drew regular dark rectangles. The procedural
decks picked a new UV axis from each quad's first edge, so those lines broke at
every seam. The main engine cylinders also reflected light as individual facets.

Keep the existing spawn-time procedural mesh batches. Loft the pressure shells
and wings over shared sections, smooth across those sections and preserve hard
edges at material lips. Derive normals from the taper of the engine rings,
including the inward returns. Lay out UVs in local centimetres for the upper
surface, flanks, unwrapped engines and a denser boarding door. Reserve neutral
areas for the lining and underside. This keeps the marks fixed when the pilot
rolls, when the world origin changes and when faces are subdivided.

Each model binds one set of three 1024-square maps to the existing painted
sections of its hull. Selecting the projections once as the mesh is built keeps
three samples per lit surface. Per-pixel triplanar projection would multiply
the texture lookups, and separate decals would add components and submissions.
The material limits excess exposure gain on the painted layer so a bright
wing against dark space retains its markings. This is per view and leaves the
world lighting, cabin instruments and translucent glass alone.
The tradeoff is that moving a wing or extending a hull requires checking the
artwork placement against the new dimensions. Missing plates log a warning and
fall back as a unit to neutral Kestrel finishes. Landing gear, small autonomous
craft and cabin components use the common 512-square set. No new flight,
replication, collision or save state is involved.

The packaged hangar test checks the actual bound assets and every exterior
triangle, then captures all four berths. See `Art/Ships/PROVENANCE.md` for
reproduction and `Scripts/Test-VoyagerHangar.ps1 -Packaged -Render -FleetOnly`
for a short visual pass.

In the Win64 Development package the survey hull variants use 3,698 triangles
each in nine sections (ten for Odyssey). Peregrine uses 3,256 triangles in
nine sections. These counts exclude the cabin and retractable landing gear.
On the local RX 7900 XT the 1080p, 60 FPS capped dogfight audit at seed 700001
sampled 370 frames per run. The previous build averaged 58.75 FPS with 17.332 ms
p95 and the revised build averaged 58.77 FPS with 17.295 ms p95. This checks for
a regression in one encounter. It does not establish uncapped GPU cost or
performance on other hardware.

## D-091 - Share an instrument atlas across each pilot station (2026-12-21)

The four aircraft shared a console with independent world text components.
Angling the panels for each seat would have broken the old fixed click regions.
Each screen and key now has one ship-local plane for drawing, hit testing and
atlas coordinates. The pilot ray must intersect the front of the actual key.
Each airframe has a separate layout. The panel displays read the same local
flight state, missile rack and replicated inventory used by the HUD.

A single 1536 × 384 RGBA8 render target serves all nine faces in one mesh
section (18 triangles). It costs 2.25 MiB of raw color storage per visited
ship before RHI overhead. A scene capture for each gauge would repeat world
rendering. Separate widget components would multiply targets and input paths.
Only entering a local interior allocates this target. Updates run at most
every 0.14 s in flight and 0.35 s when parked, with immediate redraws for
control feedback. Leaving the deck hides and pauses the panel. Retaining it
until the ship is destroyed avoids repeated allocations on camera changes.
The HUD and keyboard bindings still work if the material is unavailable.

The ship mesh batches include the cabin fittings. Four shared pairs of
512-square surface and normal maps use different tints for each model.
The original materials remain available if the cabin pack is incomplete.
No extra simulated actors, replicated display state or save fields are
needed. Page and brightness are local preferences. Map, chase, target and
cruise reuse the existing commands. The server rejects target changes
during cruise because the route has already been computed.

`Test-VoyagerHangar.ps1 -Packaged -Render -HelmOnly` exercises every model,
including misses, click and interact paths, brightness and page pixels.
`Test-VoyagerDeck.ps1 -Packaged -Render` checks that the speed digits change
from parked to cruise. GPU readbacks occur outside the timed ascent.

The Win64 Development test on the RX 7900 XT at 1080p with a 60 FPS cap
measured the same 745-frame ascent on seed 1. Elapsed time between the same
log markers was 12.682 s on 57e90cf (58.745 FPS) and 12.685 s with the live
instruments (58.731 FPS). The latter run measured 17.891 ms p95 and 21.227 ms
maximum between frames. There are no per-frame samples from the old build.
This capped run checks for a substantial slowdown on the test PC. It does
not establish uncapped GPU cost or performance on other PCs.

On hangar seed 700001 Kestrel, Odyssey, Swift and Peregrine have 4,966,
7,216, 4,282 and 3,638 cabin triangles respectively, in 9, 10, 9 and 8
material sections. These counts exclude the single instrument section.

## D-092 - Use the mineral host rock as the mining target (2026-12-21)

The old decorative cones extended beyond the only collider. Changing a
deposit's visible height also changed where a miner would aim relative to the
fixed excavation anchor. We kept the D-067 anchor at 120 cm and offset a
single collision mesh to the footing. A separate cosmetic stream seeded from
the cell and slot selects a shape, size, heading and tint. The host sends
the 16-bit seed with initial replication. Mining, save keys, reward amounts
and the placement stream are unchanged.

The world loads the four meshes once during play. Keeping references off
the class default object also lets the offline editor rebuild the material
without trying to delete rooted expression objects. The meshes share a
lit material. Fault masks and normal detail give
mineral seams relief without spawning shards or running a geological noise
shader per pixel. Each rock uses one section with 1,848, 440 or 120 triangles.
The custom shapes share the same set of faults, so repetitions can still be
seen. If a shape fails to load, reuse the first valid host.
[Ore source and rebuild](Art/Nature/Ore/PROVENANCE.md).

Buried ore retains its original survey location on the server. Once that
point has been excavated, the existing vertical probe settles the deposit
onto solid ground. Further cuts use its new footing. The client waits for a
clear probe 20 cm above that footing before showing the mesh. Rebuilding a
cell needs only the existing seed, excavation records and harvested keys.
Surface nodes do not poll. Hidden deposits use the existing 350 m network
radius so nearby clients can scan them before they have collision. The UX
test checks contact against the presented pit floor and exercises both
extraction and close collection.

## D-093 - Bake the farthest tree silhouettes offline (2026-12-21)

The last broadleaf and conifer tiers still used 2,700 and 2,480 triangles
per tree. Reducing forest density would leave gaps. Baking a single profile
would lose the crown when viewed from a spacecraft. The new fourth tier
uses three vertical profiles and one horizontal crown with alpha coverage
preserved through the mip chain. Each species adds one 512-square atlas.
A tree at this tier uses eight triangles in one section. Edge-on views fade.
The approximation loses individual leaf movement and some depth, and
masked pixels still cost GPU time. The three existing geometry levels remain
available by adjusting the screen-size threshold or removing the last tier.

The two species switch at 0.048 projected screen size under default LOD
scaling. Instancing, streaming radii, trunk bodies and vegetation IDs stay
unchanged. Rendered realism audits check the cooked section, material,
threshold and triangle count. Headless runs check loaded material slots
and available mesh metadata. The wilderness survey includes a ship-height
view of the same stand of trees as the ground survey.

One pair of packaged 1920 by 1080 runs on system 700001 measured meadow
p95 frame times of 8.236 ms before and 7.834 ms after, with 2,951 trees and
19,200 grass instances loaded in both runs. Inlet changed from 7.268 to
7.220 ms and Mycelium from 5.983 to 6.134 ms. These short samples include
the ore change and normal run-to-run variance. They cannot isolate GPU
cost or predict a frame rate on another machine.

## D-094 - Share seeded groves between ground and flight (2026-12-21)

D-093 reduced the cost of drawing a tree at distance. At 850 m above
the ground, the last local cells still disappeared. Enlarging those cells
would also generate detailed shrubs, rocks and breakable state well beyond
their useful range. A separate random canopy would move the clearings.

The existing vegetation stream now adds oak, fir and hazel stands in the
unused upper slots of each level 13 cell. Legacy candidate locations and
keys keep their original random sequence. A separate random stream per
new slot lets the flight view sample the same trees in any order. Climate,
shelter, slope, altitude and exclusion zones apply to both. Meadow grass
shares the existing clump budget. Trunk collision stays capped at 64 per
view. New debris IDs follow the existing primitive IDs, so falling trees
keep their own meshes and do not inherit pooled lamp colours.

Each flight cell covers 16 local canopy cells and samples up to 50 slots
in each. The 44-cell cap gives a worst case of 35,200 eight-triangle
silhouettes, with at most two mesh batches per cell. Wider crowns stand
in for adjacent trees. These are a visual approximation. Sparse stands
can thin out at the transition. The flight layer has no physics, shadows
or navigation. Four outstanding jobs sample immutable geometry, with
at most two installations and four retirements per vegetation tick.
The game thread applies current excavation and breakage records and
discards obsolete results. A system change drops the futures without
waiting on them. No new save data or replication is required.

The new cards fade in between 430 and 690 m and fade out between 1.53
and 2.1 km of viewing distance. Cell limits, surface curvature and terrain
can shorten that range. On foot only the local stream runs. Missing
distant meshes skip their own batches, leaving local trees intact. For a
lower flight budget reduce the number of sampled slots or the cell cap.
The projected tree silhouettes are baked offline. See the woodland and
understory provenance notes under `Art/Nature`.

The packaged wilderness survey on seed 700001 loaded 10,650 local trees
at the 320 m view, up from 2,951 at the same site. The high pass had
5,260 distant trees, including 869 inside the camera frustum beyond
650 m horizontally, with no local grass or collision bodies. In the
headless run, the vegetation tick on the game thread took 0.96 ms at
p95 during the 320 m pass and 0.16 ms at p95 during the 1.15 km pass.
These include cell changes and exclude worker, renderer and GPU time.
Software rendering verified the distant silhouettes. Hardware rendering
timed out even on the previous build, so a comparable 1080p frame-time
measurement remains unavailable.

## D-095 - Bound forest landing work and isolate a Radeon queue workaround (2026-12-22)

Two DX12 crash reports from UnrealEditor running the game on an RX 7900 XT
with internal driver 32.0.32031.5009 included compute queue timeouts. One
occurred while opening the map. The Windows watchdog also recorded events
outside the game. After the intervening reboot, even the old game could
render. These observations support a targeted mitigation and do not identify
a single cause. The crash log showed ample free video memory.

* When Windows reports a single active display adapter matching both values
  in `[Riftbound.D3D12]`, Voyager launch scripts pass Unreal's
  `-DisableAsyncCompute` before device creation. If detection fails or is
  ambiguous, start normally. At game module startup check the actual RHI,
  adapter and driver and set `r.RDG.AsyncCompute=0` on a match. This also
  covers a direct executable launch from that point onward. The in-game
  check alone cannot change earlier device initialization. Standard editing,
  commandlets and dedicated servers do not apply this profile.
* Serializing render graph compute gives up GPU overlap. It keeps render
  passes, shadow settings, resolution and forest assets. A global DX11
  fallback would affect unrelated cards. Use `Scripts/Play.ps1 -DefaultQueues`
  to compare. No Windows timeout, system clock or driver settings change.
* Unreal reapplies a zero frame limit when setting quality. Reapply the
  project's existing limit in interactive play when the saved limit is zero,
  preserving explicit console limits. The uncapped flight audit measures
  throughput separately from the paced run.
* Reuse the excavation queue for ordinary near-ground collision cooking.
  Allow two pending cooks, install oldest ready results first and check
  elapsed time after each upload. Keep the parent until its children are
  ready. Startup retains synchronous ground. A stalled cook gets one
  synchronous rebuild after five seconds, at most one per frame. On failure
  release the slot, log the key and keep the parent until the tile retires.
* Separate view selection (120 ms) from servicing foliage (30 ms). Each
  service can install one local and one distant cell. Start the bounded
  trunk collision ring on a slow final descent. Retire distant crowns over
  several frames at touchdown. Keep the original cell caps, grove samples
  and fade distances. Reuse per-thread site directions during grove sampling
  and avoid building a city sweep exclusion list in empty wilderness.

At 5120×1440 a diagnostic GPU profile measured 7.16 ms for clouds and
2.38 ms for atmosphere during the low pass. Skipping empty cloud regions
and switching cloud shaders did not improve throughput. Instead High uses
Unreal's sky view lookup at 768×416 with 8–128 sample settings. This reuses
radiance between nearby sky directions. It can soften fine angular detail.
The larger table limits that risk. Opaque aerial perspective remains per
pixel. Cloud sample counts, shadow settings and the atmosphere's transition
to ray marching in space are unchanged. To compare the sky integration,
set `r.SkyAtmosphere.FastSkyLUT 0`.

[Flight measurements and reproduction](docs/benchmarks/forest-flight-20261222/README.md)
cover movement, landing and the transition to walking.

## D-096 - Regional coats, articulated land fauna and native understory (2026-12-22)

**Problem.** A common body assembled from rigid parts, a single collapse
and repeated grass made different climates hard to distinguish at ground
level. Additional replicated body parts or a physics simulation for every
animal would increase concurrency costs and make loot depend on presentation.

**Choice.** Keep the existing Voyager wildlife manager, replicated animal
identity and pose, habitat exclusions and server-side inventory grant.
The original five species retain their IDs. Each climate has a second native
species, weighted by elevation and seed. Speeds, threat distance, health and
loot live in `Content/CityData/wildlife.json`. Malformed data emits an error
and uses conservative grazer defaults. No new expedition fields are required.

One section per animal blends joint transforms over a rest surface. Nearby
animals add one translucent section under the feet, chest and head to give
soft ground contact when individual shadows are too small. Feet use a two-link solve and distance-based gait. The server samples
slope after a metre of movement. Torso and head queries stay independent of
rendering. Lethal hits supply a time, direction and initial speed. Each viewer
evaluates the fall locally. A harvested animal finishes the same pose. A late
viewer can go straight to rest. Ambient flyers and swimmers share two sections
and have no server inventory, health or hit queries.

**Costs and limits.** The mesh upload and CPU skinning cost increase with
nearby animals. The shared 24-body cap still includes carcasses. The local
target rises from 12 to 16 for solo exploration. Change tessellation at
32/39 m with hysteresis and reduce animation updates at range. Settled bodies
skip deformation except for a single close-up promotion. Sampling the grade
cannot reproduce the contours of every rock or excavated ledge. A slope
approximation avoids extra per-leg collision queries.

The five native plants replace a fraction of eligible ground placements,
using a separate hash to preserve other placements and breakable IDs. They
share a color/roughness atlas and a normal map, three authored mesh LODs and
existing instanced cells. Missing native meshes fall back to the ground
cover already chosen. No individual plant ticks or replicated plant actors.

**Check.** `Scripts/Test-VoyagerFauna.ps1` covers ten poses at each stage of
the death sequence, early and late one-time harvests and five plant portraits on
seed 42. Use `-Headless` for the mesh and inventory checks alone. The packaged
hunt network, wilderness and forest flight runs exercise the normal population,
server authority, habitat bounds and performance.

## D-097 - Skyline Rush in the existing manual flight path (2026-12-23)

**Problem.** A short flight over a planet offers little feedback on precise
piloting. Fixed race tracks in a separate map would bypass the player's own
ship, terrain, cargo and progression. Triggers on replicated gate actors
would add streaming work and could skip crossings at low frame rates.

**Decision.** The pilot requests a run. The host samples the local flight
floor across each leg and applies a climb envelope and settlement clearance.
The five routes, tolerances, time, throttle caps and reward range live in
`Content/CityData/skyline_rush.json`. The flight controller applies the same
forward speed limits on the predicting pilot and host while armed or racing.
They keep a drop into a valley from making the next gate impossible to see
in time. Other flight and on-foot reload keep their existing controls.

`lc::rush` interpolates forward plane crossings in local integer centimetres
and game milliseconds. Only the host feeds authoritative positions or grants
minerals. Once a completion is consumed, the next sample cannot pay again.
A flight epoch change, cruise or leaving the pilot seat cancels the course.
The pilot receives a compact owner-only view on events and draws batched
instrument overlays. No gate actors, physics overlaps or per-frame timer RPCs.
A tagged host save field holds one best score per visited race planet. Earlier
saves start empty. Live runs and guest records are transient.

**Limits.** Courses can adapt to different headings on one planet, so records
compare scores across routes, not identical time trials. The clearance samples
describe a corridor and cannot guarantee safety against every individual prop.
An excessive starting slope rejects the route and suggests changing heading.
The planner tries up to three pairs of offset headings if a ridge forces
the first gate too high. Quick start points at the chosen gate. A two-second
throttle grace period after the finish lets the pilot release boost before
the regular altitude-dependent limits return. If the settings fail validation,
flight remains available.

**Checks.** `Scripts/Test-VoyagerRush.ps1 -QuickStart` exercises the launcher
path, abort and retry, eight crossings, reward and save readback. Use
`-NoCaptures` for frame measurements without screenshot readback, or
`-Headless -Planet 0` through `4` for individual route checks. `-Boost`
tests the faster envelope. `Scripts/Test-VoyagerRushNetwork.ps1` exercises
a guest on a listen server, including score replication, owner isolation,
abort without cargo and reset. The audits use separate profiles.

**Packaged check, 2026-12-23.** All five routes in system 700001 completed
under automated steering. Cinder Line at the audit start on planet 1 required
a 24-degree diversion. Canopy Run with boost crossed eight cores in 12.457 s
and the save read back 3,600 points and 100 minerals. On the RX 7900 XT and
Ryzen 7 7800X3D, a separate Canopy Run at normal throttle with
`-QuickStart -NoCaptures`, High, 1600 x 900, audio disabled and a 60 FPS cap
measured 58.9 FPS over 1,462 flight frames, 18.6 ms p95 and 21.1 ms worst.
This measures wall time between game frames, including cockpit instruments
and world streaming. It excludes warmup, screenshot stalls and save readback.
The two-peer loopback check covers one gate and abort, not a full co-op race.

## D-098 - Ember Bastion and Eos airspace (2026-12-23)

**Problem.** Eos c has a volcanic landscape and a standard orbital arrival
but no organized surface threat. Repurposing police would require an active
crime, implicate ordinary citizens and let wanted decay clear the encounter.
Scattering permanent towers around a sphere would also add idle work.

**Decision.** Keep system 700001, planet 1, existing seeds and save addresses.
Put three batteries with two human guards each on the protected north
landing plateau below the existing cruise destination. Reserve the sites
from foliage, mineral and wildlife placement. Leave a safe recovery clearing.
One atmospheric interceptor can reuse a free corsair slot in remote airspace.
It uses the existing gun telegraph and terrain constraint. Orbital corsairs
still operate when the outpost falls.

An Eos Cinder Line regression showed the old 100 m race start could
leave a stationary pilot exposed to three salvos while arming a course.
An occupied approach now requires altitude or distance to arm a race.
The Eos flight fixture starts 100 m above the gun envelope with the
garrison active. Racing does not suppress damage or sight tests.

The host streams the nine slots once for all pilots, entering at 2.6 km
and retiring at 3.2 km. The view uses double-precision positions, one
articulated mesh assembly per gun section and existing animated guard rigs.
Only occupied sites incur AI, visibility and collision work. Ship collision
sweeps the nearby towers. The normal landing footprint rejects blocked sites.
At the bastion, the flight envelope reduces manual thrust near the weapons.
Tuning, site offsets and ranges are in `Content/CityData/ember_bastion.json`.

`lc::bastion` decides 20 Hz fire cadence, pursuit, loss of contact and
one-time defeat rewards. The host supplies range, sight tests and movement.
A shot goes to the position observed when charging started. Moving out of
its path, hiding behind solid cover, landing or leaving range can prevent a
hit. Only an authoritative impact changes player or structure health. Hits
on a hostile unit do not route through civilian crime reporting.

**Tradeoffs.** Nine defeat bits in a tagged save field and game state
survive streaming and system travel. Older saves default to an intact base.
Survivors recover when unloaded. Cleared towers leave cover and no target.
The encounter is shared, while the pilot or explorer credited with each
defeat receives the minerals. Guest cargo follows existing session rules.
The site is hand positioned. It does not simulate occupation of every
square kilometre. Invalid settings disable spawning and log an error.

**Regression checks.** `Scripts/Test-VoyagerBastion.ps1` drives a ship
through a lock, withdrawal and counterattack. It disembarks the pilot
beside a guard, fires the sidearm, and reads back a partial save. It then
applies direct damage to the remaining slots and checks the final save and
duplicate rewards. A second process reopens the same profile and
checks three inactive wrecks, no guards and the expected cargo. Add `-NoCaptures` for the frame sample without screenshots
or `-Headless -Sortie` for the Peregrine seeker and wilderness intercept.
`Scripts/Test-VoyagerBastionNetwork.ps1` exercises a guest attacking a tower
on a listen server. Each run uses disposable profiles.

**Local verification.** UE 5.8.2 Windows Development on the RX 7900 XT.
At 1600 x 900, High, 60 FPS cap, sound off, the scripted combat interval
without screenshots sampled 642 frames at 58.9 FPS, p95 18.8 ms and
maximum 21.6 ms. With six screenshot requests the run averaged 55.1 FPS
and the slowest frame took 216.3 ms. Timings cover the exchange and
disembarkation at fixed test positions, excluding initial streaming,
load and the forced final save. Both runs restored three wrecks and
207 minerals in a new process. The Eos quick-start slalom completed
all eight gates in the headless test.

## D-099 - Resolve human hits against the animated pose (2026-12-23)

A single interaction capsule counted shots through empty space. Full physics assets on every pedestrian would add a persistent cost and let the outcome vary with the local physics scene. Keep interaction collision intact. For a weapon ray, stop at the first solid blocker, reject distant candidates, then intersect the remaining posed capsules in millimetres using the engine-free BodyTrace code. The host chooses the nearest region. Meshless servers use reference joint offsets. This is pose sampling at the server's current time. It does not rewind client poses or intersect individual skin triangles.

The pure Trauma rules accept the region, remaining HP, weapon power and prior removal mask. Damage and time windows are tuned in Content/CityData/trauma.json. A lethal hit reaches the existing law, payout and persistence paths once. Subsequent impacts can update the mask for twelve seconds. Save files retain the original death and encounter records. Wounds, shell effects and body poses expire without enlarging the save. The network sends the impact and cumulative mask, so a client that misses an intermediate update can still hide the correct limbs.

Presentation varies the existing grounded fall by incoming direction, body region, elapsed server time, obstacle clearance and blast force. Detached pieces use local radial gravity and collision sweeps. No cosmetic trajectory controls damage. The limits per active world are 192 droplets, 160 stains, 12 bleeding points and 20 detached pieces with matching wound caps. Reduced or disabled effects are a local choice. The weapon view uses the existing procedural geometry utilities. Scripts/bake_voyager_fragments.py derives 15 rigid sections from the original three glTF characters. Each section uses the hit character’s material slots. A local timer and an owner-only hit event drive the suit indicator without streaming bone state. No new plugins or downloaded assets are required.

Play Firefight starts a fresh solo session on the same Eos patrol route with a dedicated user directory and save slot. Test-VoyagerFirefight checks the start. Test-VoyagerTrauma exercises the sidearm, cover-aware traces, posed limbs, follow-up shots, explosive bolt, ammo, rewards and save readback. Use -NoCaptures for frame times. Test-VoyagerTraumaNetwork uses a listen server and guest.

Packaged Windows checks on the RX 7900 XT and Ryzen 7 7800X3D used 1600 × 900 High, D3D12, capped at 60 FPS. Each no-capture precision run sampled 594 frames in the same Eos encounter. Full effects averaged 58.98 FPS with an 18.67 ms p95 and 21.77 ms maximum. Reduced effects averaged 58.90 FPS and disabled effects averaged 58.90 FPS. The 644-frame mixed Bastion route without captures averaged 58.8 FPS with an 18.6 ms p95 and 28.2 ms maximum. Its separate screenshot run reached 216 ms. These are short elapsed-frame samples on one PC. They do not establish a GPU budget or crowded-city performance.

## D-100 - Local Chaos falls and authoritative wound timers (2026-12-23)

The imported humanoid physics assets have separate spine and leg islands. Animation alone did not transfer a shot's momentum to the body or react to the ground. Build and cache a transient physics asset per shipped skeleton from its reference pose. Sixteen capsules and fifteen limited joints connect the pelvis, torso, head, hands and feet. A struck part receives an off-centre impulse, a sever passes momentum to the remaining joint and a delayed death loses balance without a second projectile. A fatal blast sends the whole rig outward and upward. An effective blast of at least 95 damage can also sever extremities. Lower lethal damage can launch the body intact. The existing blast multicast can wake nearby bodies using their local positions and a static occlusion check.

Only the mesh detaches. The authoritative actor, city records and rewards never follow the solver. Physics-only shapes block static scenery and use gravity along the local down direction. Prioritize live and interactive targets before cosmetic follow-up rays, and exclude corpses from ship aiming. Clients can disagree on final poses. Late arrivals, remote characters, unsupported rigs and saturation fall back to the existing animation. Headless dedicated servers skip presentation.

Use a per-world cap of eight active or sleeping rigs, adjustable locally from zero to twelve. Enter within 115 m, retire beyond 145 m. Bodies at rest stop animation and physics blending. Check for removal of their support at a low rate and recycle resting slots before declining a new fall. These jobs hold weak references and never create an actor per limb. No downloaded assets or additional plugins.

The simulation library defines a single bounded bleeding state per wounded human. Settings live in Content/CityData/trauma.json. A server timer runs only during blood loss and submits each pulse through normal damage handling. Keep the last shooter's weak controller reference for attribution. A pulse cannot create a second wound, repeat assault reports or pay twice. Compare city health snapshots with the worker's processed input ID to reject stale health while allowing subsequent healing. An overloaded city queue flushes and retries a health change. Normal saves retain the existing health, death, clearance and reward records. Active wound timers and physics poses are transient across reload and system transitions.

Use Scripts/Test-VoyagerBleed.ps1 for single and stacked wounds, Test-VoyagerTraumaNetwork.ps1 -Bleed for remote attribution and Test-VoyagerTrauma.ps1 for motion, cover and reward checks. The -Stress variant launches eight mixed rigs simultaneously on Eos, checks a ninth fallback and reapplies a shockwave after settling. The -NoCaptures variant measures the ordinary sidearm and explosive encounter without synchronous screenshot writes.

Packaged Windows, D3D12 on the Ryzen 7 7800X3D and Radeon RX 7900 XT, 1600 x 900 High capped at 60 FPS. With full effects and no screenshot writes the 594-frame combat run averaged 58.93 FPS, p95 18.47 ms, maximum 21.04 ms. The animation-only control on the same route averaged 58.92 FPS, p95 18.40 ms, maximum 22.12 ms. The separate 684-frame stress run with all three models averaged 58.89 FPS, p95 17.94 ms, maximum 20.20 ms. All eight active bodies slept, woke on a second shockwave and slept again. These short wall-clock samples characterize this encounter on this PC only. The loopback test observed two guest torso rounds, health below 22 before death, one clearance bit, two cells used and 12 minerals awarded to the guest.

## D-101 - Surviving limb hits, retreat and first aid (2026-12-23)

A limp and a brief fire interruption made the hit location difficult to read. Reuse the existing replicated trauma record, officer and resident route updates, finite bleed component and skeletal meshes. Do not let a live Chaos body choose where the NPC moves. The simulation library in Injury.h selects fall, crawl, retreat, treatment, rest and recovery using elapsed server ticks and the response settings in CityData/trauma.json. A new wound interrupts treatment. Completed pressure cancels remaining pulses without awarding health, currency or a kill. Repeated hits can leave too little time to stop serious bleeding.

At impact, score a finite set of short, floor-supported escape segments around the incoming direction. Prefer cover that actually blocks a static trace from the recorded origin. Sweep the route again as the actor moves. No knowledge of the shooter's subsequent location is required. In the open an NPC retreats and attempts aid in place. This is local avoidance, not long-range pathfinding. A disarmed human cannot fire while the actor remains embodied. Existing weapon components animate locally and retire after fifteen seconds with a world limit of sixteen drops. These have no pickup, collision, damage or network authority. Disarm, evasion and treatment remain encounter state. The existing save format retains its normal health and death records.

Wound motion is sampled on the game thread before the skeletal component publishes the pose. Both the render mesh and posed sidearm hit tests see the same lowered bones. A server without a skeleton approximates the prone profile. The component retains normal crowd LOD. Use Test-VoyagerInjury.ps1 with and without -NoCaptures for the two live patrols and a temporary cover panel. Test-VoyagerTraumaNetwork.ps1 -Injury exercises the same guard across two hits on a listen host and a remote player. Test-VoyagerBleed.ps1 contrasts treated and stacked wounds.

Packaged D3D12 on a Ryzen 7 7800X3D and Radeon RX 7900 XT at 1600 x 900 High, capped at 60 FPS with full effects and no screenshots. The new two-patrol test measured 898 frames at 58.88 FPS, p95 17.98 ms and maximum 20.24 ms. The first patrol crawled 75.6 cm before applying pressure and recovered at 57 HP. A ray at 138 cm passed over the prone guard and a lower ray hit the chest. The second guard moved 239.7 cm behind the test panel and stopped bleeding at 64 HP. The released rifle settled 3.7 cm above ground. These are controlled local tests of the Eos patrols. The separate 684-frame Chaos stress case reached the eight-body limit, used a fallback, reactivated all eight and settled again at 58.90 FPS, p95 17.86 ms and maximum 20.09 ms.

For comparison with D-100, three runs of the same 594-frame combat route averaged 58.93, 58.90 and 58.93 FPS. Their p95 times were 18.56, 18.52 and 18.25 ms, with worst frames of 26.23, 23.74 and 20.98 ms. Average throughput held on this capped route. Maximum frame times varied and exceeded the earlier sample on two runs. The local listen host and guest agreed on 57 HP after the leg hit and 30 HP after the arm hit, two cells consumed, no reward and no subsequent rifle fire. A separate stacked wound test awarded a single fatality to the guest. No four-player load test was performed.

## D-102 - Recoverable patrol carbines and tougher human opponents (2026-12-23)

D-101 used a local fifteen-second rifle toss. The rifle is now a contested weapon, so only the authority can decide its location and who gets it. The existing wound snapshot carries a floor point and release time. No separate pickup actors, rigid bodies, replicated trajectories or client inventory arguments are needed. An armed human's first arm wound or death releases one weapon, including delayed deaths. A dead or wounded owner who already lost it cannot create a second reward. Rifles are encounter state. A drop ends at pickup, owner despawn or the 45-second expiry, whichever comes first. Corpses of patrols and police normally retire after 15 seconds. At most 16 rifles remain loose per world. An over-budget release retires the oldest without awarding anything.

The bounded drop list also serves the proximity prompt. The server checks the player's active pawn, distance, inventory and unobstructed sight again at interaction. A single inventory update grants the carbine once and fills as many of the 18 cells as fit. A full pack with the rifle already owned leaves the drop available. Pickup consumes the entire weapon. Two interactions cannot draw twice. Local motion uses the owner's equipment and a short analytical toss to the server's floor point. Recovery attaches the original component again. A second hit interrupts recovery. Surviving owners get a single six-second attempt after five seconds at cover. They retrace the retreat toward their release point, checking supporting ground and sweeping for obstacles, and must get within 95 cm with an unobstructed reach. There is no long-distance route search. If the return is blocked the owner remains unarmed. A player can still claim an abandoned weapon.

The last element of the existing inventory array stores zero or one carbine. A shorter save fills the new element with zero. The host saves collected gear through the normal expedition path. Firefight still uses a disposable profile. The weapon shares the sidearm magazine and energy cells to prevent refill by switching. Each primary shot consumes a single cell. Its long barrel, grip, hand and illuminated counter use the existing local mesh builder and are cached after first equip. The carbine cannot launch the sidearm's explosive bolt.

The health and hit-zone rules live in ember_bastion.json and trauma.json. Patrols have 125 HP, officers 140 HP. City residents retain the established 100-point record and scale incoming combat damage to the equivalent of 125 HP. Blood loss uses the original record units. Head hits use a 4.2 multiplier and direct damage cannot exceed current health. Salvage rules are in CityData/salvage.json and the engine-independent claim decision is in livingcity/world/Salvage.h. Pickup tests exercise both orders of same-tick contention. Test-VoyagerSalvage.ps1 checks a return, a contested pickup, subsequent shots and a fresh process reload. Test-VoyagerTraumaNetwork.ps1 -Salvage checks the remote guest's normal interaction requests and the host inventory.

Measured with the Windows D3D12 package, 7800X3D and RX 7900 XT, 1600 x 900 High, 60 FPS cap, full effects and screenshot writes disabled. The 1,737-frame salvage encounter averaged 58.57 FPS, p95 19.03 ms and maximum 27.75 ms. The owner retreated 5.06 m from the dropped gun, then recovered within 95 cm after 10.14 s. Blocking it with a solid test panel prevented collection. The player took the second drop and fired three carbine rounds. Reloading after a second pickup and restarting preserved the correct one rifle and 151 cells. A guest's two same-frame interaction requests granted one rifle and 18 cells to that guest only. The 894-frame injury route averaged 58.56 FPS, p95 18.87 ms and maximum 25.27 ms, compared with D-101's 58.88 FPS, 17.98 and 20.24 ms. The updated 610-frame combat route now needs an extra leg shot. It averaged 58.64 FPS, p95 19.14 ms and maximum 28.47 ms. These short capped samples do not establish a sustained 60 FPS on other maps or machines.

## D-103 - Armed stance, shared weapon profiles and local fire maneuvers (2026-12-23)

The patrol's animation treated a charging shot as the whole fight. Every cooldown therefore returned the guard to a resting pose. A separate combat-ready flag now drives the upper body until the threat is lost. The same chest attachment stays with the gun through aiming, movement and a support-hand reload. Injury, treatment, a physical drop or death takes priority. The tracer can follow the rendered muzzle while the server uses stable geometry for damage.

The existing unit slot or citizen ordinal determines the carried weapon. New inventory IDs follow the original supplies and carbine, so older saves keep their original indices and zero-fill the new slots. Each profile in `CityData/arsenal.json` supplies weapon-specific ranges, timing, scatter, hit values and drop yield. The existing host-validated interaction awards only the available weapon and cells. Repeated claims see a retired drop. A player shares one 24-cell magazine, and switching weapons preserves both reload and shot recovery. A shotgun sends one input and spends once. The server traces a fixed spread and groups hits on the same body region or structure.

`Arsenal.h` resolves magazine deadlines and movement decisions on a 20 Hz clock. A confirmed shot prompts a bounded local search. Alternating patrol sides, floor probes, capsule sweeps and a visibility test favor flanking angles during cooldown and obstructed positions during reload. If no safe lane exists the shooter stays put. After a sheltered reload the shooter retraces the segment and needs fresh sight before firing. This trades squad-wide path planning for short safe maneuvers. Officers keep their warning period and wanted-level checks. Drones and anti-air emplacements retain their own fire rules.

No projectile actor per pellet or weapon actor per NPC. The route, ammunition and candidate geometry remain server-local. Only stance, movement, reload deadline and the necessary loadout identity need replication. The gun uses original procedural geometry and the project's existing materials, skeletons and animations. The fixed candidate limit and existing actor relevance bound the extra work.

The scripted tests use a planted aim window for remote precision hits. Aiming at the guest's delayed view of a strafing guard in the earlier cooldown test missed on the host. Active strafes now publish each 20 Hz movement sample with less client smoothing. Hits are still tested against the server's current pose. No historical rewind is performed. The free-flight blast check now sweeps for a clear path before firing because the new baffles can stop a launched body after about a metre. It only changes the observer's angle and retains the original movement thresholds.

Windows D3D12 package on the RX 7900 XT and 7800X3D, 1600 x 900 High, 60 FPS cap, full effects, screenshot writes disabled. These are short isolated runs. The arsenal route includes a test obstacle to guarantee a cover opportunity, five patrol discharges, four unique pickups, player firing and save readback. On the final run the guard moved 5.64 m laterally, remained armed across 256 cooldown frames, took cover during a 2.25 s observed reload and returned to fire.

| Route | Frames | Average FPS | p95 ms | Worst ms | D-102 FPS |
| --- | ---: | ---: | ---: | ---: | ---: |
| Arsenal | 1128 | 58.74 | 18.38 | 21.99 | New |
| Weapon recovery | 1735 | 58.73 | 18.19 | 20.02 | 58.57 |
| Injury | 897 | 58.77 | 18.06 | 21.43 | 58.56 |
| Precision combat | 610 | 58.78 | 18.78 | 26.49 | 58.64 |
| Eight active ragdolls | 682 | 58.73 | 18.06 | 19.20 | — |

The guest and listen host agreed on the shotgun pickup including 12 cells after duplicate requests. The host's pack stayed unchanged. The original precision, bleeding, carbine pickup and injury network tests passed on loopback. Local checks also covered Firefight startup, all three effects levels, police, crime, survival, Bastion clearance and save reload.

## D-104 - Local citizen questions and the explorer body (2026-12-23)

Residents needed to answer questions about real places, while the explorer needed
a body visible to both the local player and crewmates. The development machine
runs Unreal 5.8.2 and a Radeon RX 7900 XT. [NVIDIA's ACE downloads](https://developer.nvidia.com/ace-for-games)
list older engine builds for their Unreal plugins. The [full Game Agent SDK](https://github.com/NVIDIA/game-agent-sdk#requirements)
targets Ampere or later and CUDA. No engine downgrade, remote inference or CUDA
runtime is required by the game.

RiftboundACE is a project plugin. It compiles the unmodified Apache-licensed CPU
BM25 implementation from NVIDIA Game Agent SDK into an isolated Unreal module.
See Plugins/RiftboundACE/ThirdParty/GameAgentSDK/ORIGIN.md for revision and scope.
The adapter indexes 19 authored English question topics once per process. Only
the local submit path tokenizes input, bounded at 160 characters. Short pronoun
questions also have explicit rules because stop-word removal can discard the
whole question. No free text reaches the network, logs or a language model.
A zero score has an explicit fallback. Retrieval can confuse ambiguous wording.
A request for a personal fact reads the same city view used by the resident.
Only service requests inspect nearby doors, bounded by one district's 60 plots.
The server still enforces topic range, life state, distance, cooldown and line
of sight. Questions cannot execute actions. The three original shortcuts remain.
Ollama can rephrase greetings asynchronously. The game cancels pending
rephrasing on follow-up, exit and timeout. Questions work with Ollama disabled.

The explorer uses the existing character mesh component with the project's
humanoid rig, plus procedural gear bound to the chest and head. Remote players
reuse weapon, movement and thrust data and receive one reload deadline per
reload. There is no replicated camera or per-bone stream. The local shoulder
view costs one radius sweep and at most one convergence trace per active frame.
First-person aiming, compressed camera clearance and home fixtures override it.
Collision and actions still originate from the capsule and eye position.
The shoulder preference resets when a new on-foot pawn is created.

Nearby citizens add procedural gaze, listening and syllable-like jaw motion
to existing clips within 14 m in the closest crowd tier. Wounds, alarm,
household actions and weapons take priority. These rigs have no eyelid controls.
The mouth timing follows reply length. This is text dialogue without Audio2Face,
voice synthesis or microphone capture. The airborne explorer holds an existing
stride pose. The active animation budget excludes the hidden local body in
ordinary first person and skips gear creation on a dedicated server.

Regression coverage lives in Scripts/Test-VoyagerPresence.ps1, the client
question exchange in Scripts/Test-VoyagerCityNetwork.ps1 and the optional
model and fallback checks in Scripts/Test-VoyagerRealism.ps1 -AI.

**Local verification.** UE 5.8.2 editor and Win64 Development built. The packaged
Asterion test on the RX 7900 XT used D3D12, 1600 x 900, High and a 60 FPS cap.
The separate run without captures sampled 834 frames at 58.78 FPS, 18.33 ms p95
and 26.68 ms max. The 26 topic fixtures took 0.747 ms total on a warm index.
The patrol combat route measured 58.79 FPS over 1,130 frames, 18.23 ms p95
and 21.72 ms max. These are short local samples. The two-process headless
co-op run verified an answer to the guest's question and a return to street
activity. The 24-check rendered home audit and 15-check headless realism
audit passed, including the optional Ollama response (9.44 s), cache replay
and disabled fallback. The primary expedition save hash did not change.

## D-105 - Local spoken conversations on Win64 (2026-12-24)

**Problem.** The planet dialogue system could answer typed questions, but
residents moved their mouths to a timer and players had to stop and type.
The reference PC uses a Radeon GPU. An online speech API would send player
audio off the machine. A renderer-specific dependency would restrict hardware
and compete with the city for graphics resources.

**Choice.** Give the local controller one optional speech channel. Hold T
during an E conversation to capture at most eight seconds of mono PCM from
the default Windows input. Capture runs off the game thread. Release sends
samples to the per-user Python worker through anonymous pipes. A generation
number rejects obsolete callbacks, including interrupted turns. Closing the
conversation, changing speakers or losing focus during recording discards
input. The server checks the topic number, speaker and player range as before.
It never receives a transcript, a waveform or an instruction from the model.
The conversation timeout is 40 seconds from each accepted turn. This changes
the dialogue RPC, so hosts and clients should update together. Save data is
unchanged.

Parakeet transcribes locally. When enabled, a loopback-only Ollama request
can choose an allowed topic or suggest a short personal opinion. A schema,
a second local validator and a server-acknowledged neutral answer gate that
one line of local small talk. The server still supplies game facts. The
model cannot touch simulation records. Only explicit references can reuse
the last topic. Invalid, late or disabled model replies fall back to the
local ACE topic index. Typed questions remain available without either model.

KittenTTS uses eight synthetic speakers with stable selection and rate by
identity. The worker runs below normal priority, requests two CPU threads,
reuses both models and retains up to eight generated lines. It processes
one job with only the latest pending request. Ollama also requests two
threads and zero GPU layers. The first exchange pays model startup. Weight
files are installed separately and stay out of the repository. See
[voice provenance](Art/Voice/PROVENANCE.md) and [controls](VOYAGER.md).

A single procedural audio source plays the answer. The close speaking rig
drives its weighted lower lip and jaw from 20 ms PCM energy windows, bounded
by the samples consumed by the mixer. This avoids a silent face when device
gain suppresses the post-mix envelope in a background window. The curve uses
at most 950 floats. The current rig has no phoneme-specific mouth shapes.
Other observers retain the existing inexpensive attention animation.

**Verification.** Run `py -3.12 Scripts/test_voyager_voice.py` after setup.
It sends the same sentence to all eight speakers, transcribes each result
and checks cache replay, silence and malformed input. The installed pack
passed. The editor's Voyager.LocalAI tests passed. Win64 Development built
and cooked with UE 5.8.2. The packaged host and one headless guest passed
Scripts/Test-VoyagerCityNetwork.ps1 -Packaged, including guest dialogue.

For the rendered test, run `Scripts/Test-VoyagerPresence.ps1 -Voice -WithOllama`.
Two synthetic fixtures exercise recognition, the ship recall answer and an
unrelated follow-up about music. The test checks playback, jaw motion,
silence, return to rest, mute, interruption and save readback. It never
opens a live microphone. Remove -WithOllama to test the offline answer.
Repeat with -NoCaptures for timing. On a 7800X3D and RX 7900 XT, D3D12,
High, 1600 x 900, capped at 60 FPS, the Asterion seed 700001 run measured

| Conversation path | Frames | FPS | p95 ms | Max ms |
|---|---:|---:|---:|---:|
| Text only, audio off | 833 | 58.84 | 18.18 | 26.37 |
| Voice with ACE, Ollama disabled | 1480 | 58.78 | 18.11 | 25.89 |
| Voice with Ollama | 2049 | 58.76 | 18.07 | 25.60 |

Voice adds time spent in dialogue, so these short samples cover different
durations. The last run took 3.44 seconds to prepare the first greeting,
2.92 seconds from submitting audio to the ship reply being ready, and
3.50 seconds for the social reply. Long or failed synthesis can leave
only subtitles. Live microphone acoustics, four-player voice use and
other hardware were not covered. The player's expedition hash was unchanged.

## D-106 - Local occupation on a spherical Eos (2026-12-24)

The original nine-bit fort save cannot describe separate battles around a
1,282 km world. A global actor list would also make the host pay for bases
that no player can see. We kept the polar fort and its bit assignments.
Each wilderness post has a stable latitude ring and longitude index.
Terrain sampling chooses the best local foundation from up to 13 candidates.
A small thread-local cache only stores survey results. Flight, excavation
clearance and prop placement use the same coordinates.

The host merges player requests every quarter second, admits nearby towers
and staffs the nearest flight line per player plus the north fort. It creates
at most five new post actors per poll, with four seconds of overlap when
changing crews. This bounds work at the cost of distant posts becoming
visible on approach. Live crew can recover after unloading. An optional
EosLosses map records only destroyed units. Old saves begin with this map
empty. A destroyed parked fighter leaves its pilot alive. A fighter lost in
flight also records the pilot, with a single payout.

LivingCitySim owns the dispatch, fire and loss rules. Existing Voyager host
actors sample visibility, move the pilot to the ladder, perform the seat
handoff and resolve damage. A disabled pilot cannot launch. A parked craft
checks sight at 5 Hz. Flight uses the existing 20 Hz combat step. Client
interpolation, canopy, landing gear, hit flashes and jets do not decide hits.
Tuning lives in Content/CityData/ember_bastion.json. Invalid data disables
the encounter with an error in the log.

Cinder Vault is one furnished floor at the north fort. A checked lift
interaction transfers the player to an unoccupied landing in the same world.
The lift does not animate a ride. Two residents patrol the bunks and armory
with staggered pauses and fight intruders. They use combat routines without
civilian household budgets or a full sleep schedule. The lift cannot transfer
a player into a blocked landing. Excavation and blast checks protect the
boundary between the roof, deck and surrounding terrain.

### Reproduction

* Run the editor automation test Voyager.Bastion.EosSites for 50 sample
  positions including both poles and the longitude seam.
* Run Scripts/Test-VoyagerBastion.ps1 -Occupation for the full raid, sidearm
  hits and ammo, lift round trip, cabin protection, remote ship intercept,
  payout and reload. Use -NoCaptures for frame times or -Headless for NullRHI.
  The fixture places the player at known poses and applies scripted finishers.
  Default and -Sortie retain the original fort and missile scenarios.
* Scripts/Test-VoyagerBastionNetwork.ps1 compares five replicated crew and
  vehicle positions on two local processes, then tests guest shield damage,
  tower destruction and payout. It does not test a four-player raid.
* Scripts/Test-VoyagerFirefight.ps1 -EosRaid checks the solo practice start.

Win64 Development, RX 7900 XT, 1600 x 900 High, 60 FPS cap, no screenshots.
Across 1,436 frames the raid averaged 58.82 FPS with 18.34 ms p95 and
26.53 ms maximum. The test moves the ship directly between opposite poles.
That separate relocation window peaked at 152.78 ms. With four screenshots
enabled, the run averaged 57.60 FPS and the maximum outside the relocation
window was 165.71 ms. These short scripted samples do not characterize
continuous high-speed travel or multiplayer frame rates.
