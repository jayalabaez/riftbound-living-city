"""Original cube-addressed urban surface and distance-masked skyline; no external assets."""
import json
from pathlib import Path
import traceback
import unreal

ROOT = Path(__file__).resolve().parents[1]
REPORT = ROOT / 'Saved' / 'VoyagerUrbanMaterialsReport.json'

def main():
    assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    edit = unreal.MaterialEditingLibrary
    def material(name, masked=False):
        path = '/Game/Urban/' + name
        mat = assets.load_asset(path) if assets.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, '/Game/Urban', unreal.Material, unreal.MaterialFactoryNew())
        edit.delete_all_material_expressions(mat)
        mat.set_editor_property('blend_mode', unreal.BlendMode.BLEND_MASKED if masked else unreal.BlendMode.BLEND_OPAQUE)
        mat.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        mat.set_editor_property('used_with_instanced_static_meshes', True)
        return mat
    def node(mat, cls, **props):
        n = edit.create_material_expression(mat, cls)
        for k,v in props.items(): n.set_editor_property(k,v)
        return n
    def output(n, prop):
        if not edit.connect_material_property(n, '', prop): raise RuntimeError(str(prop))
    def scalar(mat, value, prop):
        output(node(mat, unreal.MaterialExpressionConstant, r=value), prop)
    def custom(mat, code, inputs, vector=False):
        args=[]
        for name in inputs:
            arg=unreal.CustomInput();arg.set_editor_property('input_name',name);args.append(arg)
        n=node(mat,unreal.MaterialExpressionCustom,code=code,inputs=args,output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3 if vector else unreal.CustomMaterialOutputType.CMOT_FLOAT1)
        for name, source in inputs.items():
            if not edit.connect_material_expressions(source,'',n,name): raise RuntimeError(name)
        return n
    def save(mat):
        edit.layout_material_expressions(mat)
        errors=edit.recompile_material(mat)
        if errors: raise RuntimeError(str(errors))
        if not assets.save_loaded_asset(mat,False): raise RuntimeError('save failed')
    mat=material('M_UrbanPlanet')
    pos=node(mat,unreal.MaterialExpressionWorldPosition)
    center=node(mat,unreal.MaterialExpressionVectorParameter,parameter_name='PlanetCenter',default_value=unreal.LinearColor(0,0,0,1))
    inputs={'P':pos,'C':center}
    pattern=r'''
float3 D=normalize(P-C), A=abs(D);float2 UV;
if(A.x>=A.y&&A.x>=A.z)UV=float2(D.y*(D.x>=0?1:-1),D.z)/A.x;
else if(A.y>=A.z)UV=float2(D.x*(D.y>=0?-1:1),D.z)/A.y;
else UV=float2(D.x,D.y*(D.z>=0?1:-1))/A.z;
float2 G=(UV+1)*8192;
float2 F=frac(G);float2 E=min(F,1-F);float AA=max(fwidth(G.x),fwidth(G.y));
float block=smoothstep(.085-AA,.13+AA,min(E.x,E.y));
float2 B=abs(frac(G/8)-.5);float avenue=smoothstep(.45-AA/8,.48+AA/8,max(B.x,B.y));
float2 Macro=abs(frac(G/256)-.5);float arterial=smoothstep(.483-AA/256,.497+AA/256,max(Macro.x,Macro.y));
float district=frac(sin(dot(floor(G/64),float2(12.9898,78.233)))*43758.5453);
'''
    output(custom(mat,pattern+'return lerp(float3(.045,.052,.063),lerp(float3(.17,.20,.23),float3(.38,.33,.25),district),block)*(1-.45*avenue)*(1-.4*arterial);',inputs,True),unreal.MaterialProperty.MP_BASE_COLOR)
    output(custom(mat,pattern+'return float3(.7,.39,.12)*(avenue*.035+arterial*.12)+float3(.12,.22,.3)*block*.025;',inputs,True),unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    scalar(mat,.78,unreal.MaterialProperty.MP_ROUGHNESS);scalar(mat,.18,unreal.MaterialProperty.MP_METALLIC);save(mat)
    mat=material('M_UrbanSkyline',True)
    pos=node(mat,unreal.MaterialExpressionWorldPosition);camera=node(mat,unreal.MaterialExpressionCameraPositionWS)
    output(custom(mat,'return saturate((distance(P,C)-205000)/45000);',{'P':pos,'C':camera}),unreal.MaterialProperty.MP_OPACITY_MASK)
    tint=node(mat,unreal.MaterialExpressionVectorParameter,parameter_name='Tint',default_value=unreal.LinearColor(.35,.37,.39,1))
    center=node(mat,unreal.MaterialExpressionVectorParameter,parameter_name='PlanetCenter',default_value=unreal.LinearColor(0,0,0,1))
    radius=node(mat,unreal.MaterialExpressionScalarParameter,parameter_name='PlanetRadius',default_value=79200000)
    facade=r'''
float3 D=P-C,U=normalize(D);float H=length(D)-R;
float Horizontal=abs(U.z)>.7?P.x+P.y:(abs(U.x)>.7?P.y+P.z:P.x+P.z);
float2 Grid=float2(Horizontal/700,H/480);float2 F=frac(Grid);float2 AA=max(fwidth(Grid),.005);
float2 Window=smoothstep(.15-AA,.22+AA,F)*(1-smoothstep(.72-AA,.85+AA,F));
float Glass=Window.x*Window.y;
'''
    output(custom(mat,facade+'return Tint*lerp(.82,.18,Glass);',{'P':pos,'C':center,'R':radius,'Tint':tint},True),unreal.MaterialProperty.MP_BASE_COLOR)
    output(custom(mat,facade+'return float3(.12,.17,.20)*Glass*.04;',{'P':pos,'C':center,'R':radius},True),unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    scalar(mat,.64,unreal.MaterialProperty.MP_ROUGHNESS);scalar(mat,.27,unreal.MaterialProperty.MP_METALLIC);save(mat)
    REPORT.write_text(json.dumps({'status':'success','assets':['/Game/Urban/M_UrbanPlanet','/Game/Urban/M_UrbanSkyline'],'provenance':'Original shader graphs and HLSL; no copied assets'},indent=2),encoding='utf8')

if __name__=='__main__':
    try: main()
    except Exception:
        REPORT.parent.mkdir(parents=True,exist_ok=True)
        REPORT.write_text(json.dumps({'status':'failed','error':traceback.format_exc()},indent=2),encoding='utf8')
        raise
