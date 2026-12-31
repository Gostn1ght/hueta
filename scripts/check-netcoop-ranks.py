"""Ranks, renegades and bounties (doc 47 §3-5): the actual netcoop_ranks and
netcoop_factions scripts over a shared store. Owner 2026-10-24: no bad kill
for zombified stalkers or anyone hostile to the player personally (spec 8.2);
a renegade is back in his faction once the bounty is paid or runs out (8.1)."""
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
players, chars, sent = {}, {}, {}
function netcoop_players() local t = {} for id in pairs(players) do t[#t + 1] = id end return table.concat(t, " ") end
function netcoop_actor_character(id) return chars[id] or "" end
function netcoop_set_character_faction() return true end
function netcoop_send_to_actor(id, ch, data) sent[#sent + 1] = ch .. ":" .. data end
level = {object_by_id = function(id) return players[id] or others[id] end}
others = {}
function character_community(o) return o.community end
goodwill = {}
relation_registry = {
    community_goodwill = function(c, id) return (goodwill[id] or {})[c] or 0 end,
    set_community_goodwill = function(c, id, v) goodwill[id] = goodwill[id] or {}; goodwill[id][c] = v end }
local hostile = {stalker_bandit = true, bandit_stalker = true, dolg_freedom = true, freedom_dolg = true}
xr_conditions = {is_factions_enemies = function(_, _, p) return hostile[p[1] .. "_" .. p[2]] or false end}
function player(id, char, faction)
    local o = {community = "actor_" .. faction, rank_ = 1000, rep = 0, money = 0}
    function o:id() return id end
    function o:character_name() return char end
    function o:character_rank() return self.rank_ end
    function o:character_reputation() return self.rep end
    function o:change_character_rank(v) self.rank_ = self.rank_ + v end
    function o:change_character_reputation(v) self.rep = self.rep + v end
    function o:give_money(v) self.money = self.money + v end
    function o:set_character_community(c) self.community = c end
    function o:item_in_slot() return nil end
    players[id] = o; chars[id] = char
    return o
end
function npc(id, faction) local o = {community = faction}; function o:id() return id end; others[id] = o; return o end
''', lua.table_from({k: lua.table_from(v) for k, v in ltx("factions.ltx").items()}))
g.netcoop_factions = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_factions,{__index=_G}))()",
            (server_dir / "netcoop_factions.script").read_text(encoding="latin-1"))
g.netcoop_ranks = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_ranks,{__index=_G}))()",
            (server_dir / "netcoop_ranks.script").read_text(encoding="latin-1"))
lua.execute(r'''
local r = netcoop_ranks
local killer = player(5, "bad_1", "stalker")
local hunter = player(6, "hunter_1", "dolg")
-- Mutant kills raise the killer's rank.
r.on_monster_death({}, killer); assert(killer.rank_ > 1000)
-- Enemies are fair game: bandits do not count.
for i = 1, 6 do r.on_npc_death(npc(100 + i, "bandit"), killer) end
assert(killer.community == "actor_stalker", "killing enemies is not a crime")
-- R6 + Stage 4: an unprovoked kill of a friendly/neutral NPC applies -30 reputation and makes a renegade.
r.on_npc_death(npc(201, "stalker"), killer)
assert(killer.rep == -30, "friendly/neutral NPC kill must apply -30 reputation, got " .. tostring(killer.rep))
assert(killer.community == "actor_renegade", "an unprovoked friendly/neutral kill makes a renegade")
-- Stage 4: killing a friendly/neutral player applies -300 reputation.
local victim_p = player(11, "victim_1", "stalker")
local killer_p = player(12, "killer_1", "stalker")
r.on_player_death(11, 12)
assert(killer_p.rep == -300, "friendly/neutral player kill must apply -300 reputation, got " .. tostring(killer_p.rep))
local b = r.bounty_of("bad_1"); assert(b and b.reward >= 5000 + 2500, "wanted with a reward")
assert(netcoop_factions.apply_problem(killer, "stalker"), "cannot just apply while wanted")
-- Another player collects the bounty once.
r.on_player_death(5, 6)
assert(hunter.money == b.reward, "bounty paid")
r.on_player_death(5, 6)
assert(hunter.money == b.reward, "paid only once")
assert(r.bounty_of("bad_1") == nil)
assert(killer.community == "actor_stalker", "paid for: back in his faction")
-- Attitudes follow the character to a new Actor id; rank reaches the client.
local fresh = player(8, "fresh_1", "stalker")
goodwill[8] = {stalker = -300, dolg = 200}
tick = 10000; r.update()          -- first sight: restore (nothing saved yet)
tick = 70000; r.update()          -- a minute later: capture
players[8] = nil; chars[8] = nil
local again = player(9, "fresh_1", "stalker")
tick = 80000; r.update()
assert(relation_registry.community_goodwill("dolg", 9) == 200, "attitudes restored for the new Actor")
local synced = false
for _, s in ipairs(sent) do if s:find("^player_rank:") then synced = true end end
assert(synced, "rank sent to the client")
-- Zombified stalkers and personal enemies are no bad kills.
local clean = player(10, "clean_1", "stalker")
for i = 1, 6 do r.on_npc_death(npc(500 + i, "zombied"), clean) end
goodwill[10] = {ecolog = -1200}
for i = 1, 6 do r.on_npc_death(npc(600 + i, "ecolog"), clean) end
local foe = npc(700, "csky"); function foe:relation(who) return game_object.enemy end
game_object = {enemy = 2}
for i = 1, 6 do r.on_npc_death(foe, clean) end
assert(clean.community == "actor_stalker", "hostile victims are fair game")
-- A bounty that runs out forgives the renegade at the next update.
for i = 1, 5 do r.on_npc_death(npc(800 + i, "stalker"), clean) end
assert(clean.community == "actor_renegade")
clock = clock + 8 * 24 * 3600; tick = 200000; r.update()
assert(clean.community == "actor_stalker", "bounty ran out: back in his faction")
''')
print("Ranks: mutant rank credit, renegade after 5 bad kills in 12 h (NPCs and players), bounty paid once, renegades forgiven when paid or expired, hostile victims and zombies no bad kills, attitudes kept across logins, rank synced PASS")
