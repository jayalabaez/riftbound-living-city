"""Rebuild Voyager cabin maps and M_CabinFinish in the Unreal 5.8 Python editor."""
from pathlib import Path

import unreal


SOURCE = Path(__file__).resolve().parents[1] / "Art" / "Ships" / "Cabin"
PACKAGE = "/Game/Ships/Cabin"
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
ASSETS = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
EDIT = unreal.MaterialEditingLibrary
SIZE = 512


def save(obj):
    if not ASSETS.save_loaded_asset(obj, False):
        raise RuntimeError("Could not save " + obj.get_path_name())


def import_plate(surface, channel):
    name = "T_Cabin" + surface + channel
    source = SOURCE / (name + ".tga")
    # Check the raw data as well as the imported object on a reimport. An old
    # asset can remain loadable after a missing or broken source file.
    data = source.read_bytes()
    if (len(data) != 18 + 3 * SIZE ** 2 or data[2] != 2 or
            data[12:18] != b"\x00\x02\x00\x02\x18\x20"):
        raise RuntimeError("Expected a 512-square RGB TGA at " + str(source))
    if channel == "NormalMap" and min(data[18::3]) < 180:
        raise RuntimeError("Unexpected back-facing relief on " + name)
    if channel == "Surface" and max(data[19::3]) - min(data[19::3]) < 20:
        raise RuntimeError("Missing roughness variation on " + name)
    task = unreal.AssetImportTask()
    for key, value in dict(filename=str(source), destination_path=PACKAGE, destination_name=name,
                           automated=True, replace_existing=True, save=False,
                           factory=unreal.TextureFactory()).items():
        task.set_editor_property(key, value)
    TOOLS.import_asset_tasks([task])
    texture = ASSETS.load_asset(PACKAGE + "/" + name)
    if not task.get_objects() or not isinstance(texture, unreal.Texture2D):
        raise RuntimeError("Texture import failed for " + name)
    compression = (unreal.TextureCompressionSettings.TC_NORMALMAP if channel == "NormalMap" else
                   unreal.TextureCompressionSettings.TC_MASKS)
    texture.set_editor_property("compression_settings", compression)
    texture.set_editor_property("srgb", False)
    texture.set_editor_property("max_texture_size", SIZE)
    save(texture)
    return texture


def build():
    textures = {(kind, channel): import_plate(kind, channel)
                for kind in ("Graphite", "Ceramic", "Metal", "Leather")
                for channel in ("Surface", "NormalMap")}
    name = "M_CabinFinish"
    path = PACKAGE + "/" + name
    if ASSETS.does_asset_exist(path):
        mat = ASSETS.load_asset(path)
    else:
        mat = TOOLS.create_asset(name, PACKAGE, unreal.Material, unreal.MaterialFactoryNew())
    EDIT.delete_all_material_expressions(mat)

    def node(cls, **fields):
        expression = EDIT.create_material_expression(mat, cls, 0, 0)
        for field, value in fields.items():
            expression.set_editor_property(field, value)
        return expression

    def link(src, dst, pin, output=""):
        if not EDIT.connect_material_expressions(src, output, dst, pin):
            raise RuntimeError("Failed to connect " + src.get_name() + " to " + dst.get_name() + "." + pin)

    def connect(src, prop, output=""):
        if not EDIT.connect_material_property(src, output, prop):
            raise RuntimeError("Could not drive " + str(prop))

    def scalar(parameter, value):
        return node(unreal.MaterialExpressionScalarParameter, parameter_name=parameter, default_value=value)

    def colour(parameter, r, g, b):
        return node(unreal.MaterialExpressionVectorParameter, parameter_name=parameter,
                    default_value=unreal.LinearColor(r, g, b, 1))

    def multiply(a, b, out=""):
        expr = node(unreal.MaterialExpressionMultiply)
        link(a, expr, "A", out)
        link(b, expr, "B")
        return expr

    # Incoming UVs are in 175 cm units. The model selects a footprint per
    # surface, shared between the map of material properties and its normal.
    uv = multiply(node(unreal.MaterialExpressionTextureCoordinate), scalar("Repeat", 4.0))

    def sample(parameter, sampler):
        result = node(unreal.MaterialExpressionTextureSampleParameter2D,
                      texture=textures["Graphite", parameter], parameter_name=parameter,
                      sampler_type=sampler)
        link(uv, result, "UVs")
        return result

    packed = sample("Surface", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    normal = sample("NormalMap", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    grain = multiply(packed, colour("Tint", .05, .068, .085), "R")
    finish = node(unreal.MaterialExpressionLinearInterpolate)
    link(grain, finish, "A")
    link(colour("Thread", .48, .38, .27), finish, "B")
    link(packed, finish, "Alpha", "B")
    connect(finish, unreal.MaterialProperty.MP_BASE_COLOR)
    connect(packed, unreal.MaterialProperty.MP_ROUGHNESS, "G")
    connect(normal, unreal.MaterialProperty.MP_NORMAL)
    connect(scalar("Metallic", .03), unreal.MaterialProperty.MP_METALLIC)
    EDIT.layout_material_expressions(mat)
    errors = EDIT.recompile_material(mat)
    if errors:
        raise RuntimeError("M_CabinFinish failed to compile " + str(errors))
    save(mat)
    unreal.log("VOYAGER CABIN SUCCESS saved eight PBR plates and M_CabinFinish")


if __name__ == "__main__":
    build()
