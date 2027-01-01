"""Stage 9 checks: Procedural Lab Portal rare event (5-10m open -> close opens door -> 3 procedural levels + exit,
admin spawn ahead), and Limansk independent toggleable psy-emitter."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

root = Path(__file__).resolve().parents[1]
server_dir = root / "scripts/netcoop-overlay/server"
store = {}

lua = LuaRuntime(unpack_returned_tuples=True)
g = lua.globals()
g.netcoop_store_read = lambda b, k: store.get((b, k), "")
def swap(b, k, expected, value):
    if store.get((b, k), "") != expected:
        return False
    store[(b, k)] = value
    return True
g.netcoop_store_swap = swap
g.netcoop_store_keys = lambda b: " ".join(sorted(k for (bb, k) in store if bb == b))

lua.execute(r'''
clock = 100000
os = {time = function() return clock end}
function printf() end
state, broadcasts = {}, {}
alife_storage_manager = {get_state = function() return state end}
function netcoop_actor_character(id) return "admin_1" end
function netcoop_broadcast(ch, msg) broadcasts[#broadcasts + 1] = {ch = ch, msg = msg} end
cur_level = "l01_escape"
level = { name = function() return cur_level end }
function make_actor(x, z)
    local o = {_id = 1, _pos = {x = x, y = 0, z = z}, _dir = {x = 0, y = 0, z = 1}}
    function o:id() return self._id end
    function o:position() return self._pos end
    function o:direction() return self._dir end
    return o
end
''')

g.netcoop_factions = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_factions,{__index=_G}))()",
            (server_dir / "netcoop_factions.script").read_text(encoding="latin-1"))
g.netcoop_lab_portal = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_lab_portal,{__index=_G}))()",
            (server_dir / "netcoop_lab_portal.script").read_text(encoding="utf-8"))
g.netcoop_radar_psy = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_radar_psy,{__index=_G}))()",
            (server_dir / "netcoop_radar_psy.script").read_text(encoding="utf-8"))

lua.execute(r'''
local admin = make_actor(10, 20)
-- 1. Non-admin cannot spawn portal; admin spawns 4m ahead
assert(netcoop_lab_portal.command(admin, "spawn", false):sub(1, 1) == "!")
local res = netcoop_lab_portal.command(admin, "spawn", true)
assert(res:sub(1, 1) == "*", res)
local st = state.netcoop_lab_portal
assert(st.phase == "portal_open" and not st.door_open)
assert(st.portal_pos.x == 10 and st.portal_pos.z == 24, "portal must spawn 4m in front of admin")
assert(#st.plan.levels == 3 and st.plan.exit_level == 3, "must generate 3 procedural lab levels + exit")
assert(#st.plan.levels[1].mutants == 4 and #st.plan.levels[2].npcs == 3 and #st.plan.levels[3].loot == 6)

-- 2. Player moves to portal and enters antechamber
admin._pos.z = 23
assert(netcoop_lab_portal.command(admin, "enter", false):sub(1, 1) == "*")

-- 3. Portal closes after 5-10 min -> inner lab door opens!
clock = st.portal_closes_at + 1
netcoop_lab_portal.update()
assert(st.phase == "lab_active" and st.door_open == true, "closing portal must open lab door")

-- 4. Player finds exit and evacuates
assert(netcoop_lab_portal.command(admin, "exit", false):sub(1, 1) == "*")
assert(st.participants["admin_1"].escaped == true)

-- 5. Limansk independent toggleable psy-emitter
assert(netcoop_radar_psy.is_limansk_psy_active() == true)
assert(netcoop_radar_psy.command_limansk_psy(admin, "off", false):sub(1, 1) == "!", "non-admin off Limansk blocked")
assert(netcoop_radar_psy.command_limansk_psy(admin, "off", true):sub(1, 1) == "*")
assert(netcoop_radar_psy.is_limansk_psy_active() == false and netcoop_radar_psy.is_radar_active() == true, "Limansk psy must be independent of Radar")
cur_level = "l10_limansk"
assert(netcoop_radar_psy.command_limansk_psy(admin, "on", false):sub(1, 1) == "*", "player on Limansk can toggle")
assert(netcoop_radar_psy.is_limansk_psy_active() == true)
''')
print("PASS Stage 9: Procedural Lab Portal (admin spawn ahead, 5-10m open -> door opens, 3 procedural levels + exit) and independent Limansk psy toggle")
