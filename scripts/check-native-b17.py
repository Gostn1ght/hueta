"""CI-only production zone transitions, proxy speed, drag force and prop hits.

Engine/ODE geometry, contacts and actual gameplay remain integration boundaries.
"""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only in GitHub Actions')
root=Path(__file__).resolve().parents[1]
def method(path,signature):
    s=(root/path).read_text(encoding='utf-8');start=s.index(signature);end=s.index('{',start)+1;depth=1
    while depth:depth+=(s[end]=='{')-(s[end]=='}');end+=1
    return s[start:end]
source=r'''
#include <cassert>
#include <cmath>
#include <string>
#include <vector>
#include <limits>
#include "netcoop_prop_mass.h"
using u8=unsigned char;using u16=unsigned short;
constexpr float EPS=1e-5f;
template<class T>T _min(T a,T b){return a<b?a:b;}
template<class T>T _max(T a,T b){return a>b?a:b;}
struct Fvector{float x=0,y=0,z=0;void set(float a,float b,float c){x=a;y=b;z=c;}void set(const Fvector&v){*this=v;}
 void sub(const Fvector&a,const Fvector&b){set(a.x-b.x,a.y-b.y,a.z-b.z);}void add(const Fvector&v){x+=v.x;y+=v.y;z+=v.z;}
 void mul(float n){x*=n;y*=n;z*=n;}void mad(const Fvector&a,const Fvector&b,float n){set(a.x+b.x*n,a.y+b.y*n,a.z+b.z*n);}
 float magnitude()const{return std::sqrt(x*x+y*y+z*z);}float dotproduct(const Fvector&v)const{return x*v.x+y*v.y+z*v.z;}};
bool _valid(float f){return std::isfinite(f);}bool _valid(const Fvector&v){return _valid(v.x)&&_valid(v.y)&&_valid(v.z);}
namespace zones {
namespace netcoop{bool active=true,client=false;bool enabled(){return active;}bool pure_client(){return active&&client;}}
constexpr u16 GE_ZONE_STATE_CHANGE=1;
struct NET_Packet{u8 value=0;bool present=true;unsigned r_elapsed(){return present?1:0;}void r_u8(u8&v){v=value;present=false;}void w_u8(u8 v){value=v;}};
struct Base{void OnEvent(NET_Packet&,u16){}};
struct CCustomZone:Base{using inherited=Base;
 enum EZoneState{eZoneStateIdle,eZoneStateAwaking,eZoneStateBlowout,eZoneStateAccumulate,eZoneStateDisabled,eZoneStateMax};
 EZoneState m_eZoneState=eZoneStateIdle;bool server=true,enabled=true;int m_iStateTime=77,m_iPreviousStateTime=66;
 unsigned waking=0,accum=0,exited=0;std::vector<NET_Packet>sent;
 std::vector<int>m_ObjectInfoMap{1,2},feel_touch{1,2};using OBJECT_INFO_VEC_IT=std::vector<int>::iterator;
 bool OnServer(){return server;}u16 ID(){return 1;}void Enable(){enabled=true;}void Disable(){enabled=false;}
 void PlayAwakingParticles(){++waking;}void PlayAccumParticles(){++accum;}
 void u_EventGen(NET_Packet&,u16,u16){}void u_EventSend(NET_Packet&p){sent.push_back(p);}void exit_Zone(int){++exited;}
 void OnEvent(NET_Packet&,u16);void OnStateSwitch(EZoneState);void SwitchZoneState(EZoneState);void GoDisabledState();void GoEnabledState();};
'''
for sig in ('void CCustomZone::OnEvent(','void CCustomZone::OnStateSwitch(','void CCustomZone::SwitchZoneState(','void CCustomZone::GoDisabledState(','void CCustomZone::GoEnabledState('):source+=method('src/xrGame/CustomZone.cpp',sig)+'\n'
source+=r'''
void test(){CCustomZone z;z.SwitchZoneState(CCustomZone::eZoneStateAwaking);assert(z.waking==1&&z.m_iStateTime==0&&z.sent.size()==1);
 z.SwitchZoneState(CCustomZone::eZoneStateBlowout);auto old=z.sent.front();z.m_iStateTime=40;
 z.OnEvent(old,GE_ZONE_STATE_CHANGE);assert(z.m_eZoneState==CCustomZone::eZoneStateBlowout&&z.m_iStateTime==40&&z.waking==1);
 z.GoDisabledState();assert(!z.enabled&&z.m_ObjectInfoMap.empty()&&z.feel_touch.empty()&&z.exited==2);
 z.GoEnabledState();assert(z.enabled&&z.m_eZoneState==CCustomZone::eZoneStateIdle);
 CCustomZone observer;observer.server=false;auto packet=z.sent[0];observer.OnEvent(packet,GE_ZONE_STATE_CHANGE);assert(observer.waking==1);
 packet.value=255;packet.present=true;observer.OnEvent(packet,GE_ZONE_STATE_CHANGE);assert(observer.m_eZoneState==CCustomZone::eZoneStateAwaking);
 packet.present=false;observer.OnEvent(packet,GE_ZONE_STATE_CHANGE);assert(observer.waking==1);
 netcoop::client=true;observer.GoDisabledState();observer.GoEnabledState();assert(observer.sent.empty());netcoop::client=false;
 netcoop::active=false;CCustomZone stock;stock.SwitchZoneState(CCustomZone::eZoneStateAwaking);assert(stock.m_eZoneState==CCustomZone::eZoneStateIdle);
 packet=stock.sent[0];stock.OnEvent(packet,GE_ZONE_STATE_CHANGE);assert(stock.waking==1);}
}
namespace fuzz {
struct CObject{virtual~CObject()=default;};template<class T>T smart_cast(CObject*p){return dynamic_cast<T>(p);}
struct Move{float speed=0;float GetVelocityActual(){return speed;}Fvector control;void AddControlVel(const Fvector&v){control=v;}};
struct Phys{Move move;Move*movement(){return &move;}};
struct CEntityAlive:CObject{Phys phys;bool local=true;Phys*character_physics_support(){return &phys;}bool Local(){return local;}};
struct CActor:CEntityAlive{bool proxy=false;Fvector reported;const Fvector&netcoop_owner_velocity(){return reported;}};
namespace netcoop{bool active=true;bool enabled(){return active;}bool server_player_copy(CActor*a){return a->proxy;}}
struct Entry{CObject*object;};
struct CHairsZone{std::vector<Entry>m_ObjectInfoMap;using OBJECT_INFO_VEC_IT=std::vector<Entry>::iterator;float m_min_speed_to_react=6;int wakes=0;
 enum{eZoneStateAwaking=1};void SwitchZoneState(int){++wakes;}void CheckForAwaking();};
struct CBaseGraviZone{float m_fThrowInImpulseAlive=10,relative=.5f;float Radius(){return 1;}float RelativePower(float,float){return relative;}
 void AffectPullAlife(CEntityAlive*,const Fvector&,float);};
'''+method('src/xrGame/HairsZone.cpp','void CHairsZone::CheckForAwaking()')+'\n'+method('src/xrGame/GraviZone.cpp','void CBaseGraviZone::AffectPullAlife(')+r'''
void test(){CActor a;a.proxy=true;a.reported.z=8;CHairsZone z;z.m_ObjectInfoMap={{&a}};z.CheckForAwaking();assert(z.wakes==1);
 a.reported.z=6;z.wakes=0;z.CheckForAwaking();assert(!z.wakes);a.reported.z=0;a.phys.move.speed=0;z.CheckForAwaking();assert(!z.wakes);
 a.proxy=false;a.phys.move.speed=8;z.CheckForAwaking();assert(z.wakes==1);
 CBaseGraviZone gravity;gravity.AffectPullAlife(&a,{0,0,1},.5f);assert(std::abs(a.phys.move.control.z-17.0f)<1e-5f);
 CEntityAlive npc;gravity.AffectPullAlife(&npc,{0,0,1},.5f);assert(std::abs(npc.phys.move.control.z-.3125f)<1e-5f);
 netcoop::active=false;gravity.AffectPullAlife(&a,{0,0,1},.5f);assert(std::abs(a.phys.move.control.z-.3125f)<1e-5f);}
}
namespace drag {
struct Matrix{Fvector c;void transform_tiny(Fvector&p){p.add(c);}};struct Holder{Matrix x;Matrix&ObjectXFORM(){return x;}};
struct Char{Holder holder;Holder*PhysicsRefObject(){return &holder;}};
struct Bone{Matrix mTransform;};struct Shell{float mass=70;float getMass(){return mass;}};
struct CPHElement{Shell shell;Fvector position,velocity,force;float magnitude=0;unsigned wakes=0;
 void Enable(){++wakes;}void GetGlobalPositionDynamic(Fvector*p){*p=position;}void get_LinearVel(Fvector&v){v=velocity;}
 Shell*PhysicsShell(){return &shell;}void applyForce(const Fvector&v,float m){force=v;magnitude=m;}};
struct CPHCapture{CPHElement element;CPHElement*m_taget_element=&element;Char character;Char*m_character=&character;Bone bone;Bone*m_capture_bone=&bone;
 bool m_network_drag=false,m_network_seeded=false,b_character_feedback=true,released=false;float m_network_step=.02f,m_pull_distance=2;
 Fvector m_network_anchor,m_network_position,m_network_velocity;void Release(){released=true;}
 void CapturePosition(Fvector&);void SetNetworkDragAnchor(const Fvector&);void pull(Fvector dir,float dist);
};
'''+method('src/xrPhysics/PHCapture.cpp','void CPHCapture::SetNetworkDragAnchor(')+'\n'+method('src/xrPhysics/PHCapture.cpp','void CPHCapture::CapturePosition(')+'\n'
pull=method('src/xrPhysics/PHCapture.cpp','void CPHCapture::PullingUpdate()');start=pull.index('    if (m_network_drag)');end=pull.index('\n\tif (dist <',start)
source+='void CPHCapture::pull(Fvector dir,float dist){\n'+pull[start:end]+'}\n'
source+=r'''
void test(){CPHCapture c;c.bone.mTransform.c={1,2,3};Fvector p;c.CapturePosition(p);assert(p.x==1&&p.y==2&&p.z==3);
 c.SetNetworkDragAnchor({100,0,0});assert(!c.b_character_feedback&&c.element.wakes==1);
 c.CapturePosition(p);assert(p.x<=.80001f&&_valid(p));c.SetNetworkDragAnchor({-100,0,0});Fvector previous=p;c.CapturePosition(p);
 Fvector delta;delta.sub(p,previous);assert(delta.magnitude()<=8*.02f+.0001f);
 c.m_network_velocity={};c.pull({1,0,0},.8f);assert(c.element.magnitude<=70*18&&c.element.force.x>0&&!c.released);
 c.element.velocity.x=100;c.m_network_velocity={};c.pull({1,0,0},.8f);assert(c.element.force.x<0&&c.element.magnitude<=70*18);
 c.element.velocity.x=std::numeric_limits<float>::quiet_NaN();c.pull({1,0,0},1);assert(c.released);}
}
namespace barrel {
namespace ALife{enum{eHitTypeFireWound=1,eHitTypeExplosion=2};}
namespace netcoop{bool client=false;bool pure_client(){return client;}bool enabled(){return true;}}
struct SHit{float impulse=500;int kind=1;Fvector dir{0,0,1};float phys_impulse(){return impulse;}int type(){return kind;}
 const Fvector&direction(){return dir;}Fvector bone_space_position(){return{};}int bone(){return 1;}};
struct Element{bool fixed=false;void Fix(){fixed=true;}};
struct Shell{std::vector<Element>elements=std::vector<Element>(2);u16 get_ElementsNumber(){return u16(elements.size());}Element*get_ElementByStoreOrder(u16 i){return &elements[i];}float mass=25,last=0;Fvector velocity;float getMass(){return mass;}void applyHit(Fvector,const Fvector&d,float p,int,int){last=p;Fvector step=d;step.mul(p/mass);velocity.add(step);}};
struct CObject{virtual~CObject()=default;};template<class T>T smart_cast(CObject*p){return dynamic_cast<T>(p);}
struct CPhysicsShellHolder:CObject{Shell shell;Shell*m_pPhysicsShell=&shell;std::string visual=R"(dynamics\balon\bochka_fuel.ogf)";
 Shell*PPhysicsShell(){return m_pPhysicsShell;}void freeze();
 const std::string&cNameVisual(){return visual;}void PHGetLinearVell(Fvector&v){v=shell.velocity;}void PHHit(SHit&);};
struct CEntityAlive:CPhysicsShellHolder{};struct CMissile:CPhysicsShellHolder{};struct CCustomRocket:CPhysicsShellHolder{};
'''
spawn=method('src/xrGame/PhysicObject.cpp','BOOL CPhysicObject::net_Spawn(')
a=spawn.index('    if(netcoop::pure_client())');b=spawn.index('\n    }',a)+6
source+='void CPhysicsShellHolder::freeze(){'+spawn[a:b]+'}\n'
source+=method('src/xrGame/PhysicsShellHolder.cpp','void CPhysicsShellHolder::PHHit(')+r'''
void test(){SHit h;CPhysicsShellHolder b;
 b.freeze();assert(!b.shell.elements[0].fixed);netcoop::client=true;b.freeze();assert(b.shell.elements[0].fixed&&b.shell.elements[1].fixed);netcoop::client=false;for(int i=0;i<1000;++i)b.PHHit(h);assert(b.shell.velocity.z<=2.00001f);
 b.shell.last=0;netcoop::client=true;b.PHHit(h);assert(b.shell.last==0);netcoop::client=false;
 h.kind=ALife::eHitTypeExplosion;b.PHHit(h);assert(b.shell.last==500);
 CPhysicsShellHolder crate;crate.visual="wood";h.kind=1;crate.PHHit(h);assert(crate.shell.last==8);
 netcoop::client=true;CEntityAlive actor;actor.PHHit(h);assert(actor.shell.last==500);}
}
int main(){zones::test();fuzz::test();drag::test();barrel::test();}
'''
with TemporaryDirectory(prefix='b17-')as tmp:
    p=Path(tmp);cpp=p/'test.cpp';exe=p/('test.exe'if os.name=='nt'else'test');cpp.write_text(source,encoding='utf-8')
    inc=str(root/'src/xrGame')
    args=['cl','/nologo','/std:c++17','/EHsc','/utf-8','/W4','/WX','/I'+inc,str(cpp),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror','-I'+inc,str(cpp),'-o',str(exe)]
    subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual B17 zone phase/loopback/legacy controls, proxy fuzz speed, gravi profile, bounded damped drag and authoritative barrel impulses')
