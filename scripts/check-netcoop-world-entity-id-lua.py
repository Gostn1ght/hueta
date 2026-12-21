"""CI: Lua 5.1 verification of Stage B 64-bit WorldEntityId overlay behavior."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

root = Path(__file__).resolve().parents[1]
overlay = root / "scripts" / "netcoop-overlay" / "server"


def load_script(lua, filename):
    path = overlay / filename
    raw = path.read_bytes().decode("latin1")
    fn = lua.eval("function(src, name) local f, err = loadstring(src, name); assert(f, err); return f end")
    return fn(raw, "@" + filename)


def test_core_overlay_syntax():
    lua = LuaRuntime(unpack_returned_tuples=False)
    for fn in (
        "netcoop_server_compat.script",
        "db.script",
        "story_objects.script",
        "alife_storage_manager.script",
        "se_stalker.script",
        "se_monster.script",
        "se_heli.script",
        "simulation_objects.script",
        "sim_board.script",
        "sim_squad_scripted.script",
        "smart_terrain.script",
        "netcoop_transit.script",
        "netcoop_corpses.script",
        "netcoop_map_known.script",
        "netcoop_vehicles.script",
        "netcoop_artefacts.script",
        "netanomaly_server.script",
        "treasure_manager.script",
        "axr_main.script",
        "callbacks_gameobject.script",
    ):
        load_script(lua, fn)


def test_high_64bit_world_ids_and_scoc_migration():
    lua = LuaRuntime(unpack_returned_tuples=False)
    # Minimal mock environment modeling Stage B C++ exports with >2^53 decimal string IDs
    lua.execute(r"""
        local objects_by_wid = {}
        local objects_by_nid = {}
        local legacy_remap = {
            [101] = "9007199254740993", -- 2^53 + 1 (impossible in Lua double!)
            [102] = "9007199254740994", -- 2^53 + 2 (distinct string, collides in IEEE-754 double!)
            [205] = "4294967297",       -- 2^32 + 1
        }
        function _G.make_se(wid, nid, name, smart_wid, group_wid, parent_wid)
            local se = {
                id = nid,
                _wid = wid,
                _name = name,
                _smart_wid = smart_wid or "",
                _group_wid = group_wid or "",
                _parent_wid = parent_wid or "",
                m_smart_terrain_id = 65535,
                group_id = 65535,
                parent_id = 65535,
                online = (nid ~= 65535),
                world_id = function(self) return self._wid end,
                name = function(self) return self._name end,
                smart_terrain_world_id = function(self) return self._smart_wid end,
                set_smart_terrain_world_id = function(self, w) self._smart_wid = w or "" end,
                group_world_id = function(self) return self._group_wid end,
                parent_world_id = function(self) return self._parent_wid end,
                clsid = function(self) return 1 end,
            }
            objects_by_wid[wid] = se
            if nid < 65535 then objects_by_nid[nid] = se end
            return se
        end

        _G.se_a = make_se("9007199254740993", 65535, "sim_stalker_a", "4294967297", "9007199254740994", "")
        _G.se_b = make_se("9007199254740994", 65535, "sim_squad_b", "4294967297", "", "")
        _G.se_smart = make_se("4294967297", 65535, "esc_smart_terrain_2_12", "", "", "")

        local sim_obj = {
            object = function(self, id)
                if type(id) == "string" then return objects_by_wid[id] end
                return objects_by_nid[id]
            end,
            object_by_world_id = function(self, w) return objects_by_wid[w] end,
            loading_legacy_save = function(self) return true end,
            migrated_world_id = function(self, old_id) return legacy_remap[old_id] or "" end,
            iterate_objects = function(self, fn)
                for _, se in pairs(objects_by_wid) do
                    if fn(se) then break end
                end
            end,
        }
        function _G.alife() return sim_obj end
        function _G.printf(...) end
        function _G.RegisterScriptCallback() end
        function _G.SendScriptCallback() end
        function _G.empty_table(t)
            if type(t) ~= "table" then return {} end
            for k in pairs(t) do t[k] = nil end
            return t
        end
        function _G.world_entity_key(obj)
            if not obj then return nil end
            if obj.world_id then
                local w = obj:world_id()
                if type(w) == "string" and w ~= "" then return w end
            end
            return type(obj.id) == "function" and obj:id() or obj.id
        end
        function _G.se_smart_terrain_key(se)
            if se and se.smart_terrain_world_id then
                local w = se:smart_terrain_world_id()
                if type(w) == "string" and w ~= "" then return w end
            end
            return nil
        end
        function _G.se_group_key(se)
            if se and se.group_world_id then
                local w = se:group_world_id()
                if type(w) == "string" and w ~= "" then return w end
            end
            return nil
        end
        function _G.alife_object(id)
            if id == nil then return nil end
            return alife():object(id)
        end
        function _G.wid_migrate_ref(ref)
            if type(ref) == "number" and ref >= 0 and ref < 65535 then
                local w = alife():migrated_world_id(ref)
                if w ~= "" then return w end
            end
            return ref
        end

        -- Verify >2^53 keys stay distinct while IEEE-754 double would collide them
        assert(tonumber("9007199254740993") == tonumber("9007199254740992"), "sanity: Lua double loses precision above 2^53")
        assert(world_entity_key(se_a) == "9007199254740993")
        assert(world_entity_key(se_b) == "9007199254740994")
        assert(world_entity_key(se_a) ~= world_entity_key(se_b))
        assert(alife_object("9007199254740993") == se_a)
        assert(alife_object("9007199254740994") == se_b)
        assert(se_a.id == 65535 and se_b.id == 65535, "offline entities hold no net slot")
        assert(se_smart_terrain_key(se_a) == "4294967297")
        assert(se_group_key(se_a) == "9007199254740994")
    """)

    # Load actual alife_storage_manager.script and exercise CALifeStorageManager_after_objects_load()
    lua.execute(r"""
        _G.USE_MARSHAL = true
        _G.axr_main = { callback_set = function() end }
        _G.marshal = { encode = function() return "" end, decode = function() return {} end }
        _G.alife_storage_manager = {}
    """)
    set_env = lua.eval("function(fn, env) setfenv(fn, setmetatable(env, {__index = _G})) end")
    asm_fn = load_script(lua, "alife_storage_manager.script")
    set_env(asm_fn, lua.globals().alife_storage_manager)
    asm_fn()
    lua.execute(r"""
        local st = alife_storage_manager.get_state()
        st.se_object = {
            [101] = { name = "sim_stalker_a", marker = "alive_a" },
            [102] = { name = "sim_squad_b", marker = "alive_b" },
        }
        st.game_object = {
            [205] = { name = "esc_smart_terrain_2_12", rank = 42 },
        }
        alife_storage_manager.CALifeStorageManager_after_objects_load()
        assert(st.__wid_version == 7, "scoc version bumped to 7")
        assert(st.se_object[101] == nil and st.se_object[102] == nil, "legacy numeric keys migrated")
        assert(st.se_object["9007199254740993"].marker == "alive_a")
        assert(st.se_object["9007199254740994"].marker == "alive_b")
        assert(st.game_object["4294967297"].rank == 42)
        -- get_se_obj_state works for offline entity with id==65535
        local got = alife_storage_manager.get_se_obj_state(se_a, false)
        assert(got and got.marker == "alive_a")
    """)

    # Load actual story_objects.script and verify 64-bit string registration + lookup
    lua.execute("_G.story_objects = {}")
    so_fn = load_script(lua, "story_objects.script")
    set_env(so_fn, lua.globals().story_objects)
    so_fn()
    lua.execute(r"""
        story_objects.register("9007199254740993", "esc_test_story_a")
        story_objects.register("9007199254740994", "esc_test_story_b")
        assert(story_objects.object_id_by_story_id["esc_test_story_a"] == "9007199254740993")
        assert(story_objects.object_id_by_story_id["esc_test_story_b"] == "9007199254740994")
        assert(story_objects.story_id_by_object_id["9007199254740993"] == "esc_test_story_a")
        story_objects.unregister("9007199254740993")
        assert(story_objects.object_id_by_story_id["esc_test_story_a"] == nil)
        assert(story_objects.object_id_by_story_id["esc_test_story_b"] == "9007199254740994")
    """)

    # Load actual netcoop_vehicles.script and verify trunk survives online -> offline -> online net-slot rebind
    lua.execute(r"""
        _G.netcoop_vehicles = {}
        _G.IsInvbox = function() return true end
        local online_objs = {}
        _G.level = {
            object_by_id = function(id) return online_objs[id] end,
            name = function() return "l01_escape" end,
        }
        _G.vector = function()
            return {
                x = 0, y = 0, z = 0,
                set = function(self, x, y, z) self.x, self.y, self.z = x, y, z; return self end,
                distance_to_xz = function() return 0 end,
            }
        end
        local box_se = make_se("4294967999", 77, "netcoop_car_trunk_77")
        box_se.position = vector():set(10, -50, 10)
        local created_count = 0
        _G.alife_create = function()
            created_count = created_count + 1
            return box_se
        end
        _G.alife().set_switch_online = function(self, id, val)
            assert(type(id) == "string" or type(id) == "number")
        end
        _G.alife().set_switch_offline = function(self, id, val)
            assert(type(id) == "string" or type(id) == "number")
        end
        local anchored = {}
        _G.netcoop_box_anchor = function(b, c) anchored[b] = c end

        -- Car spawns online with net slot 12 and permanent WorldEntityId 2^32 + 500
        local car_se = make_se("4294967796", 12, "dcp_gaz24_1")
        online_objs[12] = {
            id = function() return 12 end,
            world_id = function() return "4294967796" end,
            position = function() return vector():set(10, 0, 10) end,
            level_vertex_id = function() return 1 end,
            game_vertex_id = function() return 1 end,
            section = function() return "dcp_gaz24" end,
        }
        _G._car_se = car_se
        _G._online_objs = online_objs
        _G._created_count = function() return created_count end
    """)
    veh_fn = load_script(lua, "netcoop_vehicles.script")
    set_env(veh_fn, lua.globals().netcoop_vehicles)
    veh_fn()
    lua.execute(r"""
        local b1 = netcoop_vehicles.trunk_box(12)
        assert(b1 == 77 and _created_count() == 1)
        -- Simulate car going offline (net slot freed) and returning online with a DIFFERENT net slot 88!
        _online_objs[12] = nil
        alife():object("4294967796").id = 88
        -- update mock lookup for net slot 88
        local old_obj = alife().object
        alife().object = function(self, id)
            if id == 88 then return _car_se end
            if id == 12 then return nil end
            return old_obj(self, id)
        end
        _online_objs[88] = {
            id = function() return 88 end,
            world_id = function() return "4294967796" end,
            position = function() return vector():set(10, 0, 10) end,
            level_vertex_id = function() return 1 end,
            game_vertex_id = function() return 1 end,
            section = function() return "dcp_gaz24" end,
        }
        local b2 = netcoop_vehicles.trunk_box(88)
        assert(b2 == 77 and _created_count() == 1, "car trunk must stay bound to permanent WorldEntityId across net-slot change")
    """)

    # Load actual simulation_objects.script and verify register/unregister/get_server_entity with 64-bit WorldEntityId
    lua.execute(r"""
        _G.ini_file = function() return { section_exist = function() return false end, line_count = function() return 0 end } end
        _G.ini_file_ex = function() return {} end
        _G.clsid = { online_offline_group_s = 999, script_actor = 998 }
        _G.xr_logic = { pick_section_from_condlist = function() return "true" end }
        _G.simulation_objects = {}
    """)
    simobj_fn = load_script(lua, "simulation_objects.script")
    set_env(simobj_fn, lua.globals().simulation_objects)
    simobj_fn()
    lua.execute(r"""
        simulation_objects.register(se_a)
        assert(simulation_objects.available_by_id["9007199254740993"] == true, "simulation_objects.register must index by WorldEntityId")
        assert(simulation_objects.get_server_entity("9007199254740993") == se_a)
        simulation_objects.unregister(se_a)
        assert(simulation_objects.available_by_id["9007199254740993"] == nil, "simulation_objects.unregister must clear WorldEntityId key")
    """)


if __name__ == "__main__":
    test_core_overlay_syntax()
    test_high_64bit_world_ids_and_scoc_migration()
    print("PASS Stage B 64-bit WorldEntityId Lua overlay: syntax, >2^53 decimal keys, .scoc v6->v7 migration, story_objects, and offline/online vehicle trunk invariance")
