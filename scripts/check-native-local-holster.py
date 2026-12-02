"""Actual actor hide and inventory block methods against ownership boundaries; CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks must run in GitHub Actions')
root=Path(__file__).resolve().parents[1]
def method(file,signature):
 s=(root/'src/xrGame'/file).read_text(encoding='utf-8-sig');a=s.index(signature);b=s.index('{',a);depth=1;i=b+1
 while depth:
  depth+=(s[i]=='{')-(s[i]=='}');i+=1
 return s[a:i]
cpp=r'''
#include <cassert>
using u16=unsigned short;using u8=unsigned char;
struct InvalidOwner{};
#define R_ASSERT(condition) do{if(!(condition))throw InvalidOwner{};}while(false)
struct Object{virtual ~Object()=default;};
struct LevelType{Object* control=nullptr;Object* CurrentControlEntity(){return control;}}level;
LevelType& Level(){return level;}
namespace netcoop{bool client=true;bool pure_client(){return client;}}
struct Owner{Object* value;Object* cast_game_object(){return value;}};
struct CInventory{
 Owner* m_pOwner=nullptr;bool server=false;unsigned counts[3]={};unsigned hidden=0,restored=0;
 bool OnServer(){return server;}u16 FirstSlot(){return 0;}u16 LastSlot(){return 2;}
 void BlockSlot(u16 s){++counts[s];}void UnblockSlot(u16 s){assert(counts[s]);--counts[s];}
 void TryDeactivateActiveSlot(){++hidden;}void TryActivatePrevSlot(){++restored;}
 void SetSlotsBlocked(u16,bool);
};
struct NET_Packet{void w_u16(u16){}void w_u8(u8){}};
constexpr unsigned GEG_PLAYER_WEAPON_HIDE_STATE=1;
struct CActor:Object{
 bool alive=true;CInventory inv;unsigned sent=0;
 bool g_Alive(){return alive;}CInventory& inventory(){return inv;}u16 ID(){return 7;}
 void u_EventGen(NET_Packet&,unsigned,u16){}void u_EventSend(NET_Packet&){++sent;}
 void SetWeaponHideState(u16,bool);
};
'''
cpp+=method('Inventory.cpp','void CInventory::SetSlotsBlocked(u16 mask, bool bBlock)')+'\n'
cpp+=method('Actor_Weapon.cpp','void CActor::SetWeaponHideState(u16 State, bool bSet)')+'\n'
cpp+=r'''
int main(){
 CActor actor;Owner owner{&actor};actor.inv.m_pOwner=&owner;level.control=&actor;
 actor.SetWeaponHideState(7,true);assert(actor.sent==0&&actor.inv.hidden==1&&actor.inv.counts[0]==1);
 actor.SetWeaponHideState(7,false);assert(actor.sent==0&&actor.inv.restored==1&&actor.inv.counts[0]==0);
 CActor other;Owner other_owner{&other};other.inv.m_pOwner=&other_owner;
 other.SetWeaponHideState(7,true);assert(other.inv.hidden==0&&other.sent==0);
 bool rejected=false;try{other.inv.SetSlotsBlocked(7,true);}catch(InvalidOwner&){rejected=true;}assert(rejected);
 netcoop::client=false;actor.inv.server=true;actor.SetWeaponHideState(7,true);assert(actor.sent==1&&actor.inv.hidden==1);
 actor.alive=false;actor.SetWeaponHideState(7,false);assert(actor.sent==1);
}
'''
with TemporaryDirectory() as d:
 p=Path(d)/'holster.cpp';p.write_text(cpp);exe=Path(d)/('holster.exe' if os.name=='nt' else 'holster')
 args=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX','/wd4100',str(p),'/Fe:'+str(exe)] if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-unused-parameter',str(p),'-o',str(exe)])
 subprocess.run(args,cwd=d,check=True);subprocess.run([str(exe)],cwd=d,check=True)
print('PASS actual local holster/restore, private inventory ownership, remote rejection and legacy server path')
