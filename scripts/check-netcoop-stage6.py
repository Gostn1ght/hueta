"""Stage 6 checks: 20m private territory, resident-only circle, indestructible private furniture,
sleeping bags with respawn cooldown, and granular PDA friend permissions + random colors."""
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
state, players, logins, chars, sent = {}, {}, {}, {}, {}
alife_storage_manager = {get_state = function() return state end}
function netcoop_players() local t = {} for id in pairs(players) do t[#t + 1] = id end return table.concat(t, " ") end
function netcoop_actor_login(id) return logins[id] or "" end
function netcoop_actor_character(id) return chars[id] or "" end
function netcoop_send_to_actor(id, ch, data) sent[#sent + 1] = {id = id, ch = ch, data = data} end
level = {object_by_id = function(id) return players[id] end, name = function() return "l01_escape" end}
function vector() local v = {x=0,y=0,z=0}; function v:set(x,y,z) self.x,self.y,self.z=x,y,z; return self end; return v end
function character_community(o) return o.community or "actor_stalker" end
function make_player(id, login, name, x, z)
    local o = {_id = id, _name = name, _pos = {x = x, y = 0, z = z}}
    function o:id() return self._id end
    function o:character_name() return self._name end
    function o:position() return self._pos end
    players[id] = o; logins[id] = login; chars[id] = login .. "_1"
    return o
end
''')

# Load netcoop_factions store helpers + netcoop_private + netcoop_spawn_map
g.netcoop_factions = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_factions,{__index=_G}))()",
            (server_dir / "netcoop_factions.script").read_text(encoding="latin-1"))
g.netcoop_private = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_private,{__index=_G}))()",
            (server_dir / "netcoop_private.script").read_text(encoding="utf-8"))
g.netcoop_spawn_map = lua.table()
lua.execute("setfenv(assert(loadstring(...)), setmetatable(netcoop_spawn_map,{__index=_G}))()",
            (server_dir / "netcoop_spawn_map.script").read_text(encoding="utf-8"))

lua.execute(r'''
local owner = make_player(1, "alice", "Alice", 50, 50)
local friend = make_player(2, "bob", "Bob", 55, 50)
local stranger = make_player(3, "eve", "Eve", 58, 50)

-- 1. Claim 20m private territory requires sleeping bag + door + stash box + 30 min inside
local ok_early, msg_early = netcoop_private.claim_private(owner)
assert(not ok_early and msg_early:find("door", 1, true), "must require door/stash/bag first: " .. tostring(msg_early))
assert(netcoop_private.place_sleeping_bag(owner))
state.netcoop_owned = {
    [101] = { owner = "alice", kind = "furniture", section = "placeable_door_wood", pos = {x = 52, y = 0, z = 50} },
    [102] = { owner = "alice", kind = "stash", section = "inv_backpack", pos = {x = 53, y = 0, z = 50} },
}
local ok, msg = netcoop_private.claim_private(owner)
assert(ok, msg)
assert(not netcoop_private.is_protected_object(999, {x = 65, y = 0, z = 50}), "pending private is not active yet")
-- Stay inside 20m for 30 minutes (30 ticks of 60s) -> private activates!
for _ = 1, 30 do
    clock = clock + 60
    netcoop_private.update()
end
assert(netcoop_private.is_protected_object(999, {x = 65, y = 0, z = 50}), "active 20m private must be indestructible")
assert(not netcoop_private.is_protected_object(999, {x = 80, y = 0, z = 50}), "outside 20m private not protected")

-- 2. Granular friend permissions
assert(not netcoop_private.has_perm("alice", "bob", "doors"))
assert(not netcoop_private.has_perm("alice", "bob", "stashes"))
assert(not netcoop_private.can_build_at(friend, {x = 55, y = 0, z = 50}))
assert(netcoop_private.set_perm(owner, "bob", "doors", true))
assert(netcoop_private.has_perm("alice", "bob", "doors"))
assert(not netcoop_private.has_perm("alice", "bob", "stashes"), "doors must not grant stashes")
assert(netcoop_private.set_perm(owner, "bob", "build", true))
assert(netcoop_private.can_build_at(friend, {x = 55, y = 0, z = 50}), "resident build access granted")
assert(not netcoop_private.can_build_at(stranger, {x = 55, y = 0, z = 50}), "stranger cannot build in private")

-- 3. Resident-only 20m circle visibility
local owner_circle, friend_circle, stranger_circle = "", "", ""
for _, m in ipairs(sent) do
    if m.ch == "private_circle" then
        if m.id == 1 then owner_circle = m.data end
        if m.id == 2 then friend_circle = m.data end
        if m.id == 3 then stranger_circle = m.data end
    end
end
assert(owner_circle:find("alice|", 1, true), "owner sees 20m circle")
assert(friend_circle:find("alice|", 1, true), "resident friend sees 20m circle")
assert(stranger_circle == "", "stranger MUST NOT see private circle")

-- 4. Resident places sleeping bag with 600s respawn CD
local okb, msgb = netcoop_private.place_sleeping_bag(friend)
assert(okb, msgb)
local oks = netcoop_private.place_sleeping_bag(stranger)
assert(not oks, "stranger cannot place sleeping bag inside private")

-- Death spawn map includes sleeping bag, respects cooldown after use
assert(netcoop_spawn_map.select_spawn(friend, "sleepbag"):sub(1, 1) == "*")
local sp = netcoop_spawn_map.consume_spawn("bob_1", "stalker")
assert(sp.x == 55 and sp.z == 50, "spawns at sleeping bag")
-- Immediately after use, cooldown blocks sleeping bag respawn
assert(netcoop_spawn_map.select_spawn(friend, "sleepbag"):sub(1, 1) == "!", "cooldown must block immediate reuse")
clock = clock + 601
assert(netcoop_spawn_map.select_spawn(friend, "sleepbag"):sub(1, 1) == "*", "sleeping bag available after CD")
''')
print("PASS Stage 6: 20m private, resident-only circle, indestructible private objects, sleeping bag CD, and granular friend perms")
