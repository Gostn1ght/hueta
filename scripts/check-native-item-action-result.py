"""Execute the actual Lua-result branch of server item dispatch, CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,re,subprocess
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks must run in GitHub Actions')
root=Path(__file__).resolve().parents[1]
source=(root/'src/xrGame/netcoop_items.inc').read_text(encoding='utf-8').split('void server_on_item_action(',1)[1]
body=re.search(r'\btry\s*\{.*?\}\s*catch\s*\(\.\.\.\)\s*\{.*?\}',source,re.S)[0]
cpp=r'''
#include <cassert>
#include <string>
#include <stdexcept>
using LPCSTR=const char*;
using xr_string=std::string;
struct Owner{unsigned ID=42;};
struct Client{Owner* owner;std::string netcoop_login="owner";};
struct Functor{
 LPCSTR result="";bool throws=false;
 LPCSTR operator()(int actor,int kind,int item,int target,LPCSTR action,LPCSTR login){
  assert(actor==42&&kind==1&&item==7&&target==65535);
  assert(std::string(action)=="upgrade 0 1.1"&&std::string(login)=="owner");
  if(throws)throw std::runtime_error("Lua failure");return result;
 }
};
std::string dispatch(LPCSTR supplied_result,bool throws){
 Owner owner;Client client{&owner};Client* CL=&client;
 int kind=1,item=7,target=65535;LPCSTR action="upgrade 0 1.1";
 Functor run{supplied_result,throws};xr_string failure;
'''+body+r'''
 return failure;
}
int main(){
 assert(dispatch("",false).empty());
 assert(dispatch("missing kit",false)=="missing kit");
 assert(dispatch(nullptr,false)=="server item action returned no result");
 assert(dispatch("",true)=="server script error");
}
'''
with TemporaryDirectory() as d:
 p=Path(d)/'result.cpp';p.write_text(cpp);exe=Path(d)/('result.exe' if os.name=='nt' else 'result')
 args=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(p),'/Fe:'+str(exe)] if os.name=='nt'
       else ['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',str(p),'-o',str(exe)])
 subprocess.run(args,cwd=d,check=True);subprocess.run([str(exe)],cwd=d,check=True)
print('PASS actual native item-result branch: explicit success, rejection, missing Lua result and exception')
