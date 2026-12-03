"""CI-only actual bolt dispatch/arming/consumption with engine/Lua boundaries."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os, subprocess
if os.environ.get('GITHUB_ACTIONS') != 'true':
    raise SystemExit('Native checks must run on GitHub Actions')
root = Path(__file__).resolve().parents[1]
text = (root/'src/xrGame/Bolt.cpp').read_text(encoding='utf-8')
header = (root/'src/xrGame/Bolt.h').read_text(encoding='utf-8')
assert 'bool m_thrown = false;' in header
assert 'void netcoop_arm(CMissile* thrown) override;' in header
assert 'void netcoop_thrown() override;' in header

def method(signature):
    a=text.index(signature);b=text.index('{',a);depth=1;e=b+1
    while depth:depth+=(text[e]=='{')-(text[e]=='}');e+=1
    return text[a:e]

native='\n'.join(method(x) for x in ['void CBolt::Throw()', 'void CBolt::netcoop_arm(', 'void CBolt::netcoop_thrown()'])
source=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
using u16=unsigned short;using u32=unsigned;constexpr bool FALSE=false;
struct CGameObject{virtual~CGameObject()=default;u16 fixture_id=42;u16 ID(){return fixture_id;}};
struct CInventoryOwner:CGameObject{};struct CActor:CInventoryOwner{};
template<class T,class U>T smart_cast(U* p){return dynamic_cast<T>(p);}
bool enabled=true,hook=true,fixture_limited=false,local=true;
u16 scoped_actor=0;unsigned hook_calls=0;
namespace netcoop{
bool enabled(){return ::enabled;}
struct ServerVictimScope{u16 old;explicit ServerVictimScope(CActor*a):old(scoped_actor){scoped_actor=a->ID();}~ServerVictimScope(){scoped_actor=old;}};
}
namespace luabind{template<class T>struct functor{T operator()(u16 id){++hook_calls;assert(!enabled||id==scoped_actor);return fixture_limited;}};}
struct Engine{Engine&script_engine(){return *this;}bool functor(const char*name,luabind::functor<bool>&){assert(!std::strcmp(name,"_G.CBolt__State"));return hook;}}engine;
Engine&ai(){return engine;}
float phTimefactor=1.f;
struct Inventory{CGameObject*owner=nullptr;CGameObject*GetOwner(){return owner;}};
struct CMissile:CGameObject{
 CGameObject*parent=nullptr;CMissile*m_fake_missile=nullptr;Inventory*m_pInventory=nullptr;
 unsigned inherited_throws=0,spawns=0,active=0,deadline=0;u32 m_dwDestroyTimeMax=1000;
 bool can_take=true,destroyed=false;
 CGameObject*H_Parent(){return parent;}void Throw(){++inherited_throws;}
 void spawn_fake_missile(){++spawns;}void set_destroy_time(u32 t){deadline=t;}
 void SetCanTake(bool v){can_take=v;}void processing_activate(){++active;}
 bool Local(){return local;}bool getDestroy(){return destroyed;}void DestroyObject(){destroyed=true;}
};
struct CBolt:CMissile{
 using inherited=CMissile;bool m_thrown=false,m_netcoop_bolt_limited=false;u16 initiator=65535;unsigned next=0;
 void Throw();void netcoop_arm(CMissile*);void netcoop_thrown();
 void SetInitiator(u16 id){initiator=id;}void PutNextToSlot(){assert(scoped_actor==H_Parent()->ID());++next;}
};
'''+native+r'''
int main(){
 CActor a,b;a.fixture_id=41;b.fixture_id=59;Inventory inv;inv.owner=&a;
 CBolt held;held.parent=&a;held.m_pInventory=&inv;
 // No hidden child on the owning client: still dispatch the throw request.
 held.Throw();assert(held.inherited_throws==1&&!held.m_thrown&&held.spawns==0);
 // An arriving child also leaves all arming/consumption to authority.
 CBolt child;held.m_fake_missile=&child;held.Throw();
 assert(held.inherited_throws==2&&child.deadline==0&&child.can_take);
 // Unlimited mode: finite lifetime and original initiator, no free collectible.
 held.netcoop_arm(&child);assert(child.deadline==1000&&child.initiator==a.ID()&&!child.can_take&&child.active==1);
 assert(scoped_actor==0&&held.m_thrown);held.netcoop_thrown();held.netcoop_thrown();
 assert(!held.m_thrown&&held.next==0&&!held.destroyed&&held.spawns==0);
 // Limited mode consumes exactly once, in the correct second player's scope.
 fixture_limited=true;held.parent=&b;child.can_take=true;held.netcoop_arm(&child);
 assert(child.can_take&&child.initiator==b.ID()&&scoped_actor==0);
 held.netcoop_thrown();held.netcoop_thrown();assert(held.next==1&&held.destroyed&&scoped_actor==0);
 // Invalid child/owner cannot consume inventory or overwrite unrelated state.
 CBolt invalid;CMissile wrong;invalid.parent=&a;invalid.netcoop_arm(&wrong);assert(!invalid.m_thrown);
 invalid.parent=nullptr;invalid.netcoop_arm(&child);assert(!invalid.m_thrown);
 invalid.netcoop_thrown();assert(invalid.next==0&&!invalid.destroyed);
 // A missing stock hook preserves its old default while still setting TTL.
 hook=false;CBolt fallback;fallback.parent=&a;child.can_take=true;fallback.netcoop_arm(&child);
 fallback.netcoop_thrown();assert(child.can_take&&child.deadline==1000&&!fallback.destroyed);
 // The single-player/NPC legacy path still needs its child and spawns the next.
 enabled=false;hook=true;fixture_limited=false;CBolt legacy;legacy.parent=&a;legacy.m_pInventory=&inv;
 legacy.Throw();assert(legacy.inherited_throws==0);
 legacy.m_fake_missile=&child;legacy.Throw();assert(legacy.inherited_throws==1&&legacy.spawns==1&&legacy.m_thrown);
 std::puts("PASS actual bolt throw: absent/late child, authority arming/TTL/initiator, limited and unlimited mode, A/B script scope, exactly-once consumption, invalid lifecycle and legacy path");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'bolt.cpp';exe=Path(tmp)/('bolt.exe' if os.name=='nt' else 'bolt')
    cpp.write_text(source,encoding='utf-8')
    command=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else
        ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(command,cwd=tmp,check=True);subprocess.run([str(exe)],cwd=tmp,check=True)
