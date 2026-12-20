////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_object_registry.cpp
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife object registry
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "alife_object_registry.h"
#include "xrServer_Objects_ALife_All.h"
#include "ai_debug.h"

namespace
{
	using namespace lostzone::world_id;

	WorldEntityId resolve_current_wid(const CALifeObjectRegistry& reg, u16 old_id, WorldEntityId existing_wid)
	{
		if (existing_wid != INVALID_WORLD_ENTITY_ID)
			return existing_wid;
		if (old_id == INVALID_NET_ENTITY_ID)
			return INVALID_WORLD_ENTITY_ID;
		if (CSE_ALifeDynamicObject* obj = reg.object(old_id, true))
			return obj->m_world_id;
		return INVALID_WORLD_ENTITY_ID;
	}

	void write_wid_vector(IWriter& stream, const ALife::WORLD_ID_VECTOR& vec)
	{
		stream.w_u32(static_cast<u32>(vec.size()));
		for (WorldEntityId wid : vec)
			stream.w_u64(wid);
	}

	void read_wid_vector(IReader& stream, ALife::WORLD_ID_VECTOR& vec)
	{
		const u32 n = stream.r_u32();
		vec.clear();
		vec.reserve(n);
		for (u32 i = 0; i < n; ++i)
			vec.push_back(stream.r_u64());
	}
}

CALifeObjectRegistry::CALifeObjectRegistry(LPCSTR section)
{
}

CALifeObjectRegistry::~CALifeObjectRegistry()
{
	OBJECT_REGISTRY::iterator const B = m_objects.begin();
	OBJECT_REGISTRY::iterator I = B;
	OBJECT_REGISTRY::iterator const E = m_objects.end();
	for (; I != E; ++I)
		(*I).second->on_unregister();

	for (I = B; I != E; ++I)
		xr_delete((*I).second);
}

void CALifeObjectRegistry::save(
	IWriter& memory_stream,
	CSE_ALifeDynamicObject* object,
	u32& object_count,
	xr_vector<CSE_ALifeDynamicObject*>& saved_order)
{
	++object_count;
	saved_order.push_back(object);

	NET_Packet tNetPacket;
	// Spawn
	object->Spawn_Write(tNetPacket, TRUE);
	memory_stream.w_u16(u16(tNetPacket.B.count));
	memory_stream.w(tNetPacket.B.data, tNetPacket.B.count);

	// Update
	tNetPacket.w_begin(M_UPDATE);
	object->UPDATE_Write(tNetPacket);

	memory_stream.w_u16(u16(tNetPacket.B.count));
	memory_stream.w(tNetPacket.B.data, tNetPacket.B.count);

	ALife::OBJECT_VECTOR::const_iterator I = object->children.begin();
	ALife::OBJECT_VECTOR::const_iterator E = object->children.end();
	for (; I != E; ++I)
	{
		CSE_ALifeDynamicObject* child = this->object(*I, true);
		if (!child)
			continue;

		if (!child->can_save())
			continue;

		save(memory_stream, child, object_count, saved_order);
	}
}

void CALifeObjectRegistry::save_world_id_chunk(
	IWriter& memory_stream,
	const xr_vector<CSE_ALifeDynamicObject*>& saved_order)
{
	using namespace lostzone::world_id;

	memory_stream.open_chunk(WORLD_ID_CHUNK_DATA);
	memory_stream.w_u32(WORLD_ID_CHUNK_VERSION);
	memory_stream.w_u64(m_world_id_counter.next_id());
	memory_stream.w_u32(static_cast<u32>(saved_order.size()));

	for (CSE_ALifeDynamicObject* obj : saved_order)
	{
		if (obj->m_world_id == INVALID_WORLD_ENTITY_ID)
			obj->m_world_id = allocate_world_id(obj->ID == 0);

		const WorldEntityId parent_wid = resolve_current_wid(*this, obj->ID_Parent, obj->m_parent_world_id);
		const WorldEntityId phantom_wid = resolve_current_wid(*this, obj->ID_Phantom, obj->m_phantom_world_id);

		auto* ph_skel = smart_cast<CSE_PHSkeleton*>(obj);
		auto* grp_abs = obj->cast_group_abstract();
		auto* pda = obj->cast_item_pda();
		auto* custom_zone = smart_cast<CSE_ALifeCustomZone*>(obj);
		auto* creature = obj->cast_creature_abstract();
		auto* monster = obj->cast_monster_abstract();
		auto* actor = smart_cast<CSE_ALifeCreatureActor*>(obj);
		auto* monster_base = smart_cast<CSE_ALifeMonsterBase*>(obj);
		auto* group_oo = obj->cast_online_offline_group();

		u16 mask = 0;
		const WorldEntityId ph_source_wid = ph_skel
			? resolve_current_wid(*this, ph_skel->source_id, ph_skel->m_source_world_id)
			: INVALID_WORLD_ENTITY_ID;
		if (ph_source_wid != INVALID_WORLD_ENTITY_ID)
			mask |= WID_FLAG_PH_SKELETON_SOURCE;

		ALife::WORLD_ID_VECTOR grp_abs_wids;
		if (grp_abs)
		{
			if (!grp_abs->m_member_world_ids.empty())
				grp_abs_wids = grp_abs->m_member_world_ids;
			else
			{
				for (u16 mid : grp_abs->m_tpMembers)
				{
					const WorldEntityId mw = resolve_current_wid(*this, mid, INVALID_WORLD_ENTITY_ID);
					if (mw != INVALID_WORLD_ENTITY_ID)
						grp_abs_wids.push_back(mw);
				}
			}
			if (!grp_abs_wids.empty())
				mask |= WID_FLAG_GROUP_ABSTRACT_MEMBERS;
		}

		const WorldEntityId pda_owner_wid = pda
			? resolve_current_wid(*this, pda->m_original_owner, pda->m_original_owner_world_id)
			: INVALID_WORLD_ENTITY_ID;
		if (pda_owner_wid != INVALID_WORLD_ENTITY_ID)
			mask |= WID_FLAG_PDA_ORIGINAL_OWNER;

		const WorldEntityId zone_owner_wid = custom_zone
			? resolve_current_wid(
				*this,
				custom_zone->m_owner_id < INVALID_NET_ENTITY_ID ? static_cast<u16>(custom_zone->m_owner_id) : INVALID_NET_ENTITY_ID,
				custom_zone->m_owner_world_id)
			: INVALID_WORLD_ENTITY_ID;
		if (zone_owner_wid != INVALID_WORLD_ENTITY_ID)
			mask |= WID_FLAG_CUSTOM_ZONE_OWNER;

		WorldEntityId killer_wid = INVALID_WORLD_ENTITY_ID;
		ALife::WORLD_ID_VECTOR out_restr_wids;
		ALife::WORLD_ID_VECTOR in_restr_wids;
		if (creature)
		{
			killer_wid = resolve_current_wid(*this, creature->get_killer_id(), creature->get_killer_world_id());
			if (!creature->m_dynamic_out_restriction_world_ids.empty())
				out_restr_wids = creature->m_dynamic_out_restriction_world_ids;
			else
			{
				for (u16 rid : creature->m_dynamic_out_restrictions)
				{
					const WorldEntityId rw = resolve_current_wid(*this, rid, INVALID_WORLD_ENTITY_ID);
					if (rw != INVALID_WORLD_ENTITY_ID)
						out_restr_wids.push_back(rw);
				}
			}
			if (!creature->m_dynamic_in_restriction_world_ids.empty())
				in_restr_wids = creature->m_dynamic_in_restriction_world_ids;
			else
			{
				for (u16 rid : creature->m_dynamic_in_restrictions)
				{
					const WorldEntityId rw = resolve_current_wid(*this, rid, INVALID_WORLD_ENTITY_ID);
					if (rw != INVALID_WORLD_ENTITY_ID)
						in_restr_wids.push_back(rw);
				}
			}
			if (killer_wid != INVALID_WORLD_ENTITY_ID || !out_restr_wids.empty() || !in_restr_wids.empty())
				mask |= WID_FLAG_CREATURE_LINKS;
		}

		const WorldEntityId smart_wid = monster
			? resolve_current_wid(*this, monster->m_smart_terrain_id, monster->m_smart_terrain_world_id)
			: INVALID_WORLD_ENTITY_ID;
		if (smart_wid != INVALID_WORLD_ENTITY_ID)
			mask |= WID_FLAG_MONSTER_SMART_TERRAIN;

		const WorldEntityId holder_wid = actor
			? resolve_current_wid(*this, actor->m_holderID, actor->m_holder_world_id)
			: INVALID_WORLD_ENTITY_ID;
		if (holder_wid != INVALID_WORLD_ENTITY_ID)
			mask |= WID_FLAG_ACTOR_HOLDER;

		const WorldEntityId spec_wid = monster_base
			? resolve_current_wid(*this, monster_base->m_spec_object_id, monster_base->m_spec_object_world_id)
			: INVALID_WORLD_ENTITY_ID;
		if (spec_wid != INVALID_WORLD_ENTITY_ID)
			mask |= WID_FLAG_MONSTER_BASE_SPEC;

		ALife::WORLD_ID_VECTOR group_oo_wids;
		if (group_oo)
		{
			for (const auto& entry : group_oo->squad_members())
			{
				const WorldEntityId mw = entry.second && entry.second->m_world_id != INVALID_WORLD_ENTITY_ID
					? entry.second->m_world_id
					: resolve_current_wid(*this, entry.first, INVALID_WORLD_ENTITY_ID);
				if (mw != INVALID_WORLD_ENTITY_ID)
					group_oo_wids.push_back(mw);
			}
			if (!group_oo_wids.empty())
				mask |= WID_FLAG_ONLINE_OFFLINE_MEMBERS;
		}

		memory_stream.w_u64(obj->m_world_id);
		memory_stream.w_u64(parent_wid);
		memory_stream.w_u64(phantom_wid);
		memory_stream.w_u64(obj->m_origin_world_id);
		memory_stream.w_u64(obj->m_origin_world_entity_id);
		memory_stream.w_u16(mask);

		if (mask & WID_FLAG_PH_SKELETON_SOURCE)
			memory_stream.w_u64(ph_source_wid);
		if (mask & WID_FLAG_GROUP_ABSTRACT_MEMBERS)
			write_wid_vector(memory_stream, grp_abs_wids);
		if (mask & WID_FLAG_PDA_ORIGINAL_OWNER)
			memory_stream.w_u64(pda_owner_wid);
		if (mask & WID_FLAG_CUSTOM_ZONE_OWNER)
			memory_stream.w_u64(zone_owner_wid);
		if (mask & WID_FLAG_CREATURE_LINKS)
		{
			memory_stream.w_u64(killer_wid);
			write_wid_vector(memory_stream, out_restr_wids);
			write_wid_vector(memory_stream, in_restr_wids);
		}
		if (mask & WID_FLAG_MONSTER_SMART_TERRAIN)
			memory_stream.w_u64(smart_wid);
		if (mask & WID_FLAG_ACTOR_HOLDER)
			memory_stream.w_u64(holder_wid);
		if (mask & WID_FLAG_MONSTER_BASE_SPEC)
			memory_stream.w_u64(spec_wid);
		if (mask & WID_FLAG_ONLINE_OFFLINE_MEMBERS)
			write_wid_vector(memory_stream, group_oo_wids);
	}

	memory_stream.close_chunk();
}

void CALifeObjectRegistry::save(IWriter& memory_stream)
{
	Msg("* Saving objects...");
	memory_stream.open_chunk(OBJECT_CHUNK_DATA);

	u32 position = memory_stream.tell();
	memory_stream.w_u32(u32(-1));

	u32 object_count = 0;
	xr_vector<CSE_ALifeDynamicObject*> saved_order;
	saved_order.reserve(m_objects.size());

	OBJECT_REGISTRY::iterator I = m_objects.begin();
	OBJECT_REGISTRY::iterator E = m_objects.end();
	for (; I != E; ++I)
	{
		if (!(*I).second->can_save())
			continue;

		if ((*I).second->redundant())
			continue;

		if ((*I).second->ID_Parent != 0xffff)
			continue;

		save(memory_stream, (*I).second, object_count, saved_order);
	}

	u32 last_position = memory_stream.tell();
	memory_stream.seek(position);
	memory_stream.w_u32(object_count);
	memory_stream.seek(last_position);

	memory_stream.close_chunk();

	save_world_id_chunk(memory_stream, saved_order);

	Msg("* %d objects are successfully saved (next_world_id=%llu)",
	    object_count, static_cast<unsigned long long>(m_world_id_counter.next_id()));
}

CSE_ALifeDynamicObject* CALifeObjectRegistry::get_object(IReader& file_stream)
{
	NET_Packet tNetPacket;
	u16 u_id;
	// Spawn
	tNetPacket.load_block(file_stream);
	tNetPacket.r_begin(u_id);
	R_ASSERT2(M_SPAWN==u_id, "Invalid packet ID (!= M_SPAWN)");

	string64 s_name;
	tNetPacket.r_stringZ(s_name);
#ifdef DEBUG
	if (psAI_Flags.test(aiALife)) {
		Msg					("Loading object %s [%d]b", s_name, tNetPacket.B.count);
	}
#endif
	// create entity
	CSE_Abstract* tpSE_Abstract = F_entity_Create(s_name);
	if (!tpSE_Abstract)
	{
		Msg("! Can't create entity '%s'", s_name);
		tNetPacket.B.count = file_stream.r_u16();
		file_stream.advance(tNetPacket.B.count);
		return nullptr;
	}
	CSE_ALifeDynamicObject* tpALifeDynamicObject = smart_cast<CSE_ALifeDynamicObject*>(tpSE_Abstract);
	R_ASSERT2(tpALifeDynamicObject, "Non-ALife object in the saved game!");
	tpALifeDynamicObject->Spawn_Read(tNetPacket);
	if (tNetPacket.r_overruns())
		Msg("! saved object '%s' (%s): spawn data shorter than its reader", tpALifeDynamicObject->name_replace(), s_name);

	// Update
	tNetPacket.load_block(file_stream);
	tNetPacket.r_begin(u_id);
	R_ASSERT2(M_UPDATE==u_id, "Invalid packet ID (!= M_UPDATE)");
	tpALifeDynamicObject->UPDATE_Read(tNetPacket);
	if (tNetPacket.r_overruns())
		Msg("! saved object '%s' (%s): update data shorter than its reader", tpALifeDynamicObject->name_replace(), s_name);

	return (tpALifeDynamicObject);
}

void CALifeObjectRegistry::load_world_id_chunk(
	IReader& file_stream,
	const xr_vector<CSE_ALifeDynamicObject*>& loaded_order)
{
	using namespace lostzone::world_id;

	R_ASSERT2(file_stream.find_chunk(WORLD_ID_CHUNK_DATA), "Missing WORLD_ID_CHUNK_DATA in v7 save!");
	const u32 chunk_ver = file_stream.r_u32();
	R_ASSERT2(chunk_ver == WORLD_ID_CHUNK_VERSION, "Unsupported WORLD_ID_CHUNK_DATA version!");
	const WorldEntityId saved_next = file_stream.r_u64();
	const u32 count = file_stream.r_u32();
	R_ASSERT2(count == loaded_order.size(), "WORLD_ID_CHUNK_DATA object count mismatch!");

	WorldEntityId max_loaded = INVALID_WORLD_ENTITY_ID;
	bool any_deferred_subclass = false;
	for (u32 i = 0; i < count; ++i)
	{
		CSE_ALifeDynamicObject* obj = loaded_order[i];
		const WorldEntityId wid = file_stream.r_u64();
		const WorldEntityId parent_wid = file_stream.r_u64();
		const WorldEntityId phantom_wid = file_stream.r_u64();
		const u64 origin_world = file_stream.r_u64();
		const WorldEntityId origin_wid = file_stream.r_u64();
		const u16 mask = file_stream.r_u16();
		if (mask & WID_FLAG_DEFER_SUBCLASS_MIGRATE)
			any_deferred_subclass = true;

		WorldEntityId ph_source_wid = INVALID_WORLD_ENTITY_ID;
		ALife::WORLD_ID_VECTOR grp_abs_wids;
		WorldEntityId pda_owner_wid = INVALID_WORLD_ENTITY_ID;
		WorldEntityId zone_owner_wid = INVALID_WORLD_ENTITY_ID;
		WorldEntityId killer_wid = INVALID_WORLD_ENTITY_ID;
		ALife::WORLD_ID_VECTOR out_restr_wids;
		ALife::WORLD_ID_VECTOR in_restr_wids;
		WorldEntityId smart_wid = INVALID_WORLD_ENTITY_ID;
		WorldEntityId holder_wid = INVALID_WORLD_ENTITY_ID;
		WorldEntityId spec_wid = INVALID_WORLD_ENTITY_ID;
		ALife::WORLD_ID_VECTOR group_oo_wids;

		if (mask & WID_FLAG_PH_SKELETON_SOURCE)
			ph_source_wid = file_stream.r_u64();
		if (mask & WID_FLAG_GROUP_ABSTRACT_MEMBERS)
			read_wid_vector(file_stream, grp_abs_wids);
		if (mask & WID_FLAG_PDA_ORIGINAL_OWNER)
			pda_owner_wid = file_stream.r_u64();
		if (mask & WID_FLAG_CUSTOM_ZONE_OWNER)
			zone_owner_wid = file_stream.r_u64();
		if (mask & WID_FLAG_CREATURE_LINKS)
		{
			killer_wid = file_stream.r_u64();
			read_wid_vector(file_stream, out_restr_wids);
			read_wid_vector(file_stream, in_restr_wids);
		}
		if (mask & WID_FLAG_MONSTER_SMART_TERRAIN)
			smart_wid = file_stream.r_u64();
		if (mask & WID_FLAG_ACTOR_HOLDER)
			holder_wid = file_stream.r_u64();
		if (mask & WID_FLAG_MONSTER_BASE_SPEC)
			spec_wid = file_stream.r_u64();
		if (mask & WID_FLAG_ONLINE_OFFLINE_MEMBERS)
			read_wid_vector(file_stream, group_oo_wids);

		if (!obj)
			continue;

		obj->m_world_id = wid;
		obj->m_parent_world_id = parent_wid;
		obj->m_phantom_world_id = phantom_wid;
		obj->m_origin_world_id = origin_world;
		obj->m_origin_world_entity_id = origin_wid;
		if (wid > max_loaded)
			max_loaded = wid;

		if (auto* ph_skel = smart_cast<CSE_PHSkeleton*>(obj))
			ph_skel->m_source_world_id = ph_source_wid;
		if (auto* grp_abs = obj->cast_group_abstract())
			grp_abs->m_member_world_ids = std::move(grp_abs_wids);
		if (auto* pda = obj->cast_item_pda())
			pda->m_original_owner_world_id = pda_owner_wid;
		if (auto* custom_zone = smart_cast<CSE_ALifeCustomZone*>(obj))
			custom_zone->m_owner_world_id = zone_owner_wid;
		if (auto* creature = obj->cast_creature_abstract())
		{
			creature->set_killer_world_id(killer_wid);
			creature->m_dynamic_out_restriction_world_ids = std::move(out_restr_wids);
			creature->m_dynamic_in_restriction_world_ids = std::move(in_restr_wids);
		}
		if (auto* monster = obj->cast_monster_abstract())
			monster->m_smart_terrain_world_id = smart_wid;
		if (auto* actor = smart_cast<CSE_ALifeCreatureActor*>(obj))
			actor->m_holder_world_id = holder_wid;
		if (auto* monster_base = smart_cast<CSE_ALifeMonsterBase*>(obj))
			monster_base->m_spec_object_world_id = spec_wid;
		if (auto* group_oo = obj->cast_online_offline_group())
			group_oo->m_member_world_ids = std::move(group_oo_wids);
	}

	m_world_id_counter.restore(saved_next, max_loaded);
	if (any_deferred_subclass)
	{
		// Offline-migrated v7 save: preserve all pre-assigned 64-bit WorldEntityIds (including > 2^32)
		// and complete Pass 2 for subclass fields & registries via C++ deserializers.
		m_legacy_remap.clear();
		for (CSE_ALifeDynamicObject* obj : loaded_order)
		{
			if (!obj || obj->ID == INVALID_NET_ENTITY_ID || obj->m_world_id == INVALID_WORLD_ENTITY_ID)
				continue;
			WorldEntityIdCounter pinned(obj->m_world_id);
			const bool is_story = (obj->m_world_id == STORY_ACTOR_WORLD_ENTITY_ID);
			m_legacy_remap.register_legacy_object(obj->ID, is_story, pinned);
		}
		for (CSE_ALifeDynamicObject* obj : loaded_order)
		{
			if (!obj)
				continue;
			if (auto* ph_skel = smart_cast<CSE_PHSkeleton*>(obj))
				if (ph_skel->m_source_world_id == INVALID_WORLD_ENTITY_ID)
					ph_skel->m_source_world_id = m_legacy_remap.resolve(ph_skel->source_id);
			if (auto* grp_abs = obj->cast_group_abstract())
				if (grp_abs->m_member_world_ids.empty() && !grp_abs->m_tpMembers.empty())
					m_legacy_remap.resolve_vector(grp_abs->m_tpMembers, grp_abs->m_member_world_ids);
			if (auto* pda = obj->cast_item_pda())
				if (pda->m_original_owner_world_id == INVALID_WORLD_ENTITY_ID)
					pda->m_original_owner_world_id = m_legacy_remap.resolve(pda->m_original_owner);
			if (auto* custom_zone = smart_cast<CSE_ALifeCustomZone*>(obj))
				if (custom_zone->m_owner_world_id == INVALID_WORLD_ENTITY_ID)
					custom_zone->m_owner_world_id = m_legacy_remap.resolve_u32(custom_zone->m_owner_id);
			if (auto* creature = obj->cast_creature_abstract())
			{
				if (creature->get_killer_world_id() == INVALID_WORLD_ENTITY_ID)
					creature->set_killer_world_id(m_legacy_remap.resolve(creature->get_killer_id()));
				if (creature->m_dynamic_out_restriction_world_ids.empty() && !creature->m_dynamic_out_restrictions.empty())
					m_legacy_remap.resolve_vector(creature->m_dynamic_out_restrictions, creature->m_dynamic_out_restriction_world_ids);
				if (creature->m_dynamic_in_restriction_world_ids.empty() && !creature->m_dynamic_in_restrictions.empty())
					m_legacy_remap.resolve_vector(creature->m_dynamic_in_restrictions, creature->m_dynamic_in_restriction_world_ids);
			}
			if (auto* monster = obj->cast_monster_abstract())
				if (monster->m_smart_terrain_world_id == INVALID_WORLD_ENTITY_ID)
					monster->m_smart_terrain_world_id = m_legacy_remap.resolve(monster->m_smart_terrain_id);
			if (auto* actor = smart_cast<CSE_ALifeCreatureActor*>(obj))
				if (actor->m_holder_world_id == INVALID_WORLD_ENTITY_ID)
					actor->m_holder_world_id = m_legacy_remap.resolve(actor->m_holderID);
			if (auto* monster_base = smart_cast<CSE_ALifeMonsterBase*>(obj))
				if (monster_base->m_spec_object_world_id == INVALID_WORLD_ENTITY_ID)
					monster_base->m_spec_object_world_id = m_legacy_remap.resolve(monster_base->m_spec_object_id);
			if (auto* group_oo = obj->cast_online_offline_group())
			{
				if (group_oo->m_member_world_ids.empty() && !group_oo->squad_members().empty())
				{
					for (const auto& entry : group_oo->squad_members())
					{
						const WorldEntityId mw = m_legacy_remap.resolve(entry.first);
						if (mw != INVALID_WORLD_ENTITY_ID)
							group_oo->m_member_world_ids.push_back(mw);
					}
				}
			}
		}
		m_loaded_legacy_v6 = true;
		Msg("* [Lost Zone][wid] completed deferred subclass hydration for offline-migrated v7 save (%llu links rewritten, %llu dangling)",
		    static_cast<unsigned long long>(m_legacy_remap.rewritten_refs()),
		    static_cast<unsigned long long>(m_legacy_remap.dangling_refs()));
	}
	Msg("* [Lost Zone][wid] loaded v7 WORLD_ID_CHUNK_DATA: %u objects, next_world_id=%llu (max_loaded=%llu)",
	    count,
	    static_cast<unsigned long long>(m_world_id_counter.next_id()),
	    static_cast<unsigned long long>(max_loaded));
}

void CALifeObjectRegistry::migrate_legacy_v6_two_pass(const xr_vector<CSE_ALifeDynamicObject*>& loaded_order)
{
	using namespace lostzone::world_id;

	m_legacy_remap.clear();
	m_world_id_counter.reset(FIRST_DYNAMIC_WORLD_ENTITY_ID);

	// Pass 1: Build complete old_u16 -> permanent WorldEntityId map before resolving any links.
	for (CSE_ALifeDynamicObject* obj : loaded_order)
	{
		if (!obj)
			continue;
		const bool is_story_actor = (obj->ID == 0) || (smart_cast<CSE_ALifeCreatureActor*>(obj) != nullptr && obj->ID == 0);
		obj->m_world_id = m_legacy_remap.register_legacy_object(obj->ID, is_story_actor, m_world_id_counter);
	}

	// Pass 2: Rewrite all inter-object links across CSE_Abstract and all 9 reference-bearing subclasses.
	for (CSE_ALifeDynamicObject* obj : loaded_order)
	{
		if (!obj)
			continue;
		obj->m_parent_world_id = m_legacy_remap.resolve(obj->ID_Parent);
		obj->m_phantom_world_id = m_legacy_remap.resolve(obj->ID_Phantom);

		if (auto* ph_skel = smart_cast<CSE_PHSkeleton*>(obj))
			ph_skel->m_source_world_id = m_legacy_remap.resolve(ph_skel->source_id);
		if (auto* grp_abs = obj->cast_group_abstract())
			m_legacy_remap.resolve_vector(grp_abs->m_tpMembers, grp_abs->m_member_world_ids);
		if (auto* pda = obj->cast_item_pda())
			pda->m_original_owner_world_id = m_legacy_remap.resolve(pda->m_original_owner);
		if (auto* custom_zone = smart_cast<CSE_ALifeCustomZone*>(obj))
			custom_zone->m_owner_world_id = m_legacy_remap.resolve_u32(custom_zone->m_owner_id);
		if (auto* creature = obj->cast_creature_abstract())
		{
			creature->set_killer_world_id(m_legacy_remap.resolve(creature->get_killer_id()));
			m_legacy_remap.resolve_vector(creature->m_dynamic_out_restrictions, creature->m_dynamic_out_restriction_world_ids);
			m_legacy_remap.resolve_vector(creature->m_dynamic_in_restrictions, creature->m_dynamic_in_restriction_world_ids);
		}
		if (auto* monster = obj->cast_monster_abstract())
			monster->m_smart_terrain_world_id = m_legacy_remap.resolve(monster->m_smart_terrain_id);
		if (auto* actor = smart_cast<CSE_ALifeCreatureActor*>(obj))
			actor->m_holder_world_id = m_legacy_remap.resolve(actor->m_holderID);
		if (auto* monster_base = smart_cast<CSE_ALifeMonsterBase*>(obj))
			monster_base->m_spec_object_world_id = m_legacy_remap.resolve(monster_base->m_spec_object_id);
		if (auto* group_oo = obj->cast_online_offline_group())
		{
			group_oo->m_member_world_ids.clear();
			for (const auto& entry : group_oo->squad_members())
			{
				const WorldEntityId mw = m_legacy_remap.resolve(entry.first);
				if (mw != INVALID_WORLD_ENTITY_ID)
					group_oo->m_member_world_ids.push_back(mw);
			}
		}
	}

	Msg("* [Lost Zone][wid] migrated legacy v6 save (2-pass): %zu objects, %llu links rewritten, %llu dangling refs cleared, next_world_id=%llu",
	    m_legacy_remap.object_count(),
	    static_cast<unsigned long long>(m_legacy_remap.rewritten_refs()),
	    static_cast<unsigned long long>(m_legacy_remap.dangling_refs()),
	    static_cast<unsigned long long>(m_world_id_counter.next_id()));
}

void CALifeObjectRegistry::load(IReader& file_stream, u32 save_version)
{
	Msg("* Loading objects...");
	R_ASSERT2(file_stream.find_chunk(OBJECT_CHUNK_DATA), "Can't find chunk OBJECT_CHUNK_DATA!");

	m_objects.clear();
	m_objects_by_world_id.clear();
	m_legacy_remap.clear();
	m_loaded_legacy_v6 = (save_version < ALIFE_VERSION);

	u32 count = file_stream.r_u32();
	xr_vector<CSE_ALifeDynamicObject*> loaded_order;
	loaded_order.reserve(count);
	for (u32 I = 0; I < count; ++I)
	{
		CSE_ALifeDynamicObject* tpSE_Abstract = get_object(file_stream);
		loaded_order.push_back(tpSE_Abstract);
	}

	if (save_version >= ALIFE_VERSION && file_stream.find_chunk(WORLD_ID_CHUNK_DATA))
	{
		load_world_id_chunk(file_stream, loaded_order);
	}
	else
	{
		m_loaded_legacy_v6 = true;
		migrate_legacy_v6_two_pass(loaded_order);
	}

	for (CSE_ALifeDynamicObject* obj : loaded_order)
	{
		if (!obj)
			continue;
		add(obj);
	}

	Msg("* %d objects are successfully loaded", m_objects.size());
}
