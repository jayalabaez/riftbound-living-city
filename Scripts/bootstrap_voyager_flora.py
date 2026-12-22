"""Voyager undergrowth. Run with --prepare locally, then -ExecutePythonScript in UE.
All surfaces are generated from equations in UV space, including the normal atlas.
"""
from pathlib import Path
import hashlib
import json
import math
import random
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / "Art/Nature/Flora"
DEST = "/Game/Nature/Flora"
MANIFEST = ART / "flora.json"
MATERIAL = "M_NatureFlora"
ANGLE = math.pi * (3 - math.sqrt(5))
# Four rows packed from left to right. The first row is reserved for foliage.
LEAF, ALOE, FELT, ASH, PETAL, SAFFRON, FROST, RUST, STEM, SCALE, POD, SEED, STIPE, GILL, CAP, RIM = range(16)


def atlas():
    import numpy as np
    # Base, tip and ridge colours in sRGB, then surface roughness.
    palette = [
        ((23,51,18), (108,149,49), (192,191,91), .67),
        ((28,63,57), (95,148,122), (221,196,109), .51),
        ((34,59,65), (141,176,172), (224,223,196), .84),
        ((38,24,36), (120,62,54), (205,105,43), .72),
        ((168,43,33), (255,222,189), (255,172,142), .63),
        ((140,67,22), (251,178,38), (255,224,125), .74),
        ((83,114,157), (248,247,229), (210,228,242), .83),
        ((89,41,19), (238,132,36), (247,179,38), .69),
        ((47,59,24), (146,168,55), (186,181,71), .75),
        ((44,32,36), (101,61,49), (183,107,47), .73),
        ((72,22,28), (239,82,19), (255,173,42), .42),
        ((61,70,80), (211,209,173), (226,220,171), .84),
        ((91,55,76), (234,193,176), (255,219,181), .79),
        ((99,44,100), (241,160,149), (253,215,169), .74),
        ((63,24,76), (179,100,149), (251,212,157), .50),
        ((168,76,99), (248,183,129), (255,216,184), .55),
    ]
    size = 256
    a = np.zeros((4*size,4*size,4),dtype=np.uint8)
    normals = np.zeros((4*size,4*size,3),dtype=np.uint8)
    y,x = np.mgrid[0:size,0:size]/(size-1)
    u,v = np.clip((x-.055)/.89,0,1),np.clip((.945-y)/.89,0,1)
    across = np.abs(2*u-1)
    rng = np.random.default_rng(259116)
    for i,(root,tip,accent,rough) in enumerate(palette):
        colour = np.array(root)+(np.array(tip)-root)*v[...,None]
        noise = rng.normal(0,1,u.shape)
        mottling = sum(np.sin((u*k+np.sin(v*k*.6)))*np.sin(v*.89*k+u*2.1)*7 for k in (16,45,112))
        warp = .009*np.sin(6*v+9*u)+.007*np.sin(v*29+u*24)
        fibres = np.cos((u+warp)*math.tau*39)
        if i in (LEAF, ALOE, FELT, ASH):
            lateral = np.cos(math.tau*(9*(v-.42*across**1.35)+.25*np.sin(6*u+3*v)))
            ribs = np.maximum(lateral,0)**8*(1-across)*.36
            veins = np.exp(-across*28)*.8+ribs+.06*fibres
            if i == ALOE:
                veins = np.exp((across-1)*23)+.08*fibres+.16*np.cos(27*u)
                veins += np.clip((v-.84)*9,0,1)
            mask = .78*veins
            h = 3*veins-.18*across+.07*fibres
        elif i in (PETAL, FROST):
            vein = np.cos((u+.12*(u-.5)*np.sin(v*3.8)+warp)*math.tau*10)
            mask = (.26+.25*vein)*(.9-.60*v)+.055*fibres
            h = .8*vein+.14*fibres
        elif i == CAP:
            # Soft mineral flecks become denser along the cap margins.
            spots = np.zeros_like(u)
            for _ in range(96):
                px,py = rng.random(),rng.uniform(.12,.96)
                d = np.sqrt((u-px)**2+((v-py)*.34)**2)
                spots = np.maximum(spots,np.clip((rng.uniform(.002,.013)-d)*460,0,1))
            rings = .5+.5*np.cos(45*v+1.8*np.cos(31*u)+mottling*.04)
            mask = .88*spots+.12*rings+.40*np.exp(-v*22)
            h = .7*spots+.4*rings+.12*fibres
        else:
            count = {GILL:48, POD:8, STIPE:24, SEED:17}.get(i,16)
            ridge = (.5+.5*np.cos((u+warp*.45)*math.tau*count))**2
            if i in (SAFFRON,RUST):
                ridge *= .5+.5*np.cos((v+.03*np.sin(31*u))*math.tau*10)
            mask = .07+.49*ridge+.07*fibres
            h = (1.5 if i==GILL else .8)*ridge+.08*fibres
        c = colour+(accent-colour)*np.clip(mask[...,None],-.16,1)
        region = np.s_[(i//4)*size:(i//4+1)*size,(i%4)*size:(i%4+1)*size]
        a[region][...,:3] = np.clip(c+(4*noise+mottling)[...,None],0,255)
        a[region][...,3] = np.clip((rough-mask*.1+noise*.025)*255,60,246)
        dy,dx = np.gradient(h+.10*noise)
        normal = np.stack((-dx,-dy,np.ones_like(dy)),axis=-1)
        normals[region] = np.clip(127.5+127.5*normal/np.linalg.norm(normal,axis=-1,keepdims=True),0,255)
    for name,buf in (("T_FloraCuticle",a),("T_FloraVeins",normals)):
        depth = buf.shape[-1]
        with (ART/(name+".tga")).open("wb") as f:
            f.write(struct.pack("<BBBHHBHHHHBB",0,0,2,0,0,0,0,0,4*size,4*size,depth*8,32+(8 if depth==4 else 0)))
            f.write(buf[:,:,[2,1,0,3][:depth]].tobytes())


def uv(tile, x, y):
    return ((tile%4+.055+.89*x)/4, (3-tile//4+.055+.89*y)/4)


def polar(a,r,z):
    return (math.cos(a)*r,math.sin(a)*r,z)


def plant(n,lod,species):
    mesh = n.Mesh([MATERIAL])

    def join(old, new):
        for k in range(len(old)-1):
            mesh.triangle(old[k],old[k+1],new[k+1],0)
            mesh.triangle(old[k],new[k+1],new[k],0)

    def blade(root,a,r,h,lift,width,tile,curl=0):
        # Each blade follows an arched, twisting midrib. The two sides form
        # a folded trough so a leaf has both profile and volume at eye level.
        steps = (4,2,2)[lod]
        lateral = (2,1,1)[lod]
        def centre(t):
            return n.add(root,polar(a+curl*t,r*t,h*t+lift*math.sin(math.pi*t)))
        last = None
        for j in range(steps+1):
            t = j/steps
            along = n.norm(n.sub(centre(t+.01),centre(t-.01)))
            side = polar(a+curl*t-math.pi/2,1,0)
            normal = n.norm(n.cross(side,along))
            shape = math.sin(math.pi*t)**.62
            if tile in (PETAL,FROST):
                shape = math.sin(math.pi*t**1.45)**.46+.08
            elif tile == ALOE:
                shape = (.72+.43*shape)*(1-t**2.3)
            half = .5*width*(shape+.04+.09*(1-t))
            row = []
            for k in range(lateral+1):
                s = 2*k/lateral-1
                pos = n.add(centre(t),n.add(n.mul(side,s*half),n.mul(normal,.25*abs(s)*half)))
                row.append(mesh.vertex(pos,n.sub(normal,n.mul(side,.31*s)),uv(tile,k/lateral,t)))
            if last: join(last,row)
            last = row

    def organ(base,a,profile,tile,sides,lobe=0):
        # Horizontal rings above leaning stems. Compute normals from the local
        # slope so the upward-facing cap and downward-facing gills shade apart.
        last = None
        for i,(off,z,radius) in enumerate(profile):
            _,za,ra = profile[max(0,i-1)]
            _,zb,rb = profile[min(len(profile)-1,i+1)]
            row = []
            for j in range(sides+1):
                angle = a+math.tau*j/sides
                rim = 1+lobe*math.sin(angle*3+a)
                p = n.add(base, n.add(polar(a,off,z),polar(angle,radius*rim,radius*lobe*.46*math.sin(angle*5))))
                normal = polar(angle,zb-za,ra-rb)
                row.append(mesh.vertex(p,normal,uv(tile,j/sides,i/(len(profile)-1))))
            if last: join(last,row)
            last = row

    origin = (0,0,0)
    if species==4:
        for i,(a,h,reach,size) in enumerate([(1.8,68,12,26),(-.4,45,27,20),(3.6,34,25,16),(.6,23,25,9)]):
            if i>=(4,3,2)[lod]: break
            stalk = [(0,0,size*.28),(.64*reach,.56*h,size*.12),(reach,h,size*.16)]
            organ(origin,a,stalk if lod==0 else stalk[::2],STIPE,(6,4,3)[lod])
            root = polar(a,reach,h)
            sides = (12,7,4)[lod]
            organ(root,a,[(0,-size*.09,size*.10),(0,size*.21,size)],GILL,sides,.10)
            cap = [(0,size*.21,size),(0,size*.34,size*.98),(1,size*.68,size*.68),(1,size*.76,.05)]
            organ(root,a,cap if lod==0 else [cap[0],cap[2],cap[3]] if lod==1 else [cap[0],cap[-1]],CAP,sides,.10)
        return mesh

    leaf = [LEAF,ALOE,FELT,ASH][species]
    for i in range((17,10,5)[lod]):
        a = i*ANGLE
        rank = (i*5%17)/16
        size = .84+.27*math.sin(9*i)
        r = (37,48,24,27)[species]*(1-rank*.64)
        h = (26,65,18,29)[species]*(.32+.68*rank)
        blade(origin,a,size*r,h,size*(11,1,5,8)[species],(13,18,10,9)[species],leaf,.18*math.cos(i*7))
    for i in range(((3,1,5,4)[species],(2,1,3,3)[species],1)[lod]):
        a = i*ANGLE+.48
        reach = (21,4,17,19)[species]*(.52+.25*i)
        height = (56,75,31,56)[species]*(1-.104*i)
        neck = polar(a,reach,height)
        stem = [(0,0,1.7),(.79*reach,.58*height,1.2),(reach,height,.8)]
        organ(origin,a,stem if lod==0 else stem[::2],STEM if species<2 else SCALE,(5,3,3)[lod])
        if species==0:
            petals = (7,5,3)[lod]
            for j in range(petals):
                blade(neck,math.tau*j/petals+i,9,3+.8*math.sin(j*3),2.1,6,PETAL)
            organ(neck,a,[(0,-1,1),(0,1,3),(0,3,.05)] if not lod else [(0,0,3),(0,3,.05)],SAFFRON,(8,4,3)[lod])
        elif species==1:
            leader = [(0,-10,1),(1,1,4.8),(1,8,3),(1,17,.05)]
            organ(neck,a,leader if lod==0 else [leader[0],leader[1],leader[-1]],RUST,(8,6,3)[lod])
            for j in range((10,4,0)[lod]):
                blade(n.add(neck,(0,0,-7+j*1.4)),j*ANGLE,7,7,1,4,SAFFRON)
        elif species==2:
            plume = [(0,0,1),(1,3,4.6),(1,8,3),(1,12,.05)]
            organ(neck,a,plume if lod==0 else [plume[0],plume[1],plume[-1]],FROST,(8,4,3)[lod],.14)
            for j in range((4,2,0)[lod]):
                blade(neck,j*math.pi*.5,6,10,1,4,SEED)
        else:
            pod = [(0,-2,1),(1,7,8),(1,16,5),(1,20,.05)]
            organ(neck,a,pod if lod==0 else [pod[0],pod[1],pod[-1]],POD,(9,6,3)[lod],.17)
            for j in range((5,3,0)[lod]):
                blade(neck,a+math.tau*j/5,10,16,3,5,ASH)
    return mesh


def prepare():
    import bootstrap_voyager_nature as nature
    nature.GEO = ART
    ART.mkdir(exist_ok=True,parents=True)
    records = {}
    for species, name in enumerate(("Sunrose", "SpireAloe", "SnowTuft", "EmberPod", "VioletParasol")):
        asset = "SM_"+name
        tiers = []
        for lod in range(3):
            mesh = plant(nature,lod,species)
            mesh.normalize_height((60,92,43,76,88)[species])
            if any(nature.length(n)<.99 for n in mesh.normals):
                raise ValueError(f"Invalid normal {name} LOD {lod}")
            tier = mesh.save(asset,lod)
            path = ROOT/tier["file"]
            if lod:
                path.write_text(path.read_text().replace("s 1\n",""),encoding="utf-8")
            tier["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
            tiers.append(tier)
        records[asset] = dict(path=DEST+"/"+asset,slots=mesh.slots,lods=tiers,screen=[1.,.22,.086])
        counts = [t["triangles"] for t in tiers]
        print(asset,counts)
        if not 1100 >= counts[0] > counts[1] > counts[2] or counts[1]>204 or counts[2]>54:
            raise ValueError("Mesh exceeded triangle budget")
    atlas()
    MANIFEST.write_text(json.dumps(records,indent=2)+"\n",encoding="utf-8")


def build():
    import unreal as ue
    # Reuse the proven OBJ import, three-LOD section checks, source hashes,
    # rooted Z-axis checks and screen threshold setup of the understory pipeline.
    import bootstrap_voyager_understory as importer
    importer.MANIFEST, importer.DEST = MANIFEST, DEST
    tools = ue.AssetToolsHelpers.get_asset_tools()
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    edit = ue.MaterialEditingLibrary
    check = "-UnderstoryAudit" in ue.SystemLibrary.get_command_line()
    path = "/Game/Nature/Materials/"+MATERIAL

    def save(obj):
        if not assets.save_loaded_asset(obj,False):
            raise RuntimeError("Save failed "+obj.get_path_name())

    def texture(name,normal):
        if not check:
            task = ue.AssetImportTask()
            for k,v in dict(filename=str(ART/(name+".tga")),destination_path=DEST,destination_name=name,
                            automated=True,replace_existing=True,save=False,factory=ue.TextureFactory()).items():
                task.set_editor_property(k,v)
            tools.import_asset_tasks([task])
        tex = assets.load_asset(DEST+"/"+name)
        if not isinstance(tex,ue.Texture2D):
            raise RuntimeError("Missing flora map "+name)
        compression = ue.TextureCompressionSettings.TC_NORMALMAP if normal else ue.TextureCompressionSettings.TC_DEFAULT
        if not check:
            tex.set_editor_property("compression_settings",compression)
            tex.set_editor_property("srgb",not normal)
            tex.set_editor_property("lod_group",ue.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP if normal else ue.TextureGroup.TEXTUREGROUP_WORLD)
            tex.set_editor_property("never_stream",False)
            save(tex)
        if tex.get_editor_property("compression_settings")!=compression or tex.get_editor_property("srgb")==normal:
            raise RuntimeError("Map settings failed "+name)
        return tex

    surface = texture("T_FloraCuticle",False)
    veins = texture("T_FloraVeins",True)
    if not check:
        mat = assets.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(MATERIAL,"/Game/Nature/Materials",ue.Material,ue.MaterialFactoryNew())
        edit.delete_all_material_expressions(mat)
        mat.set_editor_property("blend_mode",ue.BlendMode.BLEND_MASKED)
        mat.set_editor_property("shading_model",ue.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        mat.set_editor_property("two_sided",True)
        mat.set_editor_property("dithered_lod_transition",True)
        mat.set_editor_property("tangent_space_normal",True)
        edit.set_base_material_usage(mat,ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,True)

        def node(cls,**attrs):
            obj = edit.create_material_expression(mat,cls,0,0)
            for k,v in attrs.items(): obj.set_editor_property(k,v)
            return obj

        def link(a,b,pin=""):
            if not edit.connect_material_expressions(a,"",b,pin):
                raise RuntimeError("Link failure on "+pin)

        def output(a,p,out=""):
            if not edit.connect_material_property(a,out,p):
                raise RuntimeError("Cannot connect "+str(p))

        prop = ue.MaterialProperty
        sample = node(ue.MaterialExpressionTextureSample,texture=surface,sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR)
        normal = node(ue.MaterialExpressionTextureSample,texture=veins,sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        tint = node(ue.MaterialExpressionVectorParameter,parameter_name="Tint",default_value=ue.LinearColor(1,1,1,1))
        base = node(ue.MaterialExpressionMultiply)
        link(sample,base,"A")
        link(tint,base,"B")
        scatter = node(ue.MaterialExpressionMultiply,const_b=.33)
        link(base,scatter,"A")
        output(base,prop.MP_BASE_COLOR)
        output(scatter,prop.MP_SUBSURFACE_COLOR)
        output(sample,prop.MP_ROUGHNESS,"A")
        output(normal,prop.MP_NORMAL)
        output(node(ue.MaterialExpressionConstant,r=.22),prop.MP_SPECULAR)
        fade = node(ue.MaterialExpressionPerInstanceFadeAmount)
        fn = assets.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA")
        dither = node(ue.MaterialExpressionMaterialFunctionCall,material_function=fn)
        link(fade,dither)
        output(dither,prop.MP_OPACITY_MASK)
        # A gentle bend in instance space pins the root on every face of the
        # planet. Dense succulent and fungal stems are stiffer than petals.
        local = node(ue.MaterialExpressionTransformPosition,
                     transform_source_type=ue.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                     transform_type=ue.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_INSTANCE)
        link(node(ue.MaterialExpressionWorldPosition),local)
        pins = dict(T=node(ue.MaterialExpressionTime),P=local,
                    Phase=node(ue.MaterialExpressionPerInstanceRandom),
                    Bend=node(ue.MaterialExpressionScalarParameter,parameter_name="Bend",default_value=1.4))
        inputs = []
        for name in pins:
            arg = ue.CustomInput()
            arg.set_editor_property("input_name",name)
            inputs.append(arg)
        code = ("float flex=saturate(P.z*.014); float phase=Phase*6.283;"
                "return float3(sin(T*1.75+phase),cos(T*1.18+phase),0)*flex*flex*Bend;")
        wind = node(ue.MaterialExpressionCustom,code=code,output_type=ue.CustomMaterialOutputType.CMOT_FLOAT3,inputs=inputs)
        for name,value in pins.items(): link(value,wind,name)
        world = node(ue.MaterialExpressionTransform,
                     transform_source_type=ue.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                     transform_type=ue.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        link(wind,world)
        output(world,prop.MP_WORLD_POSITION_OFFSET)
        edit.layout_material_expressions(mat)
        errors = edit.recompile_material(mat)
        if errors: raise RuntimeError(str(errors))
        save(mat)
    material = assets.load_asset(path)
    if not material or not material.get_editor_property("two_sided"):
        raise RuntimeError("Missing flora material")
    importer.build()
    ue.log("VOYAGER FLORA SUCCESS")


if __name__ == "__main__":
    sys.path.insert(0,str(ROOT/"Scripts"))
    if "--prepare" in sys.argv:
        prepare()
    else:
        build()
