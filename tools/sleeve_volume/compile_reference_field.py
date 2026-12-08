"""Compile the authored sleeve correction in anatomical bind coordinates."""
from argparse import ArgumentParser
from dataclasses import dataclass
from hashlib import sha256
from pathlib import Path
import struct

import numpy as np

ROLES=('Arm','Arm_H','Arm_Roll_H','ForeArm','ForeArm_H','ForeArm_Roll_H')
SIDES=('Left','Right')


class Binary:
    def __init__(self,data):
        self.data=data
        self.at=0

    def take(self,n):
        end=self.at+n
        if end>len(self.data):
            raise ValueError('Truncated geometry or reference field.')
        item=self.data[self.at:end]
        self.at=end
        return item

    def array(self,dtype,shape):
        size=int(np.prod(shape))
        return np.frombuffer(self.take(size*np.dtype(dtype).itemsize),dtype).reshape(shape)

    def count(self):
        return int(self.array('<u4',(1,))[0])

    def name(self):
        return self.take(self.count()).decode('ascii')


@dataclass
class Geometry:
    points: np.ndarray
    faces: np.ndarray
    names: list
    bind: np.ndarray
    slots: np.ndarray
    weights: np.ndarray
    digest: str = ''


@dataclass
class Reference:
    geometry: Geometry
    edges: np.ndarray
    recipes: tuple
    upper: np.ndarray
    masks: np.ndarray
    weld: np.ndarray


def checked_payload(path,magic):
    raw=Binary(path.read_bytes())
    if raw.take(8)!=magic:
        raise ValueError(f'{path.name}: invalid file signature')
    length=raw.count()
    token=raw.take(32)
    payload=raw.take(length)
    if raw.at!=len(raw.data) or sha256(payload).digest()!=token:
        raise ValueError(f'{path.name}: invalid payload length or SHA-256')
    return Binary(payload),token.hex()


def load_mesh(path):
    r,digest=checked_payload(path,b'GKMESH01')
    if path.stem!=digest:
        raise ValueError('Geometry file name differs from its payload SHA-256')
    v,b,n,s,index_format=(r.count() for _ in range(5))
    runs=r.array('<u4',(s,))
    if (not v or not b or not n or not s or n%3 or np.any(runs%3)
            or int(runs.sum())!=n or index_format not in (0,1)):
        raise ValueError('Invalid triangle submesh layout')
    points=r.array('<f4',(v,3))
    r.take(48*v)  # normals, tangents, UV0 and UV1, and packed vertex colors
    faces=r.array('<u4',(n//3,3))
    slots=r.array('<u4',(v,4))
    weights=r.array('<f4',(v,4))
    bind=r.array('<f4',(b,4,4))
    names=[r.name() for _ in range(b)]
    if r.at!=len(r.data) or faces.max()>=v or slots.max()>=b or len(set(names))!=b:
        raise ValueError('Invalid target vertex or bone stream')
    return Geometry(points,faces,names,bind,slots,weights,digest)


def load_reference(mesh,upper):
    r,_=checked_payload(mesh,b'GKSLV001')
    v,n,b,j,original_count,weld_count,tracks=(r.count() for _ in range(7))
    metadata=[r.name() for _ in range(7)]
    r.take(8*4)
    points=r.array('<f4',(v,3))
    r.take(48*v)  # normals, tangents, UV0 and UV1, and packed vertex colors
    faces=r.array('<u4',(n//3,3))
    slots=r.array('<u4',(v,4))
    edge=r.array('<u4',(v,4))
    weights=r.array('<f4',(v,4))
    bind=r.array('<f4',(b,4,4))
    r.take(4*(v+original_count))
    weld=r.array('<u4',(v,))
    r.take(4*weld_count)
    masks=r.array('<f4',(2,v))
    names=[r.name() for _ in range(b)]
    recipes=[]
    for _ in range(j):
        donor,axis,station=struct.unpack('<IIf',r.take(12))
        side=1 if names[donor].startswith('Right') else 0
        recipes.append((side,donor,axis,station))
    for _ in range(tracks):
        [r.name() for _ in range(3)]
        r.take(4)
        r.take(8*r.count())
    if r.at!=len(r.data) or len(metadata)!=7:
        raise ValueError('Reference field stream did not end at its expected boundary')
    leading,*lines=upper.read_text(encoding='ascii').splitlines()
    assert leading=='GKUpperTwist01 99' and len(lines)==99
    painted=np.zeros(v,dtype='<f4')
    for line in lines:
        i,weight=line.split()
        painted[int(i)]=float(weight)
    return Reference(Geometry(points,faces,names,bind,slots,weights),edge,tuple(recipes),painted,masks,weld)


def normalize(v):
    length=np.linalg.norm(v)
    if length<1e-8:
        raise ValueError('Cannot form a nondegenerate arm rest frame')
    return v/length


def coordinates(g,side):
    bind=dict(zip(g.names,np.linalg.inv(g.bind.astype(float))))
    origin=lambda n:bind[n][:3,3]
    e=origin(side+'ForeArm')
    delta=e-origin(side+'Arm')
    axial=normalize(delta)
    torso=normalize(origin('Spine2')-origin('Hips'))
    across=normalize(origin('RightArm')-origin('LeftArm'))
    front=normalize(np.cross(across,torso))
    up=normalize(torso-axial*(torso@axial))
    normal=normalize(front-axial*(front@axial)-up*(front@up))
    frame=np.column_stack((axial,up,normal))
    return (g.points.astype(float)-e)@frame/np.linalg.norm(delta)


def native_masks(g):
    right_left_mask=np.zeros(len(g.points))
    own=np.zeros_like(right_left_mask)
    matrices=np.linalg.inv(g.bind.astype(float))
    weights=g.weights.astype(float)
    for side in SIDES:
        ids=[g.names.index(side+role) for role in ROLES if side+role in g.names]
        elbow=matrices[g.names.index(side+'ForeArm'),:3,3]
        distance=1000.*np.linalg.norm(g.points.astype(float)-elbow,axis=1)
        taper=np.clip((75.-distance)/40.,0.,1.)
        taper=taper**2*(3.-2.*taper)
        coverage=(weights*np.isin(g.slots,ids)).sum(axis=1)
        right_left_mask=np.maximum(right_left_mask,taper*np.clip((coverage-.80)/.18,0.,1.))
        helper=side+'ForeArm_H'
        if helper in g.names:
            own=np.maximum(own,(weights*(g.slots==g.names.index(helper))).sum(axis=1))
    return np.array((right_left_mask,right_left_mask*(1.-own**3)),dtype='<f4')


def weld(points,slots,weights):
    seen={}
    result=[]
    for p,s,w in zip(points,slots,weights):
        influences=tuple(sorted((int(i),float(q)) for i,q in zip(s,w) if q>0.))
        key=(*p,influences)
        result.append(seen.setdefault(key,len(seen)))
    return np.asarray(result,dtype='<u4')


def closest(vertex, triangles):
    a,b,c=triangles.transpose(1,0,2)
    y,z,d=b-a,c-a,vertex-a
    yy=np.sum(y*y,axis=1);zz=np.sum(z*z,axis=1);yz=np.sum(y*z,axis=1)
    py=np.sum(d*y,axis=1);pz=np.sum(d*z,axis=1)
    den=yy*zz-yz*yz
    valid=den>1e-16
    q=np.divide(zz*py-yz*pz,den,out=np.zeros_like(den),where=valid)
    r=np.divide(yy*pz-yz*py,den,out=np.zeros_like(den),where=valid)
    planar=np.column_stack((1.-q-r,q,r))
    candidates=[planar]
    for s,t,i,j in ((a,b,0,1),(a,c,0,2),(b,c,1,2)):
        vec=t-s
        fraction=np.clip(np.sum((vertex-s)*vec,axis=1)/np.maximum(np.sum(vec*vec,axis=1),1e-16),0.,1.)
        coeff=np.zeros_like(planar)
        coeff[:,i]=1.-fraction
        coeff[:,j]=fraction
        candidates.append(coeff)
    coeff=np.asarray(candidates)
    points=np.einsum('cfi,fij->cfj',coeff,triangles)
    distance=np.sum((points-vertex)**2,axis=2)
    distance[0,(~valid)|(planar.min(axis=1)<0.)]=np.inf
    i,j=np.unravel_index(np.argmin(distance),distance.shape)
    return j,coeff[i,j],np.sqrt(distance[i,j])


class MaterialField:
    def __init__(self,source):
        self.source=source
        g=source.geometry
        self.xyz=coordinates(g,'Right')
        self.labels={}
        self.native={name:i for i,name in enumerate(g.names)}
        n=len(g.names)
        self.moved=np.any((source.edges!=g.slots)&(g.weights>0.),axis=1)
        actual_roles=[g.names.index('Right'+r) for r in ROLES]
        right=np.sum(g.weights*np.isin(g.slots,actual_roles),axis=1)>.5
        self.faces=g.faces[(np.max(np.abs(self.xyz[g.faces,0]),axis=1)<.48)&right[g.faces].any(axis=1)]
        self.triangles=self.xyz[self.faces]
        for role in ROLES:
            i=g.names.index('Right'+role)
            known=np.flatnonzero((g.slots==i)&(g.weights>0.))
            rows,columns=np.unravel_index(known,g.slots.shape)
            labels=source.edges[rows,columns]
            votes=np.zeros((len(g.points),1+len(source.recipes)))
            cat=np.where(labels<n,0,labels-n+1)
            np.add.at(votes,(rows,cat),g.weights[rows,columns])
            mass=votes.sum(axis=1)
            self.labels[role]=(votes, mass)
        self.donor_mass=self.labels['ForeArm_H'][1]
        self.twist=np.divide(source.upper,self.donor_mass,out=np.zeros_like(self.donor_mass),where=self.donor_mass>0.)
        self.source_key={}
        for i,position in enumerate(self.xyz):
            k=self.material_key(position,g,i,'Right')
            self.source_key.setdefault(k,i)
        mapped=self.faces[self.moved[self.faces].any(axis=1)]
        vectors=self.xyz[mapped[:,[1,2,0]]]-self.xyz[mapped]
        self.support=float(np.median(np.linalg.norm(vectors,axis=2)))

    @staticmethod
    def material_key(point,mesh,i,side):
        name=lambda n: 'Right'+n[4:] if side=='Left' and n.startswith('Left') else n
        skin=tuple(sorted((name(mesh.names[int(s)]),float(w))
                          for s,w in zip(mesh.slots[i],mesh.weights[i]) if w>0.))
        return (*np.round(point,10),skin)

    def compile(self,target,mirror_left):
        names=target.names
        recipes=[]
        remap={}
        v=len(target.points)
        n=len(names)
        adjusted=target.slots.copy()
        upper=np.zeros((2,v),dtype='<f4')
        for side in ('Right','Left') if mirror_left else ('Right',):
            side_id=SIDES.index(side)
            t=coordinates(target,side)
            roles={names.index(side+role):role for role in ROLES if side+role in names}
            hinge=(names.index(side+'ForeArm_H') if side+'ForeArm_H' in names else -1)
            for i,(old_side,donor,axis,station) in enumerate(self.source.recipes):
                role=self.source.geometry.names[donor][len('Right'):]
                donor_name=side+role
                if old_side==1 and donor_name in names:
                    remap[side_id,i]=n+len(recipes)
                    recipes.append((side_id,names.index(donor_name),axis,station))
            possible=(target.weights>0.)&np.isin(target.slots,list(roles))
            for i in np.flatnonzero(possible.any(axis=1)&(np.abs(t[:,0])<.48)):
                exact=self.source_key.get(self.material_key(t[i],target,i,side))
                if exact is None:
                    j,bary,error=closest(t[i],self.triangles)
                    idx=self.faces[j]
                else:
                    idx=np.array([exact])
                    bary=np.array([1.])
                    error=0.
                w=target.weights[i,target.slots[i]==hinge].sum()
                upper[side_id,i]=w*(bary@self.twist[idx])
                for k in np.flatnonzero(possible[i]):
                    role=roles[int(target.slots[i,k])]
                    vote,_=self.labels[role]
                    q=bary@vote[idx]
                    label=int(np.argmax(q))
                    index=remap.get((side_id,label-1))
                    if index is not None and q[label]>.5*q.sum() and error<=self.support:
                        adjusted[i,k]=index
        return adjusted,upper,tuple(recipes)


def pack(path,geometry,edge,upper,recipes):
    v=len(geometry.points)
    head=struct.pack('<8sI',b'GKSRCP01',v)
    payload=(head+np.asarray(edge,dtype='<u4').tobytes()+np.asarray(upper,dtype='<f4').tobytes()+
             struct.pack('<I',len(recipes))+
             b''.join(struct.pack('<IIIf',*recipe) for recipe in recipes))
    path.write_bytes(payload)
    return sha256(payload).hexdigest()


def verify(field):
    source=field.source
    edge,upper,recipes=field.compile(source.geometry,False)
    np.testing.assert_array_equal(edge,source.edges)
    np.testing.assert_array_equal(upper[1],source.upper)
    np.testing.assert_array_equal(native_masks(source.geometry),source.masks)
    np.testing.assert_array_equal(weld(source.geometry.points,edge,source.geometry.weights),source.weld)
    assert recipes==source.recipes


def main():
    parser=ArgumentParser(description=__doc__)
    parser.add_argument('--reference-volume',required=True,type=Path)
    parser.add_argument('--reference-upper',required=True,type=Path)
    parser.add_argument('--reference-right-only',action='store_true')
    parser.add_argument('mesh',nargs='+',type=Path)
    args=parser.parse_args()
    field=MaterialField(load_reference(args.reference_volume,args.reference_upper))
    verify(field)
    print('Reference Edge3, right upper field, masks and weld matched exactly.',flush=True)
    for path in args.mesh:
        target=load_mesh(path)
        edge,upper,recipes=field.compile(target,not args.reference_right_only)
        output=path.with_suffix('.gkrecipe')
        digest=pack(output,target,edge,upper,recipes)
        moved=np.any((edge!=target.slots)&(target.weights>0.),axis=1)
        print(output.name,len(target.points),'affected Edge3 vertices',int(moved.sum()),
              'meaningful left/right upper',np.count_nonzero(upper>1e-5,axis=1),
              'recipes',len(recipes),'artifact SHA256',digest,flush=True)


if __name__=='__main__':
    main()
