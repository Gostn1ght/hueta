"""Actual native display policy bridge, including canonical queued ownership."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
t=(root/'src/xrGame/netcoop_items.inc').read_text(encoding='utf-8')
start=t.index('bool server_furniture_take_allowed(');end=t.index('{',start)+1;depth=1
while depth:depth+=(t[end]=='{')-(t[end]=='}');end+=1
body=t[start:end]
cpp=r'''
#include <cassert>
#include <cstring>
#include <map>
#include <vector>
#include <stdexcept>
using u16=unsigned short;template<class...T>void Msg(const char*,T...){}
struct CSE_Abstract{u16 ID_Parent=65535;std::vector<u16>children;};
struct Game{std::map<u16,CSE_Abstract>objects;const CSE_Abstract*get_entity_from_eid(u16 id){auto it=objects.find(id);return it==objects.end()?nullptr:&it->second;}};
struct Server{Game*game=nullptr;};struct World{::Server*Server=nullptr;}world;World&Level(){return world;}int level=1;int*g_pGameLevel=&level;
bool active=true,fixture_client=false,present=true,permit=true,throws=false,expected_owned=false;int calls=0;
bool enabled(){return active;}bool pure_client(){return fixture_client;}
namespace luabind{template<class T>struct functor{T operator()(int owner,int item,int count,bool owned){
 assert(owner==4&&item==5&&count==2&&owned==expected_owned);++calls;if(throws)throw std::runtime_error("fixture");return permit;
}};}
struct Engine{Engine&script_engine(){return *this;}bool functor(const char*name,luabind::functor<bool>&){assert(!std::strcmp(name,"netcoop_furniture_displays.allow_take"));return present;}}engine;
Engine&ai(){return engine;}
'''+body+r'''
int main(){
 Game game;Server server;server.game=&game;world.Server=&server;game.objects[4].children={6,7};game.objects[5].ID_Parent=1;
 assert(server_furniture_take_allowed(4,5)&&calls==1);
 permit=false;assert(!server_furniture_take_allowed(4,5)&&calls==2);permit=true;
 present=false;assert(!server_furniture_take_allowed(4,5)&&calls==2);present=true;
 throws=true;assert(!server_furniture_take_allowed(4,5)&&calls==3);throws=false;
 game.objects[5].ID_Parent=4;expected_owned=true;assert(server_furniture_take_allowed(4,5));
 assert(server_furniture_take_allowed(99,5));fixture_client=true;assert(server_furniture_take_allowed(4,5));fixture_client=false;
 active=false;assert(server_furniture_take_allowed(4,5));
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only in GitHub Actions')
with TemporaryDirectory(prefix='furniture-policy-')as temporary:
 p=Path(temporary);source=p/'policy.cpp';exe=p/('policy.exe'if os.name=='nt'else'policy');source.write_text(cpp,encoding='utf-8')
 args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(source),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror',str(source),'-o',str(exe)]
 subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual authority furniture policy forwards canonical count/ownership, denies missing/throwing policy and preserves non-authority paths')
