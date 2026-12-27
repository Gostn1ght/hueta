"""CI-only actual condition admission prefix and zone contact/frame methods.

Engine spatial queries and final condition integration are boundary doubles.
This does not claim original damage balance or an ODE/gameplay session.
"""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]/'src/xrGame'
def method(file,signature):
    text=(root/file).read_text(encoding='utf-8');start=text.index(signature);end=text.index('{',start)+1;depth=1
    while depth:
        depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[start:end]
prefix=method('ActorCondition.cpp','void CActorCondition::UpdateCondition()').split('\n\tfloat base_weight')[0]
condition=r'''
#include <cassert>
struct CEffectorCam{};enum ECamEffectorType{effAlcohol};
struct CEffectorPP{};enum EEffectorPPType{effPsyHealth};
struct Camera{CEffectorCam* GetCamEffector(ECamEffectorType){return nullptr;}CEffectorPP* GetPPEffector(EEffectorPPType){return nullptr;}};
struct CActor {Camera camera;Camera& Cameras(){return camera;}bool local=false,alive=true,known=true;unsigned id=1;unsigned ID(){return id;}bool Local(){return local;}bool g_Alive(){return alive;}};
CActor* bound=nullptr;CActor* g_actor=nullptr;bool g_dedicated_server=true,restoring=false,authority=true,god=false;
namespace netcoop {
bool server_character_restoring(unsigned){return restoring;}
bool server_player_copy(CActor* actor){return authority&&actor->known;}
struct ServerVictimScope{CActor* before;ServerVictimScope(CActor* actor):before(bound){bound=actor;}~ServerVictimScope(){bound=before;}};
}
struct View {CActor* CurrentViewEntity(){return nullptr;}};View view;View& Level(){return view;}
struct Flags {bool test(int){return false;}}psActorFlags;enum{AF_GODMODE_RT};
bool GodMode(CActor*){return god;}void RemoveEffector(CActor*,int){}
template<class T>void clamp(T& v,T lo,T hi){if(v<lo)v=lo;if(v>hi)v=hi;}
struct Base {float health=1,delta=-.25f;unsigned calls=0;void UpdateCondition(){health+=delta;delta=0;++calls;}};
struct CActorCondition:Base {
 using inherited=Base;CActor* m_object;float m_fV_AlcoholSleep=0,m_fV_Alcohol=0,m_fAlcohol=0,m_fDeltaTime=.1f,m_fPsyHealth=1,m_fPsyHealthMax=1,m_fDeltaPsyHealth=0;
 bool IsSleeping(){return false;}CActor& object(){return *m_object;}
 struct ActorView{Camera camera;Camera& Cameras(){return camera;}} actor_view;
 ActorView* Actor(){return &actor_view;}void UpdateSatiety(){}void UpdateBoosters(){}void UpdateCondition();
};
'''+prefix+r'''
 assert(bound==m_object);inherited::UpdateCondition();
}
int main(){
 CActor a,b;CActorCondition first;first.m_object=&a;first.UpdateCondition();
 assert(first.health==.75f&&first.delta==0&&first.calls==1&&!bound);
 CActorCondition second;second.m_object=&b;second.UpdateCondition();assert(second.health==.75f&&!bound);
 authority=false;CActorCondition observer;observer.m_object=&a;observer.UpdateCondition();assert(observer.calls==0);
 a.local=true;observer.UpdateCondition();assert(observer.calls==1);
 restoring=true;observer.delta=-.5f;observer.UpdateCondition();assert(observer.calls==1&&observer.delta==-.5f&&!bound);
 restoring=false;authority=true;a.local=false;a.alive=false;observer.UpdateCondition();assert(observer.calls==1);
 a.alive=true;a.known=false;observer.UpdateCondition();assert(observer.calls==1);
 a.known=true;god=true;observer.UpdateCondition();assert(observer.calls==1&&!bound);
}
'''
contacts=r'''
#include <cassert>
#include <vector>
using u32=unsigned;constexpr bool FALSE=false,TRUE=true;
struct Fvector {float x=0;};struct Fsphere{Fvector P;float R=2;};
struct Shape{Fsphere s;const Fsphere& getSphere(){return s;}};
struct Matrix{void transform_tiny(Fvector& p,const Fvector& from){p=from;}};
struct CGameObject{virtual ~CGameObject()=default;bool allowed=true;CGameObject* lua_game_object(){return this;}};
struct CEntityAlive:CGameObject{bool alive=true;bool g_Alive(){return alive;}};
template<class T>T smart_cast(CGameObject* obj){return dynamic_cast<T>(obj);}
namespace luabind {template<class T>struct functor{bool operator()(void*,CGameObject* obj){return obj->allowed;}};}
struct Engine{template<class T>bool functor(const char*,T&){return true;}};
struct AI{Engine e;Engine& script_engine(){return e;}}ai_value;AI& ai(){return ai_value;}
namespace netcoop {bool active=true,client=false;bool enabled(){return active;}bool pure_client(){return client;}}
struct {unsigned dwTimeDelta=16;}Device;
struct Base{unsigned updates=0;void UpdateCL(){++updates;}};
struct Flags{unsigned bits=1;bool test(unsigned mask){return (bits&mask)!=0;}void set(unsigned mask,bool on){if(on)bits|=mask;else bits&=~mask;}};
struct Info {CGameObject* object;unsigned dw_time_in_zone=0;bool small_object=false,zone_ignore=false;};
using SZoneObjectInfo=Info;
struct CCustomZone:Base {
 using inherited=Base;using OBJECT_INFO_VEC_IT=std::vector<Info>::iterator;
 enum{eFastMode=1,eZoneIsActive=2,eZoneStateIdle=0};Flags m_zone_flags;
 bool enabled=true,m_script_moved_since_touch=true;unsigned touches=0,awake=0,workloads=0;int m_eZoneState=0;
 int m_iDisableHitTime=-1,m_iDisableHitTimeSmall=-1,m_iDisableIdleTime=-1;
 Shape shape;Matrix matrix;CEntityAlive player;std::vector<Info> m_ObjectInfoMap;
 bool IsEnabled(){return enabled;}Shape* CFORM(){return &shape;}Matrix& XFORM(){return matrix;}void* lua_game_object(){return this;}
 void feel_touch_update(Fvector,float){++touches;if(m_ObjectInfoMap.empty())m_ObjectInfoMap.push_back({&player});}
 void StopObjectIdleParticles(CGameObject*){}void CheckForAwaking(){if(m_zone_flags.test(eZoneIsActive))++awake;}
 void UpdateWorkload(unsigned){++workloads;}void UpdateContacts(u32);void UpdateCL();
};
'''+method('CustomZone.cpp','void CCustomZone::UpdateContacts(')+method('CustomZone.cpp','void CCustomZone::UpdateCL()')+r'''
int main(){
 CCustomZone zone;zone.UpdateCL();assert(zone.touches==1&&zone.awake==1&&zone.workloads==1&&!zone.m_script_moved_since_touch);
 assert(zone.m_ObjectInfoMap[0].dw_time_in_zone==0);zone.UpdateContacts(300);assert(zone.m_ObjectInfoMap[0].dw_time_in_zone==300);
 zone.player.allowed=false;zone.UpdateCL();assert(!zone.m_zone_flags.test(zone.eZoneIsActive)&&zone.awake==2);
 zone.enabled=false;zone.UpdateCL();assert(zone.touches==3&&!zone.m_zone_flags.test(zone.eZoneIsActive));
 CCustomZone client;netcoop::client=true;client.UpdateCL();assert(client.touches==0&&client.workloads==1);
 netcoop::client=false;netcoop::active=false;client.UpdateCL();assert(client.touches==0&&client.workloads==2);
 netcoop::active=true;CCustomZone slow;slow.m_zone_flags.bits=0;slow.UpdateCL();assert(!slow.workloads&&!slow.touches);
}
'''
secondary=r'''
#include <cassert>
#include <cmath>
#include <vector>
struct Fvector {float x=0,y=0,z=0;void set(float a,float b,float c){x=a;y=b;z=c;}void normalize(){}float distance_to(const Fvector& other){return std::abs(x-other.x);}};
struct {float randF(float lo,float hi){return (lo+hi)/2;}}Random;
struct {unsigned dwFrame=1,dwPrecacheFrame=0;}Device;
struct CGameObject {virtual ~CGameObject()=default;bool removed=false;bool getDestroy(){return removed;}};
struct CPhysicsShellHolder:CGameObject {Fvector pos;unsigned id=1;bool contact=true;float Radius(){return 0;}float GetMass(){return 80;}unsigned ID(){return id;}Fvector Position(){return pos;}};
template<class T>T smart_cast(CGameObject* obj){return dynamic_cast<T>(obj);}
struct Info{CGameObject* object;bool zone_ignore=false;};
struct Shape{struct Sphere{Fvector P;}s;Sphere getSphere(){return s;}};
struct Matrix{void transform_tiny(Fvector& p,Fvector from){p=from;}};
struct CMosquitoBald {
 using OBJECT_INFO_VEC_IT=std::vector<Info>::iterator;
 std::vector<Info> m_ObjectInfoMap;unsigned m_dwAffectFrameNum=0;
 bool m_script_moved_since_touch=false;float m_fSecondaryHitPower=2,m_fHitImpulseScale=1;int m_eHitTypeBlowout=7;
 Shape shape;Matrix matrix;std::vector<unsigned> hits;std::vector<float> powers;
 Shape* CFORM(){return &shape;}Matrix& XFORM(){return matrix;}unsigned ID(){return 99;}float Radius(){return 2;}
 bool feel_touch_contact(CGameObject* obj){auto* phys=smart_cast<CPhysicsShellHolder*>(obj);return phys&&phys->contact;}
 float RelativePower(float dist,float radius){return dist<radius?1-dist*dist/(radius*radius):0;}
 void CreateHit(unsigned victim,unsigned,Fvector,float power,int,Fvector,float impulse,int kind){assert(kind==7&&impulse==80*power);hits.push_back(victim);powers.push_back(power);}
 void UpdateSecondaryHit();
};
#define VERIFY(value) assert(value)
'''+method('MosquitoBald.cpp','void CMosquitoBald::UpdateSecondaryHit()')+r'''
int main(){
 CGameObject unsupported;CPhysicsShellHolder ignored,actor,stale;actor.id=2;actor.pos.x=1;stale.contact=false;
 CMosquitoBald zone;zone.m_script_moved_since_touch=true;
 zone.m_ObjectInfoMap={{nullptr},{&unsupported},{&ignored,true},{&stale},{&actor}};
 zone.UpdateSecondaryHit();assert(zone.hits.size()==1&&zone.hits[0]==2&&zone.powers[0]==1.5f);
 zone.UpdateSecondaryHit();assert(zone.hits.size()==1);
 ++Device.dwFrame;Device.dwPrecacheFrame=1;zone.UpdateSecondaryHit();assert(zone.hits.size()==1);
 ++Device.dwFrame;Device.dwPrecacheFrame=0;actor.removed=true;zone.UpdateSecondaryHit();assert(zone.hits.size()==1);
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only in GitHub Actions')
with TemporaryDirectory(prefix='anomaly-authority-') as temporary:
    d=Path(temporary)
    for name,source in [('condition',condition),('contacts',contacts),('secondary',secondary)]:
        cpp=d/(name+'.cpp');exe=d/(name+('.exe' if os.name=='nt' else ''))
        cpp.write_text(source,encoding='utf-8')
        args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)] if os.name=='nt' else ['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
        subprocess.run(args,cwd=d,check=True);subprocess.run([str(exe)],cwd=d,check=True,timeout=30)
print('PASS actual remote condition admission and current-frame authority zone contacts; boundary doubles, no gameplay acceptance')
