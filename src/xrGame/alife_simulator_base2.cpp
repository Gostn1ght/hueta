////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_simulator_base2.cpp
//	Created 	: 25.12.2002
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife Simulator base class
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "alife_simulator_base.h"
#include "relation_registry.h"
#include "alife_registry_wrappers.h"
#include "xrServer_Objects_ALife_Items.h"
#include "alife_graph_registry.h"
#include "alife_object_registry.h"
#include "alife_story_registry.h"
#include "alife_schedule_registry.h"
#include "alife_smart_terrain_registry.h"
#include "alife_group_registry.h"

using namespace ALife;

void CALifeSimulatorBase::register_object(CSE_ALifeDynamicObject* object, bool add_object)
{
	object->on_before_register();

	if (add_object)
		objects().add(object);

	graph().update(object);
	scheduled().add(object);
	story_objects().add(object->m_story_id, object);
	smart_terrains().add(object);
	groups().add(object);

	setup_simulator(object);

	CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(object);
	if (item && item->attached())
	{
		CSE_ALifeDynamicObject* II = (item->base()->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			? objects().object_by_world_id(item->base()->m_parent_world_id, true)
			: objects().object_by_net_id(item->base()->ID_Parent, true);
		if (II)
		{
			if (item->base()->ID != lostzone::world_id::INVALID_NET_ENTITY_ID &&
				II->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
			{
				if (std::find(II->children.begin(), II->children.end(), item->base()->ID) == II->children.end())
					II->children.push_back(item->base()->ID);
			}
			if (item->base()->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			{
				item->base()->m_parent_world_id = II->m_world_id;
				if (std::find(II->m_children_world_ids.begin(), II->m_children_world_ids.end(), item->base()->m_world_id) == II->m_children_world_ids.end())
					II->m_children_world_ids.push_back(item->base()->m_world_id);
			}
			II->attach(item, true, false);
		}
		else
		{
			item->base()->m_parent_world_id = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
			item->base()->ID_Parent = lostzone::world_id::INVALID_NET_ENTITY_ID;
		}
	}

	if (can_register_objects())
		object->on_register();
}

void CALifeSimulatorBase::unregister_object(CSE_ALifeDynamicObject* object, bool alife_query)
{
	object->on_unregister();

	CSE_ALifeInventoryItem* item = smart_cast<CSE_ALifeInventoryItem*>(object);
	if (item && item->attached())
	{
		CSE_ALifeDynamicObject* parent = (item->base()->m_parent_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			? objects().object_by_world_id(item->base()->m_parent_world_id, true)
			: objects().object_by_net_id(item->base()->ID_Parent, true);
		if (parent)
		{
			auto& p_wids = parent->m_children_world_ids;
			p_wids.erase(std::remove(p_wids.begin(), p_wids.end(), item->base()->m_world_id), p_wids.end());
			graph().detach(*parent, item, parent->m_tGraphID, alife_query);
		}
		item->base()->m_parent_world_id = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
	}

	objects().remove(object->m_world_id, true);
	story_objects().remove(object->m_story_id);
	smart_terrains().remove(object);
	groups().remove(object);

	if (!object->m_bOnline)
	{
		graph().remove(object, object->m_tGraphID);
		scheduled().remove(object);
	}
	else if (object->m_parent_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
	{
		graph().level().remove(object, !object->used_ai_locations());
	}
}

void CALifeSimulatorBase::on_death(CSE_Abstract* killed, CSE_Abstract* killer)
{
	typedef CSE_ALifeOnlineOfflineGroup::MEMBER GROUP_MEMBER;

	CSE_ALifeCreatureAbstract* creature = smart_cast<CSE_ALifeCreatureAbstract*>(killed);
	if (creature)
		creature->on_death(killer);

	GROUP_MEMBER* member = smart_cast<GROUP_MEMBER*>(killed);
	if (!member)
		return;

	if (member->m_group_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		return;

	groups().object(member->m_group_world_id).notify_on_member_death(member);
}
