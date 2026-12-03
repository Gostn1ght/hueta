"""CI-only actual corpse mass method and active/fixed ODE inertia update."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os, subprocess
if os.environ.get('GITHUB_ACTIONS') != 'true':
    raise SystemExit('Native checks must run on GitHub Actions')
root=Path(__file__).resolve().parents[1]
def method(path,signature):
    t=(root/path).read_text(encoding='utf-8');a=t.index(signature);b=t.index('{',a);depth=1;e=b+1
    while depth:depth+=(t[e]=='{')-(t[e]=='}');e+=1
    return t[a:e]
native=method('src/xrGame/CharacterPhysicsSupport.cpp','void CCharacterPhysicsSupport::netcoop_update_corpse_mass()')
inertia=method('src/xrPhysics/PHElement.cpp','void CPHElement::setInertia(')
update=method('src/xrGame/CharacterPhysicsSupport.cpp','void CCharacterPhysicsSupport::in_UpdateCL()')
create=method('src/xrGame/CharacterPhysicsSupport.cpp','void CCharacterPhysicsSupport::CreateShell(')
assert 'netcoop_update_corpse_mass();' in update and 'netcoop_update_corpse_mass();' in create
assert create.index('m_netcoop_mass_shell = nullptr;')>create.index('m_pPhysicsShell = m_physics_skeleton;')
source=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>
using u16=unsigned short;
bool _valid(float f){return std::isfinite(f);}float _abs(float f){return std::abs(f);}
template<class...T>void Msg(const char*,T...){}
struct dMass{float mass=1,c[4]={.25f,0,0,0},I[12]={2,0,0,0,0,3,0,0,0,0,4,0};};
bool dMass_valide(const dMass*m){if(!_valid(m->mass))return false;for(float x:m->c)if(!_valid(x))return false;for(float x:m->I)if(!_valid(x))return false;return true;}
void dMassAdjust(dMass*m,float value){assert(value>0&&m->mass>0);float k=value/m->mass;for(float&x:m->I)x*=k;m->mass=value;}
struct Body{float mass=0;unsigned writes=0;};void dBodySetMass(Body*b,const dMass*m){b->mass=m->mass;++b->writes;}
constexpr unsigned flFixed=1;
struct Flags{bool fixed=false;bool test(unsigned){return fixed;}};
struct CPHElement{dMass m_mass;Flags m_flags;Body body;Body*m_body=&body;bool active=true;
 bool isActive(){return active;}void setInertia(const dMass&);float getMass(){return m_mass.mass;}dMass*getMassTensor(){return &m_mass;}};
'''+inertia+r'''
struct CPhysicsShell{std::vector<CPHElement*>parts;unsigned wakes=0;
 u16 get_ElementsNumber(){return u16(parts.size());}CPHElement*get_ElementByStoreOrder(u16 i){return parts[i];}
 float getMass(){float total=0;for(auto*p:parts)total+=p->getMass();return total;}void Enable(){++wakes;}};
struct Inventory{float actual=0,cached=-1;unsigned calculations=0;
 float CalcTotalWeight(){++calculations;return cached=actual;}float TotalWeight(){assert(cached>=0||!std::isfinite(cached));return cached;}};
struct CEntityAlive{virtual~CEntityAlive()=default;bool alive=false;bool g_Alive(){return alive;}unsigned ID(){return 18;}};
struct CInventoryOwner:CEntityAlive{Inventory inv;Inventory&inventory(){return inv;}};
template<class T>T smart_cast(CEntityAlive*p){return dynamic_cast<T>(p);}
struct CPHMovementControl{float mass=80;float GetMass(){return mass;}};
namespace netcoop{bool enabled_value=true,client=false;bool enabled(){return enabled_value;}bool pure_client(){return client;}}
struct CCharacterPhysicsSupport{enum{etActor,etStalker,etBitting};int m_eType=etStalker;
 CEntityAlive&m_EntityAlife;CPhysicsShell*m_pPhysicsShell=nullptr,*m_netcoop_mass_shell=nullptr;
 float m_netcoop_body_mass=0,m_netcoop_inventory_mass=-1;CPHMovementControl movement;CPHMovementControl*m_PhysicMovementControl=&movement;
 explicit CCharacterPhysicsSupport(CEntityAlive&e):m_EntityAlife(e){}void netcoop_update_corpse_mass();};
'''+native+r'''
bool near(float a,float b){return std::abs(a-b)<.001f;}
int main(){
 CInventoryOwner person;CPHElement hand,torso;hand.m_mass.mass=40;torso.m_mass.mass=160;
 CPhysicsShell shell;shell.parts={&hand,&torso};CCharacterPhysicsSupport physics(person);physics.m_pPhysicsShell=&shell;
 physics.netcoop_update_corpse_mass();assert(near(shell.getMass(),80)&&near(hand.getMass(),16)&&near(torso.getMass(),64));
 assert(near(hand.body.mass,16)&&near(torso.body.mass,64)&&near(hand.m_mass.c[0],.25f));
 const float inertia_ratio=hand.m_mass.I[0]/hand.m_mass.mass;
 unsigned writes=hand.body.writes;
 for(int i=0;i<1000;++i)physics.netcoop_update_corpse_mass();
 assert(hand.body.writes==writes&&shell.wakes==1&&person.inv.calculations==1);
 // Equipment, ammunition and backpack contents are counted once by the inventory.
 person.inv.actual=person.inv.cached=48;physics.netcoop_update_corpse_mass();
 assert(near(shell.getMass(),128)&&near(torso.getMass()/hand.getMass(),4));
 assert(near(hand.m_mass.I[0]/hand.getMass(),inertia_ratio));
 // Repeated looting/refill does not compound the weight or alter bone proportions.
 for(int i=0;i<100;++i){person.inv.actual=person.inv.cached=float(i%17);physics.netcoop_update_corpse_mass();assert(near(shell.getMass(),80+float(i%17)));}
 person.inv.actual=person.inv.cached=0;physics.netcoop_update_corpse_mass();assert(near(shell.getMass(),80));
 // An invalid later bone cannot partially change the earlier bone or its ODE body.
 writes=hand.body.writes;const float saved=hand.getMass();torso.m_mass.I[0]=std::numeric_limits<float>::quiet_NaN();
 person.inv.cached=40;physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes&&hand.getMass()==saved);
 torso.m_mass.I[0]=2;physics.netcoop_update_corpse_mass();assert(near(shell.getMass(),120));
 // Living entities, replicas, SP and mutants retain their existing mass policy.
 writes=hand.body.writes;person.alive=true;person.inv.cached=60;physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes);
 person.alive=false;netcoop::client=true;physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes);netcoop::client=false;
 netcoop::enabled_value=false;physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes);netcoop::enabled_value=true;
 physics.m_eType=CCharacterPhysicsSupport::etBitting;physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes);
 physics.m_eType=CCharacterPhysicsSupport::etActor;person.inv.actual=60;physics.netcoop_update_corpse_mass();assert(near(shell.getMass(),140));
 // A model/shell rebuild, even at the same address, explicitly invalidates the cache.
 physics.m_netcoop_mass_shell=nullptr;hand.m_mass.mass=20;torso.m_mass.mass=20;person.inv.actual=person.inv.cached=0;
 physics.netcoop_update_corpse_mass();assert(near(shell.getMass(),80)&&near(hand.getMass(),40));
 // Bad data is not substituted with a zero load or sent to ODE.
 writes=hand.body.writes;person.inv.cached=std::numeric_limits<float>::quiet_NaN();physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes);
 person.inv.cached=10001;physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes);
 person.inv.cached=0;physics.movement.mass=-1;physics.netcoop_update_corpse_mass();assert(hand.body.writes==writes);
 // The actual inertia setter retains fixed-body and inactive-body semantics.
 CPHElement fixed;fixed.m_flags.fixed=true;fixed.body.mass=100000000;dMass changed;changed.mass=3;fixed.setInertia(changed);
 assert(fixed.getMass()==3&&fixed.body.mass==100000000&&fixed.body.writes==0);
 CPHElement inactive;inactive.active=false;inactive.setInertia(changed);assert(inactive.getMass()==3&&inactive.body.writes==0);
 puts("PASS actual corpse mass: configured body plus equipment, original limb/inertia proportions, live ODE update, cache, looting, model reuse, atomic validation, SP/replica/mutant exclusions and fixed bodies");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'mass.cpp';exe=Path(tmp)/('mass.exe' if os.name=='nt' else 'mass')
    cpp.write_text(source,encoding='utf-8')
    command=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else
        ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(command,cwd=tmp,check=True);subprocess.run([str(exe)],cwd=tmp,check=True)
