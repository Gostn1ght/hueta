"""CI-only actual inventory/large-prop collision policy, independent of renderer."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS') != 'true':raise SystemExit('Native checks must run on GitHub Actions')
root=Path(__file__).resolve().parents[1]
t=(root/'src/xrGame/PhysicsShellHolder.cpp').read_text(encoding='utf-8')
a=t.index('static bool netcoop_inventory_obstacle(');b=t.index('void CPhysicsShellHolder::netcoop_apply_debris_collision()',a)
native=t[a:b]
box_header=(root/'src/xrCore/_fbox.h').read_text(encoding='utf-8')
assert 'Tvector min;' in box_header and 'Tvector max;' in box_header
update=t[t.index('void CPhysicsShellHolder::netcoop_physics_update()'):t.index('float CPhysicsShellHolder::EffectiveGravity()')]
assert 'const bool obstacle = netcoop_inventory_obstacle(this);' in update
assert 'set(CLClassBits(1) << 5, !obstacle)' in update
source=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <map>
using LPCSTR=const char*;
template<class T>T _max(T a,T b){return a>b?a:b;}
struct Fvector{float x=0,y=0,z=0;void sub(const Fvector&a,const Fvector&b){x=a.x-b.x;y=a.y-b.y;z=a.z-b.z;}};
bool _valid(const Fvector&v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
struct Fbox{Fvector min,max={.7f,1.05f,.7f};};struct Vis{Fbox box;};struct Visual{Vis data;Vis&getVisData(){return data;}};
struct CPhysicsShellHolder{virtual~CPhysicsShellHolder()=default;::Visual visual;bool shown=true;std::string section="barrel";
 ::Visual*Visual(){return shown?&visual:nullptr;}const std::string&cNameSect(){return section;}};
struct CInventoryItem{virtual~CInventoryItem()=default;};
struct Item:CPhysicsShellHolder,CInventoryItem{};
struct CWeapon:Item{};struct CCustomOutfit:Item{};struct CHelmet:Item{};struct CMissile:Item{};struct CEatableItem:Item{};
template<class T>T smart_cast(CPhysicsShellHolder*h){return dynamic_cast<T>(h);}
struct Settings{std::map<std::string,bool> overrides;bool line_exist(LPCSTR s,LPCSTR){return overrides.count(s)>0;}
 bool r_bool(LPCSTR s,LPCSTR){return overrides.at(s);}}settings;
Settings*pSettings=&settings;
'''+native+r'''
int main(){
 Item barrel;assert(netcoop_inventory_obstacle(&barrel));
 barrel.visual.data.box.max={1,.8f,.35f};assert(netcoop_inventory_obstacle(&barrel));
 barrel.visual.data.box.max={.2f,.2f,.2f};assert(!netcoop_inventory_obstacle(&barrel));
 barrel.visual.data.box.max={.2f,2,.4f};assert(!netcoop_inventory_obstacle(&barrel));
 barrel.visual.data.box.max={.4f,.4f,.4f};assert(!netcoop_inventory_obstacle(&barrel));
 barrel.visual.data.box.max={.7f,1.05f,.7f};barrel.shown=false;assert(!netcoop_inventory_obstacle(&barrel));barrel.shown=true;
 barrel.visual.data.box.min={-1,-1,-1};barrel.visual.data.box.max={-.3f,.05f,-.3f};assert(netcoop_inventory_obstacle(&barrel));
 barrel.visual.data.box.max.x=std::numeric_limits<float>::quiet_NaN();assert(!netcoop_inventory_obstacle(&barrel));
 CWeapon weapon;CCustomOutfit armour;CHelmet helmet;CMissile thrown;CEatableItem food;
 for(CPhysicsShellHolder*h:{static_cast<CPhysicsShellHolder*>(&weapon),static_cast<CPhysicsShellHolder*>(&armour),static_cast<CPhysicsShellHolder*>(&helmet),static_cast<CPhysicsShellHolder*>(&thrown),static_cast<CPhysicsShellHolder*>(&food)})assert(!netcoop_inventory_obstacle(h));
 CPhysicsShellHolder ordinary_prop;assert(!netcoop_inventory_obstacle(&ordinary_prop)); // its existing solid prop policy is unchanged
 settings.overrides["barrel"]=false;Item opted_out;assert(!netcoop_inventory_obstacle(&opted_out));
 settings.overrides["barrel"]=true;assert(netcoop_inventory_obstacle(&weapon));
 puts("PASS actual large inventory collider policy: explosive/decor-sized barrels, thin/small loot, gear/projectile exclusions, missing/invalid bounds, offset boxes, explicit overrides and ordinary props");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'obstacle.cpp';exe=Path(tmp)/('obstacle.exe' if os.name=='nt' else 'obstacle');cpp.write_text(source,encoding='utf-8')
    command=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else
        ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(command,cwd=tmp,check=True);subprocess.run([str(exe)],cwd=tmp,check=True)
