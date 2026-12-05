"""Actual ordinary disconnect: no ban/account/lease mutation. GitHub CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
text=(root/'src/xrGame/netcoop_console.inc').read_text(encoding='utf-8')
method=text[text.index('bool server_kick('):text.index('bool server_ban(')]
find=text[text.index('struct FindLogin'):text.index('bool server_kick(')]
source=r'''
#include <cassert>
#include <algorithm>
#include <string>
#include <vector>
using LPCSTR=const char*;using xr_string=std::string;
void to_lower(xr_string& s){std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return char(c>='A'&&c<='Z'?c+32:c);});}
bool login_valid(LPCSTR s){if(!s)return false;std::string v=s;return v.size()>=3&&v.size()<=20&&v.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")==std::string::npos;}
struct IClient{virtual ~IClient()=default;};struct xrClientData:IClient{std::string netcoop_login;};
bool active=true,fixture_client=false;bool enabled(){return active;}bool pure_client(){return fixture_client;}
struct Server {std::vector<IClient*> clients;unsigned kicks=0;IClient* victim=nullptr;
 template<class F>void ForEachClientDo(F& f){for(auto* c:clients)f(c);}
 void DisconnectClient(IClient* c,LPCSTR reason){assert(std::string(reason).find("administrator")!=std::string::npos);victim=c;++kicks;}
};
struct World{::Server* Server=nullptr;}world;World& Level(){return world;}int level=1;int* g_pGameLevel=&level;
'''+find+method+r'''
int main(){
 Server server;world.Server=&server;xrClientData a,b;a.netcoop_login="Alpha";b.netcoop_login="Beta";server.clients={&a,&b};std::string message;
 assert(server_kick("ALPHA",message)&&server.kicks==1&&server.victim==&a);
 assert(!server_kick("offline",message)&&server.kicks==1);
 assert(!server_kick("Alpha;quit",message)&&server.kicks==1);
 assert(!server_kick(nullptr,message)&&server.kicks==1);
 fixture_client=true;assert(!server_kick("Beta",message));fixture_client=false;
 active=false;assert(!server_kick("Beta",message));active=true;
 g_pGameLevel=nullptr;assert(!server_kick("Beta",message));g_pGameLevel=&level;
 // No blacklist created: an ordinary reconnect is eligible for another kick.
 assert(server_kick("Alpha",message)&&server.kicks==2);
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native fixtures run only in GitHub Actions')
with TemporaryDirectory(prefix='kick-') as temporary:
 p=Path(temporary);cpp=p/'kick.cpp';exe=p/('kick.exe' if os.name=='nt' else 'kick');cpp.write_text(source,encoding='utf-8')
 args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
 subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual ordinary kick validates login and server context, targets one connection and permits reconnect')
