"""Import the original AI-generated Asterion concrete and create one bounded PBR material."""
from pathlib import Path
import json
import unreal
ROOT=Path(__file__).resolve().parents[1]
e=unreal.MaterialEditingLibrary
tools=unreal.AssetToolsHelpers.get_asset_tools()
assets=unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
job=unreal.AssetImportTask();job.filename=str(ROOT/'Art/Urban/asterion_concrete_albedo.png');job.destination_path='/Game/Urban/Textures';job.destination_name='T_AsterionConcrete';job.automated=True;job.replace_existing=True;job.save=True
tools.import_asset_tasks([job]);texture=assets.load_asset('/Game/Urban/Textures/T_AsterionConcrete')
assert texture
name='M_AsterionConcrete';m=assets.load_asset('/Game/Materials/'+name) if assets.does_asset_exist('/Game/Materials/'+name) else None
if not m:m=tools.create_asset(name,'/Game/Materials',unreal.Material,unreal.MaterialFactoryNew())
e.delete_all_material_expressions(m)
e.set_base_material_usage(m,unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,True)
def n(cls,**props):
    x=e.create_material_expression(m,cls,0,0)
    for k,v in props.items():x.set_editor_property(k,v)
    return x
def connect(a,b,p):assert e.connect_material_expressions(a,'',b,p)
def op(cls,a,b=None,**props):
    x=n(cls,**props);connect(a,x,'A')
    if b:connect(b,x,'B')
    return x
def output(a,p):assert e.connect_material_property(a,'',p)
pos=n(unreal.MaterialExpressionWorldPosition)
origin=n(unreal.MaterialExpressionActorPositionWS)
local=op(unreal.MaterialExpressionSubtract,pos,origin)
scaled=op(unreal.MaterialExpressionMultiply,local,const_b=.0033)
normal=n(unreal.MaterialExpressionVertexNormalWS)
weights=n(unreal.MaterialExpressionAbs);connect(normal,weights,'')
samples=[];components=[]
for mask,axis in [(dict(r=False,g=True,b=True,a=False),'r'),(dict(r=True,g=False,b=True,a=False),'g'),(dict(r=True,g=True,b=False,a=False),'b')]:
    uv=n(unreal.MaterialExpressionComponentMask,**mask);connect(scaled,uv,'')
    tex=n(unreal.MaterialExpressionTextureSample,texture=texture);connect(uv,tex,'UVs')
    w=n(unreal.MaterialExpressionComponentMask,r=axis=='r',g=axis=='g',b=axis=='b',a=False);connect(weights,w,'')
    samples.append(op(unreal.MaterialExpressionMultiply,tex,w));components.append(w)
albedo=op(unreal.MaterialExpressionDivide,op(unreal.MaterialExpressionAdd,op(unreal.MaterialExpressionAdd,samples[0],samples[1]),samples[2]),op(unreal.MaterialExpressionAdd,op(unreal.MaterialExpressionAdd,components[0],components[1]),components[2]))
tint=n(unreal.MaterialExpressionVectorParameter,parameter_name='Tint',default_value=unreal.LinearColor(.65,.63,.58,1))
output(op(unreal.MaterialExpressionMultiply,op(unreal.MaterialExpressionMultiply,albedo,tint),const_b=1.8),unreal.MaterialProperty.MP_BASE_COLOR)
output(n(unreal.MaterialExpressionConstant,r=.88),unreal.MaterialProperty.MP_ROUGHNESS)
output(n(unreal.MaterialExpressionConstant,r=0.),unreal.MaterialProperty.MP_METALLIC)
output(n(unreal.MaterialExpressionConstant,r=.28),unreal.MaterialProperty.MP_SPECULAR)
# Fine relief fades before aliasing; the generated albedo supplies restrained pore height.
height=n(unreal.MaterialExpressionComponentMask,r=True,g=False,b=False,a=False);connect(albedo,height,'')
height=op(unreal.MaterialExpressionMultiply,height,const_b=.035)
function=assets.load_asset('/Engine/Functions/Engine_MaterialFunctions03/Procedurals/PerturbNormalLQ')
perturb=n(unreal.MaterialExpressionMaterialFunctionCall,material_function=function);connect(height,perturb,'Bump');m.set_editor_property('tangent_space_normal',False);output(perturb,unreal.MaterialProperty.MP_NORMAL)
errors=e.recompile_material(m)
if errors:raise RuntimeError(str(errors))
assert assets.save_loaded_asset(m)

# Ambient traffic instances the same original meshes as foreground ships/security.
# Enable the base permutation and resave children so cooked builds never use checkerboard.
traffic_materials=[]
for path in assets.list_assets('/Game/Ships/Materials', recursive=False):
    material=assets.load_asset(path)
    if isinstance(material,unreal.Material):
        e.set_base_material_usage(material,unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES,True)
        errors=e.recompile_material(material)
        if errors:raise RuntimeError(str(errors))
        assert assets.save_loaded_asset(material,False)
        traffic_materials.append(material.get_path_name())
assert len(traffic_materials)>=8
for path in assets.list_assets('/Game/Security',recursive=False):
    instance=assets.load_asset(path)
    if isinstance(instance,unreal.MaterialInstanceConstant):
        e.update_material_instance(instance)
        assert assets.save_loaded_asset(instance,False)
(ROOT/'Saved/AsterionMaterialsReport.json').write_text(json.dumps({'material':m.get_path_name(),'texture':texture.get_path_name(),'traffic_materials':traffic_materials,'success':True},indent=2))
