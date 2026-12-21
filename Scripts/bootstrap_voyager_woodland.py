"""Original broad and spired tree profiles. Run --prepare, then use -ExecutePythonScript."""
import hashlib
import json
import math
from pathlib import Path
import random
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT/"Art/Nature/Woodland"
DEST = "/Game/Nature/Woodland"
DIMS = {"WoodOak": (1180, 1050), "WoodFir": (860, 1380)}
THRESHOLDS = [1., .35, .12, .056]


def radial(angle, span, rise):
    return math.cos(angle)*span, math.sin(angle)*span, rise


def roots(m, radius, lod):
    for i in range(7 if lod == 0 else 5):
        a = i * 2.4
        m.tube([(0, 0, radius*1.8), radial(a, radius*.92, 13), radial(a+.1, radius*2, 0)],
               radius*.48, .3, (6, 4, 3)[lod])


def oak(n, lod):
    m = n.Mesh(["M_NatureBark", "M_NatureLeaves"])
    stem = [(0, 0, 0), (-4, 5, 92), (4, 7, 182), (21, -3, 266),
            (10, -5, 352), (-34, -15, 461), (-34, -11, 607), (-73, -45, 758)]
    m.tube(stem, 35, 7, (12, 8, 5)[lod])
    roots(m, 35, lod)
    # Broad low limbs, then an ascending irregular crown with a second leader.
    for i in range(13):
        rng = random.Random(9031 + i)
        phi = 2.39996*i + rng.uniform(-.19, .19)
        start = n.lerp(stem[2+i//3], stem[3+i//3], .06 + (i%3)*.3)
        outer = rng.uniform(302, 361) if i < 8 else (14-i)*47
        rise = (432 if i < 4 else 375 if i < 8 else 358) + rng.uniform(-65, 56)
        end = n.add(start, radial(phi, outer, rise))
        limb = n.curve(start, end, radial(phi+.45, 69, -92), (6, 4, 2)[lod])
        m.tube(limb, 15 - i*.48, 2.3, (7, 5, 3)[lod])
        for j in range(5):
            twig = random.Random(70041 + i*419 + j*619)
            t = .34 + j*.157
            p = n.add(n.lerp(start, end, t), n.mul(radial(phi+.45, 69, -92), math.sin(math.pi*t)))
            a = phi + (-1 if j%2 else 1) * twig.uniform(.67, 1.6)
            tip = n.add(p, radial(a, twig.uniform(64, 141), twig.uniform(56, 122)))
            if lod != 2:
                m.tube(n.curve(p, tip, (0, 0, -18), (3, 2)[lod]), 4.4, .36, (4, 3)[lod])
            for k in range((8, 5, 3)[lod]):
                angle = a + k*2.4 + twig.uniform(-.42, .42)
                pos = n.add(n.lerp(p, tip, twig.uniform(.43, 1.)), radial(angle, twig.uniform(12, 50), twig.uniform(-14, 38)))
                axis = radial(angle, .88, twig.uniform(-.38, 1.25))
                h = twig.uniform(142, 197) * (1, 1.19, 1.36)[lod]
                m.leaf_card(pos, axis, h*.64, h, twig.uniform(-1.33, 1.33), segments=(2, 1, 1)[lod])
    return m


def fir(n, lod):
    m = n.Mesh(["M_NatureBark", "M_NatureFir"])
    stem = [(math.sin(i*.88)*7, math.sin(i*.52)*9, i*96.) for i in range(15)]
    m.tube(stem, 25, 1.5, (10, 7, 5)[lod])
    for i in range(6):
        direction = radial(i*2.4, .48, .93)
        m.leaf_card((0, 0, 1335), direction, 74, 127, i*.48, uvbox=(0., 0., 1., 1.), segments=1)
    roots(m, 25, lod)
    # Progressively tighter whorls with dipping boughs and upswept young tips.
    for i in range(13):
        t = i/13
        for j in range(7 if i < 9 else 5):
            rng = random.Random(1099 + i*701 + j*91)
            a = i*2.4 + j*math.tau/(7 if i < 9 else 5) + rng.uniform(-.16, .16)
            p = n.add(n.lerp(stem[i+1], stem[i+2], rng.uniform(.05, .51)), (0, 0, 140*(1-t)))
            span = rng.uniform(195, 258)*(1.04-t)**.72
            rise = rng.uniform(-43, 10) + 58*t
            tip = n.add(p, radial(a, span, rise))
            sag = radial(a+1.6, rng.uniform(-18, 18), -24*(1-t))
            if lod == 0 or (lod == 1 and i < 7):
                m.tube(n.curve(p, tip, sag, 3 if lod == 0 else 2), 5*(1-t)+1.3, .22, 4 if lod == 0 else 3)
            for k in range((6, 4, 3)[lod]):
                u = (.22, .79, .45, .91, .32, .67)[k]
                axis = n.norm(radial(a + (1 if k%2 else -1)*rng.uniform(.2, 1.15), 1, rng.uniform(-.65, .08)+t*.65))
                h = span*(.68 + rng.uniform(-.14, .12)) + 42
                if lod: h *= 1 + .11*lod
                pos = n.add(n.add(n.lerp(p, tip, u), n.mul(sag, math.sin(math.pi*u))), n.mul(axis, h*.32))
                m.leaf_card(pos, axis, h*.75, h, rng.uniform(-.77, .77), curvature=.085,
                            uvbox=(0., 0., 1., 1.), segments=(2, 1, 1)[lod])
    return m


def canopy(n, species):
    width, height = DIMS[species]
    mesh = n.Mesh(["M_NatureCanopy"+species])
    for view in range(4):
        side = radial(view*math.pi/3, 1, 0) if view < 3 else (1, 0, 0)
        up = (0, 0, 1) if view < 3 else (0, 1, 0)
        center = (0, 0, height*(.72 if view == 3 and species=="WoodOak" else .5))
        ids = []
        for u,v in ((0,0), (1,0), (1,1), (0,1)):
            p = n.add(center, n.add(n.mul(side, width*(u-.5)), n.mul(up, (height if view < 3 else width)*(v-.5))))
            uv = ((256*(view%2)+8+240*u)/512, 1-(256*(view//2)+8+240*(1-v))/512)
            ids.append(mesh.vertex(p, n.cross(side, up), uv))
        a,b,c,d = ids
        mesh.triangle(a,b,c,0)
        mesh.triangle(a,c,d,0)
    return mesh


def prepare():
    import bootstrap_voyager_nature as n
    ART.mkdir(exist_ok=True, parents=True)
    n.GEO = ART
    records = {}
    commands = ["$ErrorActionPreference='Stop'"]
    for tool in ("FirSpray", "CanopyBake"):
        commands.append(f"Add-Type -ReferencedAssemblies System.Drawing -Path ../../Scripts/{tool}.cs")
    commands.append("[FirSpray]::Bake()")
    for species,(width,height) in DIMS.items():
        name = "SM_"+species
        lods = []
        for lod in range(4):
            if lod < 3:
                m = (oak if species == "WoodOak" else fir)(n, lod)
                if min(pos[2] for pos in m.vertices) < -12:
                    raise ValueError("Foliage intersects ground")
                m.normalize_height(height)
                slots = m.slots
            else:
                m = canopy(n, species)
                slots += m.slots
            rec = m.save(name, lod)
            obj = ROOT/rec["file"]
            if lod:
                obj.write_text(obj.read_text().replace("s 1\n", ""), encoding="utf8")
                rec["sha256"] = hashlib.sha256(obj.read_bytes()).hexdigest()
            lods.append(rec)
            print(name,lod,rec["triangles"],rec["bounds_cm"])
        records[name] = {"slots": slots, "lods": lods, "path": DEST+"/"+name}
        commands.append(f"[CanopyBake]::Render('{species}',{width},{height})")
    subprocess.run(["powershell.exe","-NoProfile","-NonInteractive","-Command","; ".join(commands)],cwd=ART.parent,check=True)
    maps = {p.stem: hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(ART.glob("*.png"))}
    (ART/"trees.json").write_text(json.dumps({"meshes":records,"textures":maps},indent=2)+"\n",encoding="utf8")


def build():
    import unreal as ue
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    meshes = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    tools = ue.AssetToolsHelpers.get_asset_tools()
    edit = ue.MaterialEditingLibrary
    records = json.loads((ART/"trees.json").read_text())
    materials = {n:assets.load_asset("/Game/Nature/Materials/"+n) for n in ("M_NatureBark", "M_NatureLeaves")}

    def save(obj):
        if not assets.save_loaded_asset(obj,False):
            raise RuntimeError("Failed to save "+obj.get_path_name())

    def load(name, file, factory, options=None):
        task = ue.AssetImportTask()
        for key,value in dict(filename=str(file),destination_path=DEST,destination_name=name,
                              automated=True,replace_existing=True,save=False,factory=factory).items():
            task.set_editor_property(key,value)
        if options:
            task.set_editor_property("options",options)
        tools.import_asset_tasks([task])
        result = assets.load_asset(DEST+"/"+name)
        if not result:
            raise RuntimeError("No imported asset "+name)
        return result

    def foliage(name, tex, far, tint):
        mat = (assets.load_asset(DEST+"/"+name) if assets.does_asset_exist(DEST+"/"+name) else
               tools.create_asset(name,DEST,ue.Material,ue.MaterialFactoryNew()))
        edit.delete_all_material_expressions(mat)
        for key,value in dict(blend_mode=ue.BlendMode.BLEND_MASKED,two_sided=True,dithered_lod_transition=True,
                              shading_model=ue.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE,opacity_mask_clip_value=.36).items():
            mat.set_editor_property(key,value)
        edit.set_base_material_usage(mat,ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,True)

        def node(kind, **props):
            obj = edit.create_material_expression(mat,getattr(ue,"MaterialExpression"+kind),0,0)
            for k,v in props.items():
                obj.set_editor_property(k,v)
            return obj

        def link(a,b,pin="",out=""):
            if not edit.connect_material_expressions(a,out,b,pin):
                raise RuntimeError("Material input "+pin)

        def output(expr,prop):
            if not edit.connect_material_property(expr,"",getattr(ue.MaterialProperty,"MP_"+prop)):
                raise RuntimeError("Material output "+prop)

        def combine(a,b,kind="Multiply",channel=""):
            op=node(kind)
            link(a,op,"A",channel)
            link(b,op,"B")
            return op

        def const(x):
            return node("Constant",r=x)

        sample = node("TextureSample",texture=tex,sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR)
        tone = node("VectorParameter",parameter_name="Tint",default_value=ue.LinearColor(*tint,1))
        variation = combine(combine(node("PerInstanceRandom"),const(.27)),const(.865),"Add")
        color = combine(combine(sample,tone),variation)
        output(color,"BASE_COLOR")
        output(combine(color,const(.48)),"SUBSURFACE_COLOR")
        output(const(.84),"ROUGHNESS")
        output(const(.17),"SPECULAR")
        fade = node("MaterialFunctionCall",material_function=assets.load_asset(
            "/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA"))
        weight = node("PerInstanceFadeAmount")
        if name.endswith("Far"):
            # Evaluate the transition at this tree's root in the vertex shader.
            # One interpolant modulates the same temporal mask as HISM culling.
            origin = node("TransformPosition",
                          transform_source_type=ue.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE,
                          transform_type=ue.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD)
            link(node("Constant3Vector",constant=ue.LinearColor(0,0,0,0)),origin)
            distance = combine(origin,node("CameraPositionWS"),"Distance")
            ramp = node("SmoothStep",const_min=43000.,const_max=69000.)
            link(distance,ramp,"Value")
            weight_vs = node("VertexInterpolator")
            link(ramp,weight_vs,"VS")
            weight = combine(weight,weight_vs)
        link(weight,fade)
        if far:
            dot=combine(node("PixelNormalWS"),node("CameraVectorWS"),"DotProduct")
            angle=node("Abs")
            link(dot,angle)
            visible=node("SmoothStep",const_min=.28,const_max=.64)
            link(angle,visible,"Value")
            fade=combine(fade,visible)
        else:
            # Sway coupled to tree height. The trunk and all distant cards stay still.
            local = node("TransformPosition",transform_source_type=ue.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                         transform_type=ue.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE)
            link(node("WorldPosition"), local)
            names = ("T","P","Phase")
            pins=[]
            for k in names:
                pin=ue.CustomInput()
                pin.set_editor_property("input_name",k)
                pins.append(pin)
            wind=node("Custom",inputs=pins,output_type=ue.CustomMaterialOutputType.CMOT_FLOAT3,
                      code="float t=T*1.46+Phase*6.28; return float3(sin(t+P.z*.006),cos(t*.67+P.y*.013),sin(t+P.x*.028)*.27)*3*saturate(P.z*.001);")
            for key,expr in zip(names,(node("Time"),local,node("PerInstanceRandom"))):
                link(expr,wind,key)
            direction=node("Transform",transform_source_type=ue.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                           transform_type=ue.MaterialVectorCoordTransform.TRANSFORM_WORLD)
            link(wind,direction)
            output(direction,"WORLD_POSITION_OFFSET")
        output(combine(sample,fade,channel="A"),"OPACITY_MASK")
        edit.layout_material_expressions(mat)
        errors=edit.recompile_material(mat)
        if errors:
            raise RuntimeError(str(errors))
        save(mat)
        materials[name]=mat

    for name,checksum in records["textures"].items():
        src=ART/(name+".png")
        if hashlib.sha256(src.read_bytes()).hexdigest()!=checksum:
            raise RuntimeError("Outdated bake "+name)
        tex=load(name,src,ue.TextureFactory())
        for key,value in dict(srgb=True,compression_settings=ue.TextureCompressionSettings.TC_DEFAULT,
                              address_x=ue.TextureAddress.TA_CLAMP,address_y=ue.TextureAddress.TA_CLAMP,
                              do_scale_mips_for_alpha_coverage=True,alpha_coverage_thresholds=ue.Vector4(0,0,0,.36)).items():
            tex.set_editor_property(key,value)
        save(tex)
        far=name.startswith("T_Canopy")
        mat_name="M_Nature"+name[2:] if far else "M_NatureFir"
        tint = (.84,1.02,.87) if "Fir" in name else (1.,1.,1.)
        foliage(mat_name,tex,far,tint)
        if far:
            foliage(mat_name+"Far",tex,True,tint)


    def install(name, levels, slots):
        for record in levels:
            file = ROOT/record["file"]
            if hashlib.sha256(file.read_bytes()).hexdigest()!=record["sha256"]:
                raise RuntimeError("Source geometry changed "+name)
        opts=ue.FbxImportUI()
        for k,v in dict(import_mesh=True,import_as_skeletal=False,import_materials=False,import_textures=False,
                        automated_import_should_detect_type=False,mesh_type_to_import=ue.FBXImportType.FBXIT_STATIC_MESH).items():
            opts.set_editor_property(k,v)
        settings=opts.get_editor_property("static_mesh_import_data")
        for k,v in dict(combine_meshes=True,generate_lightmap_u_vs=False,auto_generate_collision=False,
                        convert_scene=False,convert_scene_unit=False,force_front_x_axis=False,
                        normal_import_method=ue.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS).items():
            settings.set_editor_property(k,v)
        exists=assets.does_asset_exist(DEST+"/"+name)
        mesh=assets.load_asset(DEST+"/"+name) if exists else load(name,ROOT/levels[0]["file"],ue.FbxFactory(),opts)
        for i,slot in enumerate(slots):
            mat=materials[slot]
            if len(mesh.get_editor_property("static_materials"))<=i:
                mesh.add_material(mat)
            mesh.set_material(i,mat)
        for i,record in enumerate(levels):
            if exists or i:
                if meshes.import_lod(mesh,i,str(ROOT/record["file"]))!=i:
                    raise RuntimeError("Import failed "+name+" "+str(i))
            settings=meshes.get_lod_build_settings(mesh,i)
            settings.set_editor_property("generate_lightmap_u_vs",False)
            settings.set_editor_property("recompute_normals",False)
            settings.set_editor_property("recompute_tangents",True)
            meshes.set_lod_build_settings(mesh,i,settings)
            for j in range(mesh.get_num_sections(i)):
                meshes.set_lod_material_slot(mesh,2 if i==3 else j,i,j)
        if len(levels)>1 and not meshes.set_lod_screen_sizes(mesh,THRESHOLDS):
            raise RuntimeError("Invalid LOD screens "+name)
        meshes.remove_collisions(mesh)
        if meshes.get_lod_count(mesh)!=len(levels):
            raise RuntimeError("Missing levels "+name)
        if len(mesh.get_editor_property("static_materials"))!=len(slots):
            raise RuntimeError("Unexpected material slots "+str(mesh.get_editor_property("static_materials")))
        cpu=mesh.get_editor_property("allow_cpu_access")
        mesh.set_editor_property("allow_cpu_access",True)
        for i,record in enumerate(levels):
            triangles=0
            points=[]
            for j in range(mesh.get_num_sections(i)):
                if meshes.get_lod_material_slot(mesh,i,j)!=(2 if i==3 else j):
                    raise RuntimeError("Wrong material slot "+name)
                data=ue.ProceduralMeshLibrary.get_section_from_static_mesh(mesh,i,j)
                points.extend(data[0])
                triangles+=len(data[1])//3
            if (not points or abs(min(p.z for p in points))>2 or
                    abs(max(p.z for p in points)-record["bounds_cm"][2][1])>2 or triangles!=record["triangles"]):
                raise RuntimeError(f"Invalid size or count {name} LOD{i}, {triangles} triangles")
            ue.log(f"WOODLAND {name} LOD{i} triangles={triangles} sections={mesh.get_num_sections(i)}")
        mesh.set_editor_property("allow_cpu_access",cpu)
        save(mesh)

    for name,record in records["meshes"].items():
        install(name,record["lods"],record["slots"])
        install(name+"Far",record["lods"][-1:],[record["slots"][-1]+"Far"])
    ue.log("WOODLAND SUCCESS")


if __name__ == "__main__":
    if "--prepare" in sys.argv:
        prepare()
    else:
        build()
