"""CI-only actual downward floor admission; ray geometry is the engine boundary."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
header=(root/'src/xrGame/netcoop_actor_floor.h').read_text().replace('#pragma once','')
actor=(root/'src/xrGame/Actor.cpp').read_text(encoding='utf-8');network=(root/'src/xrGame/Actor_Network.cpp').read_text(encoding='utf-8')
assert 'physical_position,safe_position,"physics"'in actor
assert 'corrected,safe,"ack"'in network and 'accepted,safe,"owner"'in network
assert 'SGameMtl::flPassable' in network and 'm_netcoop_noclip && !riding' in network
source='#include <cassert>\n#include <limits>\n'+header+r'''
int main(){
 using namespace netcoop_actor_floor;Point out;unsigned calls=0;
 auto floor=[&](Point a,Point b,Hit&hit){++calls;if(a.y<0||b.y>=0)return false;const float t=a.y/(a.y-b.y);hit.position={a.x+(b.x-a.x)*t,0,a.z+(b.z-a.z)*t};hit.fraction=t;hit.normal_y=1;return true;};
 assert(clip({0,.01f,0},{.4f,-.4f,.2f},out,floor)&&out.y==.01f&&out.x>=0&&out.x<=.4f);
 assert(!clip({0,.01f,0},{.4f,.01f,.2f},out,floor)&&calls==1);
 assert(!clip({0,.01f,0},{.4f,1,.2f},out,floor)&&calls==1);
 assert(!clip({0,3,0},{1,2,0},out,floor)&&out.y==2);
 // At high FPS several tiny descents must not accumulate underneath the
 // ray's surface margin before the first step reaches a size threshold.
 Point slow{0,.01f,0};bool stopped=false;
 for(int i=0;i<100&&!stopped;++i){Point next=slow;next.y-=.002f;stopped=clip(slow,next,out,floor);slow=stopped?out:next;}
 assert(stopped&&slow.y==.01f);
 auto empty=[](Point,Point,Hit&){return false;};assert(!clip({0,1,0},{0,-2,0},out,empty));
 auto wall=[](Point,Point,Hit&h){h.position={0,0,0};h.fraction=.5f;h.normal_y=0;return true;};assert(!clip({0,1,0},{0,-1,0},out,wall));
 auto invalid=[](Point,Point,Hit&h){h.fraction=2;h.normal_y=1;return true;};assert(!clip({0,1,0},{0,-1,0},out,invalid));
 assert(!clip({0,std::numeric_limits<float>::quiet_NaN(),0},{0,-1,0},out,floor));
 // Source already below a face isn't teleported to an arbitrary overhead roof.
 assert(!clip({0,-2,0},{0,-3,0},out,floor));
 // Walking horizontally across a convex hill/curb must never snap X/Z backwards.
 auto convex_hill=[](Point a,Point b,Hit& hit){
  // A bump exists between x=1 and x=3 up to y=0.25, while ground at x=4 is y=-0.05.
  if(a.x<=3.f && b.x>=1.f){hit.position={1.5f,.20f,0};hit.fraction=.3f;hit.normal_y=.95f;return true;}
  return false;
 };
 assert(!clip({0,0,0},{4.f,-.05f,0},out,convex_hill)&&out.x==4.f&&out.y==-.05f);
 // Walking downhill under an overhead roof/bridge at y=2.0 must not snap onto the roof.
 auto roof=[](Point a,Point b,Hit& hit){
  if(a.y>=2.f && b.y<2.f){hit.position={b.x,2.f,b.z};hit.fraction=.5f;hit.normal_y=1.f;return true;}
  return false;
 };
 assert(!clip({0,2.5f,0},{3.f,.5f,0},out,roof)&&out.x==3.f&&out.y==.5f);
 // Penetrating a floor while moving horizontally lifts only Y without rolling back X/Z.
 assert(clip({0,.2f,0},{4.f,-.1f,2.f},out,floor)&&out.x==4.f&&out.z==2.f&&out.y==.01f);
  // 000119 regression: ODE capsule resting 1.2 cm inside ground (floor 6.515)
  // must not be lifted every frame (violent vertical jitter / fall effector).
  auto ground=[](Point a,Point b,Hit&hit){const float F=6.515f;if(a.y<F||b.y>=F)return false;const float t=(a.y-F)/(a.y-b.y);hit.position={a.x+(b.x-a.x)*t,F,a.z+(b.z-a.z)*t};hit.fraction=t;hit.normal_y=1;return true;};
  assert(!clip({0,6.521f,0},{0,6.513f,0},out,ground)&&out.y==6.513f);
  // Walking gently downhill with normal contact depth keeps X/Z and Y untouched.
  assert(!clip({0,6.515f,0},{.08f,6.504f,0},out,ground)&&out.x==.08f&&out.y==6.504f);
  // Walking while really sinking through the floor lifts Y only, never X/Z back.
  assert(clip({0,6.52f,0},{.08f,6.40f,.05f},out,ground)&&out.x==.08f&&out.z==.05f&&out.y>6.52f&&out.y<6.53f);
}
'''
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only in GitHub Actions')
with TemporaryDirectory(prefix='actor-floor-')as temp:
    p=Path(temp);cpp=p/'floor.cpp';exe=p/('floor.exe'if os.name=='nt'else'floor');cpp.write_text(source)
    args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX',str(cpp),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror',str(cpp),'-o',str(exe)]
    subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS actual floor policy: downward solid crossing, upward/open drop/wall/nonfinite refusal; owner/ACK/local-step wiring and foliage filter checked, actual geometry remains engine boundary')
