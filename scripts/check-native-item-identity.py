"""CI: actual UID codec/CSE bridge/record creation, with engine boundaries doubled."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
text=(root/'src/xrGame/netcoop_items.inc').read_text(encoding='utf-8')
def method(signature):
    start=text.index(signature);end=text.index('{',start)+1;depth=1
    while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]
header=(root/'src/xrGame/netcoop_item_identity.h').read_text(encoding='utf-8').replace('#pragma once','')
entity=(root/'src/xrServerEntities/xrServer_Objects_ALife.cpp').read_text(encoding='utf-8')
assert 'tNetPacket.w_stringZ(m_ini_string);'in entity and 'tNetPacket.r_stringZ(m_ini_string);'in entity
source=r'''
#include <cassert>
#include <cstdint>
#include <map>
#include <string>
using u16=uint16_t;using u32=uint32_t;using u64=uint64_t;using LPCSTR=const char*;
constexpr unsigned NET_PacketSizeLimit=16*1024;
'''+header+r'''
struct CSE_Abstract{virtual ~CSE_Abstract()=default;std::string m_ini_string;void*m_ini_file=nullptr;};
struct CSE_ALifeInventoryItem:CSE_Abstract{};
template<class T,class U>T smart_cast(U*o){return dynamic_cast<T>(o);}
struct Game{std::map<u16,CSE_Abstract*>objects;CSE_Abstract*get_entity_from_eid(u16 id){auto i=objects.find(id);return i==objects.end()?nullptr:i->second;}};
struct Server{Game*game=nullptr;};struct World{::Server*Server=nullptr;}world;World&Level(){return world;}
int present_level=1;int*g_pGameLevel=&present_level;
namespace item_state{enum{f_uid=1};struct State{u64 uid=0;unsigned uses=3,rounds=17;};u16 applicable(const State&){return 7;}}
struct CObject{u16 id=10;std::string section="wpn_fixture";item_state::State live;u16 ID(){return id;}const std::string&cNameSect(){return section;}};
struct ItemRecord{u32 incarnation=0;u16 version=0,owner=65535;item_state::State sent;};
struct ItemOffline{u64 uid=0;std::string section;item_state::State state;bool have_state=false;};
std::map<u16,ItemRecord>s_item_records;std::map<u16,ItemOffline>s_item_offline;std::map<u16,item_state::State>s_item_restore;
u32 s_item_incarnation=0;u64 next_uid=1000;u64 item_new_uid(){return ++next_uid;}
void item_apply(CObject*o,const item_state::State&s,u16 mask){assert(!(mask&item_state::f_uid));o->live=s;}
void item_capture(CObject*o,item_state::State&s){s=o->live;s.uid=0;}
'''+method('static CSE_Abstract* item_identity_entity(')+'\n'+method('static u64 item_identity_read(')+'\n'+method('static bool item_identity_store(')+'\n'+method('static ItemRecord& item_record_create(')+r'''
int main(){
 using namespace netcoop_item_identity;
 const std::string original="[logic]\r\nactive = sr_idle\r\n[sr_idle]\r\n;keep bytes\r\non_info = {+flag} sr_idle@next\r\n";
 std::string encoded=original;assert(store(encoded,UINT64_MAX,4096));assert(read(encoded)==UINT64_MAX);
 assert(encoded.substr(0,original.size())==original);const auto once=encoded;
 assert(store(encoded,UINT64_MAX,4096)&&encoded==once);
 assert(store(encoded,42,4096)&&read(encoded)==42&&encoded.substr(0,original.size())==original);
 encoded+="[other]\nkey = untouched\n";assert(store(encoded,123,4096));assert(encoded.find("[other]\nkey = untouched\n")!=std::string::npos);
 assert(!read("[lz_netcoop_item_identity]\nuid = 18446744073709551616\n"));
 assert(!read("[lz_netcoop_item_identity]\nuid = -1\n"));assert(!read("[lz_netcoop_item_identity]\nuid = 0\n"));
 std::string duplicate="[lz_netcoop_item_identity]\nuid=1\nuid=2\n";const auto bad=duplicate;
 assert(!read(duplicate)&&!store(duplicate,3,4096)&&duplicate==bad);
 std::string sections="[lz_netcoop_item_identity]\nuid=1\n[lz_netcoop_item_identity]\nuid=2\n";
 assert(!read(sections)&&!store(sections,3,4096));
 std::string limited=original;assert(!store(limited,1,original.size())&&limited==original);assert(!store(limited,0,4096));
 std::string no_key="[lz_netcoop_item_identity]\nnote=preserve\n[logic]\nactive=sr_idle\n";
 assert(store(no_key,7,4096)&&read(no_key)==7&&no_key.find("note=preserve")!=std::string::npos);
 Game game;Server server;server.game=&game;world.Server=&server;CSE_ALifeInventoryItem cse;cse.m_ini_string=original;cse.m_ini_file=&game;game.objects[10]=&cse;
 CObject object;bool restored=false;const auto captured=object.live;
 auto&first=item_record_create(&object,captured,65535,restored);const auto identity=first.sent.uid;
 assert(identity==1001&&!restored&&item_identity_read(10)==identity&&cse.m_ini_file==&game);
 // CSE's existing string serialization is the durable carrier; no Lua ID/section rebind.
 const std::string checkpoint=cse.m_ini_string;s_item_records.clear();s_item_offline.clear();s_item_restore.clear();
 CSE_ALifeInventoryItem loaded;loaded.m_ini_string=checkpoint;game.objects[10]=&loaded;
 auto&after=item_record_create(&object,captured,65535,restored);assert(after.sent.uid==identity&&!restored);
 // A new entity using the same network ID and section has original config, not the old marker.
 loaded.m_ini_string=original;s_item_records.clear();auto&reused=item_record_create(&object,captured,65535,restored);assert(reused.sent.uid!=identity);
 // Character state has authoritative precedence and updates the same serialized identity.
 item_state::State saved;saved.uid=777;saved.uses=1;saved.rounds=5;s_item_restore[10]=saved;
 auto&character=item_record_create(&object,captured,1,restored);
 assert(restored&&character.sent.uid==777&&character.sent.uses==1&&character.sent.rounds==5&&item_identity_read(10)==777);
 ItemOffline offline;offline.uid=777;offline.section=object.section;offline.have_state=true;offline.state=saved;offline.state.rounds=3;
 s_item_offline[10]=offline;auto&online=item_record_create(&object,captured,65535,restored);assert(online.sent.uid==777&&online.sent.rounds==3&&online.sent.uses==1);
 // A stale offline cache cannot attach old UID/state to a new same-section entity at the same ID.
 s_item_offline[10]=offline;loaded.m_ini_string=original;s_item_records.clear();object.live=captured;
 auto&fresh=item_record_create(&object,captured,65535,restored);
 assert(fresh.sent.uid!=777&&fresh.sent.uses==captured.uses&&fresh.sent.rounds==captured.rounds&&!restored);
 CSE_Abstract unrelated;game.objects[10]=&unrelated;assert(!item_identity_entity(10)&&!item_identity_store(10,99));
 game.objects[10]=&loaded;loaded.m_ini_string=std::string(NET_PacketSizeLimit,'x');const auto oversized=loaded.m_ini_string;
 assert(!item_identity_store(10,999)&&loaded.m_ini_string==oversized);
 g_pGameLevel=nullptr;assert(!item_identity_read(10)&&!item_identity_store(10,999));
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only on GitHub Actions')
with TemporaryDirectory(prefix='item-identity-')as temporary:
    p=Path(temporary);cpp=p/'identity.cpp';exe=p/('identity.exe'if os.name=='nt'else'identity');cpp.write_text(source,encoding='utf-8')
    args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
    subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual durable item UID: existing CSE custom data, unchanged logic/cache, restart, reused ID, character/offline precedence, malformed/overflow/duplicate IDs and bounded writes; world checkpoint IO is an engine boundary')
