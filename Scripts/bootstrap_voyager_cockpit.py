"""Build the single unlit display material shared by all six keys and three instruments."""
import unreal

assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
edit = unreal.MaterialEditingLibrary
directory = "/Game/Ships/Cabin"
name = "M_CockpitDisplay"
material = assets.load_asset(directory + "/" + name) if assets.does_asset_exist(directory + "/" + name) else (
    unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, directory, unreal.Material, unreal.MaterialFactoryNew()))
edit.delete_all_material_expressions(material)
material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)


def node(kind, **attributes):
    expr = edit.create_material_expression(material, kind, 0, 0)
    for key, value in attributes.items():
        expr.set_editor_property(key, value)
    return expr


def link(a, b, pin):
    if not edit.connect_material_expressions(a, "", b, pin):
        raise RuntimeError("Could not connect " + pin)


tex = node(unreal.MaterialExpressionTextureSampleParameter2D, parameter_name="PanelTex",
           texture=assets.load_asset("/Game/Ships/Textures/T_KestrelRoughness"),
           sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
power = node(unreal.MaterialExpressionScalarParameter, parameter_name="Brightness", default_value=0.0)
gain = node(unreal.MaterialExpressionMultiply)
link(tex, gain, "A")
link(power, gain, "B")
# Stabilise the illuminated glass as the view changes from space to sunlight.
exposure = node(unreal.MaterialExpressionViewProperty, property=unreal.MaterialExposedViewProperty.MEVP_PRE_EXPOSURE)
floor = node(unreal.MaterialExpressionMax, const_b=0.15)
link(exposure, floor, "A")
out = node(unreal.MaterialExpressionDivide)
link(gain, out, "A")
link(floor, out, "B")
if not edit.connect_material_property(out, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    raise RuntimeError("Could not connect display emission")
edit.layout_material_expressions(material)
if edit.recompile_material(material) or not assets.save_loaded_asset(material, False):
    raise RuntimeError("Could not build " + name)
unreal.log("VOYAGER COCKPIT MATERIAL READY")
