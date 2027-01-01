#include "lzm_window.h"
#include "lzm_host.h"

#include <windows.h>
#include "../lz_registry.h"
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")
#include <commctrl.h>
#include <dwmapi.h>
#include <richedit.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <cctype>
#include <ctime>
#include <tuple>
#include <atomic>
#include <fstream>
#include <sstream>
#include <set>
#include <filesystem>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "shell32.lib")

namespace lzm
{
// -- calendar --------------------------------------------------------------------------------------------
std::string calendar_text(double world_ms)
{
    if (!(world_ms >= 0) || world_ms > 3e17) return "—";
    int64_t ms = int64_t(world_ms);
    int64_t days = ms / 86400000, rest = ms % 86400000;
    // days since 0001-01-01 -> civil date (H. Hinnant's days_from_civil inverse)
    int64_t z = days - 719162 + 719468;  // to 1970 epoch, then shifted to 0000-03-01
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t d = doy - (153 * mp + 2) / 5 + 1;
    int64_t m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) ++y;
    return format("%02lld.%02lld.%04lld  %02lld:%02lld", (long long)d, (long long)m, (long long)y, (long long)(rest / 3600000),
                  (long long)(rest / 60000 % 60));
}

namespace
{
COLORREF rgb(int r, int g, int b) { return RGB(r, g, b); }
const COLORREF C_BG = rgb(15,15,14), C_SURFACE = rgb(21,21,20), C_RAISED = rgb(36,35,32), C_HOVER = rgb(57,52,44),
               C_LINE = rgb(67,63,56), C_TEXT = rgb(234,230,218), C_MUTED = rgb(192,180,158), C_DIM = rgb(156,149,137),
               C_ACCENT = rgb(204,182,147), C_ACCENT_HOVER = rgb(236,210,165), C_GREEN = rgb(152,182,124), C_AMBER = rgb(220,169,88),
               C_RED = rgb(222,112,91);

const std::map<std::string, std::wstring> MAP_NAMES = {
    { "k00_marsh", L"Болота" }, { "l01_escape", L"Кордон" }, { "l02_garbage", L"Свалка" }, { "l03_agroprom", L"Агропром" },
    { "l03u_agr_underground", L"Подземелья Агропрома" }, { "l04_darkvalley", L"Тёмная долина" }, { "l04u_labx18", L"Лаборатория X-18" },
    { "l05_bar", L"Бар" }, { "l06_rostok", L"Дикая территория" }, { "l07_military", L"Армейские склады" }, { "l08_yantar", L"Янтарь" },
    { "l08u_brainlab", L"Лаборатория X-16" }, { "l09_deadcity", L"Мёртвый город" }, { "l10_limansk", L"Лиманск" }, { "l10_radar", L"Радар" },
    { "l10_red_forest", L"Рыжий лес" }, { "l10u_bunker", L"Лаборатория X-19" }, { "l11_hospital", L"Госпиталь" }, { "l11_pripyat", L"Припять" },
    { "l12_stancia", L"ЧАЭС" }, { "l12_stancia_2", L"ЧАЭС-2" }, { "l12u_control_monolith", L"Монолит" }, { "l12u_sarcofag", L"Саркофаг" },
    { "l13_generators", L"Генераторы" }, { "l13u_warlab", L"Варлаб" }, { "k01_darkscape", L"Тёмная лощина" },
    { "k02_trucks_cemetery", L"Кладбище техники" }, { "y04_pole", L"Поляна" }, { "zaton", L"Затон" }, { "jupiter", L"Юпитер" },
    { "jupiter_underground", L"Путепровод «Припять-1»" }, { "pripyat", L"Припять (ЗП)" }, { "labx8", L"Лаборатория X-8" },
    { "promzona", L"Промзона" }, { "grimwood", L"Мрачный лес" }, { "poselok_ug", L"Посёлок Южный" },
    { "bunker_a1", L"Бункер А-1" }, { "collaider", L"Коллайдер" } };
const std::vector<std::pair<std::string, std::wstring>> WEATHER = { { "clear", L"ясно" }, { "partly", L"переменная облачность" },
                                                                     { "cloudy", L"облачно" }, { "rain", L"дождь" }, { "storm", L"гроза" },
                                                                     { "foggy", L"туман" } };
const std::map<std::string, std::wstring> PHASES = { { "SCHEDULED", L"запланирован" }, { "WARNING", L"предупреждение" }, { "ACTIVE", L"идёт" },
                                                     { "PEAK", L"пик" }, { "ENDED", L"закончился" } };
// GAMMA's emission (2220 game s) and psi storm (1030 game s), the director's phase split.
const char* EMISSION_NOW = "emission 555 777 888 100";
const char* PSI_NOW = "psi 257.5 360.5 412 100";

// Legacy character names in the local roster can be Windows-1251.
static std::wstring roster_display(const std::string& value)
{
    if (value.empty()) return {};
    int size = int(value.size());
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), size, nullptr, 0))
        return widen(value);
    int count = MultiByteToWideChar(1251, 0, value.data(), size, nullptr, 0);
    std::wstring result(size_t(count), L'\0');
    if (count) MultiByteToWideChar(1251, 0, value.data(), size, result.data(), count);
    return result;
}

std::wstring map_name(const std::string& id)
{
    auto it = MAP_NAMES.find(id);
    return it == MAP_NAMES.end() ? widen(id) : it->second;
}

std::wstring weather_name(const std::string& id)
{
    for (auto& w : WEATHER)
        if (w.first == id) return w.second;
    return widen(id);
}

std::wstring span(double ms)
{
    int64_t minutes = ms > 0 ? int64_t(ms / 60000) : 0;
    if (minutes >= 60) return std::to_wstring(minutes / 60) + L"ч " + (minutes % 60 < 10 ? L"0" : L"") + std::to_wstring(minutes % 60) + L"м";
    return std::to_wstring(minutes) + L" мин";
}

struct LocationRow { std::string id; std::wstring name, state, address, detail; unsigned process=0; int players = 0; bool online = false, planned = false; std::wstring performance=L"—"; };
struct PlayerRow { std::string login, name, location, faction, role, ping, state; int slot = 0; std::wstring performance=L"—"; };

struct View
{
    bool ready = false;
    std::string world_id, worker_error;
    int64_t epoch = 0;
    double world_ms = 0, scale = 10;
    json weather, emission, psi;
    std::vector<LocationRow> locations;
    std::vector<PlayerRow> players;
};

struct Button { int id; std::wstring text; RECT rc{}; bool accent = false; COLORREF color = 0; };
enum { B_EMISSION = 1, B_PSI, B_WEATHER, B_SPEED, B_LOGS, B_TOGGLE, B_RUN, B_LOC_ON, B_LOC_OFF, B_NODE_LOG, B_DIAGNOSTICS, B_ROLE_ADMIN, B_ROLE_PLAYER, B_PLAYER_ACTIONS, T_LOCATIONS = 100, T_PLAYERS, T_JOURNAL, T_VISUAL };
enum class PlayerAction { ban = 1, unban, appoint_leader, revoke_leader, kick };

struct State
{
    WindowOptions options;
    std::unique_ptr<Service> service;
    std::unique_ptr<HostController> host;
    std::mutex service_lock;  // the poller reads the service, the UI thread replaces it
    std::string service_error;
    int64_t started_ns = 0;
    HWND hwnd = nullptr, locations = nullptr, players = nullptr, journal = nullptr, output = nullptr, input = nullptr;
    bool id_written=false;
    int tab = 2;
    std::vector<Button> buttons, tabs;
    std::string layout_status;
    int hover = -1;
    float dpi = 1;
    HFONT f_ui = nullptr, f_small = nullptr, f_bold = nullptr, f_title = nullptr, f_value = nullptr, f_mono = nullptr;
    std::mutex lines_lock;
    std::vector<std::pair<std::string, std::string>> lines;
    std::mutex view_lock;
    std::optional<View> view;
    std::atomic<bool> closing{ false }, stop_pending{false};
    bool close_after_stop=false;
    std::thread poller;
    std::wstring directoryHost=lzreg::host();
    std::future<int> publishJob;
    DWORD lastPublish=0;
    int lastReply=-1;
    std::wstring status_text;
    COLORREF status_color = C_MUTED;
    std::vector<LocationRow> shown_locations;
    std::vector<PlayerRow> shown_players;
    RECT content{};
    WNDPROC input_proc = nullptr, list_proc = nullptr;
    json selftest;
    int64_t watchdog_started_ns = 0;  // the hoster's watchdog was started from here
};

State* g_state = nullptr;
std::mutex g_state_lock;

int px(State& s, int v) { return int(v * s.dpi + 0.5f); }

HFONT make_font(State& s, const wchar_t* face, int points, int weight)
{
    return CreateFontW(-MulDiv(points, int(96 * s.dpi), 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

bool font_exists(const wchar_t* face)
{
    HDC dc = GetDC(nullptr);
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    wcsncpy_s(lf.lfFaceName, face, _TRUNCATE);
    bool found = false;
    EnumFontFamiliesExW(dc, &lf, [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM p) -> int { *(bool*)p = true; return 0; }, (LPARAM)&found, 0);
    ReleaseDC(nullptr, dc);
    return found;
}

// -- the view, read off the UI thread --------------------------------------------------------------------------
bool moderation_login(const std::string& login)
{
    return login.size() >= 3 && login.size() <= 20 &&
        std::all_of(login.begin(), login.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
        });
}

void add_banned_roster_rows(std::vector<PlayerRow>& players, const std::string& encoded)
{
    std::string image;
    if (encoded.size() > 90000 || !base64_decode(encoded, image) || image.size() > 65536) return;
    std::map<std::string, size_t> seen;
    for (size_t i = 0; i < players.size(); ++i) seen.emplace(lower(players[i].login), i);
    for (const auto& line : split(image, '\n'))
    {
        const auto end = line.find('|');
        if (end == std::string::npos) continue;
        const auto login = line.substr(0, end);
        if (!moderation_login(login)) continue;
        const auto [entry, inserted] = seen.emplace(lower(login), players.size());
        if (inserted) players.push_back({login, "", "", "", "", "", "BANNED"});
        else players[entry->second].state = "BANNED";
    }
}

std::vector<PlayerRow> read_rosters(const std::wstring& folder, const std::map<int, std::string>& ports)
{
    std::vector<PlayerRow> rows;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"\\players_*.txt").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return rows;
    FILETIME now_ft;
    GetSystemTimeAsFileTime(&now_ft);
    ULARGE_INTEGER now{ { now_ft.dwLowDateTime, now_ft.dwHighDateTime } };
    do
    {
        ULARGE_INTEGER written{ { data.ftLastWriteTime.dwLowDateTime, data.ftLastWriteTime.dwHighDateTime } };
        if (now.QuadPart > written.QuadPart && now.QuadPart - written.QuadPart > 15ULL * 10000000ULL) continue;  // that map stopped
        std::string name = narrow(data.cFileName);
        int port = 0;
        try { port = int(parse_int(name.substr(8, name.size() - 12))); }
        catch (...) { continue; }
        std::ifstream in(folder + L"\\" + data.cFileName, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        for (auto line : split(text.str(), '\n'))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            auto f = split(line, '|');
            if (f.size() < 6 || f[0].empty()) continue;
            auto it = ports.find(port);
            int slot = 0;
            try
            {
                const auto value = parse_int(f[2]);
                if (value >= 1 && value <= 10) slot = int(value);
            }
            catch (...) {}
            rows.push_back({ f[0], f[1], it == ports.end() ? "порт " + std::to_string(port) : it->second, f[3], f[4], f[5], "", slot });
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return rows;
}

// -- the hoster's location servers (owner 2026-10-24, spec 1.2) -----------------------------------------------
// The hoster's watchdog (hoster\netcoop_cluster_watchdog.ps1) starts and stops
// the location servers: it reads host_command_<map>.txt ("start", or "stop":
// save the world and quit) and publishes host_view_<pc>.json - each map's
// state - in the cluster folder, the mailbox the hoster's panel uses too. The
// master's Locations tab switches maps there without a restart; the state it
// shows comes back from the watchdog and from the maps' leases.
struct HostMap { std::string state, mode, detail; unsigned process=0; int progress = -1, retry_seconds = 0; int64_t exit_code = 0; bool has_exit_code = false; json performance; };
struct HostView { bool fresh = false; std::map<std::string, HostMap> maps; };

HostView read_host_view(const std::wstring& folder)
{
    HostView v;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"\\host_view_*.json").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return v;
    const int64_t now = int64_t(time(nullptr));
    do
    {
        std::ifstream in(folder + L"\\" + data.cFileName, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        std::string body = text.str();
        if (body.size() >= 3 && body.compare(0, 3, "\xEF\xBB\xBF") == 0) body.erase(0, 3);
        try
        {
            json view = loads(body);
            if (!view.contains("updated") || !view["updated"].is_number()) continue;
            const int64_t updated = view["updated"].get<int64_t>();
            if (updated < now - 30 || updated > now + 5) continue;
            v.fresh = true;
            if (!view.contains("maps") || !view["maps"].is_array()) continue;
            for (const json& m : view["maps"])
            {
                if (!m.is_object() || !m.contains("map") || !m["map"].is_string()) continue;
                HostMap row;
                if (m.contains("state") && m["state"].is_string()) row.state = m["state"].get<std::string>();
                if(m.contains("processId") && m["processId"].is_number_integer()) {
                    const auto pid=m["processId"].get<int64_t>();
                    if(pid>0 && pid<=0xffffffffLL) row.process=static_cast<unsigned>(pid);
                }
                if(m.contains("detail") && m["detail"].is_string()) row.detail=m["detail"].get<std::string>();
                if (m.contains("mode") && m["mode"].is_string()) row.mode = m["mode"].get<std::string>();
                if (m.contains("progress") && m["progress"].is_number()) row.progress = int(m["progress"].get<double>());
                if (m.contains("retry_seconds") && m["retry_seconds"].is_number()) row.retry_seconds = std::max(0, std::min(300, m["retry_seconds"].get<int>()));
                if (m.contains("exit_code") && m["exit_code"].is_number()) { row.exit_code = m["exit_code"].get<int64_t>(); row.has_exit_code = true; }
                if(m.contains("performance")) row.performance=performance_status(m["performance"].dump(),row.process,now);
                v.maps[m["map"].get<std::string>()] = row;
            }
        }
        catch (...) {}
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return v;
}

// <root>\Master\netcoop_cluster (or legacy <root>\appdata\server\netcoop_cluster) -> <root>
std::wstring runtime_root(const WindowOptions& options)
{
    if (!options.runtime_root.empty()) return options.runtime_root;
    std::filesystem::path p(options.roster_folder);
    auto parent1 = p.parent_path();
    if (_wcsicmp(parent1.filename().c_str(), L"Master") == 0)
        return parent1.parent_path().wstring();
    return parent1.parent_path().parent_path().wstring();
}

bool write_host_command(const std::wstring& folder, const std::string& map, const std::string& action)
{
    if (map.empty() || !std::all_of(map.begin(), map.end(), [](char c) { return std::isalnum((unsigned char)c) || c == '_'; })) return false;
    CreateDirectoryW(folder.c_str(), nullptr);
    std::wstring target = folder + L"\\host_command_" + widen(map) + L".txt";
    std::wstring temporary = target + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << action;
    }
    return MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

std::string moderation_command(PlayerAction action, const PlayerRow& target)
{
    if (!moderation_login(target.login)) return {};
    if (action == PlayerAction::kick) return "sv_kick " + target.login;
    if (action == PlayerAction::ban) return "sv_ban " + target.login;
    if (action == PlayerAction::unban) return "sv_unban " + target.login;
    if (target.slot < 1 || target.slot > 10) return {};
    const std::string base = "sv_leader " + target.login + " " + std::to_string(target.slot) + " ";
    if (action == PlayerAction::revoke_leader) return base + "off";
    if (action == PlayerAction::appoint_leader && !target.faction.empty() && target.faction.size() <= 32 &&
        target.faction != "off" && std::all_of(target.faction.begin(), target.faction.end(),
            [](char c) { return (c >= 'a' && c <= 'z') || c == '_'; }))
        return base + target.faction;
    return {};
}

bool queue_moderation(const std::wstring& folder, int port, PlayerAction action, const PlayerRow& target)
{
    const auto command = moderation_command(action, target);
    if (folder.empty() || port < 1 || port >= 65535 || command.empty()) return false;
    const auto path = folder + L"\\command_" + std::to_wstring(port) + L".txt";
    std::wstring temporary;
    try { temporary = path + L"." + widen(uuid4_hex()) + L".tmp"; }
    catch (...) { return false; }
    const auto file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const auto size = DWORD(command.size());
    DWORD written = 0;
    const bool flushed = WriteFile(file, command.data(), size, &written, nullptr) && written == size && FlushFileBuffers(file);
    const bool closed = CloseHandle(file) != FALSE;
    // Never replace an earlier operator request that the location has not taken.
    if (flushed && closed && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(temporary.c_str());
    return false;
}

bool moderation_selftest(const std::wstring& root)
{
    const PlayerRow target{"fixture", "", "k00_marsh", "dolg", "player", "", "", 2};
    if (moderation_command(PlayerAction::ban, target) != "sv_ban fixture" ||
        moderation_command(PlayerAction::kick, target) != "sv_kick fixture" ||
        moderation_command(PlayerAction::appoint_leader, target) != "sv_leader fixture 2 dolg" ||
        moderation_command(PlayerAction::revoke_leader, target) != "sv_leader fixture 2 off")
        return false;
    auto invalid = target;
    invalid.login = "fixture;quit";
    if (!moderation_command(PlayerAction::ban, invalid).empty()) return false;
    if (!moderation_command(PlayerAction::kick, invalid).empty()) return false;
    invalid = target;
    invalid.slot = 0;
    if (!moderation_command(PlayerAction::appoint_leader, invalid).empty()) return false;
    std::vector<PlayerRow> players{target};
    add_banned_roster_rows(players, base64("FIXTURE||1\nPlayer_offline||2\nbad user||3\nPLAYER_OFFLINE||2"));
    if (players.size() != 2 || players[0].state != "BANNED" || players[1].state != "BANNED" ||
        players[1].login != "Player_offline") return false;

    const std::wstring folder = root + L"\\moderation-test-" + widen(uuid4_hex());
    if (!CreateDirectoryW(folder.c_str(), nullptr)) return false;
    const std::wstring path = folder + L"\\command_1267.txt";
    const bool wrote = queue_moderation(folder, 1267, PlayerAction::unban, players[1]);
    const bool kept = !queue_moderation(folder, 1267, PlayerAction::ban, target);
    std::ifstream in(path, std::ios::binary);
    const std::string received((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    const bool removed = DeleteFileW(path.c_str()) && RemoveDirectoryW(folder.c_str());
    return wrote && kept && removed && received == "sv_unban Player_offline";
}

// The watchdog reads the commands; it is started from here when it is not
// running (its view is not fresh), at most once a minute.
bool ensure_watchdog(State& s, bool fresh)
{
    if(s.host) return true;
    if(!s.options.selftest.empty()) return fresh;
    try {
        s.host=std::make_unique<HostController>(runtime_root(s.options),s.options.service.cluster);
        s.host->enabled(s.service && s.service->ready());return true;
    } catch(const std::exception& error) {log_line("[diag][host] controller unavailable: "+std::string(error.what()));return false;}
}

View build_view(Service& service, const WindowOptions& options)
{
    View v;
    json status = service.recovery_status();
    v.ready = status["admission_ready"].get<bool>();
    v.world_id = status["world"]["world_id"].get<std::string>();
    v.epoch = status["world"]["epoch"].get<int64_t>();
    v.worker_error = status["worker_error_type"].is_null() ? "" : status["worker_error_type"].get<std::string>();
    Store& store = service.store();
    World& world = service.world();
    std::vector<json> leases, sessions;
    std::string bans;
    {
        std::lock_guard<std::recursive_mutex> guard(store.lock);
        store.require_epoch(store.db);
        v.world_ms = world.now();
        v.scale = store.db.scalar("SELECT scale FROM world WHERE singleton=1").get<double>();
        for (const char* name : { "weather", "emission", "psi_storm" })
        {
            json row = store.db.one("SELECT state FROM world_state WHERE name=?", { name });
            if (row.is_null() || row["state"].get<std::string>().size() > 65536) continue;
            json state = loads(row["state"].get<std::string>());
            json evaluated = Timelines::evaluate(name, state, v.world_ms);
            evaluated["times"] = state["times"];
            (std::string(name) == "weather" ? v.weather : std::string(name) == "emission" ? v.emission : v.psi) = evaluated;
        }
        leases = store.db.all("SELECT location, expires_ms FROM location_lease ORDER BY location LIMIT 256");
        sessions = store.db.all("SELECT s.account AS account, s.state AS state, e.location AS location FROM player_session s "
                                "JOIN entity e ON e.id=s.character_id WHERE s.state IN ('ACTIVE','FROZEN') ORDER BY e.location, s.account LIMIT 512");
        const auto ban_record = store.db.one("SELECT data FROM master_record WHERE bucket='_system' AND key='bans'");
        if (!ban_record.is_null()) bans = ban_record["data"].get<std::string>();
    }
    int64_t real = world.real_ms();
    auto plan = read_cluster(options.service.cluster);
    std::map<int, std::string> ports;
    for (auto& p : plan) ports[p.port] = p.name;
    std::vector<PlayerRow> players = read_rosters(options.roster_folder, ports);
    for (auto& s : sessions)
    {
        std::string account = s["account"].get<std::string>();
        auto it = std::find_if(players.begin(), players.end(), [&](const PlayerRow& r) { return lower(r.login) == lower(account); });
        if (it == players.end()) players.push_back({ account, "", s["location"].get<std::string>(), "", "", "", s["state"].get<std::string>() });
        else it->state = s["state"].get<std::string>();
    }
    if (!bans.empty()) add_banned_roster_rows(players, bans);
    std::sort(players.begin(), players.end(), [](const PlayerRow& a, const PlayerRow& b) {
        return a.location != b.location ? a.location < b.location : lower(a.login) < lower(b.login);
    });
    v.players = players;
    std::map<std::string, int64_t> expiry;
    for (auto& l : leases) expiry[l["location"].get<std::string>()] = l["expires_ms"].get<int64_t>();
    std::vector<std::pair<std::string, std::string>> names;  // id, address
    for (auto& p : plan) names.push_back({ p.name, (p.host.empty() ? "этот ПК" : p.host) + ":" + std::to_string(p.port) });
    const size_t planned = names.size();
    for (auto& e : expiry)
        if (std::none_of(names.begin(), names.end(), [&](auto& n) { return n.first == e.first; })) names.push_back({ e.first, "" });
    // All 33 maps from the start (owner 2026-10-24), the plan's first.
    for (auto& m : MAP_NAMES)
        if (std::none_of(names.begin(), names.end(), [&](auto& n) { return n.first == m.first; })) names.push_back({ m.first, "" });
    HostView host = read_host_view(options.roster_folder);
    for (size_t i = 0; i < names.size(); ++i)
    {
        auto& n = names[i];
        LocationRow row;
        row.id = n.first;
        row.name = map_name(n.first);
        row.planned = i < planned;
        row.address = n.second.empty() ? L"—" : widen(n.second);
        auto it = expiry.find(n.first);
        row.online = it != expiry.end() && it->second > real;
        auto h = host.maps.find(n.first);
        const std::string state = h != host.maps.end() ? h->second.state : "";
        if (h != host.maps.end() && state != "running" && state != "saving") row.online = false;
        if (row.online) row.state = state == "saving" ? L"сохраняет мир…" : L"в сети";
        else if (state == "loading")
            row.state = L"загружается" + (h->second.progress > 0 ? L" · " + std::to_wstring(h->second.progress) + L"%" : L"");
        else if (state == "running") row.state = L"мир готов · мастер не подтвердил";
        else if (state == "queued") row.state = L"в очереди на запуск";
        else if (state == "memory") row.state = L"ждёт память";
        else if (state == "dormant") row.state = L"спит · память освобождена";
        else if (state == "master_stopped") row.state = L"мастер остановлен";
        else if(state=="master_wait") row.state=L"мастер восстанавливает данные";
        else if (state == "loading_timeout") row.state = L"загрузка затянулась";
        else if (state == "retry") row.state = L"сбой · повтор через " + std::to_wstring(h->second.retry_seconds) + L" с";
        else if (state == "failed") row.state = L"остановлена после сбоев" + (h->second.has_exit_code ? L" · код " + std::to_wstring(h->second.exit_code) : L"");
        else if (state == "saving") row.state = L"сохраняет мир…";
        else if (state == "stopped") row.state = L"выключена";
        else if (it != expiry.end()) row.state = L"не отвечает";
        else row.state = row.planned ? L"выключена" : L"нет в плане хостера";
        if(h!=host.maps.end()) {
            row.process=h->second.process;row.detail=widen(h->second.detail);
            const auto& p=h->second.performance;
            if(!p.is_null()) {
                row.performance=performance_number(p,"fps")+L" / "+performance_number(p,"frame_ms");
                row.detail+=L" · p95 "+performance_number(p,"p95_ms")+L" ms · active "+performance_number(p,"active_ms")+L" ms · idle "+performance_number(p,"idle_ms")+L" ms";
                if(p.contains("max_ms") && p["max_ms"].is_number())
                    row.detail+=L" · max "+performance_number(p,"max_ms")+L" · >33ms "+std::to_wstring(p.value("over33",0u))+
                        L" · AI "+performance_number(p,"ai_ms")+L" · phys "+performance_number(p,"phys_ms")+
                        L" · repl "+performance_number(p,"repl_ms")+L" · net "+performance_number(p,"sent_kbps")+L" KB/s";
                if(p.contains("objects") && p["objects"].is_number())
                    row.detail+=L" · obj "+std::to_wstring(p.value("objects",0u));
                if(p.contains("clients") && p["clients"].is_array()) for(const auto& c:p["clients"]) {
                    if(!c.is_object() || !c.contains("login") || !c["login"].is_string())continue;
                    for(auto& player:v.players) if(player.location==n.first && lower(player.login)==lower(c["login"].get<std::string>())) {
                        player.performance=performance_number(c,"fps")+L" / "+performance_number(c,"frame_ms");
                        if(c.contains("p95_ms") && c["p95_ms"].is_number())
                            player.performance+=L" (p95 "+performance_number(c,"p95_ms")+L")";
                    }
                }
            }
        }
        if(row.process)
        {
            std::ifstream in(options.roster_folder+L"\\admission_"+std::to_wstring(ports.empty() ? 0:([&] {for(const auto& p:plan) if(p.name==n.first) return p.port;return 0;}()))+L".json");
            std::ostringstream text;text<<in.rdbuf();
            try {
                const auto diagnostic=loads(text.str());
                if(diagnostic.value("pid",0u)==row.process && diagnostic.value("updated",int64_t(0))>=int64_t(time(nullptr))-30) {
                    if(!row.detail.empty())row.detail+=L" · ";
                    row.detail+=L"master: "+widen(diagnostic.value("phase",std::string()))+L" · HTTP "+std::to_wstring(diagnostic.value("http",0));
                    if(!diagnostic.value("ready",false) || diagnostic.value("epoch",int64_t(0))!=v.epoch) {
                        row.online=false;
                        if(state=="running") row.state=L"синхронизация с мастером";
                    }
                } else if(!options.service.runtime_root.empty()) row.online=false;
            } catch(...) {}
        }
        for (auto& p : players) row.players += p.location == n.first;
        v.locations.push_back(row);
    }
    return v;
}

void poll(State* s)
{
    while (!s->closing)
    {
        std::optional<View> view;
        try
        {
            std::lock_guard<std::mutex> guard(s->service_lock);
            if (s->service && s->service->running()) {
                if(s->host) s->host->enabled(s->service->ready() && !s->stop_pending);
                view = build_view(*s->service, s->options);
            }
        }
        catch (const std::exception& error) {
            static int64_t logged=0;if(monotonic_ns()-logged>15000000000LL) {
                logged=monotonic_ns();log_line("[diag][panel] refresh failed type="+exception_type(error)+" reason="+error.what());
            }
        }
        {
            std::lock_guard<std::mutex> guard(s->view_lock);
            s->view = view;
        }
        for (int i = 0; i < 10 && !s->closing; ++i) Sleep(100);
    }
}

// -- drawing ----------------------------------------------------------------------------------------------------------
void fill(HDC dc, const RECT& rc, COLORREF color)
{
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rc, brush);
    DeleteObject(brush);
}

void text(HDC dc, const std::wstring& t, RECT rc, HFONT font, COLORREF color, UINT flags = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS)
{
    SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, t.c_str(), int(t.size()), &rc, flags | DT_NOPREFIX);
}

void card(State& s, HDC dc, RECT rc, const wchar_t* title, const std::wstring& value, const std::wstring& detail, COLORREF value_color = C_TEXT)
{
    fill(dc,rc,C_SURFACE);
    fill(dc,{rc.left,rc.top+px(s,12),rc.left+1,rc.bottom-px(s,12)},C_LINE);
    int pad=px(s,15);
    auto line=[&](int a,int b){return RECT{rc.left+pad,rc.top+px(s,a),rc.right-pad,rc.top+px(s,b)};};
    text(dc,title,line(5,24),s.f_small,C_ACCENT);
    text(dc,value,line(23,49),s.f_value,value_color);
    text(dc,detail,line(48,68),s.f_small,C_DIM);
}

std::pair<std::wstring, std::wstring> weather_text(const json& state)
{
    if (state.is_null()) return { L"ещё не задана", L"" };
    const json& p = state["parameters"];
    std::wstring target = weather_name(p["target"].get<std::string>());
    std::string phase = state["phase"].get<std::string>();
    double blend = state.contains("blend") ? state["blend"].get<double>() : 1;
    if (phase == "TRANSITION" && blend < 1)
        return { target, L"смена: " + weather_name(p["source"].get<std::string>()) + L" → " + target + L" · " + std::to_wstring(int(blend * 100)) + L"%" };
    if (phase == "SCHEDULED") return { weather_name(p["source"].get<std::string>()), L"дальше: " + target };
    return { target, L"установилась" };
}

std::pair<std::wstring, std::wstring> event_text(const json& state, double now)
{
    if (state.is_null()) return { L"не запланирован", L"" };
    std::string phase = state["phase"].get<std::string>();
    const json& times = state["times"];
    if (phase == "SCHEDULED") return { L"через " + span(times["WARNING"].get<double>() - now), L"игрового времени" };
    if (phase == "ENDED") return { L"нет", L"следующий назначит мастер" };
    return { PHASES.at(phase), L"до конца " + span(times["ENDED"].get<double>() - now) };
}

void layout(State& s)
{
    RECT rc;
    GetClientRect(s.hwnd, &rc);
    int m = px(s, 24);
    int y = px(s, 135);
    s.buttons.clear();
    auto add = [&](int id, const std::wstring& t, int& x, bool right = false, bool accent = false, COLORREF color = C_TEXT) {
        HDC dc = GetDC(s.hwnd);
        SelectObject(dc, s.f_bold);
        SIZE size;
        GetTextExtentPoint32W(dc, t.c_str(), int(t.size()), &size);
        ReleaseDC(s.hwnd, dc);
        int w = size.cx + px(s, 24), h = px(s, 34);
        Button b{ id, t };
        if (right) { b.rc = { x - w, y, x, y + h }; x -= w + px(s, 8); }
        else { b.rc = { x, y, x + w, y + h }; x += w + px(s, 8); }
        b.accent = accent;
        b.color = color;
        s.buttons.push_back(b);
    };
    int x = m;
    add(B_EMISSION, L"Выброс сейчас", x);
    add(B_PSI, L"Пси-шторм сейчас", x);
    add(B_WEATHER, L"Погода  ▾", x);
    add(B_SPEED, L"Время  ▾", x);
    
    int r = rc.right - m;
    bool running = s.service && s.service->running();
    add(B_TOGGLE, running ? L"Остановить мастер" : L"Запустить мастер", r, true, false, running ? C_RED : C_GREEN);
    add(B_LOGS, L"Журналы", r, true);
    if (r < x) {
        for(auto& b:s.buttons)if(b.id==B_LOGS||b.id==B_TOGGLE) OffsetRect(&b.rc,0,px(s,40));
        y+=px(s,40);
    }
    y += px(s, 48);
    s.tabs.clear();
    x = m;
    View view;
    {
        std::lock_guard<std::mutex> guard(s.view_lock);
        if (s.view) view = *s.view;
    }
    int online = 0;
    for (auto& l : view.locations) online += l.online;
    s.layout_status=std::to_string(running)+"|"+std::to_string(online)+"|"+std::to_string(view.locations.size())+"|"+std::to_string(view.players.size());
    std::vector<std::wstring> names = { L"Локации · " + std::to_wstring(online) + L"/" + std::to_wstring(view.locations.size()),
                                        L"Игроки · " + std::to_wstring(view.players.size()), L"Общая консоль", L"Визуал" };
    for (int i = 0; i < int(names.size()); ++i)
    {
        Button t{ T_LOCATIONS + i, names[size_t(i)] };
        int span=rc.right-2*m;
        t.rc={m+span*i/4,y,m+span*(i+1)/4,y+px(s,36)};
        s.tabs.push_back(t);
    }
    y += px(s, 36);
    s.content = { m, y, rc.right - m, rc.bottom - px(s, 34) };
    int w = s.content.right - s.content.left, h = s.content.bottom - s.content.top;
    MoveWindow(s.locations, s.content.left, s.content.top, w, h, TRUE);
    MoveWindow(s.players, s.content.left, s.content.top, w, h, TRUE);
    int line = px(s, 40);
    MoveWindow(s.output, s.content.left, s.content.top, w, h - line - px(s, 8), TRUE);
    MoveWindow(s.input, s.content.left + px(s, 86), s.content.bottom - line + px(s, 10), w - px(s, 86) - px(s, 140), line - px(s, 18), TRUE);
    ShowWindow(s.locations, s.tab == 0 ? SW_SHOW : SW_HIDE);
    ShowWindow(s.players, s.tab == 1 ? SW_SHOW : SW_HIDE);
    ShowWindow(s.output, s.tab == 2 ? SW_SHOW : SW_HIDE);
    ShowWindow(s.input, s.tab == 2 ? SW_SHOW : SW_HIDE);
    if (s.tab == 0)
    {
        // Switch the selected maps (several with Ctrl / Shift) without restarting anything.
        MoveWindow(s.locations, s.content.left, s.content.top, w, h - line - px(s, 8), TRUE);
        int bx = s.content.left;
        for (auto [bid, label, color] : { std::make_tuple(int(B_LOC_ON), std::wstring(L"Включить выбранные"), C_GREEN),
                                          std::make_tuple(int(B_LOC_OFF), std::wstring(L"Выключить выбранные"), C_RED),
                                          std::make_tuple(int(B_NODE_LOG), std::wstring(L"Лог локации"), C_ACCENT),
                                          std::make_tuple(int(B_DIAGNOSTICS), std::wstring(L"Собрать диагностику"), C_MUTED) })
        {
            HDC dc = GetDC(s.hwnd);
            SelectObject(dc, s.f_bold);
            SIZE size;
            GetTextExtentPoint32W(dc, label.c_str(), int(label.size()), &size);
            ReleaseDC(s.hwnd, dc);
            Button b{ bid, label };
            b.rc = { bx, s.content.bottom - line, bx + size.cx + px(s, 32), s.content.bottom };
            b.color = color;
            bx = b.rc.right + px(s, 8);
            s.buttons.push_back(b);
        }
    }
    if (s.tab == 2)
    {
        Button run{ B_RUN, L"Выполнить" };
        run.rc = { s.content.right - px(s, 132), s.content.bottom - line, s.content.right, s.content.bottom };
        run.accent = true;
        s.buttons.push_back(run);
    }
    if(s.tab==1) {
        MoveWindow(s.players,s.content.left,s.content.top,w,h-line-px(s,8),TRUE);
        int x=s.content.left;
        for(auto id:{B_ROLE_ADMIN,B_ROLE_PLAYER}) {
            Button b{id,id==B_ROLE_ADMIN ? L"Выдать администратора":L"Снять администратора"};
            b.rc={x,s.content.bottom-line,x+px(s,244),s.content.bottom};b.color=C_ACCENT;
            s.buttons.push_back(b);x=b.rc.right+px(s,8);
        }
        Button actions{B_PLAYER_ACTIONS,L"Действия с игроком"};
        actions.rc={x,s.content.bottom-line,x+px(s,188),s.content.bottom};
        actions.color=C_ACCENT;
        s.buttons.push_back(actions);
    }
    for (HWND list : { s.locations, s.players })
    {
        int columns = Header_GetItemCount(ListView_GetHeader(list));
        if (columns) ListView_SetColumnWidth(list, columns - 1, LVSCW_AUTOSIZE_USEHEADER);
    }
}

static std::wstring team_title(const std::string& id){
    static const std::pair<const char*,const wchar_t*> names[]={
        {"stalker",L"Одиночки"},{"army",L"Военные"},{"military",L"Военные"},{"ecolog",L"Учёные"},
        {"killer",L"Наёмники"},{"monolith",L"Монолит"},{"zombied",L"Зомбированные"},{"bandit",L"Бандиты"},
        {"dolg",L"Долг"},{"freedom",L"Свобода"},{"csky",L"Чистое небо"},{"renegade",L"Ренегаты"}};
    for(auto& n:names)if(id==n.first)return n.second;
    return widen(id);
}
#include "lzm_visual.inc"
void paint(State& s, HDC target)
{
    RECT rc;
    GetClientRect(s.hwnd, &rc);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, rc.right, rc.bottom);
    HGDIOBJ old = SelectObject(dc, bitmap);
    fill(dc, rc, C_BG);
    int m = px(s, 24);
    text(dc,L"LOST ZONE", {m,0,m+px(s,142),px(s,52)},s.f_title,C_TEXT);
    text(dc,L"/   МАСТЕР МИРА",{m+px(s,146),0,m+px(s,292),px(s,52)},s.f_bold,C_ACCENT);
    View view;
    bool have = false;
    {
        std::lock_guard<std::mutex> guard(s.view_lock);
        if (s.view) { view = *s.view; have = true; }
    }
    bool running = s.service && s.service->running();
    std::wstring state = L"● остановлен", detail = L"карты не пускают игроков без мастера";
    COLORREF color = C_RED;
    if (running && !have) { state = L"● запуск"; detail = L"мастер открывает мир…"; color = C_AMBER; }
    else if (running)
    {
        state = view.ready ? L"● работает" : L"● восстанавливает мир";
        color = view.ready ? C_GREEN : C_AMBER;
        int64_t up = (monotonic_ns() - s.started_ns) / 1000000000LL;
        detail = L"WorldID " + widen(view.world_id) + L" · эпоха " + std::to_wstring(view.epoch) + L" · работает " + std::to_wstring(up / 3600) +
                 L" ч " + (up / 60 % 60 < 10 ? L"0" : L"") + std::to_wstring(up / 60 % 60) + L" мин" +
                 (view.worker_error.empty() ? L"" : L" · ошибка обработчика: " + widen(view.worker_error));
    }
    else if (!s.service_error.empty())
        detail = widen(s.service_error);
    text(dc,state,{m+px(s,290),0,m+px(s,435),px(s,52)},s.f_ui,color);
    text(dc,detail,{m+px(s,435),0,rc.right-m,px(s,52)},s.f_small,C_MUTED,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    int top=px(s,52),height=px(s,74),span=rc.right-2*m;
    auto at=[&](int i){return RECT{m+i*span/5,top,m+(i+1)*span/5,top+height};};
    if (have)
    {
        card(s, dc, at(0), L"КАЛЕНДАРЬ ЗОНЫ", widen(calendar_text(view.world_ms)), L"скорость времени ×" + widen(python_float(view.scale)));
        auto w = weather_text(view.weather);
        card(s, dc, at(1), L"ПОГОДА", w.first, w.second);
        auto e = event_text(view.emission, view.world_ms);
        card(s, dc, at(2), L"ВЫБРОС", e.first, e.second, view.emission.is_object() && view.emission["phase"] != "ENDED" && view.emission["phase"] != "SCHEDULED" ? C_AMBER : C_TEXT);
        auto p = event_text(view.psi, view.world_ms);
        card(s, dc, at(3), L"ПСИ-ШТОРМ", p.first, p.second, view.psi.is_object() && view.psi["phase"] != "ENDED" && view.psi["phase"] != "SCHEDULED" ? C_AMBER : C_TEXT);
        int online = 0;
        for (auto& l : view.locations) online += l.online;
        card(s, dc, at(4), L"МИР", std::to_wstring(online) + L" из " + std::to_wstring(view.locations.size()) + L" локаций",
             L"игроков в мире: " + std::to_wstring(std::count_if(view.players.begin(), view.players.end(),
                 [](const PlayerRow& player) { return !player.location.empty(); })));
    }
    else
        for (int i = 0; i < 5; ++i) card(s, dc, at(i), i == 0 ? L"КАЛЕНДАРЬ ЗОНЫ" : i == 1 ? L"ПОГОДА" : i == 2 ? L"ВЫБРОС" : i == 3 ? L"ПСИ-ШТОРМ" : L"МИР", L"—", L"");
    // buttons and tabs
    for (size_t i = 0; i < s.buttons.size(); ++i)
    {
        const Button& b = s.buttons[i];
        bool hot = s.hover == b.id;
        fill(dc, b.rc, b.accent ? (hot ? C_ACCENT_HOVER : C_ACCENT) : (hot ? C_HOVER : C_RAISED));
        text(dc, b.text, b.rc, s.f_bold, b.accent ? C_BG : b.color ? b.color : C_TEXT, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    for (size_t i = 0; i < s.tabs.size(); ++i)
    {
        const Button& t = s.tabs[i];
        bool selected = int(i) == s.tab, hot = s.hover == t.id;
        RECT box=t.rc;box.right-=px(s,2);
        int k=px(s,6);
        POINT corners[]={{box.left,box.top},{box.right-k,box.top},{box.right,box.top+k},{box.right,box.bottom},{box.left+k,box.bottom},{box.left,box.bottom-k}};
        auto saved=SaveDC(dc);
        SelectObject(dc,GetStockObject(NULL_PEN));SelectObject(dc,GetStockObject(DC_BRUSH));
        SetDCBrushColor(dc,selected?C_ACCENT:hot?C_HOVER:C_SURFACE);
        Polygon(dc,corners,6);RestoreDC(dc,saved);
        text(dc, t.text, t.rc, s.f_bold, selected ? C_BG : hot ? C_TEXT : C_MUTED, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    }
    fill(dc, { s.content.left, s.content.top - 1, s.content.right, s.content.top }, C_LINE);
    if (s.tab == 2)
    {
        int line = px(s, 40);
        RECT bar{ s.content.left, s.content.bottom - line, s.content.right - px(s, 140), s.content.bottom };
        fill(dc, bar, C_RAISED);
        text(dc, L"master ›", { bar.left + px(s, 12), bar.top, bar.left + px(s, 86), bar.bottom }, s.f_mono, C_ACCENT);
    }
    if(s.tab==3)visual().draw(s,dc);
    text(dc, s.status_text, { m, rc.bottom - px(s, 30), rc.right - m, rc.bottom - px(s, 6) }, s.f_small, s.status_color);
    BitBlt(target, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

// -- rich text journal ---------------------------------------------------------------------------------------------
void append(HWND edit, const std::wstring& t, COLORREF color)
{
    // WM_SETREDRAW(TRUE) adds WS_VISIBLE even to a hidden control. Incoming
    // logs must never reveal the console over the locations/players tab.
    const bool visible=(GetWindowLongPtrW(edit,GWL_STYLE)&WS_VISIBLE)!=0;
    SCROLLINFO scroll{sizeof(scroll),SIF_ALL};GetScrollInfo(edit,SB_VERT,&scroll);
    const bool follow=scroll.nPos+int(scroll.nPage)>=scroll.nMax-2;
    CHARRANGE selection{};SendMessageW(edit,EM_EXGETSEL,0,(LPARAM)&selection);
    const int first=int(SendMessageW(edit,EM_GETFIRSTVISIBLELINE,0,0));
    if(visible) SendMessageW(edit,WM_SETREDRAW,FALSE,0);
    int length = GetWindowTextLengthW(edit);
    SendMessageW(edit, EM_SETSEL, length, length);
    CHARFORMAT2W format{};
    format.cbSize = sizeof(format);
    format.dwMask = CFM_COLOR;
    format.crTextColor = color;
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&format);
    SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)t.c_str());
    int lines = int(SendMessageW(edit, EM_GETLINECOUNT, 0, 0));
    int removed=0,cut=0;
    if (lines > 4000)
    {
        removed=lines-3000;cut = int(SendMessageW(edit, EM_LINEINDEX, removed, 0));
        SendMessageW(edit, EM_SETSEL, 0, cut);
        SendMessageW(edit, EM_REPLACESEL, FALSE, (LPARAM)L"");
    }
    if(follow) SendMessageW(edit,WM_VSCROLL,SB_BOTTOM,0);
    else {
        selection.cpMin=(std::max)(0L,selection.cpMin-cut);selection.cpMax=(std::max)(0L,selection.cpMax-cut);
        SendMessageW(edit,EM_EXSETSEL,0,(LPARAM)&selection);
        const int now=int(SendMessageW(edit,EM_GETFIRSTVISIBLELINE,0,0));
        SendMessageW(edit,EM_LINESCROLL,0,(std::max)(0,first-removed)-now);
    }
    if(visible) {SendMessageW(edit,WM_SETREDRAW,TRUE,0);InvalidateRect(edit,nullptr,FALSE);}
}

HWND make_rich(State& s, HWND parent)
{
    HWND edit = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, 0, 0, 10, 10,
                                parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, C_SURFACE);
    CHARFORMAT2W format{};
    format.cbSize = sizeof(format);
    format.dwMask = CFM_COLOR | CFM_FACE | CFM_SIZE;
    format.crTextColor = C_TEXT;
    format.yHeight = 10 * 20;
    wcscpy_s(format.szFaceName, font_exists(L"Cascadia Mono") ? L"Cascadia Mono" : L"Consolas");
    SendMessageW(edit, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&format);
    RECT margins{ px(s, 12), px(s, 8), px(s, 12), px(s, 8) };
    (void)margins;
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(s, 12), px(s, 12)));
    SetWindowTheme(edit, L"DarkMode_Explorer", nullptr);
    return edit;
}

LRESULT CALLBACK list_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    State* s = g_state;
    if (message == WM_NOTIFY && s)
    {
        auto header = (LPNMHDR)lparam;
        if (header->code == NM_CUSTOMDRAW && header->hwndFrom == ListView_GetHeader(hwnd))
        {
            auto draw = (LPNMCUSTOMDRAW)lparam;
            if (draw->dwDrawStage == CDDS_PREPAINT)
            {
                RECT all;
                GetClientRect(header->hwndFrom, &all);
                fill(draw->hdc, all, C_RAISED);
                return CDRF_NOTIFYITEMDRAW;
            }
            if (draw->dwDrawStage == CDDS_ITEMPREPAINT)
            {
                fill(draw->hdc, draw->rc, C_RAISED);
                wchar_t title[64] = {};
                HDITEMW item{};
                item.mask = HDI_TEXT;
                item.pszText = title;
                item.cchTextMax = 63;
                SendMessageW(header->hwndFrom, HDM_GETITEMW, WPARAM(draw->dwItemSpec), (LPARAM)&item);
                RECT rc = draw->rc;
                rc.left += px(*s, 10);
                text(draw->hdc, title, rc, s->f_small, C_MUTED);
                fill(draw->hdc, { draw->rc.right - 1, draw->rc.top + px(*s, 6), draw->rc.right, draw->rc.bottom - px(*s, 6) }, C_LINE);
                return CDRF_SKIPDEFAULT;
            }
        }
    }
    return CallWindowProcW(s ? s->list_proc : DefWindowProcW, hwnd, message, wparam, lparam);
}

HWND make_list(State& s, HWND parent, const std::vector<std::pair<std::wstring, int>>& columns, bool many = false)
{
    HWND list = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | LVS_REPORT | (many ? 0 : LVS_SINGLESEL) | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER, 0, 0, 10, 10,
                                parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(list, C_SURFACE);
    ListView_SetTextBkColor(list, C_SURFACE);
    ListView_SetTextColor(list, C_TEXT);
    SetWindowTheme(list, L"DarkMode_Explorer", nullptr);
    SendMessageW(list, WM_SETFONT, (WPARAM)s.f_ui, TRUE);
    // Row height from a small image list.
    HIMAGELIST spacer = ImageList_Create(1, px(s, 30), ILC_COLOR32, 1, 0);
    ListView_SetImageList(list, spacer, LVSIL_SMALL);
    for (size_t i = 0; i < columns.size(); ++i)
    {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH;
        column.pszText = (LPWSTR)columns[i].first.c_str();
        column.cx = px(s, columns[i].second);
        SendMessageW(list, LVM_INSERTCOLUMNW, WPARAM(i), (LPARAM)&column);
    }
    s.list_proc = (WNDPROC)SetWindowLongPtrW(list, GWLP_WNDPROC, (LONG_PTR)list_proc);
    return list;
}

void set_rows(HWND list, const std::vector<std::vector<std::wstring>>& rows, const std::vector<int>& tags)
{
    const bool visible=(GetWindowLongPtrW(list,GWL_STYLE)&WS_VISIBLE)!=0;
    bool stable=ListView_GetItemCount(list)==int(rows.size());
    for(size_t r=0;stable && r<rows.size();++r) {
        wchar_t key[256]{};LVITEMW item{};item.pszText=key;item.cchTextMax=256;
        SendMessageW(list,LVM_GETITEMTEXTW,WPARAM(r),(LPARAM)&item);stable=rows[r][0]==key;
    }
    if(stable) {
        // Heartbeats change cells, not row identity. Keep scroll, focus and selection.
        for(size_t r=0;r<rows.size();++r) {
            LVITEMW tag{};tag.mask=LVIF_PARAM;tag.iItem=int(r);tag.lParam=tags[r];
            SendMessageW(list,LVM_SETITEMW,0,(LPARAM)&tag);
            for(size_t c=0;c<rows[r].size();++c) {
                wchar_t value[4096]{};LVITEMW cell{};cell.iSubItem=int(c);cell.pszText=value;cell.cchTextMax=4096;
                SendMessageW(list,LVM_GETITEMTEXTW,WPARAM(r),(LPARAM)&cell);
                if(rows[r][c]==value) continue;
                cell.pszText=(LPWSTR)rows[r][c].c_str();SendMessageW(list,LVM_SETITEMTEXTW,WPARAM(r),(LPARAM)&cell);
            }
        }
        return;
    }
    const int previous_top=ListView_GetTopIndex(list);
    std::set<std::wstring> selected_keys;
    for(int selected=ListView_GetNextItem(list,-1,LVNI_SELECTED);selected>=0;selected=ListView_GetNextItem(list,selected,LVNI_SELECTED))
    {
        wchar_t buffer[256] = {};
        LVITEMW get{};
        get.iSubItem = 0;
        get.pszText = buffer;
        get.cchTextMax = 255;
        SendMessageW(list, LVM_GETITEMTEXTW, WPARAM(selected), (LPARAM)&get);
        selected_keys.insert(buffer);
    }
    if(visible) SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (size_t r = 0; r < rows.size(); ++r)
    {
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = int(r);
        item.pszText = (LPWSTR)rows[r][0].c_str();
        item.lParam = tags[r];
        int index = int(SendMessageW(list, LVM_INSERTITEMW, 0, (LPARAM)&item));
        for (size_t c = 1; c < rows[r].size(); ++c)
        {
            LVITEMW cell{};
            cell.iSubItem = int(c);
            cell.pszText = (LPWSTR)rows[r][c].c_str();
            SendMessageW(list, LVM_SETITEMTEXTW, WPARAM(index), (LPARAM)&cell);
        }
        if (selected_keys.count(rows[r][0])) ListView_SetItemState(list, index, LVIS_SELECTED, LVIS_SELECTED);
    }
    if(visible) SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    if(!rows.empty()) ListView_EnsureVisible(list,(std::min)(previous_top,int(rows.size())-1),FALSE);
    InvalidateRect(list, nullptr, FALSE);
}

// Runs only in the isolated CI window, never against the hoster's controls.
bool preservation_selftest(State& s)
{
    const int original_tab=s.tab;
    bool tabs_ok=(GetWindowLongPtrW(s.hwnd,GWL_STYLE)&WS_CLIPCHILDREN)!=0;
    for(int round=0;round<3;++round) for(int tab=0;tab<3;++tab) {
        s.tab=tab;layout(s);UpdateWindow(s.hwnd);
        // Exercise asynchronous activity between layouts. Visibility-only
        // tests missed the heartbeat/log WM_SETREDRAW path on hidden tabs.
        append(s.output,L"background location heartbeat\r\n",C_TEXT);
        set_rows(s.locations,{{L"fixture",L"ready"}},{0});
        set_rows(s.players,{{L"account",L"fixture"}},{0});
        const auto visible=[](HWND w){return (GetWindowLongPtrW(w,GWL_STYLE)&WS_VISIBLE)!=0;};
        tabs_ok=tabs_ok && visible(s.locations)==(tab==0) && visible(s.players)==(tab==1) &&
            visible(s.output)==(tab==2) && visible(s.input)==(tab==2);
    }
    s.tab=original_tab;layout(s);
    HWND list=make_list(s,s.hwnd,{{L"id",180},{L"state",180}});
    MoveWindow(list,3000,0,400,200,FALSE);
    std::vector<std::vector<std::wstring>> rows;std::vector<int> tags;
    for(int i=0;i<80;++i) {rows.push_back({std::to_wstring(i),L"before"});tags.push_back(i);}
    set_rows(list,rows,tags);ListView_EnsureVisible(list,60,FALSE);
    ListView_SetItemState(list,60,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    const int top=ListView_GetTopIndex(list);
    rows[60][1]=L"after";set_rows(list,rows,tags);
    const bool table_ok=ListView_GetTopIndex(list)==top &&
        ListView_GetNextItem(list,-1,LVNI_SELECTED)==60 && ListView_GetNextItem(list,-1,LVNI_FOCUSED)==60;
    HIMAGELIST image=ListView_GetImageList(list,LVSIL_SMALL);DestroyWindow(list);if(image)ImageList_Destroy(image);
    HWND edit=make_rich(s,s.hwnd);MoveWindow(edit,3000,0,400,160,FALSE);
    std::wstring lines;for(int i=0;i<300;++i)lines+=L"scroll fixture "+std::to_wstring(i)+L"\r\n";
    append(edit,lines,C_TEXT);
    CHARRANGE selection{10,15};SendMessageW(edit,EM_EXSETSEL,0,(LPARAM)&selection);
    SendMessageW(edit,WM_VSCROLL,SB_TOP,0);SendMessageW(edit,EM_LINESCROLL,0,30);
    const auto first=SendMessageW(edit,EM_GETFIRSTVISIBLELINE,0,0);
    append(edit,L"new heartbeat\r\n",C_TEXT);
    CHARRANGE after{};SendMessageW(edit,EM_EXGETSEL,0,(LPARAM)&after);
    const bool console_ok=first>0 && first==SendMessageW(edit,EM_GETFIRSTVISIBLELINE,0,0) &&
        after.cpMin==selection.cpMin && after.cpMax==selection.cpMax;
    DestroyWindow(edit);
    return table_ok && console_ok && tabs_ok;
}

bool operator==(const LocationRow& a, const LocationRow& b) { return a.id == b.id && a.state == b.state && a.address == b.address && a.players == b.players && a.process==b.process && a.detail==b.detail && a.performance==b.performance; }
bool operator==(const PlayerRow& a, const PlayerRow& b)
{
    return a.login == b.login && a.name == b.name && a.location == b.location && a.faction == b.faction && a.role == b.role && a.ping == b.ping && a.state == b.state && a.slot == b.slot && a.performance==b.performance;
}

void refresh_lists(State& s)
{
    View view;
    {
        std::lock_guard<std::mutex> guard(s.view_lock);
        if (!s.view) return;
        view = *s.view;
    }
    if (!(view.locations == s.shown_locations))
    {
        std::vector<std::vector<std::wstring>> rows;
        std::vector<int> tags;
        for (auto& l : view.locations)
        {
            rows.push_back({ l.name, l.state, l.address, l.process ? std::to_wstring(l.process):L"—", std::to_wstring(l.players),l.performance, l.detail.empty() ? widen(l.id):l.detail });
            tags.push_back(l.online ? 1 : 0);
        }
        set_rows(s.locations, rows, tags);
        s.shown_locations = view.locations;
    }
    if (!(view.players == s.shown_players))
    {
        std::vector<std::vector<std::wstring>> rows;
        std::vector<int> tags;
        for (auto& p : view.players)
        {
            std::wstring role = p.role == "admin" ? L"Админ" : p.role == "leader" ? L"Лидер" : p.role == "player" ? L"Игрок" : p.role.empty() ? L"—" : widen(p.role);
            if (p.state == "BANNED") role = L"Заблокирован";
            rows.push_back({ widen(p.login), p.name.empty() ? L"—" : roster_display(p.name), map_name(p.location), p.faction.empty() ? L"—" : team_title(p.faction), role,
                             p.ping.empty() ? L"—" : widen(p.ping) + L" мс",p.performance });
            tags.push_back(p.state == "FROZEN" ? 3 : p.role == "admin" ? 2 : 1);
        }
        set_rows(s.players, rows, tags);
        s.shown_players = view.players;
    }
}

void drain_journal(State& s)
{
    std::vector<std::pair<std::string, std::string>> lines;
    {
        std::lock_guard<std::mutex> guard(s.lines_lock);
        lines.swap(s.lines);
    }
    for (auto& [stamp, line] : lines)
    {
        std::string low = lower(line);
        COLORREF color = C_TEXT;
        const bool is_ok_diag = (low.find("[diag][admission]") != std::string::npos && low.find("failed=0") != std::string::npos) ||
            (low.find("[diag][http]") != std::string::npos && low.find("errors=0") != std::string::npos);
        if (!is_ok_diag && (low.find("error") != std::string::npos || low.find("ошибк") != std::string::npos || low.find("остановлен:") != std::string::npos ||
            low.find("failed") != std::string::npos))
            color = C_RED;
        else if (line.find("warning") != std::string::npos || line.find("retry") != std::string::npos)
            color = C_AMBER;
        else if (line.rfind("[мир]", 0) == 0 || line.rfind("[location:",0)==0)
            color = C_ACCENT;
        append(s.journal, widen(stamp) + L"  ", C_DIM);
        append(s.journal, widen(line) + L"\r\n", color);
    }
}

void set_status(State& s, const std::string& t, COLORREF color)
{
    s.status_text = widen(t);
    s.status_color = color;
    InvalidateRect(s.hwnd, nullptr, FALSE);
}

void command(State& s, const std::string& line, const wchar_t* confirm = nullptr)
{
    if (confirm && MessageBoxW(s.hwnd, confirm, L"Lost Zone — мастер", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    if (!s.service || !s.service->running())
    {
        set_status(s, "Мастер не запущен.", C_RED);
        return;
    }
    std::string answer;
    if(line=="perf" || line=="sv_perf") {
        const auto host=read_host_view(s.options.roster_folder);
        answer="FPS / время кадра; p95, active и idle — миллисекунды. FPS игроков сообщает их клиент.\n";
        for(const auto& entry:host.maps) {
            const auto& p=entry.second.performance;if(p.is_null())continue;
            answer+=entry.first+" pid="+std::to_string(entry.second.process)+" fps="+narrow(performance_number(p,"fps"))+" frame="+narrow(performance_number(p,"frame_ms"))+
                " p95="+narrow(performance_number(p,"p95_ms"))+" active="+narrow(performance_number(p,"active_ms"))+" idle="+narrow(performance_number(p,"idle_ms"))+"\n";
            if(p.contains("clients") && p["clients"].is_array())for(const auto& c:p["clients"])
                if(c.is_object() && c.contains("login") && c["login"].is_string())answer+="  "+c["login"].get<std::string>()+" fps="+narrow(performance_number(c,"fps"))+" frame="+narrow(performance_number(c,"frame_ms"))+" ping="+narrow(performance_number(c,"ping_ms"))+"\n";
        }
        if(answer.find(" pid=")==std::string::npos)answer+="Нет свежих показателей локаций.\n";
    } else answer=s.service->console(line);
    bool failed = answer.rfind("Команда не выполнена", 0) == 0;
    log_line("[console] master > "+line);
    log_line("[console] "+answer);
    set_status(s, split(answer, '\n')[0], failed ? C_RED : C_GREEN);
}

void pause_host_launches(State& s, bool pause)
{
    if (s.options.roster_folder.empty()) return;
    const std::wstring path = s.options.roster_folder + L"\\host_master_paused.txt";
    if (pause)
    {
        CreateDirectoryW(s.options.roster_folder.c_str(), nullptr);
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (out) out << "paused\n";
        else log_line("Не удалось приостановить очередь запуска локаций.");
    }
    else DeleteFileW(path.c_str());
}

void start_service(State& s)
{
    std::lock_guard<std::mutex> guard(s.service_lock);
    try
    {
        s.service = std::make_unique<Service>(s.options.service);
        pause_host_launches(s, false);
        ensure_watchdog(s,false);
        if(s.host) {s.host->epoch(uint64_t(*s.service->store().epoch));s.host->resume();s.host->enabled(s.service->ready());}
        s.service_error.clear();
        s.started_ns = monotonic_ns();
    }
    catch (const std::exception& error)
    {
        s.service.reset();
        s.service_error = exception_type(error) + ": " + error.what();
        log_line("Мастер не запустился: " + s.service_error);
    }
}

void stop_service(State& s,bool wait_for_maps=true)
{
    std::lock_guard<std::mutex> guard(s.service_lock);
    if (s.service)
    {
        pause_host_launches(s, true);
        if(s.host) s.host->enabled(false);
        if(wait_for_maps && s.host && s.host->active()) {
            s.stop_pending=true;s.host->shutdown_locations();
            s.status_text=L"Сохраняем и останавливаем локации перед остановкой мастера…";s.status_color=C_AMBER;
            log_line("[diag][master] graceful stop requested; keeping API alive until location saves finish");return;
        }
        s.stop_pending=false;
        HCURSOR cursor = SetCursor(LoadCursor(nullptr, IDC_WAIT));
        s.service->stop();
        s.service.reset();
        {
            std::lock_guard<std::mutex> view(s.view_lock);
            s.view.reset();
        }
        SetCursor(cursor);
        log_line("Мастер остановлен, календарь сохранён.");
    }
}

// The selected rows of the Locations tab -> host commands.
std::vector<std::string> selected_maps(State& s)
{
    std::vector<std::string> maps;
    for (int i = ListView_GetNextItem(s.locations, -1, LVNI_SELECTED); i >= 0; i = ListView_GetNextItem(s.locations, i, LVNI_SELECTED))
        if (size_t(i) < s.shown_locations.size()) maps.push_back(s.shown_locations[size_t(i)].id);
    return maps;
}

void switch_locations(State& s, bool on, const std::vector<std::string>& maps)
{
    if (on && (s.stop_pending || !s.service || !s.service->running()))
    {
        set_status(s, "Сначала включите мастер, затем запускайте локации.", C_AMBER);
        return;
    }
    if (maps.empty())
    {
        set_status(s, "Выберите локации в списке (несколько - с Ctrl или Shift).", C_AMBER);
        return;
    }
    std::wstring names;
    for (auto& m : maps)
    {
        if (!names.empty()) names += L", ";
        names += map_name(m);
    }
    if (!on && MessageBoxW(s.hwnd, (L"Выключить: " + names + L"?\nКаждая сохранит мир перед выходом; игроков на ней выкинет в меню.").c_str(),
                           L"Lost Zone — мастер", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    std::vector<std::string> failed;
    for (auto& m : maps)
        if (!write_host_command(s.options.roster_folder, m, on ? "start" : "stop")) failed.push_back(m);
    bool managed = ensure_watchdog(s, read_host_view(s.options.roster_folder).fresh);
    log_line(std::string(on ? "Включение" : "Выключение") + " локаций: " + narrow(names));
    if (!failed.empty()) set_status(s, "Не удалось передать команду: " + failed.front(), C_RED);
    else if (!managed) set_status(s, "Управление локациями недоступно. Причина записана в журнале мастера.", C_AMBER);
    else set_status(s, narrow((on ? L"Запуск запрошен (состояние — в списке): " : L"Выключаются (с сохранением мира): ") + names), on ? C_AMBER:C_GREEN);
}

void player_actions(State& s)
{
    const int selected = ListView_GetNextItem(s.players, -1, LVNI_SELECTED);
    if (selected < 0 || size_t(selected) >= s.shown_players.size())
    {
        set_status(s, "Выберите игрока в списке.", C_AMBER);
        return;
    }
    const auto target = s.shown_players[size_t(selected)];
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    const bool banned = target.state == "BANNED";
    const auto add = [&](PlayerAction action, const wchar_t* label, bool allowed) {
        AppendMenuW(menu, MF_STRING | (allowed ? MF_ENABLED : MF_GRAYED), UINT_PTR(action), label);
    };
    add(PlayerAction::ban, L"Заблокировать аккаунт", !banned && !target.location.empty());
    add(PlayerAction::kick, L"Отключить игрока (без бана)", !banned && !target.location.empty());
    add(PlayerAction::unban, L"Разблокировать аккаунт", banned);
    add(PlayerAction::appoint_leader, L"Назначить лидером своей группировки", !banned && target.slot > 0 && !target.faction.empty());
    add(PlayerAction::revoke_leader, L"Снять лидерство группировки", !banned && target.slot > 0);
    POINT anchor{};
    for (const auto& b : s.buttons)
        if (b.id == B_PLAYER_ACTIONS) anchor = {b.rc.left, b.rc.bottom};
    ClientToScreen(s.hwnd, &anchor);
    const auto choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, anchor.x, anchor.y, 0, s.hwnd, nullptr);
    DestroyMenu(menu);
    if (!choice) return;
    const auto action = PlayerAction(choice);
    if (moderation_command(action, target).empty()) return;
    const bool leader = action == PlayerAction::appoint_leader || action == PlayerAction::revoke_leader;
    const std::wstring name = widen(target.login) + (leader ? L" · персонаж " + std::to_wstring(target.slot) : L"");
    const wchar_t* verb = action == PlayerAction::ban ? L"Заблокировать " :
        action == PlayerAction::kick ? L"Отключить от сервера " :
        action == PlayerAction::unban ? L"Разблокировать " :
        action == PlayerAction::appoint_leader ? L"Назначить лидером " : L"Снять лидерство у ";
    if (MessageBoxW(s.hwnd, (verb + name + L"?").c_str(), L"Lost Zone — мастер", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;

    View view;
    {
        std::lock_guard<std::mutex> lock(s.view_lock);
        if (s.view) view = *s.view;
    }
    if (!s.service || !s.service->running() || !view.ready || s.stop_pending)
    {
        set_status(s, "Мастер ещё не готов принимать действия.", C_AMBER);
        return;
    }
    const auto live = std::find_if(view.players.begin(), view.players.end(),
        [&](const PlayerRow& player) { return lower(player.login) == lower(target.login); });
    if (live == view.players.end() || (action == PlayerAction::unban && live->state != "BANNED") ||
        (action != PlayerAction::unban && (live->state == "BANNED" || live->location != target.location)) ||
        (leader && (live->slot != target.slot || live->faction != target.faction)))
    {
        set_status(s, "Состояние игрока изменилось. Выберите его снова.", C_AMBER);
        return;
    }

    const auto host = read_host_view(s.options.roster_folder);
    int port = 0;
    for (const auto& map : read_cluster(s.options.service.cluster))
    {
        if (action != PlayerAction::unban && map.name != target.location) continue;
        const auto hosted = host.maps.find(map.name);
        const auto location = std::find_if(view.locations.begin(), view.locations.end(),
            [&](const LocationRow& row) { return row.id == map.name; });
        if (hosted != host.maps.end() && hosted->second.state == "running" && hosted->second.process &&
            location != view.locations.end() && location->online && location->process == hosted->second.process)
        {
            port = map.port;
            break;
        }
    }
    if (!port)
    {
        set_status(s, "Нет готовой локальной локации для этого действия.", C_AMBER);
        return;
    }
    if (!queue_moderation(s.options.roster_folder, port, action, target))
    {
        set_status(s, "Запрос не записан. Проверьте очередь и доступ к папке локаций.", C_RED);
        return;
    }
    log_line("[console] operator request: " + moderation_command(action, target) + " via " + std::to_string(port));
    set_status(s, "Запрос передан локации. Результат появится в журнале.", C_AMBER);
}

void click(State& s, int id)
{
    if (id >= T_LOCATIONS && id <= T_VISUAL)
    {
        s.tab = id - T_LOCATIONS;
        layout(s);
        if (s.tab == 2) SetFocus(s.input);
        InvalidateRect(s.hwnd, nullptr, FALSE);
        return;
    }
    switch (id)
    {
    case B_EMISSION: command(s, EMISSION_NOW, L"Начать выброс на всех локациях сейчас?"); break;
    case B_PSI:
        s.tab=3;layout(s);visual().choose(s);InvalidateRect(s.hwnd,nullptr,FALSE);break;
    case B_WEATHER:
    case B_SPEED:
    {
        HMENU menu = CreatePopupMenu();
        if (id == B_WEATHER)
            for (size_t i = 0; i < WEATHER.size(); ++i) AppendMenuW(menu, MF_STRING, 1 + i, WEATHER[i].second.c_str());
        else
            for (int v : { 1, 2, 5, 10, 20, 50 })
                AppendMenuW(menu, MF_STRING, UINT_PTR(v), (L"×" + std::to_wstring(v) + (v == 10 ? L"  (как в GAMMA)" : L"")).c_str());
        RECT rc{};
        for (auto& b : s.buttons)
            if (b.id == id) rc = b.rc;
        POINT at{ rc.left, rc.bottom };
        ClientToScreen(s.hwnd, &at);
        int chosen = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, at.x, at.y, 0, s.hwnd, nullptr);
        DestroyMenu(menu);
        if (!chosen) break;
        if (id == B_WEATHER)
        {
            std::string current = "clear";
            {
                std::lock_guard<std::mutex> guard(s.view_lock);
                if (s.view && s.view->weather.is_object()) current = s.view->weather["parameters"]["target"].get<std::string>();
            }
            command(s, "weather " + current + " " + WEATHER[size_t(chosen - 1)].first + " 600");
        }
        else
            command(s, "scale " + std::to_string(chosen));
        break;
    }
    case B_LOGS: ShellExecuteW(s.hwnd, L"open", s.options.log_folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
    case B_LOC_ON: switch_locations(s, true, selected_maps(s)); break;
    case B_LOC_OFF: switch_locations(s, false, selected_maps(s)); break;
    case B_NODE_LOG: {
        const auto maps=selected_maps(s);
        if(maps.empty()) {set_status(s,"Выберите локацию в списке.",C_AMBER);break;}
        log_line("[console] location="+maps.front()+"; live logs are tagged [location:"+maps.front()+"]");
        s.tab=2;layout(s);SetFocus(s.input);InvalidateRect(s.hwnd,nullptr,FALSE);break;
    }
    case B_DIAGNOSTICS: {
        const auto root=runtime_root(s.options);
        std::wstring args=L"powershell.exe -NoProfile -ExecutionPolicy Bypass -File \""+root+L"\\dedicated\\CollectDiagnostics.ps1\" -Root \""+root+L"\"";
        STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION process{};
        if(CreateProcessW(nullptr,args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,root.c_str(),&start,&process)) {
            CloseHandle(process.hThread);CloseHandle(process.hProcess);set_status(s,"Сбор диагностики запущен. Архив появится в Master/diagnostics.",C_ACCENT);
        } else set_status(s,"Не удалось запустить сбор диагностики. Проверьте полный комплект сервера.",C_RED);
        break;
    }
    case B_ROLE_ADMIN: case B_ROLE_PLAYER: {
        const int row=ListView_GetNextItem(s.players,-1,LVNI_SELECTED);if(row<0) {set_status(s,"Выберите игрока.",C_AMBER);break;}
        wchar_t login[128]{};LVITEMW item{};item.pszText=login;item.cchTextMax=128;
        SendMessageW(s.players,LVM_GETITEMTEXTW,row,reinterpret_cast<LPARAM>(&item));
        command(s,"role "+narrow(login)+(id==B_ROLE_ADMIN ? " admin":" player"));break;
    }
    case B_PLAYER_ACTIONS: player_actions(s); break;
    case B_TOGGLE:
        if(s.stop_pending) {set_status(s,"Ожидаем сохранения локаций. Подробности — в их журналах.",C_AMBER);break;}
        if (s.service && s.service->running())
        {
            if (MessageBoxW(s.hwnd, L"Сохранить и остановить локации, затем остановить мастер?",
                            L"Lost Zone — мастер", MB_YESNO | MB_ICONWARNING) == IDYES)
                stop_service(s);
        }
        else
            start_service(s);
        layout(s);
        InvalidateRect(s.hwnd, nullptr, FALSE);
        break;
    case B_RUN:
    {
        wchar_t buffer[300] = {};
        GetWindowTextW(s.input, buffer, 299);
        std::string line = trim(narrow(buffer));
        SetWindowTextW(s.input, L"");
        if(line=="address" || line.rfind("address ",0)==0){
            auto path=s.options.roster_folder+L"\\world.lz";
            std::ifstream saved(path);std::string value;
            if(saved>>value){set_status(s,value,C_AMBER);break;}
            if(!s.directoryHost.empty()){
                path=s.options.roster_folder+L"\\world.pending";
                if(s.publishJob.valid()||!lzreg::first(path).empty()){set_status(s,"Ожидание регистрации адреса",C_AMBER);break;}
                s.lastPublish=0;s.lastReply=-1;
            }
            auto slug=trim(line.substr(7));
            if(slug.empty() || slug.size()>32 || slug.front()=='-' || slug.back()=='-' ||
                slug.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")!=std::string::npos){
                set_status(s,"address <a-z, 0-9, ->   1..32",C_AMBER);break;
            }
            value="freemp."+slug+".lz";
            if(MessageBoxW(s.hwnd,widen(value).c_str(),L"Закрепить постоянный адрес мира?",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)break;
            CreateDirectoryW(s.options.roster_folder.c_str(),nullptr);
            auto tmp=path+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
            std::ofstream out(tmp,std::ios::binary);out<<value;out.close();
            if(out.fail()||!MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH)){
                DeleteFileW(tmp.c_str());set_status(s,"Не удалось сохранить адрес мира",C_RED);
            }else set_status(s,s.directoryHost.empty()?value:"Регистрация "+value,C_AMBER);
            break;
        }
        if (!line.empty()) command(s, line);
        break;
    }
    }
}

LRESULT CALLBACK input_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    State* s = g_state;
    if (s && message == WM_KEYDOWN && wparam == VK_RETURN)
    {
        click(*s, B_RUN);
        return 0;
    }
    if (s && message == WM_CHAR && wparam == VK_RETURN) return 0;
    return CallWindowProcW(s ? s->input_proc : DefWindowProcW, hwnd, message, wparam, lparam);
}

void finish_selftest(State& s, bool ok, const std::string& error)
{
    json result = s.selftest;
    result["ok"] = ok;
    if (!error.empty()) result["error"] = error;
    RECT area{};GetWindowRect(s.hwnd,&area);const int width=area.right-area.left,height=area.bottom-area.top;
    HDC screen=GetDC(s.hwnd),memory=CreateCompatibleDC(screen);HBITMAP bitmap=CreateCompatibleBitmap(screen,width,height);
    auto previous=SelectObject(memory,bitmap);RedrawWindow(s.hwnd,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    const bool captured=PrintWindow(s.hwnd,memory,0)!=FALSE;
    SelectObject(memory,previous);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);info.bmiHeader.biWidth=width;info.bmiHeader.biHeight=height;
    info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    std::vector<unsigned char> pixels(size_t(width)*height*4);
    if(captured && GetDIBits(memory,bitmap,0,height,pixels.data(),&info,DIB_RGB_COLORS)) {
        BITMAPFILEHEADER header{};header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(info.bmiHeader);header.bfSize=header.bfOffBits+DWORD(pixels.size());
        std::ofstream capture(s.options.selftest+L".bmp",std::ios::binary);capture.write((char*)&header,sizeof(header));capture.write((char*)&info.bmiHeader,sizeof(info.bmiHeader));capture.write((char*)pixels.data(),pixels.size());
        result["screenshot"]=bool(capture);
    }
    DeleteObject(bitmap);DeleteDC(memory);ReleaseDC(s.hwnd,screen);
    stop_service(s);
    result["stopped"] = !s.service;
    std::ofstream out(s.options.selftest, std::ios::binary);
    out << result.dump(1);
    s.closing = true;
    DestroyWindow(s.hwnd);
}

LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    State* s = g_state;
    if(s && s->tab==3){
        if(message==WM_CAPTURECHANGED)visual().drag=false;
        if(message==WM_KEYDOWN && wparam==VK_ESCAPE){visual().move=false;InvalidateRect(hwnd,nullptr,FALSE);return 0;}
        if((message==WM_MOUSEMOVE||message==WM_MOUSEWHEEL||message==WM_LBUTTONDOWN||message==WM_LBUTTONUP)
           && visual().input(*s,message,wparam,lparam)){InvalidateRect(hwnd,nullptr,FALSE);return 0;}
    }
    switch (message)
    {
    case WM_CREATE:
    {
        s->hwnd = hwnd;
        BOOL dark = TRUE;
        DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
        s->locations = make_list(*s, hwnd, { { L"ЛОКАЦИЯ", 155 }, { L"СОСТОЯНИЕ", 210 }, { L"АДРЕС / UDP", 150 }, { L"PID", 60 }, { L"ИГРОКИ", 60 },{ L"FPS / МС",110 }, { L"ДИАГНОСТИКА", 300 } }, true);
        s->players = make_list(*s, hwnd, { { L"ИГРОК", 140 }, { L"ПЕРСОНАЖ", 160 }, { L"ЛОКАЦИЯ", 175 }, { L"ФРАКЦИЯ", 110 }, { L"РОЛЬ", 90 }, { L"ПИНГ", 80 },{ L"FPS / МС",110 } });
        s->journal = make_rich(*s, hwnd);
        s->output = s->journal;
        append(s->output, L"help — список команд мастера. Остановка мастера — кнопкой сверху.\r\n", C_MUTED);
        s->input = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(s->input, WM_SETFONT, (WPARAM)s->f_mono, TRUE);
        SendMessageW(s->input, EM_SETLIMITTEXT, 256, 0);
        s->input_proc = (WNDPROC)SetWindowLongPtrW(s->input, GWLP_WNDPROC, (LONG_PTR)input_proc);
        layout(*s);
        SetTimer(hwnd, 1, 1000, nullptr);
        SetTimer(hwnd, 2, 250, nullptr);
        return 0;
    }
    case WM_SIZE:
        layout(*s);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_GETMINMAXINFO:
    {
        auto info = (MINMAXINFO*)lparam;
        info->ptMinTrackSize = { px(*s, 960), px(*s, 640) };
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        paint(*s, dc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_TIMER:
        if (wparam == 2)
        {
            drain_journal(*s);
            return 0;
        }
        if(s->stop_pending && s->host && !s->host->active()) {
            stop_service(*s,false);
            if(s->close_after_stop) {s->closing=true;DestroyWindow(hwnd);return 0;}
        }
        refresh_lists(*s);
        {
            View view;
            {std::lock_guard<std::mutex> guard(s->view_lock);if(s->view)view=*s->view;}
            if(!s->id_written && s->options.selftest.empty() && !view.world_id.empty() && view.world_id!="0"){
                auto file=s->options.roster_folder+L"\\world.id";
                auto tmp=file+L".tmp";
                CreateDirectoryW(s->options.roster_folder.c_str(),nullptr);
                std::ofstream out(tmp,std::ios::binary);out<<view.world_id;out.close();
                s->id_written=out.good() && MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
            }
            int online=0;for(const auto& location:view.locations)online+=location.online;
            const bool running=s->service && s->service->running();
            const auto status=std::to_string(running)+"|"+std::to_string(online)+"|"+std::to_string(view.locations.size())+"|"+std::to_string(view.players.size());
            if(status!=s->layout_status)layout(*s);
            if(!s->directoryHost.empty()&&s->options.selftest.empty()){
                const auto folder=s->options.roster_folder;
                auto permanent=folder+L"\\world.lz",pending=folder+L"\\world.pending";
                if(s->publishJob.valid()&&s->publishJob.wait_for(std::chrono::seconds(0))==std::future_status::ready){
                    int code=0;try{code=s->publishJob.get();}catch(...){}
                    if(code==200&&!lzreg::first(pending).empty()&&lzreg::first(permanent).empty()&&
                       !MoveFileExW(pending.c_str(),permanent.c_str(),MOVEFILE_WRITE_THROUGH))code=500;
                    if(code==409||code==400)MoveFileExW(pending.c_str(),(pending+L".rejected").c_str(),MOVEFILE_REPLACE_EXISTING);
                    if(code!=s->lastReply)set_status(*s,code==200?"В каталоге  /  "+lzreg::first(permanent):
                        code==409?"Конфликт постоянного адреса или ID мира":code==403?"Проверьте registry.key":
                        code==400?"Проверьте адрес и внешний порт 5446":"Каталог недоступен. Повтор через 30 с",code==200?C_GREEN:C_AMBER);
                    s->lastReply=code;
                }
                if(running&&view.ready&&s->id_written&&!s->publishJob.valid()&&(!s->lastPublish||GetTickCount()-s->lastPublish>=30000)){
                    s->lastPublish=GetTickCount();
                    auto alias=lzreg::first(permanent);
                    if(alias.empty())alias=lzreg::first(pending);
                    if(!alias.empty()){
                        auto key=lzreg::first(folder+L"\\registry.key");
                        auto payload=view.world_id+"|"+alias+"|"+std::to_string(s->options.service.gateway_port)+"|"+std::to_string(view.players.size());
                        try{s->publishJob=std::async(std::launch::async,[server=s->directoryHost,key,payload]{
                            std::string response;return key.empty()?403:lzreg::request(server,response,key,payload);
                        });}catch(...){set_status(*s,"Ошибка запуска регистрации",C_RED);}
                    }
                }
            }
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        if (!s->options.selftest.empty())
        {
            bool have;
            View view;
            {
                std::lock_guard<std::mutex> guard(s->view_lock);
                have = s->view.has_value();
                if (have) view = *s->view;
            }
            if (!s->service) finish_selftest(*s, false, s->service_error.empty() ? "service stopped" : s->service_error);
            else if (have && view.ready)
            {
                const auto pid_fixture=s->options.roster_folder+L"\\host_view_pid_selftest.json";
                {
                    std::ofstream out(pid_fixture,std::ios::binary);
                    out<<"{\"updated\":"<<int64_t(time(nullptr))<<",\"maps\":["
                        "{\"map\":\"pid_positive_fixture\",\"processId\":12345},"
                        "{\"map\":\"pid_negative_fixture\",\"processId\":-1},"
                        "{\"map\":\"pid_overflow_fixture\",\"processId\":4294967296}]}";
                }
                const auto pid_view=read_host_view(s->options.roster_folder);
                DeleteFileW(pid_fixture.c_str());
                const bool pids_ok=pid_view.maps.count("pid_positive_fixture") &&
                    pid_view.maps.at("pid_positive_fixture").process==12345 &&
                    pid_view.maps.at("pid_negative_fixture").process==0 &&
                    pid_view.maps.at("pid_overflow_fixture").process==0;
                std::string status = s->service->console("status");
                std::string refused = s->service->console("quit");
                const bool written = write_host_command(s->options.roster_folder, "k00_marsh", "start");
                std::ifstream command(s->options.roster_folder + L"\\host_command_k00_marsh.txt", std::ios::binary);
                std::string action((std::istreambuf_iterator<char>(command)), std::istreambuf_iterator<char>());
                const bool preserved=preservation_selftest(*s);
                const bool moderation=moderation_selftest(s->options.roster_folder);
                s->selftest = { { "status", split(status, '\n')[0] }, { "quit", refused }, { "locations", view.locations.size() },
                                { "host_command", written && action == "start" }, {"pid_json",pids_ok}, {"scroll_selection",preserved},
                                { "moderation_commands", moderation },
                                { "calendar", calendar_text(view.world_ms) }, { "api_port", s->service->api_port() } };
                finish_selftest(*s, status.rfind("Мастер: готов", 0) == 0 && view.locations.size() >= 33 && written && action == "start" && pids_ok && preserved && moderation, "");
            }
            else if ((monotonic_ns() - s->started_ns) > 90000000000LL)
                finish_selftest(*s, false, "timeout");
        }
        return 0;
    case WM_MOUSEMOVE:
    {
        POINT at{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
        int hover = -1;
        for (auto* list : { &s->buttons, &s->tabs })
            for (auto& b : *list)
                if (PtInRect(&b.rc, at)) hover = b.id;
        if (hover != s->hover)
        {
            s->hover = hover;
            InvalidateRect(hwnd, nullptr, FALSE);
            TRACKMOUSEEVENT track{ sizeof(track), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&track);
        }
        SetCursor(LoadCursor(nullptr, hover >= 0 ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE:
        s->hover = -1;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP:
    {
        POINT at{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
        for (auto* list : { &s->buttons, &s->tabs })
            for (auto& b : *list)
                if (PtInRect(&b.rc, at))
                {
                    click(*s, b.id);
                    return 0;
                }
        return 0;
    }
    case WM_NOTIFY:
    {
        auto header = (LPNMHDR)lparam;
        if (header->code == NM_CUSTOMDRAW && (header->hwndFrom == s->locations || header->hwndFrom == s->players))
        {
            auto draw = (LPNMLVCUSTOMDRAW)lparam;
            if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
            {
                int tag = int(draw->nmcd.lItemlParam);
                bool selected = ListView_GetItemState(header->hwndFrom, int(draw->nmcd.dwItemSpec), LVIS_SELECTED) != 0;
                COLORREF color = header->hwndFrom == s->locations ? (tag ? C_GREEN : C_DIM) : (tag == 2 ? C_ACCENT : tag == 3 ? C_AMBER : C_TEXT);
                draw->clrText = selected ? C_ACCENT : color;
                draw->clrTextBk = selected ? C_HOVER : C_SURFACE;
                draw->nmcd.uItemState &= ~(CDIS_SELECTED | CDIS_FOCUS);
                return CDRF_NEWFONT;
            }
        }
        return 0;
    }
    case WM_CTLCOLOREDIT:
    {
        static HBRUSH brush = CreateSolidBrush(C_RAISED);
        SetTextColor((HDC)wparam, C_TEXT);
        SetBkColor((HDC)wparam, C_RAISED);
        return (LRESULT)brush;
    }
    case WM_CLOSE:
        if (s->service && s->service->running() && s->options.selftest.empty() &&
            MessageBoxW(hwnd, L"Сохранить и остановить локации, затем закрыть мастер?", L"Lost Zone — мастер",
                        MB_YESNO | MB_ICONWARNING) != IDYES)
            return 0;
        s->close_after_stop=true;
        stop_service(*s);
        if(s->stop_pending) {InvalidateRect(hwnd,nullptr,FALSE);return 0;}
        s->closing = true;
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}
} // namespace

void window_journal(const std::string& line)
{
    std::lock_guard<std::mutex> guard(g_state_lock);
    if (!g_state) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::lock_guard<std::mutex> lines(g_state->lines_lock);
    if (g_state->lines.size() < 20000) g_state->lines.push_back({ format("%02d:%02d:%02d", t.wHour, t.wMinute, t.wSecond), line });
}

int run_window(const WindowOptions& options)
{
    LoadLibraryW(L"Msftedit.dll");
    INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&controls);
    auto state = std::make_unique<State>();
    state->options = options;
    UINT dpi = 96;
    if (auto user32 = GetModuleHandleW(L"user32.dll"))
        if (auto get = (UINT(WINAPI*)())GetProcAddress(user32, "GetDpiForSystem")) dpi = get();
    state->dpi = float(dpi) / 96.0f;
    const wchar_t* ui = font_exists(L"Bahnschrift") ? L"Bahnschrift" : L"Segoe UI";
    const wchar_t* head = font_exists(L"Bahnschrift") ? L"Bahnschrift SemiBold" : ui;
    state->f_ui = make_font(*state, ui, 10, FW_NORMAL);
    state->f_small = make_font(*state, ui, 9, FW_NORMAL);
    state->f_bold = make_font(*state, ui, 10, FW_SEMIBOLD);
    state->f_title = make_font(*state, head, 18, FW_SEMIBOLD);
    state->f_value = make_font(*state, head, 13, FW_SEMIBOLD);
    state->f_mono = make_font(*state, font_exists(L"Cascadia Mono") ? L"Cascadia Mono" : L"Consolas", 10, FW_NORMAL);
    {
        std::lock_guard<std::mutex> guard(g_state_lock);
        g_state = state.get();
    }
    start_service(*state);
    state->started_ns = monotonic_ns();
    state->poller = std::thread(poll, state.get());

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(C_BG);
    wc.lpszClassName = L"LostZoneMasterWindow";
    wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    if (!wc.hIcon) wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Lost Zone — мастер мира", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                px(*state, 1180), px(*state, 800), nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd, options.selftest.empty() ? SW_SHOWNORMAL : SW_SHOWNOACTIVATE);
    UpdateWindow(hwnd);
    if(hwnd && options.selftest.empty()){
        std::ifstream saved(options.roster_folder+L"\\world.lz");
        std::string alias;
        if(saved>>alias)set_status(*state,alias,C_AMBER);
        else{
            SetWindowTextW(state->input,L"address sever");
            SetFocus(state->input);
            SendMessageW(state->input,EM_SETSEL,8,-1);
            set_status(*state,"Имя мира   freemp.<имя>.lz    Введите имя вместо sever и нажмите Enter. После подтверждения адрес закрепляется.",C_AMBER);
        }
    }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    state->closing = true;
    if (state->poller.joinable()) state->poller.join();
    stop_service(*state,false);
    {
        std::lock_guard<std::mutex> guard(g_state_lock);
        g_state = nullptr;
    }
    return 0;
}
} // namespace lzm
