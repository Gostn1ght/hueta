////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_online_offline_group.cpp
//	Created 	: 25.10.2005
//  Modified 	: 25.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife Online Offline Group class
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "ai_space.h"
#include "alife_simulator.h"
#include "game_sv_single.h"
#include "alife_object_registry.h"
#include "alife_graph_registry.h"
#include "alife_schedule_registry.h"
#include "game_level_cross_table.h"
#include "alife_online_offline_group_brain.h"
#include "level_graph.h"
#include "alife_monster_movement_manager.h"
#include "alife_monster_detail_path_manager.h"

#pragma warning(push)
#pragma warning(disable:4995)
#include <malloc.h>
#pragma warning(pop)

extern void setup_location_types_line(GameGraph::TERRAIN_VECTOR& m_vertex_types, LPCSTR string);

CSE_ALifeItemWeapon* CSE_ALifeOnlineOfflineGroup::tpfGetBestWeapon(ALife::EHitType& tHitType, float& fHitPower)
{
	return (0);
}

ALife::EMeetActionType CSE_ALifeOnlineOfflineGroup::tfGetActionType(CSE_ALifeSchedulable* tpALifeSchedulable,
                                                                    int iGroupIndex, bool bMutualDetection)
{
	return (ALife::eMeetActionTypeIgnore);
}

bool CSE_ALifeOnlineOfflineGroup::bfActive()
{
	return (!m_bOnline && !m_members.empty());
}

CSE_ALifeDynamicObject* CSE_ALifeOnlineOfflineGroup::tpfGetBestDetector()
{
	return (0);
}

bool CSE_ALifeOnlineOfflineGroup::need_update(CSE_ALifeDynamicObject* object)
{
	return true;
}

void CSE_ALifeOnlineOfflineGroup::update()
{
    try
    {
        m_members.begin(); // force actualize
        if (m_bOnline && !m_members.empty())
        {
            MEMBER* commander = (*m_members.begin()).second;
            if (commander)
            {
                o_Position = commander->o_Position;
                m_tNodeID = commander->m_tNodeID;
                m_tGraphID = commander->m_tGraphID;
            }
        }
        if (!bfActive())
            return;

        brain().update();

        MEMBERS::iterator I = m_members.begin();
        MEMBERS::iterator E = m_members.end();
        for (; I != E; ++I)
        {
            MEMBER* ptr = ((*I).second);
            if (ptr)
            {
                ptr->o_Position = o_Position;
                ptr->m_tNodeID = m_tNodeID;
                ptr->m_tGraphID = m_tGraphID;
                ptr->m_fDistance = m_fDistance;
            }

        }
    }
    catch (...)
    {

    }
}

void CSE_ALifeOnlineOfflineGroup::on_location_change() const
{
	brain().on_location_change();
}


void CSE_ALifeOnlineOfflineGroup::register_member_wid(ALife::WorldEntityId member_wid)
{
	if (member_wid == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		return;
	if (m_members.find(member_wid) != m_members.end())
		return;
	CSE_ALifeDynamicObject* object = ai().alife().objects().object_by_world_id(member_wid, true);
	if (!object)
		return;
	CSE_ALifeMonsterAbstract* monster = smart_cast<CSE_ALifeMonsterAbstract*>(object);
	VERIFY(monster);
	if (!monster)
		return;
	VERIFY(monster->g_Alive());

	bool empty = m_members.empty();
	if (!object->m_bOnline)
	{
		if (m_bOnline)
		{
			object->switch_online();
			VERIFY(object->m_parent_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID);
			alife().graph().level().remove(object);
		}
		else
		{
			alife().graph().remove(object, object->m_tGraphID);
			alife().scheduled().remove(object);
		}
	}
	else
	{
		if (!m_bOnline)
		{
			switch_online();
		}
		VERIFY(object->m_parent_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID);
		alife().graph().level().remove(object);
	}
	VERIFY((monster->m_group_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID) || (monster->m_group_world_id == m_world_id));
	monster->m_group_world_id = m_world_id;
	monster->m_group_id = ID;
	m_members.insert(std::make_pair(member_wid, monster));

	if (!empty)
		return;

	o_Position = monster->o_Position;
	m_tNodeID = monster->m_tNodeID;
	m_tGraphID = monster->m_tGraphID;
	m_fGoingSpeed = monster->m_fGoingSpeed;
	m_fCurrentLevelGoingSpeed = monster->m_fCurrentLevelGoingSpeed;
	m_flags.set(flUsedAI_Locations,TRUE);
	alife().graph().update(this);
}

void CSE_ALifeOnlineOfflineGroup::register_member(ALife::_OBJECT_ID member_id)
{
	CSE_ALifeDynamicObject* object = ai().alife().objects().object_by_net_id(member_id, true);
	if (!object)
		return;
	register_member_wid(object->m_world_id);
}

void CSE_ALifeOnlineOfflineGroup::unregister_member_wid(ALife::WorldEntityId member_wid)
{
	CALifeGraphRegistry& graph = alife().graph();

	MEMBERS::iterator I = m_members.find(member_wid);
	if (I == m_members.end())
		return;
	VERIFY((*I).second->m_group_world_id == m_world_id);
	(*I).second->m_group_world_id = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
	(*I).second->m_group_id = 0xffff;

	graph.update((*I).second);
	alife().scheduled().add((*I).second);
	m_members.erase(I);

	if (m_members.empty())
	{
		m_flags.set(flUsedAI_Locations,FALSE);
	}
}

void CSE_ALifeOnlineOfflineGroup::unregister_member(ALife::_OBJECT_ID member_id)
{
	CSE_ALifeDynamicObject* object = ai().alife().objects().object_by_net_id(member_id, true);
	if (object)
	{
		unregister_member_wid(object->m_world_id);
		return;
	}
	for (auto it = m_members.begin(); it != m_members.end(); ++it)
	{
		if (it->second && it->second->ID == member_id)
		{
			unregister_member_wid(it->first);
			return;
		}
	}
}

CSE_ALifeOnlineOfflineGroup::MEMBER* CSE_ALifeOnlineOfflineGroup::member_wid(ALife::WorldEntityId member_wid, bool no_assert)
{
	MEMBERS::iterator I = m_members.find(member_wid);
	if (I == m_members.end())
	{
		if (!no_assert)
			Msg("! There is no member with wid %llu in the OnlineOfflineGroup wid %llu",
			    static_cast<unsigned long long>(member_wid), static_cast<unsigned long long>(m_world_id));
		VERIFY(no_assert);
		return (0);
	}
	return ((*I).second);
}

CSE_ALifeOnlineOfflineGroup::MEMBER* CSE_ALifeOnlineOfflineGroup::member(ALife::_OBJECT_ID member_id, bool no_assert)
{
	CSE_ALifeDynamicObject* object = ai().alife().objects().object_by_net_id(member_id, true);
	if (object)
		return member_wid(object->m_world_id, no_assert);
	if (!no_assert)
		Msg("! There is no online member with net id %d in the OnlineOfflineGroup wid %llu",
		    member_id, static_cast<unsigned long long>(m_world_id));
	VERIFY(no_assert);
	return (0);
}

bool CSE_ALifeOnlineOfflineGroup::synchronize_location()
{
    m_members.begin(); // force actualize
	if (m_bOnline && !m_members.empty())
	{
		MEMBER* member = (*m_members.begin()).second;
        if (member)
        {
            o_Position = member->o_Position;
            m_tNodeID = member->m_tNodeID;
            m_tGraphID = member->m_tGraphID;
            m_fDistance = member->m_fDistance;
        }
	}

	return (true);
}

void CSE_ALifeOnlineOfflineGroup::try_switch_online()
{
	if (m_members.empty())
		return;

	if (!can_switch_online())
		return;

	if (!can_switch_offline())
	{
		inherited1::try_switch_online();
		return;
	}
	MEMBERS::iterator I = m_members.begin();
	MEMBERS::iterator E = m_members.end();
	for (; I != E; ++I)
	{
		VERIFY3((*I).second->g_Alive(), "Incorrect situation : some of the OnlineOffline group members is dead",
		        (*I).second->name_replace());
		VERIFY3((*I).second->can_switch_online(),
		        "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their personal properties",
		        (*I).second->name_replace());
		VERIFY3((*I).second->can_switch_offline(),
		        "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their personal properties",
		        (*I).second->name_replace());
		if (netcoop_nearest_actor_distance((*I).second->o_Position) > alife().online_distance())
		{
			continue;
		}
		inherited1::try_switch_online();
		return;
	}
	on_failed_switch_online();
}

void CSE_ALifeOnlineOfflineGroup::try_switch_offline()
{
	if (m_members.empty())
		return;

	if (!can_switch_offline())
		return;

	if (!can_switch_online())
	{
		alife().switch_offline(this);
		return;
	}

	MEMBERS::iterator I = m_members.begin();
	MEMBERS::iterator E = m_members.end();
	for (; I != E; ++I)
	{
		VERIFY3((*I).second->g_Alive(), "Incorrect situation : some of the OnlineOffline group members is dead",
		        (*I).second->name_replace());
		VERIFY3((*I).second->can_switch_offline(),
		        "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their personal properties",
		        (*I).second->name_replace());
		VERIFY3((*I).second->can_switch_online(),
		        "Incorrect situation : some of the OnlineOffline group members cannot be switched online due to their personal properties",
		        (*I).second->name_replace());

		if (netcoop_nearest_actor_distance((*I).second->o_Position) <= alife().offline_distance())
			return;
		if ((*I).second->ID != lostzone::world_id::INVALID_NET_ENTITY_ID && netcoop_combat_pinned((*I).second->ID))
			return;
	}

	alife().switch_offline(this);
}

void CSE_ALifeOnlineOfflineGroup::switch_online()
{
	R_ASSERT(!m_bOnline);
	m_bOnline = true;

	MEMBERS::iterator I = m_members.begin();
	MEMBERS::iterator E = m_members.end();
	for (; I != E; ++I)
	{
		if ((*I).second->m_bOnline == false)
			alife().add_online((*I).second, false);
	}

	alife().scheduled().remove(this);
	alife().graph().remove(this, m_tGraphID, false);
}

void CSE_ALifeOnlineOfflineGroup::switch_offline()
{
	R_ASSERT(m_bOnline);
	m_bOnline = false;

	if (!m_members.empty())
	{
		MEMBER* member = (*m_members.begin()).second;

		member->synchronize_location();

		o_Position = member->o_Position;
		m_tNodeID = member->m_tNodeID;
		m_tGraphID = member->m_tGraphID;
		m_fDistance = member->m_fDistance;
	}

	MEMBERS::iterator I = m_members.begin();
	MEMBERS::iterator E = m_members.end();
	for (; I != E; ++I)
	{
		if ((*I).second->m_bOnline == true)
		{
			(*I).second->clear_client_data();
			alife().remove_online((*I).second, false);
		}
	}

	alife().scheduled().add(this);
	alife().graph().add(this, m_tGraphID, false);
}

bool CSE_ALifeOnlineOfflineGroup::redundant() const
{
	return (m_members.empty());
}

void CSE_ALifeOnlineOfflineGroup::notify_on_member_death(MEMBER* member)
{
	if (member)
		unregister_member_wid(member->m_world_id);
}

void CSE_ALifeOnlineOfflineGroup::on_before_register()
{
	m_tGraphID = GameGraph::_GRAPH_ID(-1);
	m_flags.set(flUsedAI_Locations,FALSE);
}

void CSE_ALifeOnlineOfflineGroup::on_after_game_load()
{
	if (m_member_world_ids.empty())
		return;

	ALife::WORLD_ID_VECTOR temp;
	temp.swap(m_member_world_ids);
	m_members.clear();
	m_legacy_member_ids.clear();

	for (ALife::WorldEntityId wid : temp)
		register_member_wid(wid);
}

ALife::WorldEntityId CSE_ALifeOnlineOfflineGroup::commander_world_id() const
{
	if (!m_members.empty())
		return (*m_members.begin()).first;
	return lostzone::world_id::INVALID_WORLD_ENTITY_ID;
}

ALife::_OBJECT_ID CSE_ALifeOnlineOfflineGroup::commander_id()
{
	if (!m_members.empty() && (*m_members.begin()).second)
		return (*m_members.begin()).second->ID;
	return 0xffff;
}

CSE_ALifeOnlineOfflineGroup::MEMBERS const& CSE_ALifeOnlineOfflineGroup::squad_members() const
{
	return m_members;
}

u32 CSE_ALifeOnlineOfflineGroup::npc_count() const
{
	return m_members.size();
}

void CSE_ALifeOnlineOfflineGroup::clear_location_types()
{
	m_tpaTerrain.clear();
	MEMBERS::iterator I = m_members.begin();
	MEMBERS::iterator E = m_members.end();
	for (; I != E; ++I)
	{
		(*I).second->m_tpaTerrain.clear();
	}
}


void CSE_ALifeOnlineOfflineGroup::add_location_type(LPCSTR mask)
{
	setup_location_types_line(m_tpaTerrain, mask);
	MEMBERS::iterator I = m_members.begin();
	MEMBERS::iterator E = m_members.end();
	for (; I != E; ++I)
	{
		setup_location_types_line((*I).second->m_tpaTerrain, mask);
	}
}

void CSE_ALifeOnlineOfflineGroup::force_change_position(Fvector position)
{
	u32 new_level_vertex = ai().level_graph().vertex_id(position);
	GameGraph::_GRAPH_ID new_graph_vertex = ai().cross_table().vertex(new_level_vertex).game_vertex_id();
	o_Position = position;
	m_tNodeID = new_level_vertex;
	if (m_tGraphID != new_graph_vertex)
	{
		alife().graph().change(this, m_tGraphID, new_graph_vertex);
	}

	//m_tGraphID				= new_graph_vertex;
}

void CSE_ALifeOnlineOfflineGroup::on_failed_switch_online()
{
	MEMBERS::const_iterator I = m_members.begin();
	MEMBERS::const_iterator E = m_members.end();
	for (; I != E; ++I)
	{
		(*I).second->clear_client_data();
	}
}
