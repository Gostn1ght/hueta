"""CI: actual state codec and authority snapshot/restore APIs; engine objects are doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
text=(root/'src/xrGame/netcoop_items.inc').read_text(encoding='utf-8')
def method(signature):
    start=text.index(signature);end=text.index('{',start)+1;depth=1
    while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]
state=(root/'src/xrGame/netcoop_item_state.h').read_text().replace('#pragma once','')
codec=(root/'src/xrGame/netcoop_prop_state.h').read_text().replace('#pragma once','').replace('#include "netcoop_item_state.h"','')
source=r'''
#include <cassert>
#include <map>
#include <cstring>
using u16=uint16_t;using u64=uint64_t;using LPCSTR=const char*;using xr_string=std::string;
'''
# Supply standard declarations before engine aliases.
source='#include <cstdint>\n#include <string>\n'+source+state+codec+r'''
namespace netcoop{
bool active=true,fixture_client=false,durable=true,entity_exists=true;unsigned touched=0;
bool enabled(){return active;}bool pure_client(){return fixture_client;}std::size_t xr_strlen(LPCSTR s){return std::strlen(s);}
struct CObject{CObject*parent=nullptr;bool destroyed=false;item_state::State live;bool getDestroy(){return destroyed;}CObject*H_Parent(){return parent;}}fixture_object;
struct CSE_Abstract{u16 ID_Parent=65535;}fixture_entity;
struct World{struct ObjectRegistry{CObject*net_Find(u16 id){return id==10?&fixture_object:nullptr;}}Objects;}world;World&Level(){return world;}
struct Record{item_state::State sent;};std::map<u16,Record>s_item_records;
LPCSTR script_prop_item_uid(u16 id){return durable&&id==10?"123":"";}
CSE_Abstract*item_identity_entity(u16 id){return entity_exists&&id==10?&fixture_entity:nullptr;}
bool item_capture(CObject*o,item_state::State&s){if(!o)return false;s=o->live;s.uid=0;return true;}
void item_apply(CObject*o,const item_state::State&s,u16 mask){assert(!(mask&item_state::f_uid));item_state::merge(o->live,s,mask);}
void server_item_touch(u16 id){assert(id==10);++touched;}
'''+method('LPCSTR script_prop_item_state(')+'\n'+method('bool script_prop_restore_state(')+r'''
}
int main(){
 using namespace netcoop;using namespace netcoop::item_state;
 State saved;saved.uid=123;saved.condition=quantize(.43f);saved.has_uses=true;saved.uses=2;saved.max_uses=3;
 saved.weapon=true;saved.ammo_type=1;saved.addons=5;saved.stack=true;saved.stack_count=17;
 const uint8_t types[]={0,1,1,0,0};set_magazine(saved,5,[&](uint32_t i){return types[i];});
 const auto encoded=netcoop_prop_state::encode(saved);State decoded;
 assert(netcoop_prop_state::decode(encoded,123,decoded)&&diff(decoded,saved)==0);
 State unchanged;unchanged.uid=999;
 for(const auto&bad:{std::string(),encoded.substr(1),encoded+"00",std::string(1026,'0'),std::string("zzzz")}){
  assert(!netcoop_prop_state::decode(bad,123,unchanged)&&unchanged.uid==999);
 }
 assert(!netcoop_prop_state::decode(encoded,124,unchanged));
 fixture_object.live=saved;fixture_object.live.uid=0;s_item_records[10].sent=saved;
 const std::string snapshot=script_prop_item_state(10);assert(snapshot==encoded);
 fixture_object.live.condition=65535;fixture_object.live.uses=3;fixture_object.live.stack_count=99;set_magazine(fixture_object.live,1,[](uint32_t){return uint8_t(0);});
 assert(script_prop_restore_state(10,snapshot.c_str())&&touched==1);
 fixture_object.live.uid=123;assert(diff(fixture_object.live,saved)==0);fixture_object.live.uid=0;
 assert(!script_prop_restore_state(10,(snapshot+"00").c_str())&&touched==1);
 CObject owner;fixture_object.parent=&owner;assert(!script_prop_restore_state(10,snapshot.c_str()));fixture_object.parent=nullptr;
 fixture_entity.ID_Parent=1;assert(!script_prop_restore_state(10,snapshot.c_str()));fixture_entity.ID_Parent=65535;
 fixture_object.destroyed=true;assert(!script_prop_restore_state(10,snapshot.c_str()));fixture_object.destroyed=false;
 durable=false;assert(!script_prop_item_state(10)[0]&&!script_prop_restore_state(10,snapshot.c_str()));durable=true;
 fixture_client=true;assert(!script_prop_item_state(10)[0]&&!script_prop_restore_state(10,snapshot.c_str()));fixture_client=false;
 active=false;assert(!script_prop_item_state(10)[0]&&!script_prop_restore_state(10,snapshot.c_str()));active=true;
 entity_exists=false;assert(!script_prop_restore_state(10,snapshot.c_str()));entity_exists=true;
 fixture_object.live.weapon=false;assert(!script_prop_restore_state(10,snapshot.c_str()));
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only on GitHub Actions')
with TemporaryDirectory(prefix='prop-state-')as temporary:
    p=Path(temporary);cpp=p/'state.cpp';exe=p/('state.exe'if os.name=='nt'else'state');cpp.write_text(source,encoding='utf-8')
    args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
    subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual RP state: UID/condition/portions/mixed cartridges/addons/box rounds roundtrip, malformed/mismatched input, world-only authority and unchanged refusal; checkpoint/filesystem remain engine boundaries')
