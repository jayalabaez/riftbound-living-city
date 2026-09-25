"""Original, derivative-filtered facade for Asterion's structural high rises."""
import json
from pathlib import Path
import unreal

root=Path(__file__).resolve().parents[1]
assets=unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
edit=unreal.MaterialEditingLibrary
path='/Game/Materials/M_AsterionArcology'
mat=assets.load_asset(path) if assets.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset('M_AsterionArcology','/Game/Materials',unreal.Material,unreal.MaterialFactoryNew())
edit.delete_all_material_expressions(mat)
mat.set_editor_property('used_with_instanced_static_meshes',True)
def node(cls,**kw):
    n=edit.create_material_expression(mat,cls)
    for k,v in kw.items():n.set_editor_property(k,v)
    return n
def custom(code,inputs,vector=False):
    args=[]
    for key in inputs:
        arg=unreal.CustomInput();arg.set_editor_property('input_name',key);args.append(arg)
    n=node(unreal.MaterialExpressionCustom,code=code,inputs=args,output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3 if vector else unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    for key,value in inputs.items():assert edit.connect_material_expressions(value,'',n,key)
    return n
def output(n,p):assert edit.connect_material_property(n,'',p)
position=node(unreal.MaterialExpressionWorldPosition)
origin=node(unreal.MaterialExpressionObjectPositionWS)
normal=node(unreal.MaterialExpressionVertexNormalWS)
tint=node(unreal.MaterialExpressionVectorParameter,parameter_name='Tint',default_value=unreal.LinearColor(.34,.37,.36,1))
pattern='''
float3 L=P-O;
float Across=abs(N.x)>abs(N.y)?L.y:L.x;
float2 Grid=float2(Across/260.0,(L.z+240.0)/480.0);
float2 AA=max(fwidth(Grid),0.003);
float2 F=frac(Grid);
float2 Bay=smoothstep(float2(.14,.22)-AA,float2(.14,.22)+AA,F)*(1-smoothstep(float2(.86,.72)-AA,float2(.86,.72)+AA,F));
float Fade=1-saturate(max(AA.x,AA.y)*2.0);
float Glass=lerp(.36,Bay.x*Bay.y,Fade);
'''
inputs={'P':position,'O':origin,'N':normal,'Tint':tint}
output(custom(pattern+'return lerp(Tint,float3(.055,.085,.10),Glass);',inputs,True),unreal.MaterialProperty.MP_BASE_COLOR)
output(custom(pattern+'return lerp(.78,.22,Glass);',inputs),unreal.MaterialProperty.MP_ROUGHNESS)
output(custom(pattern+'return lerp(.05,.45,Glass);',inputs),unreal.MaterialProperty.MP_METALLIC)
errors=edit.recompile_material(mat)
if errors:raise RuntimeError(str(errors))
assert assets.save_loaded_asset(mat,False)
(root/'Saved/ArcologyMaterialReport.json').write_text(json.dumps({'success':True,'material':path,'source':'Original authored shader, no external assets'},indent=2))
