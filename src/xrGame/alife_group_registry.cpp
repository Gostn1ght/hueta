////////////////////////////////////////////////////////////////////////////
//	Module 		: alife_group_registry.cpp
//	Created 	: 28.10.2005
//  Modified 	: 28.10.2005
//	Author		: Dmitriy Iassenev
//	Description : ALife group registry
////////////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "alife_group_registry.h"
#include "xrServer_Objects_ALife_Monsters.h"

CALifeGroupRegistry::~CALifeGroupRegistry()
{
}

void CALifeGroupRegistry::add(CSE_ALifeDynamicObject* object)
{
	CSE_ALifeOnlineOfflineGroup* group = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object);
	if (!group)
		return;

	OBJECTS::const_iterator I = objects().find(group->m_world_id);
	VERIFY(I == objects().end());
	m_objects.insert(std::make_pair(group->m_world_id, group));
}

void CALifeGroupRegistry::remove(CSE_ALifeDynamicObject* object)
{
	CSE_ALifeOnlineOfflineGroup* group = smart_cast<CSE_ALifeOnlineOfflineGroup*>(object);
	if (!group)
		return;

	OBJECTS::iterator I = m_objects.find(group->m_world_id);
	VERIFY(I != m_objects.end());
	m_objects.erase(I);
}

CALifeGroupRegistry::OBJECT& CALifeGroupRegistry::object(ALife::WorldEntityId id) const
{
	OBJECTS::const_iterator I = objects().find(id);
	VERIFY(I != objects().end());
	return (*(*I).second);
}

void CALifeGroupRegistry::on_after_game_load()
{
	OBJECTS::iterator I = m_objects.begin();
	OBJECTS::iterator E = m_objects.end();
	for (; I != E; ++I)
		(*I).second->on_after_game_load();
}
