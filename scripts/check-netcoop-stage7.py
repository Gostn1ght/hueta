"""Stage 7 checks: rep-tiered trade, dynamic pricing, craft-only Veles, working tech workbenches
(3 tools free / paid 5-min rent), Sakharov psy-helmet (1000 rep, 17k/25k), mortal quest NPC replacement,
and unique task locks + reward preview."""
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
state, players, chars, spawned, learned = {}, {}, {}, {}, {}
alife_storage_manager = {get_state = function() return state end}
function netcoop_actor_character(id) return chars[id] or "" end
level = {object_by_id = function(id) return players[id] end, name = function() return "l08_yantar" end}
function vector() local v = {x=0,y=0,z=0}; function v:set(x,y,z) self.x,self.y,self.z=x,y,z; return self end; return v end
function character_community(o) return o.community or "stalker" end
function alife() return { create = function(_, sec, pos, lvid, gvid) local se = {id = 500 + #spawned, sec = sec}; spawned[#spawned + 1] = se; return se end } end
function alife_release(it) it._released = true end
function get_object_story_id(id) return id == 900 and "yan_stalker_sakharov" or nil end
goodwill = {}
relation_registry = {
    community_goodwill = function(c, id) return (goodwill[id] or {})[c] or 0 end,
    set_community_goodwill = function(c, id, v) goodwill[id] = goodwill[id] or {}; goodwill[id][c] = v end }
netcoop_workshop = { learn_recipe = function(id, sec) learned[sec] = true end }
function make_actor(id, char, money, rep, items)
    local o = {_id = id, _money = money or 0, _rep = rep or 0, _items = items or {}, community = "actor_stalker", _pos = {x=10,y=0,z=10}}
    function o:id() return self._id end
    function o:money() return self._money end
    function o:give_money(v) self._money = self._money + v end
    function o:character_reputation() return self._rep end
    function o:object(sec) return self._items[sec] end
    function o:position() local p = self._pos; function p:distance_to() return 2.0 end; return p end
    function o:level_vertex_id() return 100 end
    function o:game_vertex_id() return 50 end
    function o:name() return char end
    function o:section() return "stalker_trader" end
    players[id] = o; chars[id] = char
    return o
end
''')

g.netcoop_factions = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_factions,{__index=_G}))()",
            (server_dir / "netcoop_factions.script").read_text(encoding="latin-1"))
g.netcoop_economy = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_economy,{__index=_G}))()",
            (server_dir / "netcoop_economy.script").read_text(encoding="utf-8"))
g.netcoop_taskboard = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_taskboard,{__index=_G}))()",
            (server_dir / "netcoop_taskboard.script").read_text(encoding="utf-8"))
g.netcoop_radar_psy = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_radar_psy,{__index=_G}))()",
            (server_dir / "netcoop_radar_psy.script").read_text(encoding="utf-8"))

lua.execute(r'''
local trader = make_actor(900, "sakharov", 999999, 0)
trader.community = "ecolog"
get_story_object = function(sid) return sid == "yan_stalker_sakharov" and trader or nil end

-- 1. Craft-only Veles & rep-tiered trade (0..3000)
local p_low = make_actor(1, "rookie_1", 50000, 0)
local p_high = make_actor(2, "vet_1", 100000, 3000, {
    itm_basickit = {id=1}, itm_advancedkit = {id=2}, itm_expertkit = {id=3}
})
local ok_v, why_v = netcoop_economy.can_buy_item(p_high, trader, "detector_veles", 20000)
assert(not ok_v and why_v == "craft_only", "Veles must be craft-only")
assert(netcoop_economy.can_buy_item(p_low, trader, "bread", 500), "base items open at 0 rep")
assert(not netcoop_economy.can_buy_item(p_low, trader, "wpn_ak74", 15000), "mid-tier gun locked at 0 rep")
assert(netcoop_economy.can_buy_item(p_high, trader, "exo_outfit", 90000), "top-tier exo unlocked at 3000 rep")

-- 2. Dynamic pricing: high rep gets cheaper buy price than 0 rep
local pr_low = netcoop_economy.dynamic_price(p_low, trader, 10000, false)
local pr_high = netcoop_economy.dynamic_price(p_high, trader, 10000, false)
assert(pr_high < pr_low, "higher rep must get lower buy price: " .. pr_high .. " vs " .. pr_low)

-- 3. Working technician workbenches: paid 5-min rent vs 3 toolkits free forever
assert(not netcoop_economy.can_use_workbench(p_low, "tech_cordon"))
assert(netcoop_economy.rent_workbench(p_low, "tech_cordon"))
assert(p_low:money() == 49000)
assert(netcoop_economy.can_use_workbench(p_low, "tech_cordon"))
clock = clock + 301
assert(not netcoop_economy.can_use_workbench(p_low, "tech_cordon"), "5-min rent must expire")

assert(netcoop_economy.deliver_tools(p_high, "tech_cordon", "basic"))
assert(netcoop_economy.deliver_tools(p_high, "tech_cordon", "advanced"))
assert(not netcoop_economy.has_free_workbench("vet_1", "tech_cordon"))
assert(netcoop_economy.deliver_tools(p_high, "tech_cordon", "expert"))
assert(netcoop_economy.has_free_workbench("vet_1", "tech_cordon"), "all 3 tools grant free workbench forever")
assert(netcoop_economy.research_recipe(p_high, "recipe_veles") and learned["recipe_veles"])

-- 4. Sakharov psy-helmet: 1000 rep/goodwill, 17k uncalibrated / 25k calibrated
assert(netcoop_radar_psy.command_buy_psy_helmet(p_low, "bad"):sub(1, 1) == "!", "0 rep cannot buy psy-helmet")
local res_bad = netcoop_radar_psy.command_buy_psy_helmet(p_high, "bad")
assert(res_bad:sub(1, 1) == "*" and p_high:money() == 83000, "bad psy-helmet costs 17k: " .. tostring(res_bad))
local res_good = netcoop_radar_psy.command_buy_psy_helmet(p_high, "good")
assert(res_good:sub(1, 1) == "*" and p_high:money() == 58000, "good psy-helmet costs 25k: " .. tostring(res_good))

-- 5. Mortal quest/story NPC delayed random replacement
local before_spawns = #spawned
netcoop_economy.on_npc_death(trader, p_high)
netcoop_economy.update()
assert(#spawned == before_spawns, "replacement waits for delay")
clock = clock + 901
netcoop_economy.update()
assert(#spawned == before_spawns + 1, "replacement spawned after delay")

-- 6. Unique task lock + reward preview
netcoop_taskboard.lock_task("esc_fetch_1", 1)
assert(not netcoop_taskboard.is_task_locked_by_other("esc_fetch_1", 1))
assert(netcoop_taskboard.is_task_locked_by_other("esc_fetch_1", 2), "2nd player blocked from same active task")
local preview = netcoop_taskboard.format_reward_preview("esc_fetch_1")
assert(preview:find("RU", 1, true) and preview:find("rep", 1, true) and preview:find("goodwill", 1, true))
''')
print("PASS Stage 7: rep-tiered trade, dynamic pricing, craft-only Veles, 3-tool free / 5-min paid workbenches, Sakharov 17k/25k psy-helmet, mortal NPC replacement, and unique task locks + reward preview")
