"""Execute real hand sequencing and NPC selector policy in Lua 5.1."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

root = Path(__file__).resolve().parent / 'netcoop-overlay'
lua = LuaRuntime(unpack_returned_tuples=True)
lua.execute('''
clock=0; held=true; detector=false; steps={}; motions={}; balance=0;device_hides=0;device_shows=0
function time_global() return clock end
actor={id=function()return 7 end,active_item=function() return held and {} or nil end,
active_detector=function() return detector and {id=function()return 12 end} or nil end,
hide_detector=function(_,fast)assert(not fast);device_hides=device_hides+1 end,
show_detector=function(_,fast)assert(not fast);device_shows=device_shows+1 end,
item_in_slot=function(_,slot)assert(slot==9);return {id=function()return 12 end} end};db={actor=actor,storage={[7]={}}}
actor_effects={use_weapon=function(value) balance=balance+value*2-1;assert(balance>=-1 and balance<=0);table.insert(steps,value) end}
game={play_hud_motion=function(_,section) table.insert(motions,section);return 900 end}
function CreateTimeEvent(_,_,_,fn) event=fn end
''')
lua.execute((root/'client/netcoop_campfire_hands.script').read_text())
lua.execute('''
contacted=0
assert(play('ignition',function()contacted=contacted+1 end))
clock=600;assert(not event() and #motions==0 and balance==-1)
assert(not play('overlap'))
held=false;clock=800;assert(not event() and motions[1]=='ignition' and contacted==0)
clock=1249;assert(not event() and contacted==0)
clock=1250;assert(not event() and contacted==1)
clock=1799;assert(not event() and balance==-1)
clock=1800;assert(event() and balance==0 and steps[2]==1 and contacted==1)
assert(play('extinguish'))
-- A new Lua wrapper for the same native actor remains the same lifetime.
db.actor=setmetatable({}, {__index=actor})
assert(not event() and motions[2]=='extinguish')
reset();assert(balance==0 and event())
held=true;assert(play('timeout'));clock=6800;assert(event() and #motions==2 and balance==0)
held=false;assert(play('teardown'));local old=event;reset();assert(balance==0 and old())
assert(play('new'));assert(old() and balance==-1);reset();assert(balance==0)
detector=true;assert(play('left-hand'));assert(not event() and #motions==2 and device_hides==1)
detector=false;assert(not event() and motions[3]=='left-hand');reset();assert(balance==0 and device_shows==1)
detector=true;assert(play('changed-device'));detector=false
db.actor.item_in_slot=function()return {id=function()return 13 end} end
reset();assert(balance==0 and device_shows==1, 'do not raise a replacement device')
game.play_hud_motion=function() error('missing motion') end
assert(play('failed'));assert(event() and balance==0)
''')
lua.execute('''
hour=12;delegated=0
level={get_time_hours=function() return hour end}
function printf() end
axr_turn_on_campfire={already_selected={[5]=1,[6]=2},eva_turn_on_campfire={find_valid_target=function() delegated=delegated+1;return true end}}
''')
lua.execute((root/'server/netcoop_campfires.script').read_text())
lua.execute('''
on_game_start();on_game_start()
local evaluator=axr_turn_on_campfire.eva_turn_on_campfire
local npc={st={selected_id=5},object={id=function()return 1 end}}
assert(not evaluator.find_valid_target(npc) and delegated==0 and not npc.st.selected_id)
assert(not axr_turn_on_campfire.already_selected[5] and axr_turn_on_campfire.already_selected[6]==2)
for _,h in ipairs({0,5,19,23}) do hour=h;assert(evaluator.find_valid_target(npc)) end
assert(delegated==4)
for _,h in ipairs({6,12,18}) do hour=h;assert(not evaluator.find_valid_target(npc)) end
assert(delegated==4)
''')
print('PASS real holster wait, distinct gestures, balanced restore, overlap, timeout, teardown and NPC nighttime delegation')

compat=(root/'client/netcoop_client_compat.script').read_text(encoding='latin-1')
spawn=compat[compat.index('function on_actor_spawned'):compat.index('function on_actor_destroyed')]
destroy=compat[compat.index('function on_actor_destroyed'):compat.index('-- A dead local actor')]
assert spawn.index('netcoop_campfire_hands.before_actor_replaced()') < spawn.index('db.actor = obj')
assert destroy.index('netcoop_campfire_hands.reset()') < destroy.index('rawset(db, "actor", nil)')

# Exercise the real shipped helper shape, including its global Actor() restore boundary.
lua.execute("""
local hidden=0
local restores=0
actor_effects.use_weapon=function(value)
 local before=hidden;hidden=hidden+value*2-1
 if hidden==0 then db.actor:restore_weapon()
 elseif before==0 then db.actor:hide_weapon() end
end
actor.hide_weapon=function() end
actor.restore_weapon=function() restores=restores+1 end
db.actor=setmetatable({}, {__index=actor});held=true;detector=false
local original=db.actor
assert(play('old-body'))
before_actor_replaced()
assert(hidden==0 and restores==0 and db.actor==original)
held=false
assert(play('new-body'));reset()
assert(hidden==0 and restores==1)
assert(play('missing-lifecycle-hook'))
db.storage[7]={}
assert(event() and hidden==0 and restores==1)
assert(play('late-cleanup'))
db.storage[7]={}
reset();assert(hidden==0 and restores==1)
""")
print('PASS actor replacement balances its shared hide counter without restoring the new native actor')

# Exercise the real bind_campfire adapter: no world change during holstering.
compat=(root/'client/netcoop_client_compat.script').read_text(encoding='latin-1')
a=compat.index('local function nw_hands_ready(');b=compat.index('-- Doors:',a)
adapter_environment = r'''
game=game or {};actor_effects=actor_effects or {};level=level or {}
actor=actor or {id=function()return 7 end};db={actor=actor}
function printf()end
game.play_hud_motion=function()end
ini_sys={section_exist=function()return true end}
fire_on=false;requests=0;motions_requested=0;flame_distance=1
local fire=newproxy(true)
getmetatable(fire).__index={is_on=function()return fire_on end}
getmetatable(fire).__eq=function()error('No such operator [__eq] defined in class [CZoneCampfire]')end
local other=newproxy(fire)
local obj={position=function()return {distance_to=function()return flame_distance end} end,get_campfire=function()return fire end}
local matches={id=function()return 41 end,section=function()return 'matches' end,parent=function()return db.actor end}
level.object_by_id=function(id)if id==50 then return obj elseif id==41 then return matches end end
actor.position=function()return {}end
actor_effects.play_item_fx=function()error('duplicate matches animation')end
bind_campfire={campfires_all={[49]={campfire=other},[50]={object=obj,campfire=fire}},get_nearby_campfire=function()return fire end,
 campfire_go_on=function(item,zone)assert(item==matches and zone==fire);actor_effects.play_item_fx('matches_script');requests=requests+1;fire_on=true end,
 campfire_go_off=function(zone)assert(zone==fire);actor_effects.play_item_fx('matches_script');requests=requests+1;fire_on=false end}
netcoop_campfire_hands={play=function(section,contact)motions_requested=motions_requested+1;deferred_contact=contact;return true end}
function start_ignition()return bind_campfire.campfire_go_on(matches,fire)end
function start_extinguish()return bind_campfire.campfire_go_off(fire)end
local original_pairs=pairs
function pairs(t)
 if t~=bind_campfire.campfires_all then return original_pairs(t)end
 local i=0;return function()i=i+1;if i==1 then return 49,t[49] elseif i==2 then return 50,t[50] end end
end
'''
# Reproduce the reported luabind failure with the old comparison first.
legacy = LuaRuntime(unpack_returned_tuples=True)
old_adapter = compat[a:b].replace('rawequal(entry.campfire, fire)', 'entry.campfire == fire')
legacy.execute(adapter_environment + old_adapter + r'''
install_campfire_hands()
local ok,err=pcall(start_ignition)
assert(not ok and tostring(err):find('CZoneCampfire',1,true))
''')
lua.execute(adapter_environment + compat[a:b] + r'''
install_campfire_hands()
assert(start_ignition() and requests==0 and not fire_on)
deferred_contact();assert(requests==1 and fire_on and motions_requested==1)
assert(start_extinguish() and requests==1 and fire_on)
deferred_contact();assert(requests==2 and not fire_on and motions_requested==2)
flame_distance=5;assert(start_ignition());deferred_contact();assert(requests==2 and not fire_on)
''')
print('PASS actual campfire adapter waits for contact, suppresses duplicate motion and rechecks reach')

# Exercise server missing-campfire recovery on promzona (with one pre-existing campfire
# and invalid level.vertex_id fallback) and verify idempotency on second run.
srv = LuaRuntime(unpack_returned_tuples=True)
srv.execute(r'''
function printf() end
function vector()
  local v = {x=0, y=0, z=0}
  function v:set(x, y, z) self.x, self.y, self.z = x, y, z; return self end
  return v
end
local spawned = {}
local shaped = 0
local existing_objs = {
  { section_name=function() return 'campfire' end, m_game_vertex_id=1, position={x=6.3, y=-26.8, z=194.3} },
  { section_name=function() return 'stalker' end, m_game_vertex_id=1, position={x=40.3, y=-32.25, z=290.2} },
}
local verts = {
  [0] = { level_id=function() return 1 end, level_vertex_id=function() return 101 end, level_point=function() return {x=0,y=0,z=0} end },
  [1] = { level_id=function() return 2 end, level_vertex_id=function() return 202 end, level_point=function() return {x=40,y=-32,z=290} end },
}
function game_graph()
  return {
    valid_vertex_id=function(_, id) return verts[id] ~= nil end,
    vertex=function(_, id) return verts[id] end,
  }
end
function alife()
  return {
    level_name=function(_, lid) return lid == 2 and 'promzona' or 'l01_escape' end,
    iterate_objects=function(_, fn) for _, o in ipairs(existing_objs) do fn(o) end end,
    create=function(_, sec, pos, lvid, gvid)
      assert(sec == 'campfire' and lvid == 202 and gvid == 1)
      local obj = { section_name=function() return sec end, m_game_vertex_id=gvid, position={x=pos.x, y=pos.y, z=pos.z} }
      table.insert(spawned, obj)
      table.insert(existing_objs, obj)
      return obj
    end,
  }
end
level = { name=function() return 'promzona' end, vertex_id=function() return 4294967295 end, get_time_hours=function() return 22 end }
utils_stpk = {
  get_anom_zone_data=function() return { shapes = {} } end,
  set_anom_zone_data=function(data) assert(data.shapes[1].radius == 1.0); shaped = shaped + 1 end,
}
_spawned = spawned
_get_shaped = function() return shaped end
''')
srv.execute((root/'server/netcoop_campfires.script').read_text(encoding='latin-1'))
srv.execute(r'''
assert(ensure_missing_campfires())
assert(#_spawned == 9, 'expected 9 newly spawned promzona campfires, got ' .. tostring(#_spawned))
assert(_get_shaped() == 9)
assert(ensure_missing_campfires())
assert(#_spawned == 9, 'second call must be idempotent')
''')
print('PASS server missing-campfire recovery spawns missing hearths with fallback lvid/shape and stays idempotent')
