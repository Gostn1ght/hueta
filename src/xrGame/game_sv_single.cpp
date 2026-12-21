#include "stdafx.h"
#include "netcoop.h"
#include "game_sv_single.h"
#include "xrserver_objects_alife_monsters.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_time_manager.h"
#include "object_broker.h"
#include "gamepersistent.h"
#include "xrServer.h"
#include "xrMessages.h"
#include "../xrEngine/x_ray.h"
#include "../xrEngine/dedicated_server_only.h"
#include "../xrEngine/no_single.h"
#include "ai_space.h"
#include "level_graph.h"
#include "Level.h"
#include "CustomMonster.h"
#include "memory_manager.h"
#include "enemy_manager.h"

static void netcoop_forget_game(game_sv_Single* game);

game_sv_Single::game_sv_Single()
{
	m_alife_simulator = NULL;
	m_type = eGameIDSingle;
};

game_sv_Single::~game_sv_Single()
{
	netcoop_forget_game(this);
	delete_data(m_alife_simulator);
}

void game_sv_Single::Create(shared_str& options)
{
	inherited::Create(options);

#ifndef NO_SINGLE
	if (strstr(*options, "/alife"))
		m_alife_simulator = xr_new<CALifeSimulator>(&server(), &options);
#endif //#ifndef NO_SINGLE

	switch_Phase(GAME_PHASE_INPROGRESS);
}

/**
CSE_Abstract*		game_sv_Single::get_entity_from_eid		(u16 id)
{
	if (!ai().get_alife())
		return			(inherited::get_entity_from_eid(id));

	CSE_Abstract		*object = ai().alife().objects().object(id,true);
	if (!object)
		return			(inherited::get_entity_from_eid(id));

	return				(object);
}
/**/

void game_sv_Single::OnCreate(u16 id_who)
{
	if (!ai().get_alife())
		return;

	CSE_Abstract* e_who = get_entity_from_eid(id_who);
	VERIFY(e_who);
	if (!e_who->m_bALifeControl)
		return;

	CSE_ALifeObject* alife_object = smart_cast<CSE_ALifeObject*>(e_who);
	if (!alife_object)
		return;

	alife_object->m_bOnline = true;

	if (alife_object->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID || alife_object->ID_Parent != 0xffff)
	{
		CSE_ALifeDynamicObject* parent =
			(alife_object->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				? ai().alife().objects().object_by_world_id(alife_object->m_parent_world_id, true)
				: ai().alife().objects().object_by_net_id(alife_object->ID_Parent, true);
		if (parent)
		{
			CSE_ALifeTraderAbstract* trader = smart_cast<CSE_ALifeTraderAbstract*>(parent);
			if (trader)
				alife().create(alife_object);
			else
			{
				CSE_ALifeInventoryBox* const box = smart_cast<CSE_ALifeInventoryBox*>(parent);
				if (box)
					alife().create(alife_object);
				else
					alife_object->m_bALifeControl = false;
			}
		}
		else
			alife_object->m_bALifeControl = false;
	}
	else
		alife().create(alife_object);
}

BOOL game_sv_Single::OnTouch(u16 eid_who, u16 eid_what, BOOL bForced)
{
	CSE_Abstract* e_who = get_entity_from_eid(eid_who);
	VERIFY(e_who);
	CSE_Abstract* e_what = get_entity_from_eid(eid_what);
	VERIFY(e_what);

	if (ai().get_alife())
	{
		CSE_ALifeInventoryItem* l_tpALifeInventoryItem = smart_cast<CSE_ALifeInventoryItem*>(e_what);
		CSE_ALifeDynamicObject* l_tpDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(e_who);

		if (
			l_tpALifeInventoryItem &&
			l_tpDynamicObject &&
			ai().alife().graph().level().object(l_tpALifeInventoryItem->base()->m_world_id, true) &&
			ai().alife().objects().object_by_world_id(e_who->m_world_id, true) &&
			ai().alife().objects().object_by_world_id(e_what->m_world_id, true)
		)
			alife().graph().attach(*e_who, l_tpALifeInventoryItem, l_tpDynamicObject->m_tGraphID, false, false);
#ifdef DEBUG
		else
			if (psAI_Flags.test(aiALife)) {
				Msg				("Cannot attach object [%s][%s][%d] to object [%s][%s][%d]",e_what->name_replace(),*e_what->s_name,e_what->ID,e_who->name_replace(),*e_who->s_name,e_who->ID);
			}
#endif
	}
	return TRUE;
}

void game_sv_Single::OnDetach(u16 eid_who, u16 eid_what)
{
	if (ai().get_alife())
	{
		CSE_Abstract* e_who = get_entity_from_eid(eid_who);
		VERIFY(e_who);
		CSE_Abstract* e_what = get_entity_from_eid(eid_what);
		VERIFY(e_what);

		CSE_ALifeInventoryItem* l_tpALifeInventoryItem = smart_cast<CSE_ALifeInventoryItem*>(e_what);
		if (!l_tpALifeInventoryItem)
			return;

		CSE_ALifeDynamicObject* l_tpDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(e_who);
		if (!l_tpDynamicObject)
			return;

		if (
			ai().alife().objects().object_by_world_id(e_who->m_world_id, true) &&
			!ai().alife().graph().level().object(l_tpALifeInventoryItem->base()->m_world_id, true) &&
			ai().alife().objects().object_by_world_id(e_what->m_world_id, true)
		)
			alife().graph().detach(*e_who, l_tpALifeInventoryItem, l_tpDynamicObject->m_tGraphID, false, false);
		else
		{
			if (!ai().alife().objects().object_by_world_id(e_what->m_world_id, true))
			{
				u16 id = l_tpALifeInventoryItem->base()->ID_Parent;
				l_tpALifeInventoryItem->base()->ID_Parent = 0xffff;

				CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(e_what);
				VERIFY(dynamic_object);
				dynamic_object->m_tNodeID = l_tpDynamicObject->m_tNodeID;
				dynamic_object->m_tGraphID = l_tpDynamicObject->m_tGraphID;
				dynamic_object->m_bALifeControl = true;
				dynamic_object->m_bOnline = true;
				alife().create(dynamic_object);
				l_tpALifeInventoryItem->base()->ID_Parent = id;
			}
#ifdef DEBUG
			else
				if (psAI_Flags.test(aiALife)) {
					Msg			("Cannot detach object [%s][%s][%d] from object [%s][%s][%d]",l_tpALifeInventoryItem->base()->name_replace(),*l_tpALifeInventoryItem->base()->s_name,l_tpALifeInventoryItem->base()->ID,l_tpDynamicObject->base()->name_replace(),l_tpDynamicObject->base()->s_name,l_tpDynamicObject->ID);
				}
#endif
		}
	}
}


void game_sv_Single::Update()
{
	inherited::Update();
	/*	switch(phase) 	{
			case GAME_PHASE_PENDING : {
				OnRoundStart();
				switch_Phase(GAME_PHASE_INPROGRESS);
				break;
			}
		}*/
}

ALife::_TIME_ID game_sv_Single::GetStartGameTime()
{
	if (ai().get_alife() && ai().alife().initialized())
		return (ai().alife().time_manager().start_game_time());
	else
		return (inherited::GetStartGameTime());
}

ALife::_TIME_ID game_sv_Single::GetGameTime()
{
	if (ai().get_alife() && ai().alife().initialized())
		return (ai().alife().time_manager().game_time());
	else
		return (inherited::GetGameTime());
}

float game_sv_Single::GetGameTimeFactor()
{
	if (ai().get_alife() && ai().alife().initialized())
		return (ai().alife().time_manager().time_factor());
	else
		return (inherited::GetGameTimeFactor());
}

void game_sv_Single::SetGameTimeFactor(const float fTimeFactor)
{
	if (ai().get_alife() && ai().alife().initialized())
		return (alife().time_manager().set_time_factor(fTimeFactor));
	else
		return (inherited::SetGameTimeFactor(fTimeFactor));
}

ALife::_TIME_ID game_sv_Single::GetEnvironmentGameTime()
{
	if (ai().get_alife() && ai().alife().initialized())
		return (alife().time_manager().game_time());
	else
		return (inherited::GetGameTime());
}

float game_sv_Single::GetEnvironmentGameTimeFactor()
{
	if (ai().get_alife() && ai().alife().initialized() && alife().time_manager().has_world_clock())
		return alife().time_manager().time_factor();
	return (inherited::GetGameTimeFactor());
}

void game_sv_Single::SetEnvironmentGameTimeFactor(const float fTimeFactor)
{
	if (ai().get_alife() && ai().alife().initialized() && alife().time_manager().has_world_clock())
	{
		alife().time_manager().set_time_factor(fTimeFactor);
		return;
	}
	return (inherited::SetGameTimeFactor(fTimeFactor));
}

bool game_sv_Single::change_level(NET_Packet& net_packet, ClientID sender)
{
	if (ai().get_alife())
		return (alife().change_level(net_packet));
	else
		return (true);
}

void game_sv_Single::save_game(NET_Packet& net_packet, ClientID sender)
{
	if (!ai().get_alife())
		return;

	alife().save(net_packet);
}

bool game_sv_Single::load_game(NET_Packet& net_packet, ClientID sender)
{
	if (!ai().get_alife())
		return (inherited::load_game(net_packet, sender));
	shared_str game_name;
	net_packet.r_stringZ(game_name);
	return (alife().load_game(*game_name, true));
}

void game_sv_Single::reload_game(NET_Packet& net_packet, ClientID sender)
{
}

void game_sv_Single::switch_distance(NET_Packet& net_packet, ClientID sender)
{
	if (!ai().get_alife())
		return;

	alife().set_switch_distance(net_packet.r_float());
}

void game_sv_Single::teleport_object(NET_Packet& net_packet, u16 id)
{
	if (!ai().get_alife())
		return;

	GameGraph::_GRAPH_ID game_vertex_id;
	u32 level_vertex_id;
	Fvector position;

	net_packet.r(&game_vertex_id, sizeof(game_vertex_id));
	net_packet.r(&level_vertex_id, sizeof(level_vertex_id));
	net_packet.r_vec3(position);

	alife().teleport_object(id, game_vertex_id, level_vertex_id, position);
}

void game_sv_Single::add_restriction(NET_Packet& packet, u16 id)
{
	if (!ai().get_alife())
		return;

	ALife::_OBJECT_ID restriction_id;
	packet.r(&restriction_id, sizeof(restriction_id));

	RestrictionSpace::ERestrictorTypes restriction_type;
	packet.r(&restriction_type, sizeof(restriction_type));

	alife().add_restriction(id, restriction_id, restriction_type);
}

void game_sv_Single::remove_restriction(NET_Packet& packet, u16 id)
{
	if (!ai().get_alife())
		return;

	ALife::_OBJECT_ID restriction_id;
	packet.r(&restriction_id, sizeof(restriction_id));

	RestrictionSpace::ERestrictorTypes restriction_type;
	packet.r(&restriction_type, sizeof(restriction_type));

	alife().remove_restriction(id, restriction_id, restriction_type);
}

void game_sv_Single::remove_all_restrictions(NET_Packet& packet, u16 id)
{
	if (!ai().get_alife())
		return;

	RestrictionSpace::ERestrictorTypes restriction_type;
	packet.r(&restriction_type, sizeof(restriction_type));

	alife().remove_all_restrictions(id, restriction_type);
}

void game_sv_Single::sls_default()
{
	alife().update_switch();
}

shared_str game_sv_Single::level_name(const shared_str& server_options) const
{
	if (!ai().get_alife())
		return (inherited::level_name(server_options));
	return (alife().level_name());
}

void game_sv_Single::on_death(CSE_Abstract* e_dest, CSE_Abstract* e_src)
{
	inherited::on_death(e_dest, e_src);

	if (!ai().get_alife())
		return;

	alife().on_death(e_dest, e_src);
}

void game_sv_Single::restart_simulator(LPCSTR saved_game_name)
{
	shared_str& options = *alife().server_command_line();

	delete_data(m_alife_simulator);
	server().clear_ids();

	xr_strcpy(g_pGamePersistent->m_game_params.m_game_or_spawn, saved_game_name);
	xr_strcpy(g_pGamePersistent->m_game_params.m_new_or_load, "load");

	pApp->ls_header[0] = '\0';
	pApp->ls_tip_number[0] = '\0';
	pApp->ls_tip[0] = '\0';
	pApp->LoadBegin();
	m_alife_simulator = xr_new<CALifeSimulator>(&server(), &options);
	//	g_pGamePersistent->LoadTitle		("st_client_synchronising");
	g_pGamePersistent->LoadTitle();
	Device.PreCache(60, true, true);
	pApp->LoadEnd();
}

// ---------------------------------------------------------------------------
// NetAnomaly co-op actor
// game_sv_Single does not spawn actors for additional clients, so we do it here
// the same way game_sv_mp::SpawnPlayer does, using the story [actor] section.
// ---------------------------------------------------------------------------
static bool netcoop_mode()
{
	static int s_state = -1;
	if (s_state < 0)
		s_state = strstr(Core.Params, "-netcoop") ? 1 : 0;
	return (s_state == 1);
}

static game_sv_Single* s_netcoop_game = NULL;
static xr_vector<u16> s_netcoop_actor_ids;
// PREWARM: where each moving player will be (see netcoop_prewarm_update).
struct netcoop_prewarm_track
{
	Fvector last;
	u32 time;
	Fvector ahead;
	float speed;
	bool moving;
};
static xr_map<u16, netcoop_prewarm_track> s_netcoop_prewarm;
static xr_vector<Fvector> s_netcoop_prewarm_points; // where the moving players will be

static void netcoop_forget_game(game_sv_Single* game)
{
	if (s_netcoop_game != game)
		return;
	s_netcoop_game = NULL;
	s_netcoop_actor_ids.clear();
	s_netcoop_prewarm.clear();
	s_netcoop_prewarm_points.clear();
}

// PREWARM (doc 43 E09): a moving player also stands where they will be in
// a few seconds (-netcoop_prewarm=<s>, 4 by default, 0 turns it off), so
// NPCs, mutants and items ahead of a running player are switched online
// and ready before the player gets there, not when they are already close.
// The speed is measured over half a second; a teleport is not a movement.
static u32 s_netcoop_prewarm_frame = u32(-1);
static u32 s_netcoop_prewarm_log = 0;

static float netcoop_prewarm_seconds()
{
	static float seconds = -1.f;
	if (seconds < 0.f)
	{
		LPCSTR option = strstr(Core.Params, "-netcoop_prewarm=");
		seconds = option ? _max(0.f, float(atof(option + xr_strlen("-netcoop_prewarm=")))) : 4.f;
	}
	return seconds;
}

static void netcoop_prewarm_update()
{
	if (s_netcoop_prewarm_frame == Device.dwFrame || !s_netcoop_game)
		return;
	s_netcoop_prewarm_frame = Device.dwFrame;
	const float lead = netcoop_prewarm_seconds();
	const u32 now = Device.dwTimeGlobal;
	u32 moving = 0;
	float fastest = 0.f;
	s_netcoop_prewarm_points.clear();
	for (xr_map<u16, netcoop_prewarm_track>::iterator it = s_netcoop_prewarm.begin(); it != s_netcoop_prewarm.end();)
	{
		if (std::find(s_netcoop_actor_ids.begin(), s_netcoop_actor_ids.end(), it->first) == s_netcoop_actor_ids.end())
			it = s_netcoop_prewarm.erase(it);
		else
			++it;
	}
	for (u32 i = 0; lead > 0.f && i < s_netcoop_actor_ids.size(); ++i)
	{
		CSE_Abstract* e = s_netcoop_game->get_entity_from_eid(s_netcoop_actor_ids[i]);
		if (!e)
			continue;
		netcoop_prewarm_track& track = s_netcoop_prewarm[s_netcoop_actor_ids[i]];
		if (!track.time || now < track.time)
		{
			track.last = e->o_Position;
			track.time = now;
			track.moving = false;
			continue;
		}
		if (track.moving)
		{
			++moving;
			fastest = _max(fastest, track.speed);
			s_netcoop_prewarm_points.push_back(track.ahead);
		}
		if (now - track.time < 500)
			continue;
		Fvector velocity;
		velocity.sub(e->o_Position, track.last).div(float(now - track.time) / 1000.f);
		track.speed = velocity.magnitude();
		track.moving = track.speed > 1.5f && track.speed < 40.f;
		if (track.moving)
			track.ahead.mad(e->o_Position, velocity, lead);
		track.last = e->o_Position;
		track.time = now;
	}
	if (moving && now - s_netcoop_prewarm_log > 30000)
	{
		s_netcoop_prewarm_log = now;
		Msg("[Lost Zone][prewarm] %u moving player(s), up to %.1f m/s: the world %.0f s ahead of them goes online early", moving,
			fastest, lead);
	}
}

float netcoop_nearest_actor_distance(const Fvector& position)
{
	float best = flt_max;
	if (!s_netcoop_game)
	{
		if (ai().get_alife() && ai().alife().graph().actor())
			best = ai().alife().graph().actor()->o_Position.distance_to(position);
		return best;
	}

	netcoop_prewarm_update();
	for (xr_vector<u16>::iterator it = s_netcoop_actor_ids.begin(); it != s_netcoop_actor_ids.end();)
	{
		CSE_Abstract* e = s_netcoop_game->get_entity_from_eid(*it);
		if (!e)
		{
			it = s_netcoop_actor_ids.erase(it);
			continue;
		}
		best = _min(best, e->o_Position.distance_to(position));
		++it;
	}
	for (const Fvector& ahead : s_netcoop_prewarm_points)
		best = _min(best, ahead.distance_to(position));
	if (best == flt_max && ai().get_alife() && ai().alife().graph().actor())
		best = ai().alife().graph().actor()->o_Position.distance_to(position);
	return best;
}

// Combat pin (doc 43 E18): an NPC or mutant fighting a player stays online
// when the player steps back past the offline distance (a sniper's target
// vanished mid-fight, a chase ended with the pursuer gone), up to
// -netcoop_combat_pin=<m> (600 m) from that player.
static u32 s_netcoop_pinned = 0, s_netcoop_pinned_log = 0;

bool netcoop_combat_pinned(u16 id)
{
	if (!netcoop_mode() || !g_pGameLevel)
		return false;
	static float pin = -1.f;
	if (pin < 0.f)
	{
		LPCSTR option = strstr(Core.Params, "-netcoop_combat_pin=");
		pin = option ? _max(0.f, float(atof(option + xr_strlen("-netcoop_combat_pin=")))) : 300.f;
	}
	CCustomMonster* monster = smart_cast<CCustomMonster*>(Level().Objects.net_Find(id));
	if (!monster || !monster->g_Alive())
		return false;
	const CEntityAlive* enemy = monster->memory().enemy().selected();
	if (!enemy || !netcoop::is_player(enemy) || enemy->Position().distance_to(monster->Position()) > pin)
		return false;
	++s_netcoop_pinned;
	const u32 now = Device.dwTimeGlobal;
	if (now - s_netcoop_pinned_log > 30000)
	{
		Msg("[Lost Zone][ai] kept online while fighting a player: %s (%u checks since the last report)", monster->cName().c_str(),
			s_netcoop_pinned);
		s_netcoop_pinned_log = now;
		s_netcoop_pinned = 0;
	}
	return true;
}

// True for an Actor spawned for a remote player (not the host's story Actor).
// A dead player's client gets a new Actor (netcoop::script_respawn).
void netcoop_respawn_spawn(ClientID id)
{
	if (s_netcoop_game)
		s_netcoop_game->netcoop_spawn_actor(id);
}

bool netcoop_is_player_actor(u16 id)
{
	for (u32 i = 0; i < s_netcoop_actor_ids.size(); ++i)
		if (s_netcoop_actor_ids[i] == id)
			return true;
	return false;
}

u16 netcoop_nearest_player_actor(const Fvector& position)
{
	u16 best_id = 0xffff;
	float best = flt_max;
	if (!s_netcoop_game)
		return best_id;
	for (u32 i = 0; i < s_netcoop_actor_ids.size(); ++i)
	{
		CSE_Abstract* e = s_netcoop_game->get_entity_from_eid(s_netcoop_actor_ids[i]);
		CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(e);
		if (!creature || !creature->g_Alive())
			continue;
		const float d = e->o_Position.distance_to_sqr(position);
		if (d < best)
		{
			best = d;
			best_id = e->ID;
		}
	}
	return best_id;
}

// Players arriving at one spot (new characters at the start point, a crowd
// at a level changer) were spawned inside each other: 60+ character capsules
// in one place took the server's physics to 0.5-5 s frames and SteamNet
// dropped every connection (128-player load test, 2026-10-06). A spot taken
// by another living player moves the newcomer to the nearest free point on
// rings of 1.5 m around it, on the AI level graph (walkable ground).
static bool netcoop_spot_taken(const Fvector& position)
{
	if (!s_netcoop_game)
		return false;
	for (u32 i = 0; i < s_netcoop_actor_ids.size(); ++i)
	{
		CSE_Abstract* e = s_netcoop_game->get_entity_from_eid(s_netcoop_actor_ids[i]);
		CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(e);
		if (creature && creature->g_Alive() && e->o_Position.distance_to_sqr(position) < 1.1f * 1.1f)
			return true;
	}
	return false;
}

static void netcoop_free_spawn_spot(CSE_ALifeCreatureActor* actor)
{
	if (!netcoop_spot_taken(actor->o_Position) || !ai().get_level_graph())
		return;
	const Fvector center = actor->o_Position;
	for (u32 ring = 1; ring <= 10; ++ring)
	{
		const float radius = 1.5f * float(ring);
		const u32 points = 6 * ring;
		for (u32 k = 0; k < points; ++k)
		{
			const float angle = PI_MUL_2 * (float(k) + 0.5f * float(ring & 1)) / float(points);
			Fvector candidate;
			candidate.set(center.x + radius * _cos(angle), center.y, center.z + radius * _sin(angle));
			const u32 node = ai().level_graph().vertex_id(candidate);
			if (!ai().level_graph().valid_vertex_id(node))
				continue;
			const Fvector ground = ai().level_graph().vertex_position(node);
			if (_abs(ground.y - center.y) > 2.f || _sqr(ground.x - candidate.x) + _sqr(ground.z - candidate.z) > 1.f)
				continue;
			if (netcoop_spot_taken(ground))
				continue;
			actor->o_Position = ground;
			actor->m_tNodeID = node;
			return;
		}
	}
	// A full 15 m circle: keep the spot (better crowded than in a wall).
}

CSE_ALifeCreatureActor* game_sv_Single::netcoop_host_actor()
{
	if (!m_server)
		return NULL;

	IClient* SV = m_server->GetServerClient();
	if (!SV)
		return NULL;

	xrClientData* host = (xrClientData*)SV;
	CSE_ALifeCreatureActor* actor = smart_cast<CSE_ALifeCreatureActor*>(host->owner);
	if (!actor && ai().get_alife())
	{
		actor = ai().alife().graph().actor();
		if (actor)
		{
			host->owner = actor;
			if (!actor->owner)
				actor->owner = host;
		}
	}
	return actor;
}

void game_sv_Single::netcoop_spawn_actor(ClientID id_who)
{
	xrClientData* CL = (xrClientData*)m_server->ID_to_client(id_who);
	if (!CL)
		return;

	CSE_ALifeCreatureActor* host = netcoop_host_actor();
	if (!host)
	{
		Msg("! [Lost Zone] no host actor on server, cannot spawn co-op actor for 0x%08x", id_who.value());
		return;
	}

	CSE_Abstract* E = spawn_begin("actor");
	if (!E)
	{
		Msg("! [Lost Zone] cannot create entity from section [actor]");
		return;
	}

	CSE_ALifeCreatureActor* A = smart_cast<CSE_ALifeCreatureActor*>(E);
	if (!A)
	{
		Msg("! [Lost Zone] section [actor] is not an actor entity");
		F_entity_Destroy(E);
		return;
	}

	const bool restoring_character = netcoop::server_character_load_actor(CL, E);
	if (!restoring_character) A->set_visual("actors\\stalker_neutral\\stalker_neutral_1.ogf");
	string64 nick;
	if (CL->netcoop_character_name.size())
		xr_strcpy(nick, CL->netcoop_character_name.c_str());
	else
	if (CL->netcoop_login.size())
		xr_strcpy(nick, CL->netcoop_login.c_str());
	else if (CL->ps && CL->ps->getName() && CL->ps->getName()[0])
		xr_strcpy(nick, CL->ps->getName());
	else if (CL->name.size())
		xr_strcpy(nick, *CL->name);
	else
		xr_sprintf(nick, "player_%u", id_who.value() & 0xffff);

	E->set_name_replace(nick);
	E->s_flags.assign(M_SPAWN_OBJECT_LOCAL | M_SPAWN_OBJECT_ASPLAYER);
	E->m_bALifeControl = false;
	E->s_RP = 0xFE;

	A->m_bOnline = true;
	if (!restoring_character)
	{
	A->s_team = host->s_team;
	A->m_bOnline = true;
	A->m_tGraphID = host->m_tGraphID;
	A->m_tNodeID = host->m_tNodeID;

	Fvector pos = host->o_Position;
	pos.x += 1.6f;
	pos.y += 0.3f;
	A->o_Position = pos;
	A->o_Angle = host->o_Angle;
	}
	netcoop_free_spawn_spot(A);
	Fvector pos = A->o_Position;


	CL->net_PassUpdates = TRUE;
	if (CL->ps)
		CL->ps->team = A->s_team;

	spawn_end(E, id_who);

	if (CL->ps && CL->owner)
		CL->ps->SetGameID(CL->owner->ID);

	if (CL->owner)
	{
		s_netcoop_game = this;
		s_netcoop_actor_ids.push_back(CL->owner->ID);

		// Tells the client which Actor is its own (load-test bots load no
		// level and do not parse the spawn messages).
		string128 you;
		xr_sprintf(you, "%u %.2f %.2f %.2f", CL->owner->ID, pos.x, pos.y, pos.z);
		netcoop::script_send_to_actor(CL->owner->ID, "you", you);
	}

	netcoop::server_character_spawn_items(CL);

	Msg("[Lost Zone] co-op actor '%s' spawned for client 0x%08x eid %u at (%3.2f, %3.2f, %3.2f)",
		nick, id_who.value(), CL->owner ? CL->owner->ID : u16(0xffff),
		pos.x, pos.y, pos.z);

	signal_Syncronize();
}

void game_sv_Single::OnPlayerConnectFinished(ClientID id_who)
{
	inherited::OnPlayerConnectFinished(id_who);

	if (!netcoop_mode())
		return;

	if (!m_server)
		return;

	xrClientData* CL = (xrClientData*)m_server->ID_to_client(id_who);
	if (!CL)
		return;

	IClient* SV = m_server->GetServerClient();
	if (SV && SV->ID == id_who)
		return; // the host already owns the story actor

	if (CL->flags.bLocal)
		return; // local client of the very same process

	if (CL->owner)
	{
		Msg("[Lost Zone] client 0x%08x already owns entity %u", id_who.value(), CL->owner->ID);
		return;
	}

	Msg("[Lost Zone] spawning co-op actor for client 0x%08x pid %u", id_who.value(), CL->process_id);
	netcoop_spawn_actor(id_who);
}
