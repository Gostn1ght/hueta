#include "stdafx.h"
#include "xrServer.h"
#include "xrserver_objects.h"
#include "xrServer_Objects_ALife.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "alife_object_registry.h"
#include "netcoop.h"

#ifdef DEBUG
#	include "xrserver_objects_alife_items.h"
#endif

CSE_Abstract* xrServer::Process_spawn(NET_Packet& P, ClientID sender, BOOL bSpawnWithClientsMainEntityAsParent,
                                      CSE_Abstract* tpExistedEntity)
{
	// create server entity
	xrClientData* CL = ID_to_client(sender);
	CSE_Abstract* E = tpExistedEntity;
	if (!E)
	{
		// read spawn information
		string64 s_name;
		P.r_stringZ(s_name);
		// create entity
		E = entity_Create(s_name);
		R_ASSERT3(E, "Can't create entity.", s_name);
		E->Spawn_Read(P);
		if (
			!E->m_gameType.MatchType((u16)game->Type()) ||
			!E->match_configuration() ||
			!game->OnPreCreate(E)
		)
		{
#ifndef MASTER_GOLD
			Msg			("- SERVER: Entity [%s] incompatible with current game type.",*E->s_name);
#endif // #ifndef MASTER_GOLD
			F_entity_Destroy(E);
			return NULL;
		}
	}
	else
	{
		VERIFY(E->m_bALifeControl);
	}

	CSE_Abstract* e_parent = 0;
	if (E->ID_Parent != 0xffff)
	{
		e_parent = ID_to_entity(E->ID_Parent);
		if (!e_parent)
		{
			if (!tpExistedEntity)
				F_entity_Destroy(E);
			else
				E->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
			return NULL;
		}
	}

	// check if we can assign entity to some client
	if (0 == CL)
	{
		CL = SelectBestClientToMigrateTo(E);
	}

	const auto fail_exhausted = [&](CSE_Abstract* target) -> CSE_Abstract* {
		static u32 s_last_log = 0;
		const u32 now = Device.dwTimeGlobal;
		if (now - s_last_log >= 1000u)
		{
			s_last_log = now;
			const auto st = m_net_id_pool.stats();
			Msg("! [Lost Zone][net-pool] EXHAUSTED in Process_spawn for [%s] wid=%llu (occupied=%u/%u quar=%u exh=%llu)",
			    *target->s_name, static_cast<unsigned long long>(target->m_world_id),
			    st.occupied, st.slot_limit, st.quarantined,
			    static_cast<unsigned long long>(st.exhaustions));
		}
		target->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
		target->m_net_generation = 0;
		if (!tpExistedEntity)
			F_entity_Destroy(target);
		return NULL;
	};

	const u16 preferred_slot = (E->m_world_id == lostzone::world_id::STORY_ACTOR_WORLD_ENTITY_ID)
		? lostzone::world_id::STORY_ACTOR_NET_ENTITY_ID
		: ((E->ID != lostzone::world_id::INVALID_NET_ENTITY_ID && E->ID == 0 && !tpExistedEntity)
			? lostzone::world_id::STORY_ACTOR_NET_ENTITY_ID
			: lostzone::world_id::INVALID_NET_ENTITY_ID);

	// check for respawn-capability and create phantom as needed
	if (E->RespawnTime && (0xffff == E->ID_Phantom))
	{
		if (!m_net_id_pool.has_capacity_for(2u))
			return fail_exhausted(E);

		// Create phantom
		CSE_Abstract* Phantom = entity_Create(*E->s_name);
		R_ASSERT(Phantom);
		Phantom->Spawn_Read(P);
		u32 phantom_gen = 0;
		Phantom->ID = try_allocate_net_id(Phantom->m_world_id, lostzone::world_id::INVALID_NET_ENTITY_ID, &phantom_gen);
		if (Phantom->ID == lostzone::world_id::INVALID_NET_ENTITY_ID)
		{
			F_entity_Destroy(Phantom);
			return fail_exhausted(E);
		}
		Phantom->m_net_generation = phantom_gen;
		Phantom->ID_Phantom = Phantom->ID; // Self-linked to avoid phantom-breeding
		Phantom->owner = NULL;

		u32 ent_gen = 0;
		E->ID = try_allocate_net_id(E->m_world_id, preferred_slot, &ent_gen);
		if (E->ID == lostzone::world_id::INVALID_NET_ENTITY_ID)
		{
			m_net_id_pool.release(Phantom->ID, Device.TimerAsync());
			F_entity_Destroy(Phantom);
			return fail_exhausted(E);
		}
		E->m_net_generation = ent_gen;

		entities.insert(mk_pair(Phantom->ID, Phantom));
		Phantom->s_flags.set(M_SPAWN_OBJECT_PHANTOM, TRUE);

		E->ID_Phantom = Phantom->ID;
		E->m_phantom_world_id = Phantom->m_world_id;
		E->owner = CL;
		entities.insert(mk_pair(E->ID, E));
	}
	else
	{
		if (E->s_flags.is(M_SPAWN_OBJECT_PHANTOM))
		{
			// Clone from Phantom
			u32 ent_gen = 0;
			E->ID = try_allocate_net_id(E->m_world_id, lostzone::world_id::INVALID_NET_ENTITY_ID, &ent_gen);
			if (E->ID == lostzone::world_id::INVALID_NET_ENTITY_ID)
				return fail_exhausted(E);
			E->m_net_generation = ent_gen;
			E->owner = CL;
			E->s_flags.set(M_SPAWN_OBJECT_PHANTOM, FALSE);
			entities.insert({ E->ID, E });
		}
		else
		{
			// Simple spawn
			if (bSpawnWithClientsMainEntityAsParent)
			{
				R_ASSERT(CL);
				CSE_Abstract* ParentObj = CL->owner;
				R_ASSERT(ParentObj);
				E->ID_Parent = ParentObj->ID;
				e_parent = ParentObj;
			}
			u32 ent_gen = 0;
			E->ID = try_allocate_net_id(E->m_world_id, preferred_slot, &ent_gen);
			if (E->ID == lostzone::world_id::INVALID_NET_ENTITY_ID)
				return fail_exhausted(E);
			E->m_net_generation = ent_gen;
			E->owner = CL;
			entities.insert({ E->ID, E });
		}
	}

	// Bind online NetEntityId in ALife object registry if already tracked there.
	if (ai().get_alife())
	{
		if (CSE_ALifeDynamicObject* dyn = smart_cast<CSE_ALifeDynamicObject*>(E))
		{
			if (dyn->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				const_cast<CALifeObjectRegistry&>(ai().alife().objects()).bind_online_net_id(dyn, dyn->ID);
		}
	}

	// PROCESS NAME; Name this entity
	if (CL && (E->s_flags.is(M_SPAWN_OBJECT_ASPLAYER)))
	{
		if (CL->owner != E)
			CL->ClearInputState();
		netcoop::server_actor_god_rebind(CL, CL->owner ? CL->owner->ID : u16(-1), E->ID);
		CL->owner = E;
	}

	// PROCESS RP; 3D position/orientation
	PerformRP(E);
	E->s_RP = 0xFE; // Use supplied

	// Parent-Connect
	if (!tpExistedEntity)
	{
		game->OnCreate(E->ID);

		if (0xffff != E->ID_Parent)
		{
			R_ASSERT(e_parent);

			game->OnTouch(E->ID_Parent, E->ID);

			e_parent->children.push_back(E->ID);
			if (E->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			{
				E->m_parent_world_id = e_parent->m_world_id;
				if (std::find(e_parent->m_children_world_ids.begin(), e_parent->m_children_world_ids.end(), E->m_world_id) == e_parent->m_children_world_ids.end())
					e_parent->m_children_world_ids.push_back(E->m_world_id);
			}
		}
	}

	// Keep net-pool WorldEntityId synchronized after OnCreate (which may allocate WorldEntityId).
	if (E->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		m_net_id_pool.bind_world_id(E->ID, E->m_world_id);

	// Protocol v3: announce (NetEntityId, generation, WorldEntityId) reliably BEFORE M_SPAWN.
	if (CL)
	{
		SendSlotGenerationTo(CL->ID, E);
		SendSlotGenerationBroadcast(CL->ID, E);
	}
	else
	{
		ClientID none;
		none.set(0);
		SendSlotGenerationBroadcast(none, E);
	}

	// create packet and broadcast packet to everybody
	NET_Packet Packet;
	if (CL)
	{
		// For local ONLY
		E->Spawn_Write(Packet, TRUE);
		if (E->s_flags.is(M_SPAWN_UPDATE))
			E->UPDATE_Write(Packet);
		SendTo(CL->ID, Packet, net_flags(TRUE, TRUE));

		// For everybody, except client, which contains authorative copy
		E->Spawn_Write(Packet, FALSE);
		if (E->s_flags.is(M_SPAWN_UPDATE))
			E->UPDATE_Write(Packet);
		SendBroadcast(CL->ID, Packet, net_flags(TRUE, TRUE));
	}
	else
	{
		E->Spawn_Write(Packet, FALSE);
		if (E->s_flags.is(M_SPAWN_UPDATE))
			E->UPDATE_Write(Packet);
		ClientID clientID;
		clientID.set(0);
		SendBroadcast(clientID, Packet, net_flags(TRUE, TRUE));
	}
	if (!tpExistedEntity)
	{
		game->OnPostCreate(E->ID);
	};

	return E;
}
