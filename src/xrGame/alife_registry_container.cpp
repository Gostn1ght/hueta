////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_registry_container.cpp
//	Created 	: 01.07.2004
//  Modified 	: 01.07.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife registry container class
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "alife_registry_container.h"
#include "alife_object_registry.h"
#include "Gametask.h"
#include "map_location.h"
#include "object_interfaces.h"
#include "alife_space.h"

namespace
{
	ALife::WorldEntityId resolve_live_world_id(
		u16 legacy_key,
		const CALifeObjectRegistry& objects,
		const xr_map<u16, ALife::WorldEntityId>& cached)
	{
		if (legacy_key == lostzone::world_id::INVALID_NET_ENTITY_ID)
			return lostzone::world_id::INVALID_WORLD_ENTITY_ID;
		if (CSE_ALifeDynamicObject* obj = objects.object(legacy_key, true))
		{
			if (obj->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				return obj->m_world_id;
		}
		auto it = cached.find(legacy_key);
		if (it != cached.end())
			return it->second;
		if (legacy_key == 0)
			return lostzone::world_id::STORY_ACTOR_WORLD_ENTITY_ID;
		return lostzone::world_id::INVALID_WORLD_ENTITY_ID;
	}
}

void CALifeRegistryContainer::load(IReader& file_stream)
{
	R_ASSERT2(file_stream.find_chunk(REGISTRY_CHUNK_DATA), "Can't find chunk REGISTRY_CHUNK_DATA!");

	m_info_portions.load(file_stream);
	m_character_relations.load(file_stream);
	m_game_news.load(file_stream);
	m_specific_characters.load(file_stream);
	m_map_locations.load(file_stream);
	m_game_tasks.load(file_stream);
	m_actor_statistics.load(file_stream);
}

void CALifeRegistryContainer::save(IWriter& memory_stream)
{
	memory_stream.open_chunk(REGISTRY_CHUNK_DATA);

	m_info_portions.save(memory_stream);
	m_character_relations.save(memory_stream);
	m_game_news.save(memory_stream);
	m_specific_characters.save(memory_stream);
	m_map_locations.save(memory_stream);
	m_game_tasks.save(memory_stream);
	m_actor_statistics.save(memory_stream);

	memory_stream.close_chunk();
}

void CALifeRegistryContainer::save_world_ids(IWriter& memory_stream, const CALifeObjectRegistry& objects)
{
	memory_stream.open_chunk(REGISTRY_WID_CHUNK_DATA);
	memory_stream.w_u32(lostzone::world_id::REGISTRY_WID_CHUNK_VERSION);

	// 1. m_info_portions owners
	memory_stream.w_u32(static_cast<u32>(m_info_portions.objects().size()));
	for (const auto& kv : m_info_portions.objects())
	{
		const ALife::WorldEntityId wid = resolve_live_world_id(kv.first, objects, m_info_owner_wids);
		memory_stream.w_u16(kv.first);
		memory_stream.w_u64(wid);
	}

	// 2. m_character_relations owners + nested personal target WorldEntityIds
	memory_stream.w_u32(static_cast<u32>(m_character_relations.objects().size()));
	for (const auto& kv : m_character_relations.objects())
	{
		const ALife::WorldEntityId owner_wid = resolve_live_world_id(kv.first, objects, m_relation_owner_wids);
		memory_stream.w_u16(kv.first);
		memory_stream.w_u64(owner_wid);
		const auto& rel = kv.second;
		memory_stream.w_u32(static_cast<u32>(rel.personal.size()));
		for (const auto& pkv : rel.personal)
		{
			ALife::WorldEntityId target_wid = resolve_live_world_id(pkv.first, objects, m_relation_owner_wids);
			memory_stream.w_u16(pkv.first);
			memory_stream.w_u64(target_wid);
			memory_stream.w_s32(pkv.second.Goodwill());
		}
	}

	// 3. m_game_news owners
	memory_stream.w_u32(static_cast<u32>(m_game_news.objects().size()));
	for (const auto& kv : m_game_news.objects())
	{
		const ALife::WorldEntityId wid = resolve_live_world_id(kv.first, objects, m_news_owner_wids);
		memory_stream.w_u16(kv.first);
		memory_stream.w_u64(wid);
	}

	// 4. m_map_locations (bucket key is singleton 1; each SLocationKey points to an object)
	memory_stream.w_u32(static_cast<u32>(m_map_locations.objects().size()));
	for (const auto& kv : m_map_locations.objects())
	{
		u32 serializable_count = 0;
		for (const auto& loc : kv.second)
			if (loc.location && loc.location->Serializable())
				++serializable_count;
		memory_stream.w_u16(kv.first);
		memory_stream.w_u32(serializable_count);
		for (const auto& loc : kv.second)
		{
			if (!loc.location || !loc.location->Serializable())
				continue;
			ALife::WorldEntityId target_wid = loc.object_world_id;
			if (target_wid == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				target_wid = resolve_live_world_id(loc.object_id, objects, m_info_owner_wids);
			memory_stream.w_u64(target_wid);
		}
	}

	// 5. m_game_tasks owners + per-task map_object_world_id
	memory_stream.w_u32(static_cast<u32>(m_game_tasks.objects().size()));
	for (const auto& kv : m_game_tasks.objects())
	{
		const ALife::WorldEntityId owner_wid = resolve_live_world_id(kv.first, objects, m_task_owner_wids);
		memory_stream.w_u16(kv.first);
		memory_stream.w_u64(owner_wid);
		memory_stream.w_u32(static_cast<u32>(kv.second.size()));
		for (const auto& tk : kv.second)
		{
			ALife::WorldEntityId target_wid = lostzone::world_id::INVALID_WORLD_ENTITY_ID;
			if (tk.game_task)
			{
				target_wid = tk.game_task->m_map_object_world_id;
				if (target_wid == lostzone::world_id::INVALID_WORLD_ENTITY_ID && tk.game_task->m_map_object_id != u16(-1))
					target_wid = resolve_live_world_id(tk.game_task->m_map_object_id, objects, m_info_owner_wids);
			}
			memory_stream.w_u64(target_wid);
		}
	}

	// 6. m_actor_statistics owners
	memory_stream.w_u32(static_cast<u32>(m_actor_statistics.objects().size()));
	for (const auto& kv : m_actor_statistics.objects())
	{
		const ALife::WorldEntityId wid = resolve_live_world_id(kv.first, objects, m_stat_owner_wids);
		memory_stream.w_u16(kv.first);
		memory_stream.w_u64(wid);
	}

	memory_stream.close_chunk();
}

void CALifeRegistryContainer::load_world_ids(
	IReader& file_stream,
	u32 save_version,
	lostzone::world_id::LegacyIdRemap* legacy_remap)
{
	m_info_owner_wids.clear();
	m_relation_owner_wids.clear();
	m_news_owner_wids.clear();
	m_task_owner_wids.clear();
	m_stat_owner_wids.clear();

	if (save_version >= ALIFE_VERSION && file_stream.find_chunk(REGISTRY_WID_CHUNK_DATA))
	{
		const u32 chunk_ver = file_stream.r_u32();
		R_ASSERT2(chunk_ver == lostzone::world_id::REGISTRY_WID_CHUNK_VERSION, "Unsupported REGISTRY_WID_CHUNK_DATA version");

		// 1. m_info_portions
		u32 count = file_stream.r_u32();
		for (u32 i = 0; i < count; ++i)
		{
			const u16 k = file_stream.r_u16();
			const ALife::WorldEntityId wid = file_stream.r_u64();
			if (wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				m_info_owner_wids[k] = wid;
		}

		// 2. m_character_relations
		count = file_stream.r_u32();
		for (u32 i = 0; i < count; ++i)
		{
			const u16 k = file_stream.r_u16();
			const ALife::WorldEntityId owner_wid = file_stream.r_u64();
			if (owner_wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				m_relation_owner_wids[k] = owner_wid;
			RELATION_DATA* rel = m_character_relations.object(k, true);
			const u32 np = file_stream.r_u32();
			for (u32 j = 0; j < np; ++j)
			{
				file_stream.r_u16();
				const ALife::WorldEntityId target_wid = file_stream.r_u64();
				const s32 goodwill = file_stream.r_s32();
				if (rel && target_wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				{
					SRelation sr;
					sr.SetGoodwill(goodwill);
					rel->personal_wid[target_wid] = sr;
				}
			}
		}

		// 3. m_game_news
		count = file_stream.r_u32();
		for (u32 i = 0; i < count; ++i)
		{
			const u16 k = file_stream.r_u16();
			const ALife::WorldEntityId wid = file_stream.r_u64();
			if (wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				m_news_owner_wids[k] = wid;
		}

		// 4. m_map_locations
		count = file_stream.r_u32();
		for (u32 i = 0; i < count; ++i)
		{
			const u16 bucket = file_stream.r_u16();
			const u32 m = file_stream.r_u32();
			Locations* locs = m_map_locations.object(bucket, true);
			for (u32 j = 0; j < m; ++j)
			{
				const ALife::WorldEntityId target_wid = file_stream.r_u64();
				if (locs && j < locs->size())
					(*locs)[j].object_world_id = target_wid;
			}
		}

		// 5. m_game_tasks
		count = file_stream.r_u32();
		for (u32 i = 0; i < count; ++i)
		{
			const u16 k = file_stream.r_u16();
			const ALife::WorldEntityId owner_wid = file_stream.r_u64();
			if (owner_wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				m_task_owner_wids[k] = owner_wid;
			const u32 m = file_stream.r_u32();
			vGameTasks* tasks = m_game_tasks.object(k, true);
			for (u32 j = 0; j < m; ++j)
			{
				const ALife::WorldEntityId target_wid = file_stream.r_u64();
				if (tasks && j < tasks->size() && (*tasks)[j].game_task)
					(*tasks)[j].game_task->m_map_object_world_id = target_wid;
			}
		}

		// 6. m_actor_statistics
		count = file_stream.r_u32();
		for (u32 i = 0; i < count; ++i)
		{
			const u16 k = file_stream.r_u16();
			const ALife::WorldEntityId wid = file_stream.r_u64();
			if (wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
				m_stat_owner_wids[k] = wid;
		}
		return;
	}

	// Pass 2 legacy v6 migration of registry keys and inner object links.
	if (!legacy_remap)
		return;

	for (const auto& kv : m_info_portions.objects())
	{
		const ALife::WorldEntityId wid = legacy_remap->resolve(kv.first);
		if (wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			m_info_owner_wids[kv.first] = wid;
	}
	for (const auto& kv : m_character_relations.objects())
	{
		const ALife::WorldEntityId owner_wid = legacy_remap->resolve(kv.first);
		if (owner_wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			m_relation_owner_wids[kv.first] = owner_wid;
		if (RELATION_DATA* rel = m_character_relations.object(kv.first, true))
		{
			rel->personal_wid.clear();
			for (const auto& pkv : rel->personal)
			{
				const ALife::WorldEntityId target_wid = legacy_remap->resolve(pkv.first);
				if (target_wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
					rel->personal_wid[target_wid] = pkv.second;
			}
		}
	}
	for (const auto& kv : m_game_news.objects())
	{
		const ALife::WorldEntityId wid = legacy_remap->resolve(kv.first);
		if (wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			m_news_owner_wids[kv.first] = wid;
	}
	for (const auto& kv : m_map_locations.objects())
	{
		if (Locations* locs = m_map_locations.object(kv.first, true))
		{
			for (auto& loc : *locs)
				loc.object_world_id = legacy_remap->resolve(loc.object_id);
		}
	}
	for (const auto& kv : m_game_tasks.objects())
	{
		const ALife::WorldEntityId owner_wid = legacy_remap->resolve(kv.first);
		if (owner_wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			m_task_owner_wids[kv.first] = owner_wid;
		if (vGameTasks* tasks = m_game_tasks.object(kv.first, true))
		{
			for (auto& tk : *tasks)
			{
				if (tk.game_task && tk.game_task->m_map_object_id != u16(-1))
					tk.game_task->m_map_object_world_id = legacy_remap->resolve(tk.game_task->m_map_object_id);
			}
		}
	}
	for (const auto& kv : m_actor_statistics.objects())
	{
		const ALife::WorldEntityId wid = legacy_remap->resolve(kv.first);
		if (wid != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
			m_stat_owner_wids[kv.first] = wid;
	}
}
