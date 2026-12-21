# Understory art

The hazel stool and flowering grass tussock are original geometry created for
Riftbound. Their OBJ source geometry is offered under CC0 1.0 alongside the
other [nature art](../PROVENANCE.md). They reuse the existing CC0 Pine Bark,
Tree Small 02 and Grass Medium 01 scans and their Unreal materials. All
texture source credits, links and hashes are in [sources.json](../sources.json).

The hazel branches grow in alternating ranks around one root. A photographed
leafy stem is mapped onto each curved spray. The meadow clump combines
arching blade strips, fans and taller culms with scanned seed heads. Meshes
use the project's wind and subsurface foliage lighting. The low-detail
geometry preserves the largest sprays or fans and flowering tips. No new
texture, shader or external service is needed.

| Plant | Height | Triangles by detail | Screen-size thresholds |
| --- | --- | --- | --- |
| Hazel | 130 cm | 2940 / 726 / 168 | 1 / 0.29 / 0.107 |
| Meadow | 75 cm | 112 / 52 / 14 | 1 / 0.195 / 0.073 |

Regenerate the source geometry with `python Scripts/bootstrap_voyager_understory.py --prepare`
from the repository root. Import the same script through Unreal Editor's
`-ExecutePythonScript` switch. Repeat with `-UnderstoryAudit` to check the
saved mesh tiers, section materials, source hashes, triangles and root
heights independently of import.
