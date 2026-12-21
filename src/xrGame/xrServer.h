#pragma once
// xrServer.h: interface for the xrServer class.
//
//////////////////////////////////////////////////////////////////////

#if !defined(AFX_XRSERVER_H__65728A25_16FC_4A7B_8CCE_D798CA5EC64E__INCLUDED_)
#define AFX_XRSERVER_H__65728A25_16FC_4A7B_8CCE_D798CA5EC64E__INCLUDED_
#pragma once

#include "../xrNetServer/net_server.h"
#include "game_sv_base.h"
#include "id_generator.h"
#include "world_entity_id.h"
#include "../xrEngine/mp_logging.h"
#include "secure_messaging.h"
#include "xrServer_updates_compressor.h"
#include "xrClientsPool.h"
#include "xrmessages.h"
#include <memory>

#ifdef DEBUG
//. #define SLOW_VERIFY_ENTITIES
#endif


class CSE_Abstract;
struct NetcoopChunkShadow;
namespace netcoop_world { class ReplicationIndex; }

const u32 NET_Latency = 50; // time in (ms)

// t-defs
typedef xr_hash_map<u16, CSE_Abstract*> xrS_entities;

class xrClientData : public IClient
{
public:
	CSE_Abstract* owner;
	BOOL net_Ready;
	BOOL net_Accepted;
	BOOL net_ConnectionDataRequested;

	bool gamma_snapshot_ready;
	xr_deque<ActorInputCommand> m_pending_inputs;
	u32 m_last_received_sequence;
	u32 m_last_processed_sequence;
	bool m_has_processed_input;
	bool m_pending_jump_edge;
	ActorInputCommand m_current_intent;
	u32 m_last_input_receive_time;

	BOOL net_PassUpdates;
	u32 net_LastMoveUpdateTime;

	game_PlayerState* ps;

	// NetAnomaly account bound to this connection (empty until login).
	shared_str netcoop_login;
	u8 netcoop_role;
	bool netcoop_admin_god; // connection-local; never saved with a character
	u8 netcoop_character_slot;
	shared_str netcoop_character_name;
	float netcoop_client_fps=0,netcoop_client_frame_ms=0,netcoop_client_p95_ms=0;
	u32 netcoop_client_performance_received=0;
    bool netcoop_client_perf_announced=false;

	struct
	{
		u8 m_maxPingWarnings;
		u32 m_dwLastMaxPingWarningTime;
	} m_ping_warn;

	secure_messaging::key_t m_secret_key;
	s32 m_last_key_sync_request_seed;

	xrClientData();
	void ClearInputState();
	virtual ~xrClientData();
	virtual void Clear();
};


// main
struct svs_respawn
{
	u32 timestamp;
	u16 phantom;
};

IC bool operator <(const svs_respawn& A, const svs_respawn& B) { return A.timestamp < B.timestamp; }

struct CheaterToKick
{
	shared_str reason;
	ClientID cheater_id;
};

typedef xr_vector<CheaterToKick> cheaters_t;

class xrServer : public IPureServer
{
private:
	xrS_entities entities;
	xr_multiset<svs_respawn> q_respawn;
	xr_vector<u16> conn_spawned_ids;
	cheaters_t m_cheaters;

	typedef server_updates_compressor::send_ready_updates_t::const_iterator update_iterator_t;
	update_iterator_t m_update_begin;
	update_iterator_t m_update_end;
	server_updates_compressor m_updator;

	void MakeUpdatePackets();
	void SendUpdatePacketsToAll();
	// Netcoop: per-client object updates by distance (area of interest).
	void SendUpdatesAOI();
	u32 m_aoi_tick = 0;
	// Diagnostic shadow only: no spawn, AI, ownership or packet filtering.
	std::unique_ptr<NetcoopChunkShadow> m_chunk_shadow;
	u64 m_chunk_shadow_last = 0;
	u64 m_chunk_shadow_log = 0;
	bool m_chunk_shadow_failed = false;
	std::unique_ptr<netcoop_world::ReplicationIndex> m_replication_index;
	u64 m_replication_index_log = 0;
	u32 m_last_updates_size;
	u32 m_last_update_time;

	struct DelayedPacket
	{
		ClientID SenderID;
		NET_Packet Packet;

		bool operator ==(const DelayedPacket& other)
		{
			return SenderID == other.SenderID;
		}
	};

	xrCriticalSection DelayedPackestCS;
	xr_deque<DelayedPacket> m_aDelayedPackets;
	void ProceedDelayedPackets();
	void AddDelayedPacket(NET_Packet& Packet, ClientID Sender);
	u32 OnDelayedMessage(NET_Packet& P, ClientID sender); // Non-Zero means broadcasting with "flags" as returned

	// NetAnomaly co-op: messages from remote clients arrive on the DirectPlay
	// thread. Their handlers spawn objects and call Lua, which must run on the
	// main thread with the rest of the simulation, so they are queued here and
	// handled in Update. Records in one flat buffer (u32 sender, u32 receive
	// time, u32 size, bytes): a queued NET_Packet copy is 16 KB, and with
	// many players the copies and their frees took whole seconds a frame.
	DWORD m_netcoop_main_thread;
	xrCriticalSection m_netcoop_packets_cs;
	xr_vector<u8> m_netcoop_packets;
	xr_vector<u8> m_netcoop_packets_work;
	void netcoop_process_packets();

	void SendUpdatesToAll();
	void _stdcall SendGameUpdateTo(IClient* client);
private:
	lostzone::world_id::NetEntitySlotPool m_net_id_pool;
	secure_messaging::seed_generator m_seed_generator;

protected:
	void Server_Client_Check(IClient* CL);
	void PerformCheckClientsForMaxPing();
	void SendSlotGenerationTo(ClientID target, CSE_Abstract* E);
	void SendSlotGenerationBroadcast(ClientID exclude, CSE_Abstract* E);
public:
	game_sv_GameState* game;

	void Export_game_type(IClient* CL);
	void Perform_game_export();
	BOOL PerformRP(CSE_Abstract* E);
	void PerformMigration(CSE_Abstract* E, xrClientData* from, xrClientData* to);

	IC void clear_ids()
	{
		m_net_id_pool.reset(m_net_id_pool.slot_limit());
	}

	// Online NetEntityId allocation with post-flush quarantine, generation fencing, and graceful exhaustion.
	// Returns INVALID_NET_ENTITY_ID (0xFFFF) without crashing if no slots are available.
	IC u16 try_allocate_net_id(
		ALife::WorldEntityId world_id = lostzone::world_id::INVALID_WORLD_ENTITY_ID,
		u16 preferred = lostzone::world_id::INVALID_NET_ENTITY_ID,
		u32* out_generation = nullptr)
	{
		return m_net_id_pool.try_allocate(world_id, preferred, out_generation);
	}

	IC bool bind_net_world_id(u16 net_id, ALife::WorldEntityId world_id)
	{
		return m_net_id_pool.bind_world_id(net_id, world_id);
	}

	IC bool net_pool_has_capacity_for(u32 needed) const
	{
		return m_net_id_pool.has_capacity_for(needed);
	}

	IC lostzone::world_id::NetPoolStats net_pool_stats() const
	{
		return m_net_id_pool.stats();
	}

	IC u32 net_slot_generation(u16 net_id) const
	{
		return m_net_id_pool.generation_of(net_id);
	}

	IC bool verify_event_generation(u16 net_id, u32 expected_generation)
	{
		return m_net_id_pool.verify_event_generation(net_id, expected_generation);
	}

	IC ALife::WorldEntityId net_to_world_id(u16 net_id) const
	{
		return m_net_id_pool.find_world_id(net_id);
	}

	IC u16 world_to_net_id(ALife::WorldEntityId world_id) const
	{
		return m_net_id_pool.find_net_id(world_id);
	}

	IC u16 PerformIDgen(u16 ID)
	{
		return m_net_id_pool.try_allocate(lostzone::world_id::INVALID_WORLD_ENTITY_ID, ID, nullptr);
	}

	IC void FreeID(u16 ID, u32 time)
	{
		m_net_id_pool.release(ID, time ? time : Device.TimerAsync());
	}

	void Perform_connect_spawn(CSE_Abstract* E, xrClientData* to, NET_Packet& P);
	void Perform_transfer(NET_Packet& PR, NET_Packet& PT, CSE_Abstract* what, CSE_Abstract* from, CSE_Abstract* to);
	void Perform_reject(CSE_Abstract* what, CSE_Abstract* from, int delta);
	void Perform_destroy(CSE_Abstract* tpSE_Abstract, u32 mode);

	CSE_Abstract* Process_spawn(NET_Packet& P, ClientID sender, BOOL bSpawnWithClientsMainEntityAsParent = FALSE,
	                            CSE_Abstract* tpExistedEntity = 0);
	void Process_update(NET_Packet& P, ClientID sender);
	void Process_save(NET_Packet& P, ClientID sender);
	void Process_event(NET_Packet& P, ClientID sender);
	void Process_event_ownership(NET_Packet& P, ClientID sender, u32 time, u16 ID, BOOL bForced = FALSE);
	bool Process_event_reject(NET_Packet& P, const ClientID sender, const u32 time, const u16 id_parent,
	                          const u16 id_entity, bool send_message = true);
	void Process_event_destroy(NET_Packet& P, ClientID sender, u32 time, u16 ID, NET_Packet* pEPack);
	void Process_event_activate(NET_Packet& P, const ClientID sender, const u32 time, const u16 id_parent,
	                            const u16 id_entity, bool send_message = true);

	xrClientData* SelectBestClientToMigrateTo(CSE_Abstract* E, BOOL bForceAnother = FALSE);
	void SendConnectResult(IClient* CL, u8 res, u8 res1, char* ResultStr);
	void __stdcall SendConfigFinished(ClientID const& clientId);
	void AttachNewClient(IClient* CL);
	virtual void OnBuildVersionRespond(IClient* CL, NET_Packet& P);
protected:
	xrClientsPool m_disconnected_clients;
	virtual IClient* new_client(SClientConnectData* cl_data);

	virtual bool Check_ServerAccess(IClient* CL, string512& reason) { return true; }

	void Check_ClientVersion(IClient* CL);
	void KickCheaters();

	virtual bool NeedToCheckClient_BuildVersion(IClient* CL);
	virtual void Check_BuildVersion_Success(IClient* CL);

	void SendConnectionData(IClient* CL);
	void OnProcessClientMapData(NET_Packet& P, ClientID const& clientID);

private:
	void PerformSecretKeysSync(xrClientData* xrCL);
	void PerformSecretKeysSyncAck(xrClientData* xrCL, NET_Packet& P);
protected:
	void OnSecureMessage(NET_Packet& P, xrClientData* xrClSender);

public:
	// constr / destr
	xrServer();
	virtual ~xrServer();

	// extended functionality
	virtual u32 OnMessage(NET_Packet& P, ClientID sender); // Non-Zero means broadcasting with "flags" as returned
	u32 OnMessageSync(NET_Packet& P, ClientID sender);
	virtual void OnCL_Connected(IClient* CL);
	virtual void OnCL_Disconnected(IClient* CL);
	virtual bool OnCL_QueryHost();
	virtual void SendTo_LL(ClientID ID, void* data, u32 size, u32 dwFlags = DPNSEND_GUARANTEED, u32 dwTimeout = 0);
	void SecureSendTo(xrClientData* xrCL, NET_Packet& P, u32 dwFlags = DPNSEND_GUARANTEED, u32 dwTimeout = 0);
	virtual void SendBroadcast(ClientID exclude, NET_Packet& P, u32 dwFlags = DPNSEND_GUARANTEED);
	void GetPooledState(xrClientData* xrCL);
	void ClearDisconnectedPool() { m_disconnected_clients.Clear(); };

	virtual IClient* client_Create(); // create client info
	virtual void client_Replicate(); // replicate current state to client
	virtual IClient* client_Find_Get(ClientID ID); // Find earlier disconnected client
	virtual void client_Destroy(IClient* C); // destroy client info

	// utilities
	CSE_Abstract* entity_Create(LPCSTR name);
	void entity_Destroy(CSE_Abstract*& P);
	u32 GetEntitiesNum() { return entities.size(); };
	CSE_Abstract* GetEntity(u32 Num);
	u32 const GetLastUpdatesSize() const { return m_last_updates_size; };

	xrClientData* ID_to_client(ClientID const& ID, bool ScanAll = false)
	{
		return (xrClientData*)(IPureServer::ID_to_client(ID, ScanAll));
	}

	CSE_Abstract* ID_to_entity(u16 ID);

	// main
	virtual EConnect Connect(shared_str& session_name, GameDescriptionData& game_descr);
	virtual void Disconnect();
	virtual void Update();
	void SLS_Default();
	void SLS_Clear();
	void SLS_Save(IWriter& fs);
	void SLS_Load(IReader& fs);
	shared_str level_name(const shared_str& server_options) const;
	shared_str level_version(const shared_str& server_options) const;
	static LPCSTR get_map_download_url(LPCSTR level_name, LPCSTR level_version);

	void create_direct_client();
	BOOL IsDedicated() const { return m_bDedicated; };

	virtual void Assign_ServerType(string512& res)
	{
	};
	virtual bool HasPassword() { return false; }
	virtual bool HasProtected() { return false; }
	void AddCheater(shared_str const& reason, ClientID const& cheaterID);

	virtual void GetServerInfo(CServerInfo* si);
public:
	xr_string ent_name_safe(u16 eid);
#ifdef DEBUG
			bool			verify_entities		() const;
			void			verify_entity		(const CSE_Abstract *entity) const;
#endif
};


#ifdef DEBUG
		enum e_dbg_net_Draw_Flags
		{

			dbg_draw_actor_alive			=(1<<0),	
			dbg_draw_actor_dead				=(1<<1),	
			dbg_draw_customzone				=(1<<2),	
			dbg_draw_teamzone				=(1<<3),	
			dbg_draw_invitem				=(1<<4),	
			dbg_draw_actor_phys				=(1<<5),	
			dbg_draw_customdetector			=(1<<6),	
			dbg_destroy						=(1<<7),	
			dbg_draw_autopickupbox			=(1<<8),	
			dbg_draw_rp						=(1<<9),	
			dbg_draw_climbable				=(1<<10),
			dbg_draw_skeleton				=(1<<11)
		};
extern	Flags32	dbg_net_Draw_Flags;
#endif

#endif // !defined(AFX_XRSERVER_H__65728A25_16FC_4A7B_8CCE_D798CA5EC64E__INCLUDED_)
