"""Compile actual spawn/state methods against renderer/zone boundary doubles, CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess

if os.environ.get('GITHUB_ACTIONS') != 'true':
    raise SystemExit('Native checks must run in GitHub Actions')
root = Path(__file__).resolve().parents[1]
code = (root/'src/xrGame/ZoneCampfire.cpp').read_text()

def method(signature):
    start = code.index(signature)
    body = code.index('{', start)
    depth = 1
    end = body + 1
    while depth:
        depth += (code[end] == '{') - (code[end] == '}')
        end += 1
    return code[start:end]

source = r'''
#include <cassert>
#include <cstdio>
using BOOL=bool;struct CSE_Abstract{};
constexpr bool FALSE=false,TRUE=true;constexpr unsigned rsR2=2,rsR3=4,rsR4=8,OVL_TIME=3000;
struct {unsigned bits=0;bool test(unsigned mask){return (bits&mask)!=0;}}psDeviceFlags;
struct {unsigned dwTimeGlobal=100;}Device;
struct Particle {static unsigned stops,destroys;void Stop(bool){++stops;}};
unsigned Particle::stops=0,Particle::destroys=0;
struct CParticlesObject {static void Destroy(Particle*& p){delete p;p=nullptr;++Particle::destroys;}};
struct CZoneCampfire;
namespace netcoop {bool active=true,client=false;unsigned spawned=0;
 bool enabled(){return active;}bool pure_client(){return client;}void client_campfire_spawned(CZoneCampfire*){++spawned;}}
struct Zone {enum {eZoneStateDisabled=3};bool spawn_ok=true;unsigned stopped=0,unlit=0,disabled=0;
 bool net_Spawn(CSE_Abstract*){return spawn_ok;}
 void StopIdleParticles(bool){++stopped;}void StopIdleLight(){++unlit;}void GoDisabledState(){++disabled;}void OnStateSwitch(int){++disabled;}};
struct CZoneCampfire:Zone {using inherited=Zone;
 bool m_turned_on=true;unsigned m_turn_time=90,enables=0,disables=0;Particle* m_pEnablingParticles=nullptr;
 void GoEnabledState(){++enables;}void GoDisabledState(){++disables;}
 void set_burning(bool);BOOL net_Spawn(CSE_Abstract*);
};
'''
source += method('void CZoneCampfire::set_burning(bool on)') + '\n'
source += method('BOOL CZoneCampfire::net_Spawn(CSE_Abstract* DC)') + '\n'
source += r'''
int main(){
 CSE_Abstract spawn;CZoneCampfire fire;fire.m_pEnablingParticles=new Particle;
 assert(fire.net_Spawn(&spawn));assert(!fire.m_turned_on&&!fire.m_turn_time);
 assert(!fire.m_pEnablingParticles&&Particle::stops==1&&Particle::destroys==1);
 assert(fire.stopped==1&&fire.unlit==1&&fire.disabled==1);
 // No renderer flags: the dedicated server and DX8 still change logical state.
 fire.set_burning(true);assert(fire.m_turned_on&&fire.enables==1&&fire.m_turn_time==3100);
 fire.set_burning(true);assert(fire.enables==1);
 fire.set_burning(false);assert(!fire.m_turned_on&&fire.disables==1);
 fire.set_burning(false);assert(fire.disables==1);
 netcoop::client=true;CZoneCampfire joined;assert(joined.net_Spawn(&spawn));assert(netcoop::spawned==1&&!joined.m_turned_on);
 CZoneCampfire rejected;rejected.spawn_ok=false;assert(!rejected.net_Spawn(&spawn)&&netcoop::spawned==1);
 netcoop::active=false;CZoneCampfire legacy;legacy.set_burning(false);assert(legacy.m_turned_on);
 psDeviceFlags.bits=rsR4;legacy.set_burning(false);assert(!legacy.m_turned_on);
 std::puts("PASS actual campfire cold spawn, transient particle cleanup, dedicated/DX8 state, idempotency and late-join hook");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp)/'spawn.cpp'
    exe = Path(tmp)/('spawn.exe' if os.name=='nt' else 'spawn')
    cpp.write_text(source)
    args = (['cl','/nologo','/std:c++17','/EHsc','/W4','/WX','/wd4100',str(cpp),'/Fe:'+str(exe)]
            if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-fsanitize=address,undefined',str(cpp),'-o',str(exe)])
    subprocess.run(args,cwd=tmp,check=True)
    subprocess.run([str(exe)],cwd=tmp,check=True)
