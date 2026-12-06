"""CI-only production smoothing and performance math, not a game smoke test."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os,subprocess
root=Path(__file__).resolve().parents[1]
if os.environ.get('GITHUB_ACTIONS')!='true':raise SystemExit('Native checks run only in GitHub Actions')
source=r'''
#include <cassert>
#include <limits>
#include <cstdio>
#include <cstring>
#include "netcoop_projectile_smoothing.h"
#include "netcoop_perf_window.h"
#include "json.hpp"
namespace lzm {using json=nlohmann::json;inline json loads(const std::string& s){return json::parse(s);}}
#include "lzm_performance.h"
using u32=unsigned;using LPCSTR=const char*;
static u32 clock_ms=10000;u32 real_time_ms(){return clock_ms;}
struct xrClientData {struct{bool bLocal=false;}flags;void* owner=nullptr;
 float netcoop_client_fps=0,netcoop_client_frame_ms=0,netcoop_client_p95_ms=0;u32 netcoop_client_performance_received=0;};
PERFORMANCE_COMMAND
int main(){
 xrClientData client;int owner=1;client.owner=&owner;
 assert(!server_client_performance(&client,"player_state test"));
 assert(server_client_performance(nullptr,"client_perf 60 16 20"));
 assert(server_client_performance(&client,"client_perf nan 16 20") && !client.netcoop_client_performance_received);
 server_client_performance(&client,"client_perf 60 16 20 trailing");assert(!client.netcoop_client_performance_received);
 server_client_performance(&client,"client_perf 60 16");assert(!client.netcoop_client_performance_received);
 server_client_performance(&client,"client_perf 60 16 20");assert(client.netcoop_client_fps==60 && client.netcoop_client_performance_received==10000);
 ++clock_ms;server_client_performance(&client,"client_perf 50 20 40");assert(client.netcoop_client_fps==60);
 clock_ms+=1000;server_client_performance(&client,"client_perf 50 20 40");assert(client.netcoop_client_fps==50);
 client.flags.bLocal=true;clock_ms+=1000;server_client_performance(&client,"client_perf 70 14 20");assert(client.netcoop_client_fps==50);
 client.flags.bLocal=false;client.owner=nullptr;server_client_performance(&client,"client_perf 80 12 20");assert(client.netcoop_client_fps==50);
 using namespace netcoop_projectile_smoothing;
 State s;Vec v{10,0,0};
 auto p=s.update({1,0,0},v,{0,0,0},.016f,true);
 assert(p.x>0 && p.x<.5f); // first authoritative packet bridges visible throw
 auto same=s.update({1,0,0},v,p,0,false);assert(same.x==p.x);
 float last=p.x;
 for(int i=1;i<=30;++i){
  float target=1+i/60.f*10;
  // A late sample moves the target back while flight velocity stays forward.
  if(i==10)target-=.6f;
  p=s.update({target,0,0},v,p,1/60.f,i==10||i%3==0);
  assert(p.x>=last-1e-5f && std::isfinite(p.x));last=p.x;
 }
 // A real bounce is allowed to reverse direction.
 p=s.update({last-.1f,0,0},{-10,0,0},p,.016f,true);
 bool backwards=false;
 for(int i=0;i<20;++i){auto q=s.update({last-.2f-i*.15f,0,0},{-10,0,0},p,.016f,i%3==0);backwards|=q.x<p.x;p=q;}
 assert(backwards);
 s.constrain({2,0,0},{3,0,0});assert(s.position.x==2 && s.offset.x==-1);
 p=s.update({100,0,0},v,p,.016f,true);assert(p.x==100 && s.offset.x==0);
 s.reset();assert(!s.ready);
 s.update({1,0,0},v,{0,0,0},std::numeric_limits<float>::quiet_NaN(),true);assert(!s.ready);
 netcoop_perf::Window w;auto empty=w.summary();assert(empty.samples==0);
 for(int i=0;i<100;++i)w.add(i<95?10:100,0);
 auto a=w.summary();assert(a.samples==100 && a.p95==10 && a.ms==14.5 && std::fabs(a.fps-1000/14.5)<1e-6);
 for(int i=0;i<600;++i)w.add(125,100);
 a=w.summary();assert(a.samples==600 && a.fps==8 && a.ms==125 && a.active_ms==25 && a.idle_ms==100);
 w.add(-1,0);w.add(0,0);w.add(std::numeric_limits<double>::infinity(),0);assert(w.summary().ms==125);
 const std::string row=R"({"schema":1,"pid":4,"updated":100,"fps":60,"frame_ms":16.7,"clients":[]})";
 auto status=lzm::performance_status(row,4,100);assert(!status.is_null());
 assert(lzm::performance_number(status,"fps")==L"60.0");
 assert(lzm::performance_number(status,"p95_ms")==L"\u2014");
 assert(lzm::performance_status(row,5,100).is_null());
 assert(lzm::performance_status(row,4,116).is_null());
 assert(lzm::performance_status(row,4,94).is_null());
 assert(lzm::performance_status("",4,100).is_null());
 assert(lzm::performance_status("{broken",4,100).is_null());
 assert(lzm::performance_status("{\"schema\":\"wrong\"}",4,100).is_null());
 assert(netcoop_perf::valid_client(60,16.6,25));
 assert(!netcoop_perf::valid_client(0,16,25) && !netcoop_perf::valid_client(60,16,std::numeric_limits<double>::quiet_NaN()));
}
'''
sync=(root/'src/xrGame/netcoop_net_sync.inc').read_text(encoding='utf-8')
start=sync.index('bool server_client_performance(');end=sync.index('LPCSTR server_performance_status(',start)
source=source.replace('PERFORMANCE_COMMAND',sync[start:end])
assert 'pure_client()&&s_client_perf_supported&&' in sync
assert 'capability.w_stringZ("netcoop_perf_capability")' in sync
physics=(root/'src/xrGame/PhysicsShellHolder.cpp').read_text(encoding='utf-8')
assert 'm_netcoop_flight.update(' in physics and 'm_netcoop_flight.constrain(' in physics
assert 'latest_stamp!=m_netcoop_flight_stamp' in physics and 'if (ballistic && first.states.size()==1)' in physics
server=(root/'src/xrGame/xrServer.cpp').read_text(encoding='utf-8')
assert 'server_client_performance(CL,na_text)' in server and 'prof_server_frame' in server
with TemporaryDirectory(prefix='projectile-perf-')as tmp:
    p=Path(tmp);cpp=p/'check.cpp';exe=p/('check.exe'if os.name=='nt'else'check');cpp.write_text(source,encoding='utf-8')
    includes=[str(root/'src/xrGame'),str(root/'src/xrEngine/netcoop_master'),str(root/'src/3rd party/nlohmann')]
    args=['cl','/nologo','/std:c++17','/EHsc','/W4','/WX','/D_CRT_SECURE_NO_WARNINGS','/utf-8',*['/I'+inc for inc in includes],str(cpp),'/Fe:'+str(exe)]if os.name=='nt'else['g++','-std=c++17','-Wall','-Wextra','-Werror',*['-I'+inc for inc in includes],str(cpp),'-o',str(exe)]
    subprocess.run(args,cwd=p,check=True);subprocess.run([str(exe)],cwd=p,check=True)
print('PASS production projectile continuity, forward corrections, bounce, collision constraint, warp reset; FPS/p95/idle windows and invalid telemetry')
