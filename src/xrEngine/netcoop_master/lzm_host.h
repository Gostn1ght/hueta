// Native host control. No external watchdog, panel, Python or game-loop calls.
// The worker owns process handles; its mailbox and snapshots are atomic files.
#pragma once
#include "lzm_service.h"
#include "lzm_cluster_plan.h"
#include "lzm_location_logs.h"
#include "lzm_performance.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <psapi.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <chrono>
#include <ctime>
#pragma comment(lib,"iphlpapi.lib")
#pragma comment(lib,"psapi.lib")

namespace lzm {
class HostController
{
    friend struct HostControllerFixture;
    struct Map {
        PlanLocation plan;std::string start,world,mode="off",state="stopped",detail;
        bool demand=true,loading=false,expected=false,blocked=false;
        HANDLE process=nullptr;DWORD pid=0,exit=0;unsigned failures=0,players=0;
        uint64_t launched=0,retry_at=0,healthy_at=0,stop_requested_at=0;bool has_exit=false;
        double peak_commit=0,loading_peak_commit=0,working_set=0,private_commit=0;
        bool sample_startup_peak=false;
        uint64_t memory_reported=0;
        json performance;
    };
    std::wstring root_,folder_,exe_;
    std::vector<Map> maps_;
    LocationLogs logs_;
    HANDLE mutex_=nullptr;
    std::atomic<bool> stopping_{false},enabled_{false};
    std::atomic<bool> stop_all_{false};
    std::atomic<unsigned> active_{0};
    std::atomic<uint64_t> master_epoch_{0};
    std::thread worker_;
    // Physical headroom and commit capacity are different limits. Requiring
    // 6 GiB of both, after another 3 GiB reserve, prevented even the first
    // dedicated process from starting on otherwise usable machines.
    double free_ram_=0,free_commit_=0,need_ram_=1.5,need_commit_=3;
    double reserve_ram_=1,reserve_commit_=1,peak_ram_=0,peak_commit_=0;
    uint64_t last_heartbeat_=0;

    static std::string read(const std::wstring& path) {
        std::ifstream in(path,std::ios::binary);std::ostringstream s;s<<in.rdbuf();return plan_trim(s.str());
    }
    static bool exists(const std::wstring& path) {return GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES;}
    static void write(const std::wstring& path,const std::string& text) {
        const auto temporary=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
        {std::ofstream out(temporary,std::ios::binary|std::ios::trunc);if(!out || !(out<<text)) throw Unavailable("host control file cannot be written");}
        bool installed=false;
        for(unsigned attempt=0;attempt<40;++attempt) {
            if(MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {installed=true;break;}
            if(GetLastError()!=ERROR_SHARING_VIOLATION && GetLastError()!=ERROR_ACCESS_DENIED) break;
            Sleep(10);
        }
        if (!installed) {
            DeleteFileW(temporary.c_str());throw Unavailable("host control file cannot be installed");
        }
    }
    std::wstring file(const std::string& prefix,const Map& m) const {return folder_+L"\\"+widen(prefix+m.plan.name)+L".txt";}
    std::string mode(const Map& m) const {
        auto value=read(file("host_mode_",m));
        return value=="on" || value=="off" || value=="auto" ? value:"off";
    }
    void transition(Map& m,const std::string& state,const std::string& detail="") {
        if(m.state!=state || m.detail!=detail) {
            log_line(format("[diag][host] map=%s udp=%d pid=%lu state=%s -> %s reason=%s",m.plan.name.c_str(),m.plan.port,
                m.pid,m.state.c_str(),state.c_str(),detail.c_str()));m.state=state;m.detail=detail;
        }
    }
    // An existing dedicated process is adopted only when both its UDP owner
    // and its full executable path match. A foreign listener is never killed.
    DWORD udp_owner(int port) const {
        // SteamNetworkingSockets listens on [::] in dual-stack mode by
        // default. Windows lists that socket only in the IPv6 owner table.
        for(ULONG family:{2UL,23UL}) {
            ULONG bytes=0;
            if(GetExtendedUdpTable(nullptr,&bytes,FALSE,family,UDP_TABLE_OWNER_PID,0)!=ERROR_INSUFFICIENT_BUFFER) continue;
            std::vector<unsigned char> data(bytes);
            if(GetExtendedUdpTable(data.data(),&bytes,FALSE,family,UDP_TABLE_OWNER_PID,0)!=NO_ERROR) continue;
            auto matches=[&](DWORD raw) {return int(((raw&255)<<8)|((raw>>8)&255))==port;};
            if(family==2) {
                const auto table=reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(data.data());
                for(DWORD i=0;i<table->dwNumEntries;++i) if(matches(table->table[i].dwLocalPort)) return table->table[i].dwOwningPid;
            } else {
                const auto table=reinterpret_cast<const MIB_UDP6TABLE_OWNER_PID*>(data.data());
                for(DWORD i=0;i<table->dwNumEntries;++i) if(matches(table->table[i].dwLocalPort)) return table->table[i].dwOwningPid;
            }
        }return 0;
    }
    bool adopt(Map& m) {
        const DWORD pid=udp_owner(m.plan.port);if(!pid) return false;
        HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);
        if(!p) {transition(m,"failed","UDP port is owned by an inaccessible process "+std::to_string(pid));m.blocked=true;return false;}
        wchar_t path[4096];DWORD size=4096;
        const bool same=QueryFullProcessImageNameW(p,0,path,&size) && _wcsicmp(path,exe_.c_str())==0;
        if(!same) {CloseHandle(p);transition(m,"failed","UDP port occupied by another program pid="+std::to_string(pid));m.blocked=true;return false;}
        m.process=p;m.pid=pid;m.loading=true;m.launched=GetTickCount64();
        // A previously running process has an unknown loading history. Its
        // lifetime peak must not become this map's next startup requirement.
        m.sample_startup_peak=false;
        transition(m,"loading","adopted existing dedicated process");return true;
    }
    void stop_map(Map& m) {
        if(!m.process) return;
        write(folder_+L"\\host_stop_"+std::to_wstring(m.plan.port)+L".txt","stop|"+std::to_string(m.pid));
        m.expected=true;
        if(!m.stop_requested_at) m.stop_requested_at=GetTickCount64();
        transition(m,"saving","requested saved exit");
    }
    void reset_startup_request(Map& m,bool adopted) {
        // Requests belong to an operator session, not to a future window.
        // Keep running servers and pending STOP requests; discard old starts,
        // restarts and wake files before the worker can consume them.
        for(const auto& path:{file("host_command_",m),file("wake_",m)}) {
            if(path==file("host_command_",m) && read(path)=="stop") continue;
            if(!DeleteFileW(path.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND)
                throw Unavailable("cannot cancel stale launch request for "+m.plan.name);
        }
        if(!adopted) {
            if(m.mode!="off") log_line("[diag][host] cancelled previous launch session map="+m.plan.name+" mode="+m.mode);
            m.mode="off";write(file("host_mode_",m),"off");
        } else if(!exists(file("host_mode_",m))) {
            m.mode="on";write(file("host_mode_",m),"on");
        }
    }
    void command(Map& m) {
        const auto source=file("host_command_",m),claimed=source+L"."+std::to_wstring(GetCurrentProcessId())+L".claimed";
        if(!MoveFileExW(source.c_str(),claimed.c_str(),MOVEFILE_REPLACE_EXISTING)) return;
        const auto action=read(claimed);DeleteFileW(claimed.c_str());
        if(action!="start" && action!="stop" && action!="restart" && action!="auto") {log_line("[diag][host] invalid command for "+m.plan.name);return;}
        m.mode=action=="stop" ? "off":action=="auto" ? "auto":"on";
        write(file("host_mode_",m),m.mode);
        if(action!="stop") {m.failures=0;m.blocked=false;m.retry_at=0;m.has_exit=false;}
        log_line("[diag][host] operator map="+m.plan.name+" action="+action+" mode="+m.mode);
        if(action=="stop" || action=="restart") stop_map(m);
    }
    bool status(Map& m) {
        m.performance=json();
        std::istringstream in(read(folder_+L"\\status_"+std::to_wstring(m.plan.port)+L".txt"));
        uint64_t stamp=0;unsigned capacity=0;
        if(!(in>>stamp>>m.players>>capacity) || stamp+30<uint64_t(time(nullptr)) || stamp>uint64_t(time(nullptr))+5) {m.players=0;return false;}
        std::string rest,metrics;std::getline(in,rest);std::getline(in,metrics);
        m.performance=performance_status(metrics,m.pid,int64_t(time(nullptr)));
        return true;
    }
    void update(Map& m) {
        command(m);m.mode=mode(m);
        if(!m.process) return;
        DWORD exit=STILL_ACTIVE;
        if(!GetExitCodeProcess(m.process,&exit)) {transition(m,"failed","cannot inspect dedicated process");return;}
        if(exit!=STILL_ACTIVE) {
            const auto idle_file=folder_+L"\\idle_exit_"+std::to_wstring(m.plan.port)+L".txt";
            const bool cold=!m.expected && exit==0 && m.demand && read(idle_file)==std::to_string(m.pid);
            DeleteFileW(idle_file.c_str());
            CloseHandle(m.process);m.process=nullptr;m.has_exit=true;m.exit=exit;m.pid=0;
            const bool failure=!m.expected && (exit!=0 || m.loading);
            m.loading=false;m.healthy_at=0;
            if(failure) {++m.failures;m.blocked=m.failures>=3;m.retry_at=GetTickCount64()+30000ULL*(1ULL<<(std::min)(m.failures-1,3u));
                transition(m,m.blocked ? "failed":"retry","process exit="+std::to_string(exit));}
            else {
                if(cold) {m.mode="auto";write(file("host_mode_",m),"auto");transition(m,"dormant","world saved; process memory released; wakes when a player requests this map");}
                else {
                    if(!m.expected && (m.mode=="on" || !m.demand)) {m.mode="off";write(file("host_mode_",m),"off");}
                    transition(m,"stopped","saved or deliberate clean exit");
                }
            }
            m.expected=false;m.stop_requested_at=0;return;
        }
        if(m.expected && m.stop_requested_at && GetTickCount64()-m.stop_requested_at>25000) {
            log_line("[diag][host] graceful stop timeout (>25s) map="+m.plan.name+" pid="+std::to_string(m.pid)+"; terminating hung process");
            TerminateProcess(m.process,0);
            m.stop_requested_at=GetTickCount64();
            return;
        }
        if(m.mode=="off" && !m.expected) stop_map(m);
        if(!m.expected && master_epoch_) {
            try {
                const auto diagnostic=loads(read(folder_+L"\\admission_"+std::to_wstring(m.plan.port)+L".json"));
                const auto epoch=diagnostic.value("epoch",uint64_t(0));
                if(diagnostic.value("pid",0u)==m.pid && diagnostic.value("updated",int64_t(0))>=int64_t(time(nullptr))-45 && epoch && epoch!=master_epoch_) {
                    log_line("[diag][host] old master epoch at map="+m.plan.name+"; requesting saved restart");stop_map(m);
                }
            }catch(...) {}
        }
        const bool ready=status(m);
        if(ready && !m.expected) {
            if(m.loading || !m.healthy_at) {m.loading=false;m.healthy_at=GetTickCount64();DeleteFileW(file("wake_",m).c_str());}
            transition(m,"running","world is responding; master lease is checked separately");
            if(m.healthy_at && GetTickCount64()-m.healthy_at>300000) m.failures=0;
        }
        else if(m.loading && !m.expected && GetTickCount64()-m.launched>600000) {
            m.loading=false; // do not block every other map behind a hung load
            transition(m,"loading_timeout","no ready heartbeat after 600 seconds; process retained for diagnosis");
        }
    }
    void calculate_budget(double available_ram,double total_ram,double available_commit) {
        reserve_ram_=std::max(0.5,std::min(2.0,total_ram*0.1));
        reserve_commit_=1.0;
        free_ram_=std::max(0.0,available_ram-reserve_ram_);
        free_commit_=std::max(0.0,available_commit-reserve_commit_);
        // Trimming an idle process releases physical pages, not its commit.
        // Keep a small physical startup budget and learn commit per map.
        need_ram_=0.8;
        need_commit_=1.8;
    }
    double launch_commit(const Map& map) const {return std::max(1.8,map.peak_commit*1.15);}
    bool memory_available() const {return free_ram_>=need_ram_ && free_commit_>=need_commit_;}
    std::string memory_detail(const Map& map) const {
        return format("ОЗУ после резерва ОС: доступно %.1f ГБ, для запуска нужно 0.8 ГБ. Доступное выделение памяти Windows: %.1f ГБ, для этой локации нужно %.1f ГБ. Свободная ОЗУ и лимит выделения — разные показатели.",
            free_ram_,free_commit_,launch_commit(map));
    }
    void observe_memory(Map& map,double resident,double committed,double lifetime_peak) {
        peak_ram_=std::max(peak_ram_,resident);
        peak_commit_=std::max(peak_commit_,lifetime_peak);
        map.working_set=resident;map.private_commit=committed;
        if(map.sample_startup_peak) {
            // One final sample after the first ready heartbeat includes the
            // tail of loading. Later gameplay/cache peaks do not inflate the
            // next launch gate, even after the memory has already been freed.
            map.loading_peak_commit=std::max(map.loading_peak_commit,std::max(committed,lifetime_peak));
            // Retain known loading needs if the next process fails before
            // sampling. Only a completed load may replace them with less.
            const bool ready=map.healthy_at!=0;
            map.peak_commit=ready ? map.loading_peak_commit:std::max(map.peak_commit,map.loading_peak_commit);
            if(ready)map.sample_startup_peak=false;
        }
    }
    void budget() {
        MEMORYSTATUSEX memory{sizeof(memory)};if(!GlobalMemoryStatusEx(&memory)) throw Unavailable("memory counters unavailable");
        for(auto& m:maps_) if(m.process) {PROCESS_MEMORY_COUNTERS_EX counters{};counters.cb=sizeof(counters);
            if(GetProcessMemoryInfo(m.process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),sizeof(counters))) {
                observe_memory(m,double(counters.WorkingSetSize)/1073741824.0,
                    double(counters.PrivateUsage)/1073741824.0,
                    double(std::max(counters.PrivateUsage,counters.PeakPagefileUsage))/1073741824.0);
                if(GetTickCount64()-m.memory_reported>=30000) {
                    m.memory_reported=GetTickCount64();
                    log_line(format("[diag][memory] map=%s pid=%lu players=%u resident_gb=%.2f private_commit_gb=%.2f loading=%u",m.plan.name.c_str(),m.pid,m.players,m.working_set,m.private_commit,unsigned(m.loading)));
                }
            }}
        calculate_budget(double(memory.ullAvailPhys)/1073741824.0,double(memory.ullTotalPhys)/1073741824.0,
            double(memory.ullAvailPageFile)/1073741824.0);
    }
    void launch(Map& m) {
        if(adopt(m) || m.blocked) return;
        const auto log=m.plan.name=="k00_marsh" ? "srv":"srv_"+m.plan.name;
        const auto per_map_fsgame=root_+L"\\Master\\Servers\\"+widen(m.plan.name)+L"\\fsgame.ltx";
        const std::wstring fsgame_arg=exists(per_map_fsgame) ? (L"Master\\Servers\\"+widen(m.plan.name)+L"\\fsgame.ltx") : std::wstring(L"fsgame_server.ltx");
        std::wstring args=L"\""+exe_+L"\" -nosplashwindow -noprefetch -netcoop -multi_instance -netcoop_background -ignore_save_incompatibility -logname "+widen(log)+
            L" -fsltx "+fsgame_arg+L" -netport "+std::to_wstring(m.plan.port)+L" -netcoop_start_location="+widen(m.start)+L" -netcoop_world="+widen(m.world)+
            L" -netcoop_hibernate=1 "+(m.demand ? std::wstring(L"-netcoop_idle_exit=180 "):L"")+
            L"-start \"server(all/single/alife/new/portsv="+std::to_wstring(m.plan.port)+L"/maxplayers=129)\" \"client(localhost/name=serverauthority/port="+
            std::to_wstring(m.plan.port)+L"/portcl="+std::to_wstring(m.plan.port+1)+L")\"";
        DeleteFileW((folder_+L"\\host_stop_"+std::to_wstring(m.plan.port)+L".txt").c_str());
        DeleteFileW((folder_+L"\\status_"+std::to_wstring(m.plan.port)+L".txt").c_str());
        DeleteFileW((folder_+L"\\idle_exit_"+std::to_wstring(m.plan.port)+L".txt").c_str());
        STARTUPINFOW si{sizeof(si)};si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
        PROCESS_INFORMATION p{};
        if(!CreateProcessW(exe_.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW|NORMAL_PRIORITY_CLASS,nullptr,root_.c_str(),&si,&p)) {
            m.blocked=true;transition(m,"failed","CreateProcess Win32="+std::to_string(GetLastError()));return;
        }
        CloseHandle(p.hThread);m.process=p.hProcess;m.pid=p.dwProcessId;m.loading=true;m.expected=false;m.launched=GetTickCount64();
        m.loading_peak_commit=0;m.sample_startup_peak=true;m.healthy_at=0;
        transition(m,"loading","native serialized launch");
    }
    void queue() {
        const bool paused=!enabled_ || exists(folder_+L"\\host_master_paused.txt");
        bool loading=false;for(const auto& m:maps_) loading|=m.process && m.loading;
        for(auto& m:maps_) {
            if(m.process) continue;
            if(m.mode=="off") {transition(m,"stopped");continue;}
            const bool requested=m.mode=="on" || !m.demand || exists(file("wake_",m));
            if(!requested) {if(m.state!="dormant")transition(m,"stopped");continue;}
            if(m.blocked) continue;
            if(paused) {transition(m,exists(folder_+L"\\host_master_paused.txt") ? "master_stopped":"master_wait","waiting for master service and verified world storage");continue;}
            if(m.retry_at>GetTickCount64()) continue;
            if(loading) {transition(m,"queued","another map is loading");continue;}
            // Learn this map's loading peak, not its lifetime gameplay peak.
            need_ram_=0.8;need_commit_=launch_commit(m);
            if(!memory_available()) {transition(m,"memory","insufficient loading budget; see memory counters");continue;}
            if(exists(file("host_command_",m))) continue; // consume a late stop before launch
            launch(m);loading=m.process && m.loading;
        }
    }
    void publish() {
        json rows=json::array();
        unsigned active=0;for(const auto& map:maps_) active+=map.process!=nullptr;active_=active;
        for(const auto& m:maps_) rows.push_back({{"map",m.plan.name},{"port",m.plan.port},{"processId",m.pid},{"state",m.state},{"mode",m.mode},
            {"detail",m.state=="memory" ? memory_detail(m):m.detail},{"players",m.players},{"progress",m.state=="running" ? 100:0},{"failures",m.failures},
            {"startup_peak_commit_gb",m.peak_commit},{"launch_commit_gb",launch_commit(m)},
            {"resident_gb",m.process ? m.working_set:0},{"private_commit_gb",m.process ? m.private_commit:0},
            {"retry_seconds",m.retry_at>GetTickCount64() ? int((m.retry_at-GetTickCount64()+999)/1000):0},
            {"performance",m.process ? m.performance:json()},{"exit_code",m.has_exit ? json(m.exit):json()}});
        write(folder_+L"\\host_view_native.json",json({{"updated",int64_t(time(nullptr))},{"controller","native"},{"pid",GetCurrentProcessId()},
            {"maps",rows},{"memory",{{"free_gb",free_ram_},{"commit_gb",free_commit_},{"need_gb",need_commit_},
                {"need_ram_gb",need_ram_},{"need_commit_gb",need_commit_},{"reserve_ram_gb",reserve_ram_},{"reserve_commit_gb",reserve_commit_}}}}).dump());
        if(GetTickCount64()-last_heartbeat_>15000) {last_heartbeat_=GetTickCount64();
            log_line(format("[diag][host] heartbeat maps=%zu ram_available_gb=%.2f ram_need_gb=%.2f ram_reserved_gb=%.2f commit_available_gb=%.2f commit_need_gb=%.2f enabled=%u",
                maps_.size(),free_ram_,need_ram_,reserve_ram_,free_commit_,need_commit_,unsigned(enabled_.load())));}
    }
    void run() noexcept {
        while(!stopping_) {
            try {
                for(auto& m:maps_) {update(m);if(stop_all_ && m.process && !m.expected) stop_map(m);}
                budget();queue();publish();
                std::vector<std::string> names;for(const auto& m:maps_) names.push_back(m.plan.name);
                logs_.poll(root_,names);
            }
            catch(const std::exception& e) {log_line("[diag][host] controller error: "+std::string(e.what()));}
            for(int i=0;i<10 && !stopping_;++i) Sleep(100);
        }
    }
public:
    HostController(const std::wstring& root,const std::wstring& plan):root_(root),folder_(root+L"\\Master\\netcoop_cluster"),exe_(root+L"\\dedicated\\LostZoneServerDX11.exe") {
        std::filesystem::create_directories(folder_);
        std::string hash=sha256_hex(lower(narrow(root)));for(auto& c:hash) if(c>='a' && c<='f') c-=32;
        mutex_=CreateMutexW(nullptr,FALSE,(L"Local\\LostZoneCluster_"+widen(hash)).c_str());
        if(!mutex_ || GetLastError()==ERROR_ALREADY_EXISTS) {if(mutex_) CloseHandle(mutex_);mutex_=nullptr;throw Unavailable("another controller owns this server folder; close the old panel/watchdog");}
        try {
            const auto ini=parse_cluster_sections(read(plan));
            std::set<std::string> local={"","127.0.0.1","localhost","0.0.0.0"},hosts;
            wchar_t computer[256];DWORD computer_size=256;if(GetComputerNameW(computer,&computer_size)) local.insert(lower(narrow(computer)));
            ULONG adapter_bytes=0;GetAdaptersInfo(nullptr,&adapter_bytes);std::vector<unsigned char> adapters(adapter_bytes);
            if(adapter_bytes && GetAdaptersInfo(reinterpret_cast<IP_ADAPTER_INFO*>(adapters.data()),&adapter_bytes)==NO_ERROR)
                for(auto* a=reinterpret_cast<IP_ADAPTER_INFO*>(adapters.data());a;a=a->Next)
                    for(auto* ip=&a->IpAddressList;ip;ip=ip->Next) local.insert(ip->IpAddress.String);
            for(const auto& p:read_cluster(plan)) hosts.insert(lower(p.host));
            if(hosts.size()==1) local.insert(*hosts.begin());
            auto cluster=ini.find("cluster");if(cluster!=ini.end() && cluster->second.count("local_host")) local.insert(lower(cluster->second.at("local_host")));
            for(const auto& p:read_cluster(plan)) {
                if(!local.count(lower(p.host))) {log_line("[diag][host] remote map="+p.name+" address="+p.host+":"+std::to_string(p.port)+"; not launched on this PC");continue;}
                Map m;m.plan=p;
                auto launch=ini.find("launch");if(launch==ini.end() || !launch->second.count(p.name)) continue;
                m.start=launch->second.at(p.name);
                if(m.start.empty() || m.start.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos) throw Invalid("invalid start section for "+p.name);
                m.world=p.name=="k00_marsh" ? "zone":p.name=="l01_escape" ? "zone_escape":"zone_"+p.name;
                auto demand=ini.find("on_demand");m.demand=demand==ini.end() || !demand->second.count(p.name) || demand->second.at(p.name)!="0";
                m.mode=mode(m);
                reset_startup_request(m,adopt(m));
                maps_.push_back(std::move(m));
            }
            log_line(format("[diag][host] native controller owns %zu maps; exe=%s",maps_.size(),narrow(exe_).c_str()));
            unsigned active=0;for(const auto& map:maps_) active+=map.process!=nullptr;active_=active;
            worker_=std::thread([this]{run();});
        } catch(...) {for(auto& m:maps_) if(m.process) CloseHandle(m.process);CloseHandle(mutex_);mutex_=nullptr;throw;}
    }
    ~HostController() {stopping_=true;if(worker_.joinable()) worker_.join();for(auto& m:maps_) if(m.process) CloseHandle(m.process);if(mutex_) CloseHandle(mutex_);}
    void enabled(bool value) {enabled_=value;}
    void epoch(uint64_t value) {master_epoch_=value;}
    unsigned active() const {return active_;}
    void shutdown_locations() {enabled_=false;stop_all_=true;}
    void resume() {stop_all_=false;}
};
} // namespace lzm
