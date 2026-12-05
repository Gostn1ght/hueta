"""Compile actual RP UI admission and server ownership/quest/restore gates on CI."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
def method(path,signature):
    text=(root/path).read_text(encoding='utf-8');start=text.index(signature);end=text.index('{',start)+1;depth=1
    while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]
ui=method(Path('src/xrGame/ui/UIActorMenuInventory.cpp'),'static bool netcoop_prop_menu(')
gate=method(Path('src/xrGame/netcoop_items.inc'),'static LPCSTR prop_action_failure(')
dispatch=method(Path('src/xrGame/netcoop_items.inc'),'void server_on_item_action(')
assert dispatch.index('prop_action_failure(server, CL, kind, item, action)')<dispatch.index('functor("netcoop_server_compat.item_action"')
events=(root/'src/xrGame/netcoop_events.inc').read_text(encoding='utf-8')
assert 'item->ID_Parent == 0xffff && !server_object_access(destination, CL)'in events
assert 'if (!server_object_access(item_id, CL)) return false;'in events
source=r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <stdexcept>
using u8=uint8_t;using u16=uint16_t;using LPCSTR=const char*;
struct CGameObject{virtual ~CGameObject()=default;CGameObject*parent=nullptr;CGameObject*H_Parent(){return parent;}CGameObject*lua_game_object(){return this;}};
struct CInventoryItem:CGameObject{bool quest=false,useful=true;bool IsQuestItem()const{return quest;}bool Useful()const{return useful;}};using PIItem=CInventoryItem*;
template<class T,class U>T smart_cast(U*p){return dynamic_cast<T>(p);}
CGameObject actor;CGameObject*Actor(){return &actor;}
bool available=true,throw_ui=false,ui_result=true;unsigned calls=0;std::string invoked;
namespace luabind{template<class T>struct functor{std::string name;bool operator()(CGameObject*)const{++calls;invoked=name;if(throw_ui)throw std::runtime_error("UI failure");return ui_result;}};}
struct Engine{template<class T>bool functor(LPCSTR name,luabind::functor<T>&out){out.name=name;return available;}};
struct AI{Engine engine;Engine&script_engine(){return engine;}}space;AI&ai(){return space;}
struct CSE_Abstract{u16 ID=1,ID_Parent=65535;};struct xrClientData{CSE_Abstract*owner=nullptr;};
struct Game{std::map<u16,CSE_Abstract*>entities;CSE_Abstract*get_entity_from_eid(u16 id){auto i=entities.find(id);return i==entities.end()?nullptr:i->second;}};
struct xrServer{Game*game=nullptr;};struct World{struct ObjectRegistry{std::map<u16,CGameObject*>items;CGameObject*net_Find(u16 id){auto i=items.find(id);return i==items.end()?nullptr:i->second;}}Objects;}world;World&Level(){return world;}
namespace netcoop{bool fixture_client=true,restoring=false;bool pure_client(){return fixture_client;}bool server_character_restoring(u16){return restoring;}
bool durable=true;LPCSTR script_prop_item_uid(u16){return durable?"123":"";}
'''+gate+r'''
}
'''+ui+r'''
int main(){
 CInventoryItem item;item.parent=&actor;
 assert(netcoop_prop_menu(&item,false)&&invoked=="netcoop_props_view.can_place");
 assert(netcoop_prop_menu(&item,true)&&invoked=="netcoop_props_view.start");
 const unsigned before=calls;item.quest=true;assert(!netcoop_prop_menu(&item,true)&&calls==before);item.quest=false;
 item.useful=false;assert(!netcoop_prop_menu(&item,true));item.useful=true;
 CGameObject stranger;item.parent=&stranger;assert(!netcoop_prop_menu(&item,false));item.parent=&actor;
 netcoop::fixture_client=false;assert(!netcoop_prop_menu(&item,false));netcoop::fixture_client=true;
 assert(!netcoop_prop_menu(nullptr,false));available=false;assert(!netcoop_prop_menu(&item,false));available=true;
 throw_ui=true;assert(!netcoop_prop_menu(&item,true));throw_ui=false;ui_result=false;assert(!netcoop_prop_menu(&item,false));
 Game game;xrServer server;server.game=&game;CSE_Abstract owner,entity;entity.ID=10;entity.ID_Parent=owner.ID;
 xrClientData peer;peer.owner=&owner;game.entities[10]=&entity;world.Objects.items[10]=&item;
 assert(!netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));
 netcoop::durable=false;assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));netcoop::durable=true;
 item.quest=true;assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));item.quest=false;
 item.useful=false;assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));item.useful=true;
 netcoop::restoring=true;assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));netcoop::restoring=false;
 entity.ID_Parent=2;assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));
 entity.ID_Parent=65535;assert(!netcoop::prop_action_failure(&server,&peer,2,10,"pm 1 0 0 0 0 0"));
 assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));
 entity.ID_Parent=1;assert(netcoop::prop_action_failure(&server,&peer,2,10,"pm 1 0 0 0 0 0"));
 world.Objects.items[10]=&stranger;assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));
 world.Objects.items[10]=&item;game.entities.erase(10);assert(netcoop::prop_action_failure(&server,&peer,1,10,"pp 1 0 0 0 0 0"));
 assert(netcoop::prop_action_failure(&server,nullptr,1,10,"pp 1 0 0 0 0 0"));
 assert(!netcoop::prop_action_failure(&server,nullptr,0,10,"battery_swap"));
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only on GitHub Actions')
with TemporaryDirectory(prefix='rp-props-')as temporary:
    p=Path(temporary);cpp=p/'props.cpp';exe=p/('props.exe'if os.name=='nt'else'props');cpp.write_text(source,encoding='utf-8')
    args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
    subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual RP UI and server gates: own non-quest item, restore fence, canonical inventory/world parent, absent/failed UI policy and normal actions unchanged; raw-event access wiring checked')
