// Lost Zone: Non-blocking UDP auto-discovery for Radmin VPN (26.x.x.x), LAN and
// White-IP servers with custom ".lz" domain addresses (no raw IPs shown to players).
namespace netcoop
{
namespace
{
static const u16 kDiscoveryPort = 5449;
static SOCKET s_disc_srv_sock = INVALID_SOCKET;
static bool s_disc_srv_tried = false;
static SOCKET s_disc_cli_sock = INVALID_SOCKET;
static u32 s_disc_nonce = 1;
static u32 s_disc_sent_ms = 0;
static xr_string s_disc_results;
static xr_map<xr_string, xr_string> s_disc_by_endpoint;

static void disc_sanitize(xr_string& s, size_t max_len)
{
	xr_string out;
	out.reserve(_min(s.size(), max_len));
	for (size_t i = 0; i < s.size() && out.size() < max_len; ++i)
	{
		const unsigned char c = static_cast<unsigned char>(s[i]);
		if (c == '|' || c == '\r' || c == '\n' || c < 32) continue;
		out.push_back(char(c));
	}
	s.swap(out);
}

static xr_string disc_param(LPCSTR prefix, LPCSTR fallback)
{
	if (Core.Params)
	{
		if (LPCSTR p = strstr(Core.Params, prefix))
		{
			p += xr_strlen(prefix);
			xr_string val;
			if (*p == '"')
			{
				++p;
				while (*p && *p != '"') val.push_back(*p++);
			}
			else
			{
				while (*p && *p != ' ' && *p != '\t') val.push_back(*p++);
			}
			disc_sanitize(val, 64);
			if (!val.empty()) return val;
		}
	}
	return xr_string(fallback);
}

static u16 disc_server_port()
{
	xr_string ps = disc_param("port=", "5446");
	int v = atoi(ps.c_str());
	return (v >= 1 && v <= 65535) ? u16(v) : u16(5446);
}

static void disc_send_probe(SOCKET sock, LPCSTR ip, LPCSTR payload, int len)
{
	sockaddr_in addr = {};
	addr.sin_family = AF_INET;
	addr.sin_port = htons(kDiscoveryPort);
	if (inet_pton(AF_INET, ip, &addr.sin_addr) == 1)
		sendto(sock, payload, len, 0, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
}
} // namespace

static void server_discovery_update(xrServer* server)
{
	if (!server || pure_client()) return;
	if (!s_disc_srv_tried)
	{
		s_disc_srv_tried = true;
		SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (sock != INVALID_SOCKET)
		{
			BOOL reuse = TRUE;
			setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
			u_long nonblock = 1;
			ioctlsocket(sock, FIONBIO, &nonblock);
			sockaddr_in bind_addr = {};
			bind_addr.sin_family = AF_INET;
			bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
			bind_addr.sin_port = htons(kDiscoveryPort);
			if (bind(sock, reinterpret_cast<const sockaddr*>(&bind_addr), sizeof(bind_addr)) == 0)
				s_disc_srv_sock = sock;
			else
				closesocket(sock);
		}
	}
	if (s_disc_srv_sock == INVALID_SOCKET) return;

	char buf[256];
	sockaddr_in from = {};
	int from_len = sizeof(from);
	for (int iter = 0; iter < 8; ++iter)
	{
		const int n = recvfrom(s_disc_srv_sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &from_len);
		if (n <= 0) break;
		buf[n] = 0;
		if (strncmp(buf, "LZ_DISCOVER_V1|", 15) != 0) continue;
		const u32 nonce = u32(strtoul(buf + 15, nullptr, 10));
		u32 players = 0;
		struct CountPlayers {
			xrServer* srv; u32* count;
			void operator()(IClient* c) const {
				auto* cl = static_cast<xrClientData*>(c);
				if (cl != srv->GetServerClient() && cl->flags.bConnected) ++(*count);
			}
		} counter = {server, &players};
		server->ForEachClientDo(counter);

		const xr_string srv_name = disc_param("-lz_server_name=", "Lost Zone");
		xr_string lz_domain = disc_param("-lz_domain=", "freemp.zone.lz");
        string_path root, file; cluster_dir(root); xr_sprintf(file,"%sworld.lz",root);
        FILE* fp=nullptr;
        if(!fopen_s(&fp,file,"rb") && fp){
            char addr[64]={};
            if(fgets(addr,sizeof(addr),fp)){
                addr[strcspn(addr,"\r\n")]=0;
                size_t len=strlen(addr);
                if(len>=11 && len<=42 && !strncmp(addr,"freemp.",7) && !strcmp(addr+len-3,".lz") &&
                   strspn(addr,"abcdefghijklmnopqrstuvwxyz0123456789-.")==len)lz_domain=addr;
            }
            fclose(fp);
        }
		u16 port = disc_server_port();
		// Cluster location servers (ports 1267..1420) advertise the World Master entry port (5446)
		// so players always discover and join ONE unified World via Master instead of individual maps.
		const bool is_cluster_loc = (port >= 1267 && port <= 1420);
		if (is_cluster_loc) port = 5446;
		xr_string map_name = is_cluster_loc
			? xr_string("world")
			: ((g_pGameLevel && Level().name().size()) ? xr_string(Level().name().c_str()) : xr_string("l01_escape"));
		disc_sanitize(map_name, 32);

		// Per-process hint for old worlds reporting zone.lz on several adapters.
        // Never used for authentication, routing or persistent world ownership.
        static const unsigned long long fallback_instance = [] {
            LARGE_INTEGER now = {};
            QueryPerformanceCounter(&now);
            return static_cast<unsigned long long>(now.QuadPart) ^ (static_cast<unsigned long long>(GetCurrentProcessId()) << 32);
        }();
        unsigned long long instance=fallback_instance;
        xr_sprintf(file,"%sworld.id",root);
        if(!fopen_s(&fp,file,"rb") && fp){
            unsigned long long world=0;
            if(fscanf(fp,"%llu",&world)==1 && world)instance=world;
            fclose(fp);
        }
        char reply[416];
		xr_sprintf(reply, "LZ_SERVER_V1|%u|%s|%s|%u|%u|64|%s|%016llx",
			nonce, srv_name.c_str(), lz_domain.c_str(), u32(port), players, map_name.c_str(), instance);
		sendto(s_disc_srv_sock, reply, int(xr_strlen(reply)), 0, reinterpret_cast<const sockaddr*>(&from), from_len);
	}
}

static std::future<std::string> directoryQuery;
static std::string directoryRows, mergedRows;
bool script_discover_start()
{
    directoryRows.clear();
    auto server=lzreg::host();
    if(!server.empty()&&!directoryQuery.valid()){
        try{directoryQuery=std::async(std::launch::async,[server]{
            std::string rows;lzreg::request(server,rows);return rows;
        });}catch(...){}
    }
	if (s_disc_cli_sock == INVALID_SOCKET)
	{
		SOCKET sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (sock == INVALID_SOCKET) return false;
		BOOL bcast = TRUE;
		setsockopt(sock, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&bcast), sizeof(bcast));
		u_long nonblock = 1;
		ioctlsocket(sock, FIONBIO, &nonblock);
		s_disc_cli_sock = sock;
	}
	s_disc_by_endpoint.clear();
	s_disc_results.clear();
	++s_disc_nonce;
	s_disc_sent_ms = real_time_ms();
	char probe[64];
	xr_sprintf(probe, "LZ_DISCOVER_V1|%u", s_disc_nonce);
	const int len = int(xr_strlen(probe));
	// Broadcast to LAN + active Radmin VPN adapter (255.255.255.255), Radmin 26/8 subnet, and localhost.
	disc_send_probe(s_disc_cli_sock, "255.255.255.255", probe, len);
	disc_send_probe(s_disc_cli_sock, "26.255.255.255", probe, len);
	disc_send_probe(s_disc_cli_sock, "127.0.0.1", probe, len);
	return true;
}

LPCSTR script_discover_poll()
{
	if(directoryQuery.valid() && directoryQuery.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try{directoryRows=directoryQuery.get();}catch(...){directoryRows.clear();}
    }
    if (s_disc_cli_sock == INVALID_SOCKET) return directoryRows.c_str();
	char buf[512];
	sockaddr_in from = {};
	int from_len = sizeof(from);
	bool changed = false;
	for (int iter = 0; iter < 16; ++iter)
	{
		const int n = recvfrom(s_disc_cli_sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &from_len);
		if (n <= 0) break;
		buf[n] = 0;
		if (strncmp(buf, "LZ_SERVER_V1|", 13) != 0) continue;
		char ip_str[64] = {};
		inet_ntop(AF_INET, &from.sin_addr, ip_str, sizeof(ip_str));
		// Parse: nonce|name|lz_addr|port|players|max_players|map
		xr_vector<xr_string> parts;
		const char* p = buf + 13;
		const char* start = p;
		while (true)
		{
			if (*p == '|' || *p == 0)
			{
				parts.push_back(xr_string(start, size_t(p - start)));
				if (*p == 0) break;
				start = p + 1;
			}
			++p;
		}
		if (parts.size() < 7) continue;
		const u32 ping = _min(u32(999), u32(real_time_ms() - s_disc_sent_ms));
		const char* net_kind = (strncmp(ip_str, "26.", 3) == 0) ? "radmin"
			: (strncmp(ip_str, "127.", 4) == 0 || strncmp(ip_str, "192.168.", 8) == 0 || strncmp(ip_str, "10.", 3) == 0) ? "local"
			: "white";
		char endpoint[96];
		xr_sprintf(endpoint, "%s:%s", ip_str, parts[3].c_str());
		char row[544];
		xr_sprintf(row, "%s|%s|%s|%s|%s|%u|%s|%s|%.16s",
			parts[1].c_str(), parts[2].c_str(), endpoint,
			parts[4].c_str(), parts[5].c_str(), ping, net_kind, parts[6].c_str(), parts.size()>7 ? parts[7].c_str() : "");
		s_disc_by_endpoint[endpoint] = row;
		changed = true;
	}
	if (changed)
	{
		s_disc_results.clear();
		for (const auto& kv : s_disc_by_endpoint)
		{
			if (!s_disc_results.empty()) s_disc_results.push_back('\n');
			s_disc_results.append(kv.second);
		}
	}
	if(directoryRows.empty())return s_disc_results.c_str();
    mergedRows=directoryRows+"\n"+s_disc_results.c_str();
    return mergedRows.c_str();
}
} // namespace netcoop
