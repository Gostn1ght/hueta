"""Compile the actual main-thread ingress drain; transport and clock are doubled."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess

root = Path(__file__).resolve().parents[1]
text = (root / 'src/xrGame/xrServer.cpp').read_text(encoding='utf-8')
start = text.index('void xrServer::netcoop_process_packets()')
body = text[start:text.index('\nvoid xrServer::AddDelayedPacket', start)]
source = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
#include <map>
using u8=uint8_t;using u16=uint16_t;using u32=uint32_t;
template<class T>using xr_vector=std::vector<T>;
template<class K,class V>using xr_map=std::map<K,V>;
#define CopyMemory std::memcpy
constexpr u16 M_CL_UPDATE=1;constexpr u32 NET_PacketSizeLimit=8192;
u32 clock_now=0,command_cost=0;u32 GetTickCount(){return clock_now;}
struct Lock{int depth=0;void Enter(){assert(depth==0);++depth;}void Leave(){assert(depth==1);--depth;}};
struct ClientID{u32 value=0;void set(u32 v){value=v;}};
struct NET_Packet{u32 timeReceive=0,value=0;u16 type=0;void construct(const void* ptr,u32 len){
 assert(len==6);const auto*p=static_cast<const u8*>(ptr);std::memcpy(&type,p,2);std::memcpy(&value,p+2,4);}};
struct xrServer{
 xr_vector<u8>m_netcoop_packets,m_netcoop_packets_work;Lock m_netcoop_packets_cs,csMessage;
 std::vector<u32>seen,sent;bool inject=false;
 void enqueue(u32 value,u16 type=2,u32 client_id=1){
  const u32 h[3]={client_id,123,6};const size_t offset=m_netcoop_packets.size();
  m_netcoop_packets.resize(offset+18);std::memcpy(m_netcoop_packets.data()+offset,h,12);
  std::memcpy(m_netcoop_packets.data()+offset+12,&type,2);std::memcpy(m_netcoop_packets.data()+offset+14,&value,4);
 }
 u32 OnMessage(NET_Packet&p,ClientID sender){assert(csMessage.depth==1&&sender.value==1&&p.timeReceive==123);
  seen.push_back(p.value);clock_now+=command_cost;
  if(inject){inject=false;assert(m_netcoop_packets_cs.depth==0);enqueue(100);}
  return 7;
 }
 void SendBroadcast(ClientID,NET_Packet&p,u32 result){assert(result==7&&csMessage.depth==0);sent.push_back(p.value);}
 void netcoop_process_packets();
};
''' + body + r'''
int main(){
 // An expensive burst yields after a complete command; arrivals stay behind older work.
 xrServer slow;for(u32 i=1;i<=20;++i)slow.enqueue(i);slow.inject=true;command_cost=1000;
 slow.netcoop_process_packets();assert((slow.seen==std::vector<u32>{1}));assert(!slow.m_netcoop_packets.empty());
 while(!slow.m_netcoop_packets.empty())slow.netcoop_process_packets();
 assert(slow.seen.size()==21&&slow.seen.back()==100&&slow.seen==slow.sent);
 for(u32 i=0;i<20;++i)assert(slow.seen[i]==i+1);
 // A fast batch has a generous count ceiling, with no reliable loss on the following frame.
 xrServer fast;command_cost=0;for(u32 i=0;i<1025;++i)fast.enqueue(i);
 fast.netcoop_process_packets();assert(fast.seen.size()==1024);fast.netcoop_process_packets();
 assert(fast.seen.size()==1025&&fast.seen.back()==1024&&fast.m_netcoop_packets.empty());
 // Position coalescing keeps reliable actions and only the newest queued position.
 xrServer positions;positions.enqueue(10,M_CL_UPDATE);positions.enqueue(20);positions.enqueue(11,M_CL_UPDATE);
 command_cost=4;positions.netcoop_process_packets();assert((positions.seen==std::vector<u32>{20}));
 positions.enqueue(12,M_CL_UPDATE);positions.enqueue(21);positions.netcoop_process_packets();
 positions.netcoop_process_packets();assert((positions.seen==std::vector<u32>{20,12,21}));
 // Unsigned time subtraction also yields across the millisecond timer wrap.
 xrServer wrap;clock_now=UINT32_MAX-1;command_cost=4;wrap.enqueue(1);wrap.enqueue(2);
 wrap.netcoop_process_packets();assert(wrap.seen.size()==1);wrap.netcoop_process_packets();assert(wrap.seen.size()==2);
 wrap.netcoop_process_packets();assert(wrap.seen.size()==2);
}
'''
if os.environ.get('GITHUB_ACTIONS') != 'true':
    raise SystemExit('Native checks run only on GitHub Actions')
with TemporaryDirectory(prefix='packet-budget-') as temporary:
    path = Path(temporary)
    cpp, exe = path / 'budget.cpp', path / ('budget.exe' if os.name == 'nt' else 'budget')
    cpp.write_text(source, encoding='utf-8')
    args = (['cl', '/nologo', '/std:c++17', '/EHsc', '/W4', '/WX', str(cpp), '/Fe:' + str(exe)]
            if os.name == 'nt' else ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', str(cpp), '-o', str(exe)])
    subprocess.run(args, cwd=path, check=True)
    subprocess.run([str(exe)], cwd=path, check=True)
print('PASS actual packet drain: time/count bounds, deferred FIFO before concurrent arrivals, reliable actions retained, position coalescing and clock wrap; no transport/gameplay acceptance')
