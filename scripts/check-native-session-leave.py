"""Actual disconnect presence and main-thread lease cleanup, CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os, subprocess
if os.environ.get("GITHUB_ACTIONS") != "true":
    raise SystemExit("Native checks run only in GitHub Actions")
root=Path(__file__).resolve().parents[1]
text=(root/'src/xrGame/netcoop_auth.inc').read_text(encoding='utf-8')
def method(signature):
    a=text.index(signature);b=text.index('{',a)+1;depth=1;e=b
    while depth:depth+=(text[e]=='{')-(text[e]=='}');e+=1
    return text[a:e]
lookup=text[text.index('struct LoginInUse'):text.index('static void send_auth_result')]
source=r'''
#include <cassert>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
using u8=unsigned char;using u16=unsigned short;using u32=unsigned;
using xr_string=std::string;template<class T>using xr_vector=std::vector<T>;
constexpr bool FALSE=false;bool enabled(){return true;}
void to_lower(xr_string& s){for(char& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));}
struct CSE_Abstract{virtual ~CSE_Abstract()=default;u16 ID=7;};struct CSE_ALifeCreatureActor:CSE_Abstract{};
template<class T>T smart_cast(CSE_Abstract* p){return dynamic_cast<T>(p);}
struct IClient{virtual ~IClient()=default;};
struct xrClientData:IClient {struct {bool bLocal=false,bConnected=true;}flags;xr_string netcoop_login="User";u8 netcoop_character_slot=1;CSE_Abstract* owner=nullptr;};
struct Lock{void Enter(){}void Leave(){}}s_pending_lock;
struct DisconnectedSession{xr_string login;u8 slot;u16 actor;};
xr_vector<DisconnectedSession>s_pending_session_leave;xr_vector<u16>s_pending_actor_destroy;
std::map<u16,xr_string>s_actor_character;std::map<u16,int>s_character_restore;
std::map<xr_string,int>s_cluster_ownership;std::vector<xr_string>departures;
void server_voice_forget(u16){}
xr_string cluster_login_key(const char* login){xr_string s=login;to_lower(s);return s;}
xr_string character_key(const char* login,u8 slot){return cluster_login_key(login)+":"+std::to_string(slot);}
void admission_leave(const xr_string& key){departures.push_back(key);}
void cluster_lease_release(const char* login){s_cluster_ownership.erase(cluster_login_key(login));}
''' + lookup + r'''
struct xrServer {std::vector<xrClientData*>clients;
 xrClientData* FindClient(const LoginInUse& f){for(auto* p:clients)if(f(p))return p;return nullptr;}};
''' + method('void server_on_client_disconnect(') + method('static void release_disconnected_sessions(') + r'''
void reset(){s_pending_session_leave.clear();s_pending_actor_destroy.clear();s_actor_character.clear();s_character_restore.clear();s_cluster_ownership={{"user",1}};departures.clear();}
int main(){
 xrServer server;xrClientData old;CSE_ALifeCreatureActor actor;server.clients={&old};
 reset();old.owner=nullptr;old.flags.bConnected=true;server_on_client_disconnect(&old);
 assert(!old.flags.bConnected&&s_pending_session_leave.size()==1&&s_pending_actor_destroy.empty());
 release_disconnected_sessions(&server);assert(s_cluster_ownership.empty()&&departures.size()==1&&departures[0]=="user:1");
 reset();old.owner=&actor;old.flags.bConnected=true;server_on_client_disconnect(&old);server_on_client_disconnect(&old);
 assert(s_pending_session_leave.size()==1&&s_pending_actor_destroy.size()==2);
 s_actor_character[7]="User:1";release_disconnected_sessions(&server);
 assert(s_cluster_ownership.size()==1&&departures.empty()&&s_pending_session_leave.size()==1);
 s_actor_character.clear();s_character_restore[7]=1;release_disconnected_sessions(&server);
 assert(s_cluster_ownership.size()==1&&departures.empty());
 s_character_restore.clear();release_disconnected_sessions(&server);assert(s_cluster_ownership.empty()&&departures.size()==1);
 reset();old.flags.bConnected=true;server_on_client_disconnect(&old);xrClientData replacement;server.clients={&old,&replacement};
 release_disconnected_sessions(&server);assert(s_cluster_ownership.size()==1&&departures.empty());
 reset();server.clients={&old};old.flags.bConnected=true;server_on_client_disconnect(&old);s_cluster_ownership.clear();
 release_disconnected_sessions(&server);assert(departures.empty()); // a handoff already released this owner's lease
 reset();old.flags.bLocal=true;old.flags.bConnected=true;server_on_client_disconnect(&old);
 assert(old.flags.bConnected&&s_pending_session_leave.empty()&&s_pending_actor_destroy.empty());
 std::puts("PASS actual disconnect presence, ownerless logout release, durable save/rollback holds, duplicate callbacks, replacement connection and handoff exclusion");
}
'''
with TemporaryDirectory() as name:
    d=Path(name);cpp=d/'leave.cpp';exe=d/('leave.exe' if os.name=='nt' else 'leave');cpp.write_text(source,encoding='utf-8')
    args=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(args,cwd=d,check=True);subprocess.run([str(exe)],cwd=d,check=True,timeout=30)
