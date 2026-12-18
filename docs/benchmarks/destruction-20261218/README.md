# Wall shot and autosave measurements

Windows Development, UE 5.8.2, 1280 x 720, solo, 60 FPS cap. Run
`Scripts/Test-VoyagerDestruction.ps1 -Packaged -Render -LargeArchive`.
The fixture copies generated city records under inactive system keys to model a
long expedition. It writes only the destruction automation slot. It measures
the old reflected serialization before combat. The active system adds 15
fresh cities to the retained history in the new save.

| Measurement | Result |
| --- | ---: |
| Schema 9 serialization on game thread, 65,176,344 bytes | 109.879 ms |
| Wall shot presentation and emission | 0.411 + 0.389 ms |
| Schema 10 snapshot on game thread | 1.924 ms |
| Schema 10 serialization on game thread, 2,807 bytes | 0.050 ms |
| Worker assembly of 67,691,159 bytes, 391 cities | 109.651 ms |
| Worst of 73 frames from shot through autosave | 19.223 ms |
| Frames over 50 ms during that shot | 0 |
| Peak across 115 frames in two collapse windows | 71.441 ms |
| Frames over 50 ms during those collapses | 1 |

The collapse windows cover the first second of each event. One test delivers
32 successful structural strikes in one frame, the other blasts the ground
floor. This stress path still hitches. The measurement combines the two peaks.
It cannot identify which operation consumed that frame. No debris caps,
collision rules, damage thresholds or save intervals changed.

All 56 in-game destruction checks passed, including matching the inactive
archive contents after disk reload and restoring support damage. The editor
city life test passed 38 checks. Native tests covered packed and raw city
records, corrupted and truncated data, plus the three home regressions.
An isolated existing expedition was loaded, written and opened again. Both
sessions reported matching progress and 435 archives. Its six shutdown
serializations ranged from 1.597 to 3.349 ms. Shutdown also waits for pending
commands and worker completion. These are not total shutdown times.
