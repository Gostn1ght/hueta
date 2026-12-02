"""Exercise actual terminal blowout timing and hit gate; native CI only."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess

if os.name != "nt" or os.environ.get("GITHUB_ACTIONS") != "true":
    raise SystemExit("Native checks run only in Windows GitHub Actions")
root = Path(__file__).resolve().parents[1] / "src/xrGame"


def method(file, signature):
    text = (root / file).read_text(encoding="utf-8")
    start = text.index(signature)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


methods = "\n".join([
    method("CustomZone.cpp", "bool CCustomZone::BlowoutState()"),
    method("CustomZone.cpp", "void CCustomZone::AffectObjects()"),
    method("MosquitoBald.cpp", "bool CMosquitoBald::BlowoutState()"),
    method("RadioactiveZone.cpp", "bool CRadioactiveZone::BlowoutState()"),
    method("HairsZone.cpp", "bool CHairsZone::BlowoutState()"),
])
source = r'''
#include <cassert>
#include <cstdio>
#include <vector>
using u32=unsigned;
struct {u32 dwFrame=1,dwPrecacheFrame=0;} Device;
namespace netcoop {bool active=true,client=false;bool enabled(){return active;}bool pure_client(){return client;}}
struct CGameObject {bool removed=false;bool getDestroy()const{return removed;}};
struct Contact {CGameObject* object;};
struct Flags {bool test(unsigned)const{return false;}};
struct CCustomZone {
    enum {eZoneStateBlowout=0,eZoneStateAccumulate=1,eBlowoutDisableIdle=1};
    using OBJECT_INFO_VEC_IT=std::vector<Contact>::iterator;
    int m_iStateTime=0,m_iPreviousStateTime=0,m_StateTime[2]={100,3000};
    u32 m_dwBlowoutExplosionTime=0,m_dwAffectFrameNum=0;
    bool m_bBlowoutOnce=false,m_script_moved_since_touch=false;
    Flags m_zone_flags;
    CGameObject player;
    std::vector<Contact> m_ObjectInfoMap{{&player}};
    unsigned hits=0,transitions=0,updates=0;bool disabled=false;
    void Affect(Contact*){++hits;}
    bool feel_touch_contact(CGameObject*){return true;}
    void PlayIdleParticles(){}
    void StopIdleParticles(){}
    void ZoneDisable(){disabled=true;}
    void SwitchZoneState(int){++transitions;m_iPreviousStateTime=m_iStateTime=0;}
    void UpdateBlowout(){
        ++updates;
        if(m_dwBlowoutExplosionTime >= u32(m_iPreviousStateTime) &&
           m_dwBlowoutExplosionTime < u32(m_iStateTime)) AffectObjects();
    }
    bool BlowoutState();void AffectObjects();
};
struct CMosquitoBald:CCustomZone {using inherited=CCustomZone;bool m_bLastBlowoutUpdate=false;bool BlowoutState();};
struct CRadioactiveZone:CCustomZone {using inherited=CCustomZone;bool BlowoutState();};
struct CHairsZone:CCustomZone {using inherited=CCustomZone;bool BlowoutState();};
''' + methods + r'''
template<class Zone> void cases(){
    // A real 100 ms Electra blowout, traversed in one dedicated tick.
    for(unsigned event: {0u,50u,100u}) for(int dt: {100,101,250}){
        Zone z;z.m_dwBlowoutExplosionTime=event;z.m_iStateTime=dt;
        assert(z.BlowoutState());assert(z.transitions==1&&z.hits==1);
        assert(!z.m_iStateTime&&!z.m_iPreviousStateTime);++Device.dwFrame;
    }
    // Usual short ticks still deliver just one hit, including an exact edge.
    for(unsigned event: {0u,50u,100u}){
        Zone z;z.m_dwBlowoutExplosionTime=event;
        for(int t: {25,50,75,100}){
            z.m_iPreviousStateTime=t-25;z.m_iStateTime=t;
            bool done=z.BlowoutState();assert(done==(t==100));++Device.dwFrame;
        }
        assert(z.hits==1);
    }
    // A hit delivered earlier in this same frame is not duplicated on exit.
    Zone already;already.m_iStateTime=100;already.m_dwAffectFrameNum=Device.dwFrame;
    assert(already.BlowoutState()&&!already.hits);++Device.dwFrame;
    // Events outside the current interval must not be replayed.
    Zone past;past.m_iPreviousStateTime=50;past.m_iStateTime=150;
    assert(past.BlowoutState()&&!past.hits);++Device.dwFrame;
    Zone once;once.m_bBlowoutOnce=true;once.m_iStateTime=250;
    assert(once.BlowoutState()&&once.hits==1&&once.disabled);++Device.dwFrame;
    Device.dwPrecacheFrame=1;Zone precache;precache.m_iStateTime=250;
    assert(precache.BlowoutState()&&!precache.hits);Device.dwPrecacheFrame=0;++Device.dwFrame;
    Zone destroyed;destroyed.player.removed=true;destroyed.m_iStateTime=250;
    assert(destroyed.BlowoutState()&&!destroyed.hits);++Device.dwFrame;
    // No new local client/SP authority or power multiplier is introduced.
    netcoop::client=true;Zone client;client.m_iStateTime=250;
    assert(client.BlowoutState()&&!client.hits);netcoop::client=false;++Device.dwFrame;
    netcoop::active=false;Zone sp;sp.m_iStateTime=250;
    assert(sp.BlowoutState()&&!sp.hits);netcoop::active=true;++Device.dwFrame;
}
int main(){cases<CMosquitoBald>();cases<CRadioactiveZone>();cases<CHairsZone>();
 std::puts("PASS actual Electra/radiation/hairs terminal timing, 25/100/250 ms ticks, boundaries, no replay, authority and precache gates");}
'''
with TemporaryDirectory(prefix="lz-zone-blowout-") as path:
    folder = Path(path)
    cpp = folder / "blowout.cpp"
    exe = folder / "blowout.exe"
    cpp.write_text(source, encoding="utf-8")
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX", str(cpp), "/Fe:"+str(exe)], cwd=folder, check=True)
    subprocess.run([str(exe)], cwd=folder, check=True, timeout=30)
