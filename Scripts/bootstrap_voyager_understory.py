"""Author rooted forest shrubs and flowering tussocks from the nature scans.

Run python Scripts/bootstrap_voyager_understory.py --prepare, followed by the
same file in UnrealEditor-Cmd with -ExecutePythonScript and -NullRHI.
"""
from pathlib import Path
import hashlib
import json
import math
import random
import sys

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "Art/Nature/Understory"
MANIFEST = ART / "understory.json"
DEST = "/Game/Nature/Understory"
ANGLE = math.pi * (3 - math.sqrt(5))


def radial(a, r, h):
    return math.cos(a)*r, math.sin(a)*r, h


def hazel(n, lod):
    """Coppiced stems radiate from one stool, with low and long leader shoots."""
    mesh = n.Mesh(["M_NatureBark", "M_NatureLeaves"])
    for i in range((14, 11, 7)[lod]):
        # Derive each shoot independently so reduction cannot move another tip.
        rng = random.Random(2121 + i)
        angle = i*ANGLE + rng.uniform(-.19, .19)
        rank = (i*3 % 7) / 6
        reach = rng.uniform(50, 71)*(1.16-rank*.76)
        height = rng.uniform(43, 53) + 56*rank
        root = radial(angle, rng.uniform(1, 10), .3)
        elbow = radial(angle-.12, reach*.46, height*.62)
        tip = radial(angle+.07, reach, height)
        shoot = [root, elbow, tip] if lod != 2 else [root, tip]
        mesh.tube(shoot, 1.58, .25, (5, 3, 3)[lod])
        # Alternate side shoots. Use only the leafy left branch of the
        # photographed atlas (the right side has opaque unused pixels).
        for j in range((6, 4, 3)[lod]):
            sprig = random.Random(817 + 211*i + j)
            a = angle + (1 if j % 2 else -1)*sprig.uniform(.2, 1.34)
            p = n.lerp(elbow, tip, (1., .16, .53, .80, -.18, .34)[j])
            branch = radial(a, sprig.uniform(15, 26), sprig.uniform(9, 28))
            q = n.add(p, branch)
            if lod == 0:
                mesh.tube([p, q], .56, .12, 3)
            for k in range((3, 3, 2)[lod]):
                theta = a + (k-1)*.96
                axis = n.norm(radial(theta, sprig.uniform(.55, 1.2), sprig.uniform(-.25, 1.3)))
                length = sprig.uniform(37., 54.) * (1., 1.25, 1.68)[lod]
                mid = n.add(n.lerp(p, q, .4 + k*.22), n.mul(axis, length*.21))
                mesh.leaf_card(mid, axis, length*.54, length, sprig.uniform(-1., 1.),
                               curvature=.065, uvbox=(.004,.026,.485,.989), segments=(3, 2, 1)[lod])
    mesh.normalize_height(130.)
    return mesh


def meadow(n, lod):
    """Curved fans, tapering arch blades and taller flowering culms."""
    mesh = n.Mesh(["M_NatureGrass"])

    def ribbon(points, angle, widths, rect):
        # Rect measured in a 1024-square view of grass_medium_01_alpha.
        left, top, right, bottom = [x/1024 for x in rect]
        rows = []
        for j, (p, width) in enumerate(zip(points, widths)):
            t = j / (len(points)-1)
            along = n.sub(points[min(len(points)-1, j+1)], points[max(0, j-1)])
            side = radial(angle + math.pi*.5, 1, 0)
            normal = n.norm(n.cross(side, along))
            row = [mesh.vertex(n.add(p, n.mul(side, (k-.5)*width)), normal,
                               (left+(right-left)*k, 1-bottom+(bottom-top)*t))
                   for k in (0, 1)]
            if rows:
                a, b = rows[-1]
                d, c = row
                mesh.triangle(a, b, c, 0)
                mesh.triangle(a, c, d, 0)
            rows.append(row)

    patches = [(203, 760, 484, 904), (597, 774, 837, 875), (591, 883, 802, 1018)]
    for i in range((5, 4, 3)[lod]):
        a = i*ANGLE
        size = (36., 32., 26., 33., 29.)[i]
        width = (75., 67., 48., 73., 64.)[i] * (1., 1.04, 1.18)[lod]
        steps = (2, 2, 1)[lod]
        fan = [radial(a, 5+14*(j/steps)**2, size*j/steps) for j in range(steps+1)]
        ribbon(fan, a, [width]*(steps+1), patches[i%3])

    # Fine arching blades read in profile and from overhead in the near tier.
    for i in range((14, 5, 0)[lod]):
        rng = random.Random(82376+i)
        a = i*ANGLE+.7
        r = rng.uniform(24., 48.)
        h = rng.uniform(18., 43.)
        width = rng.uniform(1.15, 2.1)
        ribbon([radial(a, 3, 0), radial(a, .34*r, .83*h), radial(a, r, h*.80)],
               a, [width*.74, width, .15], (801, 217, 806, 470))

    for i in range((6, 4, 2)[lod]):
        a = 1.4 + i*ANGLE
        h = (57., 44., 51., 39., 49., 53.)[i]
        tip = radial(a, 12 + i*2, h)
        # Crop the measured stalk and plume separately for uninterrupted stems.
        ribbon([radial(a, 2, 0), tip], a, [.79, .50], (801, 259, 806, 490))
        plume = n.add(tip, radial(a, 5., 18.))
        for j in range(2 if lod == 0 else 1):
            ribbon([n.add(tip, (0,0,-1.)), plume], a+j*math.pi*.5,
                   [10., 12.], (829, 12, 922, 159))
    mesh.normalize_height(75.)
    return mesh


def prepare():
    import bootstrap_voyager_nature as n
    ART.mkdir(exist_ok=True, parents=True)
    n.GEO = ART
    records = {}
    for name, create, screen in [("SM_Hazel", hazel, [1., .29, .107]),
                                  ("SM_Meadow", meadow, [1., .195, .073])]:
        lods = []
        for i in range(3):
            mesh = create(n, i)
            record = mesh.save(name, i)
            if i:
                # Interchange takes smoothing from the authored vertex normals.
                obj = ROOT/record["file"]
                obj.write_text(obj.read_text().replace("s 1\n", ""), encoding="utf-8")
                record["sha256"] = hashlib.sha256(obj.read_bytes()).hexdigest()
            lods.append(record)
            print(name, i, record["triangles"], record["bounds_cm"])
        records[name] = dict(path=DEST+"/"+name, slots=mesh.slots, lods=lods, screen=screen)
    MANIFEST.write_text(json.dumps(records, indent=2)+"\n", encoding="utf-8")


def build():
    import unreal as ue
    meshes = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    tools = ue.AssetToolsHelpers.get_asset_tools()

    def initial_import(name, src):
        options = ue.FbxImportUI()
        for prop, value in dict(import_mesh=True, import_as_skeletal=False, import_materials=False,
                                import_textures=False, automated_import_should_detect_type=False,
                                mesh_type_to_import=ue.FBXImportType.FBXIT_STATIC_MESH).items():
            options.set_editor_property(prop, value)
        input_data = options.get_editor_property("static_mesh_import_data")
        fields = dict(combine_meshes=True, generate_lightmap_u_vs=False, auto_generate_collision=False,
                      convert_scene=False, convert_scene_unit=False, force_front_x_axis=False,
                      normal_import_method=ue.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
        for prop, value in fields.items():
            input_data.set_editor_property(prop, value)
        task = ue.AssetImportTask()
        for prop, value in dict(filename=str(src), destination_path=DEST, destination_name=name,
                                automated=True, replace_existing=True, save=False,
                                factory=ue.FbxFactory(), options=options).items():
            task.set_editor_property(prop, value)
        tools.import_asset_tasks([task])

    def verify(mesh, record):
        if meshes.get_lod_count(mesh) != len(record["lods"]):
            raise RuntimeError("Missing detail tier on "+mesh.get_name())
        if len(mesh.get_editor_property("static_materials")) != len(record["slots"]):
            raise RuntimeError("Slot count changed on "+mesh.get_name())
        old_cpu = mesh.get_editor_property("allow_cpu_access")
        mesh.set_editor_property("allow_cpu_access", True)
        try:
            for lod, tier in enumerate(record["lods"]):
                triangles = 0
                xyz = []
                if mesh.get_num_sections(lod) != len(record["slots"]):
                    raise RuntimeError("Section count changed on "+mesh.get_name())
                for slot, expected in enumerate(record["slots"]):
                    actual = meshes.get_lod_material_slot(mesh, lod, slot)
                    if actual != slot or mesh.get_material(actual).get_name() != expected:
                        raise RuntimeError("Material mismatch on "+mesh.get_name())
                    points, indices, *_ = ue.ProceduralMeshLibrary.get_section_from_static_mesh(mesh, lod, slot)
                    if not points or not indices:
                        raise RuntimeError("Empty geometry on "+mesh.get_name())
                    xyz.extend(points)
                    triangles += len(indices)//3
                if triangles != tier["triangles"]:
                    raise RuntimeError(f"Triangle mismatch on {mesh.get_name()} tier {lod}: {triangles} vs {tier['triangles']}")
                z = [p.z for p in xyz]
                if abs(min(z)) > .5 or abs(max(z)-tier["bounds_cm"][2][1]) > .5:
                    raise RuntimeError("Root or height mismatch on "+mesh.get_name())
                ue.log(f"UNDERSTORY {mesh.get_name()} LOD{lod} {triangles} tris, z {min(z):.2f} to {max(z):.2f} cm")
        finally:
            mesh.set_editor_property("allow_cpu_access", old_cpu)

    check_only = "-UnderstoryAudit" in ue.SystemLibrary.get_command_line()
    for name, record in json.loads(MANIFEST.read_text()).items():
        existing = assets.does_asset_exist(record["path"])
        for tier in record["lods"]:
            if hashlib.sha256((ROOT/tier["file"]).read_bytes()).hexdigest() != tier["sha256"]:
                raise RuntimeError("Outdated source "+tier["file"])
        if not existing and not check_only:
            initial_import(name, ROOT/record["lods"][0]["file"])
        mesh = assets.load_asset(record["path"])
        if not isinstance(mesh, ue.StaticMesh):
            raise RuntimeError("Missing static mesh "+name)
        if not check_only:
            for lod in range(0 if existing else 1, len(record["lods"])):
                src = ROOT/record["lods"][lod]["file"]
                if meshes.import_lod(mesh, lod, str(src)) != lod:
                    raise RuntimeError("LOD import failed "+name)
            for i, label in enumerate(record["slots"]):
                material = assets.load_asset("/Game/Nature/Materials/"+label)
                if not material:
                    raise RuntimeError("Missing nature material "+label)
                mesh.set_material(i, material)
            if not meshes.set_lod_screen_sizes(mesh, record["screen"]):
                raise RuntimeError("LOD thresholds failed "+name)
            for lod in range(len(record["lods"])):
                settings = meshes.get_lod_build_settings(mesh, lod)
                settings.set_editor_property("generate_lightmap_u_vs", False)
                settings.set_editor_property("recompute_normals", False)
                settings.set_editor_property("recompute_tangents", True)
                settings.set_editor_property("use_full_precision_u_vs", True)
                meshes.set_lod_build_settings(mesh, lod, settings)
            meshes.remove_collisions(mesh)
        verify(mesh, record)
        if not check_only and not assets.save_loaded_asset(mesh, False):
            raise RuntimeError("Save failed "+name)
    ue.log("UNDERSTORY SUCCESS")


if __name__ == "__main__":
    if "--prepare" in sys.argv:
        prepare()
    else:
        build()
