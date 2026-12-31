"""Stage 5 checks: paid truce, in-game faction join by rep/money, death safe-zone spawn map, and class system."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

root = Path(__file__).resolve().parents[1]
server_dir = root / "scripts/netcoop-overlay/server"
store = {}

def ltx(name):
    sections, current = {}, None
    for line in (server_dir / "configs/netcoop" / name).read_bytes().decode("cp1251").splitlines():
        line = line.split(";", 1)[0].strip()
        if line.startswith("[") and line.endswith("]"):
            current = sections.setdefault(line[1:-1], {})
        elif "=" in line and current is not None:
            k, v = line.split("=", 1)
            current[k.strip()] = v.strip()
    return sections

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
FACTIONS = ...
clock = 100000
os = {time = function() return clock end}
function printf() end
tick = 0
function time_global() return tick end
game = {translate_string = function(s) return s end}
function ini_file() return { section_exist = function(_, s) return FACTIONS[s] ~= nil end,
    r_string_ex = function(_, s, k) return FACTIONS[s] and FACTIONS[s][k] end } end
players, chars, sent, state = {}, {}, {}, {}
alife_storage_manager = {get_state = function() return state end}
function netcoop_players() local t = {} for id in pairs(players) do t[#t + 1] = id end return table.concat(t, " ") end
function netcoop_actor_character(id) return chars[id] or "" end
function netcoop_set_character_faction() return true end
function netcoop_send_to_actor(id, ch, data) sent[#sent + 1] = {id = id, ch = ch, data = data} end
function netcoop_broadcast() end
level = {object_by_id = function(id) return players[id] end, name = function() return "l01_escape" end}
function vector() local v = {x=0,y=0,z=0}; function v:set(x,y,z) self.x,self.y,self.z=x,y,z; return self end; return v end
function character_community(o) return o.community end
goodwill = {}
relation_registry = {
    community_goodwill = function(c, id) return (goodwill[id] or {})[c] or 0 end,
    set_community_goodwill = function(c, id, v) goodwill[id] = goodwill[id] or {}; goodwill[id][c] = v end }
local hostile = {stalker_bandit = true, bandit_stalker = true, stalker_army = true, army_stalker = true, dolg_freedom = true, freedom_dolg = true}
xr_conditions = {is_factions_enemies = function(_, _, p) return hostile[p[1] .. "_" .. p[2]] or false end}
function make_player(id, char, faction, money, rep)
    local o = {community = "actor_" .. faction, rank_ = 1000, rep = rep or 0, _money = money or 0}
    function o:id() return id end
    function o:character_name() return char end
    function o:character_rank() return self.rank_ end
    function o:character_reputation() return self.rep end
    function o:money() return self._money end
    function o:give_money(v) self._money = self._money + v end
    function o:set_character_community(c) self.community = c end
    function o:item_in_slot() return nil end
    players[id] = o; chars[id] = char
    return o
end
''', lua.table_from({k: lua.table_from(v) for k, v in ltx("factions.ltx").items()}))

g.netcoop_factions = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_factions,{__index=_G}))()",
            (server_dir / "netcoop_factions.script").read_text(encoding="latin-1"))
g.netcoop_spawn_map = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_spawn_map,{__index=_G}))()",
            (server_dir / "netcoop_spawn_map.script").read_text(encoding="utf-8"))
g.netcoop_classes = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_classes,{__index=_G}))()",
            (server_dir / "netcoop_classes.script").read_text(encoding="utf-8"))

lua.execute(r'''
-- 1. Paid truce (45k RU for 48h) + in-game faction join by rep/money (500 rep + 25k RU)
local p = make_player(5, "hero_1", "stalker", 100000, 600)
local ok, msg = netcoop_factions.truce(p, "bandit")
assert(ok, msg)
assert(p:money() == 55000 and netcoop_factions.has_truce("hero_1", "bandit"))
assert(relation_registry.community_goodwill("bandit", 5) == 500)

-- Low-rep player cannot join Duty
local noob = make_player(6, "noob_1", "stalker", 50000, 100)
local ok2 = netcoop_factions.join_paid(noob, "dolg")
assert(not ok2, "must require 500 rep/goodwill to join in-game")

-- Rep 600 + 25k RU joins Duty immediately
local ok3, msg3 = netcoop_factions.join_paid(p, "dolg")
assert(ok3, msg3)
assert(p.community == "actor_dolg" and p:money() == 30000)

-- 2. Safe-zone death spawn map: friendly/neutral open, hostile closed
local loner = make_player(7, "loner_1", "stalker", 1000, 0)
netcoop_spawn_map.on_player_death(loner)
local map_msg
for _, m in ipairs(sent) do if m.id == 7 and m.ch == "death_spawn_map" then map_msg = m.data end end
assert(map_msg and map_msg:find("esc_rookie|Rookie Village|stalker|1", 1, true), "rookie village open for loner: " .. tostring(map_msg))
assert(map_msg:find("esc_farm|Cordon Farm|neutral|1", 1, true), "neutral farm open for loner")
assert(map_msg:find("esc_bandit|Car Park Depot|bandit|0", 1, true), "bandit depot hostile/closed for loner")
assert(map_msg:find("esc_military|Southern Outpost|army|0", 1, true), "military outpost hostile/closed for loner")

-- Cannot select hostile zone; can select neutral zone; consume_spawn returns it
assert(netcoop_spawn_map.select_spawn(loner, "esc_bandit"):sub(1,1) == "!")
assert(netcoop_spawn_map.select_spawn(loner, "esc_farm"):sub(1,1) == "*")
local sp = netcoop_spawn_map.consume_spawn("loner_1", "stalker")
assert(sp.x == -8.5 and sp.z == 255.0, "must spawn at chosen neutral safe zone")

-- 3. Class system: free first pick, XP & level-up, paid respec
local okc, msgc = netcoop_classes.select_class(p, "hunter")
assert(okc, msgc)
assert(p:money() == 30000, "first class selection is free")
netcoop_classes.grant_xp(p, 100, "mutant") -- hunter +8% at lvl 1 -> 108 XP -> level 2!
local prof = netcoop_classes.get_profile("hero_1")
assert(prof.class == "hunter" and prof.level == 2, "hunter should level up to 2, got " .. tostring(prof.level))
assert(netcoop_classes.perk_bonus("hero_1", "mutant_xp") > 0.15)
local okr, msgr = netcoop_classes.select_class(p, "tech")
assert(okr, msgr)
assert(p:money() == 15000, "changing class costs 15000 RU")
''')
print("PASS Stage 5: paid truce, in-game faction join by rep/money, death safe-zone spawn map (open vs hostile), and class system XP/perks")
