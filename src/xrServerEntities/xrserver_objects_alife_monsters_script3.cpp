////////////////////////////////////////////////////////////////////////////
//	Module 		: xrServer_Objects_ALife_Monsters_script3.cpp
//	Created 	: 19.09.2002
//  Modified 	: 04.06.2003
//	Author		: Dmitriy Iassenev
//	Description : Server monsters for ALife simulator, script export, the second part
////////////////////////////////////////////////////////////////////////////

#include "pch_script.h"
#include "xrServer_Objects_ALife_Monsters.h"
#include "xrServer_script_macroses.h"

using namespace luabind;

#pragma optimize("s",on)
void CSE_ALifeCreatureActor::script_register(lua_State* L)
{
	module(L)[
		luabind_class_creature3(
			CSE_ALifeCreatureActor,
			"cse_alife_creature_actor",
			CSE_ALifeCreatureAbstract,
			CSE_ALifeTraderAbstract,
			CSE_PHSkeleton
		)
	];
}

void CSE_ALifeTorridZone::script_register(lua_State* L)
{
	module(L)[
		luabind_class_dynamic_alife2(
			CSE_ALifeTorridZone,
			"cse_torrid_zone",
			CSE_ALifeCustomZone,
			CSE_Motion
		)
	];
}

void CSE_ALifeZoneVisual::script_register(lua_State* L)
{
	module(L)[
		luabind_class_dynamic_alife2(
			CSE_ALifeZoneVisual,
			"cse_zone_visual",
			CSE_ALifeAnomalousZone,
			CSE_Visual
		)
	];
}

void CSE_ALifeCreaturePhantom::script_register(lua_State* L)
{
	module(L)[
		luabind_class_creature1(
			CSE_ALifeCreaturePhantom,
			"cse_alife_creature_phantom",
			CSE_ALifeCreatureAbstract
		)
	];
}

static SRotation* CSE_ALifeCreatureAbstract__o_torso(CSE_ALifeCreatureAbstract* self)
{
	return (&self->o_torso);
}

void CSE_ALifeCreatureAbstract::script_register(lua_State* L)
{
	module(L)[
		luabind_class_creature1(
			CSE_ALifeCreatureAbstract,
			"cse_alife_creature_abstract",
			CSE_ALifeDynamicObjectVisual
		)
		.def("health", &CSE_ALifeCreatureAbstract::get_health)
		.def("alive", &CSE_ALifeCreatureAbstract::g_Alive)
		.def_readwrite("team", &CSE_ALifeCreatureAbstract::s_team)
		.def_readwrite("squad", &CSE_ALifeCreatureAbstract::s_squad)
		.def_readwrite("group", &CSE_ALifeCreatureAbstract::s_group)
		.def("o_torso", &CSE_ALifeCreatureAbstract__o_torso)
	];
}

static u16 member_entry_net_id(const CSE_ALifeOnlineOfflineGroup::MEMBERS::value_type* entry)
{
	return (entry && entry->second) ? entry->second->ID : lostzone::world_id::INVALID_NET_ENTITY_ID;
}

static xr_string member_entry_world_id(const CSE_ALifeOnlineOfflineGroup::MEMBERS::value_type* entry)
{
	if (!entry) return "";
	char buf[24];
	lostzone::world_id::format_world_id(entry->first, buf, sizeof(buf));
	return xr_string(buf);
}

#ifdef XRGAME_EXPORTS
static void group_register_member_world_id(CSE_ALifeOnlineOfflineGroup* self, LPCSTR wid_str)
{
	ALife::WorldEntityId wid = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
	if (self && lostzone::world_id::parse_world_id(wid_str, wid))
		self->register_member_wid(wid);
}

static void group_unregister_member_world_id(CSE_ALifeOnlineOfflineGroup* self, LPCSTR wid_str)
{
	ALife::WorldEntityId wid = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
	if (self && lostzone::world_id::parse_world_id(wid_str, wid))
		self->unregister_member_wid(wid);
}

static xr_string group_commander_world_id(const CSE_ALifeOnlineOfflineGroup* self)
{
	if (!self) return "";
	char buf[24];
	lostzone::world_id::format_world_id(self->commander_world_id(), buf, sizeof(buf));
	return xr_string(buf);
}
#endif

void CSE_ALifeOnlineOfflineGroup::script_register(lua_State* L)
{
	module(L)[
		class_<MEMBERS::value_type>("MEMBERS__value_type")
		.property("id", &member_entry_net_id)
		.def("world_id", &member_entry_world_id)
		.def_readonly("object", &MEMBERS::value_type::second),

		luabind_class_online_offline_group2(
			CSE_ALifeOnlineOfflineGroup,
			"cse_alife_online_offline_group",
			CSE_ALifeDynamicObject,
			CSE_ALifeSchedulable
		)
#ifdef XRGAME_EXPORTS
		.def("register_member", &CSE_ALifeOnlineOfflineGroup::register_member)
		.def("unregister_member", &CSE_ALifeOnlineOfflineGroup::unregister_member)
		.def("register_member_world_id", &group_register_member_world_id)
		.def("unregister_member_world_id", &group_unregister_member_world_id)
		.def("commander_id", &CSE_ALifeOnlineOfflineGroup::commander_id)
		.def("commander_world_id", &group_commander_world_id)
		.def("squad_members", &CSE_ALifeOnlineOfflineGroup::squad_members, return_stl_iterator)
		.def("npc_count", &CSE_ALifeOnlineOfflineGroup::npc_count)
		.def("add_location_type", &CSE_ALifeOnlineOfflineGroup::add_location_type)
		.def("clear_location_types", &CSE_ALifeOnlineOfflineGroup::clear_location_types)
		.def("force_change_position", &CSE_ALifeOnlineOfflineGroup::force_change_position)
		//.def("force_change_game_vertex_id", &CSE_ALifeOnlineOfflineGroup::force_change_game_vertex_id)
#endif //#ifdef XRGAME_EXPORTS
	];
}
