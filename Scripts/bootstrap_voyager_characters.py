"""CC0 MakeHuman characters for Riftbound, prepared as self-contained glTF.

Standalone: python Scripts/bootstrap_voyager_characters.py --prepare
Unreal: -ExecutePythonScript=<this script>
Only visual assets are used from MakeHuman; no AGPL application code is copied.
"""
from pathlib import Path
import concurrent.futures
import hashlib
import io
import json
import math
import struct
import sys
import traceback
import urllib.request
import zipfile

ROOT=Path(__file__).resolve().parents[1]
ART=ROOT/'Art'/'Characters'
SOURCE=ART/'Sources'
GENERATED=ART/'Generated'
REPORT=ROOT/'Saved'/'VoyagerCharactersReport.json'
PREFIX='/Game/Characters'
PACK='https://files.makehumancommunity.org/asset_packs/makehuman_system_assets/makehuman_system_assets_cc0.zip'
HEADERS={'User-Agent':'RiftboundCharacterPipeline/1.0 (github.com/jayalabaez/riftbound-living-city)'}
SELECTED=('clothes/male_worksuit01/','clothes/male_casualsuit03/','clothes/female_casualsuit01/',
          'clothes/shoes01/','hair/short01/','hair/bob01/',
          'skins/young_caucasian_male/','skins/young_african_male/','skins/young_african_female/')

def request(url,headers=None):
    with urllib.request.urlopen(urllib.request.Request(url,headers=HEADERS|dict(headers or {})),timeout=75) as response:
        return response.read()

class RemoteZip(io.RawIOBase):
    """Read selected official asset-pack members through HTTP Range requests."""
    def __init__(self,url):
        self.url=url;self.pos=0;self.cache={}
        with urllib.request.urlopen(urllib.request.Request(url,headers=HEADERS,method='HEAD'),timeout=30) as response:
            self.length=int(response.headers['Content-Length'])
    def seekable(self):return True
    def tell(self):return self.pos
    def seek(self,n,w=0):
        self.pos=n if w==0 else self.pos+n if w==1 else self.length+n
        return self.pos
    def read(self,n=-1):
        if n<0:n=self.length-self.pos
        if not n:return b''
        key=(self.pos,n)
        if key not in self.cache:
            req=urllib.request.Request(self.url,headers=HEADERS|{'Range':f'bytes={self.pos}-{self.pos+n-1}'})
            with urllib.request.urlopen(req,timeout=75) as response:
                if response.status!=206:raise RuntimeError('Asset server ignored HTTP Range; refusing full-pack download')
                self.cache[key]=response.read()
        result=self.cache[key];self.pos+=len(result);return result

def fetch_sources():
    SOURCE.mkdir(parents=True,exist_ok=True);GENERATED.mkdir(parents=True,exist_ok=True)
    tree=json.loads(request('https://api.github.com/repos/makehumancommunity/makehuman/git/trees/master?recursive=1'))
    revision=tree['sha']
    core=['LICENSE.md','LICENSE.ASSETS.md','makehuman/data/3dobjs/base.obj','makehuman/data/rigs/default.mhskel',
          'makehuman/data/rigs/default_weights.mhw','makehuman/data/eyes/high-poly/high-poly.obj',
          'makehuman/data/eyes/high-poly/high-poly.mhclo','makehuman/data/eyes/materials/brown_eye.png']
    core += ['makehuman/data/targets/macrodetails/'+v+'.target' for v in
             ('caucasian-male-young','african-male-young','african-female-young')]
    manifest={'license':'CC0-1.0','official_license':'https://static.makehumancommunity.org/about/license.html',
              'pack_license':'https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html',
              'repository_revision':revision,'pack_url':PACK,'files':[]}
    def save_core(path):
        url='https://raw.githubusercontent.com/makehumancommunity/makehuman/'+revision+'/'+path
        destination=SOURCE/Path(path).name
        if not destination.exists():destination.write_bytes(request(url))
        data=destination.read_bytes()
        return {'file':str(destination.relative_to(ROOT)).replace('\\','/'),'source':url,'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest()}
    with concurrent.futures.ThreadPoolExecutor(max_workers=5) as pool:
        manifest['files'].extend(pool.map(save_core,core))
    archive=zipfile.ZipFile(RemoteZip(PACK))
    selected=[info for info in archive.infolist() if not info.is_dir() and info.filename.startswith(SELECTED) and not info.filename.endswith('.thumb')]
    # Range reads share a seek cursor, so extract sequentially; each output is
    # an explicit CC0 core asset listed on the official pack's license table.
    for info in selected:
        destination=SOURCE/'system'/info.filename
        destination.parent.mkdir(parents=True,exist_ok=True)
        if not destination.exists():destination.write_bytes(archive.read(info))
        data=destination.read_bytes()
        manifest['files'].append({'file':str(destination.relative_to(ROOT)).replace('\\','/'),'source':PACK+'#'+info.filename,
                                  'bytes':len(data),'zip_crc32':format(info.CRC,'08x'),'sha256':hashlib.sha256(data).hexdigest()})
        print('CC0 asset',info.filename,flush=True)
    (ART/'sources.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
    return manifest

VARIANTS={
    'Male':{'morph':'caucasian-male-young','skin':'young_caucasian_male/young_lightskinned_male_diffuse.png','outfit':'male_casualsuit03','hair':'short01'},
    'Female':{'morph':'african-female-young','skin':'young_african_female/young_darkskinned_female_diffuse.png','outfit':'female_casualsuit01','hair':'bob01'},
    'Guard':{'morph':'african-male-young','skin':'young_african_male/young_darkskinned_male_diffuse.png','outfit':'male_worksuit01','hair':'short01'},
}

def read_obj(path,body_only=False):
    import numpy as np
    vertices=[];uvs=[];faces=[];group=''
    for line in path.read_text(encoding='utf-8',errors='replace').splitlines():
        values=line.split()
        if not values:continue
        if values[0]=='v':vertices.append([float(x) for x in values[1:4]])
        elif values[0]=='vt':uvs.append([float(x) for x in values[1:3]])
        elif values[0]=='g':group=' '.join(values[1:])
        elif values[0]=='f' and (not body_only or group=='body'):
            corners=[]
            for item in values[1:]:
                indices=item.split('/');corners.append((int(indices[0])-1,int(indices[1])-1 if len(indices)>1 and indices[1] else 0))
            for j in range(1,len(corners)-1):faces.append([corners[0],corners[j],corners[j+1]])
    return np.asarray(vertices,dtype=float),np.asarray(uvs,dtype=float),faces

def read_proxy(path,body,body_weights):
    import numpy as np
    mapping=[];deleted=set();scales=np.ones(3);mode=''
    for line in path.read_text(encoding='utf-8',errors='replace').splitlines():
        words=line.split()
        if not words or words[0].startswith('#'):continue
        if words[0] in ('x_scale','y_scale','z_scale'):
            axis='xyz'.index(words[0][0]);a,b=int(words[1]),int(words[2])
            scales[axis]=abs(body[a,axis]-body[b,axis])/float(words[3]);continue
        if words[0]=='verts':mode='verts';continue
        if words[0]=='delete_verts':mode='delete';continue
        if not words[0].lstrip('-').isdigit():continue
        if mode=='verts':
            if len(words)==1:mapping.append(([int(words[0])],[1.],np.zeros(3)))
            elif len(words)>=9:mapping.append(([int(v) for v in words[:3]],[float(v) for v in words[3:6]],np.asarray(words[6:9],dtype=float)))
        elif mode=='delete':
            j=0
            while j<len(words):
                if j+2<len(words) and words[j+1]=='-':deleted.update(range(int(words[j]),int(words[j+2])+1));j+=3
                else:deleted.add(int(words[j]));j+=1
    points=[];weights=[]
    for ids,w,offset in mapping:
        points.append(np.sum(body[ids]*np.asarray(w)[:,None],axis=0)+offset*scales)
        weights.append(np.maximum(0,np.sum(body_weights[ids]*np.asarray(w)[:,None],axis=0)))
    return np.asarray(points),np.asarray(weights),deleted

def prepare_characters():
    import numpy as np
    from scipy.spatial.transform import Rotation
    original,body_uv,body_faces=read_obj(SOURCE/'base.obj',True)
    rig=json.loads((SOURCE/'default.mhskel').read_text())
    weights_file=json.loads((SOURCE/'default_weights.mhw').read_text())['weights']
    # Keep the full authored shoulder/limb chain, plus hands. Facial micro-bones
    # and toe bones merge into their nearest retained parent for crowd efficiency.
    retained={n for n in rig['bones'] if n.startswith(('root','spine','neck','head','jaw','eye.',
              'clavicle','shoulder','upperarm','lowerarm','wrist','pelvis','upperleg','lowerleg','foot','finger','metacarpal'))}
    def nearest(name):
        while name not in retained:name=rig['bones'][name]['parent']
        return name
    def parent(name):
        n=rig['bones'][name]['parent']
        return nearest(n) if n else None
    bone_names=[]
    def append_bone(name):
        if parent(name) and parent(name) not in bone_names:append_bone(parent(name))
        if name not in bone_names:bone_names.append(name)
    for name in sorted(retained):append_bone(name)
    bone_id={n:i for i,n in enumerate(bone_names)}
    raw_weights=np.zeros((len(original),len(bone_names)))
    for name,entries in weights_file.items():
        target=bone_id[nearest(name)]
        for index,weight in entries:raw_weights[index,target]+=weight
    records=[]
    for variant,settings in VARIANTS.items():
        body=original.copy()
        for line in (SOURCE/(settings['morph']+'.target')).read_text().splitlines():
            words=line.split()
            if words and not words[0].startswith('#'):body[int(words[0])]+=np.asarray(words[1:4],dtype=float)
        pieces=[];delete=set()
        for kind,path in [('Cloth',SOURCE/'system'/'clothes'/settings['outfit']/settings['outfit']),
                          ('Boots',SOURCE/'system'/'clothes'/'shoes01'/'shoes01'),
                          ('Hair',SOURCE/'system'/'hair'/settings['hair']/settings['hair']),
                          ('Eyes',SOURCE/'high-poly')]:
            p,uv,faces=read_obj(path.with_suffix('.obj'))
            mapped,w,hidden=read_proxy(path.with_suffix('.mhclo'),body,raw_weights)
            if len(mapped)!=len(p):raise RuntimeError('Proxy vertex correspondence mismatch '+str(path))
            if kind=='Eyes':
                # The CC0 eye proxy includes a separate corneal shell whose UVs
                # use the atlas' small blue patch. MakeHuman renders that shell
                # transparently. An opaque UE eye material turned it into a blue
                # lid over both irises; retain the fitted textured eyeballs and
                # let their low-roughness surface supply the corneal highlight.
                faces=[f for f in faces if not all(uv[u,0]>.87 and uv[u,1]<.13 for _,u in f)]
                if not faces:raise RuntimeError('Eye shell filtering removed the iris mesh')
            delete.update(hidden);pieces.append((kind,mapped,uv,faces,w))
        visible=[face for face in body_faces if not all(c[0] in delete for c in face)]
        pieces.insert(0,('Skin',body,body_uv,visible,raw_weights))
        # All models are 178 cm tall, face +Z in glTF, grow along +Y, feet at0.
        body_indices=sorted({c[0] for face in body_faces for c in face})
        bottom=min(p[:,1].min() for _,p,_,_,_ in pieces)
        top=body[body_indices,1].max();scale=1.78/(top-bottom)
        def position(p):return (p-np.asarray([0,bottom,0]))*scale
        heads={n:position(body[rig['joints'][rig['bones'][n]['head']]].mean(0)) for n in bone_names}
        tails={n:position(body[rig['joints'][rig['bones'][n]['tail']]].mean(0)) for n in bone_names}
        binary=bytearray();gltf={'asset':{'version':'2.0','generator':'Riftbound CC0 Character Pipeline'},'scene':0,
             'scenes':[{'nodes':[0,1]}],'nodes':[{'name':'SK_Citizen'+variant,'mesh':0,'skin':0},{'name':'Armature','children':[]}],
             'meshes':[{'name':'SK_Citizen'+variant,'primitives':[]}],'materials':[],
             'bufferViews':[],'accessors':[],'buffers':[],'skins':[],'animations':[]}
        def accessor(data,ctype,shape,kind=None,bounds=False):
            array=np.asarray(data,dtype={5126:'<f4',5123:'<u2',5125:'<u4'}[ctype])
            while len(binary)%4:binary.append(0)
            offset=len(binary);payload=array.tobytes();binary.extend(payload)
            view={'buffer':0,'byteOffset':offset,'byteLength':len(payload)}
            if kind:view['target']=kind
            vi=len(gltf['bufferViews']);gltf['bufferViews'].append(view)
            entry={'bufferView':vi,'componentType':ctype,'count':len(array),'type':shape}
            if bounds:entry.update({'min':np.atleast_1d(np.min(array,axis=0)).tolist(),'max':np.atleast_1d(np.max(array,axis=0)).tolist()})
            ai=len(gltf['accessors']);gltf['accessors'].append(entry);return ai
        for name in bone_names:
            index=bone_id[name]+2;pr=parent(name)
            translation=heads[name]-heads[pr] if pr else heads[name]
            gltf['nodes'].append({'name':name.replace('.','_'),'translation':translation.tolist(),'children':[]})
            gltf['nodes'][bone_id[pr]+2 if pr else 1]['children'].append(index)
        inverses=[]
        for name in bone_names:
            matrix=np.eye(4);matrix[:3,3]=-heads[name];inverses.append(matrix.T.reshape(16))
        gltf['skins'].append({'name':'S_Citizen'+variant,'joints':[i+2 for i in range(len(bone_names))],
                              'skeleton':2,'inverseBindMatrices':accessor(inverses,5126,'MAT4')})
        triangle_count=0;contact_parts=[]
        for material_index,(kind,points,uv,faces,skin_weights) in enumerate(pieces):
            pts=position(points);normals=np.zeros_like(pts)
            for face in faces:
                ids=[c[0] for c in face];n=np.cross(pts[ids[1]]-pts[ids[0]],pts[ids[2]]-pts[ids[0]])
                for i in ids:normals[i]+=n
            normal_length=np.linalg.norm(normals,axis=1);normals/=np.maximum(normal_length[:,None],1.e-12)
            out_p=[];out_n=[];out_uv=[];out_j=[];out_w=[];indices=[];lookup={}
            for face in faces:
                for key in face:
                    if key not in lookup:
                        i,u=key;lookup[key]=len(out_p);out_p.append(pts[i]);out_n.append(normals[i]);out_uv.append([uv[u,0],1-uv[u,1]])
                        order=np.argsort(skin_weights[i])[-4:][::-1];weight=skin_weights[i,order].copy()
                        if weight.sum()<1.e-6:order=np.asarray([bone_id['head'] if kind in ('Eyes','Hair') else bone_id['root']]*4);weight=np.asarray([1.,0,0,0])
                        weight/=weight.sum();out_j.append(order);out_w.append(weight)
                    indices.append(lookup[key])
            gltf['materials'].append({'name':'M_Character'+kind,'pbrMetallicRoughness':{'baseColorFactor':[.6,.6,.6,1],'metallicFactor':0,'roughnessFactor':.65},'doubleSided':kind=='Hair'})
            contact_parts.append((np.asarray(out_p),np.asarray(out_j),np.asarray(out_w)))
            gltf['meshes'][0]['primitives'].append({'attributes':{'POSITION':accessor(out_p,5126,'VEC3',34962,True),
                'NORMAL':accessor(out_n,5126,'VEC3',34962),'TEXCOORD_0':accessor(out_uv,5126,'VEC2',34962),
                'JOINTS_0':accessor(out_j,5123,'VEC4',34962),'WEIGHTS_0':accessor(out_w,5126,'VEC4',34962)},
                'indices':accessor(indices,5125,'SCALAR',34963),'material':material_index})
            triangle_count+=len(indices)//3
        identity=Rotation.identity()
        # Every limb bone binds facing +Z, the character's front. frame_rotation() poses a bone by
        # carrying that front along with it, so its roll is decided rather than left to whatever a
        # shortest-arc rotation produces, and that is what keeps an elbow or a knee a hinge. The
        # clips used to flex the forearm with a raw rotation about the upper arm's X axis after
        # the rest rotation had already moved that axis, so walking, running and talking bent
        # every elbow backwards, and the death clip folded both knees backwards.
        # Scripts/check_voyager_character_joints.py measures the hinges, the gait and the ground
        # contact of every generated clip.
        FRONT=np.asarray([0.,0.,1.])
        def basis(direction,front):
            d=np.asarray(direction,float);d=d/np.linalg.norm(d)
            f=np.asarray(front,float);f=f-(f@d)*d;f=f/np.linalg.norm(f)
            return np.column_stack([d,f,np.cross(d,f)])
        def frame_rotation(bind_direction,direction,front):
            return Rotation.from_matrix(basis(direction,front)@basis(bind_direction,FRONT).T)
        REST_ELBOW=10.
        REST_UPPER={'L':np.asarray([.12,-1,.03]),'R':np.asarray([-.12,-1,.03])}
        def arm_pose(side,swing,abduct,elbow):
            # Directions and fronts in the torso's frame. swing>0 raises the arm to the front,
            # abduct>0 lifts it away from the body, and the elbow flexes the forearm towards
            # the arm's own front - the only way a human elbow bends. The forearm's front is
            # hinged with it, so the elbow itself carries no roll.
            s=1. if side=='L' else -1.
            base=REST_UPPER[side]/np.linalg.norm(REST_UPPER[side])
            r=Rotation.from_rotvec([-math.radians(swing),0.,0.])*Rotation.from_rotvec([0.,0.,s*math.radians(abduct)])
            upper=r.apply(base);front=r.apply(FRONT);front=front-(front@upper)*upper;front=front/np.linalg.norm(front)
            hinge=np.cross(upper,front);bend=Rotation.from_rotvec(hinge*math.radians(max(0.,elbow)))
            return upper,front,bend.apply(upper),bend.apply(front)
        def arm_rotations(side,swing,abduct,elbow):
            # Local rotations for upperarm01 and lowerarm01. The shoulder chain above the arm
            # and upperarm02 between them carry no rotation of their own.
            upper,front,fore,fore_front=arm_pose(side,swing,abduct,elbow)
            ua='upperarm01.'+side;la='lowerarm01.'+side
            g_upper=frame_rotation(tails[ua]-heads[ua],upper,front)
            g_fore=frame_rotation(tails[la]-heads[la],fore,fore_front)
            return g_upper,g_upper.inv()*g_fore
        def leg_ik(side,hip,target,pole=FRONT):
            # Two-bone IK in world space; returns the thigh's and the shin's rotations from the
            # bind pose. The knee goes towards the pole and both bones take their roll from it,
            # so the knee is a pure hinge however far it folds.
            upper='upperleg01.'+side;knee='lowerleg01.'+side;foot='foot.'+side
            thigh=heads[knee]-heads[upper];shin=heads[foot]-heads[knee]
            a=float(np.linalg.norm(thigh));b=float(np.linalg.norm(shin))
            delta=np.asarray(target,float)-hip
            distance=float(np.clip(np.linalg.norm(delta),abs(a-b)+.001,a+b-.001));direction=delta/np.linalg.norm(delta)
            along=(a*a-b*b+distance*distance)/(2*distance)
            bend=np.asarray(pole,float)-direction*float(np.dot(pole,direction));bend=bend/np.linalg.norm(bend)
            knee_position=hip+direction*along+bend*math.sqrt(max(0.,a*a-along*along))
            return (frame_rotation(thigh,knee_position-hip,bend),
                    frame_rotation(shin,hip+direction*distance-knee_position,bend))
        def keyed(u,keys):
            # Piecewise interpolation through (time, value[, ease]) keys. 'in' accelerates into
            # the key, which is how a falling body meets the ground, 'out' decelerates, and the
            # default eases both ends.
            if u<=keys[0][0]:return keys[0][1]
            for k0,k1 in zip(keys,keys[1:]):
                if u<=k1[0]:
                    a=0. if k1[0]<=k0[0] else (u-k0[0])/(k1[0]-k0[0])
                    ease=k1[2] if len(k1)>2 else 'smooth'
                    a=a*a if ease=='in' else 1-(1-a)*(1-a) if ease=='out' else a if ease=='linear' else a*a*(3-2*a)
                    return k0[1]+(k1[1]-k0[1])*a
            return keys[-1][1]
        def towards(a,b,w):return a*Rotation.from_rotvec((a.inv()*b).as_rotvec()*w)
        def foot_rotation(side,pitch,toe_out):
            # pitch>0 lifts the toes, pitch<0 lifts the heel; toe_out turns the foot away from the body.
            s=1. if side=='L' else -1.
            return Rotation.from_euler('y',s*toe_out,degrees=True)*Rotation.from_euler('x',-pitch,degrees=True)
        # Ground contact is measured on the skinned mesh itself: clothes and shoes included.
        CONTACT=.02
        chain={n:heads[n]-heads[parent(n)] if parent(n) else heads[n] for n in bone_names}
        contact_points=np.concatenate([c[0] for c in contact_parts])
        contact_joints=np.concatenate([c[1] for c in contact_parts])
        contact_weights=np.concatenate([c[2] for c in contact_parts])
        dominant=contact_joints[np.arange(len(contact_joints)),np.argmax(contact_weights,axis=1)]
        foot_vertices={side:dominant==bone_id['foot.'+side] for side in ('L','R')}
        # Shin, ankle and shoe: what the leg IK keeps on the ground. Everything else rests on the
        # ground by lifting the whole body.
        lower_leg_vertices={side:np.isin(dominant,[bone_id[n] for n in ('lowerleg01.'+side,'lowerleg02.'+side,'foot.'+side)])
                            for side in ('L','R')}
        body_vertices=~(lower_leg_vertices['L']|lower_leg_vertices['R'])
        bind_heads=np.asarray([heads[n] for n in bone_names])
        def skinned(rotations,root_translation):
            matrices={};world=[]
            for n in bone_names:
                pr=parent(n);m=np.eye(4)
                if n in rotations:m[:3,:3]=rotations[n].as_matrix()
                m[:3,3]=root_translation if n=='root' else chain[n]
                matrices[n]=matrices[pr]@m if pr else m;world.append(matrices[n])
            skin=np.asarray(world);skin[:,:3,3]-=np.einsum('nij,nj->ni',skin[:,:3,:3],bind_heads)
            blend=np.einsum('nk,nkij->nij',contact_weights,skin[contact_joints])
            return np.einsum('nij,nj->ni',blend[:,:3,:3],contact_points)+blend[:,:3,3]
        hip_offset={side:heads['upperleg01.'+side]-heads['root'] for side in ('L','R')}
        segments={side:(float(np.linalg.norm(heads['lowerleg01.'+side]-heads['upperleg01.'+side])),
                        float(np.linalg.norm(heads['foot.'+side]-heads['lowerleg01.'+side]))) for side in ('L','R')}
        def reach(side,flex):
            # Hip-to-ankle distance of a leg whose knee is flexed by flex degrees.
            a,b=segments[side];return math.sqrt(a*a+b*b+2*a*b*math.cos(math.radians(flex)))
        def pose_leg(rotations,side,pelvis,hip,ankle,pole,foot_world):
            g_thigh,g_shin=leg_ik(side,hip,ankle,pole)
            rotations['upperleg01.'+side]=pelvis.inv()*g_thigh
            rotations['lowerleg01.'+side]=g_thigh.inv()*g_shin
            rotations['foot.'+side]=g_shin.inv()*foot_world
        def knee_pole(side,pelvis,toe_out):
            s=1. if side=='L' else -1.;turn=math.radians(toe_out)
            return pelvis.apply([s*math.sin(turn),0.,math.cos(turn)])
        rest={n:identity for n in bone_names}
        for side in ('L','R'):
            rest['upperarm01.'+side],rest['lowerarm01.'+side]=arm_rotations(side,0.,0.,REST_ELBOW)
        # Standing: feet under the hips instead of the bind pose's wide A stance, knees soft and
        # toes a little out. Idle, Talk and Aim stand on it and Death starts from it.
        STAND={'width':.12,'toe_out':8.,'knee':5.}
        stand_ankles={}
        for side in ('L','R'):
            s=1. if side=='L' else -1.;hip=heads['upperleg01.'+side]
            x=s*STAND['width'];z=float(heads['foot.'+side][2]);d=reach(side,STAND['knee'])
            stand_ankles[side]=np.asarray([x,hip[1]-math.sqrt(max(0.,d*d-(x-hip[0])**2-(z-hip[2])**2)),z])
            pose_leg(rest,side,identity,hip,stand_ankles[side],knee_pole(side,identity,STAND['toe_out']),
                     foot_rotation(side,0.,STAND['toe_out']))
        stand_root=heads['root'].copy()
        settle=CONTACT-float(skinned(rest,stand_root)[:,1].min())
        stand_root[1]+=settle
        for side in stand_ankles:stand_ankles[side][1]+=settle
        # Gaits. The runtime advances Walk by 124 cm and Run by 210 cm of travel per cycle
        # (VoyagerCitizenVisuals.cpp), so a planted foot must move back by exactly one stride
        # per cycle; everything else here is free to be as human as it can.
        GAIT={'Walk':{'stride':1.24,'stance':.60,'width':.09,'toe_out':6.,'strike':14.,'push':-36.,
                      'flat':(.10,.30),'rise':'in','lift':.04,'kick':.5,'sag':.035,'bob':.022,'hop':0.,'offset':-.05,
                      'yaw':4.,'list':3.5,'sway':.02,'lean':1.,'hunch':0.,'chest':3.,'knee':8.},
              'Run':{'stride':2.10,'stance':.38,'width':.075,'toe_out':4.,'strike':6.,'push':-40.,
                     'flat':(.06,.16),'rise':'in','lift':.16,'kick':1.,'sag':0.,'bob':.018,'hop':.009,'offset':-.10,
                     'yaw':3.,'list':2.,'sway':.008,'lean':6.,'hunch':3.,'chest':4.,'knee':14.}}
        def roll_stance(side,g):
            # Rolls the shoe's own sole along the ground from heel strike through foot flat to
            # heel rise. Each step turns the foot about whichever vertex is lowest while the
            # ground carries that vertex back, so the contact never slides whatever the sole's
            # shape; the ankle simply ends up wherever that puts it.
            s=1. if side=='L' else -1.;beta=g['stance'];steps=240
            relative=contact_points[foot_vertices[side]]-heads['foot.'+side]
            us=np.linspace(0.,beta,steps+1)
            # The heel rises ever faster into toe-off, so the foot leaves the ground still rising.
            pitch=np.asarray([keyed(u,[(0,g['strike']),(g['flat'][0],0.),(g['flat'][1],0.),(beta,g['push'],g['rise'])]) for u in us])
            ankle=np.zeros((steps+1,3))
            v=foot_rotation(side,pitch[0],g['toe_out']).apply(relative);c=int(np.argmin(v[:,1]))
            ankle[0]=np.asarray([s*g['width'],CONTACT-v[c,1],-v[c,2]])
            for k in range(steps):
                va=foot_rotation(side,pitch[k],g['toe_out']).apply(relative)
                vb=foot_rotation(side,pitch[k+1],g['toe_out']).apply(relative)
                c=int(np.argmin(va[:,1]));step=ankle[k]+va[c]-vb[c]
                step[2]-=g['stride']*(us[k+1]-us[k])
                step[1]+=CONTACT-(step[1]+float(vb[:,1].min()))
                ankle[k+1]=step
            ankle[:,2]+=g['offset']-.5*(ankle[0,2]+ankle[-1,2])
            return us,pitch,ankle
        def gait_foot(g,stance,u):
            # Ankle position, foot pitch and whether the foot is planted, at cycle phase u.
            us,pitch,ankle=stance;beta=g['stance']
            if u<=beta:return np.asarray([np.interp(u,us,ankle[:,i]) for i in range(3)]),float(np.interp(u,us,pitch)),True
            # Swing: a Hermite arc that leaves and meets the ground at the stance's own velocity.
            s=(u-beta)/(1.-beta);span=1.-beta;du=us[1]-us[0]
            p0=ankle[-1];m0=(ankle[-1]-ankle[-2])/du*span;p1=ankle[0];m1=(ankle[1]-ankle[0])/du*span
            p=(2*s**3-3*s*s+1)*p0+(s**3-2*s*s+s)*m0+(-2*s**3+3*s*s)*p1+(s**3-s*s)*m1
            # The lift rides on the first part of the swing, as the heel comes up behind; the sag
            # lets the foot pass close over the ground at mid-swing.
            p[1]+=g['lift']*math.sin(math.pi*min(1.,s/g['kick']))**2-g['sag']*math.sin(math.pi*s)**2
            # The ankle keeps extending for a moment after toe-off, then the foot comes level to
            # clear the ground and is lifted, toes up, for the next heel strike.
            return p,keyed(s,[(0,float(pitch[-1])),(.1,float(pitch[-1])-6.,'out'),(.5,3.),(1,float(pitch[0]))]),False
        def gait_clip(clip,times,duration):
            g=GAIT[clip];beta=g['stance']
            stance={side:roll_stance(side,g) for side in ('L','R')}
            samples=[]
            for t in times:
                u=float(t/duration)%1.;w=math.tau*u
                # The pelvis turns the striking leg's hip forward and drops on the swing side.
                pelvis=(Rotation.from_euler('y',-g['yaw']*math.cos(w),degrees=True)*
                        Rotation.from_euler('x',g['lean'],degrees=True)*
                        Rotation.from_euler('z',g['list']*math.sin(w),degrees=True))
                feet={side:gait_foot(g,stance[side],(u+offset)%1.) for side,offset in (('L',0.),('R',.5))}
                samples.append((u,pelvis,np.asarray([g['sway']*math.sin(w),0.,0.]),feet))
            # The pelvis rides over the stance leg, never higher than a planted leg reaches with
            # its knee still soft. A walk vaults over a nearly straight leg, highest as the ankle
            # passes under the hip; a run sinks into each stance and floats through the flight
            # between them, whose ballistic rise is g*t*t/8 - under a centimetre at a jog.
            us,pitch,ankle=stance['L']
            mid=float(us[int(np.argmin(np.abs(ankle[:,2]-heads['upperleg01.L'][2])))])
            def bob(u):
                if not g['hop']:return g['bob']*math.cos(2*math.tau*(u-mid))
                s=u%.5
                if s<beta:return -g['bob']*math.sin(math.pi*s/beta)
                return g['hop']*math.sin(math.pi*(s-beta)/(.5-beta))
            base=float('inf')
            for u,pelvis,shift,feet in samples:
                for side,(ankle,pitch,planted) in feet.items():
                    if not planted:continue
                    hip=heads['root']+shift+pelvis.apply(hip_offset[side])
                    horizontal=float(np.linalg.norm((ankle-hip)[[0,2]]));d=reach(side,g['knee'])
                    base=min(base,float(ankle[1])+math.sqrt(max(0.,d*d-horizontal*horizontal))-float(hip[1])-bob(u))
            frames=[]
            for u,pelvis,shift,feet in samples:
                root=heads['root']+shift+np.asarray([0.,base+bob(u),0.])
                rotations={'root':pelvis};raise_foot={'L':0.,'R':0.}
                # The roll above treats the shoe as rigid, but its heel is partly skinned to the
                # shin; settle each shoe on the floor as actually skinned (a few millimetres,
                # vertical only, so the contact still moves with the ground).
                for attempt in range(4):
                    for side,(ankle,pitch,planted) in feet.items():
                        pose_leg(rotations,side,pelvis,root+pelvis.apply(hip_offset[side]),ankle+np.asarray([0.,raise_foot[side],0.]),
                                 knee_pole(side,pelvis,g['toe_out']),foot_rotation(side,pitch,g['toe_out']))
                    pose=dict(rest);pose.update(rotations)
                    heights=skinned(pose,root)[:,1];settled=True
                    for side,(ankle,pitch,planted) in feet.items():
                        error=float(heights[lower_leg_vertices[side]].min())-CONTACT
                        if planted or error<0.:
                            raise_foot[side]-=error;settled=settled and abs(error)<.0003
                    if settled:break
                # The chest turns against the pelvis and carries the arms with it; the head
                # keeps the eyes level and forward.
                chest=(Rotation.from_euler('y',g['chest']*math.cos(math.tau*u),degrees=True)*
                       Rotation.from_euler('x',g['lean']+g['hunch'],degrees=True)*
                       Rotation.from_euler('z',.2*g['list']*math.sin(math.tau*u),degrees=True))
                rotations['spine01']=pelvis.inv()*chest
                rotations['head']=chest.inv()*Rotation.from_euler('yx',[.25*g['chest']*math.cos(math.tau*u),.4*g['lean']],degrees=True)
                frames.append((rotations,root))
            return frames
        # Hands. The bind pose holds them flat with the fingers splayed, which reads as stiff on
        # anyone walking past; every clip curls them. Each finger bends about one axis across its
        # own direction and the palm's normal, so its three joints stay in one plane.
        FINGERS=[f'finger{f}-{j}' for f in range(1,6) for j in (1,2,3)]
        palm={}
        for side in ('L','R'):
            s=1. if side=='L' else -1.
            across=heads['finger5-1.'+side]-heads['finger2-1.'+side]
            forward=np.mean([tails[f'finger{f}-3.'+side]-heads[f'finger{f}-1.'+side] for f in range(2,6)],axis=0)
            normal=np.cross(across,forward);normal=normal/np.linalg.norm(normal)
            palm[side]=normal if normal[0]*-s>0 else -normal   # the palm faces the body
        def hand_rotations(side,knuckle,middle,tip,thumb):
            entry={}
            for f in range(1,6):
                direction=tails[f'finger{f}-3.'+side]-heads[f'finger{f}-1.'+side]
                axis=np.cross(direction,palm[side]);axis=axis/np.linalg.norm(axis)
                bends=(thumb*.4,thumb*.7,thumb*.5) if f==1 else (knuckle,middle,tip)
                for j,angle in zip((1,2,3),bends):entry[f'finger{f}-{j}.'+side]=Rotation.from_rotvec(axis*math.radians(angle))
            return entry
        HANDS={'relaxed':(14.,22.,12.,10.),'loose':(38.,62.,32.,28.),'grip':(62.,86.,48.,55.)}
        for side in ('L','R'):rest.update(hand_rotations(side,*HANDS['relaxed']))
        animated=['root','spine01','head','upperarm01.L','upperarm01.R','lowerarm01.L','lowerarm01.R',
                  'upperleg01.L','upperleg01.R','lowerleg01.L','lowerleg01.R','foot.L','foot.R']+\
                 [n+'.'+side for side in ('L','R') for n in FINGERS]
        durations={'Idle':3.,'Walk':1.,'Run':.72,'Talk':3.,'Death':1.4,'Aim':2.,'Sit':5.,'Sleep':6.,'Eat':4.,'Drink':3.6}
        # Variants fall to different sides, so a street of dead is not one pose repeated.
        lean={'Male':1.,'Female':-1.,'Guard':.55}.get(variant,1.)
        near='L' if lean>=0 else 'R'
        def arm_intent(clip,side,u):
            # (swing, abduct, elbow) in degrees, in the torso's frame.
            phase=u*math.tau
            if clip in ('Walk','Run'):
                # Contralateral and in phase with the feet. At u=0 the left heel strikes, so the
                # right arm is forward and the left one back. The old clip used a sine and swung
                # the arms a quarter cycle late.
                # The run's swinging foot reaches forward earliest, so its arms lead a little.
                wave=math.cos(phase+(.08*math.tau if clip=='Run' else 0.))*(1. if side=='R' else -1.)
                if clip=='Run':return 30.*wave-8.,7.,84.+12.*max(0.,wave)
                return 17.*wave,3.,14.+12.*max(0.,wave)
            if clip=='Talk' and side=='R':return 24.-6.*math.sin(phase),9.,60.+10.*math.sin(2.*phase)
            if clip=='Death':
                # A reflex flinch, arms out for balance as the knees go, flung up as the body tips
                # back, slapped down when it lands, then lying limp on the ground.
                close=side==near
                return (keyed(u,[(0,0.),(.05,8.),(.30,22.),(.60,58.),(.78,40.),(.86,-16. if close else -11.,'in'),(1,-22. if close else -16.)]),
                        keyed(u,[(0,0.),(.05,10.),(.30,18.),(.60,34.),(.78,40. if close else 30.),(.86,48. if close else 26.),(1,52. if close else 28.)]),
                        keyed(u,[(0,REST_ELBOW),(.05,34.),(.30,30.),(.60,34.),(.78,24.),(.86,8. if close else 10.),(1,5. if close else 6.)]))
            return 0.,0.,REST_ELBOW
        # The carbine VoyagerCitizenVisuals.cpp puts in an aiming guard's hands, in this file's
        # frame (x left, y up, z forward, metres above the capsule floor): the pistol grip and
        # the front of the receiver. Keep in step with GuardWeapon's armed offset and parts there.
        CARBINE_GRIP=np.asarray([-.13,1.23,.44]);CARBINE_FORE=np.asarray([-.13,1.285,.52])
        AIM={'R':(CARBINE_GRIP+np.asarray([-.005,.06,-.07]),np.asarray([-.7,-1.,-.25])),
             'L':(CARBINE_FORE+np.asarray([.05,-.035,-.07]),np.asarray([.35,-1.,.05]))}
        def arm_reach(side,wrist,pole,lift):
            # Two-bone arm IK for the standing torso: the elbow goes towards the pole and the
            # forearm flexes towards the arm's own front, so the elbow stays a hinge.
            ua='upperarm01.'+side;la='lowerarm01.'+side;wr='wrist.'+side
            shoulder=heads[ua]+np.asarray([0.,lift,0.])
            a=float(np.linalg.norm(heads[la]-heads[ua]));b=float(np.linalg.norm(heads[wr]-heads[la]))
            delta=wrist-shoulder;distance=float(np.clip(np.linalg.norm(delta),abs(a-b)+.001,a+b-.001))
            direction=delta/np.linalg.norm(delta);along=(a*a-b*b+distance*distance)/(2*distance)
            out=pole-direction*float(pole@direction);out=out/np.linalg.norm(out)
            elbow=shoulder+direction*along+out*math.sqrt(max(0.,a*a-along*along))
            upper=(elbow-shoulder)/a;fore=(shoulder+direction*distance-elbow)/b
            front=fore-float(fore@upper)*upper;front=front/np.linalg.norm(front)
            flex=math.acos(float(np.clip(upper@fore,-1.,1.)))
            g_upper=frame_rotation(heads[la]-heads[ua],upper,front)
            g_fore=frame_rotation(heads[wr]-heads[la],fore,math.cos(flex)*front-math.sin(flex)*upper)
            return g_upper,g_upper.inv()*g_fore
        def arm_frame(clip,u):
            entry={}
            for side in ('L','R'):
                ua='upperarm01.'+side;la='lowerarm01.'+side
                if clip=='Aim':entry[ua],entry[la]=arm_reach(side,*AIM[side],float(stand_root[1]-heads['root'][1]))
                else:entry[ua],entry[la]=arm_rotations(side,*arm_intent(clip,side,u))
                if clip in ('Run','Aim'):entry.update(hand_rotations(side,*HANDS['loose' if clip=='Run' else 'grip']))
            return entry
        # The tip of each shoe: the pivot when a heel lifts off the floor.
        toe_tip={}
        for side in ('L','R'):
            relative=contact_points[foot_vertices[side]]-heads['foot.'+side]
            toe_tip[side]=relative[int(np.argmax(relative[:,2]-relative[:,1]))]
        ANKLE_FLEX=28.   # dorsiflexion a planted heel allows before it lifts
        def death_clip(times,duration):
            # The knees give with the feet still planted and the body already tipping back; the
            # heels peel up once the shins lean past what an ankle bends, it sits down hard,
            # rolls onto its back, rebounds a little and lies still with its head turned. The
            # pelvis is aimed through the floor and the skinned body lifted back onto it, so
            # whichever part lands first - hips, back, head - rests exactly on the ground; the
            # leg IK keeps the shoes and calves on it while the legs slide out.
            frames=[]
            for t in times:
                u=min(1.,float(t/duration))
                pelvis=(Rotation.from_euler('y',keyed(u,[(0,0.),(.08,0.),(.80,14.*lean,'in'),(1,16.*lean)]),degrees=True)*
                        Rotation.from_euler('x',keyed(u,[(0,0.),(.08,0.),(.80,-95.,'in'),(.87,-89.,'out'),(1,-93.)]),degrees=True)*
                        Rotation.from_euler('z',keyed(u,[(0,0.),(.08,0.),(.80,9.*lean,'in'),(1,7.*lean)]),degrees=True))
                sideways=keyed(u,[(0,0.),(.80,.08*lean,'in'),(1,.09*lean)])
                design=stand_root+np.asarray([sideways,keyed(u,[(0,0.),(.04,0.),(.62,-float(stand_root[1]),'in'),(1,-float(stand_root[1]))]),
                                              keyed(u,[(0,0.),(.04,0.),(.62,-.30,'in'),(.80,-.36,'out'),(1,-.37)])])
                # The spine curls as the knees go, straightens as it falls and lies flat; the
                # pelvis turns past level so the thoracic back, not only the hips, meets the floor.
                spine=Rotation.from_euler('xz',[keyed(u,[(0,0.),(.05,-7.),(.14,-2.),(.42,12.),(.64,-4.),(.82,2.),(.90,-4.),(1,-1.)]),
                                                keyed(u,[(0,0.),(.84,4.*lean),(1,5.*lean)])],degrees=True)
                head=Rotation.from_euler('xy',[keyed(u,[(0,0.),(.05,-10.),(.16,4.),(.42,14.),(.70,18.),(.82,-12.),(.90,-2.),(1,2.)]),
                                               keyed(u,[(0,0.),(.80,0.),(1,30.*lean)])],degrees=True)
                arms=arm_frame('Death',u);lift=0.;sink={'L':0.,'R':0.};heel={'L':0.,'R':0.}
                for attempt in range(10):
                    root=design+np.asarray([0.,lift,0.])
                    rotations=dict(rest);rotations.update(arms);rotations.update({'root':pelvis,'spine01':spine,'head':head})
                    for side in ('L','R'):
                        close=side==near
                        slide=keyed(u,[(0,0.),(.45,0.),(.82,1.),(1,1.05)])
                        stand_foot=foot_rotation(side,0.,STAND['toe_out']);planted=foot_rotation(side,-heel[side],STAND['toe_out'])
                        toe=stand_ankles[side]+stand_foot.apply(toe_tip[side])
                        ankle=toe-planted.apply(toe_tip[side])+np.asarray([.5*sideways*slide,-sink[side],(.34 if close else .42)*slide])
                        turn=keyed(u,[(0,STAND['toe_out']),(.55,STAND['toe_out']),(.86,40. if close else 24.),(1,42. if close else 26.)])
                        g_thigh,g_shin=leg_ik(side,root+pelvis.apply(hip_offset[side]),ankle,knee_pole(side,pelvis,turn))
                        # The heel stays down until the shin leans past ANKLE_FLEX over the foot.
                        shin=g_shin.apply(heads['lowerleg01.'+side]-heads['foot.'+side]);forward=stand_foot.apply(FRONT)
                        lean_forward=math.degrees(math.atan2(float(shin@forward),float(shin[1])))
                        heel[side]=.5*heel[side]+.5*max(0.,lean_forward-ANKLE_FLEX)
                        # Then the heels slide on the ground while the feet fall limp, toes up and out.
                        relax=keyed(u,[(0,0.),(.50,0.),(.82,1.)])
                        foot=towards(planted,g_shin*Rotation.from_euler('x',20.,degrees=True),relax)
                        rotations['upperleg01.'+side]=pelvis.inv()*g_thigh
                        rotations['lowerleg01.'+side]=g_thigh.inv()*g_shin
                        rotations['foot.'+side]=g_shin.inv()*foot
                    heights=skinned(rotations,root)[:,1]
                    low=float(heights[body_vertices].min());settled=low>=CONTACT-.0005
                    lift+=max(0.,CONTACT-low)
                    for side in ('L','R'):
                        error=float(heights[lower_leg_vertices[side]].min())-CONTACT
                        sink[side]=float(np.clip(sink[side]+error,-.05,.30))
                        settled=settled and abs(error)<.0005
                    if settled and attempt>=2:break
                frames.append((rotations,root))
            return frames
        def household(clip,t):
            # Coordinates in metres. A 50 cm chair supports the pelvis. Sit and
            # Sleep enter once, breathe in a loop, and run backwards to stand up.
            pose=dict(rest)
            if clip in ('Eat','Drink'):
                sip=clip=='Drink'
                lift=keyed(t,[(0,0.),(.52,.2),(1.32,1.),(2.13 if sip else 1.64,1.),
                              (2.94 if sip else 2.16,.28),(3.42 if sip else 3.5,.1),(3.6 if sip else 4.,0.)])
                reach_in=keyed(t,[(0,0.),(.44,1.),(2.92 if sip else 3.32,1.),(3.6 if sip else 4.,0.)])
                tilt=keyed(t,[(0,0.),(1.16,0.),(1.77,1.),(2.08,.84),(2.44,0.)])
                chew=math.sin(max(0.,t-1.7)*13.)*(1.-lift)*reach_in
                pose['head']=Rotation.from_euler('xy',[reach_in*9-lift*7-tilt*(14 if sip else 0)+chew*1.2,-6*reach_in],degrees=True)
                for side in ('R','L'):
                    if side=='L':
                        pose['upperarm01.L'],pose['lowerarm01.L']=arm_rotations(side,-3*reach_in,1*reach_in,10+10*reach_in)
                        continue
                    wrist=np.asarray([-.205+.114*lift,1.05+(.429 if sip else .438)*lift+(.033 if sip else .008)*tilt,
                                      .385-(.181 if sip else .182)*lift+.055*math.sin(math.pi*lift)])
                    up,fore=arm_reach(side,wrist,np.asarray([-.48,-1.,-.22]),stand_root[1]-heads['root'][1])
                    for name,angle in [('upperarm01.R',up),('lowerarm01.R',fore)]:
                        pose[name]=towards(rest[name],angle,reach_in)
                    grip=hand_rotations('R',*(HANDS['grip'] if sip else HANDS['loose']))
                    for n,r in grip.items():pose[n]=towards(rest[n],r,reach_in)
                return pose,stand_root.copy()
            sleep=clip=='Sleep'
            # In bed the actor frame points to the footboard. The pelvis stays
            # near the middle while the knees lift then extend over the mattress.
            down=1. if sleep else keyed(t,[(0,0.),(.2,.03),(1.12,1.),(1.4,.985)])
            recline=keyed(t,[(0,0.),(.4,.06),(1.94,1.)]) if sleep else 0.
            breath=math.sin(math.tau*(t-2.)/4.) if sleep else math.sin(math.tau*(t-1.5)/3.5)
            lean_in=0. if sleep else keyed(t,[(0,0.),(.58,1.),(1.22,0.)])
            pelvis=Rotation.from_euler('x',lean_in*20.-recline*91.,degrees=True)
            root=stand_root.copy()
            root[1]+=down*((.14-.074*recline if sleep else .585)-stand_root[1])
            root[2]=(.04 if sleep else .225*(1-down))-.035*down
            pose['root']=pelvis
            pose['spine01']=Rotation.from_euler('x',lean_in*9+down*(4.+breath*1.1),degrees=True)
            pose['head']=Rotation.from_euler('xy',[-lean_in*15+down*3+recline*5+breath,down*breath*4+recline*26*lean],degrees=True)
            for side in 'LR':
                s=1. if side=='L' else -1.
                ankle=stand_ankles[side].copy()
                ankle[2]+=.28+.09*down
                if sleep:
                    curl=math.sin(math.pi*recline)
                    ankle=np.asarray([.136*s,.105+.15*curl+.037*recline,.47+.386*recline])
                hip=root+pelvis.apply(hip_offset[side])
                pole=pelvis.apply(knee_pole(side,identity,5.))
                pose_leg(pose,side,pelvis,hip,ankle,pole,
                         foot_rotation(side,81.*recline,8.+5.*recline))
                arm=down*(1.-recline)
                pose['upperarm01.'+side],pose['lowerarm01.'+side]=arm_rotations(
                    side,10*arm-lean_in*12+recline*(-14 if s>0 else -12),5*down,10+49*arm+recline*(2 if s>0 else -3))
                if sleep:
                    for n,r in hand_rotations(side,*HANDS['loose']).items():
                        pose[n]=towards(rest[n],r,recline)
            return pose,root

        for clip,duration in durations.items():
            times=np.linspace(0,duration,round(duration*30)+1);channels=[];samplers=[]
            poses=[]
            if clip in ('Walk','Run'):
                for (rotations,root),t in zip(gait_clip(clip,times,duration),times):
                    pose=dict(rest);pose.update(arm_frame(clip,float(t/duration)%1.));pose.update(rotations)
                    poses.append((pose,root))
            elif clip=='Death':poses=death_clip(times,duration)
            elif clip in ('Sit','Sleep','Eat','Drink'):
                poses=[household(clip,float(t)) for t in times]
            else:
                for t in times:
                    u=float(t/duration);phase=u*math.tau
                    pose=dict(rest);pose.update(arm_frame(clip,u))
                    if clip!='Aim':
                        # Breathing and a glance; the feet stay planted.
                        pose['spine01']=Rotation.from_euler('x',math.sin(phase)*.7,degrees=True)
                        pose['head']=Rotation.from_euler('y',math.sin(phase)*(7 if clip=='Talk' else 2),degrees=True)
                    poses.append((pose,stand_root.copy()))
            # Nothing may sink below the floor, whatever the clip.
            for pose,root in poses:
                low=float(skinned(pose,root)[:,1].min())
                if low<CONTACT-.0005:root[1]+=CONTACT-low
            time_accessor=accessor(times,5126,'SCALAR',bounds=True)
            def track(bone,path,values,shape):
                index=len(samplers);samplers.append({'input':time_accessor,'output':accessor(values,5126,shape),'interpolation':'LINEAR'})
                channels.append({'sampler':index,'target':{'node':bone_id[bone]+2,'path':path}})
            for n in animated:
                values=[];previous=None
                for pose,root in poses:
                    q=pose.get(n,rest[n]).as_quat()
                    # Keep neighbouring keys in the same hemisphere so LINEAR blending never
                    # takes the long way round.
                    if previous is not None and float(np.dot(q,previous))<0:q=-q
                    values.append(q);previous=q
                track(n,'rotation',values,'VEC4')
            track('root','translation',[root for pose,root in poses],'VEC3')
            gltf['animations'].append({'name':'A_Citizen'+variant+'_'+clip,'channels':channels,'samplers':samplers})
        filename='Citizen'+variant
        gltf['buffers']=[{'uri':filename+'.bin','byteLength':len(binary)}]
        (GENERATED/(filename+'.bin')).write_bytes(binary)
        (GENERATED/(filename+'.gltf')).write_text(json.dumps(gltf,separators=(',',':')),encoding='utf-8')
        records.append({'variant':variant,'source':str((GENERATED/(filename+'.gltf')).relative_to(ROOT)).replace('\\','/'),
                        'triangles':triangle_count,'bones':len(bone_names),'materials':[p[0] for p in pieces],
                        'animations':durations,'settings':settings})
        print('PREPARED',variant,triangle_count,'triangles',len(bone_names),'bones',flush=True)
    (ART/'characters.json').write_text(json.dumps(records,indent=2),encoding='utf-8')
    return records

def import_characters():
    import unreal
    assets=unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
    edit=unreal.MaterialEditingLibrary
    mesh_edit=unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    asset_tools=unreal.AssetToolsHelpers.get_asset_tools()
    command_line=unreal.SystemLibrary.get_command_line().lower()
    audit_only='-riftcharacteraudit' in command_line
    materials_only=audit_only or '-riftcharactermaterialsonly' in command_line
    clips_only='-riftcharacterclipsonly' in command_line
    if clips_only:
        stale=PREFIX+'/Meshes/SK_CitizenMale'
        if assets.does_asset_exist(stale):
            registry=unreal.AssetRegistryHelpers.get_asset_registry()
            registry.search_all_assets(True)
            referencers=[str(r) for r in registry.get_referencers(stale,unreal.AssetRegistryDependencyOptions())]
            unreal.log('VOYAGER CHARACTER STALE REFERENCERS '+json.dumps(referencers))
            if referencers:raise RuntimeError('Stale character output still has asset referencers '+str(referencers))
            if not assets.delete_asset(stale):raise RuntimeError('Cannot delete unreferenced owned stale mesh '+stale)
            # UE5.8 can report deletion while retaining an uncontrolled file.
            stale_disk=(ROOT/'Content'/'Characters'/'Meshes'/'SK_CitizenMale.uasset').resolve()
            if stale_disk.is_file():
                if not stale_disk.is_relative_to((ROOT/'Content'/'Characters').resolve()):raise RuntimeError('Stale cleanup escaped owned directory')
                stale_disk.unlink()
    records=json.loads((ART/'characters.json').read_text())
    results=[];imported_textures={}
    def save(obj):
        if not assets.save_loaded_asset(obj,False):raise RuntimeError('Cannot save '+obj.get_path_name())
    def texture(path,normal=False):
        key=(str(path),normal)
        if key in imported_textures:return imported_textures[key]
        name='T_Character_'+path.stem
        destination=PREFIX+'/Textures/'+name
        task=unreal.AssetImportTask()
        for k,v in {'filename':str(path),'destination_path':PREFIX+'/Textures','destination_name':name,
                    'automated':True,'replace_existing':True,'save':False,'factory':unreal.TextureFactory()}.items():task.set_editor_property(k,v)
        asset_tools.import_asset_tasks([task]);obj=assets.load_asset(destination)
        if not isinstance(obj,unreal.Texture2D):raise RuntimeError('Texture import failed '+str(path))
        # A mostly blue outfit can trigger the factory's normal-map heuristic.
        # Change compression first: normal compression otherwise forces sRGB off.
        obj.set_editor_property('compression_settings',unreal.TextureCompressionSettings.TC_NORMALMAP if normal else unreal.TextureCompressionSettings.TC_DEFAULT)
        obj.set_editor_property('srgb',not normal)
        if normal:obj.set_editor_property('flip_green_channel',True)
        obj.set_editor_property('max_texture_size',2048)
        obj.set_editor_property('never_stream',False)
        save(obj)
        if bool(obj.get_editor_property('srgb'))!=bool(not normal):raise RuntimeError('Unexpected texture color space '+destination)
        imported_textures[key]=obj;return obj
    def create_material(variant,kind,settings):
        name='M_Citizen'+variant+'_'+kind;path=PREFIX+'/Materials/'+name
        mat=assets.load_asset(path) if assets.does_asset_exist(path) else asset_tools.create_asset(name,PREFIX+'/Materials',unreal.Material,unreal.MaterialFactoryNew())
        edit.delete_all_material_expressions(mat)
        mat.set_editor_property('blend_mode',unreal.BlendMode.BLEND_MASKED if kind=='Hair' else unreal.BlendMode.BLEND_OPAQUE)
        mat.set_editor_property('two_sided',kind=='Hair')
        mat.set_editor_property('shading_model',unreal.MaterialShadingModel.MSM_SUBSURFACE if kind=='Skin' else unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        mat.set_editor_property('dithered_lod_transition',True)
        if kind=='Hair':mat.set_editor_property('opacity_mask_clip_value',.27)
        edit.set_base_material_usage(mat,unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH,True)
        def node(cls,**props):
            n=edit.create_material_expression(mat,cls,0,0)
            for k,v in props.items():n.set_editor_property(k,v)
            return n
        def link(a,b,pin='',out=''):
            if not edit.connect_material_expressions(a,out,b,pin):raise RuntimeError('Material link failed '+name)
        def output(a,p,out=''):
            if not edit.connect_material_property(a,out,p):raise RuntimeError('Material output failed '+name)
        if kind=='Skin':source=SOURCE/'system'/'skins'/settings['skin'];normal=None
        elif kind=='Cloth':source=SOURCE/'system'/'clothes'/settings['outfit']/(settings['outfit']+'_diffuse.png');normal=source.with_name(settings['outfit']+'_normal.png')
        elif kind=='Boots':source=SOURCE/'system'/'clothes'/'shoes01'/'shoes01_diffuse.png';normal=source.with_name('shoes01_normal.png')
        elif kind=='Hair':source=SOURCE/'system'/'hair'/settings['hair']/(settings['hair']+'_diffuse.png');normal=None
        else:source=SOURCE/'brown_eye.png';normal=None
        sampled=node(unreal.MaterialExpressionTextureSample,texture=texture(source),sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
        tint=node(unreal.MaterialExpressionVectorParameter,parameter_name='Tint',default_value=unreal.LinearColor(1,1,1,1))
        color=node(unreal.MaterialExpressionMultiply);link(sampled,color,'A');link(tint,color,'B');output(color,unreal.MaterialProperty.MP_BASE_COLOR)
        if normal and normal.exists():output(node(unreal.MaterialExpressionTextureSample,texture=texture(normal,True),sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL),unreal.MaterialProperty.MP_NORMAL)
        rough={'Skin':.53,'Cloth':.78,'Boots':.58,'Hair':.69,'Eyes':.16}[kind]
        output(node(unreal.MaterialExpressionScalarParameter,parameter_name='Roughness',default_value=rough),unreal.MaterialProperty.MP_ROUGHNESS)
        output(node(unreal.MaterialExpressionConstant,r=.35 if kind=='Skin' else .22 if kind=='Cloth' else .45),unreal.MaterialProperty.MP_SPECULAR)
        if kind=='Hair':output(sampled,unreal.MaterialProperty.MP_OPACITY_MASK,'A')
        if kind=='Skin':
            scatter=node(unreal.MaterialExpressionMultiply,const_b=.35);link(color,scatter,'A');output(scatter,unreal.MaterialProperty.MP_SUBSURFACE_COLOR)
            output(node(unreal.MaterialExpressionConstant,r=.85),unreal.MaterialProperty.MP_OPACITY)
        edit.layout_material_expressions(mat)
        errors=edit.recompile_material(mat)
        if errors:raise RuntimeError(name+' shader errors '+str(errors))
        save(mat);return mat
    for record in records:
        variant=record['variant'];unreal.log('VOYAGER CHARACTER IMPORT '+variant)
        if materials_only:
            materials={kind:assets.load_asset(PREFIX+'/Materials/M_Citizen'+variant+'_'+kind) for kind in record['materials']}
            folder=PREFIX+'/Import/'+variant+'/Citizen'+variant+'/SkeletalMeshes/'
            objects=[assets.load_asset(folder+'Citizen'+variant)]
            objects.extend(assets.load_asset(folder+'Citizen'+variant+'A_Citizen'+variant+'_'+clip) for clip in record['animations'])
        else:
            materials={kind:assets.load_asset(PREFIX+'/Materials/M_Citizen'+variant+'_'+kind) if clips_only else create_material(variant,kind,record['settings']) for kind in record['materials']}
            task=unreal.AssetImportTask()
            for k,v in {'filename':str(ROOT/record['source']),'destination_path':PREFIX+'/Import/'+variant,
                        'automated':True,'replace_existing':True,'save':False}.items():task.set_editor_property(k,v)
            asset_tools.import_asset_tasks([task])
            objects=task.get_objects()
        if any(v is None for v in materials.values()) or any(o is None for o in objects):raise RuntimeError('Missing saved character input '+variant)
        unreal.log('VOYAGER CHARACTER OBJECTS '+str([(o.get_class().get_name(),o.get_path_name()) for o in objects]))
        meshes=[o for o in objects if isinstance(o,unreal.SkeletalMesh)]
        if len(meshes)!=1:raise RuntimeError('Expected one skeletal mesh for '+variant+', got '+str(len(meshes)))
        # Keep Interchange's deterministic source paths. Moving freshly imported
        # objects creates redirectors that collide with the next automated import.
        mesh=meshes[0]
        # Native skeletal reduction preserves skin weights, clothing and UV seams.
        if not materials_only and not mesh_edit.regenerate_lod(mesh,3):raise RuntimeError('Skeletal LOD generation failed '+variant)
        # An Unreal Array yields copies of UStruct entries while iterating.
        # Convert to a real Python list before changing material interfaces.
        slots=list(mesh.get_editor_property('materials'))
        slot_names=[]
        for slot in slots:
            slot_name=str(slot.get_editor_property('material_slot_name'))
            kind=next((k for k in record['materials'] if k.lower() in slot_name.lower()),None)
            if kind is None:raise RuntimeError('Unknown character material slot '+slot_name)
            if not audit_only:slot.set_editor_property('material_interface',materials[kind])
            slot_names.append(kind)
        if not audit_only:mesh.set_editor_property('materials',slots)
        if len(slots)!=5:raise RuntimeError('Expected5 character material slots')
        # UE5.8 keeps LODInfo private; native RegenerateLOD creates the standard
        # progressive reduction and screen-size settings through source models.
        if not audit_only:save(mesh)
        assigned=[s.get_editor_property('material_interface').get_path_name() for s in mesh.get_editor_property('materials')]
        expected=[materials[k].get_path_name() for k in slot_names]
        if assigned!=expected:raise RuntimeError('Assigned character materials did not persist '+str(assigned))
        texture_paths=set()
        for mat in materials.values():
            if not (ROOT/'Content'/Path(mat.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')).is_file():raise RuntimeError('Material package missing on disk '+mat.get_path_name())
            for texture in edit.get_used_textures(mat):
                texture_paths.add(texture.get_path_name())
                if not (ROOT/'Content'/Path(texture.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')).is_file():raise RuntimeError('Texture package missing on disk '+texture.get_path_name())
        clips={}
        for obj in objects:
            if not isinstance(obj,unreal.AnimSequence):continue
            clip=next((c for c in record['animations'] if obj.get_name().endswith('_'+c)),None)
            if not clip:raise RuntimeError('Unknown animation '+obj.get_name())
            if not audit_only:save(obj)
            clips[clip]=obj.get_path_name()
        if len(clips)!=len(record['animations']):raise RuntimeError('Missing animation clips for '+variant+', got '+str(clips))
        for obj in objects:
            if not audit_only and isinstance(obj,(unreal.Skeleton,unreal.PhysicsAsset)):save(obj)
        bounds=mesh.get_bounds()
        entry={'variant':variant,'mesh':mesh.get_path_name(),'animations':clips,'slots':slot_names,'material_paths':assigned,'texture_paths':sorted(texture_paths),
               'height_cm':bounds.box_extent.z*2,'lod_vertices':[mesh_edit.get_num_verts(mesh,i) for i in range(3)],
               'source_triangles':record['triangles'],'source_bones':record['bones']}
        if not 160<entry['height_cm']<195:raise RuntimeError('Character axis/scale mismatch '+str(entry))
        results.append(entry);unreal.log('VOYAGER CHARACTER READY '+json.dumps(entry))
    REPORT.write_text(json.dumps({'status':'success','characters':results,'source_manifest':'Art/Characters/sources.json'},indent=2))
    unreal.log('VOYAGER CHARACTERS SUCCESS:3 clothed humanoids,30 clips,3 LODs per mesh')

def main():
    if '--fetch' in sys.argv or '--prepare' in sys.argv:
        fetch_sources()
        if '--prepare' in sys.argv:prepare_characters()
        return
    if '--geometry' in sys.argv:prepare_characters();return
    import unreal
    try:import_characters()
    except Exception:
        REPORT.write_text(json.dumps({'status':'failed','error':traceback.format_exc()},indent=2))
        unreal.log_error('VOYAGER CHARACTERS FAILED\n'+traceback.format_exc());raise

if __name__=='__main__':main()
