"""CI-only actual inventory/large-prop collision policy, independent of renderer."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS') != 'true':raise SystemExit('Native checks must run on GitHub Actions')
root=Path(__file__).resolve().parents[1]
t=(root/'src/xrGame/PhysicsShellHolder.cpp').read_text(encoding='utf-8')
a=t.index('static bool netcoop_inventory_obstacle(');b=t.index('static void netcoop_item_actor_contact(',a)
native=t[a:b]
contact=t[b:t.index('void CPhysicsShellHolder::netcoop_apply_debris_collision()',b)]
assert 'shell->add_ObjectContactCallback(netcoop_item_actor_contact);' in t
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
#include <set>
using LPCSTR=const char*;
template<class T>T _max(T a,T b){return a>b?a:b;}
struct Fvector{float x=0,y=0,z=0;void sub(const Fvector&a,const Fvector&b){x=a.x-b.x;y=a.y-b.y;z=a.z-b.z;}};
bool _valid(const Fvector&v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
struct Fbox{Fvector min,max={.7f,1.05f,.7f};};struct Vis{Fbox box;};struct Visual{Vis data;Vis&getVisData(){return data;}};
struct CPhysicsShellHolder{virtual~CPhysicsShellHolder()=default;::Visual visual;bool shown=true;std::string section="barrel";
 ::Visual*Visual(){return shown?&visual:nullptr;}const std::string&cNameSect(){return section;}};
struct CInventoryItem{virtual~CInventoryItem()=default;};
struct Item:CPhysicsShellHolder,CInventoryItem{};
struct CWeapon:Item{};struct CCustomOutfit:Item{};struct CHelmet:Item{};struct CMissile:Item{};struct CEatableItem:Item{};struct CCustomRocket:Item{};
struct CActor:CPhysicsShellHolder{bool remote=true;};
template<class T>T smart_cast(CPhysicsShellHolder*h){return dynamic_cast<T>(h);}
struct Settings{std::map<std::string,bool> overrides;bool line_exist(LPCSTR s,LPCSTR){return overrides.count(s)>0;}
 bool r_bool(LPCSTR s,LPCSTR){return overrides.at(s);}}settings;
Settings*pSettings=&settings;
struct SGameMtl{};
struct dxGeomUserData{CPhysicsShellHolder*ph_ref_object=nullptr;};
struct Geometry{dxGeomUserData*data=nullptr;};
struct dContact{struct{Geometry*g1=nullptr,*g2=nullptr;}geom;};
dxGeomUserData*PHRetrieveGeomUserData(Geometry*g){return g?g->data:nullptr;}
std::set<const CPhysicsShellHolder*>live;
bool PHIsShellHolderLive(const CPhysicsShellHolder*h){return live.count(h)>0;}
namespace netcoop{bool enabled_value=true,client=false;bool enabled(){return enabled_value;}bool pure_client(){return client;}
bool server_player_copy(const CActor*a){return a&&a->remote;}}
'''+native+contact+r'''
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
 settings.overrides.clear();
 // Actual contact callback: only loose loot vs a network-positioned player
 // is replaced by the separate authority foot push; floor contact stays.
 CActor player;Item loose;loose.visual.data.box.max={.1f,.1f,.1f};
 dxGeomUserData item_data{&loose},actor_data{&player};Geometry item_geom{&item_data},actor_geom{&actor_data};
 dContact hit;hit.geom={&item_geom,&actor_geom};live={&loose,&player};
 bool collide=true;netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(!collide);
 hit.geom={&actor_geom,&item_geom};collide=true;netcoop_item_actor_contact(collide,false,hit,nullptr,nullptr);assert(!collide);
 collide=false;netcoop_item_actor_contact(collide,false,hit,nullptr,nullptr);assert(!collide);
 hit.geom={&item_geom,nullptr};collide=true;netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(collide);
 hit.geom={&item_geom,&actor_geom};player.remote=false;collide=true;netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(collide);player.remote=true;
 live.erase(&player);netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(collide);live.insert(&player);
 netcoop::client=true;netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(collide);netcoop::client=false;
 netcoop::enabled_value=false;netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(collide);netcoop::enabled_value=true;
 CCustomRocket rocket;
 for(CPhysicsShellHolder*h:{static_cast<CPhysicsShellHolder*>(&thrown),static_cast<CPhysicsShellHolder*>(&rocket),static_cast<CPhysicsShellHolder*>(&opted_out),&ordinary_prop}){
  item_data.ph_ref_object=h;live.insert(h);collide=true;netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(collide);
 }
 CPhysicsShellHolder npc;actor_data.ph_ref_object=&npc;live.insert(&npc);item_data.ph_ref_object=&loose;
 collide=true;netcoop_item_actor_contact(collide,true,hit,nullptr,nullptr);assert(collide);
 puts("PASS actual large inventory collider and authority contact: barrels solid, ordinary loot, gear/projectile exclusions, invalid bounds, overrides; remote teleport capsule excluded only from loose loot, static/NPC/SP/client/dead metadata retained");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'obstacle.cpp';exe=Path(tmp)/('obstacle.exe' if os.name=='nt' else 'obstacle');cpp.write_text(source,encoding='utf-8')
    command=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else
        ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(command,cwd=tmp,check=True);subprocess.run([str(exe)],cwd=tmp,check=True)
