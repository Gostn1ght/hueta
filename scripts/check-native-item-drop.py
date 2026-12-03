"""CI-only drop burst placement and native inventory/activation integration."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS')!='true':
    raise SystemExit('Native checks must run in GitHub Actions')
root=Path(__file__).resolve().parents[1]
layout=(root/'src/xrGame/netcoop_drop_layout.h').read_text(encoding='utf-8').replace('#pragma once','')
inventory=(root/'src/xrGame/Inventory.cpp').read_text(encoding='latin-1')
drop=inventory[inventory.index('bool CInventory::DropItem('):inventory.index('bool CInventory::DropItem(')+12000]
assert drop.index('m_netcoop_drop_layout.reserve')<drop.index('m_all.erase(')
assert 'drop_velocity.mul(forward, .45f)' in drop and 'velocity.y += 1.5f' not in drop
assert '!dont_create_shell && drop_actor && drop_actor->g_Alive()' in drop
assert 'drop_holder->netcoop_set_throw(drop_start, drop_velocity)' in drop
assert 'netcoop_drop_envelope(pObj)' in drop and 'netcoop_drop_envelope(other)' in drop
begin=inventory.index('static float netcoop_drop_envelope(')
envelope=inventory[begin:inventory.index('bool CInventory::DropItem(',begin)]
shell=(root/'src/xrGame/PhysicsShellHolder.cpp').read_text(encoding='latin-1')
assert 'spin.set(0.12f, 0.06f, 0.18f)' in shell
source=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
using u32=unsigned;
template<class T>T _min(T a,T b){return a<b?a:b;}
template<class T>T _max(T a,T b){return a>b?a:b;}
bool _valid(float f){return std::isfinite(f);}
struct Fvector{float x=0,y=0,z=0;float distance_to(const Fvector&v)const{return std::sqrt((x-v.x)*(x-v.x)+(y-v.y)*(y-v.y)+(z-v.z)*(z-v.z));}};
struct CObject{bool visual=true;Fvector position,center;float radius=.5f;
 void*Visual(){return visual?this:nullptr;}void Center(Fvector&v){v=center;}float Radius(){return radius;}const Fvector&Position(){return position;}};
'''+envelope+layout+r'''
int main(){
 CObject offset;offset.position={10,0,10};offset.center={10.75f,0,10};
 assert(netcoop_drop_envelope(&offset)==1.25f);offset.visual=false;assert(netcoop_drop_envelope(&offset)<0);
 NetcoopDropLayout burst;Fvector origin={10,1,10},forward={0,0,1},out;
 std::vector<Fvector> placed;
 bool stacked=false;
 for(int i=0;i<128;++i){
  assert(burst.reserve(100,.08f,origin,forward,out,[](const Fvector&,float){return true;}));
  for(const auto&p:placed)assert(p.distance_to(out)>=.2f-1e-5f);
  assert(out.y>=origin.y&&out.y<=origin.y+2.5f&&out.z>origin.z);
  stacked=stacked||out.y>origin.y+.01f;placed.push_back(out);
 }
 assert(stacked); // a pile, rather than a single-height rectangular carpet
 // Reset after a quiet half-second; an inventory instance owns its own burst.
 assert(burst.reserve(1000,.08f,origin,forward,out,[](const Fvector&,float){return true;}));
 assert(out.distance_to(placed.front())<1e-5f);
 NetcoopDropLayout other;
 assert(other.reserve(100,.08f,origin,forward,out,[](const Fvector&,float){return true;}));
 assert(out.distance_to(placed.front())<1e-5f);
 // Existing items and walls reject candidate positions before reservation.
 NetcoopDropLayout blocked;
 assert(!blocked.reserve(100,.08f,origin,forward,out,[](const Fvector&,float){return false;}));
 assert(blocked.reserve(100,.08f,origin,forward,out,[](const Fvector&p,float){return p.z>=11.5f;}));
 assert(out.z>=11.5f);
 assert(!blocked.reserve(100,std::numeric_limits<float>::quiet_NaN(),origin,forward,out,[](const Fvector&,float){return true;}));
 assert(!blocked.reserve(100,-1.f,origin,forward,out,[](const Fvector&,float){return true;}));
 // Large weapons retain their real radius instead of being clipped to0.7m.
 NetcoopDropLayout mixed;std::vector<Fvector> big;
 for(int i=0;i<6;++i){assert(mixed.reserve(10,.9f,origin,forward,out,[](const Fvector&,float){return true;}));
  for(const auto&p:big){assert(p.distance_to(out)>=1.84f-1e-5f);}big.push_back(out);}
 // A ceiling rejects high candidates; reservations are not committed on refusal.
 NetcoopDropLayout ceiling;std::vector<Fvector> low;
 for(int i=0;i<80;++i){assert(ceiling.reserve(10,.08f,origin,forward,out,[](const Fvector&p,float r){return p.y+r<1.6f;}));
  for(const auto&p:low){assert(p.distance_to(out)>=.2f-1e-5f);}low.push_back(out);}
 Fvector north={1,0,0};NetcoopDropLayout turn;
 assert(turn.reserve(10,.08f,origin,north,out,[](const Fvector&,float){return true;}));assert(out.x>origin.x);
 // Unsigned clock rollover does not strand reservations forever.
 NetcoopDropLayout wrap;
 assert(wrap.reserve(0xffffff00u,.1f,origin,forward,out,[](const Fvector&,float){return true;}));
 const Fvector first=out;
 assert(wrap.reserve(1000,.1f,origin,forward,out,[](const Fvector&,float){return true;}));
 assert(out.distance_to(first)<1e-5f);
 std::puts("PASS native drop layout: separated 128-item pile, uncut large radii, ceiling/wall/existing-body rejection, direction, per-inventory state, timeout/rollover; gentle velocity wired before physical activation");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'drop.cpp';exe=Path(tmp)/('drop.exe' if os.name=='nt' else 'drop')
    cpp.write_text(source,encoding='utf-8')
    cmd=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else
         ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(cmd,cwd=tmp,check=True);subprocess.run([str(exe)],cwd=tmp,check=True)
