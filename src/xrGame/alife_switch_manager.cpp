////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_switch_manager.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator switch manager
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "alife_switch_manager.h"
#include "xrServer_Objects_ALife.h"
#include "alife_graph_registry.h"
#include "alife_object_registry.h"
#include "alife_schedule_registry.h"
#include "game_level_cross_table.h"
#include "xrserver.h"
#include "ai_space.h"
#include "level_graph.h"

#ifdef DEBUG
#	include "level.h"
#endif // DEBUG

using namespace ALife;

CALifeSwitchManager::~CALifeSwitchManager()
{
}

void CALifeSwitchManager::add_online(CSE_ALifeDynamicObject* object, bool update_registries)
{
	START_PROFILE("ALife/switch/add_online")
		VERIFY((ai().game_graph().vertex(object->m_tGraphID)->level_id() == graph().level().level_id()));

		const u32 needed_slots = 1u + static_cast<u32>(object->m_children_world_ids.size());
		if (!server().net_pool_has_capacity_for(needed_slots))
		{
			static u32 s_last_warn = 0;
			const u32 now = Device.dwTimeGlobal;
			if (now - s_last_warn >= 2000u)
			{
				s_last_warn = now;
				const auto st = server().net_pool_stats();
				Msg("! [Lost Zone][net-pool] EXHAUSTED: deferring add_online for [%s][%s] wid=%llu (need %u slots, occupied=%u/%u quar=%u)",
				    object->name_replace(), *object->s_name,
				    static_cast<unsigned long long>(object->m_world_id),
				    needed_slots, st.occupied, st.slot_limit, st.quarantined);
			}
			object->m_bOnline = false;
			return;
		}

		object->m_bOnline = true;

		// Stage B: Offline A-Life objects hold NO NetEntityId (ID == 0xFFFF), so
		// Process_spawn allocates a fresh online NetEntityId slot + generation without
		// calling entity_Destroy on an offline object.
		NET_Packet tNetPacket;
		CSE_Abstract* l_tpAbstract = smart_cast<CSE_Abstract*>(object);
		if (l_tpAbstract->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
			server().entity_Destroy(l_tpAbstract);
		object->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
		object->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
		object->children.clear();
		object->s_flags.or(M_SPAWN_UPDATE);
		ClientID clientID;
		clientID.set(server().GetServerClient() ? server().GetServerClient()->ID.value() : 0);
		CSE_Abstract* spawned = server().Process_spawn(tNetPacket, clientID, FALSE, l_tpAbstract);
		object->s_flags.and(u16(-1) ^ M_SPAWN_UPDATE);
		if (!spawned || object->ID == lostzone::world_id::INVALID_NET_ENTITY_ID)
		{
			object->m_bOnline = false;
			return;
		}

		//Alundaio: Knowing last object to spawn can be very useful to debugging
		if (strstr(Core.Params, "-dbg"))
			Msg("[LSS] Spawning object [%s][%s][net=%d][wid=%llu]",
			    object->name_replace(), *object->s_name, object->ID,
			    static_cast<unsigned long long>(object->m_world_id));

		object->add_online(update_registries);
	STOP_PROFILE
}

void CALifeSwitchManager::remove_online(CSE_ALifeDynamicObject* object, bool update_registries)
{
	START_PROFILE("ALife/switch/remove_online")
		object->m_bOnline = false;

		// Snapshot permanent WorldEntityIds of ALife-controlled children before
		// Perform_destroy tears down online NetEntityIds. Client-only transient
		// children (m_bALifeControl=false, e.g. online bolt) are omitted.
		m_saved_children_wids.clear();
		m_saved_children_wids.reserve(object->children.size());
		for (u16 child_net_id : object->children)
		{
			CSE_Abstract* child_abs = server().game->get_entity_from_eid(child_net_id);
			if (child_abs && child_abs->m_bALifeControl &&
				child_abs->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			{
				m_saved_children_wids.push_back(child_abs->m_world_id);
			}
		}
		// Preserve any offline children that were never brought online (e.g. partial pool pressure).
		for (ALife::WorldEntityId child_wid : object->m_children_world_ids)
		{
			CSE_ALifeDynamicObject* c = objects().object_by_world_id(child_wid, true);
			if (c && !c->m_bOnline &&
				std::find(m_saved_children_wids.begin(), m_saved_children_wids.end(), child_wid) == m_saved_children_wids.end())
			{
				m_saved_children_wids.push_back(child_wid);
			}
		}

		if (object->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
		{
			server().Perform_destroy(object, net_flags(TRUE, TRUE));
		}
		VERIFY(object->children.empty());

		// Stage B: Offline objects do NOT reserve NetEntityId slots.
		object->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
		object->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
		object->m_net_generation = 0;
		object->m_children_world_ids.clear();

#ifdef DEBUG
	if (psAI_Flags.test(aiALife))
		Msg						("[LSS] Destroying object [%s][%s][wid=%llu]",object->name_replace(),*object->s_name,static_cast<unsigned long long>(object->m_world_id));
#endif

		object->add_offline(m_saved_children_wids, update_registries);
	STOP_PROFILE
}

void CALifeSwitchManager::switch_online(CSE_ALifeDynamicObject* object)
{
	START_PROFILE("ALife/switch/switch_online")
#ifdef DEBUG
		Msg						("[LSS][%d] Going online [%d][%s][wid=%llu] ([%f][%f][%f] : [%f][%f][%f]), on '%s'",Device.dwFrame,Device.dwTimeGlobal,object->name_replace(), static_cast<unsigned long long>(object->m_world_id),VPUSH(graph().actor()->o_Position),VPUSH(object->o_Position), "*SERVER*");
#endif
		object->switch_online();
	STOP_PROFILE
}

void CALifeSwitchManager::switch_offline(CSE_ALifeDynamicObject* object)
{
	START_PROFILE("ALife/switch/switch_offline")
#ifdef DEBUG
		Msg							("[LSS][%d] Going offline [%d][%s][wid=%llu] ([%f][%f][%f] : [%f][%f][%f]), on '%s'",Device.dwFrame,Device.dwTimeGlobal,object->name_replace(), static_cast<unsigned long long>(object->m_world_id),VPUSH(graph().actor()->o_Position),VPUSH(object->o_Position), "*SERVER*");
#endif
		object->switch_offline();
	STOP_PROFILE
}

bool CALifeSwitchManager::synchronize_location(CSE_ALifeDynamicObject* I)
{
	START_PROFILE("ALife/switch/synchronize_location")
#ifdef DEBUG
	VERIFY3					(ai().level_graph().level_id() == ai().game_graph().vertex(I->m_tGraphID)->level_id(),*I->s_name,I->name_replace());
	if (!I->m_children_world_ids.empty()) {
		u32					size = I->m_children_world_ids.size();
		ALife::WorldEntityId	*test = (ALife::WorldEntityId*)_alloca(size*sizeof(ALife::WorldEntityId));
		Memory.mem_copy		(test,&*I->m_children_world_ids.begin(),size*sizeof(ALife::WorldEntityId));
		std::sort			(test,test + size);
		for (u32 i=1; i<size; ++i) {
			VERIFY3			(test[i - 1] != test[i],"Child is registered twice in the child list",(*I).name_replace());
		}
	}
#endif // DEBUG

		// check if we do not use ai locations
		if (!I->used_ai_locations())
			return (true);

		// check if we are not attached
		if (I->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			return (true);

		// check if we are not online and have an invalid level vertex id
		if (!I->m_bOnline && !ai().level_graph().valid_vertex_id(I->m_tNodeID))
			return (true);

		return ((*I).synchronize_location());
	STOP_PROFILE
}

void CALifeSwitchManager::try_switch_online(CSE_ALifeDynamicObject* I)
{
	START_PROFILE("ALife/switch/try_switch_online")
		// so, the object is offline
		// checking if the object is not attached
		if (I->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		{
#ifdef DEBUG
			if (psAI_Flags.test(aiALife)) {
				CSE_ALifeDynamicObject* p = objects().object_by_world_id(I->m_parent_world_id, true);
				CSE_ALifeCreatureAbstract *l_tpALifeCreatureAbstract = smart_cast<CSE_ALifeCreatureAbstract*>(p);
				if (l_tpALifeCreatureAbstract && (l_tpALifeCreatureAbstract->get_health() < EPS_L))
					Msg("! uncontrolled situation [wid=%llu][pwid=%llu][%s][%f]",
					    static_cast<unsigned long long>(I->m_world_id),
					    static_cast<unsigned long long>(I->m_parent_world_id),
					    l_tpALifeCreatureAbstract->name_replace(), l_tpALifeCreatureAbstract->get_health());
			}
#endif
			return;
		}
		I->try_switch_online();

		if (!I->m_bOnline && !I->keep_saved_data_anyway())
			I->clear_client_data();

	STOP_PROFILE
}

void CALifeSwitchManager::try_switch_offline(CSE_ALifeDynamicObject* I)
{
	START_PROFILE("ALife/switch/try_switch_offline")
		// checking if the object is not attached
		if (I->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		{
			return;
		}

		I->try_switch_offline();
	STOP_PROFILE
}

void CALifeSwitchManager::switch_object(CSE_ALifeDynamicObject* I)
{
	if (I->redundant())
	{
		release(I);
		return;
	}

	if (!synchronize_location(I))
		return;

	if (I->m_bOnline)
		try_switch_offline(I);
	else
		try_switch_online(I);

	if (I->redundant())
		release(I);
}
