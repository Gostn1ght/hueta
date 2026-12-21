#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace lostzone
{
namespace world_id
{

using WorldEntityId = std::uint64_t;
using NetEntityId = std::uint16_t;

constexpr WorldEntityId INVALID_WORLD_ENTITY_ID = 0ull;
constexpr WorldEntityId STORY_ACTOR_WORLD_ENTITY_ID = 1ull;
constexpr WorldEntityId FIRST_DYNAMIC_WORLD_ENTITY_ID = 2ull;

constexpr NetEntityId INVALID_NET_ENTITY_ID = 0xFFFFu;
constexpr NetEntityId STORY_ACTOR_NET_ENTITY_ID = 0u;
constexpr std::uint32_t MAX_NET_ENTITY_SLOTS = 65535u; // Valid NetEntityId range: [0 .. 65534]

// Save format v7 chunk sub-versions and per-object reference bitmask.
constexpr std::uint32_t WORLD_ID_CHUNK_VERSION = 1u;
constexpr std::uint32_t REGISTRY_WID_CHUNK_VERSION = 1u;

constexpr std::uint16_t WID_FLAG_PH_SKELETON_SOURCE      = (1u << 0);
constexpr std::uint16_t WID_FLAG_GROUP_ABSTRACT_MEMBERS  = (1u << 1);
constexpr std::uint16_t WID_FLAG_PDA_ORIGINAL_OWNER      = (1u << 2);
constexpr std::uint16_t WID_FLAG_CUSTOM_ZONE_OWNER       = (1u << 3);
constexpr std::uint16_t WID_FLAG_CREATURE_LINKS          = (1u << 4);
constexpr std::uint16_t WID_FLAG_MONSTER_SMART_TERRAIN   = (1u << 5);
constexpr std::uint16_t WID_FLAG_ACTOR_HOLDER            = (1u << 6);
constexpr std::uint16_t WID_FLAG_MONSTER_BASE_SPEC       = (1u << 7);
constexpr std::uint16_t WID_FLAG_ONLINE_OFFLINE_MEMBERS  = (1u << 8);
constexpr std::uint16_t WID_FLAG_DEFER_SUBCLASS_MIGRATE  = (1u << 15);

// Protocol version for WorldEntityId + slot-generation event fencing.
// Explicitly NOT backwards compatible with protocol v2.
constexpr std::uint32_t NET_PROTOCOL_VERSION_WORLD_ID = 3u;
constexpr std::uint32_t NET_AUTH_PROTO_MAGIC = 0x50565A4Cu; // 'LZVP'

inline bool is_valid_world_id(WorldEntityId id) noexcept
{
	return id != INVALID_WORLD_ENTITY_ID;
}

inline bool is_valid_net_id(NetEntityId id) noexcept
{
	return id != INVALID_NET_ENTITY_ID;
}

// Canonical lossless decimal string formatting for Lua & JSON.
// Never pass WorldEntityId (u64) through Lua number (double, 53-bit mantissa)
// or JSON number. Returns empty string for INVALID_WORLD_ENTITY_ID (0).
inline std::size_t format_world_id(WorldEntityId id, char* out, std::size_t cap) noexcept
{
	if (!out || cap == 0)
		return 0;
	if (id == INVALID_WORLD_ENTITY_ID)
	{
		out[0] = '\0';
		return 0;
	}
	char tmp[24];
	std::size_t len = 0;
	while (id > 0)
	{
		tmp[len++] = static_cast<char>('0' + (id % 10ull));
		id /= 10ull;
	}
	if (len + 1 > cap)
	{
		out[0] = '\0';
		return 0;
	}
	for (std::size_t i = 0; i < len; ++i)
		out[i] = tmp[len - 1 - i];
	out[len] = '\0';
	return len;
}

inline std::string format_world_id_str(WorldEntityId id)
{
	char buf[24];
	const std::size_t n = format_world_id(id, buf, sizeof(buf));
	return std::string(buf, n);
}

// Zero-allocation C-string formatter for X-Ray luabind (which converts LPCSTR natively,
// unlike xr_string which uses xalloc<char> and has no luabind converter).
inline const char* format_world_id_cstr(WorldEntityId id) noexcept
{
	thread_local char ring[32][24];
	thread_local unsigned idx = 0;
	char* slot = ring[idx++ & 31u];
	format_world_id(id, slot, 24);
	return slot;
}

// Strict canonical decimal parser for u64 WorldEntityId.
// Rejects null, empty, "0", leading zeros ("01"), whitespace, signs,
// non-digits, and values exceeding UINT64_MAX.
inline bool parse_world_id(const char* text, WorldEntityId& out) noexcept
{
	out = INVALID_WORLD_ENTITY_ID;
	if (!text || text[0] == '\0')
		return false;
	if (text[0] == '0')
		return false; // Rejects "0" and leading zeros like "0123"
	constexpr std::uint64_t max_val = (std::numeric_limits<std::uint64_t>::max)();
	constexpr std::uint64_t max_div10 = max_val / 10ull;
	constexpr std::uint64_t max_mod10 = max_val % 10ull;
	std::uint64_t acc = 0;
	for (const char* p = text; *p != '\0'; ++p)
	{
		if (*p < '0' || *p > '9')
			return false;
		const std::uint64_t digit = static_cast<std::uint64_t>(*p - '0');
		if (acc > max_div10 || (acc == max_div10 && digit > max_mod10))
			return false;
		acc = acc * 10ull + digit;
	}
	if (acc == INVALID_WORLD_ENTITY_ID)
		return false;
	out = acc;
	return true;
}

// Monotonic per-world 64-bit entity ID generator.
// Never reuses IDs after deletion. Persisted in WORLD_ID_CHUNK_DATA with the world.
class WorldEntityIdCounter
{
public:
	explicit WorldEntityIdCounter(WorldEntityId initial_next = FIRST_DYNAMIC_WORLD_ENTITY_ID) noexcept
		: m_next_id(initial_next < FIRST_DYNAMIC_WORLD_ENTITY_ID ? FIRST_DYNAMIC_WORLD_ENTITY_ID : initial_next)
		, m_total_allocated(0)
		, m_exhausted(false)
	{
	}

	void reset(WorldEntityId initial_next = FIRST_DYNAMIC_WORLD_ENTITY_ID) noexcept
	{
		m_next_id = initial_next < FIRST_DYNAMIC_WORLD_ENTITY_ID ? FIRST_DYNAMIC_WORLD_ENTITY_ID : initial_next;
		m_total_allocated = 0;
		m_exhausted = false;
	}

	WorldEntityId next_id() const noexcept { return m_next_id; }
	std::uint64_t total_allocated() const noexcept { return m_total_allocated; }
	bool exhausted() const noexcept { return m_exhausted; }

	WorldEntityId allocate_story_actor() noexcept
	{
		if (m_next_id < FIRST_DYNAMIC_WORLD_ENTITY_ID)
			m_next_id = FIRST_DYNAMIC_WORLD_ENTITY_ID;
		++m_total_allocated;
		return STORY_ACTOR_WORLD_ENTITY_ID;
	}

	WorldEntityId allocate() noexcept
	{
		if (m_exhausted)
			return INVALID_WORLD_ENTITY_ID;
		const WorldEntityId issued = m_next_id;
		if (issued == (std::numeric_limits<WorldEntityId>::max)())
		{
			m_exhausted = true;
		}
		else
		{
			++m_next_id;
		}
		++m_total_allocated;
		return issued;
	}

	// Ensure counter stays strictly above any loaded/observed entity ID.
	void observe(WorldEntityId existing) noexcept
	{
		if (existing == INVALID_WORLD_ENTITY_ID)
			return;
		if (existing == (std::numeric_limits<WorldEntityId>::max)())
		{
			m_next_id = existing;
			m_exhausted = true;
			return;
		}
		if (existing >= m_next_id)
		{
			m_next_id = existing + 1ull;
			m_exhausted = false;
		}
	}

	// Restore counter from persisted world header AND observed max loaded ID.
	void restore(WorldEntityId saved_next, WorldEntityId max_loaded) noexcept
	{
		WorldEntityId target = FIRST_DYNAMIC_WORLD_ENTITY_ID;
		if (saved_next > target)
			target = saved_next;
		m_exhausted = false;
		if (max_loaded == (std::numeric_limits<WorldEntityId>::max)())
		{
			m_next_id = max_loaded;
			m_exhausted = true;
			return;
		}
		if (max_loaded != INVALID_WORLD_ENTITY_ID && (max_loaded + 1ull) > target)
			target = max_loaded + 1ull;
		m_next_id = target;
	}

private:
	WorldEntityId m_next_id;
	std::uint64_t m_total_allocated;
	bool m_exhausted;
};

// Cross-world transfer lineage:
// Rule: WorldEntityId is strictly world-scoped and monotonic per world save.
// When an entity (character item, vehicle+trunk, NPC squad member) transfers
// from source world A to destination world B:
//   1. World A retires the source entity; its WorldEntityId is NEVER reused on A.
//   2. Transfer payload records (origin_world_id, origin_world_entity_id)
//      alongside global item_uid / character_id / netcoop_persistent_id.
//   3. World B issues a fresh monotonic WorldEntityId from B's counter so
//      destination uniqueness can never collide with foreign worlds, while
//      preserving origin lineage for audit & anti-duplication.
struct CrossWorldLineage
{
	std::uint64_t origin_world_id = 0;
	WorldEntityId origin_world_entity_id = INVALID_WORLD_ENTITY_ID;
	std::uint64_t transfer_epoch = 0;

	bool has_origin() const noexcept
	{
		return origin_world_id != 0 && origin_world_entity_id != INVALID_WORLD_ENTITY_ID;
	}
};

inline WorldEntityId allocate_for_cross_world_arrival(
	WorldEntityIdCounter& destination_counter,
	std::uint64_t source_world_id,
	WorldEntityId source_world_entity_id,
	std::uint64_t transfer_epoch,
	CrossWorldLineage& out_lineage) noexcept
{
	out_lineage.origin_world_id = source_world_id;
	out_lineage.origin_world_entity_id = source_world_entity_id;
	out_lineage.transfer_epoch = transfer_epoch;
	return destination_counter.allocate();
}

// Telemetry snapshot for NetEntitySlotPool.
struct NetPoolStats
{
	std::uint32_t slot_limit = MAX_NET_ENTITY_SLOTS;
	std::uint32_t occupied = 0;
	std::uint32_t quarantined = 0;
	std::uint32_t free_slots = 0;
	std::uint32_t peak_occupied = 0;
	std::uint32_t online_world_bindings = 0;
	std::uint64_t total_allocations = 0;
	std::uint64_t total_releases = 0;
	std::uint64_t exhaustions = 0;
	std::uint64_t stale_event_rejects = 0;
};

// Online NetEntityId (u16) pool + WorldEntityId <-> NetEntityId binding table.
// Features:
//   - Offline A-Life objects hold ZERO slots.
//   - Freed slots enter post-replication-flush quarantine before reuse.
//   - Every allocation increments per-slot u32 generation (never 0) so delayed
//     events targeting an old object are deterministically rejected even after
//     a slot is eventually reused.
//   - Graceful exhaustion: returns INVALID_NET_ENTITY_ID (0xFFFF) without crash.
class NetEntitySlotPool
{
public:
	enum class SlotState : std::uint8_t
	{
		Free = 0,
		Occupied = 1,
		Quarantined = 2
	};

	struct Slot
	{
		SlotState state = SlotState::Free;
		std::uint32_t generation = 0;
		WorldEntityId world_id = INVALID_WORLD_ENTITY_ID;
		std::uint64_t release_flush_tick = 0;
		std::uint32_t release_time_ms = 0;
	};

	explicit NetEntitySlotPool(
		std::uint32_t slot_limit = MAX_NET_ENTITY_SLOTS,
		std::uint32_t min_flush_cycles = 2u,
		std::uint32_t quarantine_ms = 2000u)
		: m_slot_limit(clamp_limit(slot_limit))
		, m_min_flush_cycles(min_flush_cycles == 0 ? 1u : min_flush_cycles)
		, m_quarantine_ms(quarantine_ms)
	{
		reset(m_slot_limit);
	}

	void reset(std::uint32_t slot_limit = MAX_NET_ENTITY_SLOTS)
	{
		m_slot_limit = clamp_limit(slot_limit);
		m_slots.assign(m_slot_limit, Slot{});
		m_free_queue.clear();
		m_quarantine_queue.clear();
		m_world_to_net.clear();
		// Reserve slot 0 for preferred allocation (story actor) by queuing 1..limit-1 first, then 0 last.
		for (std::uint32_t i = 1; i < m_slot_limit; ++i)
			m_free_queue.push_back(static_cast<NetEntityId>(i));
		if (m_slot_limit > 0)
			m_free_queue.push_back(static_cast<NetEntityId>(0));
		m_occupied = 0;
		m_quarantined = 0;
		m_peak_occupied = 0;
		m_total_allocations = 0;
		m_total_releases = 0;
		m_exhaustions = 0;
		m_stale_event_rejects = 0;
		m_flush_tick = 0;
	}

	void set_policy(std::uint32_t min_flush_cycles, std::uint32_t quarantine_ms) noexcept
	{
		m_min_flush_cycles = min_flush_cycles == 0 ? 1u : min_flush_cycles;
		m_quarantine_ms = quarantine_ms;
	}

	std::uint32_t slot_limit() const noexcept { return m_slot_limit; }

	// Allocate a NetEntityId slot. Returns INVALID_NET_ENTITY_ID if pool is exhausted.
	// If world_id != 0 and already bound to an occupied slot, returns that existing slot
	// (preventing duplicate online net slots for the same world entity).
	NetEntityId try_allocate(
		WorldEntityId world_id = INVALID_WORLD_ENTITY_ID,
		NetEntityId preferred = INVALID_NET_ENTITY_ID,
		std::uint32_t* out_generation = nullptr)
	{
		if (world_id != INVALID_WORLD_ENTITY_ID)
		{
			auto existing = m_world_to_net.find(world_id);
			if (existing != m_world_to_net.end())
			{
				const NetEntityId nid = existing->second;
				if (out_generation)
					*out_generation = m_slots[nid].generation;
				return nid;
			}
		}

		NetEntityId chosen = INVALID_NET_ENTITY_ID;

		// 1. Try preferred slot if specified and free.
		if (preferred != INVALID_NET_ENTITY_ID && preferred < m_slot_limit)
		{
			if (m_slots[preferred].state == SlotState::Free)
			{
				chosen = preferred;
				// Lazy removal from m_free_queue: allocate checks state == Free when popping.
			}
		}

		// 2. Pop oldest free slot (FIFO maximizes reuse distance).
		if (chosen == INVALID_NET_ENTITY_ID)
		{
			while (!m_free_queue.empty())
			{
				const NetEntityId candidate = m_free_queue.front();
				m_free_queue.pop_front();
				if (candidate < m_slot_limit && m_slots[candidate].state == SlotState::Free)
				{
					chosen = candidate;
					break;
				}
			}
		}

		// 3. Emergency reclaim ONLY from quarantined slots that have ALREADY survived
		// at least one replication flush tick (never mid-tick before GE_DESTROY flushes!).
		if (chosen == INVALID_NET_ENTITY_ID)
		{
			while (!m_quarantine_queue.empty())
			{
				const NetEntityId candidate = m_quarantine_queue.front();
				if (candidate >= m_slot_limit || m_slots[candidate].state != SlotState::Quarantined)
				{
					m_quarantine_queue.pop_front();
					continue;
				}
				if (m_flush_tick <= m_slots[candidate].release_flush_tick)
					break; // Remaining quarantined entries are same-tick or newer.
				m_quarantine_queue.pop_front();
				--m_quarantined;
				m_slots[candidate].state = SlotState::Free;
				chosen = candidate;
				break;
			}
		}

		if (chosen == INVALID_NET_ENTITY_ID)
		{
			++m_exhaustions;
			if (out_generation)
				*out_generation = 0;
			return INVALID_NET_ENTITY_ID;
		}

		Slot& s = m_slots[chosen];
		s.state = SlotState::Occupied;
		s.generation = next_generation(s.generation);
		s.world_id = world_id;
		s.release_flush_tick = 0;
		s.release_time_ms = 0;
		++m_occupied;
		++m_total_allocations;
		if (m_occupied > m_peak_occupied)
			m_peak_occupied = m_occupied;
		if (world_id != INVALID_WORLD_ENTITY_ID)
			m_world_to_net[world_id] = chosen;
		if (out_generation)
			*out_generation = s.generation;
		return chosen;
	}

	// Bind/update world_id on an already-occupied slot (e.g. after Process_spawn assigns WorldEntityId).
	bool bind_world_id(NetEntityId net_id, WorldEntityId world_id)
	{
		if (net_id >= m_slot_limit || m_slots[net_id].state != SlotState::Occupied)
			return false;
		if (m_slots[net_id].world_id == world_id)
			return true;
		if (world_id != INVALID_WORLD_ENTITY_ID)
		{
			auto it = m_world_to_net.find(world_id);
			if (it != m_world_to_net.end() && it->second != net_id)
				return false; // Another online slot already owns this WorldEntityId
		}
		if (m_slots[net_id].world_id != INVALID_WORLD_ENTITY_ID)
			m_world_to_net.erase(m_slots[net_id].world_id);
		m_slots[net_id].world_id = world_id;
		if (world_id != INVALID_WORLD_ENTITY_ID)
			m_world_to_net[world_id] = net_id;
		return true;
	}

	// Check if at least `needed` slots can currently be allocated (including flushed quarantine).
	bool has_capacity_for(std::uint32_t needed) const noexcept
	{
		if (needed == 0)
			return true;
		const std::uint32_t immediately_free = m_slot_limit - m_occupied - m_quarantined;
		if (immediately_free >= needed)
			return true;
		std::uint32_t avail = immediately_free;
		for (NetEntityId nid : m_quarantine_queue)
		{
			if (nid < m_slot_limit && m_slots[nid].state == SlotState::Quarantined &&
				m_flush_tick > m_slots[nid].release_flush_tick)
			{
				++avail;
				if (avail >= needed)
					return true;
			}
		}
		return false;
	}

	// Release an occupied NetEntityId into post-flush quarantine.
	// Unbinds WorldEntityId immediately so no new lookups resolve to the dying slot.
	bool release(NetEntityId net_id, std::uint32_t now_ms)
	{
		if (net_id >= m_slot_limit || m_slots[net_id].state != SlotState::Occupied)
			return false;
		Slot& s = m_slots[net_id];
		if (s.world_id != INVALID_WORLD_ENTITY_ID)
		{
			auto it = m_world_to_net.find(s.world_id);
			if (it != m_world_to_net.end() && it->second == net_id)
				m_world_to_net.erase(it);
			s.world_id = INVALID_WORLD_ENTITY_ID;
		}
		s.state = SlotState::Quarantined;
		s.release_flush_tick = m_flush_tick;
		s.release_time_ms = now_ms;
		--m_occupied;
		++m_quarantined;
		++m_total_releases;
		m_quarantine_queue.push_back(net_id);
		return true;
	}

	// Called at the end of server replication flush (SendUpdatesToAll + Flush_Clients_Buffers).
	// Promotes quarantined slots whose GE_DESTROY has flushed and cooldown elapsed back to free queue.
	std::uint32_t on_replication_flush(std::uint32_t now_ms)
	{
		++m_flush_tick;
		std::uint32_t promoted = 0;
		while (!m_quarantine_queue.empty())
		{
			const NetEntityId nid = m_quarantine_queue.front();
			if (nid >= m_slot_limit || m_slots[nid].state != SlotState::Quarantined)
			{
				m_quarantine_queue.pop_front();
				continue;
			}
			const Slot& s = m_slots[nid];
			const std::uint64_t flush_age = m_flush_tick - s.release_flush_tick;
			const std::uint32_t time_age = now_ms - s.release_time_ms; // wrap-safe unsigned subtraction
			if (flush_age < m_min_flush_cycles || time_age < m_quarantine_ms)
				break;
			m_quarantine_queue.pop_front();
			m_slots[nid].state = SlotState::Free;
			--m_quarantined;
			m_free_queue.push_back(nid);
			++promoted;
		}
		return promoted;
	}

	bool is_occupied(NetEntityId net_id) const noexcept
	{
		return net_id < m_slot_limit && m_slots[net_id].state == SlotState::Occupied;
	}

	bool is_quarantined(NetEntityId net_id) const noexcept
	{
		return net_id < m_slot_limit && m_slots[net_id].state == SlotState::Quarantined;
	}

	std::uint32_t generation_of(NetEntityId net_id) const noexcept
	{
		if (net_id >= m_slot_limit || m_slots[net_id].state != SlotState::Occupied)
			return 0u;
		return m_slots[net_id].generation;
	}

	WorldEntityId find_world_id(NetEntityId net_id) const noexcept
	{
		if (net_id >= m_slot_limit || m_slots[net_id].state != SlotState::Occupied)
			return INVALID_WORLD_ENTITY_ID;
		return m_slots[net_id].world_id;
	}

	NetEntityId find_net_id(WorldEntityId world_id) const noexcept
	{
		if (world_id == INVALID_WORLD_ENTITY_ID)
			return INVALID_NET_ENTITY_ID;
		auto it = m_world_to_net.find(world_id);
		return it != m_world_to_net.end() ? it->second : INVALID_NET_ENTITY_ID;
	}

	// Verify that a delayed/remote event targeting `net_id` matches the active entity's generation.
	// expected_gen == 0 is allowed ONLY for broadcast/global destination (INVALID_NET_ENTITY_ID).
	bool verify_event_generation(NetEntityId net_id, std::uint32_t expected_gen) noexcept
	{
		if (net_id == INVALID_NET_ENTITY_ID)
			return expected_gen == 0u;
		if (net_id >= m_slot_limit || m_slots[net_id].state != SlotState::Occupied)
		{
			++m_stale_event_rejects;
			return false;
		}
		if (expected_gen == 0u || m_slots[net_id].generation != expected_gen)
		{
			++m_stale_event_rejects;
			return false;
		}
		return true;
	}

	void record_stale_event_reject() noexcept
	{
		++m_stale_event_rejects;
	}

	NetPoolStats stats() const noexcept
	{
		NetPoolStats st;
		st.slot_limit = m_slot_limit;
		st.occupied = m_occupied;
		st.quarantined = m_quarantined;
		st.free_slots = m_slot_limit - m_occupied - m_quarantined;
		st.peak_occupied = m_peak_occupied;
		st.online_world_bindings = static_cast<std::uint32_t>(m_world_to_net.size());
		st.total_allocations = m_total_allocations;
		st.total_releases = m_total_releases;
		st.exhaustions = m_exhaustions;
		st.stale_event_rejects = m_stale_event_rejects;
		return st;
	}

private:
	static std::uint32_t clamp_limit(std::uint32_t lim) noexcept
	{
		if (lim == 0)
			return 1u;
		if (lim > MAX_NET_ENTITY_SLOTS)
			return MAX_NET_ENTITY_SLOTS;
		return lim;
	}

	static std::uint32_t next_generation(std::uint32_t current) noexcept
	{
		const std::uint32_t next = current + 1u;
		return next == 0u ? 1u : next; // Skip 0 so valid generations are always >= 1
	}

	std::uint32_t m_slot_limit;
	std::uint32_t m_min_flush_cycles;
	std::uint32_t m_quarantine_ms;
	std::vector<Slot> m_slots;
	std::deque<NetEntityId> m_free_queue;
	std::deque<NetEntityId> m_quarantine_queue;
	std::unordered_map<WorldEntityId, NetEntityId> m_world_to_net;
	std::uint32_t m_occupied = 0;
	std::uint32_t m_quarantined = 0;
	std::uint32_t m_peak_occupied = 0;
	std::uint64_t m_total_allocations = 0;
	std::uint64_t m_total_releases = 0;
	std::uint64_t m_exhaustions = 0;
	std::uint64_t m_stale_event_rejects = 0;
	std::uint64_t m_flush_tick = 0;
};

// Two-pass legacy v6 (u16) -> v7 (WorldEntityId u64) save migration table.
// Pass 1: register_legacy_object() for every loaded object in OBJECT_CHUNK_DATA.
// Pass 2: resolve() / resolve_u32() / resolve_vector() for all inter-object & registry references.
class LegacyIdRemap
{
public:
	void clear()
	{
		m_old_to_world.clear();
		m_world_to_old.clear();
		m_duplicate_old_ids = 0;
		m_rewritten_refs = 0;
		m_dangling_refs = 0;
	}

	// Pass 1: assign permanent WorldEntityId to each legacy u16 object.
	WorldEntityId register_legacy_object(
		std::uint16_t old_id,
		bool is_story_actor,
		WorldEntityIdCounter& counter)
	{
		auto existing = m_old_to_world.find(old_id);
		if (existing != m_old_to_world.end())
		{
			++m_duplicate_old_ids;
			return existing->second;
		}
		const WorldEntityId wid = (is_story_actor || old_id == 0u)
			? counter.allocate_story_actor()
			: counter.allocate();
		if (wid != INVALID_WORLD_ENTITY_ID)
		{
			m_old_to_world[old_id] = wid;
			m_world_to_old[wid] = old_id;
		}
		return wid;
	}

	// Pass 2: translate legacy u16 reference -> permanent WorldEntityId.
	WorldEntityId resolve(std::uint16_t old_id)
	{
		if (old_id == INVALID_NET_ENTITY_ID)
			return INVALID_WORLD_ENTITY_ID;
		auto it = m_old_to_world.find(old_id);
		if (it == m_old_to_world.end())
		{
			++m_dangling_refs;
			return INVALID_WORLD_ENTITY_ID;
		}
		++m_rewritten_refs;
		return it->second;
	}

	WorldEntityId resolve_readonly(std::uint16_t old_id) const noexcept
	{
		if (old_id == INVALID_NET_ENTITY_ID)
			return INVALID_WORLD_ENTITY_ID;
		auto it = m_old_to_world.find(old_id);
		return it != m_old_to_world.end() ? it->second : INVALID_WORLD_ENTITY_ID;
	}

	WorldEntityId resolve_u32(std::uint32_t old_id)
	{
		if (old_id == 0xFFFFFFFFu || old_id >= INVALID_NET_ENTITY_ID)
			return INVALID_WORLD_ENTITY_ID;
		return resolve(static_cast<std::uint16_t>(old_id));
	}

	template <typename VecIn, typename VecOut>
	void resolve_vector(const VecIn& legacy_ids, VecOut& out_world_ids)
	{
		out_world_ids.clear();
		out_world_ids.reserve(legacy_ids.size());
		for (const auto old_id : legacy_ids)
		{
			const WorldEntityId wid = resolve(static_cast<std::uint16_t>(old_id));
			if (wid != INVALID_WORLD_ENTITY_ID)
				out_world_ids.push_back(wid);
		}
	}

	std::size_t object_count() const noexcept { return m_old_to_world.size(); }
	std::uint64_t duplicate_old_ids() const noexcept { return m_duplicate_old_ids; }
	std::uint64_t rewritten_refs() const noexcept { return m_rewritten_refs; }
	std::uint64_t dangling_refs() const noexcept { return m_dangling_refs; }
	const std::unordered_map<std::uint16_t, WorldEntityId>& map() const noexcept { return m_old_to_world; }

private:
	std::unordered_map<std::uint16_t, WorldEntityId> m_old_to_world;
	std::unordered_map<WorldEntityId, std::uint16_t> m_world_to_old;
	std::uint64_t m_duplicate_old_ids = 0;
	std::uint64_t m_rewritten_refs = 0;
	std::uint64_t m_dangling_refs = 0;
};

} // namespace world_id
} // namespace lostzone
