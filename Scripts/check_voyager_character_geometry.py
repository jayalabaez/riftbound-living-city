"""Read back generated skinned character data; no Unreal or source mutations.

Ground contact and planted feet are judged on the skinned mesh itself. The clips roll each shoe
over its sole (heel strike, foot flat, heel rise), so what must stay put during a stance is the
part of the sole touching the floor, not the ankle. The run has a flight phase, when neither
foot is down. Scripts/check_voyager_character_joints.py audits the joints and the motion itself.
"""
from pathlib import Path
import json
import numpy as np
from scipy.spatial.transform import Rotation

ROOT=Path(__file__).resolve().parents[1]
CONTACT=.02
STRIDE={'Walk':1.24,'Run':2.10}   # cm of travel per cycle / 100, as VoyagerCitizenVisuals.cpp advances them

def inspect(path):
    data=json.loads(path.read_text());blob=(path.parent/data['buffers'][0]['uri']).read_bytes()
    def read(index):
        a=data['accessors'][index];v=data['bufferViews'][a['bufferView']]
        width={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}[a['type']]
        return np.frombuffer(blob,dtype={5126:'<f4',5123:'<u2',5125:'<u4'}[a['componentType']],count=a['count']*width,
                             offset=v.get('byteOffset',0)+a.get('byteOffset',0)).reshape(a['count'],width)
    nodes=data['nodes'];parents={c:i for i,n in enumerate(nodes) for c in n.get('children',[])}
    joints=data['skins'][0]['joints'];inverse=read(data['skins'][0]['inverseBindMatrices']).reshape(-1,4,4).transpose(0,2,1)
    points=[];indices=[];weights=[]
    for part in data['meshes'][0]['primitives']:
        a=part['attributes'];points.append(read(a['POSITION']));indices.append(read(a['JOINTS_0']));weights.append(read(a['WEIGHTS_0']))
    points=np.concatenate(points).astype(float);indices=np.concatenate(indices).astype(int);weights=np.concatenate(weights).astype(float)
    eyes=data['meshes'][0]['primitives'][4];uv=read(eyes['attributes']['TEXCOORD_0'])
    assert not np.any((uv[:,0]>.87)&(uv[:,1]>.87)), 'Opaque corneal atlas patch retained'
    assert {a['name'].split('_')[-1] for a in data['animations']}=={'Idle','Walk','Run','Talk','Death','Aim','Sit','Sleep','Eat','Drink'}, 'Unexpected character clip set'
    dominant=indices[np.arange(len(indices)),np.argmax(weights,axis=1)]
    foot={side:dominant==joints.index(next(i for i,n in enumerate(nodes) if n['name']=='foot_'+side)) for side in ('L','R')}
    result={'variant':path.stem,'opaque_cornea_removed':True,'clips':{}}
    for clip in data['animations']:
        name=clip['name'].split('_')[-1]
        if name not in ('Walk','Run','Death'):continue
        tracks={}
        for channel in clip['channels']:
            sampler=clip['samplers'][channel['sampler']];times=read(sampler['input'])[:,0]
            tracks[(channel['target']['node'],channel['target']['path'])]=read(sampler['output'])
        skins=[]
        for frame in range(len(times)):
            world=[]
            for i,n in enumerate(nodes):
                matrix=np.eye(4)
                matrix[:3,3]=tracks.get((i,'translation'),[n.get('translation',[0,0,0])]*len(times))[frame]
                if (i,'rotation') in tracks:matrix[:3,:3]=Rotation.from_quat(tracks[(i,'rotation')][frame]).as_matrix()
                world.append(world[parents[i]]@matrix if i in parents else matrix)
            skin=np.asarray([world[i] for i in joints])@inverse
            blend=np.einsum('nk,nkij->nij',weights,skin[indices])
            skins.append(np.einsum('nij,nj->ni',blend[:,:3,:3],points)+blend[:,:3,3])
        clearances=[float(s[:,1].min()) for s in skins]
        grounded=sum(1 for c in clearances if c<CONTACT+.001)/len(clearances)
        # Nothing sinks more than a millimetre; walking and dying always keep something on the
        # floor, a run leaves it between strides.
        assert min(clearances)>CONTACT-.001,(path.stem,name,'sinks through the floor',min(clearances))
        assert grounded==1. if name!='Run' else grounded>=.7,(path.stem,name,'floor contact',grounded)
        report={'frames':len(times),'minimum_clearance_cm':min(clearances)*100,'maximum_clearance_cm':max(clearances)*100,
                'frames_on_floor':grounded}
        if name!='Death':
            ground=STRIDE[name]/(len(times)-1);worst=0.
            for side in ('L','R'):
                for frame in range(len(times)-1):
                    a=skins[frame][foot[side]];b=skins[frame+1][foot[side]]
                    touching=(a[:,1]<CONTACT+.003)&(b[:,1]<CONTACT+.003)
                    if touching.sum()<3:continue
                    moved=np.median((b-a)[touching],axis=0)
                    worst=max(worst,float(np.hypot(moved[0],moved[2]+ground)))
            report['worst_stance_slip_per_frame_cm']=worst*100
            assert worst<.006,(path.stem,name,'stance slipping',worst)
        result['clips'][name]=report
    return result

if __name__=='__main__':
    results=[inspect(path) for path in sorted((ROOT/'Art/Characters/Generated').glob('Citizen*.gltf'))]
    assert len(results)==3
    report=ROOT/'Saved/VoyagerCharacterGaitReport.json';report.write_text(json.dumps({'status':'passed','characters':results},indent=2))
    print(json.dumps(results,indent=2));print('PASS: eye shell removal, all locomotion/death ground contact and stance motion; '+str(report))
