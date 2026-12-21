////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_simulator_base.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator base class
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "alife_simulator_base.h"
#include "alife_simulator_header.h"
#include "alife_time_manager.h"
#include "alife_spawn_registry.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_schedule_registry.h"
#include "alife_story_registry.h"
#include "alife_smart_terrain_registry.h"
#include "alife_group_registry.h"
#include "alife_registry_container.h"
#include "xrserver.h"
#include "level_graph.h"
#include "inventory_upgrade_manager.h"
#include "level.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "netcoop.h"
#include "netcoop_corpse_inventory.h"

#pragma warning(push)
#pragma warning(disable:4995)
#include <malloc.h>
#pragma warning(pop)

using namespace ALife;

CALifeSimulatorBase::CALifeSimulatorBase(xrServer* server, LPCSTR section)
{
	m_server = server;
	m_initialized = false;
	m_header = 0;
	m_time_manager = 0;
	m_spawns = 0;
	m_objects = 0;
	m_graph_objects = 0;
	m_scheduled = 0;
	m_story_objects = 0;
	m_smart_terrains = 0;
	m_groups = 0;
	m_registry_container = 0;
	m_upgrade_manager = 0;

	random().seed(u32(CPU::QPC() & 0xffffffff));
	m_can_register_objects = true;
}

CALifeSimulatorBase::~CALifeSimulatorBase()
{
	VERIFY(!m_initialized);
}

void CALifeSimulatorBase::destroy()
{
	unload();
}

void CALifeSimulatorBase::unload()
{
	xr_delete(m_objects);
	xr_delete(m_header);
	xr_delete(m_time_manager);
	xr_delete(m_spawns);
	xr_delete(m_graph_objects);
	xr_delete(m_scheduled);
	xr_delete(m_story_objects);
	xr_delete(m_smart_terrains);
	xr_delete(m_groups);
	xr_delete(m_registry_container);
	xr_delete(m_upgrade_manager);
	m_initialized = false;

	if (g_pGameLevel)
		Level().OnAlifeSimulatorUnLoaded();
}

void CALifeSimulatorBase::reload(LPCSTR section)
{
	m_header = xr_new<CALifeSimulatorHeader>(section);
	m_time_manager = xr_new<CALifeTimeManager>(section);
	m_spawns = xr_new<CALifeSpawnRegistry>(section);
	m_objects = xr_new<CALifeObjectRegistry>(section);
	m_graph_objects = xr_new<CALifeGraphRegistry>();
	m_scheduled = xr_new<CALifeScheduleRegistry>();
	m_story_objects = xr_new<CALifeStoryRegistry>();
	m_smart_terrains = xr_new<CALifeSmartTerrainRegistry>();
	m_groups = xr_new<CALifeGroupRegistry>();
	m_registry_container = xr_new<CALifeRegistryContainer>();
	m_upgrade_manager = xr_new<inventory::upgrade::Manager>();
	m_initialized = true;
}

CSE_Abstract* CALifeSimulatorBase::spawn_item(LPCSTR section, const Fvector& position, u32 level_vertex_id,
                                              GameGraph::_GRAPH_ID game_vertex_id, u16 parent_id, bool registration)
{
	ALife::WorldEntityId parent_wid = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
	if (parent_id != 0xffff)
	{
		if (CSE_ALifeDynamicObject* p = objects().object_by_net_id(parent_id, true))
			parent_wid = p->m_world_id;
	}
	CSE_Abstract* abstract = spawn_item_parent_world_id(section, position, level_vertex_id, game_vertex_id, parent_wid, registration);
	if (abstract && !registration && parent_id != 0xffff)
		abstract->ID_Parent = parent_id;
	return abstract;
}

CSE_Abstract* CALifeSimulatorBase::spawn_item_parent_world_id(LPCSTR section, const Fvector& position,
                                                              u32 level_vertex_id, GameGraph::_GRAPH_ID game_vertex_id,
                                                              ALife::WorldEntityId parent_world_id, bool registration)
{
	CSE_Abstract* abstract = F_entity_Create(section);
	R_ASSERT3(abstract, "Cannot find item with section", section);

	abstract->s_name = section;
	//.	abstract->s_gameid			= u8(GAME_SINGLE);
	abstract->s_RP = 0xff;
	// Stage B: Offline A-Life spawns do NOT claim NetEntityId slots until add_online/Process_spawn.
	abstract->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
	abstract->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
	abstract->ID_Phantom = 0xffff;
	abstract->m_world_id = objects().allocate_world_id(false);
	abstract->m_parent_world_id = parent_world_id;
	if (parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
	{
		if (CSE_ALifeDynamicObject* p = objects().object_by_world_id(parent_world_id, true))
		{
			if (p->m_bOnline && p->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
				abstract->ID_Parent = p->ID;
		}
	}
	abstract->o_Position = position;
	abstract->m_wVersion = SPAWN_VERSION;

	string256 s_name_replace;
	char wid_buf[24];
	lostzone::world_id::format_world_id(abstract->m_world_id, wid_buf, sizeof(wid_buf));
	xr_sprintf(s_name_replace, "%s_%s", *abstract->s_name, wid_buf);
	abstract->set_name_replace(s_name_replace);

	CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(abstract);
	VERIFY(dynamic_object);

	//оружие спавним с полным магазинои
	CSE_ALifeItemWeapon* weapon = smart_cast<CSE_ALifeItemWeapon*>(dynamic_object);
	if (weapon)
		weapon->a_elapsed = weapon->get_ammo_magsize();

	dynamic_object->m_tNodeID = level_vertex_id;
	dynamic_object->m_tGraphID = game_vertex_id;
	dynamic_object->m_tSpawnID = u16(-1);

	if (registration)
		register_object(dynamic_object, true);

	dynamic_object->spawn_supplies();
	dynamic_object->on_spawn();

	//	Msg							("LSS : SPAWN : [%s],[%s], level %s",*dynamic_object->s_name,dynamic_object->name_replace(),*ai().game_graph().header().level(ai().game_graph().vertex(dynamic_object->m_tGraphID)->level_id()).name());
	return (dynamic_object);
}

CSE_Abstract* CALifeSimulatorBase::create(CSE_ALifeGroupAbstract* tpALifeGroupAbstract, CSE_ALifeDynamicObject* j)
{
	NET_Packet tNetPacket;
	LPCSTR S = pSettings->r_string(tpALifeGroupAbstract->base()->s_name, "monster_section");
	CSE_Abstract* l_tpAbstract = F_entity_Create(S);
	R_ASSERT2(l_tpAbstract, "Can't create entity.");
	CSE_ALifeDynamicObject* k = smart_cast<CSE_ALifeDynamicObject*>(l_tpAbstract);
	R_ASSERT2(k, "Non-ALife object in the 'game.spawn'");

	j->Spawn_Write(tNetPacket,TRUE);
	k->Spawn_Read(tNetPacket);
	tNetPacket.w_begin(M_UPDATE);
	j->UPDATE_Write(tNetPacket);
	u16 id;
	tNetPacket.r_begin(id);
	k->UPDATE_Read(tNetPacket);
	k->s_name = S;
	k->m_tSpawnID = j->m_tSpawnID;
	k->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
	k->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
	k->m_world_id = objects().allocate_world_id(false);
	k->m_bDirectControl = false;
	k->m_bALifeControl = true;

	string256 s_name_replace;
	char wid_buf[24];
	lostzone::world_id::format_world_id(k->m_world_id, wid_buf, sizeof(wid_buf));
	xr_sprintf(s_name_replace, "%s_%s", *k->s_name, wid_buf);
	k->set_name_replace(s_name_replace);

	register_object(k, true);
	k->spawn_supplies();
	k->on_spawn();
	return (k);
}

void CALifeSimulatorBase::create(CSE_ALifeDynamicObject*& i, CSE_ALifeDynamicObject* j, const _SPAWN_ID& tSpawnID)
{
	CSE_Abstract* tpSE_Abstract = F_entity_Create(*j->s_name);
	R_ASSERT3(tpSE_Abstract, "Cannot find item with section", *j->s_name);
	i = smart_cast<CSE_ALifeDynamicObject*>(tpSE_Abstract);
	R_ASSERT2(i, "Non-ALife object in the 'game.spawn'");

	NET_Packet tNetPacket;
	j->Spawn_Write(tNetPacket,TRUE);
	i->Spawn_Read(tNetPacket);
	tNetPacket.w_begin(M_UPDATE);
	j->UPDATE_Write(tNetPacket);
	u16 id;
	tNetPacket.r_begin(id);
	i->UPDATE_Read(tNetPacket);

	R_ASSERT3(!(i->used_ai_locations()) || (i->m_tNodeID != u32(-1)), "Invalid vertex for object ", i->name_replace());

	i->m_tSpawnID = tSpawnID;
	i->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
	i->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
	if (!graph().actor() && smart_cast<CSE_ALifeCreatureActor*>(i))
	{
		i->m_world_id = objects().allocate_world_id(true);
	}
	else
	{
		i->m_world_id = objects().allocate_world_id(false);
	}

	register_object(i, true);
	i->m_bALifeControl = true;

	CSE_ALifeMonsterAbstract* monster = smart_cast<CSE_ALifeMonsterAbstract*>(i);
	if (monster)
		graph().assign(monster);

	CSE_ALifeGroupAbstract* group = smart_cast<CSE_ALifeGroupAbstract*>(i);
	if (group)
	{
		group->m_tpMembers.resize(group->m_wCount);
		group->m_member_world_ids.clear();
		group->m_member_world_ids.reserve(group->m_wCount);
		OBJECT_IT I = group->m_tpMembers.begin();
		OBJECT_IT E = group->m_tpMembers.end();
		for (; I != E; ++I)
		{
			CSE_Abstract* object = create(group, j);
			*I = object->ID;
			group->m_member_world_ids.push_back(object->m_world_id);
		}
	}
	else
		i->spawn_supplies();

	i->on_spawn();
}

void CALifeSimulatorBase::create(CSE_ALifeObject* object)
{
	CSE_ALifeDynamicObject* dynamic_object = smart_cast<CSE_ALifeDynamicObject*>(object);
	if (!dynamic_object)
		return;

	if (!dynamic_object->can_save())
	{
		dynamic_object->m_bALifeControl = false;
		return;
	}
	VERIFY(dynamic_object->m_bOnline);

#ifdef DEBUG
	//	Msg							("Creating object from client spawn [%d][%d][%s][%s]",dynamic_object->ID,dynamic_object->ID_Parent,dynamic_object->name(),dynamic_object->name_replace());
#endif

	if (dynamic_object->m_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		dynamic_object->m_world_id = objects().allocate_world_id(dynamic_object->ID == 0);

	if (0xffff != dynamic_object->ID_Parent)
	{
		u16 id = dynamic_object->ID_Parent;
		CSE_ALifeDynamicObject* parent = objects().object_by_net_id(id, true);
		VERIFY(parent);
		if (parent)
		{
			dynamic_object->m_tGraphID = parent->m_tGraphID;
			dynamic_object->o_Position = parent->o_Position;
			dynamic_object->m_tNodeID = parent->m_tNodeID;
			const ALife::WorldEntityId pwid = parent->m_world_id;
			dynamic_object->m_parent_world_id = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
			dynamic_object->ID_Parent = 0xffff;
			register_object(dynamic_object, true);
			dynamic_object->ID_Parent = id;
			dynamic_object->m_parent_world_id = pwid;
			if (std::find(parent->m_children_world_ids.begin(), parent->m_children_world_ids.end(), dynamic_object->m_world_id) == parent->m_children_world_ids.end())
				parent->m_children_world_ids.push_back(dynamic_object->m_world_id);
		}
		else
			register_object(dynamic_object, true);
	}
	else
		register_object(dynamic_object, true);
	if (dynamic_object->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
		server().bind_net_world_id(dynamic_object->ID, dynamic_object->m_world_id);
}

void CALifeSimulatorBase::release(CSE_Abstract* abstract, bool alife_query)
{
#ifdef DEBUG
	if (psAI_Flags.test(aiALife)) {
		Msg							("[LSS] Releasing object [%s][%s][%d][%x]",abstract->name_replace(),*abstract->s_name,abstract->ID,smart_cast<void*>(abstract));
	}
#endif
	CSE_ALifeDynamicObject* object = (abstract->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		? objects().object_by_world_id(abstract->m_world_id, true)
		: objects().object_by_net_id(abstract->ID, true);
	VERIFY(object);
	if (!object)
		return;

	// Offline script cleanup has no network reject event. Detach the existing
	// items into the graph at the body's position before unregistering it.
	const auto creature = smart_cast<CSE_ALifeCreatureAbstract*>(object);
	// Owner 2026-10-06: a removed corpse takes its loot with it (nothing stays
	// on the ground); dropping it is kept behind -netcoop_corpse_drop.
	if (netcoop::enabled() && netcoop::corpse_loot_drops() && creature && creature->get_health() <= 0.f &&
		!smart_cast<CSE_ALifeCreatureActor*>(object) && !object->m_children_world_ids.empty())
	{
		if (!alife_query || object->m_bOnline)
		{
			Msg("! [Lost Zone] Body wid=%llu retained: online inventory requires server detach",
			    static_cast<unsigned long long>(object->m_world_id));
			return;
		}
		ALife::WORLD_ID_VECTOR to_detach = object->m_children_world_ids;
		bool all_ok = true;
		for (ALife::WorldEntityId child_wid : to_detach)
		{
			auto child = objects().object_by_world_id(child_wid, true);
			if (!child || child->m_parent_world_id != object->m_world_id || child->m_bOnline ||
				!smart_cast<CSE_ALifeInventoryItem*>(child))
			{
				all_ok = false;
				break;
			}
		}
		if (all_ok)
		{
			for (ALife::WorldEntityId child_wid : to_detach)
			{
				auto child = objects().object_by_world_id(child_wid, true);
				if (child)
					graph().detach(*object, smart_cast<CSE_ALifeInventoryItem*>(child),
					               object->m_tGraphID, true, true);
			}
		}
		if (!all_ok || !object->m_children_world_ids.empty())
		{
			Msg("! [Lost Zone] Body wid=%llu retained: offline inventory detach is incomplete",
			    static_cast<unsigned long long>(object->m_world_id));
			return;
		}
	}

	if (!object->m_children_world_ids.empty())
	{
		const ALife::WORLD_ID_VECTOR children_copy = object->m_children_world_ids;
		for (ALife::WorldEntityId child_wid : children_copy)
		{
			CSE_ALifeDynamicObject* child = objects().object_by_world_id(child_wid, true);
			if (!child)
			{
				Msg("! [CALifeSimulatorBase::release] Object [wid=%llu][%s] has non-existent child [wid=%llu]",
				    static_cast<unsigned long long>(object->m_world_id), object->name_replace(),
				    static_cast<unsigned long long>(child_wid));
				continue;
			}

			release(child, alife_query);
		}
	}

	unregister_object(object, alife_query);

	object->m_bALifeControl = false;

	if (alife_query)
	{
		if (abstract->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
			server().entity_Destroy(abstract);
		else
			F_entity_Destroy(abstract);
	}
}

void CALifeSimulatorBase::append_item_vector(OBJECT_VECTOR& tObjectVector, ITEM_P_VECTOR& tItemList)
{
	OBJECT_IT I = tObjectVector.begin();
	OBJECT_IT E = tObjectVector.end();
	for (; I != E; ++I)
	{
		CSE_ALifeInventoryItem* l_tpALifeInventoryItem = smart_cast<CSE_ALifeInventoryItem*>(objects().object(*I));
		if (l_tpALifeInventoryItem)
			tItemList.push_back(l_tpALifeInventoryItem);
	}
}

void CALifeSimulatorBase::assign_death_position(CSE_ALifeCreatureAbstract* tpALifeCreatureAbstract,
                                                GameGraph::_GRAPH_ID tGraphID, CSE_ALifeSchedulable* tpALifeSchedulable)
{
	tpALifeCreatureAbstract->set_health(0.f);

	if (tpALifeSchedulable)
	{
		CSE_ALifeAnomalousZone* l_tpALifeAnomalousZone = smart_cast<CSE_ALifeAnomalousZone*>(tpALifeSchedulable);
		if (l_tpALifeAnomalousZone)
		{
			spawns().assign_artefact_position(l_tpALifeAnomalousZone, tpALifeCreatureAbstract);
			CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract = smart_cast<CSE_ALifeMonsterAbstract*>(
				tpALifeCreatureAbstract);
			if (l_tpALifeMonsterAbstract)
				l_tpALifeMonsterAbstract->m_tPrevGraphID = l_tpALifeMonsterAbstract->m_tNextGraphID =
					l_tpALifeMonsterAbstract->m_tGraphID;
			return;
		}
	}

	CGameGraph::const_spawn_iterator i, e;
	ai().game_graph().begin_spawn(tGraphID, i, e);
	VERIFY(e == i + ai().game_graph().vertex(tGraphID)->death_point_count());
	i += (e != i) ? random().random(s32(e - i)) : 0;
	tpALifeCreatureAbstract->m_tGraphID = tGraphID;
#ifdef DEBUG
	if (psAI_Flags.test(aiALife)) {
		Msg									("[LSS] Generated death position %s[%f][%f][%f] -> [%f][%f][%f] : [%d]",tpALifeCreatureAbstract->name_replace(),VPUSH(tpALifeCreatureAbstract->o_Position),VPUSH((*i).level_point()),(*i).level_vertex_id());
	}
#endif
	tpALifeCreatureAbstract->o_Position = (*i).level_point();
	tpALifeCreatureAbstract->m_tNodeID = (*i).level_vertex_id();
	R_ASSERT2(
		(ai().game_graph().vertex(tGraphID)->level_id() != graph().level().level_id()) || ai().level_graph().
		valid_vertex_id(tpALifeCreatureAbstract->m_tNodeID), "Invalid vertex");
	tpALifeCreatureAbstract->m_fDistance = (*i).distance();
	CSE_ALifeMonsterAbstract* l_tpALifeMonsterAbstract = smart_cast<CSE_ALifeMonsterAbstract*>(tpALifeCreatureAbstract);
	if (l_tpALifeMonsterAbstract)
		l_tpALifeMonsterAbstract->m_tPrevGraphID = l_tpALifeMonsterAbstract->m_tNextGraphID = l_tpALifeMonsterAbstract->
			m_tGraphID;
}

shared_str CALifeSimulatorBase::level_name() const
{
	return (ai().game_graph().header().level(ai().level_graph().level_id()).name());
}
