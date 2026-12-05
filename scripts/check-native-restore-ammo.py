"""Actual ammo use/detach and CSE restore ownership guard; CI only.

Regression for a possible disappearing-original path, not proof of the section
or unique cause of B14 item23651. All live save inspection remains read only.
"""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]/'src/xrGame'
def method(file,signature):
 t=(root/file).read_text(encoding='utf-8');s=t.index(signature);end=t.index('{',s)+1;depth=1
 while depth:depth+=(t[end]=='{')-(t[end]=='}');end+=1
 return t[s:end]
source=r'''
#include <cassert>
#include <map>
using u16=unsigned short;using u32=unsigned;constexpr bool TRUE=true;
struct CSE_Abstract{u16 ID_Parent=65535;};
struct Game{std::map<u16,CSE_Abstract> entities;CSE_Abstract*get_entity_from_eid(u16 id){auto i=entities.find(id);return i==entities.end()?nullptr:&i->second;}};
struct Server{Game*game=nullptr;};struct World{::Server*Server=nullptr;}world;World&Level(){return world;}int level=1;int*g_pGameLevel=&level;
namespace netcoop {
 bool active=true,fixture_client=false,pending=true;bool enabled(){return active;}bool pure_client(){return fixture_client;}
 bool server_character_restoring(u16 actor){return enabled()&&!pure_client()&&pending&&actor==8;}
'''+method('netcoop_characters.inc','bool server_item_restoring(')+r'''
}
struct Actor{u16 value=8;u16 ID(){return value;}};
struct Inventory{unsigned updates=0;void InvalidateState(){++updates;}};
struct CCartridge{enum{cfTracer};const char*m_ammoSect=nullptr;int param_s=0;struct Flag{void set(int,bool){}}m_flags;bool m_4to1_tracer=false;int bullet_material_idx=0;const char*m_InvShortName=nullptr;};
struct {int GetMaterialIdx(const char*){return 0;}}GMLib;const char*WEAPON_MATERIAL_NAME="fixture";
struct Base{unsigned detaches=0;void OnH_B_Independent(bool){++detaches;}};
struct CWeaponAmmo:Base{
 using inherited=Base;unsigned m_boxCurr=2,destroyed=0;bool m_ready_to_destroy=false,m_tracer=false,m_4to1_tracer=false;
 int cartridge_param=0;Inventory*m_pInventory=nullptr;Actor*parent=nullptr;u16 id=50;
 bool Useful(){return m_boxCurr!=0;}bool Local(){return true;}void DestroyObject(){++destroyed;}u16 ID(){return id;}Actor*H_Parent(){return parent;}
 const char*cNameSect(){return "ammo_9x18_fmj";}const char*NameShort(){return "fixture";}
 bool Get(CCartridge&);void OnH_B_Independent(bool);
};
'''+method('WeaponAmmo.cpp','bool CWeaponAmmo::Get(')+method('WeaponAmmo.cpp','void CWeaponAmmo::OnH_B_Independent(')+r'''
struct CWeaponMagazined {Actor*parent=nullptr;unsigned reloads=0,fires=0,stops=0;Actor*H_Parent(){return parent;}void StopShooting(){++stops;}void ReloadMagazine();void FireStart();void state_Fire(float);};
struct Fvector{};
struct CWeapon{Actor*parent=nullptr;unsigned shots=0;Actor*H_Parent(){return parent;}void FireTrace(const Fvector&,const Fvector&);};
'''+method('WeaponMagazined.cpp','void CWeaponMagazined::ReloadMagazine()').split('\n\tm_needReload = false;')[0]+r'''
 ++reloads;
}
'''+method('WeaponMagazined.cpp','void CWeaponMagazined::FireStart()').split('\n\tif (!IsMisfire())')[0]+r'''
 ++fires;
}
'''+method('WeaponMagazined.cpp','void CWeaponMagazined::state_Fire(float dt)').split('\n\tif (iAmmoElapsed > 0)')[0]+r'''
 (void)dt;++fires;
}
'''+method('WeaponFire.cpp','void CWeapon::FireTrace(').split('\n\t// Netcoop server:')[0]+r'''
 (void)P;(void)D;++shots;
}
int main(){
 Game game;Server server;server.game=&game;world.Server=&server;game.entities[50]={8};
 Actor owner;Inventory inventory;CWeaponAmmo box;box.parent=&owner;box.m_pInventory=&inventory;CCartridge round;
 CWeaponMagazined weapon;weapon.parent=&owner;weapon.ReloadMagazine();assert(!weapon.reloads);
 weapon.FireStart();weapon.state_Fire(.1f);assert(!weapon.fires&&weapon.stops==1);
 CWeapon trace;trace.parent=&owner;Fvector point;trace.FireTrace(point,point);assert(!trace.shots);
 assert(netcoop::server_item_restoring(50)&&!netcoop::server_item_restoring(51));
 assert(!box.Get(round)&&box.m_boxCurr==2&&inventory.updates==0);
 // CSE TAKE committed, runtime SELL is still being dispatched: preserve
 // even an empty reserved original through temporary parent detachment.
 box.m_boxCurr=0;box.OnH_B_Independent(false);assert(!box.destroyed&&!box.m_ready_to_destroy&&box.detaches==1);
 netcoop::pending=false;assert(!netcoop::server_item_restoring(50));
 weapon.ReloadMagazine();assert(weapon.reloads==1);
 weapon.FireStart();weapon.state_Fire(.1f);trace.FireTrace(point,point);assert(weapon.fires==2&&trace.shots==1);
 box.m_boxCurr=2;assert(box.Get(round)&&box.m_boxCurr==1&&inventory.updates==1);
 assert(box.Get(round)&&box.m_boxCurr==0&&inventory.updates==2);assert(!box.Get(round));
 box.OnH_B_Independent(false);assert(box.destroyed==1&&box.m_ready_to_destroy);
 netcoop::pending=true;netcoop::fixture_client=true;assert(!netcoop::server_item_restoring(50));box.m_boxCurr=1;assert(box.Get(round));
 netcoop::fixture_client=false;netcoop::active=false;box.m_boxCurr=1;assert(box.Get(round));
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks must run in GitHub Actions')
with TemporaryDirectory(prefix='restore-ammo-') as temporary:
 p=Path(temporary);cpp=p/'ammo.cpp';exe=p/('ammo.exe' if os.name=='nt' else 'ammo');cpp.write_text(source,encoding='utf-8')
 args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
 subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual pending-restore ammo consumption and detach guards; ready reload and ordinary empty disposal retained')
