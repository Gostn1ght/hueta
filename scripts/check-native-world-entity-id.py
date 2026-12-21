"""CI: native C++17 verification of WorldEntityId (u64) / NetEntityId (u16) core contract."""
from pathlib import Path
from tempfile import TemporaryDirectory
import os
import subprocess

root = Path(__file__).resolve().parents[1]
header_dir = root / "src" / "xrServerEntities"
assert (header_dir / "world_entity_id.h").exists()

source = r'''
#include "world_entity_id.h"
#include <cassert>
#include <cstdint>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

using namespace lostzone::world_id;

static void test_decimal_codec_and_high_64bit()
{
	char buf[32];
	WorldEntityId parsed = 0;

	// Invalid / sentinel
	assert(format_world_id(INVALID_WORLD_ENTITY_ID, buf, sizeof(buf)) == 0);
	assert(buf[0] == '\0');
	assert(format_world_id_str(INVALID_WORLD_ENTITY_ID).empty());
	assert(!parse_world_id(nullptr, parsed));
	assert(!parse_world_id("", parsed));
	assert(!parse_world_id("0", parsed));
	assert(!parse_world_id("01", parsed));
	assert(!parse_world_id("-1", parsed));
	assert(!parse_world_id("+1", parsed));
	assert(!parse_world_id(" 1", parsed));
	assert(!parse_world_id("1 ", parsed));
	assert(!parse_world_id("12a", parsed));
	assert(!parse_world_id("18446744073709551616", parsed)); // UINT64_MAX + 1
	assert(!parse_world_id("999999999999999999999", parsed));

	// Values crossing 2^16, 2^32, 2^53 (Lua double precision cliff), 2^63, 2^64-1
	const WorldEntityId test_values[] = {
		1ull,
		2ull,
		65535ull,
		65536ull,
		(1ull << 32),
		(1ull << 32) + 1ull,
		(1ull << 32) + 987654321ull,
		(1ull << 53) - 1ull,
		(1ull << 53),
		(1ull << 53) + 1ull, // Would silently collide with 2^53 if passed through Lua double!
		(1ull << 53) + 2ull,
		(1ull << 63),
		(std::numeric_limits<WorldEntityId>::max)() - 1ull,
		(std::numeric_limits<WorldEntityId>::max)(),
	};
	for (WorldEntityId v : test_values)
	{
		const std::string s = format_world_id_str(v);
		assert(!s.empty());
		assert(parse_world_id(s.c_str(), parsed) && parsed == v);
	}
	// Distinct strings above 2^53 stay distinct
	assert(format_world_id_str((1ull << 53)) != format_world_id_str((1ull << 53) + 1ull));
	// Zero-allocation luabind LPCSTR formatter
	assert(std::string(format_world_id_cstr(INVALID_WORLD_ENTITY_ID)).empty());
	const char* c1 = format_world_id_cstr((1ull << 53));
	const char* c2 = format_world_id_cstr((1ull << 53) + 1ull);
	assert(std::string(c1) == "9007199254740992");
	assert(std::string(c2) == "9007199254740993");
	for (int i = 0; i < 40; ++i)
	{
		const WorldEntityId v = (1ull << 32) + static_cast<WorldEntityId>(i);
		assert(parse_world_id(format_world_id_cstr(v), parsed) && parsed == v);
	}
}

static void test_monotonic_counter_restore_and_cross_world()
{
	WorldEntityIdCounter c;
	assert(c.allocate_story_actor() == STORY_ACTOR_WORLD_ENTITY_ID);
	const WorldEntityId a = c.allocate();
	const WorldEntityId b = c.allocate();
	assert(a == 2ull && b == 3ull && c.next_id() == 4ull);

	// Counter restoration must take max(saved_next, max_loaded + 1)
	c.restore(100ull, 50ull);
	assert(c.next_id() == 100ull);
	assert(c.allocate() == 100ull);

	// Even if saved_next lagged behind a high (>2^32) loaded ID, restore prevents collision
	const WorldEntityId high_id = (1ull << 32) + 77777ull;
	c.restore(500ull, high_id);
	assert(c.next_id() == high_id + 1ull);
	assert(c.allocate() == high_id + 1ull);

	// Overflow guard at UINT64_MAX: never wraps around to 0 or 1
	c.restore((std::numeric_limits<WorldEntityId>::max)(), 0ull);
	assert(c.allocate() == (std::numeric_limits<WorldEntityId>::max)());
	assert(c.exhausted());
	assert(c.allocate() == INVALID_WORLD_ENTITY_ID);

	// Cross-world transfer allocates fresh ID in destination world while recording origin lineage
	WorldEntityIdCounter world_b((1ull << 32) + 100ull);
	CrossWorldLineage lineage;
	const WorldEntityId arrived = allocate_for_cross_world_arrival(world_b, 0xCAFEBABEull, high_id, 5ull, lineage);
	assert(arrived == (1ull << 32) + 100ull);
	assert(lineage.has_origin());
	assert(lineage.origin_world_id == 0xCAFEBABEull);
	assert(lineage.origin_world_entity_id == high_id);
	assert(lineage.transfer_epoch == 5ull);
}

static void test_two_pass_legacy_migration()
{
	// Pass 1 builds complete map (including forward references: object 20 references parent 500 loaded later)
	WorldEntityIdCounter counter((1ull << 32) + 10ull); // Test IDs > 2^32 during migration too!
	LegacyIdRemap remap;
	const WorldEntityId actor_wid = remap.register_legacy_object(0, true, counter);
	const WorldEntityId child_wid = remap.register_legacy_object(20, false, counter);
	const WorldEntityId parent_wid = remap.register_legacy_object(500, false, counter);
	const WorldEntityId smart_wid = remap.register_legacy_object(1000, false, counter);

	assert(actor_wid == STORY_ACTOR_WORLD_ENTITY_ID);
	assert(child_wid == (1ull << 32) + 10ull);
	assert(parent_wid == (1ull << 32) + 11ull);
	assert(smart_wid == (1ull << 32) + 12ull);
	assert(counter.next_id() == (1ull << 32) + 13ull);

	// Pass 2 resolves forward, backward, sentinel, and dangling references
	assert(remap.resolve(500) == parent_wid);
	assert(remap.resolve(0) == actor_wid);
	assert(remap.resolve(INVALID_NET_ENTITY_ID) == INVALID_WORLD_ENTITY_ID);
	assert(remap.resolve(9999) == INVALID_WORLD_ENTITY_ID); // dangling
	assert(remap.resolve_u32(0xFFFFFFFFu) == INVALID_WORLD_ENTITY_ID);
	assert(remap.resolve_u32(1000u) == smart_wid);
	assert(remap.dangling_refs() == 1u);
	assert(remap.rewritten_refs() == 3u);

	std::vector<std::uint16_t> legacy_members = {20, 500, 7777};
	std::vector<WorldEntityId> migrated_members;
	remap.resolve_vector(legacy_members, migrated_members);
	assert(migrated_members.size() == 2u);
	assert(migrated_members[0] == child_wid && migrated_members[1] == parent_wid);
	assert(remap.dangling_refs() == 2u);
}

static void test_net_slot_pool_quarantine_fencing_and_exhaustion()
{
	// Small pool of 4 slots (0..3) to rigorously exercise exhaustion, quarantine, and generation fencing
	NetEntitySlotPool pool(4u, /*min_flush_cycles=*/2u, /*quarantine_ms=*/2000u);

	const WorldEntityId w_actor = STORY_ACTOR_WORLD_ENTITY_ID;
	const WorldEntityId w1 = (1ull << 32) + 1ull;
	const WorldEntityId w2 = (1ull << 32) + 2ull;
	const WorldEntityId w3 = (1ull << 32) + 3ull;
	const WorldEntityId w4 = (1ull << 32) + 4ull;

	std::uint32_t g_actor = 0, g1 = 0, g2 = 0, g3 = 0;
	const NetEntityId n_actor = pool.try_allocate(w_actor, STORY_ACTOR_NET_ENTITY_ID, &g_actor);
	const NetEntityId n1 = pool.try_allocate(w1, INVALID_NET_ENTITY_ID, &g1);
	const NetEntityId n2 = pool.try_allocate(w2, INVALID_NET_ENTITY_ID, &g2);
	const NetEntityId n3 = pool.try_allocate(w3, INVALID_NET_ENTITY_ID, &g3);
	assert(n_actor == 0 && n1 == 1 && n2 == 2 && n3 == 3);
	assert(g_actor == 1 && g1 == 1 && g2 == 1 && g3 == 1);

	// Duplicate allocation for already-online WorldEntityId returns the same slot without leak
	std::uint32_t g1_dup = 0;
	assert(pool.try_allocate(w1, INVALID_NET_ENTITY_ID, &g1_dup) == n1 && g1_dup == g1);
	assert(pool.stats().occupied == 4u);

	// Pool exhaustion: returns INVALID_NET_ENTITY_ID gracefully without crashing
	std::uint32_t g4 = 999;
	assert(pool.try_allocate(w4, INVALID_NET_ENTITY_ID, &g4) == INVALID_NET_ENTITY_ID);
	assert(g4 == 0u && pool.stats().exhaustions == 1u);

	// Release n1 into quarantine: slot is NOT immediately reusable on the same tick before replication flush!
	assert(pool.release(n1, /*now_ms=*/1000u));
	assert(pool.is_quarantined(n1));
	assert(pool.find_net_id(w1) == INVALID_NET_ENTITY_ID);
	assert(pool.find_world_id(n1) == INVALID_WORLD_ENTITY_ID);
	assert(!pool.verify_event_generation(n1, g1)); // Stale event rejected immediately while quarantined
	assert(pool.try_allocate(w4, INVALID_NET_ENTITY_ID, &g4) == INVALID_NET_ENTITY_ID); // Cannot reuse same tick!

	// After 1 replication flush (GE_DESTROY flushed to clients), emergency reclaim works if pool is full
	pool.on_replication_flush(/*now_ms=*/1050u);
	const NetEntityId n4 = pool.try_allocate(w4, INVALID_NET_ENTITY_ID, &g4);
	assert(n4 == n1);
	assert(g4 == g1 + 1u); // Generation strictly incremented!
	assert(pool.find_world_id(n4) == w4);
	assert(pool.find_net_id(w4) == n4);

	// CRITICAL: delayed event from old w1 targeting (n1, g1) MUST be rejected against new w4 at (n1, g4)!
	assert(!pool.verify_event_generation(n1, g1));
	assert(pool.verify_event_generation(n4, g4));

	// Normal online -> offline -> online cycle: WorldEntityId stays identical, net slots never leak
	const std::uint32_t limit = 32u;
	NetEntitySlotPool stress_pool(limit, 2u, 100u);
	std::unordered_set<WorldEntityId> offline_world;
	for (WorldEntityId w = 100; w < 2100; ++w)
		offline_world.insert(w); // 2000 offline objects hold ZERO net slots!
	assert(stress_pool.stats().occupied == 0u);

	for (std::uint32_t round = 0; round < 200; ++round)
	{
		std::vector<NetEntityId> active;
		for (std::uint32_t k = 0; k < 20; ++k)
		{
			const WorldEntityId wid = 100ull + ((round * 17u + k) % 2000u);
			std::uint32_t gen = 0;
			const NetEntityId nid = stress_pool.try_allocate(wid, INVALID_NET_ENTITY_ID, &gen);
			assert(nid != INVALID_NET_ENTITY_ID && gen >= 1u);
			assert(stress_pool.find_world_id(nid) == wid);
			active.push_back(nid);
		}
		for (NetEntityId nid : active)
			assert(stress_pool.release(nid, round * 200u));
		stress_pool.on_replication_flush(round * 200u + 50u);
		stress_pool.on_replication_flush(round * 200u + 150u);
	}
	const auto st = stress_pool.stats();
	assert(st.occupied == 0u);
	assert(st.quarantined == 0u);
	assert(st.free_slots == limit);
	assert(st.online_world_bindings == 0u);
	assert(st.peak_occupied == 20u); // 2000 offline objects never inflated peak net slots!
	assert(st.exhaustions == 0u);
}

int main()
{
	test_decimal_codec_and_high_64bit();
	test_monotonic_counter_restore_and_cross_world();
	test_two_pass_legacy_migration();
	test_net_slot_pool_quarantine_fencing_and_exhaustion();
	return 0;
}
'''

if os.environ.get("GITHUB_ACTIONS") != "true":
    raise SystemExit("Native checks run only on GitHub Actions")

with TemporaryDirectory(prefix="world-entity-id-") as temporary:
    p = Path(temporary)
    cpp = p / "world_entity_id_test.cpp"
    exe = p / ("world_entity_id_test.exe" if os.name == "nt" else "world_entity_id_test")
    cpp.write_text(source, encoding="utf-8")
    if os.name == "nt":
        args = ["cl", "/nologo", "/std:c++17", "/EHsc", "/W4", "/WX", f"/I{header_dir}", str(cpp), f"/Fe:{exe}"]
    else:
        args = ["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", f"-I{header_dir}", str(cpp), "-o", str(exe)]
    subprocess.run(args, cwd=p, check=True)
    subprocess.run([str(exe)], cwd=p, check=True)

print("PASS native WorldEntityId/NetEntityId contract: lossless >2^32/>2^53 decimal codec, monotonic counter restore, cross-world lineage, 2-pass migration, post-flush quarantine, generation fencing, zero-leak stress and graceful exhaustion")
