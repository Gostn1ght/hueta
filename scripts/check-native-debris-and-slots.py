"""Actual debris codec/collision policy and legacy slot overload, CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only in GitHub Actions')
root=Path(__file__).resolve().parents[1]
def method(file,signature):
    s=(root/file).read_text(encoding='utf-8-sig',errors='replace');a=s.index(signature);e=s.index('{',a)+1;depth=1
    while depth:depth+=(s[e]=='{')-(s[e]=='}');e+=1
    return s[a:e]
inline=method('src/xrGame/script_game_object.h','void MoveItemToSlot(CScriptGameObject* pItem, u16 slot_id)')
binding=(root/'src/xrGame/script_game_object_script3.cpp').read_text(encoding='utf-8-sig',errors='replace')
assert 'static_cast<void(CScriptGameObject::*)(CScriptGameObject*, u16)>' in binding
assert 'static_cast<void(CScriptGameObject::*)(CScriptGameObject*, u16, bool)>' in binding
source=r'''
#include "netcoop_debris_state.h"
#include <cassert>
#include <cstdio>
using u16=unsigned short;using CLClassBits=unsigned;constexpr bool TRUE=true;
namespace netcoop{bool client=false;bool pure_client(){return client;}}
struct Flags{unsigned value=0;void set(unsigned bits,bool enabled){if(enabled)value|=bits;else value&=~bits;}};
struct Shell{Flags flags;Flags&collide_class_bits(){return flags;}};
struct CPhysicsShellHolder{bool m_netcoop_debris=false;Shell shell;bool exists=true;
 Shell*PPhysicsShell(){return exists?&shell:nullptr;}void netcoop_apply_debris_collision();};
struct CScriptGameObject{unsigned calls=0;bool activation_blocked=true;u16 last_slot=0;
 void MoveItemToSlot(CScriptGameObject*,u16 slot,bool blocked){++calls;last_slot=slot;activation_blocked=blocked;}
''' + inline + r'''
};
''' + method('src/xrGame/PhysicsShellHolder.cpp','void CPhysicsShellHolder::netcoop_apply_debris_collision()') + r'''
int main(){
 std::string ini="[author_settings]\nvalue = 7\n";assert(!netcoop_debris::marked(ini));netcoop_debris::mark(ini);auto once=ini;
 assert(netcoop_debris::marked(ini));netcoop_debris::mark(ini);assert(ini==once&&ini.find("author_settings")!=std::string::npos);
 CPhysicsShellHolder whole;netcoop::client=true;whole.netcoop_apply_debris_collision();assert(!whole.shell.flags.value);
 CPhysicsShellHolder fragment;fragment.m_netcoop_debris=true;fragment.netcoop_apply_debris_collision();assert(fragment.shell.flags.value==(1u<<5));
 netcoop::client=false;CPhysicsShellHolder server_fragment;server_fragment.m_netcoop_debris=true;server_fragment.netcoop_apply_debris_collision();assert(!server_fragment.shell.flags.value);
 CScriptGameObject actor,item;actor.MoveItemToSlot(&item,8);assert(actor.calls==1&&actor.last_slot==8&&!actor.activation_blocked);
 actor.MoveItemToSlot(&item,12,true);assert(actor.calls==2&&actor.activation_blocked);
 std::puts("PASS persistent idempotent debris tag, whole-object collision preservation, client-only debris proxy exclusion and both native slot signatures");
}
'''
with TemporaryDirectory() as name:
    d=Path(name);cpp=d/'policy.cpp';exe=d/('policy.exe' if os.name=='nt' else 'policy');cpp.write_text(source,encoding='utf-8')
    args=(['cl','/nologo','/std:c++17','/EHsc','/W4','/WX','/I'+str(root/'src/xrGame'),str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-I',str(root/'src/xrGame'),str(cpp),'-o',str(exe)])
    subprocess.run(args,cwd=d,check=True);subprocess.run([str(exe)],cwd=d,check=True,timeout=30)
