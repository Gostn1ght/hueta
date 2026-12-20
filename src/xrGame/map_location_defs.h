#pragma once
#include "alife_abstract_registry.h"
#include "alife_space.h"

class CMapLocation;

struct SLocationKey : public IPureSerializeObject<IReader, IWriter>, public IPureDestroyableObject
{
	shared_str spot_type;
	u16 object_id;
	ALife::WorldEntityId object_world_id;
	CMapLocation* location;
	bool actual;

	SLocationKey(shared_str s, u16 id): spot_type(s), object_id(id), object_world_id(lostzone::world_id::INVALID_WORLD_ENTITY_ID), location(NULL), actual(true)
	{
	};

	SLocationKey(): spot_type(NULL), object_id(0), object_world_id(lostzone::world_id::INVALID_WORLD_ENTITY_ID), location(NULL), actual(true)
	{
	};

	bool operator <(const SLocationKey& key) const
	{
		if (actual == key.actual)
			return location < key.location;
		else
			return actual > key.actual;
	} //move non-actual to tail

	virtual void save(IWriter& stream);
	virtual void load(IReader& stream);
	virtual void destroy();
};

DEFINE_VECTOR(SLocationKey, Locations, Locations_it);

struct CMapLocationRegistry : public CALifeAbstractRegistry<u16, Locations>
{
	virtual void save(IWriter& stream);
};
