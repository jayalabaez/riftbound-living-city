"""Prepare original tileable animal shader data (--prepare), then import in UE."""
from pathlib import Path
import struct
import sys

SOURCE = Path(__file__).resolve().parents[1] / "Art" / "Nature" / "Fauna"
DEST = "/Game/Nature/Fauna"


def prepare():
    import numpy as np
    from scipy import ndimage

    SOURCE.mkdir(exist_ok=True, parents=True)
    size = 512
    y, x = np.mgrid[:size, :size] / size
    rng = np.random.default_rng(124323)

    def noise(u, v, a, b):
        return ndimage.map_coordinates(rng.normal(size=(b, a)), [v*b, u*a],
                                       mode="grid-wrap", order=1)

    # A broken nap of guard hairs over longer, wavy clumps of underfur.
    w = y + .006*noise(x, y, 6, 11) + .0017*noise(x, y, 24, 34)
    tufts = noise(x, w, 14, 76)
    hairs = noise(x, w, 39, 416)
    grain = noise(x, y, 512, 512)
    coat = .5 + .135*hairs + .115*tufts + .061*grain
    # Offset interlocking scalloped scales, independently weathered.
    row = np.floor(y*24)
    s = (x * 22 + .5*(row % 2)) % 1 - .5
    edge = (y*24 + .84*s*s) % 1
    plates = .28 + .52*edge + .092*grain + .07*noise(x,y,24,24)
    freckles = .5 + .25*noise(x, y, 9, 11) + .12*noise(x,y,37,50) + .05*grain

    def write(name, rgb):
        header = struct.pack("<BBBHHBHHHHBB", 0,0,2,0,0,0,0,0,size,size,24,32)
        data = np.clip(np.stack(rgb[::-1],axis=-1)*255+.5,0,255).astype("uint8")
        (SOURCE / (name+".tga")).write_bytes(header+data.tobytes())

    write("T_FieldCoat", [coat, plates, freckles])
    h = ndimage.gaussian_filter(coat*.78+plates*.22, .58, mode="wrap")
    dx, dy = [np.roll(h,-1,i)-np.roll(h,1,i) for i in (1,0)]
    normal = np.stack([-1.35*dx,-1.35*dy,np.ones_like(dx)])
    normal /= np.linalg.norm(normal, axis=0)
    write("T_FieldNap", list(.5+.5*normal))


def build():
    import unreal as ue
    assets = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
    tools = ue.AssetToolsHelpers.get_asset_tools()
    edit = ue.MaterialEditingLibrary

    def save(obj):
        if not assets.save_loaded_asset(obj, False):
            raise RuntimeError(obj.get_path_name())

    def texture(name, mode):
        task = ue.AssetImportTask()
        for k,v in dict(filename=str(SOURCE/(name+".tga")),destination_path=DEST,
                        destination_name=name,replace_existing=True,automated=True,
                        save=False,factory=ue.TextureFactory()).items():
            task.set_editor_property(k,v)
        tools.import_asset_tasks([task])
        tex = assets.load_asset(DEST+"/"+name)
        tex.set_editor_property("srgb",False)
        tex.set_editor_property("compression_settings",mode)
        save(tex)
        return tex

    masks = texture("T_FieldCoat", ue.TextureCompressionSettings.TC_MASKS)
    normal = texture("T_FieldNap", ue.TextureCompressionSettings.TC_NORMALMAP)
    path = "/Game/Materials/M_FieldCoat"
    mat = (assets.load_asset(path) if assets.does_asset_exist(path)
           else tools.create_asset("M_FieldCoat","/Game/Materials",ue.Material,ue.MaterialFactoryNew()))
    edit.delete_all_material_expressions(mat)

    def node(cls, **options):
        expr = edit.create_material_expression(mat, cls, 0, 0)
        for k,v in options.items():
            expr.set_editor_property(k,v)
        return expr

    def surface(prop, code, **inputs):
        pins = []
        for k in inputs:
            arg = ue.CustomInput()
            arg.set_editor_property("input_name", k)
            pins.append(arg)
        result = (ue.CustomMaterialOutputType.CMOT_FLOAT1 if prop in ("ROUGHNESS", "OPACITY")
                  else ue.CustomMaterialOutputType.CMOT_FLOAT3)
        shader = node(ue.MaterialExpressionCustom,code=code,inputs=pins,output_type=result)
        for k,v in inputs.items():
            if not edit.connect_material_expressions(v,"",shader,k):
                raise RuntimeError("Missing input "+k)
        if not edit.connect_material_property(shader,"",getattr(ue.MaterialProperty,"MP_"+prop)):
            raise RuntimeError("Missing output "+prop)

    pigment = node(ue.MaterialExpressionVertexColor)
    detail = node(ue.MaterialExpressionTextureCoordinate, coordinate_index=1)
    nap = node(ue.MaterialExpressionTextureSample,texture=normal,
               sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    marks = node(ue.MaterialExpressionTextureSample,texture=masks,
                 sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_MASKS)
    surface("BASE_COLOR", """
        float strength = abs(Detail.x);
        float micro = Detail.x < 0 ? Grain.g : Grain.r;
        float flecks = smoothstep(.67,.94,Grain.b);
        return saturate(Pigment.rgb * (1 + strength * (1.22*(micro-.5) + .38*(Grain.b-.5) + .22*flecks)));
        """, Pigment=pigment, Grain=marks, Detail=detail)
    surface("NORMAL","return normalize(float3(Nap.xy * abs(Detail.x), 1.0));",
            Nap=nap,Detail=detail)
    surface("ROUGHNESS","return saturate(Detail.y + abs(Detail.x)*.28*(Grain.b-.5));",
            Grain=marks,Detail=detail)
    edit.layout_material_expressions(mat)
    errors = edit.recompile_material(mat)
    if errors:
        raise RuntimeError(str(errors))
    save(mat)
    # Soft contact underneath nearby feet and ribs. This complements
    # directional shadows where a whole hoof occupies less than a shadow texel.
    path = "/Game/Materials/M_FieldContact"
    mat = (assets.load_asset(path) if assets.does_asset_exist(path)
           else tools.create_asset("M_FieldContact","/Game/Materials",ue.Material,ue.MaterialFactoryNew()))
    edit.delete_all_material_expressions(mat)
    mat.set_editor_property("blend_mode",ue.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model",ue.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided",True)
    uv = node(ue.MaterialExpressionTextureCoordinate, coordinate_index=0)
    density = node(ue.MaterialExpressionVertexColor)
    surface("OPACITY", """
        float2 p = 2*UV-1;
        float soft = saturate(1-dot(p,p));
        return soft*soft*Density.r;
        """, UV=uv, Density=density)
    edit.layout_material_expressions(mat)
    errors = edit.recompile_material(mat)
    if errors:
        raise RuntimeError(str(errors))
    save(mat)
    ue.log("VOYAGER FIELDCOAT SUCCESS")


if __name__ == "__main__":
    prepare() if "--prepare" in sys.argv else build()
