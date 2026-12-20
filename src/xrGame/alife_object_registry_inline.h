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

IC void CALifeObjectRegistry::add(CSE_ALifeDynamicObject* object)
{
	if (objects().find(object->ID) != objects().end())
	{
		THROW2((*(objects().find(object->ID))).second == object,
		       "The specified object is already presented in the Object Registry!");
		THROW2((*(objects().find(object->ID))).second != object,
		       "Object with the specified ID is already presented in the Object Registry!");
	}

	if (object->m_world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
	{
		object->m_world_id = allocate_world_id(object->ID == 0);
	}
	else
	{
		m_world_id_counter.observe(object->m_world_id);
	}

	m_objects.insert(std::make_pair(object->ID, object));
	m_objects_by_world_id[object->m_world_id] = object;
}

IC void CALifeObjectRegistry::remove(const ALife::_OBJECT_ID& id, bool no_assert)
{
	OBJECT_REGISTRY::iterator I = m_objects.find(id);
	if (I == m_objects.end())
	{
		THROW2(no_assert, "The specified object hasn't been found in the Object Registry!");
		return;
	}

	if ((*I).second && (*I).second->m_world_id != lostzone::world_id::INVALID_WORLD_ENTITY_ID)
	{
		auto wit = m_objects_by_world_id.find((*I).second->m_world_id);
		if (wit != m_objects_by_world_id.end() && wit->second == (*I).second)
			m_objects_by_world_id.erase(wit);
	}

	m_objects.erase(I);
}

IC CSE_ALifeDynamicObject* CALifeObjectRegistry::object(const ALife::_OBJECT_ID& id, bool no_assert) const
{
	START_PROFILE("ALife/objects::object")
		OBJECT_REGISTRY::const_iterator I = objects().find(id);

		if (objects().end() == I)
		{
#ifdef DEBUG
		if (!no_assert)
			Msg					("There is no object with id %d!",id);
#endif
			THROW2(no_assert, "Specified object hasn't been found in the object registry!");
			return (0);
		}

		return ((*I).second);
	STOP_PROFILE
}

IC CSE_ALifeDynamicObject* CALifeObjectRegistry::object_by_world_id(ALife::WorldEntityId world_id, bool no_assert) const
{
	if (world_id == lostzone::world_id::INVALID_WORLD_ENTITY_ID)
		return (0);
	auto I = m_objects_by_world_id.find(world_id);
	if (I == m_objects_by_world_id.end())
	{
		THROW2(no_assert, "Specified object hasn't been found in the WorldEntityId registry!");
		return (0);
	}
	return I->second;
}

IC const CALifeObjectRegistry::OBJECT_REGISTRY& CALifeObjectRegistry::objects() const
{
	return (m_objects);
}

IC CALifeObjectRegistry::OBJECT_REGISTRY& CALifeObjectRegistry::objects()
{
	return (m_objects);
}
