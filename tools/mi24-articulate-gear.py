"""Rebind the owner FBX study 171, using only existing textured parts.
Run from repo root with --source pointing at reference_main_gear_171/veh_mi24_pilot.ogf.
All working coordinates are X-Ray model space, Y up. No Blender/engine execution.
"""
import argparse,json
from pathlib import Path
import struct,numpy as np,hashlib
dest=Path('scripts/netcoop-overlay/client/meshes/dynamics/vehicles/mi24_lz/veh_mi24_pilot.ogf')
def chunks(b):
 d={};p=0
 while p<len(b):
  k,l=struct.unpack_from('<II',b,p);p+=8;assert k not in d;d[k]=b[p:p+l];p+=l
 assert p==len(b)
 return d
def bones(d):
 b=d[13];n=struct.unpack_from('<I',b)[0];p=4;ik=d[16];off=0;rows=[]
 for i in range(n):
  name,parent,_=b[p:].split(b'\0',2);p+=len(name)+len(parent)+2
  v=struct.unpack_from('<I',ik,off)[0];start=ik.index(0,off+4)+1;end=start+112+72+(4 if v else 0)+40
  rows.append((name.decode(),parent.decode(),b[p:p+60],ik[off:end]));p+=60;off=end
 assert p==len(b) and off==len(ik)
 return rows
def get(c):
 v=c[3];typ,n=struct.unpack_from('<II',v);assert typ==1 and len(v)==8+60*n
 return np.frombuffer(v,'<f4',offset=8).reshape(-1,15).copy(),np.frombuffer(c[4],'<u2',offset=4).reshape(-1,3)
def groups(v,t):
 p=list(range(len(v)))
 def find(i):
  while p[i]!=i:p[i]=p[p[i]];i=p[i]
  return i
 seen={}
 for i,a in enumerate(np.round(v[:,:3].astype(float),5)):
  k=tuple(a);p[i]=seen.setdefault(k,i)
 for a,b,c in t.tolist():
  p[find(b)]=find(a);p[find(c)]=find(a)
 labels=np.array([find(i)for i in range(len(p))])
 for k in np.unique(labels):
  ix=np.where(labels==k)[0];faces=t[labels[t[:,0]]==k]
  yield ix,faces

def encode(d):
 return b''.join(struct.pack('<II',k,len(b))+b for k,b in d.items())
def vec(x):return np.array(x,float)
def unit(v):return v/np.linalg.norm(v)
def rod(v,a,b,c,d,thickness):
 old=b-a;new=d-c;u=unit(old);w=unit(new)
 x,y,z=np.cross(u,w);K=np.array([[0,-z,y],[z,0,-x],[-y,x,0]])
 R=np.eye(3)+K+K@K/(1+u@w)
 M=R@(np.eye(3)*thickness+np.outer(u,u)*(np.linalg.norm(new)/np.linalg.norm(old)-thickness))
 v=v.copy();v[:,:3]=(v[:,:3]-a)@M.T+c
 for i in [3,6,9]:
  n=v[:,i:i+3]@(np.linalg.inv(M) if i==3 else M.T)
  v[:,i:i+3]=n/np.maximum(np.linalg.norm(n,axis=1,keepdims=True),1e-8)
 return v
def bbox(p):
 lo=p.min(0);hi=p.max(0);return (lo+hi)/2,(hi-lo)/2
def piece(c,v,t,bone):
 # Store each rigid group as an independent child with a fresh bounding volume.
 used,inv=np.unique(t.flatten(),return_inverse=True)
 v=v[used].copy();v.view('<u4')[:,14]=bone
 assert len(v)<65536
 c=c.copy();c[3]=struct.pack('<II',1,len(v))+v.tobytes()
 c[4]=struct.pack('<I',inv.size)+inv.astype('<u2').tobytes()
 p=v[:,:3];centre,size=bbox(p)
 c[1]=c[1][:4]+struct.pack('<10f',*p.min(0),*p.max(0),*centre,np.linalg.norm(size))
 return encode(c)
def build(source):
 raw=source.read_bytes()
 assert hashlib.sha256(raw).hexdigest()=='60526f76641a7b40e5740aab80382d563b974c735376455a13a2286f8b45f9d1'
 d=chunks(raw);rows=bones(d);meshes=chunks(d[9]);motion=chunks(d[14])
 assert len(rows)==16 and len(meshes)==29 and list(motion)==[0,1]
 parent=vec(struct.unpack_from('<3f',rows[1][3],len(rows[1][3])-28))
 boxes=json.loads(Path('docs/audit/167_MI24_COLLISION_QA.json').read_text())
 points={};bounds={};physical={};attachments={}
 # Both mains meet the nose tyre plane. The originals are exactly 0.72 m tall.
 floor=min(get(chunks(meshes[i]))[0][:,1].min() for i in [13,14,15])
 for idx,side in enumerate(('left','right')):
  sg=2*idx-1;first=10+idx*6;bone=5+idx
  def pt(x,y,z):return vec([sg*x,y,z])
  wheel=pt(1.515,float(floor)+.36,-2.62);axle=wheel-pt(.16,0,0)
  pivot=pt(.57,.03,-2.62);upper=pt(.77,1.10,-1.74);hinge=pt(.942,1.2135,-2.62)
  points[bone]=pivot
  old=pt(1.355,-.16,-1.984)
  physical[bone]=(wheel,vec([.16,.36,.36]))
  c=chunks(meshes[first]);v,t=get(c)
  parts=sorted(groups(v,t),key=lambda pair:min(pair[0]))
  assert [len(f) for _,f in parts]==[384,384,384,308]
  arms=[]
  for j,anchor in enumerate([pt(.4255,.9531,-.4512),pt(.4745,.2469,-1.6591)]):
   ix,faces=parts[j]
   v[ix]=rod(v[ix],anchor,old,pivot+vec([0,0,.49 if j==0 else -.49]),axle,.78)
   arms.append(faces)
  meshes[first]=piece(c,v,np.vstack(arms),bone)
  for k in (first+1,first+2):
   child=chunks(meshes[k]);verts,faces=get(child)
   verts[:,:3]+=wheel-pt(1.515,-.16,-1.984)
   meshes[k]=piece(child,verts,faces,bone)
  def append(part,head,data,faces):
   i=len(rows);rows.append((part+'_'+side,'root',None,rows[bone][3]));points[i]=head
   meshes[len(meshes)]=piece(c,data,faces,i)
  append('bay',hinge,v,parts[3][1])
  ix,faces=parts[2];along=unit(axle-upper)
  for label,start,end,scale in [('sleeve',upper,upper+.86*along,.81),('piston',axle-.85*along,axle,.48)]:
   u=v.copy();u[ix]=rod(u[ix],pt(.94,1.24,-2.35),old,start,end,scale)
   append(label,upper if label=='sleeve' else axle,u,faces)
  attachments[side]=dict(pivot=pivot.tolist(),axle=axle.tolist(),upper=upper.tolist(),door=hinge.tolist())
 # Nose gear returns exactly to its original stowed transform (+90 about X).
 points[7]=vec([0,.75,2.4])
 physical[7]=(vec([0,float(floor)+.255,2.406]),vec([.294,.255,.255]))
 d[9]=encode(meshes)
 for c in meshes.values():
  v,t=get(chunks(c));i=int(v.view('<u4')[0,14])
  if i in points:bounds.setdefault(i,[]).append(v[:,:3])
 names=bytearray(struct.pack('<I',len(rows)));physics=bytearray()
 tracks=bytearray(motion[1]);params=d[15];cut=params.index(b'glass_front_centre\0')+len(b'glass_front_centre\0')+4
 more=bytearray()
 for i,(name,par,obb,ik) in enumerate(rows):
  if i in points:
   head=points[i];centre,half=bbox(np.vstack(bounds[i]));ident=np.eye(3).flatten()
   obb=struct.pack('<15f',*ident,*(centre-head),*half)
   ik=bytearray(ik);pos=ik.index(0,4)+1
   centre,half=physical.get(i,(centre,half))
   struct.pack_into('<HH15f',ik,pos,1 if i in physical else 0,0 if i in physical else 4,*ident,*(centre-head),*half)
   struct.pack_into('<3ff3f',ik,len(ik)-28,*(head-parent),30 if i in physical else 0,*(centre-head))
   track=struct.pack('<B4h3f',2,0,0,0,32767,*(head-parent))
   if i<16:
    offset=len(motion[1])-(16-i)*21
    assert tracks[offset:offset+9]==track[:9]
    tracks[offset:offset+21]=track
   else:
    tracks.extend(track);more.extend(name.encode()+b'\0'+struct.pack('<I',i))
   if i in physical:
    # Legacy ray audit uses Blender X,Z,Y axes.
    boxes['shapes'][name]=dict(lo=(centre-half)[[0,2,1]].tolist(),hi=(centre+half)[[0,2,1]].tolist())
  names.extend(name.encode()+b'\0'+par.encode()+b'\0'+obb);physics.extend(ik)
 d[13]=names;d[16]=physics;motion[1]=tracks;d[14]=encode(motion)
 d[15]=params[:12]+struct.pack('<H',len(rows))+params[14:cut]+more+params[cut:]
 assert struct.unpack_from('<H',params,12)[0]==16 and len(bones(d))==22
 out=encode(d)
 boxes['ogf_sha256']=hashlib.sha256(out).hexdigest()
 return out,boxes
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--source',type=Path,required=True)
 data,qa=build(p.parse_args().source)
 dest.write_bytes(data)
 Path('docs/audit/167_MI24_COLLISION_QA.json').write_text(json.dumps(qa,indent=2)+'\n')
 print('Articulated OGF',len(data),qa['ogf_sha256'])

