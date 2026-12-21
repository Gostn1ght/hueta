////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_monster_base.cpp
//	Created 	: 07.02.2007
//  Modified 	: 07.02.2007
//	Author		: Dmitriy Iassenev
//	Description : ALife mnster base class
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "alife_simulator.h"
#include "xrServer.h"
#include "alife_monster_brain.h"

void CSE_ALifeMonsterBase::on_spawn()
{
	inherited1::on_spawn();

	if (!pSettings->line_exist(s_name, "Spawn_Inventory_Item_Section"))
		return;

	LPCSTR item_section = pSettings->r_string(s_name, "Spawn_Inventory_Item_Section");
	float spawn_probability = pSettings->r_float(s_name, "Spawn_Inventory_Item_Probability");
	float probability = randF();
	if ((probability >= spawn_probability) && !fsimilar(spawn_probability, 1.f))
		return;

	CSE_Abstract* spawned = alife().spawn_item_parent_world_id(item_section, o_Position, m_tNodeID, m_tGraphID, m_world_id);
	if (spawned && ID != lostzone::world_id::INVALID_NET_ENTITY_ID && spawned->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
		spawned->ID_Parent = ID;
}

extern void add_online_impl(CSE_ALifeDynamicObject* object, const bool& update_registries);

void CSE_ALifeMonsterBase::add_online(const bool& update_registries)
{
	add_online_impl(this, update_registries);
	brain().on_switch_online();
}

extern void add_offline_impl(CSE_ALifeDynamicObject* object, const xr_vector<ALife::WorldEntityId>& saved_children,
                             const bool& update_registries);

void CSE_ALifeMonsterBase::add_offline(const xr_vector<ALife::WorldEntityId>& saved_children,
                                       const bool& update_registries)
{
	add_offline_impl(this, saved_children, update_registries);
	brain().on_switch_offline();
}
