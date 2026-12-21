////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_object_registry_inline.h
//	Created 	: 15.01.2003
//  Modified 	: 12.05.2004
//	Author		: Dmitriy Iassenev
//	Description : ALife object registry inline functions
////////////////////////////////////////////////////////////////////////////

#pragma once

IC ALife::WorldEntityId CALifeObjectRegistry::allocate_world_id(bool is_story_actor)
{
	return is_story_actor ? m_world_id_counter.allocate_story_actor() : m_world_id_counter.allocate();
}

IC void CALifeObjectRegistry::bind_online_net_id(CSE_ALifeDynamicObject* object, ALife::NetEntityId net_id)
{
	if (!object || net_id == lostzone::world_id::INVALID_NET_ENTITY_ID)
		return;
	m_online_by_net_id[net_id] = object;
	if (max_id == ALife::_OBJECT_ID(-1) || net_id > max_id)
		max_id = net_id;
}

IC void CALifeObjectRegistry::unbind_online_net_id(ALife::NetEntityId net_id, const CSE_ALifeDynamicObject* expected)
{
	if (net_id == lostzone::world_id::INVALID_NET_ENTITY_ID)
		return;
	auto it = m_online_by_net_id.find(net_id);
	if (it != m_online_by_net_id.end())
	{
		if (!expected || it->second == expected)
			m_online_by_net_id.erase(it);
	}
}

IC void CALifeObjectRegistry::add(CSE_ALifeDynamicObject* object)
{
	if (object->m_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
	{
		object->m_world_id = allocate_world_id(object->ID == 0);
	}
	else
	{
		m_world_id_counter.observe(object->m_world_id);
	}

	if (objects().find(object->m_world_id) != objects().end())
	{
		THROW2((*(objects().find(object->m_world_id))).second == object,
		       "The specified object is already presented in the Object Registry!");
		THROW2((*(objects().find(object->m_world_id))).second != object,
		       "Object with the specified WorldEntityId is already presented in the Object Registry!");
	}

	m_objects.insert(std::make_pair(object->m_world_id, object));
	if (object->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
		bind_online_net_id(object, object->ID);
}

IC void CALifeObjectRegistry::remove(ALife::WorldEntityId world_id, bool no_assert)
{
	OBJECT_REGISTRY::iterator I = m_objects.find(world_id);
	if (I == m_objects.end())
	{
		THROW2(no_assert, "The specified object hasn't been found in the Object Registry!");
		return;
	}

	if ((*I).second && (*I).second->ID != lostzone::world_id::INVALID_NET_ENTITY_ID)
		unbind_online_net_id((*I).second->ID, (*I).second);

	m_objects.erase(I);
}

IC void CALifeObjectRegistry::remove(const ALife::_OBJECT_ID& net_id, bool no_assert)
{
	CSE_ALifeDynamicObject* obj = object_by_net_id(net_id, true);
	if (!obj)
	{
		THROW2(no_assert, "The specified online object hasn't been found in the Object Registry!");
		return;
	}
	remove(obj->m_world_id, no_assert);
}

IC CSE_ALifeDynamicObject* CALifeObjectRegistry::object_by_world_id(ALife::WorldEntityId world_id, bool no_assert) const
{
	START_PROFILE("ALife/objects::object")
		if (world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		{
			THROW2(no_assert, "Invalid WorldEntityId queried in the object registry!");
			return (0);
		}
		OBJECT_REGISTRY::const_iterator I = objects().find(world_id);
		if (objects().end() == I)
		{
#ifdef DEBUG
			if (!no_assert)
				Msg("There is no object with WorldEntityId %llu!", static_cast<unsigned long long>(world_id));
#endif
			THROW2(no_assert, "Specified object hasn't been found in the object registry!");
			return (0);
		}
		return ((*I).second);
	STOP_PROFILE
}

IC CSE_ALifeDynamicObject* CALifeObjectRegistry::object(ALife::WorldEntityId world_id, bool no_assert) const
{
	return object_by_world_id(world_id, no_assert);
}

IC CSE_ALifeDynamicObject* CALifeObjectRegistry::object_by_net_id(ALife::NetEntityId net_id, bool no_assert) const
{
	START_PROFILE("ALife/objects::object_net")
		if (net_id == lostzone::world_id::INVALID_NET_ENTITY_ID)
		{
			THROW2(no_assert, "Invalid NetEntityId queried in the object registry!");
			return (0);
		}
		auto I = m_online_by_net_id.find(net_id);
		if (I == m_online_by_net_id.end())
		{
#ifdef DEBUG
			if (!no_assert)
				Msg("There is no online object with net id %d!", net_id);
#endif
			THROW2(no_assert, "Specified online object hasn't been found in the object registry!");
			return (0);
		}
		return I->second;
	STOP_PROFILE
}

IC CSE_ALifeDynamicObject* CALifeObjectRegistry::object(const ALife::_OBJECT_ID& net_id, bool no_assert) const
{
	return object_by_net_id(net_id, no_assert);
}

IC const CALifeObjectRegistry::OBJECT_REGISTRY& CALifeObjectRegistry::objects() const
{
	return (m_objects);
}

IC CALifeObjectRegistry::OBJECT_REGISTRY& CALifeObjectRegistry::objects()
{
	return (m_objects);
}
