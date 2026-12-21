////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_dynamic_object.cpp
//	Created 	: 27.10.2005
//  Modified 	: 27.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife dynamic object class
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "ai_space.h"
#include "script_engine.h"
#include "xrServer_Objects_ALife.h"
#include "alife_simulator.h"
#include "game_sv_single.h"
#include "alife_schedule_registry.h"
#include "alife_graph_registry.h"
#include "alife_object_registry.h"
#include "level_graph.h"
#include "game_level_cross_table.h"
#include "game_graph.h"
#include "xrServer.h"
#include "level.h"
#include "map_manager.h"

void CSE_ALifeDynamicObject::on_spawn()
{
#ifdef DEBUG
	//	Msg			("[LSS] spawning object [%d][%d][%s][%s]",ID,ID_Parent,name(),name_replace());
#endif
}

void CSE_ALifeDynamicObject::on_register()
{
	CSE_ALifeObject* object = this;
	while (object->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
	{
		CSE_ALifeObject* parent = ai().alife().objects().object_by_world_id(object->m_parent_world_id, true);
		if (!parent)
			break;
		object = parent;
	}

	if (!alife().graph().level().object(object->m_world_id, true))
		clear_client_data();

	if (ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
	{
		::luabind::functor<void> funct;
		if (ai().script_engine().functor("_G.CSE_ALifeDynamicObject_on_register", funct))
			funct((u16)ID);
	}
}

void CSE_ALifeDynamicObject::on_before_register()
{
}

void CSE_ALifeDynamicObject::on_unregister()
{
	if (ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
	{
		::luabind::functor<void> funct;
		if (ai().script_engine().functor("_G.CSE_ALifeDynamicObject_on_unregister", funct))
			funct((u16)ID);
		Level().MapManager().OnObjectDestroyNotify(ID);
	}
}

void CSE_ALifeDynamicObject::switch_online()
{
	R_ASSERT(!m_bOnline);
	m_bOnline = true;
	alife().add_online(this);
}

void CSE_ALifeDynamicObject::switch_offline()
{
	R_ASSERT(m_bOnline);
	m_bOnline = false;
	alife().remove_online(this);

	clear_client_data();
}

void CSE_ALifeDynamicObject::add_online(const bool& update_registries)
{
	if (!update_registries)
		return;

	alife().scheduled().remove(this);
	alife().graph().remove(this, m_tGraphID, false);
}

void CSE_ALifeDynamicObject::add_offline(const xr_vector<ALife::WorldEntityId>& saved_children,
                                         const bool& update_registries)
{
	if (!update_registries)
		return;

	alife().scheduled().add(this);
	alife().graph().add(this, m_tGraphID, false);
}

bool CSE_ALifeDynamicObject::synchronize_location()
{
	if (!ai().level_graph().valid_vertex_id(m_tNodeID)) return false;

	if (!ai().level_graph().valid_vertex_position(o_Position) || ai().level_graph().inside(
		ai().level_graph().vertex(m_tNodeID),
		o_Position))
		return (true);

	u32 const new_vertex_id = ai().level_graph().vertex(m_tNodeID, o_Position);
	if (!m_bOnline && !ai().level_graph().inside(new_vertex_id, o_Position))
		return (true);

	m_tNodeID = new_vertex_id;
	GameGraph::_GRAPH_ID tGraphID = ai().cross_table().vertex(m_tNodeID).game_vertex_id();
	if (tGraphID != m_tGraphID)
	{
		if (!m_bOnline)
		{
			Fvector position = o_Position;
			u32 level_vertex_id = m_tNodeID;
			alife().graph().change(this, m_tGraphID, tGraphID);
			if (ai().level_graph().inside(ai().level_graph().vertex(level_vertex_id), position))
			{
				level_vertex_id = m_tNodeID;
				o_Position = position;
			}
		}
		else
		{
			VERIFY(ai().game_graph().vertex(tGraphID)->level_id() == alife().graph().level().level_id());
			m_tGraphID = tGraphID;
		}
	}

	m_fDistance = ai().cross_table().vertex(m_tNodeID).distance();

	return (true);
}

void CSE_ALifeDynamicObject::try_switch_online()
{
	CSE_ALifeSchedulable* schedulable = smart_cast<CSE_ALifeSchedulable*>(this);
	// checking if the abstract monster has just died
	if (schedulable)
	{
		if (!schedulable->need_update(this))
		{
			if (alife().scheduled().object(m_world_id, true))
				alife().scheduled().remove(this);
		}
		else if (!alife().scheduled().object(m_world_id, true))
			alife().scheduled().add(this);
	}

	if (!can_switch_online())
	{
		on_failed_switch_online();
		return;
	}

	if (!can_switch_offline())
	{
		alife().switch_online(this);
		return;
	}

	if (netcoop_nearest_actor_distance(o_Position) > alife().online_distance())
	{
		on_failed_switch_online();
		return;
	}

	alife().switch_online(this);
}

void CSE_ALifeDynamicObject::try_switch_offline()
{
	if (!can_switch_offline())
		return;

	if (!can_switch_online())
	{
		alife().switch_offline(this);
		return;
	}

	if (netcoop_nearest_actor_distance(o_Position) <= alife().offline_distance())
		return;

	if (ID != lostzone::world_id::INVALID_NET_ENTITY_ID && netcoop_combat_pinned(ID))
		return;

	alife().switch_offline(this);
}

bool CSE_ALifeDynamicObject::redundant() const
{
	return (false);
}

/// ---------------------------- CSE_ALifeInventoryBox ---------------------------------------------

void CSE_ALifeInventoryBox::add_online(const bool& update_registries)
{
	CSE_ALifeDynamicObjectVisual* object = (this);

	NET_Packet tNetPacket;
	ClientID clientID;
	clientID.set(
		object->alife().server().GetServerClient() ? object->alife().server().GetServerClient()->ID.value() : 0);

	const ALife::WORLD_ID_VECTOR child_wids = object->m_children_world_ids;
	for (ALife::WorldEntityId child_wid : child_wids)
	{
		CSE_ALifeDynamicObject* l_tpALifeDynamicObject = ai().alife().objects().object_by_world_id(child_wid, true);
		if (!l_tpALifeDynamicObject)
			continue;
		CSE_ALifeInventoryItem* l_tpALifeInventoryItem = smart_cast<CSE_ALifeInventoryItem*>(l_tpALifeDynamicObject);
		if (!l_tpALifeInventoryItem)
			continue;
		l_tpALifeInventoryItem->base()->s_flags.or(M_SPAWN_UPDATE);
		CSE_Abstract* l_tpAbstract = smart_cast<CSE_Abstract*>(l_tpALifeInventoryItem);
		if (l_tpAbstract->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
			object->alife().server().entity_Destroy(l_tpAbstract);
		l_tpALifeDynamicObject->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
		l_tpALifeDynamicObject->ID_Parent = object->ID;
		l_tpALifeDynamicObject->o_Position = object->o_Position;
		l_tpALifeDynamicObject->m_tNodeID = object->m_tNodeID;
		CSE_Abstract* spawned = object->alife().server().Process_spawn(tNetPacket, clientID, FALSE, l_tpALifeInventoryItem->base());
		l_tpALifeDynamicObject->s_flags.and(u16(-1) ^ M_SPAWN_UPDATE);
		if (spawned && l_tpALifeDynamicObject->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
		{
			l_tpALifeDynamicObject->m_bOnline = true;
			if (std::find(object->children.begin(), object->children.end(), l_tpALifeDynamicObject->ID) == object->children.end())
				object->children.push_back(l_tpALifeDynamicObject->ID);
		}
		else
		{
			l_tpALifeDynamicObject->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
			l_tpALifeDynamicObject->m_bOnline = false;
		}
	}

	CSE_ALifeDynamicObjectVisual::add_online(update_registries);
}

void CSE_ALifeInventoryBox::add_offline(const xr_vector<ALife::WorldEntityId>& saved_children,
                                        const bool& update_registries)
{
	CSE_ALifeDynamicObjectVisual* object = (this);

	for (u32 i = 0, n = saved_children.size(); i < n; ++i)
	{
		CSE_ALifeDynamicObject* child = smart_cast<CSE_ALifeDynamicObject*>(
			ai().alife().objects().object_by_world_id(saved_children[i], true));
		if (!child)
		{
			Msg("[DO] can't switch child [wid=%llu] offline, it's null",
			    static_cast<unsigned long long>(saved_children[i]));
			continue;
		}
		child->m_bOnline = false;
		// Stage B: Offline inventory box children do NOT reserve NetEntityId slots.
		child->ID = lostzone::world_id::INVALID_NET_ENTITY_ID;
		child->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
		child->m_net_generation = 0;

		CSE_ALifeInventoryItem* inventory_item = smart_cast<CSE_ALifeInventoryItem*>(child);
		VERIFY2(inventory_item, "Non inventory item object has parent?!");

		if (!child->can_save())
		{
			object->alife().release(child);
			continue;
		}
		child->clear_client_data();
		object->alife().graph().add(child, child->m_tGraphID, false);
		alife().graph().remove(child, child->m_tGraphID);
		if (std::find(m_children_world_ids.begin(), m_children_world_ids.end(), child->m_world_id) == m_children_world_ids.end())
			m_children_world_ids.push_back(child->m_world_id);
		child->m_parent_world_id = m_world_id;
	}

	CSE_ALifeDynamicObjectVisual::add_offline(saved_children, update_registries);
}

void CSE_ALifeDynamicObject::clear_client_data()
{
#ifdef DEBUG
	if (!client_data.empty())
		Msg						("CSE_ALifeDynamicObject::switch_offline: client_data is cleared for [%d][%s]",ID,name_replace());
#endif // DEBUG
	if (!keep_saved_data_anyway())
		client_data.clear();
}

void CSE_ALifeDynamicObject::on_failed_switch_online()
{
	clear_client_data();
}
