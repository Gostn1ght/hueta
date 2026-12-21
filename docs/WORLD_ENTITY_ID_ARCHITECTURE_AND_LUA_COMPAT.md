# Lost Zone: Permanent 64-bit `WorldEntityId` & Online `NetEntityId` Architecture

Branch: `feat/world-entity-id-64` (isolated feature branch; **not** rolled out to production).

## 1. Two-ID Separation

| Concept | Type | Lifetime & Ownership | Representation in Lua / JSON / Save |
|---|---|---|---|
| **`WorldEntityId`** | `uint64_t` (`ALife::WorldEntityId`) | Permanent per-world instance ID allocated monotonically by the server (`WorldEntityIdCounter`), starting at `1` (`STORY_ACTOR_WORLD_ENTITY_ID = 1`), `0 = INVALID_WORLD_ENTITY_ID`. Never reused after deletion. Counter (`next_world_entity_id`) is persisted in save header and restored as `max(saved_next, max_loaded_id + 1)`. | **Canonical base-10 ASCII string** (`"4294967297"`, `"9007199254740993"`). **Never** passed through Lua `number` (IEEE-754 double truncates above `2^53`) or JSON `number`. |
| **`NetEntityId`** | `uint16_t` (`ALife::_OBJECT_ID`) | Ephemeral online replication slot (`0..65534`, `0xFFFF = offline / unattached`), managed by `xrServer::m_net_id_pool` (`lostzone::world_id::NetEntitySlotPool`). | `u16` on wire and in online `level.object_by_id(net_id)` / `db.storage[net_id]`. |

### Important Scope Limit
Separating `WorldEntityId (u64)` from `NetEntityId (u16)` removes the 16-bit ceiling on persistent world / offline A-Life objects and prevents offline entities from occupying online network slots (`ID == 0xFFFF` while offline). It does **not** widen the on-wire `NetEntityId` beyond `u16`, so the simultaneous **online replicated** entity cap per location server remains bounded by the `u16` pool (configurable for testing via `-netcoop_max_net_ids=N`).

## 2. Two Verifiable Implementation Stages

### Stage A (Commit `8c998dc11`): Persistent 64-bit IDs + Save v7 Migration
- Core header [`src/xrServerEntities/world_entity_id.h`](../src/xrServerEntities/world_entity_id.h): strict decimal codec, monotonic `WorldEntityIdCounter`, `CrossWorldLineage`, two-pass `LegacyIdMigrationMap`, and `NetEntitySlotPool` (with post-flush quarantine and per-slot `u32` generation fencing).
- Save version bumped `ALIFE_VERSION` `6 -> 7` (`WORLD_ID_CHUNK_DATA = 0x00000010` in `.scop` header + per-entity `m_world_id`, `m_parent_world_id`, `m_children_world_ids`, `m_smart_terrain_world_id`, `m_group_world_id`, `m_member_world_ids`, `m_origin_world_id`, `m_origin_world_entity_id`).
- Safe two-pass migration for v6 saves (`CALifeObjectRegistry::load` + standalone [`scripts/migrate-world-save-wid.py`](../scripts/migrate-world-save-wid.py)):
  1. Pass 1: assign deterministic `WorldEntityId` to every loaded v6 entity (`0 -> 1`, `id -> id + 1` or `--id-offset` for `> 2^32` testing) and populate `m_legacy_remap`.
  2. Pass 2: rewrite all parent, children, smart-terrain, squad/group, member, PDA original-owner, and `.scoc` Lua state references through `m_legacy_remap`.
  - Original v6 saves are never overwritten in place.

### Stage B (Current Commit): A-Life on `WorldEntityId`, Zero Offline Net Slots & Fenced Protocol v3
- **A-Life Registries on `WorldEntityId (u64)`:**
  - `CALifeObjectRegistry` (`m_objects`, `m_objects_by_net_id`)
  - `CALifeGraphRegistry` (`CALifeLevelRegistry` per-level object maps)
  - `CALifeScheduleRegistry`, `CALifeSmartTerrainRegistry`, `CALifeGroupRegistry`
  - `CALifeSwitchManager` allocates a `NetEntityId` from `xrServer::AllocateNetSlot(wid)` only when switching an entity **online** (`add_online`), and releases it back through `xrServer::ReleaseNetSlot(net_id)` when switching **offline** (`remove_online`). Offline entities remain at `ID == 0xFFFF` and occupy **0** network slots.
- **Post-Flush Quarantine & Graceful Exhaustion:**
  - Released `NetEntityId` slots enter quarantine until at least `2` replication flushes (`OnReplicationFlush`) **and** `500 ms` have elapsed after removal from network replication.
  - When all slots are exhausted (or capped via `-netcoop_max_net_ids=N`), `AllocateNetSlot` returns `0xFFFF` gracefully without aborting/crashing (`VERIFY`/`FATAL` removed); `switch_online` defers the entity in offline A-Life and logs a rate-limited diagnostic (`[Lost Zone][net-pool]`).
- **Explicitly Versioned Wire Protocol Change (`NETCOOP_PROTOCOL_VERSION = 3` — NOT Backwards Compatible with v2):**
  - `M_NETCOOP_SLOT_GEN`: sent by server alongside `M_SPAWN` and on late-joiner sync so clients know the authoritative `u32 generation` for every active `NetEntityId` slot.
  - `M_NETCOOP_EVENT_FENCED`: wraps client->server `GE_*` events with the sender's `(u16 target_net_id, u32 expected_generation)`. On the server, `xrServer::Process_event` rejects stale/delayed events whose `expected_generation != m_net_id_pool.generation(target_net_id)`, preventing a delayed packet for an old object from mutating a new object that later reuses the same `u16` slot.
  - Protocol v2 clients attempting to connect to a v3 server (and vice versa) are rejected during handshake with an explicit version mismatch instead of silently desyncing.
- **Cross-World Transfer Rules:**
  - `WorldEntityId` is unique within a single location world and its counter belongs to that world.
  - When a squad, NPC, item (`netcoop_transit.script`), or vehicle (`netcoop_vehicles.script`) transfers from world A to world B, world B allocates a fresh monotonic `WorldEntityId` from world B's counter, while preserving immutable provenance in `m_origin_world_id` + `m_origin_world_entity_id` (if not already set on a multi-hop transit, original origin is preserved).
  - Source world retires the entity permanently (ID is never reused); target world rejects duplicate `netcoop_persistent_id` entries if still live.

## 3. Separate List of Incompatible Lua Calls & Patterns

All Lua / script surfaces that assume a single `u16` ID serves simultaneously as A-Life key, persistent save key, and online network slot are catalogued below.

### Category A — `u64` Precision Loss in Lua `number` / JSON `number` (NEVER Allowed)
| Pattern / API | Why It Breaks | Canonical Replacement |
|---|---|---|
| `tonumber(se:world_id())` or storing `WorldEntityId` as Lua `number` | Lua 5.1 `number` is IEEE-754 `double` (53-bit significand). IDs `> 2^53` (`9007199254740992`) silently round and collide (`2^53 + 1 == 2^53`). | Always pass/store `WorldEntityId` as base-10 `string` (`se:world_id()`, `obj:world_id()`). |
| JSON numeric serialization of `WorldEntityId` | Standard JS/JSON parsers decode numbers as IEEE-754 `double`. | Emit/parse as JSON string (`"4294967297"`). |
| `packet:w_u16(id)` / `packet:r_u16()` for persistent entity refs in `STATE_Write`/`STATE_Read` (e.g. `smart_terrain.script`, `se_heli.script`, `treasure_manager.script`) | Truncates any ID `> 65534` and writes `65535` for all offline entities. | Write `u32` `WID7` (`0x57494437`) trailer + `w_stringZ(wid)` while keeping legacy `u16` read path for migration. |

### Category B — Full Registry Scans `for id = 1, 65534 do sim:object(id) end`
In Stage B, offline A-Life entities have `ID == 0xFFFF`, so scanning `1..65534` **misses every offline entity**.

| File | Location / Function | Status in `feat/world-entity-id-64` |
|---|---|---|
| `scripts/netcoop-overlay/server/netcoop_server_compat.script` | `world_stash_ids()` | **Fixed** (`sim:iterate_objects`) |
| `scripts/netcoop-overlay/server/netcoop_transit.script` | `changers()`, `items_by_owner()` | **Fixed** (`sim:iterate_objects` + `parent_world_id()`) |
| `scripts/netcoop-overlay/server/netcoop_corpses.script` | `corpses_on_map()`, `process_removals()` | **Fixed** (`sim:iterate_objects` + `world_entity_key`) |
| `scripts/netcoop-overlay/server/netcoop_map_known.script` | `build()` | **Fixed** (`sim:iterate_objects` + stable spot hash) |
| `scripts/netcoop-overlay/server/netcoop_vehicles.script` | `cut_old_cars()` | **Fixed** (`sim:iterate_objects`) |
| `scripts/netcoop-overlay/server/netanomaly_server.script` | `free_vehicle_point()` | **Fixed** (`sim:iterate_objects`) |
| `scripts/netcoop-overlay/server/treasure_manager.script` | `on_game_load()` | **Fixed** (`sim:iterate_objects` + `world_entity_key`) |
| `gamma-runtime/gamedata/scripts/*.script` (legacy SP/GAMMA addon scripts, e.g. `drx_da_main.script`, `task_status_functor.script`, `txr_routes.script`, `ui_debug_launcher.script`, `xrs_rnd_npc_loadout.script`, `z_ph_door_bar_arena_remover.script`) | `for i = 1, 65534 do alife():object(i)` | **Incompatible with offline entities** — only observe online entities until ported to `alife():iterate_objects(fn)` or `alife():object_world_ids()`. |

### Category C — Persistent Script Tables & Links Keyed by `se.id` / `parent_id` / `m_smart_terrain_id` / `group_id`
Because `se.id` is `65535` offline and changes across `online -> offline -> online` or server restart, persistent maps MUST key by `world_entity_key(se)` (string).

| File | Persistent State / Field | Status in `feat/world-entity-id-64` |
|---|---|---|
| `alife_storage_manager.script` | `m_data.se_object`, `m_data.game_object` | **Fixed** (`CALifeStorageManager_after_objects_load` auto-migrates v6 `.scoc` keys + `obj_wid_key`) |
| `db.script`, `se_stalker.script`, `se_monster.script`, `se_heli.script` | `db.offline_objects`, `db.smart_terrain_by_id`, `smart_terrain_id()`, `group_id` | **Fixed** (uses `world_entity_key`, `se_smart_terrain_key`, `se_group_key`, deferred `STATE_Read` -> `on_register`) |
| `story_objects.script` | `story_id_by_object_id`, `object_id_by_story_id` | **Fixed** (string `WorldEntityId` keys) |
| `simulation_objects.script`, `sim_board.script`, `sim_squad_scripted.script`, `smart_terrain.script` | `SIMBOARD.smarts`, `SIMBOARD.squads`, `npc_info`, `arriving_npc`, `npc_by_job_section`, `smart_id`, `assigned_target_id`, `current_target_id`, `respawn_point_id` | **Fixed** (`world_entity_key`, `member:world_id()`, `commander_world_id()`, `register_member_world_id()`, `set_smart_terrain_world_id()`, `WID7` packet trailer) |
| `netcoop_vehicles.script` | `m_data.netcoop_car_trunks` | **Fixed** (`world_entity_key(car) -> world_entity_key(box)`, auto-migrates legacy `u16` entries) |
| `netcoop_artefacts.script` | `hunter_skill`, `hunt_look`, `forget_taken` | **Fixed** (`get_children_world_ids`, `parent_world_id`, `netcoop_take_offline_wid`) |
| `axr_main.script`, `callbacks_gameobject.script` | `server_objects_registry`, `se_object` cleanup | **Fixed** (`world_entity_key`) |
| `netcoop_props.script`, `netcoop_furniture.script`, `netcoop_backpack_stash.script`, `netcoop_task_identity.script`, `netcoop_task_runtime.script` | Already use explicit persistent `uid` / `netcoop_persistent_id` strings or online-only `level.object_by_id(net_id)` | **Compatible** (verified via CI Lua test suite); online-only engine calls (`level.object_by_id`, `db.storage[net_id]`, `netcoop_box_anchor`) intentionally keep `u16` `NetEntityId`. |

### Category D — Engine C++ Lua Bindings Added / Changed
- `alife():object(wid_str)` & `alife():object_by_world_id(wid_str)` — look up online **or** offline entity by decimal `WorldEntityId` string.
- `alife():object_world_ids()` — returns Lua array of decimal `WorldEntityId` strings for all A-Life entities (replaces `1..65534` loops).
- `alife():get_children_world_ids(se_obj)` — returns Lua array of decimal `WorldEntityId` strings for children (including offline children whose `ID == 0xFFFF`).
- `alife():create_with_parent_world_id(section, pos, lvid, gvid, parent_wid_str)` — spawns an item attached to an offline parent by `WorldEntityId`.
- `alife():set_switch_online_wid(wid_str, bool)` / `set_switch_offline_wid(wid_str, bool)` / `teleport_object_wid(wid_str, gvid, lvid, pos)` / `netcoop_take_offline_wid(buyer_wid, item_wid)`.
- `alife():net_slot_stats()` — returns `{ occupied, peak_occupied, quarantined, free_slots, capacity, exhaustions, rejected_stale_events, online_world_bindings }`.
- `se_obj:world_id()`, `se_obj:parent_world_id()`, `se_obj:origin_world_id()`, `se_obj:origin_world_entity_id()`, `se_obj:set_origin_world(world, wid)`, `game_obj:world_id()`.
- `se_obj:smart_terrain_world_id()`, `se_obj:set_smart_terrain_world_id(wid)`, `se_obj:group_world_id()`.
- `squad:commander_world_id()`, `squad:register_member_world_id(wid)`, `squad:unregister_member_world_id(wid)`, `member:world_id()`.

## 4. Rollback Instructions (Back to Old Binary & Original Save)

Because `feat/world-entity-id-64` introduces save format **v7** and wire protocol **v3** (neither backwards compatible with v6/v2), always test on a **copy** of the save and never overwrite production files. To roll back any test deployment:

1. **Stop** the test location server(s) and test clients completely (`LostZoneServerDX11.exe`, `LostZoneClientDX11.exe`, `LostZoneMaster.exe`).
2. **Restore the previous binaries** (`bin/` and `dedicated/`) from the baseline release (`000122` / `000123`, protocol v2) and remove any `feat/world-entity-id-64` server overlay patch `.db0` archives (or revert `scripts/netcoop-overlay/server` to `gemini/work-20261206`).
3. **Restore the untouched original v6 world save** (`zone_<map>_a.scop` and `zone_<map>_a.scoc`, or SQLite world-store backup taken before launching v7). Do **not** feed a v7 `.scop` file into a v6/protocol-v2 binary — it will refuse `ALIFE_VERSION == 7`.
4. **Restart** the baseline server and verify clients connect on protocol v2 and `alife` loads `ALIFE_VERSION == 6` cleanly without errors.
