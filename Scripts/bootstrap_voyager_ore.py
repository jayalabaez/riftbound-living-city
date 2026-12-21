"""Rebuild Voyager's outcrops. Run --prepare outside Unreal, then run in Unreal Python."""
import math
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "Art/Nature/Ore"
DEST = "/Game/Nature/Ore"
# Radii, superellipsoid exponent, shoulder lean and bedding angle.
STONES = {
    "SM_OreSkerry": (121, 74, 3.6, -.25, .36),
    "SM_OreFlint": (82, 68, 2.1, .21, -.75),
    "SM_OreBasalt": (91, 85, 5, -.09, .10),
    "SM_OreRidge": (114, 63, 2.7, .35, -.48),
}


def prepare_stone(name, shape, index, lod):
    import numpy as np
    import bootstrap_voyager_nature as nature
    nature.GEO = OUT
    mesh = nature.Mesh(["M_OreVeins"])
    width, depth, exponent, lean, slope = shape
    rng = np.random.default_rng(371 + index)
    # Intersect sloping fracture planes with a rounded block. Sample the same
    # continuous form at all distances, including the inclination of the beds.
    planes = rng.normal(size=(16, 3))
    planes /= np.linalg.norm(planes, axis=1, keepdims=True)
    planes /= rng.uniform(.78, 1.21, size=(16, 1))
    nx, ny = [(44, 22), (22, 11), (12, 6)][lod]
    u, v = np.meshgrid(np.arange(nx+1)/nx, np.arange(ny+1)/ny)
    t, p = math.tau*u, math.pi*v
    d = np.stack([np.cos(t)*np.sin(p), np.sin(t)*np.sin(p), np.cos(p)], axis=-1)
    support = (abs(d)**exponent).sum(axis=-1)**(1/exponent)
    r = 1 / np.maximum(support, (d @ planes.T).max(axis=-1))
    x, y, z = d.transpose(2, 0, 1)
    bed = z + x*slope + y*.21
    r += .024*np.sin(21*bed+index) + .033*np.sin(5*x+3*y)*np.cos(6*y-z+index)
    r += .017*np.sin(17*x+3*y-z)*np.sin(11*z-7*y)
    height = z*r - x*r*slope*.53 + .045*np.sin(5*y-2*x)
    height = (height-height.min()) / np.ptp(height)
    verts = np.stack([(x*r+lean*z)*width, y*r*depth, 140*height-40], axis=-1)
    # Share normals across the UV seam and the poles.
    normals = np.zeros_like(verts)
    faces = []
    for j in range(ny):
        for i in range(nx):
            a,b,c,e = (j,i),(j+1,i),(j+1,i+1),(j,i+1)
            for face in ([(a,b,c)] if j == 0 else [(a,c,e)] if j == ny-1 else [(a,b,c),(a,c,e)]):
                p,q,s = (verts[k] for k in face)
                n = np.cross(q-p, s-p)
                for k in face:
                    normals[k] += n
                faces.append(face)
    normals[:, 0] += normals[:, -1]
    normals[:, -1] = normals[:, 0]
    for j in [0,ny]:
        normals[j] = normals[j].sum(axis=0)
    ids = {}
    for face in faces:
        for k in face:
            if k not in ids:
                ids[k] = mesh.vertex(tuple(verts[k]), tuple(normals[k]), (u[k]+index*.227, 1-v[k]))
        mesh.triangle(*(ids[k] for k in face), 0)
    print(name, lod, mesh.save(name, lod)["triangles"])
    obj = OUT/f"{name}_LOD{lod}.obj"
    # Interchange reimports every level. Explicit vertex normals already
    # carry smoothing across the UV seam without OBJ smoothing groups.
    obj.write_text(obj.read_text().replace("s 1\n", ""), encoding="utf-8")


def prepare_maps():
    """Intersect warped, branching sheets with a closed surface. No UV seam."""
    import numpy as np
    from scipy import ndimage
    rng = np.random.default_rng(731)
    w,h = 1024,512
    u,v = np.meshgrid((np.arange(w)+.5)/w,(np.arange(h)+.5)/h)
    x = np.cos(math.tau*u)*np.sin(math.pi*v)
    y = np.sin(math.tau*u)*np.sin(math.pi*v)
    z = np.cos(math.pi*v)
    points = np.stack([x,y,z])

    def noise(freq, order=1):
        return ndimage.map_coordinates(rng.normal(size=(53,)*3), points*freq,
                                       mode="grid-wrap", order=order)

    def save(name, rgb):
        header = struct.pack("<BBBHHBHHHHBB",0,0,2,0,0,0,0,0,w,h,24,32)
        bgr = np.clip(np.stack(rgb[::-1],axis=-1)*255+.5,0,255).astype("uint8")
        (OUT/(name+".tga")).write_bytes(header+bgr.tobytes())

    def sat(v):
        return np.clip(v,0,1)

    warp = .081*noise(3)+.043*noise(8)+.014*noise(22)+.006*noise(60)
    main = .72*x-.34*y+.52*z+warp
    branch = -.26*x+.59*y+.58*z+.6*warp+.039*noise(7)
    chips = noise(94)
    fleck = noise(47,0)
    seams = np.minimum.reduce([abs(main-.43), abs(main+.28)*1.44,
                               abs(branch-.18)*2.4, abs(branch+.56)*3.8,
                               abs(main-.15+.23*branch)*4.7])
    grain = .023*noise(11)+.011*noise(31)+.005*chips
    edge = .043+grain-seams
    cover = sat(.5+edge*90)
    value = sat(.54+.22*fleck+.15*noise(17,0)+.16*chips)
    weather = sat(.68+.18*noise(4)+.14*noise(16)+.08*chips-.5*sat((edge+.035)*27))
    relief = .5*sat((edge+.026)*36)+cover*(.55+.5*value)
    relief = ndimage.gaussian_filter(relief,1.15,mode="wrap")
    dy,dx = np.gradient(relief)
    n = np.stack([-3.4*dx,-3.4*dy,np.ones_like(dx)])
    n /= np.linalg.norm(n,axis=0)
    save("T_OreFaults", [cover,value,weather])
    save("T_OreRelief", list(n*.5+.5))
    print("Mineral coverage",round(cover.mean()*100,1),"%")


def build():
    import unreal as ue
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    meshes = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    tools = ue.AssetToolsHelpers.get_asset_tools()
    editing = ue.MaterialEditingLibrary

    def save(obj):
        if not assets.save_loaded_asset(obj,False):
            raise RuntimeError("Save failed "+obj.get_path_name())

    def load(filename, name, factory, options=None):
        task = ue.AssetImportTask()
        for key,val in dict(filename=str(OUT/filename), destination_path=DEST, destination_name=name,
                            replace_existing=True, automated=True, save=False, factory=factory).items():
            task.set_editor_property(key,val)
        if options:
            task.set_editor_property("options",options)
        tools.import_asset_tasks([task])
        asset = assets.load_asset(DEST+"/"+name)
        if not asset:
            raise RuntimeError("Import failed "+filename)
        return asset

    for tex_name,mode in [("T_OreFaults","TC_MASKS"),("T_OreRelief","TC_NORMALMAP")]:
        tex = load(tex_name+".tga",tex_name,ue.TextureFactory())
        tex.set_editor_property("srgb",False)
        tex.set_editor_property("compression_settings",getattr(ue.TextureCompressionSettings,mode))
        save(tex)

    name = "M_OreVeins"
    mat = (assets.load_asset(DEST+"/"+name) if assets.does_asset_exist(DEST+"/"+name)
           else tools.create_asset(name,DEST,ue.Material,ue.MaterialFactoryNew()))
    editing.delete_all_material_expressions(mat)
    mat.set_editor_property("dithered_lod_transition",True)

    def node(cls, **kwargs):
        obj = editing.create_material_expression(mat,cls,0,0)
        for k,val in kwargs.items():
            obj.set_editor_property(k,val)
        return obj

    def link(a,b,pin="",channel=""):
        if not editing.connect_material_expressions(a,channel,b,pin):
            raise RuntimeError("Connection failed "+pin)

    def output(a,prop,channel=""):
        if not editing.connect_material_property(a,channel,getattr(ue.MaterialProperty,"MP_"+prop)):
            raise RuntimeError("Material output "+prop)

    def sample(path,kind,uv=None):
        sampler = getattr(ue.MaterialSamplerType,"SAMPLERTYPE_"+kind)
        s = node(ue.MaterialExpressionTextureSample,texture=assets.load_asset(path),sampler_type=sampler)
        if uv:
            link(uv,s)
        return s

    def custom(code, **inputs):
        pins = []
        for k in inputs:
            pin = ue.CustomInput()
            pin.set_editor_property("input_name",k)
            pins.append(pin)
        expr = node(ue.MaterialExpressionCustom,code=code,inputs=pins,
                    output_type=ue.CustomMaterialOutputType.CMOT_FLOAT3)
        for key,val in inputs.items():
            link(val,expr,key)
        return expr

    tiled = node(ue.MaterialExpressionTextureCoordinate,u_tiling=3.0,v_tiling=1.5)
    prefix = "/Game/Nature/Textures/T_Rock_"
    rock = sample(prefix+"Color","COLOR",tiled)
    normal = sample(prefix+"Normal","NORMAL",tiled)
    rough = sample(prefix+"Roughness","MASKS",tiled)
    mask = sample(DEST+"/T_OreFaults","MASKS")
    relief = sample(DEST+"/T_OreRelief","NORMAL")
    tint = node(ue.MaterialExpressionVectorParameter,parameter_name="StoneTint",default_value=ue.LinearColor(.7,.7,.7,1))
    vein = node(ue.MaterialExpressionVectorParameter,parameter_name="Vein",default_value=ue.LinearColor(.05,.5,.6,1))
    base = custom("""
        float3 host = Stone.rgb * Tint.rgb * (.25 + Faults.b);
        float3 crystals = Mineral.rgb * (.18 + 1.12*Faults.g) + .16*pow(Faults.g,4);
        return saturate(lerp(host, crystals, Faults.r));""",
                  Stone=rock,Tint=tint,Mineral=vein,Faults=mask)
    output(base,"BASE_COLOR")
    output(custom("return normalize(float3(Grain.xy*(1-.62*Faults.r)+Relief.xy,Grain.z*Relief.z));",
                  Grain=normal,Relief=relief,Faults=mask),"NORMAL")
    mix = node(ue.MaterialExpressionLinearInterpolate,const_b=.265)
    link(rough,mix,"A","R")
    link(mask,mix,"Alpha","R")
    output(mix,"ROUGHNESS")
    metal = node(ue.MaterialExpressionMultiply,const_b=.35)
    link(mask,metal,"A","R")
    output(metal,"METALLIC")
    editing.layout_material_expressions(mat)
    errors = editing.recompile_material(mat)
    if errors:
        raise RuntimeError(str(errors))
    save(mat)

    for name in STONES:
        opts = ue.FbxImportUI()
        for key,val in dict(import_mesh=True,import_as_skeletal=False,import_materials=False,
                            import_textures=False,automated_import_should_detect_type=False,
                            mesh_type_to_import=ue.FBXImportType.FBXIT_STATIC_MESH).items():
            opts.set_editor_property(key,val)
        data = opts.get_editor_property("static_mesh_import_data")
        for key,val in dict(combine_meshes=True,generate_lightmap_u_vs=False,auto_generate_collision=False,
                            convert_scene=False,convert_scene_unit=False,force_front_x_axis=False,
                            normal_import_method=ue.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS).items():
            data.set_editor_property(key,val)
        # A single importer for all levels on repeat runs avoids switching
        # between atomic FBX reimport and the Interchange OBJ translator.
        existing = assets.does_asset_exist(DEST+"/"+name)
        mesh = assets.load_asset(DEST+"/"+name) if existing else load(name+"_LOD0.obj",name,ue.FbxFactory(),opts)
        for lod in range(0 if existing else 1,3):
            if meshes.import_lod(mesh,lod,str(OUT/f"{name}_LOD{lod}.obj")) != lod:
                raise RuntimeError("LOD import failed "+name)
        mesh.set_material(0,mat)
        meshes.set_lod_screen_sizes(mesh,[1.0,.18,.055])
        for lod in range(3):
            config = meshes.get_lod_build_settings(mesh,lod)
            config.set_editor_property("generate_lightmap_u_vs",False)
            config.set_editor_property("recompute_normals",False)
            config.set_editor_property("recompute_tangents",True)
            meshes.set_lod_build_settings(mesh,lod,config)
        meshes.remove_collisions(mesh)
        meshes.add_simple_collisions(mesh,ue.ScriptCollisionShapeType.NDOP26)
        bounds = mesh.get_bounds()
        if (abs(bounds.box_extent.z-70)>1 or abs(bounds.origin.z-30)>1 or
                meshes.get_lod_count(mesh)!=3 or meshes.get_convex_collision_count(mesh)!=1):
            raise RuntimeError(name+" invalid LOD, collision or bounds "+str(bounds))
        save(mesh)
        ue.log("VOYAGER ORE built "+name+" "+str(bounds))
    ue.log("VOYAGER ORE SUCCESS")


if __name__ == "__main__":
    if "--prepare" in sys.argv:
        OUT.mkdir(exist_ok=True,parents=True)
        for i,(name,shape) in enumerate(STONES.items()):
            for lod in range(3):
                prepare_stone(name, shape, i, lod)
        prepare_maps()
    else:
        build()
