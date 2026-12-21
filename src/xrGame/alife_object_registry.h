////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_object_registry.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife object registry
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "xrServer_Objects_ALife.h"
#include "profiler.h"

#pragma warning(push)
#pragma warning(disable:4995)
#include <malloc.h>
#pragma warning(pop)

class CALifeObjectRegistry
{
public:
	typedef xr_map<ALife::WorldEntityId, CSE_ALifeDynamicObject*> OBJECT_REGISTRY;
	typedef xr_hash_map<ALife::NetEntityId, CSE_ALifeDynamicObject*> ONLINE_NET_REGISTRY;
	ALife::_OBJECT_ID max_id = ALife::_OBJECT_ID(-1);

protected:
	OBJECT_REGISTRY m_objects;
	ONLINE_NET_REGISTRY m_online_by_net_id;
	lostzone::world_id::WorldEntityIdCounter m_world_id_counter;
	lostzone::world_id::LegacyIdRemap m_legacy_remap;
	bool m_loaded_legacy_v6 = false;

private:
	void save(IWriter& memory_stream, CSE_ALifeDynamicObject* object, u32& object_count,
	          xr_vector<CSE_ALifeDynamicObject*>& saved_order);
	void save_world_id_chunk(IWriter& memory_stream, const xr_vector<CSE_ALifeDynamicObject*>& saved_order);
	void load_world_id_chunk(IReader& file_stream, const xr_vector<CSE_ALifeDynamicObject*>& loaded_order);
	void migrate_legacy_v6_two_pass(const xr_vector<CSE_ALifeDynamicObject*>& loaded_order);

public:
	static CSE_ALifeDynamicObject* get_object(IReader& file_stream);

public:
	CALifeObjectRegistry(LPCSTR section);
	virtual ~CALifeObjectRegistry();
	virtual void save(IWriter& memory_stream);
	void load(IReader& file_stream, u32 save_version = ALIFE_VERSION);
	IC void add(CSE_ALifeDynamicObject* object);
	IC void remove(ALife::WorldEntityId world_id, bool no_assert = false);
	IC void remove(const ALife::_OBJECT_ID& net_id, bool no_assert = false);
	IC CSE_ALifeDynamicObject* object(ALife::WorldEntityId world_id, bool no_assert = false) const;
	IC CSE_ALifeDynamicObject* object(const ALife::_OBJECT_ID& net_id, bool no_assert = false) const;
	IC CSE_ALifeDynamicObject* object_by_world_id(ALife::WorldEntityId world_id, bool no_assert = false) const;
	IC CSE_ALifeDynamicObject* object_by_net_id(ALife::NetEntityId net_id, bool no_assert = false) const;
	IC void bind_online_net_id(CSE_ALifeDynamicObject* object, ALife::NetEntityId net_id);
	IC void unbind_online_net_id(ALife::NetEntityId net_id, const CSE_ALifeDynamicObject* expected = nullptr);
	IC ALife::WorldEntityId allocate_world_id(bool is_story_actor = false);
	IC lostzone::world_id::WorldEntityIdCounter& world_id_counter() { return m_world_id_counter; }
	IC const lostzone::world_id::WorldEntityIdCounter& world_id_counter() const { return m_world_id_counter; }
	IC lostzone::world_id::LegacyIdRemap& legacy_remap() { return m_legacy_remap; }
	IC const lostzone::world_id::LegacyIdRemap& legacy_remap() const { return m_legacy_remap; }
	IC bool loaded_legacy_v6() const { return m_loaded_legacy_v6; }
	IC const OBJECT_REGISTRY& objects() const;
	IC OBJECT_REGISTRY& objects();
	IC const ONLINE_NET_REGISTRY& online_net_objects() const { return m_online_by_net_id; }
};

#include "alife_object_registry_inline.h"
