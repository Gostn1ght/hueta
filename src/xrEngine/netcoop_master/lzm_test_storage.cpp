// Compiled only in the GitHub test executable, never into the game project.
#ifdef LZM_TEST_FIXTURES
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "lzm_world_files.h"
#include "lzm_world.h"
#include "lzm_host.h"
#include <cassert>
#include <cstdio>

static void put_file(const std::filesystem::path& path,const std::string& bytes) {
    std::filesystem::create_directories(path.parent_path());std::ofstream out(path,std::ios::binary);out<<bytes;assert(out.good());
}
static std::string get_file(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary);std::ostringstream text;text<<in.rdbuf();return text.str();
}
static uint64_t fixture_fnv(const std::string& bytes) {uint64_t hash=14695981039346656037ULL;for(unsigned char c:bytes) {hash^=c;hash*=1099511628211ULL;}return hash;}
static std::string fixture_pointer(const std::string& slot,const std::string& engine,const std::string& lua) {
    return lzm::format("%s\nLZW3 %llu %llx %llu %llx\n",slot.c_str(),(unsigned long long)engine.size(),(unsigned long long)fixture_fnv(engine),
        (unsigned long long)lua.size(),(unsigned long long)fixture_fnv(lua));
}
static void wait_storage(lzm::WorldFiles& files) {
    const auto deadline=GetTickCount64()+20000;
    while(!files.ready() && GetTickCount64()<deadline) Sleep(25);
    assert(files.ready());
}
int lzm_storage_fixture(const std::wstring& folder) {
    using namespace lzm;
    const std::filesystem::path root(folder),legacy=root/L"appdata/server/savedgames",pending=root/L"appdata/master/pending/worlds";
    assert(!std::filesystem::exists(root));std::filesystem::create_directories(root);
    const auto plan=root/L"cluster.ltx";put_file(plan,"[locations]\nk00_marsh=127.0.0.1:45671\n");
    Store store((root/L"world.sqlite").wstring());World world(store,71,9,1000,10);
    std::string engine1(2*1024*1024+17,'A');engine1[3]=char(255);const std::string lua1="Lua-sidecar-one";
    put_file(legacy/L"zone_a.scop",engine1);put_file(legacy/L"zone_a.scoc",lua1);put_file(legacy/L"zone.current",fixture_pointer("zone_a",engine1,lua1));
    {WorldFiles files(store,folder,plan.wstring());wait_storage(files);assert(store.db.scalar("SELECT COUNT(*) FROM master_world_head")==1);}
    assert(get_file(pending/L"zone_a.scop")==engine1);
    assert(get_file(legacy/L"zone_a.scop")==engine1); // retained source backup
    // Same pointer but a damaged working file must be restored from SQLite.
    put_file(pending/L"zone_a.scop","damaged");
    {WorldFiles files(store,folder,plan.wstring());wait_storage(files);}
    assert(get_file(pending/L"zone_a.scop")==engine1);
    const std::string engine2="second engine snapshot",lua2="second Lua sidecar";
    put_file(pending/L"zone_b.scop",engine2);put_file(pending/L"zone_b.scoc",lua2);put_file(pending/L"zone.current",fixture_pointer("zone_b",engine2,lua2));
    {WorldFiles files(store,folder,plan.wstring());wait_storage(files);}
    assert(store.db.scalar("SELECT COUNT(*) FROM master_world_revision WHERE complete=1")==2);
    // Missing cache cannot make the retained old legacy world win over the DB.
    for(const auto& entry:std::filesystem::directory_iterator(pending)) if(entry.path().filename()!=L"_authority.json") std::filesystem::remove(entry.path());
    {WorldFiles files(store,folder,plan.wstring());wait_storage(files);}
    assert(get_file(pending/L"zone_b.scop")==engine2 && get_file(pending/L"zone_b.scoc")==lua2);
    assert(get_file(pending/L"zone.current")==fixture_pointer("zone_b",engine2,lua2));
    // Half-written new capture: retain the previous head and recover its pair.
    put_file(pending/L"zone_a.scop","third");put_file(pending/L"zone_a.scoc","wrong-sidecar");
    put_file(pending/L"zone.current",fixture_pointer("zone_a","third","expected-sidecar"));
    {WorldFiles files(store,folder,plan.wstring());wait_storage(files);}
    assert(get_file(pending/L"zone.current")==fixture_pointer("zone_b",engine2,lua2));
    assert(store.db.scalar("SELECT COUNT(*) FROM master_world_revision WHERE complete=0")==0);
    assert(store.db.scalar("SELECT COUNT(*) FROM master_world_part WHERE capture NOT IN (SELECT id FROM master_world_revision)")==0);
    puts("PASS actual native world storage: WAL SQLite BLOB chunks, coherent engine/Lua/pointer commit, restart, cache corruption repair, pending capture replay, old-backup protection, partial rollback");
    return 0;
}

namespace lzm {
struct HostControllerFixture {
    static int run(const std::wstring& root) {
        assert(!std::filesystem::exists(root));std::filesystem::create_directories(root);
        const auto plan=root+L"\\plan.ltx";
        put_file(plan,"[locations]\nk00_marsh=127.0.0.1:45671\nl01_escape=127.0.0.1:45673\n[launch]\nk00_marsh=hidden_base\nl01_escape=rookie_village\n[on_demand]\nk00_marsh=1\nl01_escape=1\n");
        const auto mailbox=root+L"\\appdata\\server\\netcoop_cluster";
        std::filesystem::create_directories(mailbox);
        put_file(mailbox+L"\\host_mode_k00_marsh.txt","on");
        put_file(mailbox+L"\\host_mode_l01_escape.txt","auto");
        put_file(mailbox+L"\\host_command_k00_marsh.txt","restart");
        put_file(mailbox+L"\\wake_l01_escape.txt","old route");
        HostController controller(root,plan);controller.stopping_=true;controller.worker_.join();
        assert(controller.maps_.size()==2);
        for(const auto& map:controller.maps_) {
            assert(map.mode=="off" && controller.mode(map)=="off" && !map.process);
            assert(!controller.exists(controller.file("host_command_",map)) && !controller.exists(controller.file("wake_",map)));
        }
        WSADATA winsock{};assert(WSAStartup(MAKEWORD(2,2),&winsock)==0);
        for(const int family:{AF_INET,AF_INET6}) {
            SOCKET socket=::socket(family,SOCK_DGRAM,IPPROTO_UDP);assert(socket!=INVALID_SOCKET);
            sockaddr_storage address{};int length=family==AF_INET ? sizeof(sockaddr_in):sizeof(sockaddr_in6);
            address.ss_family=ADDRESS_FAMILY(family);
            if(family==AF_INET6) {DWORD dual=0;assert(setsockopt(socket,IPPROTO_IPV6,IPV6_V6ONLY,(char*)&dual,sizeof(dual))==0);}
            assert(bind(socket,reinterpret_cast<sockaddr*>(&address),length)==0);
            assert(getsockname(socket,reinterpret_cast<sockaddr*>(&address),&length)==0);
            const int port=ntohs(family==AF_INET ? reinterpret_cast<sockaddr_in*>(&address)->sin_port:reinterpret_cast<sockaddr_in6*>(&address)->sin6_port);
            assert(controller.udp_owner(port)==GetCurrentProcessId());
            HostController::Map observed;observed.plan.name="k00_marsh";observed.plan.port=port;
            const auto original=controller.exe_;assert(!controller.adopt(observed) && observed.blocked);
            wchar_t self[4096]{};GetModuleFileNameW(nullptr,self,4096);controller.exe_=self;observed.blocked=false;
            assert(controller.adopt(observed) && observed.pid==GetCurrentProcessId());
            assert(!observed.sample_startup_peak);
            controller.observe_memory(observed,2,40,90);
            assert(controller.launch_commit(observed)==1.8); // adopted lifetime is not startup history
            controller.write(controller.file("host_mode_",observed),"on");observed.mode="on";
            controller.write(controller.file("host_command_",observed),"restart");
            controller.reset_startup_request(observed,true);
            assert(observed.process && observed.mode=="on" && !controller.exists(controller.file("host_command_",observed)));
            controller.write(controller.file("host_command_",observed),"stop");
            controller.reset_startup_request(observed,true);
            assert(controller.read(controller.file("host_command_",observed))=="stop");
            DeleteFileW(controller.file("host_command_",observed).c_str());
            controller.write(controller.file("host_mode_",observed),"off");
            CloseHandle(observed.process);controller.exe_=original;closesocket(socket);
        }
        WSACleanup();
        std::puts("PASS actual IPv4 and dual-stack IPv6 UDP owner lookup, foreign executable rejection and matching process adoption; no game started");
        std::puts("PASS startup cancels old on/auto/restart/wake requests, adopts live processes and preserves pending stop; no game started");
        auto& a=controller.maps_[0];auto& b=controller.maps_[1];
        assert(!a.process && !b.process); // no executable exists in this fixture
        // A client can coexist with this map when60GiB RAM is free. A later
        // gameplay/cache spike must not make a new load require its old peak.
        a.loading=true;a.sample_startup_peak=true;a.peak_commit=0;a.loading_peak_commit=0;a.healthy_at=0;
        controller.observe_memory(a,2,3,3.5);assert(a.peak_commit==3.5);
        a.loading=false;a.healthy_at=1;controller.observe_memory(a,2.5,4,4.5);
        assert(!a.sample_startup_peak && a.peak_commit==4.5);
        controller.observe_memory(a,3,40,90);
        assert(a.peak_commit==4.5 && a.private_commit==40 && a.working_set==3);
        controller.calculate_budget(60,128,64);controller.need_commit_=controller.launch_commit(a);
        assert(controller.memory_available() && controller.need_commit_<5.2);
        controller.need_commit_=999;
        assert(controller.memory_detail(a).find("5.2")!=std::string::npos);
        assert(controller.memory_detail(b).find("1.8")!=std::string::npos);
        controller.calculate_budget(60,128,2);controller.need_commit_=controller.launch_commit(a);
        assert(!controller.memory_available()); // genuine Windows commit shortage still blocked
        a.loading=true;a.sample_startup_peak=true;a.peak_commit=8;a.loading_peak_commit=0;a.healthy_at=0;
        controller.observe_memory(a,1,2,2);
        assert(a.peak_commit==8); // failed/incomplete reload cannot erase known startup needs
        a.loading=false;controller.observe_memory(a,1,2,2); // timeout is not a completed startup
        assert(a.peak_commit==8 && a.sample_startup_peak);
        a.healthy_at=1;controller.observe_memory(a,1,2,2);
        assert(a.peak_commit==2 && controller.launch_commit(a)>2.2 && controller.launch_commit(a)<2.4);
        a.peak_commit=0;a.sample_startup_peak=false;
        std::puts("PASS startup-only memory estimate:60GiB free RAM, gameplay peak excluded, adopted history ignored, per-map details and real commit gate; no game started");
        // The screenshot's real 16 GiB PC: 8.68 GiB available used to be
        // reduced to 5.68 and rejected by a hard 6 GiB physical-memory gate.
        controller.calculate_budget(8.68,16,20.38);
        assert(controller.memory_available() && controller.free_ram_>7.0);
        controller.calculate_budget(1.0,16,20);
        assert(!controller.memory_available() && controller.free_ram_==0);
        controller.calculate_budget(8.68,16,2);
        assert(!controller.memory_available()); // commit/pagefile is a separate limit
        controller.peak_ram_=2;controller.peak_commit_=4;
        controller.calculate_budget(8.68,16,20);
        assert(controller.need_ram_==0.8 && controller.need_commit_==1.8);
        controller.maps_[0].peak_commit=10;controller.maps_[1].peak_commit=0;
        assert(controller.launch_commit(controller.maps_[0])==11.5);
        assert(controller.launch_commit(controller.maps_[1])==1.8); // heavy map cannot inflate another map's gate
        controller.maps_[0].peak_commit=0;
        controller.peak_ram_=controller.peak_commit_=0;
        controller.calculate_budget(8.68,16,20);
        controller.enabled_=true;a.demand=false;controller.queue();
        assert(a.mode=="off" && a.state=="stopped" && !a.process && !a.blocked);
        // Explicit automatic mode is still supported and survives re-reading.
        controller.write(controller.file("host_mode_",b),"auto");assert(controller.mode(b)=="auto");
        controller.write(controller.file("host_mode_",b),"off");
        controller.free_ram_=0;controller.free_commit_=100;
        controller.write(controller.file("host_command_",a),"start");controller.update(a);controller.queue();
        assert(a.mode=="on" && a.state=="memory" && !a.process);
        controller.publish();
        auto blocked_view=loads(controller.read(controller.folder_+L"\\host_view_native.json"));
        assert(blocked_view["memory"]["need_ram_gb"]==0.8 && blocked_view["memory"]["need_commit_gb"]==1.8);
        assert(blocked_view["maps"][0]["detail"].get<std::string>().find("0.8")!=std::string::npos);
        controller.write(controller.file("host_command_",a),"stop");controller.update(a);controller.free_ram_=100;controller.queue();
        assert(a.mode=="off" && a.state=="stopped" && a.detail.empty() && !a.process);
        controller.write(controller.file("host_command_",a),"start");controller.update(a);controller.queue();
        // With sufficient RAM, the actual queue reaches CreateProcess. The
        // fixture deliberately has no server executable, so no game is run.
        assert(a.state=="failed" && a.blocked && a.detail.find("CreateProcess Win32=")==0);
        controller.write(controller.file("host_command_",a),"start");controller.update(a);
        controller.write(controller.folder_+L"\\host_master_paused.txt","paused");controller.queue();assert(a.state=="master_stopped" && !a.process);
        DeleteFileW((controller.folder_+L"\\host_master_paused.txt").c_str());controller.enabled_=false;controller.queue();assert(a.state=="master_wait");
        controller.enabled_=true;
        a.process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,GetCurrentProcessId());assert(a.process);
        a.pid=GetCurrentProcessId();a.loading=true;a.state="loading";a.launched=GetTickCount64();
        controller.write(controller.file("host_command_",b),"start");controller.update(b);controller.queue();
        assert(b.state=="queued" && !b.process);
        a.loading=false;a.healthy_at=0;a.state="loading_timeout";
        controller.write(controller.folder_+L"\\status_"+std::to_wstring(a.plan.port)+L".txt",std::to_string(time(nullptr))+" 0 129");
        controller.update(a);
        assert(a.state=="running" && a.healthy_at!=0); // a late ready heartbeat closes calibration too
        controller.write(controller.file("host_command_",a),"stop");controller.update(a);
        assert(a.state=="saving" && a.expected && a.mode=="off");
        assert(controller.read(controller.folder_+L"\\host_stop_"+std::to_wstring(a.plan.port)+L".txt")=="stop|"+std::to_string(GetCurrentProcessId()));
        assert(GetExitCodeProcess(a.process,&a.exit) && a.exit==STILL_ACTIVE); // stop never terminates the owner
        controller.budget();controller.publish();
        const auto view=loads(controller.read(controller.folder_+L"\\host_view_native.json"));assert(view["maps"].size()==2 && view["controller"]=="native");
        puts("PASS actual native controller: persistent stop/start, cancellation before launch, real memory gate, serialization, paused/recovering master, PID-bound saved stop, live snapshot; no game process started");
        puts("PASS memory regression: 8.68 GiB free can launch; physical and commit shortage blocked; learned peaks; fresh manual mode; cancelled memory wait clears; sufficient budget reaches CreateProcess; no game started");
        // A harmless short-lived Windows process stands in for a dedicated
        // process that saved its world before a cold idle exit. Never a game.
        CloseHandle(a.process);a.process=nullptr;a.pid=0;a.loading=false;
        for(bool matching:{false,true}) {
            wchar_t system[4096]{};assert(GetSystemDirectoryW(system,4096));
            std::wstring executable=std::wstring(system)+L"\\cmd.exe";
            std::wstring args=L"\""+executable+L"\" /d /c exit 0";
            STARTUPINFOW startup{sizeof(startup)};PROCESS_INFORMATION child{};
            assert(CreateProcessW(executable.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&child));
            CloseHandle(child.hThread);assert(WaitForSingleObject(child.hProcess,10000)==WAIT_OBJECT_0);
            b.process=child.hProcess;b.pid=child.dwProcessId;b.expected=false;b.loading=false;b.mode="on";b.blocked=false;
            controller.write(controller.file("host_mode_",b),"on");
            controller.write(mailbox+L"\\idle_exit_"+std::to_wstring(b.plan.port)+L".txt",std::to_string(b.pid+(matching ? 0:1)));
            controller.update(b);
            assert(!b.process && b.pid==0 && b.mode==(matching ? "auto":"off"));
            assert(b.state==(matching ? "dormant":"stopped"));
        }
        controller.queue();assert(b.state=="dormant" && !b.process);
        controller.write(controller.file("wake_",b),"new route");controller.queue();
        assert(b.state=="failed" && b.detail.find("CreateProcess Win32=")==0);
        puts("PASS actual idle exit: matching saved PID arms cold demand sleep, foreign PID cannot arm it, no unsolicited restart, a new route reaches launch; no game started");
        const std::vector<std::string> names={"k00_marsh","l01_escape","l08_yantar","jupiter","jupiter_underground"};
        assert(LocationLogs::map_for("xray_srv_jupiter_underground_test.log",names)=="jupiter_underground");
        assert(LocationLogs::map_for("xray_srv_jupiter_test.log",names)=="jupiter");
        assert(LocationLogs::map_for("xray_srv_test.log",names)=="k00_marsh");
        assert(LocationLogs::map_for("xray_srv_l02_garbage_test.log",names).empty());
        assert(LocationLogs::map_for("master.log",names).empty());
        const auto marsh=root+L"\\appdata\\server\\logs\\xray_srv_test.log";
        const auto escape=root+L"\\appdata\\logs\\xray_srv_l01_escape_test.log";
        put_file(marsh,"first\npartial");put_file(escape,"\xCF\xF0\xE8\xE2\xE5\xF2\n");
        std::vector<std::string> journal;set_log_sink([&](const std::string& line){journal.push_back(line);});
        LocationLogs logs;logs.poll(root,names);
        assert(std::find(journal.begin(),journal.end(),"[location:k00_marsh] first")!=journal.end());
        assert(std::find(journal.begin(),journal.end(),u8"[location:l01_escape] Привет")!=journal.end());
        auto count=journal.size();logs.poll(root,names);assert(journal.size()==count);
        {std::ofstream out(marsh,std::ios::binary|std::ios::app);out<<" completed\n";}
        logs.poll(root,names);assert(journal.size()==count+1 && journal.back()=="[location:k00_marsh] partial completed");
        put_file(marsh,"rotated\n");logs.poll(root,names);assert(journal.back()=="[location:k00_marsh] rotated");
        put_file(escape,std::string(20000,'x')+"\nlast bounded line\n");
        LocationLogs bounded;bounded.poll(root,names);assert(journal.back()=="[location:l01_escape] last bounded line");
        for(const auto& line:journal) assert(line.size()<8400);
        set_log_sink({});
        puts("PASS actual merged location journals: map tags, UTF8/CP1251, incremental reads, partial lines, truncation and bounded startup tail; no game started");
        return 0;
    }
};
}
int lzm_host_fixture(const std::wstring& root) {return lzm::HostControllerFixture::run(root);}
#endif
