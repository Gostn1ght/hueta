"""CI-only actual authority dialogue gate, including missing/throwing Lua policy."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks must run on GitHub Actions')
root=Path(__file__).resolve().parents[1]
text=(root/'src/xrGame/netcoop_tasks.inc').read_text(encoding='utf-8')
a=text.index('static bool can_open_disguise_talk(');b=text.index('static bool can_open_talk_upgrade(',a);native=text[a:b]
start=text.index('static void server_on_talk_dialogue(xrServer* server, xrClientData* CL, NET_Packet& P)\n{')
handler=text[start:]
assert handler.index('if (valid && !can_open_disguise_talk(')<handler.index('if (op == talk_upgrade)')<handler.index('prepare_trade(npc_id)')
gate=handler[handler.index('if (valid && !can_open_disguise_talk('):handler.index('if (op == talk_upgrade)')]
assert 'talk_close(CL,actor,npc);' in gate and 'send_talk_state(server,CL,state);' in gate
source=r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <stdexcept>
using u16=unsigned short;
template<class...T>void Msg(const char*,T...){}
struct CActor{u16 value=44;u16 ID(){return value;}};
bool present=true,permit=false,throwing=false;int scope_depth=0,calls=0,last_actor=0,last_npc=0;
bool fixture_restoring=false;bool server_character_restoring(u16){return fixture_restoring;}
struct ServerVictimScope{explicit ServerVictimScope(CActor*a){assert(a&&a->ID()==44);++scope_depth;}~ServerVictimScope(){--scope_depth;}};
namespace luabind{template<class T>struct functor{T operator()(int actor,int npc){assert(scope_depth==1);++calls;last_actor=actor;last_npc=npc;if(throwing)throw std::runtime_error("fixture");return permit;}};}
struct Engine{Engine&script_engine(){return *this;}bool functor(const char*name,luabind::functor<bool>&){assert(!std::strcmp(name,"netcoop_disguise.can_talk"));return present;}}engine;
Engine&ai(){return engine;}
'''+native+r'''
int main(){
 CActor actor;
 fixture_restoring=true;assert(!can_open_disguise_talk(&actor,99)&&calls==0);fixture_restoring=false;
 assert(!can_open_disguise_talk(nullptr,99)&&!can_open_disguise_talk(&actor,65535)&&calls==0);
 present=false;assert(!can_open_disguise_talk(&actor,99)&&calls==0&&scope_depth==0);present=true;
 assert(!can_open_disguise_talk(&actor,99)&&calls==1&&last_actor==44&&last_npc==99&&scope_depth==0);
 permit=true;assert(can_open_disguise_talk(&actor,99)&&scope_depth==0);
 throwing=true;assert(!can_open_disguise_talk(&actor,99)&&scope_depth==0);
 puts("PASS actual authority disguise talk gate: authenticated actor IDs, policy before start/choice/upgrade, close denied sessions, missing policy and exceptions refuse safely with restored context");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'talk.cpp';exe=Path(tmp)/('talk.exe'if os.name=='nt'else'talk');cpp.write_text(source,encoding='utf-8')
    cmd=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else
        ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(cmd,cwd=tmp,check=True);subprocess.run([str(exe)],cwd=tmp,check=True)
