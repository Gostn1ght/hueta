// Included inside namespace netcoop in netcoop.cpp, after the account and
// character code. Location cluster (doc 43 H): one dedicated server process
// per map, all started from the same runtime folder, so accounts and
// character files are shared. A level changer moves a player to the server
// of the target map:
//   1. the source validates the request (player inside that changer, alive,
//      target map served by the cluster) and freezes the player;
//   2. it saves the character synchronously with the destination point of
//      the changer as its position, releases the player's session lease and
//      writes a signed single-use ticket;
//   3. the client reconnects to the target server with its own credentials;
//   4. the target accepts the login only when no other server holds a live
//      lease, consumes the ticket and loads the character fresh from disk.
// The character file stays the single copy of the inventory: the source
// never saves the player again after step 2, a frozen player cannot drop or
// hand over items, and a crashed source releases its lease by timeout.
//
// netcoop_cluster.ltx in $app_data_root$:
//   [locations]
//   l01_escape = 203.0.113.5:1267   ; address the clients use for that map
//   l02_garbage = 203.0.113.5:1270
// netcoop_cluster.secret (created by the first server that needs it) signs
// tickets. Leases and tickets live in $app_data_root$/netcoop_cluster/.

static void store_money(xrClientData* CL); // netcoop.cpp, account money of a slot-1 character

static u64 cluster_unix_ms();

static const u32 cluster_lease_ttl_s = 30, cluster_ticket_ttl_s = 180, cluster_leave_ms = 3000;

// departure: the world master's handoff ticket (doc 135); the redirect waits for it.
struct ClusterLeaving { u16 actor = 0; u32 since = 0; xr_string level; u64 departure = 0; xr_string host; u32 port = 0; };
static bool admission_active(); // netcoop_admission.inc
static bool admission_admitted(LPCSTR login, u8 slot);
static u64 admission_depart(LPCSTR login, u8 slot, LPCSTR target);
static xr_map<u32, ClusterLeaving> s_cluster_leaving; // ClientID value -> leaving player
static xr_map<u32, u32> s_cluster_redirected; // ClientID value -> time of a login redirect
static u32 s_cluster_heartbeat = 0, s_cluster_status = 0;
static xr_string s_cluster_secret;

static u32 cluster_now() { return u32(_time64(nullptr)); }

static u32 cluster_port()
{
	static u32 port = 0xffffffff;
	if (port != 0xffffffff) return port;
	port = 0;
	if (LPCSTR option = strstr(Core.Params, "-netport "))
		port = u32(atoi(option + xr_strlen("-netport ")));
	return port;
}

static void cluster_dir(string_path& path)
{
	// Resolved and created once: callers ask for it every frame (doc 151 profile).
	static string_path cached = "";
	if (!cached[0])
	{
		FS.update_path(cached, "$app_data_root$", "netcoop_cluster\\");
		CreateDirectoryA(cached, nullptr);
	}
	xr_strcpy(path, cached);
}

static void cluster_file(LPCSTR prefix, LPCSTR login, int slot, string_path& path)
{
	xr_string lower = login; to_lower(lower);
	string_path dir; cluster_dir(dir);
	if (slot < 0) xr_sprintf(path, "%s%s_%s.txt", dir, prefix, lower.c_str());
	else xr_sprintf(path, "%s%s_%s_%d.txt", dir, prefix, lower.c_str(), slot);
}

static bool cluster_read_line(LPCSTR path, xr_string& line)
{
	FILE* f = fopen(path, "rb");
	if (!f) return false;
	char buffer[512] = {};
	const size_t size = fread(buffer, 1, sizeof(buffer) - 1, f);
	fclose(f);
	buffer[size] = 0;
	buffer[strcspn(buffer, "\r\n")] = 0;
	line = buffer;
	return true;
}

// durable = false for heartbeats (lease renewals, clock, status): still an
// atomic replace, but not flushed to the disk. A crash leaves at most an old
// heartbeat, which expires anyway; the flush cost tens of ms on a hard disk on
// the main thread (9% of the frame with 16 players, profile 2026-10-07).
static bool cluster_write_line(LPCSTR path, LPCSTR line, bool durable = true)
{
	string_path temp;
	xr_sprintf(temp, "%s.%u.tmp", path, GetCurrentProcessId());
	FILE* f = fopen(temp, "wb");
	if (!f) return false;
	fputs(line, f);
	const bool ok = !ferror(f) && fflush(f) == 0 && (!durable || _commit(_fileno(f)) == 0);
	if (fclose(f) != 0 || !ok) { DeleteFileA(temp); return false; }
	if (!MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING | (durable ? MOVEFILE_WRITE_THROUGH : 0))) { DeleteFileA(temp); return false; }
	return true;
}

// A cluster can be enabled while a standalone map is already running. Windows
// sees the new file immediately, but X-Ray's startup file catalog does not.
// Rescan only the appdata directory, and only for that missing catalog entry.
static bool cluster_config_path(string_path& path)
{
	FS.update_path(path, "$app_data_root$", "netcoop_cluster.ltx");
	if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return false;
	if (!FS.exist(path))
		FS.rescan_path(FS.get_path("$app_data_root$")->m_Path, FALSE);
	return FS.exist(path) != nullptr;
}

// Address the clients use for a map, from netcoop_cluster.ltx.
static bool cluster_location(LPCSTR level, xr_string& host, u32& port)
{
	string_path path;
	if (!level || !level[0] || !cluster_config_path(path)) return false;
	CInifile ini(path, TRUE, TRUE, FALSE);
	if (!ini.line_exist("locations", level)) return false;
	xr_string value = ini.r_string("locations", level);
	const size_t colon = value.rfind(':');
	if (colon == xr_string::npos || colon == 0) return false;
	host = value.substr(0, colon);
	port = u32(atoi(value.c_str() + colon + 1));
	for (char c : host)
		if (!isalnum((unsigned char)c) && c != '.' && c != '-' && c != '_') return false;
	return port > 0 && port < 65536;
}

static bool cluster_config_present()
{
	string_path path;
	return cluster_config_path(path);
}

// ---- server status (doc 43 H01): alive and not full -----------------------
// Every server writes "unix_s players capacity" to netcoop_cluster/status_<port>.txt
// each 10 s. A transfer or a login redirect to a map whose server is down or
// full would strand the character there, so neither happens then.
static const u32 cluster_status_ttl_s = 30;

static u32 cluster_capacity()
{
	static u32 capacity = 0xffffffff;
	if (capacity != 0xffffffff) return capacity;
	capacity = 0;
	if (LPCSTR option = strstr(Core.Params, "maxplayers=")) capacity = u32(atoi(option + xr_strlen("maxplayers=")));
	return capacity;
}

struct ClusterCountPlayers
{
	u32* count;
	void operator()(IClient* client) const
	{
		xrClientData* CL = static_cast<xrClientData*>(client);
		if (CL && !CL->flags.bLocal) ++*count;
	}
};

static void cluster_status_write(xrServer* server)
{
	u32 players = 0;
	ClusterCountPlayers count = {&players};
	server->ForEachClientDo(count);
	string_path dir, file; cluster_dir(dir);
	xr_sprintf(file, "%sstatus_%u.txt", dir, cluster_port());
	string128 head; xr_sprintf(head, "%u %u %u\n", cluster_now(), players, cluster_capacity());
	xr_string line=head;line+=server_performance_status(server);
	cluster_write_line(file, line.c_str(), false);
}

// "" when the server on that port can take one more player, else the reason.
static LPCSTR cluster_target_problem(u32 port)
{
	string_path dir, file; cluster_dir(dir);
	xr_sprintf(file, "%sstatus_%u.txt", dir, port);
	xr_string line; u32 stamp = 0, players = 0, capacity = 0;
	if (!cluster_read_line(file, line) || sscanf(line.c_str(), "%u %u %u", &stamp, &players, &capacity) != 3 ||
		cluster_now() > stamp + cluster_status_ttl_s)
		return "the server of that map is offline";
	// The server's own authority client counts against maxplayers.
	if (capacity && players + 1 >= capacity) return "the server of that map is full";
	if (admission_active())
	{
		xr_sprintf(file, "%sadmission_%u.json", dir, port);
		xr_string adm; u32 updated = 0;
		const char* updated_pos = nullptr;
		if (!cluster_read_line(file, adm) ||
			!(updated_pos = strstr(adm.c_str(), "\"updated\":")) ||
			sscanf(updated_pos + 10, "%u", &updated) != 1 ||
			cluster_now() > updated + cluster_status_ttl_s ||
			!strstr(adm.c_str(), "\"ready\":true"))
			return "the server of that map is still synchronizing with the master";
	}
	return "";
}

static bool cluster_secret()
{
	if (!s_cluster_secret.empty()) return true;
	string_path path;
	FS.update_path(path, "$app_data_root$", "netcoop_cluster.secret");
	xr_string line;
	if (!cluster_read_line(path, line) || line.size() < 64)
	{
		// The first server creates it; CREATE_NEW lets exactly one win a race.
		u8 bytes[32];
		if (!random_bytes(bytes, sizeof(bytes))) return false;
		const xr_string fresh = to_hex(bytes, sizeof(bytes));
		HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file != INVALID_HANDLE_VALUE)
		{
			DWORD written = 0;
			WriteFile(file, fresh.c_str(), DWORD(fresh.size()), &written, nullptr);
			FlushFileBuffers(file);
			CloseHandle(file);
		}
		if (!cluster_read_line(path, line) || line.size() < 64) return false;
	}
	s_cluster_secret = line;
	return true;
}

// ---- servers on demand -----------------------------------------------------
// [on_demand] map = 1 in netcoop_cluster.ltx: the map's server runs only while
// needed. A player heading there (level changer, or a login of a character
// saved there) writes netcoop_cluster/wake_<map>.txt; the machine's watchdog
// starts the server, which saves and exits after -netcoop_idle_exit seconds
// without players.
static bool cluster_on_demand(LPCSTR level)
{
	string_path path;
	if (!level || !cluster_config_path(path)) return false;
	CInifile ini(path, TRUE, TRUE, FALSE);
	return ini.line_exist("on_demand", level) && ini.r_u32("on_demand", level) == 1;
}

static void cluster_wake(LPCSTR level)
{
	string_path dir, file; cluster_dir(dir);
	xr_sprintf(file, "%swake_%s.txt", dir, level);
	string32 line; xr_sprintf(line, "%u", cluster_now());
	cluster_write_line(file, line);
	Msg("[Lost Zone][cluster] wake request for %s", level);
}

static bool hmac_sha256_hex(const xr_string& key, const xr_string& data, xr_string& out)
{
	BCRYPT_ALG_HANDLE alg = nullptr;
	BCRYPT_HASH_HANDLE hash = nullptr;
	u8 digest[32];
	bool ok = BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG)) &&
		BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, (PUCHAR)key.data(), ULONG(key.size()), 0)) &&
		BCRYPT_SUCCESS(BCryptHashData(hash, (PUCHAR)data.data(), ULONG(data.size()), 0)) &&
		BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
	if (hash) BCryptDestroyHash(hash);
	if (alg) BCryptCloseAlgorithmProvider(alg, 0);
	if (ok) out = to_hex(digest, sizeof(digest));
	return ok;
}

// ---- session lease: one server owns a logged-in account at a time --------

// A timestamp read followed by a rename is not an ownership claim: two
// processes can both see an absent/stale lease, and a paused old process can
// resume after its TTL and overwrite the new owner's snapshot. Keep an OS
// exclusive handle for the ENTIRE session, including background save commits.
// A crash releases the handle; a live stalled process cannot be stolen from.
// The empty ownership file is never deleted/replaced (avoids inode/name races).
// This is local Windows/shared-runtime authority, not cross-host fencing.
static xr_map<xr_string, HANDLE> s_cluster_ownership;

static xr_string cluster_login_key(LPCSTR login)
{
	xr_string key = login; to_lower(key); return key;
}

static bool cluster_lease_holder(LPCSTR login, u32& port, u32& stamp, bool* uses_os_lock = nullptr)
{
    if (uses_os_lock) *uses_os_lock = false;
	string_path path; cluster_file("online", login, -1, path);
	xr_string line;
    if (!cluster_read_line(path, line)) return false;
    char format[16] = {};
    const int fields = sscanf(line.c_str(), "%u %u %15s", &port, &stamp, format);
    if (uses_os_lock) *uses_os_lock = fields == 3 && !strcmp(format, "oslock1");
    return fields >= 2;
}

// durable for the claim at login; the renewals every 10 s are heartbeats.
static bool cluster_lease_write(LPCSTR login, bool durable = true)
{
	if (s_cluster_ownership.find(cluster_login_key(login)) == s_cluster_ownership.end()) return false;
	string_path path; cluster_file("online", login, -1, path);
	string64 line; xr_sprintf(line, "%u %u oslock1", cluster_port(), cluster_now());
	return cluster_write_line(path, line, durable);
}

// Removes the lease only while it is still ours: the target server may have
// taken it over already.
static void cluster_lease_release(LPCSTR login)
{
	const auto owned = s_cluster_ownership.find(cluster_login_key(login));
	if (owned == s_cluster_ownership.end()) return; // Never remove another owner's lease.
	// Drain all ten slots of this account before releasing its OS lease.
	// Other accounts' pending disk writes do not belong to this handoff.
	character_commits_flush_account(login);
	u32 port = 0, stamp = 0;
	if (cluster_lease_holder(login, port, stamp) && port == cluster_port())
	{
		string_path path; cluster_file("online", login, -1, path);
		DeleteFileA(path);
	}
	CloseHandle(owned->second);
	s_cluster_ownership.erase(owned);
}

// Login on this server: refused while another live server still has the
// player; otherwise the lease becomes ours.
static bool cluster_claim_session(LPCSTR login, xr_string& error)
{
	const xr_string key = cluster_login_key(login);
	if (s_cluster_ownership.find(key) != s_cluster_ownership.end())
	{
		error = "This account is still owned by this location server";
		return false;
	}
	string_path ownership_path; cluster_file("ownership", login, -1, ownership_path);
	const HANDLE ownership = CreateFileA(ownership_path, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
		OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (ownership == INVALID_HANDLE_VALUE)
	{
		error = "This account is still owned by another location server, or its ownership file is unavailable";
		return false;
	}
    u32 port = 0, stamp = 0;
    bool uses_os_lock = false;
	const u32 now = cluster_now();
    // A marked owner always holds ownership_path exclusively. Having just
    // acquired it proves that process released/died; a stale heartbeat must
    // not strand a character after a whole-cluster crash. Legacy timestamp
    // owners retain their conservative TTL because they may not hold a lock.
	if (cluster_lease_holder(login, port, stamp, &uses_os_lock) && !uses_os_lock &&
        port != cluster_port() && u64(now) < u64(stamp) + cluster_lease_ttl_s)
	{
		string256 text;
		xr_sprintf(text, "This character is still on another location server; try again after its lease expires");
		error = text;
		CloseHandle(ownership);
		return false;
	}
	s_cluster_ownership[key] = ownership;
	if (!cluster_lease_write(login))
	{
		CloseHandle(ownership);
		s_cluster_ownership.erase(key);
		error = "Cannot commit account ownership; try again after storage is available";
		return false;
	}
	return true;
}

// ---- transfer ticket -------------------------------------------------------

static bool cluster_ticket_write(LPCSTR login, u8 slot, LPCSTR level)
{
	if (!cluster_secret()) return false;
	u8 nonce[16];
	if (!random_bytes(nonce, sizeof(nonce))) return false;
	xr_string lower = login; to_lower(lower);
	string512 body;
	xr_sprintf(body, "v1|%s|%u|%s|%u|%u|%s", lower.c_str(), slot, level, cluster_port(), cluster_now() + cluster_ticket_ttl_s,
		to_hex(nonce, sizeof(nonce)).c_str());
	xr_string signature;
	if (!hmac_sha256_hex(s_cluster_secret, body, signature)) return false;
	string_path path; cluster_file("ticket", login, slot, path);
	return cluster_write_line(path, (xr_string(body) + "|" + signature).c_str());
}

// Consumes the ticket (single use). Returns true for a valid ticket to this
// map; a forged, expired or foreign ticket is deleted and ignored.
static bool cluster_ticket_take(LPCSTR login, u8 slot, LPCSTR level, u32& source_port)
{
	string_path path; cluster_file("ticket", login, slot, path);
	xr_string line;
	if (!cluster_read_line(path, line)) return false;
	DeleteFileA(path);
	const size_t bar = line.rfind('|');
	if (bar == xr_string::npos || !cluster_secret()) return false;
	const xr_string body = line.substr(0, bar), signature = line.substr(bar + 1);
	xr_string expected;
	if (!hmac_sha256_hex(s_cluster_secret, body, expected) || !constant_time_equal(expected, signature)) return false;
	char version[8] = {}, who[64] = {}, target[64] = {};
	u32 ticket_slot = 0, expires = 0;
	if (sscanf(body.c_str(), "%7[^|]|%63[^|]|%u|%63[^|]|%u|%u|", version, who, &ticket_slot, target, &source_port, &expires) != 6)
		return false;
	xr_string lower = login; to_lower(lower);
	return !xr_strcmp(version, "v1") && lower == who && ticket_slot == slot && !xr_strcmp(target, level) && cluster_now() <= expires;
}

static LPCSTR cluster_current_level()
{
	if (!ai().get_game_graph() || !ai().get_level_graph()) return "";
	return *ai().game_graph().header().level(ai().level_graph().level_id()).name();
}

// The host a client is sent to (owner 2026-10-17: Radmin VPN, no white IP).
// A map the plan puts on this server's own host runs on this machine: the
// client keeps the address it reached this server with ("127.0.0.1" means
// "here" to client_cluster_transfer), never a public IP it may not reach.
static LPCSTR cluster_client_host(const xr_string& host)
{
	xr_string own;
	u32 own_port = 0;
	const LPCSTR current = cluster_current_level();
	if (current && current[0] && cluster_location(current, own, own_port) && own == host) return "127.0.0.1";
	return host.c_str();
}

// ---- NPC transit records (netcoop_transit.script) -------------------------

LPCSTR script_cluster_maps()
{
	static xr_string maps;
	maps.clear();
	string_path path;
	if (!cluster_config_path(path)) return "";
	CInifile ini(path, TRUE, TRUE, FALSE);
	if (!ini.section_exist("locations")) return "";
	CInifile::Sect& section = ini.r_section("locations");
	for (const auto& item : section.Data)
	{
		xr_string host; u32 port = 0;
		if (!cluster_location(*item.first, host, port) || port == cluster_port()) continue;
		if (!maps.empty()) maps += " ";
		maps += *item.first;
	}
	return maps.c_str();
}

static bool cluster_name_valid(LPCSTR name)
{
	if (!name || !name[0] || xr_strlen(name) > 63) return false;
	for (const char* c = name; *c; ++c)
		if (!isalnum((unsigned char)*c) && *c != '_') return false;
	return true;
}

#include "netcoop_transit_queue.inc"

// ---- server: login and leaving ---------------------------------------------

// finish_auth, after the password: the cluster lease, the ticket and a fresh
// character from disk (another server may have changed the file).
// Players online in the whole cluster (fresh status files of all servers).
static u32 cluster_total_players()
{
	string_path dir, mask; cluster_dir(dir);
	xr_sprintf(mask, "%sstatus_*.txt", dir);
	u32 total = 0;
	WIN32_FIND_DATAA found;
	HANDLE search = FindFirstFileA(mask, &found);
	if (search == INVALID_HANDLE_VALUE) return 0;
	do
	{
		string_path path; xr_sprintf(path, "%s%s", dir, found.cFileName);
		xr_string line; u32 stamp = 0, players = 0, capacity = 0;
		if (cluster_read_line(path, line) && sscanf(line.c_str(), "%u %u %u", &stamp, &players, &capacity) == 3 &&
			cluster_now() <= stamp + cluster_status_ttl_s)
			total += players;
	} while (FindNextFileA(search, &found));
	FindClose(search);
	return total;
}

bool world_store_admission_open(); // netcoop_world_store.inc

static bool cluster_on_login(xrClientData* CL, LPCSTR login, u8 slot, xr_string& error)
{
	if (!world_store_admission_open())
	{
		error = "The world is still being prepared; try again in a minute";
		return false;
	}
	// The master is the world's authority (owner 2026-10-12): without it
	// weather, emissions and the calendar would split between the maps.
	if (master_required() && (!master_ready() || !admission_ready()))
	{
		error = "The world master is unavailable; try again in a minute";
		return false;
	}
	// The whole Zone takes at most [cluster] max_players (default 512).
	if (cluster_config_present())
	{
		string_path config;
		FS.update_path(config, "$app_data_root$", "netcoop_cluster.ltx");
		CInifile ini(config, TRUE, TRUE, FALSE);
		const u32 cap = ini.line_exist("cluster", "max_players") ? ini.r_u32("cluster", "max_players") : 512;
		if (cap && cluster_total_players() >= cap)
		{
			string128 text; xr_sprintf(text, "The Zone is full (%u stalkers); try again later", cap);
			error = text;
			return false;
		}
	}
	if (!cluster_claim_session(login, error)) return false;
	character_commits_flush_account(login);
	xr_string prefix = login; to_lower(prefix); prefix += ":";
	for (auto it = s_characters.begin(); it != s_characters.end();)
		if (it->first.compare(0, prefix.size(), prefix) == 0) it = s_characters.erase(it); else ++it;
	u32 source = 0;
	if (slot && cluster_ticket_take(login, slot, cluster_current_level(), source))
		Msg("[Lost Zone][cluster] %s slot %u arrived from the server on port %u", login, slot, source);
	return true;
}

// A character saved on another map of the cluster plays there: the entry
// server sends the client on instead of moving the character to its own map.
static bool cluster_route(xrServer* server, LPCSTR login, u8 slot, xr_string& redirect, bool* starting = nullptr)
{
	Character* character = slot ? character_load(login, slot) : nullptr;
	if (!character || !character->initialized || (character->respawn && !character->lives_remaining) || !character->actor.B.count) return false;
	CSE_Abstract* entity = server->game->spawn_begin("actor");
	if (!entity) return false;
	NET_Packet packet = character->actor;
	u32 vertex = u32(-1);
	if (entity->Spawn_Read(packet))
		if (CSE_ALifeCreatureActor* actor = smart_cast<CSE_ALifeCreatureActor*>(entity)) vertex = actor->m_tGraphID;
	F_entity_Destroy(entity);
	if (!ai().get_game_graph() || !ai().game_graph().valid_vertex_id(vertex)) return false;
	const LPCSTR level = *ai().game_graph().header().level(ai().game_graph().vertex(vertex)->level_id()).name();
	if (!xr_strcmp(level, cluster_current_level())) return false;
	xr_string host; u32 port = 0;
	if (!cluster_location(level, host, port) || port == cluster_port()) return false;
	// Its map's server is down or full: play here (the arrival point of this map).
	if (cluster_target_problem(port)[0])
	{
		if (starting && strstr(cluster_target_problem(port), "offline") && cluster_on_demand(level))
		{
			cluster_wake(level);
			*starting = true;
			return false;
		}
		Msg("[Lost Zone][cluster] %s stays here: %s (%s)", login, cluster_target_problem(port), level);
		return false;
	}
	string256 text;
	xr_sprintf(text, "redirect|%s|%u|%s", cluster_client_host(host), port, level);
	redirect = text;
	return true;
}

// The redirected client disconnects by itself when it starts the new
// connection; a kick right away would reach it as a "kicked" dialog.
static void cluster_send_redirect(xrServer* server, xrClientData* CL, LPCSTR redirect)
{
	Msg("[Lost Zone][cluster] %s is sent to %s", CL->netcoop_login.size() ? CL->netcoop_login.c_str() : "?", redirect);
	send_auth_result(server, CL, false, role_none, redirect);
	s_cluster_redirected[CL->ID.value()] = real_time_ms();
}

bool server_client_leaving(xrClientData* CL)
{
	if (!CL) return false;
	if (!s_cluster_redirected.empty() && s_cluster_redirected.find(CL->ID.value()) != s_cluster_redirected.end()) return true;
	return !s_cluster_leaving.empty() && s_cluster_leaving.find(CL->ID.value()) != s_cluster_leaving.end();
}

static bool cluster_actor_leaving(u16 actor_id)
{
	for (const auto& entry : s_cluster_leaving)
		if (entry.second.actor == actor_id) return true;
	return false;
}

static void cluster_refuse(xrServer* server, xrClientData* CL, LPCSTR text)
{
	Msg("[Lost Zone][cluster] %s: %s", CL->netcoop_login.c_str(), text);
	if (CL->owner) script_send_to_actor(CL->owner->ID, "netcoop_transfer_refused", text);
}

static bool cluster_move(xrServer* server, xrClientData* CL, CLevelChanger* changer);
static void cluster_refuse(xrServer* server, xrClientData* CL, LPCSTR text);

// A passage the world master did not hand off: the player stays here, the
// ticket goes and the character is saved at its current place again.
static void cluster_departure_undo(xrServer* server, xrClientData* CL, u16 actor_id, LPCSTR reason)
{
	string_path ticket;
	cluster_file("ticket", CL->netcoop_login.c_str(), CL->netcoop_character_slot, ticket);
	DeleteFileA(ticket);
	s_cluster_leaving.erase(CL->ID.value());
	character_save_actor(actor_id, nullptr, true);
	Msg("! [Lost Zone][cluster] %s stays: %s", CL->netcoop_login.c_str(), reason);
	cluster_refuse(server, CL, reason);
}


// M_CHANGE_LEVEL from a remote player: the level changer dialog's "go".
void server_on_change_level(xrServer* server, xrClientData* CL, NET_Packet& P)
{
	if (!CL || !CL->owner || !CL->netcoop_login.size() || server_client_leaving(CL)) return;
	if (P.r_elapsed() < sizeof(GameGraph::_GRAPH_ID) + sizeof(u32)) return;
	GameGraph::_GRAPH_ID game_vertex;
	u32 level_vertex;
	P.r(&game_vertex, sizeof(game_vertex));
	P.r(&level_vertex, sizeof(level_vertex));
	CActor* actor = smart_cast<CActor*>(Level().Objects.net_Find(CL->owner->ID));
	Msg("[Lost Zone][passage] %s asks to go through vertex %u", CL->netcoop_login.c_str(), game_vertex);
	if (!actor || !actor->g_Alive()) return cluster_refuse(server, CL, "the character is not alive here");
	// In a car the whole car goes through (netcoop_vehicles.inc, doc 100).
	if (actor->netcoop_seated()) return cluster_refuse(server, CL, "in a car the driver takes everybody through");
	// The client names the changer; position and destination come from the
	// server's own copy of it.
	CLevelChanger* changer = nullptr;
	for (CLevelChanger* candidate : g_lchangers)
	{
		if (candidate->next_game_vertex() != game_vertex || candidate->next_level_vertex() != level_vertex) continue;
		// The bounding sphere plus 10 m admitted requests outside a portal.
		// Use the same actual CFORM contact as the native invitation trigger.
		if (candidate->feel_touch_contact(actor)) { changer = candidate; break; }
	}
	if (!changer) return cluster_refuse(server, CL, "not inside this level changer");
	cluster_move(server, CL, changer);
}

// The player goes through the changer to the server of its target map.
static bool cluster_move(xrServer* server, xrClientData* CL, CLevelChanger* changer)
{
	if (!changer->IsLevelChangerEnabled()) return cluster_refuse(server, CL, "this passage is closed"), false;
	const GameGraph::_GRAPH_ID game_vertex = changer->next_game_vertex();
	const u32 level_vertex = changer->next_level_vertex();
	if (!ai().game_graph().valid_vertex_id(game_vertex)) return false;
	const GameGraph::CVertex* vertex = ai().game_graph().vertex(game_vertex);
	const LPCSTR level = *ai().game_graph().header().level(vertex->level_id()).name();
	if (!xr_strcmp(level, cluster_current_level())) return cluster_refuse(server, CL, "the passage leads to this map"), false;
	xr_string host; u32 port = 0;
	if (!cluster_location(level, host, port))
		return cluster_refuse(server, CL, "no server runs that map yet"), false;
	if (port == cluster_port()) return cluster_refuse(server, CL, "cluster config points the map at this server"), false;
	if (LPCSTR problem = cluster_target_problem(port))
		if (problem[0])
		{
			if (strstr(problem, "offline") && cluster_on_demand(level))
			{
				cluster_wake(level);
				return cluster_refuse(server, CL, "the server of that map is starting"), false;
			}
			return cluster_refuse(server, CL, problem), false;
		}
	const u16 actor_id = CL->owner->ID;
	if (s_character_restore.find(actor_id) != s_character_restore.end())
		return cluster_refuse(server, CL, "the character is still loading"), false;

	// Prepare the ticket before changing the authoritative character file.
	// A ticket write failure must leave the player and saved destination here.
	if (!cluster_ticket_write(CL->netcoop_login.c_str(), CL->netcoop_character_slot, level))
		return cluster_refuse(server, CL, "the transfer ticket could not be saved"), false;

	// Capture the wallet before freezing. Disconnect/periodic saves of a
	// frozen source must never overwrite money already spent at the target.
	store_money(CL);
	if (!accounts_save())
	{
		string_path ticket;
		cluster_file("ticket", CL->netcoop_login.c_str(), CL->netcoop_character_slot, ticket);
		DeleteFileA(ticket);
		return cluster_refuse(server, CL, "the account wallet could not be saved"), false;
	}
	// The frozen player sends nothing more that the server would apply.
	ClusterLeaving& leaving = s_cluster_leaving[CL->ID.value()];
	leaving.actor = actor_id; leaving.since = real_time_ms(); leaving.level = level;
	CharacterDestination destination;
	destination.game_vertex = game_vertex; destination.level_vertex = level_vertex;
	destination.position = changer->next_position(); destination.angles = changer->next_angles();
	if (!character_save_actor(actor_id, &destination))
	{
		string_path ticket;
		cluster_file("ticket", CL->netcoop_login.c_str(), CL->netcoop_character_slot, ticket);
		DeleteFileA(ticket); // prepared ticket has no committed destination
		s_cluster_leaving.erase(CL->ID.value());
		return cluster_refuse(server, CL, "the character could not be saved"), false;
	}
	// M2b: the world master freezes the character for the target location
	// once its last save is durable; the redirect waits for that ticket.
	if (admission_active() && admission_admitted(CL->netcoop_login.c_str(), CL->netcoop_character_slot))
	{
		const u64 ticket = admission_depart(CL->netcoop_login.c_str(), CL->netcoop_character_slot, level);
		if (!ticket)
		{
			cluster_departure_undo(server, CL, actor_id, "the world master is unavailable for this passage");
			return false;
		}
		leaving.departure = ticket; leaving.host = host; leaving.port = port;
		Msg("[Lost Zone][cluster] %s leaves for %s: waiting for the world master's handoff", CL->netcoop_login.c_str(), level);
		return true;
	}
	// From here on this server never saves the character again.
	s_actor_character.erase(actor_id);
	cluster_lease_release(CL->netcoop_login.c_str());
	string256 data;
	xr_sprintf(data, "%s|%u|%s", cluster_client_host(host), port, level);
	script_send_to_actor(actor_id, "netcoop_transfer", data);
	Msg("[Lost Zone][cluster] %s leaves for %s (%s:%u)", CL->netcoop_login.c_str(), level, host.c_str(), port);
	return true;
}

// -netcoop_cluster_selftest: headless bots (nbot_*) go through the first
// open changer to another cluster map 20 s after they appear, again and
// again: a soak test of the whole handoff with real servers and clients.
static bool cluster_selftest() { return strstr(Core.Params, "-netcoop_cluster_selftest") != nullptr; }
static xr_map<u16, u32> s_selftest_seen; // bot Actor -> first seen

struct ClusterSelftest
{
	xr_vector<std::pair<xrClientData*, CLevelChanger*>>* out;
	void operator()(IClient* client) const
	{
		xrClientData* CL = static_cast<xrClientData*>(client);
		if (!CL || CL->flags.bLocal || !CL->owner || !CL->netcoop_login.size() || strncmp(CL->netcoop_login.c_str(), "nbot_", 5) ||
			server_client_leaving(CL)) return;
		const u32 now = real_time_ms();
		auto seen = s_selftest_seen.find(CL->owner->ID);
		if (seen == s_selftest_seen.end()) { s_selftest_seen[CL->owner->ID] = now; return; }
		if (now - seen->second < 20000) return;
		seen->second = now; // one attempt per 20 s
		for (CLevelChanger* changer : g_lchangers)
		{
			if (!changer->IsLevelChangerEnabled() || !ai().game_graph().valid_vertex_id(changer->next_game_vertex())) continue;
			const LPCSTR level = *ai().game_graph().header().level(ai().game_graph().vertex(changer->next_game_vertex())->level_id()).name();
			xr_string host; u32 port = 0;
			if (xr_strcmp(level, cluster_current_level()) && cluster_location(level, host, port) && port != cluster_port())
			{
				out->push_back(std::make_pair(CL, changer));
				return;
			}
		}
	}
};

struct ClusterDisconnectLeaving
{
	xr_vector<xrClientData*>* out;
	void operator()(IClient* client) const
	{
		xrClientData* CL = static_cast<xrClientData*>(client);
		auto it = s_cluster_leaving.find(CL->ID.value());
		if (it != s_cluster_leaving.end() && !it->second.departure && real_time_ms() - it->second.since >= cluster_leave_ms)
		{
			it->second.since = real_time_ms(); // once more later if it is still here
			out->push_back(CL);
		}
		auto sent = s_cluster_redirected.find(CL->ID.value());
		if (sent != s_cluster_redirected.end() && real_time_ms() - sent->second >= cluster_leave_ms)
		{
			s_cluster_redirected.erase(sent);
			out->push_back(CL);
		}
	}
};

// Each lease write is a synced file replace (a few ms). All players at once
// every 10 s took 128-player servers to 0.1-0.4 s frames (2026-10-06): the
// leases are refreshed a few per call, each about every 10 s (TTL 30 s).
static xr_map<xr_string, u32> s_cluster_lease_written;
struct ClusterHeartbeat
{
	u32 now;
	u32* budget;
	void operator()(IClient* client) const
	{
		xrClientData* CL = static_cast<xrClientData*>(client);
		if (!CL || CL->flags.bLocal || !CL->owner || !CL->netcoop_login.size() || server_client_leaving(CL)) return;
		u32& last = s_cluster_lease_written[cluster_login_key(CL->netcoop_login.c_str())];
		if ((last && now - last < 10000) || !*budget) return;
		--*budget;
		last = now;
		cluster_lease_write(CL->netcoop_login.c_str(), false);
	}
};

// ---- one calendar for the cluster ----------------------------------------
// Every server publishes its game time; each one follows the most advanced.
// A server that is behind (it was restarted, or its map was down) runs its
// clock faster until it has caught up: the world clock forbids jumps, and a
// faster clock keeps ALife, weather and events continuous. No server is ever
// slowed down, so the cluster time only moves forward.
static u32 s_cluster_clock_check = 0;
static float s_cluster_clock_factor = 0.f;

static u64 cluster_unix_ms()
{
	FILETIME ft; GetSystemTimeAsFileTime(&ft);
	const u64 ticks = (u64(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	return ticks / 10000 - 11644473600000ull;
}

static void cluster_clock_update(bool observed)
{
	if (!ai().get_alife()) return;
	CALifeTimeManager& time = const_cast<CALifeSimulator*>(ai().get_alife())->time_manager();
	// With the world master its calendar is the target (owner 2026-10-12):
	// a server behind it runs faster, one ahead slows down; never a jump.
	double master_ms = 0, master_scale = 0;
	if (master_clock(master_ms, master_scale))
	{
		const float normal = float(master_scale);
		double behind = master_ms - double(time.game_time());
		// More than a game minute behind: take the master's time at once
		// (owner 2026-10-19: hours and weather differed between maps and after
		// a reconnect while the clock caught up slowly). Never backwards.
		if (behind > 60000.0 && behind < 30.0 * 86400000.0 && time.netcoop_catch_up(u64(behind)))
		{
			if (g_pGamePersistent && g_pGamePersistent->pEnvironment) g_pGamePersistent->Environment().ChangeGameTime(float(fmod(behind / 1000.0, 86400.0)));  // the time of day only: whole days do not move the sun
			Msg("[Lost Zone][master] calendar caught up %.0f s with the master", behind / 1000.0);
			behind = master_ms - double(time.game_time());
		}
		float factor = normal;
		if (behind > 2000.0)
		{
			const double extra = observed ? double(normal) * 0.25 : 900.0 - double(normal);
			factor = normal + float(_max(0.0, _min(behind / 30000.0, extra)));
		}
		else if (behind < -2000.0) // ahead: slower in proportion, never below half speed
			factor = _max(normal * (observed ? 0.8f : 0.5f), normal + float(behind / 30000.0));
		if (_abs(factor - s_cluster_clock_factor) > normal * 0.01f)
		{
			Msg("[Lost Zone][master] calendar %.0f s %s the master: time factor %.2f", _abs(behind) / 1000.0,
				behind >= 0 ? "behind" : "ahead of", factor);
			time.set_time_factor(factor);
			s_cluster_clock_factor = factor;
		}
		return;
	}
	string_path config;
	FS.update_path(config, "$app_data_root$", "netcoop_cluster.ltx");
	if (GetFileAttributesA(config) == INVALID_FILE_ATTRIBUTES) return; // single server
	const float normal = time.normal_time_factor();
	if (!(normal > 0.f)) return;
	const u64 now = cluster_unix_ms(), own = time.game_time();
	string_path dir, file; cluster_dir(dir);
	xr_sprintf(file, "%sclock_%u.txt", dir, cluster_port());
	string128 line; xr_sprintf(line, "%llu %llu %f", now, own, normal);
	cluster_write_line(file, line, false);
	// The most advanced fresh clock, projected to this moment.
	double target = double(own);
	string_path mask; xr_sprintf(mask, "%sclock_*.txt", dir);
	WIN32_FIND_DATAA found;
	HANDLE search = FindFirstFileA(mask, &found);
	if (search != INVALID_HANDLE_VALUE)
	{
		do
		{
			string_path path; xr_sprintf(path, "%s%s", dir, found.cFileName);
			xr_string text; unsigned long long stamp = 0, game = 0; float factor = 0.f;
			if (!cluster_read_line(path, text) || sscanf(text.c_str(), "%llu %llu %f", &stamp, &game, &factor) != 3) continue;
			if (stamp > now || now - stamp > 30000 || !(factor > 0.f) || factor > 1000.f) continue;
			target = _max(target, double(game) + double(now - stamp) * factor);
		} while (FindNextFileA(search, &found));
		FindClose(search);
	}
	// Behind by more than 2 game seconds. With nobody on this server it
	// catches up within about half a minute (up to the world clock's maximum
	// scale): nobody sees it, and players arriving from another map find the
	// same time of day there. With players here the sky must not race to the
	// evening (owner 2026-10-09): at most a quarter faster than normal.
	const double behind = target - double(own);
	float factor = normal;
	if (behind > 2000.0)
	{
		const double extra = observed ? double(normal) * 0.25 : 900.0 - double(normal); // the world clock allows up to 1000
		factor = normal + float(_max(0.0, _min(behind / 30000.0, extra)));
	}
	if (_abs(factor - s_cluster_clock_factor) > normal * 0.01f)
	{
		if (factor != normal || s_cluster_clock_factor != 0.f)
			Msg("[Lost Zone][cluster] calendar %.0f s behind the cluster: time factor %.2f", behind / 1000.0, factor);
		time.set_time_factor(factor);
		s_cluster_clock_factor = factor;
	}
}

// server_frame_update: leases of everyone here every 10 s; players that got
// their redirect are disconnected after a short grace for the message.
bool world_store_save_now(LPCSTR reason); // netcoop_world_store.inc
static u32 s_cluster_idle_since = 0;
static bool s_cluster_quitting = false;
bool server_stopping() { return s_cluster_quitting; }

struct ClusterCountOnline
{
	u32* count;
	void operator()(IClient* client) const
	{
		xrClientData* CL = static_cast<xrClientData*>(client);
		if (CL && !CL->flags.bLocal) ++*count; // authentication/loading connections must prevent idle exit too
	}
};

static bool cluster_status_remove()
{
	string64 key; xr_sprintf(key,"%u",cluster_port());
	string_path path; cluster_file("status",key,-1,path);
	if(DeleteFileA(path) || GetLastError()==ERROR_FILE_NOT_FOUND) return true;
	Msg("! [diag][host] cannot withdraw status before saved stop: Win32=%u",GetLastError());
	return false;
}

// Publish a complete PID receipt only after its write/flush/close succeeded.
// A partial receipt must never tell the host that a running process slept.
static bool cluster_idle_receipt(LPCSTR path)
{
	string_path temporary; xr_sprintf(temporary,"%s.tmp.%u",path,GetCurrentProcessId());
	string64 pid; xr_sprintf(pid,"%u",GetCurrentProcessId());
	const DWORD size=DWORD(xr_strlen(pid));
	HANDLE file=CreateFileA(temporary,GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
	if(file==INVALID_HANDLE_VALUE) return false;
	DWORD written=0;
	const bool complete=WriteFile(file,pid,size,&written,nullptr) && written==size;
	const bool flushed=complete && FlushFileBuffers(file);
	const bool closed=CloseHandle(file)!=FALSE;
	if(!flushed || !closed || !MoveFileExA(temporary,path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
	{
		DeleteFileA(temporary);
		return false;
	}
	return true;
}

// -netcoop_idle_exit=<seconds>: an on-demand server saves its world and
// exits after that long without players (the watchdog starts it again).
static void cluster_idle_exit(xrServer* server, u32 now)
{
	static bool retrying=false;
	static u32 last_attempt=0;
	LPCSTR option = strstr(Core.Params, "-netcoop_idle_exit=");
	if (!option || s_cluster_quitting) return;
	const u32 limit = u32(atoi(option + xr_strlen("-netcoop_idle_exit="))) * 1000;
	u32 players = 0;
	ClusterCountOnline count = {&players};
	server->ForEachClientDo(count);
	if (players || !world_store_admission_open()) { s_cluster_idle_since = now; retrying=false; return; }
	if (!s_cluster_idle_since) s_cluster_idle_since = now;
	if (!limit || now - s_cluster_idle_since < limit) return;
	if (retrying && u32(now-last_attempt)<60000) return;
	last_attempt=now;retrying=true;
	if (!world_store_save_now("idle exit")) return; // all failed stages retry after a minute
	// The native host distinguishes a saved cold sleep from a deliberate
	// stop. Only this matching PID may leave its map armed for demand wakeup.
	string64 key; xr_sprintf(key,"%u",cluster_port());
	string_path path; cluster_file("idle_exit",key,-1,path);
	if(!cluster_idle_receipt(path)) return;
	if(!cluster_status_remove()) { DeleteFileA(path); return; } // no cold-exit receipt before a real quit
	s_cluster_quitting = true;
	Msg("[Lost Zone][cluster] no players for %u s: world saved, server exits", limit / 1000);
	FlushLog();
	Console->Execute("quit");
}

// -netcoop_hibernate=<seconds> (owner's request 2026-10-06): a location
// without players stays up instead of exiting. After that long empty it
// saves its world, gives its physical memory back to the system (the
// working set goes to the page file) and runs about 10 frames a second.
// The first client that connects wakes it: no level load, only the pages
// that are touched come back. Its status file keeps it a live target.
static bool s_cluster_hibernating = false;
static u32 s_cluster_empty_since = 0, s_cluster_trimmed = 0;

struct ClusterCountConnected
{
	u32* count;
	void operator()(IClient* client) const
	{
		if (client && !client->flags.bLocal) ++*count; // joining players count too
	}
};

struct ClusterSaveForHostStop
{
	bool ok = true;
	void operator()(IClient* client)
	{
		xrClientData* CL = static_cast<xrClientData*>(client);
		if (!CL || CL->flags.bLocal) return;
		// A handoff already owns its durable destination save. Never replace it.
		if (s_cluster_leaving.find(CL->ID.value()) != s_cluster_leaving.end()) return;
		if (!CL->owner) { ok = false; return; }
		store_money(CL);
		if (!character_save_actor(CL->owner->ID, nullptr, false)) ok = false;
	}
};

// Local hoster IPC, not a client command. A request names this process so a
// stale stop file cannot terminate its replacement after a restart.
static void cluster_host_stop(xrServer* server, u32 now)
{
	static u32 checked = 0;
	if (s_cluster_quitting || now - checked < 1000) return;
	checked = now;
	string64 key; xr_sprintf(key, "%u", cluster_port());
	string_path path; cluster_file("host_stop", key, -1, path);
	xr_string request;
	if (!cluster_read_line(path, request)) return;
	string64 expected; xr_sprintf(expected, "stop|%u", GetCurrentProcessId());
	if (request != expected || !world_store_admission_open()) return;
	ClusterSaveForHostStop saves;
	server->ForEachClientDo(saves);
	if (!saves.ok) return; // incomplete character restore/save is retried
	character_commits_flush();
	if (!accounts_save()) return;
	if (!world_store_save_now("hoster stop")) return;
	if (!cluster_status_remove()) return;
	s_cluster_quitting = true;
	DeleteFileA(path);
	Msg("[Lost Zone][cluster] hoster requested stop: characters and world saved");
	FlushLog();
	Console->Execute("quit");
}

static void cluster_hibernate(xrServer* server, u32 now)
{
	static bool retrying=false;
	static u32 last_attempt=0;
	LPCSTR option = strstr(Core.Params, "-netcoop_hibernate=");
	if (!option || s_cluster_quitting) return;
	const u32 after = u32(atoi(option + xr_strlen("-netcoop_hibernate="))) * 1000;
	u32 clients = 0;
	ClusterCountConnected count = {&clients};
	server->ForEachClientDo(count);
	if (clients || !world_store_admission_open())
	{
		if (s_cluster_hibernating)
		{
			s_cluster_hibernating = false;
			Msg("[Lost Zone][cluster] a player is coming: the server wakes up");
		}
		s_cluster_empty_since = now;
		retrying=false;
		return;
	}
	if (!s_cluster_empty_since) s_cluster_empty_since = now;
	if (!s_cluster_hibernating)
	{
		if (!after || now - s_cluster_empty_since < after) return;
		if (retrying && u32(now-last_attempt)<60000) return;
		last_attempt=now;retrying=true;
		if (!world_store_save_now("hibernate")) return;
		retrying=false;
		s_cluster_hibernating = true;
		s_cluster_trimmed = 0;
		Msg("[Lost Zone][cluster] no players for %u s: world saved, the server hibernates", after / 1000);
	}
	// Trim at once and then every minute (ALife touches some pages again).
	if (!s_cluster_trimmed || now - s_cluster_trimmed >= 60000)
	{
		s_cluster_trimmed = now;
		SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1));
	}
	const u32 waiting=real_time_ms();
	{ProfileScope idle(prof_idle_wait);Sleep(100);}
	metric_idle_wait(u32(real_time_ms()-waiting));
}

static void master_window_update(xrServer* server, u32 now); // netcoop_console.inc

static void cluster_update(xrServer* server)
{
	const u32 now = real_time_ms();
	if (cluster_config_present()) master_window_update(server, now);
	cluster_host_stop(server, now);
	if (s_cluster_quitting) return;
	cluster_idle_exit(server, now);
	if (s_cluster_quitting) return; // never re-advertise a process that is exiting
	cluster_hibernate(server, now);
	if (now - s_cluster_clock_check >= 5000)
	{
		s_cluster_clock_check = now;
		u32 players = 0;
		ClusterCountOnline count = {&players};
		server->ForEachClientDo(count);
		cluster_clock_update(players > 0);
	}
	if (now - s_cluster_status >= 1000)
	{
		s_cluster_status = now;
		if (cluster_config_present()) cluster_status_write(server);
		if (s_cluster_lease_written.size() > 1024) s_cluster_lease_written.clear(); // logins that left
	}
	if (now - s_cluster_heartbeat >= 250)
	{
		s_cluster_heartbeat = now;
		u32 budget = 4;
		ClusterHeartbeat heartbeat = {now, &budget};
		server->ForEachClientDo(heartbeat);
	}
	if (cluster_selftest())
	{
		xr_vector<std::pair<xrClientData*, CLevelChanger*>> moves;
		ClusterSelftest test = {&moves};
		server->ForEachClientDo(test);
		for (const auto& move : moves) cluster_move(server, move.first, move.second);
	}
	if (s_cluster_leaving.empty() && s_cluster_redirected.empty()) return;
	for (auto it = s_cluster_redirected.begin(); it != s_cluster_redirected.end();)
		if (now - it->second > 60000) it = s_cluster_redirected.erase(it); else ++it; // gone already
	xr_vector<xrClientData*> gone;
	ClusterDisconnectLeaving disconnect = {&gone};
	server->ForEachClientDo(disconnect); // the client list is not changed while it is walked
	for (xrClientData* CL : gone) server->DisconnectClient(CL, "@Moved to another location");
}

// ---- client ----------------------------------------------------------------

struct ClientTransferRetry
{
	xr_string host, level;
	u32 port = 0, attempts = 0;
	u64 started_ms = 0, retry_at_ms = 0;
	bool active = false;
};
static ClientTransferRetry s_client_transfer_retry;

static void client_cluster_transfer_succeeded()
{
	s_client_transfer_retry = ClientTransferRetry();
}

void client_cluster_transfer_cancel()
{
	s_client_transfer_retry = ClientTransferRetry();
}

static bool client_transfer_reason_transient(const xr_string& low)
{
	if (low.empty()) return true;
	static const char* const phrases[] = {
		"connection unavailable",
		"connection to the server was lost",
		"still being prepared",
		"synchronizing",
		"world master is unavailable",
		"world master did not answer",
		"world master could not",
		"in transit",
		"unfinished save",
		"still on another location",
		"still owned by",
		"starting",
		"not ready",
		"try again"
	};
	for (const char* phrase : phrases)
		if (low.find(phrase) != xr_string::npos) return true;
	return false;
}

bool client_cluster_transfer_schedule_retry(LPCSTR reason)
{
	if (!s_client_transfer_retry.active || g_dedicated_server) return false;
	xr_string low = reason ? reason : "";
	to_lower(low);
	// Source server's own grace kick while client switches to target: ignore cleanly.
	if (low.find("moved to another location") != xr_string::npos) return true;
	if (!client_transfer_reason_transient(low))
	{
		s_client_transfer_retry = ClientTransferRetry();
		return false;
	}
	// Already scheduled for this failure (e.g. auth reject followed by disconnect).
	if (s_client_transfer_retry.retry_at_ms != 0) return true;
	const u64 now = GetTickCount64();
	if (s_client_transfer_retry.attempts >= 15 || now - s_client_transfer_retry.started_ms >= 60000)
	{
		Msg("! [Lost Zone][cluster] gave up reconnecting to %s (%s:%u) after %u attempts: %s",
			s_client_transfer_retry.level.c_str(), s_client_transfer_retry.host.c_str(),
			s_client_transfer_retry.port, s_client_transfer_retry.attempts, reason ? reason : "");
		s_client_transfer_retry = ClientTransferRetry();
		return false;
	}
	++s_client_transfer_retry.attempts;
	s_client_transfer_retry.retry_at_ms = now + 3000;
	Msg("! [Lost Zone][cluster] target %s (%s:%u) not ready (%s); retrying in 3 s (%u/15)",
		s_client_transfer_retry.level.c_str(), s_client_transfer_retry.host.c_str(),
		s_client_transfer_retry.port, reason && reason[0] ? reason : "disconnected",
		s_client_transfer_retry.attempts);
	return true;
}

void client_cluster_retry_update()
{
	if (!s_client_transfer_retry.active || !s_client_transfer_retry.retry_at_ms || g_dedicated_server) return;
	if (GetTickCount64() < s_client_transfer_retry.retry_at_ms) return;
	s_client_transfer_retry.retry_at_ms = 0;
	xr_string name = client_connection_login();
	if (name.empty() || !login_valid(name.c_str())) name = "player";
	Msg("[Lost Zone][cluster] retrying %s at %s:%u (attempt %u/15)",
		s_client_transfer_retry.level.c_str(), s_client_transfer_retry.host.c_str(),
		s_client_transfer_retry.port, s_client_transfer_retry.attempts);
	string512 command;
	xr_sprintf(command, "start client(%s/name=%s/port=%u)",
		s_client_transfer_retry.host.c_str(), name.c_str(), s_client_transfer_retry.port);
	Console->Execute(command);
}

// "host|port|level" from the source server: reconnect with the same account
// and character. "start" disconnects the current level first.
static void client_cluster_transfer(LPCSTR data)
{
	char host[128] = {}, level[64] = {};
	u32 port = 0;
	if (sscanf(data, "%127[^|]|%u|%63s", host, &port, level) != 3 || !port || port > 65535) return;
	for (const char* c = host; *c; ++c)
		if (!isalnum((unsigned char)*c) && *c != '.' && *c != '-' && *c != '_') return;
	// The plan names the maps of one machine by 127.0.0.1 (owner 2026-10-17:
	// players come in through the master's address): a player who reached
	// this server from outside goes to the same machine's address.
	if (!xr_strcmp(host, "127.0.0.1") || !xr_strcmp(host, "localhost") || !xr_strcmp(host, "0.0.0.0"))
	{
		char current[128] = {};
		if (g_pGameLevel && Level().m_caClientOptions.size())
			sscanf(Level().m_caClientOptions.c_str(), "%127[^/]", current);
		bool usable = current[0] && xr_strcmp(current, "localhost") && xr_strcmp(current, "127.0.0.1");
		for (const char* c = current; usable && *c; ++c)
			usable = isalnum((unsigned char)*c) || *c == '.' || *c == '-';
		if (usable)
			xr_strcpy(host, current);
	}
	s_client_transfer_retry.host = host;
	s_client_transfer_retry.level = level;
	s_client_transfer_retry.port = port;
	s_client_transfer_retry.attempts = 0;
	s_client_transfer_retry.started_ms = GetTickCount64();
	s_client_transfer_retry.retry_at_ms = 0;
	s_client_transfer_retry.active = true;
	xr_string name = client_connection_login();
	if (name.empty() || !login_valid(name.c_str())) name = "player";
	Msg("[Lost Zone][cluster] moving to %s at %s:%u", level, host, port);
	string512 command;
	xr_sprintf(command, "start client(%s/name=%s/port=%u)", host, name.c_str(), port);
	Console->Execute(command);
}

static LPCSTR lz_depart(u16 actor_id, LPCSTR target_level, LPCSTR sleeper)
{
	if (!enabled() || pure_client() || !g_pGameLevel || !Level().Server || !target_level || !target_level[0])
		return "unavailable";
	xrServer* server = Level().Server;
	struct FindAdminActor {
		u16 id;
		bool operator()(IClient* C) const {
			xrClientData* d = static_cast<xrClientData*>(C);
			return d && d->owner && d->owner->ID == id;
		}
	};
	FindAdminActor find{actor_id};
	xrClientData* CL = static_cast<xrClientData*>(server->FindClient(find));
	if (!CL || (sleeper ? (!CL->netcoop_login.size() || xr_strcmp(sleeper,CL->netcoop_login.c_str()) || lz_status(actor_id)!=2) : CL->netcoop_role != role_admin) || !CL->owner || !CL->netcoop_login.size() || server_client_leaving(CL))
		return "admin actor unavailable";
	CActor* actor = smart_cast<CActor*>(Level().Objects.net_Find(actor_id));
	if (!actor || !actor->g_Alive())
		return "character is not alive";
	if (actor->netcoop_seated())
		return "exit vehicle first";
	if (!xr_strcmp(target_level, cluster_current_level()))
		return "already on this map";
	xr_string host; u32 port = 0;
	if (!cluster_location(target_level, host, port))
		return "no server runs that map yet";
	if (port == cluster_port())
		return "cluster config points the map at this server";
	if (LPCSTR problem = cluster_target_problem(port))
		if (problem[0])
		{
			if (strstr(problem, "offline") && cluster_on_demand(target_level))
			{
				cluster_wake(target_level);
				return "the server of that map is starting";
			}
			return problem;
		}
	if (s_character_restore.find(actor_id) != s_character_restore.end())
		return "the character is still loading";

	// Resolve a valid destination graph vertex on target_level.
	GameGraph::_GRAPH_ID game_vertex = GameGraph::_GRAPH_ID(-1);
	u32 level_vertex = u32(-1);
	Fvector dest_pos = Fvector().set(0.f, 0.f, 0.f);
	if (ai().get_game_graph())
	{
		const auto& gg = ai().game_graph();
		const u32 count = gg.header().vertex_count();
		for (u32 i = 0; i < count; ++i)
		{
			const GameGraph::CVertex* v = gg.vertex(GameGraph::_GRAPH_ID(i));
			if (!v) continue;
			LPCSTR lname = *gg.header().level(v->level_id()).name();
			if (lname && !xr_strcmp(lname, target_level))
			{
				game_vertex = GameGraph::_GRAPH_ID(i);
				level_vertex = v->level_vertex_id();
				dest_pos = v->level_point();
				break;
			}
		}
	}
	if (game_vertex == GameGraph::_GRAPH_ID(-1))
		return "unknown map in game graph";

	if (!cluster_ticket_write(CL->netcoop_login.c_str(), CL->netcoop_character_slot, target_level))
		return "the transfer ticket could not be saved";

	store_money(CL);
	if (!accounts_save())
	{
		string_path ticket;
		cluster_file("ticket", CL->netcoop_login.c_str(), CL->netcoop_character_slot, ticket);
		DeleteFileA(ticket);
		return "the account wallet could not be saved";
	}
	ClusterLeaving& leaving = s_cluster_leaving[CL->ID.value()];
	leaving.actor = actor_id; leaving.since = real_time_ms(); leaving.level = target_level;
	CharacterDestination destination;
	destination.game_vertex = game_vertex; destination.level_vertex = level_vertex;
	destination.position = dest_pos; destination.angles.set(0.f, 0.f, 0.f);
	if (!character_save_actor(actor_id, &destination))
	{
		string_path ticket;
		cluster_file("ticket", CL->netcoop_login.c_str(), CL->netcoop_character_slot, ticket);
		DeleteFileA(ticket);
		s_cluster_leaving.erase(CL->ID.value());
		return "the character could not be saved";
	}
	if (admission_active() && admission_admitted(CL->netcoop_login.c_str(), CL->netcoop_character_slot))
	{
		const u64 ticket = admission_depart(CL->netcoop_login.c_str(), CL->netcoop_character_slot, target_level);
		if (!ticket)
		{
			cluster_departure_undo(server, CL, actor_id, "the world master is unavailable for this passage");
			return "the world master is unavailable";
		}
		leaving.departure = ticket; leaving.host = host; leaving.port = port;
		Msg("[Lost Zone][admin-tp] %s -> %s: waiting for world master handoff", CL->netcoop_login.c_str(), target_level);
		return "ok";
	}
	s_actor_character.erase(actor_id);
	cluster_lease_release(CL->netcoop_login.c_str());
	string256 data;
	xr_sprintf(data, "%s|%u|%s", cluster_client_host(host), port, target_level);
	script_send_to_actor(actor_id, "netcoop_transfer", data);
	Msg("[Lost Zone][admin-tp] %s -> %s (%s:%u)", CL->netcoop_login.c_str(), target_level, host.c_str(), port);
	return "ok";
}

LPCSTR script_admin_change_level(u16 actor_id,LPCSTR target_level){
    return lz_depart(actor_id,target_level,nullptr);
}
