"""Death loot rules: keep all equipped slots EXCEPT PDA (which always drops with backpack)
and mark the corpse as an owner-only stash until it despawns."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

lua = LuaRuntime(unpack_returned_tuples=True)
lua.execute(r'''
state = {}; actors = {}; items = {}; sent = {}
alife_storage_manager = {get_state = function() return state end}
function printf(...) end
function netcoop_actor_character(id)
 if id == 9 then return "" end
 if id == 20 then return "other_1" end
 return "user_1"
end
function netcoop_players()
 local out = {}
 for id in pairs(actors) do out[#out + 1] = tostring(id) end
 return table.concat(out, " ")
end
function netcoop_send_to_actor(id, ch, data)
 sent[#sent + 1] = {id = id, ch = ch, data = data}
end
level = {object_by_id = function(id) return actors[id] or items[id] end, name = function() return "l01_escape" end}
corpses_alive = {[7] = true}
function alife() return {object = function(_, id) return corpses_alive[id] and {id = id} or nil end} end
local function actor(id)
 local a = {_id = id, _name = "Nickname", equipped = {}, _alive = true}
 actors[id] = a
 function a:id() return self._id end
 function a:character_name() return self._name end
 function a:alive() return self._alive end
 function a:item_in_slot(slot)
  local it = self.equipped[slot]
  return it and it.owner == self and it or nil
 end
 function a:iterate_inventory(fn) for _, v in pairs(items) do if v.owner == self then fn(self, v) end end end
 function a:transfer_item(item, to) assert(item.owner == self); item.owner = to end
 return a
end
body = actor(7); body._alive = false
fresh = actor(8)
other = actor(20)
for id = 100, 110 do
 local sec = id == 100 and "device_pda_1" or ("item_" .. id)
 local v = {_id = id, _sec = sec, owner = body}
 items[id] = v
 function v:id() return self._id end
 function v:section() return self._sec end
 function v:parent() return self.owner end
end
-- Equipped: outfit(7)=101, detector(9)=102, helmet(12)=103, weapon(2)=104, PDA(8)=100
body.equipped[8] = items[100]
body.equipped[7] = items[101]
body.equipped[9] = items[102]
body.equipped[12] = items[103]
body.equipped[2] = items[104]
-- Ruck: 105..110 (plus PDA 100 must drop)
''')
code = (Path(__file__).parent / "netcoop-overlay/server/netcoop_survival.script").read_text(encoding="utf-8-sig")
lua.execute(code)
lua.execute(r'''
assert(prepare(body, 4))
local r = state.netcoop_survival.user_1
assert(#r.items == 4 and r.remaining == 4, "expected 4 equipped non-PDA slots kept, got " .. tostring(#r.items))
local first = table.concat(r.items, ",")
assert(first == "101,102,103,104", "expected slots 101..104 kept and PDA 100 dropped, got " .. first)
assert(prepare(body, 4) and table.concat(r.items, ",") == first, "same death must never reroll")
assert(protected_body(7) and reserved("user:1", "Nickname"))
local retained = {}; for _, id in ipairs(r.items) do retained[id] = true end
for id = 100, 110 do
 assert(item_reserved(7, id) == (retained[id] == true), "only equipped non-PDA slots reserved")
 assert(not item_reserved(999, id), "unrelated corpse remains lootable")
end
assert(not item_reserved(7, 100), "PDA must ALWAYS drop on corpse")
assert(can_transfer(7, 8) and not can_transfer(7, 9), "NPC cannot take equipment reserved for respawn")

local absent = r.items[2]; local saved = items[absent]; items[absent] = nil
assert(claim(fresh) == "pending" and items[101].owner == body, "no partial transfer on missing item")
items[absent] = saved
assert(claim(fresh) == first)
for _, id in ipairs(r.items) do assert(items[id].owner == fresh) end
assert(items[100].owner == body, "PDA stays on corpse")
for id = 105, 110 do assert(items[id].owner == body, "backpack item stays on corpse") end
assert(claim(fresh) == first, "repeated claim does not duplicate an item")

-- Owner-only corpse stash spot on complete()
complete(fresh)
assert(not protected_body(7) and not state.netcoop_survival.user_1)
local owner_spotted, other_spotted = false, false
for _, msg in ipairs(sent) do
 if msg.ch == "corpse_spot" and msg.id == 8 and msg.data:find("^7|") then owner_spotted = true end
 if msg.ch == "corpse_spot" and msg.id == 20 then other_spotted = true end
end
assert(owner_spotted, "owner must receive corpse stash map spot")
assert(not other_spotted, "other players must NOT receive corpse stash map spot")

-- Corpse despawn removes spot for owner
corpses_alive[7] = nil
on_corpse_removed(7)
local removed_sent = false
for _, msg in ipairs(sent) do
 if msg.ch == "corpse_spot_remove" and msg.id == 8 and msg.data == "7" then removed_sent = true end
end
assert(removed_sent, "corpse removal must clear owner map spot")
assert(state.netcoop_corpse_stashes.user_1 == nil)
''')
print("PASS Stage 4 survival: equipped slots kept, PDA & backpack always dropped, owner-only corpse stash spot & cleanup")

# Match the actual native signature, including the mandatory bool argument.
api = (Path(__file__).parents[1] / "src/xrGame/script_game_object.h").read_text(encoding="utf-8-sig", errors="replace")
assert "MoveItemToSlot(CScriptGameObject* pItem, u16 slot_id, bool doNotActivate)" in api
lua.execute(r'''
state = {}; actors = {}; items = {}
local function make(id)
 local a = {_id = id, _name = "Nickname", equipped = {}, _alive = true}
 for k, v in pairs(body) do if type(v) == 'function' then a[k] = v end end
 function a:item_in_slot(slot) return self.equipped[slot] end
 actors[id] = a; return a
end
local corpse = make(30); corpse._alive = false; local fresh = make(31)
for id = 100, 102 do
 local item = {_id = id, _sec = "outfit_" .. id, owner = corpse,
  id = function(self) return self._id end,
  section = function(self) return self._sec end,
  parent = function(self) return self.owner end}
 items[id] = item
end
corpse.equipped[7] = items[100]
assert(prepare(corpse, 4))
local queued = {}; local calls = 0
function fresh:move_to_slot(item, slot, doNotActivate)
 assert(type(doNotActivate) == 'boolean', 'native move_to_slot requires its third argument')
 assert(doNotActivate and item.owner == self); calls = calls + 1; queued[slot] = item
end
assert(claim(fresh) == 'pending' and calls == 1)
fresh.equipped = queued
assert(claim(fresh) ~= 'pending' and calls == 1)
complete(fresh)
-- A refused or throwing optional slot must not strand originals or admission.
state = {}; for _, item in pairs(items) do item.owner = corpse end
assert(prepare(corpse, 4))
fresh.equipped = {}; function fresh:move_to_slot() error('slot unavailable') end
assert(claim(fresh) ~= 'pending')
for _, id in ipairs(state.netcoop_survival.user_1.items) do assert(items[id].owner == fresh) end
assert(state.netcoop_survival.user_1.slot_tries[100] == 11)
complete(fresh); assert(next(state.netcoop_survival) == nil)
-- An empty reservation has no dependency on a corpse being online.
state.netcoop_survival.user_1 = {name = 'Nickname', body = 65500, items = {}, slots = {}}
assert(claim(fresh) == '-')
''')
print("PASS real slot API arity, asynchronous equipment, refused slot retains originals, and empty reservation without corpse")
