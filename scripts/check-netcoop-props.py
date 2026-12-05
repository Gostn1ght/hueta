"""Execute actual same-instance RP placement; native physics/network/UI are boundaries."""
from pathlib import Path
from lupa.lua51 import LuaRuntime
root=Path(__file__).resolve().parent/'netcoop-overlay'
lua=LuaRuntime(unpack_returned_tuples=True);g=lua.globals()
def load(name,path):
    t=lua.table();lua.execute('local e,s=...;setfenv(assert(loadstring(s)),setmetatable(e,{__index=_G}))()',t,path.read_text(encoding='utf-8'));g[name]=t
lua.execute(r'''
function vector()
 local v={x=0,y=0,z=0}
 function v:set(x,y,z)if type(x)=='table'then self.x,self.y,self.z=x.x,x.y,x.z else self.x,self.y,self.z=x,y,z end;return self end
 function v:add(o)self.x,self.y,self.z=self.x+o.x,self.y+o.y,self.z+o.z;return self end
 function v:sub(o)self.x,self.y,self.z=self.x-o.x,self.y-o.y,self.z-o.z;return self end
 function v:magnitude()return math.sqrt(self.x^2+self.y^2+self.z^2)end
 function v:div(n)self.x,self.y,self.z=self.x/n,self.y/n,self.z/n;return self end
 function v:distance_to(o)return vector():set(self):sub(o):magnitude()end
 return v
end
now=100;function time_global()return now end
world={};entities={};objects={};uids={};memory={};drops=0;replies={};messages={};allowed=true;wall=false;collides=false;throw_collision=false
function alife_create()error('RP must not create items')end
function alife_release()error('RP must not release items')end
alife_storage_manager={get_state=function()return memory end}
function netcoop_item_uid(id)return uids[id]or''end
function netcoop_prop_item_uid(id)return netcoop_item_uid(id)end
function netcoop_prop_item_state(id)
 local o=objects[id];if not o or snapshot_fail then return''end
 return table.concat({uids[id],o.uses,o.rounds,o.condition},'|')
end
function netcoop_prop_restore_state(id,snapshot)
 local key,uses,rounds,condition=snapshot:match('^([^|]+)|([^|]+)|([^|]+)|([^|]+)$')
 if key~=uids[id]then return false end
 local o=objects[id];o.uses,o.rounds,o.condition=tonumber(uses),tonumber(rounds),tonumber(condition);return true
end
function alife_object(id)return entities[id]end
level={object_by_id=function(id)return objects[id]end}
function netcoop_actor_login(id)return(id==1 and'owner')or(id==2 and'other')or''end
function netcoop_players()return'1,2'end
function game_objects_iter()local i=0;return function()i=i+1;return world[i]end end
function netcoop_send_to_actor(id,ch,data)replies[#replies+1]={id,ch,data}end
function netcoop_broadcast(ch,data)messages[#messages+1]={ch,data}end
netcoop_server_compat={prop_placement_failure=function()if zone_denied then return'safe zone'end end,
 can_access=function(id,login)local e=memory.netcoop_owned[id];return allowed and(not e or(not e.prop_pending and(e.owner==login or e.access[login])))end}
function make(id,section,parent)
 local o={_id=id,sec=section,holder=parent,position_value=vector():set(0,0,0),uses=3,condition=.7,rounds=17,children={99}}
 function o:id()return self._id end;function o:section()return self.sec end;function o:parent()return self.holder end
 function o:alive()return not self.dead end;function o:position()return self.position_value end
 function o:bounding_box(hud)assert(not hud);return{min=vector():set(-.5,-.1,-.2),max=vector():set(.5,.1,.2)}end
 function o:get_physics_shell()if not self.no_shell then return self.shell end end
 o.shell={set_linear_vel=function(_,v)assert(v:magnitude()==0)end,set_angular_vel=function(_,v)assert(v:magnitude()==0)end,freeze=function()o.frozen=true end}
 function o:force_set_position(v,enable)assert(not enable);self.position_value=vector():set(v)end
 function o:force_set_angle(v,enable)assert(not enable);self.rotation=vector():set(v)end
 function o:drop_item_and_teleport(item,pos)drops=drops+1;self.last_drop={item,pos}end
 objects[id]=o;entities[id]={id=id,parent_id=parent and parent:id()or65535};uids[id]=tostring(id+1000)
 return o
end
actor=make(1,'actor');other=make(2,'actor');item=make(10,'wpn_fixture',actor);world={actor,other,item}
rq_target={rqtStatic=1};function ray_pick()return{set_flags=function()end,set_ignore_object=function()end,set_position=function()end,set_direction=function()end,set_range=function()end,query=function()return wall end}end
factory_calls=0;demonized_geometry_ray={geometry_ray=function(args)factory_calls=factory_calls+1;assert(args.ignore_object==item and args.ray_range>=args.contact_range);return{}end}
local original_factory=demonized_geometry_ray.geometry_ray
aol_rotation={Quaternion=function(v)return{angles=v,rotate_vector=function(_,x)return vector():set(x)end,to_euler_angles=function()return vector():set(0,0,0)end}end}
hf_bbox={bbox_collider=function(x,z,y,pos,origin,rotation)
 assert(x==1 and z==.4 and y==.2,'world Fbox dimensions must map into HF width/depth/height')
 return{OffsetVertices=function()end,UpdateBBox=function()end,CheckForCollisions=function(self)
  demonized_geometry_ray.geometry_ray{ray_range=4,contact_range=6}
  if throw_collision then error('injected ray failure')end;self.is_colliding=collides
 end}
end}
function assert_factory_restored()assert(demonized_geometry_ray.geometry_ray==original_factory)end
'''.replace('or65535','or 65535'))
load('netcoop_props',root/'server/netcoop_props.script')
g.server_source=(root/'server/netcoop_props.script').read_text(encoding='utf-8')
lua.execute(r'''
local p=netcoop_props;local signature={uid=uids[10],uses=item.uses,condition=item.condition,rounds=item.rounds,child=item.children[1]}
assert(p.action(1,10,'pp 1 .1 0 0 0 0','owner')=='');assert(drops==1 and memory.netcoop_props[signature.uid].phase=='placing')
assert(not p.allow_take(1,10)and not p.allow_take(2,10),'pending detach is reserved against all takers')
assert(p.action(1,10,'pp 1 .1 0 0 0 0','owner')~=''and drops==1,'repeat cannot enqueue another detach')
p.update();assert(item.holder==actor and memory.netcoop_props[signature.uid].phase=='placing','wait for both canonical and runtime detach')
entities[10].parent_id=65535;p.update();assert(memory.netcoop_props[signature.uid].phase=='placing')
item.holder=nil;p.update();assert(memory.netcoop_props[signature.uid]and item.frozen and entities[10].position.x==1)
assert(uids[10]==signature.uid and item.uses==signature.uses and item.condition==signature.condition and item.rounds==signature.rounds and item.children[1]==signature.child)
assert(p.allow_take(1,10)and not p.allow_take(2,10)and not p.allow_take(200,10),'owner admission, other player and NPC denied')
actor.position_value=vector():set(50,0,0);assert(not p.allow_take(1,10),'raw trade/ownership admission cannot remotely take an owned world prop');actor.position_value=vector():set(0,0,0)
assert(p.action(2,10,'pm 2 .1 0 0 0 0','other')~='')
memory.netcoop_owned[10].access.other=true;assert(p.action(2,10,'pm 2 .1 0 0 0 0','other')=='')
assert(item.position_value.x==2 and memory.netcoop_props[signature.uid].owner=='owner','granted movement retains original owner')
-- Capture exact live fields on the actual save_state callback, before the paired world checkpoint.
item.uses,item.rounds,item.condition=2,9,.4;p.save_state()
local exact_snapshot=memory.netcoop_props[signature.uid].snapshot
snapshot_fail=true;assert(not pcall(p.save_state)and memory.netcoop_props[signature.uid].snapshot==exact_snapshot);snapshot_fail=false
-- Reload actual module with persisted Lua data; model stale spawn defaults for state fields.
local fresh={};setfenv(assert(loadstring(server_source)),setmetatable(fresh,{__index=_G}))();netcoop_props=fresh;p=fresh
item.position_value=vector():set(40,0,0);item.frozen=false;item.uses,item.rounds,item.condition=3,17,.7;p.update()
assert(item.position_value.x==2 and item.frozen and item.rounds==9 and item.uses==2 and item.condition==.4,'fresh module must restore saved pose and exact fields onto the same UID')
local pointer=item;assert(p.action(1,10,'pm 2 .1 0 0 0 0','owner')==''and objects[10]==pointer,'idempotent same-instance move')
wall=true;assert(p.action(1,10,'pm 3 .1 0 0 0 0','owner')~='');wall=false
zone_denied=true;assert(p.action(1,10,'pm 3 .1 0 0 0 0','owner')=='safe zone');zone_denied=false
collides=true;assert(p.action(1,10,'pm 3 .1 0 0 0 0','owner')~='');collides=false
throw_collision=true;assert(p.action(1,10,'pm 3 .1 0 0 0 0','owner')~='');throw_collision=false;assert_factory_restored()
for _,args in ipairs({'nan 0 0 0 0 0','1e999 0 0 0 0 0','999999 0 0 0 0 0','0 0 0 999 0 0','0 0 0'})do assert(p.action(1,10,'pm '..args,'owner')~='')end
-- Load original UID at a new network ID. An unrelated object with the old ID stays untouched.
objects[10]=make(10,'unrelated',nil);uids[10]='99999';local replacement=objects[10]
item._id=30;objects[30]=item;entities[30]={id=30,parent_id=65535};uids[30]=signature.uid;world={actor,other,replacement,item}
item.position_value=vector():set(50,0,0);item.frozen=false;now=now+2000;p.update()
assert(item.position_value.x==2 and item.frozen and not replacement.frozen and not memory.netcoop_owned[10])
assert(memory.netcoop_owned[30].uid==signature.uid,'persistent identity is UID, not recycled object ID')
-- Ordinary pickup keeps all state and removes placement policy without repacking/recreation.
item.holder=actor;entities[30].parent_id=1;now=now+2000;p.update()
assert(not memory.netcoop_props[signature.uid]and not memory.netcoop_owned[30])
assert(item.uses==2 and item.rounds==9 and item.children[1]==99)
-- A queued item whose physics never arrives is retained, not replaced or erased.
item._id=30;item.no_shell=true;assert(p.action(1,30,'pp 1 .1 0 0 0 0','owner')=='')
item.holder=nil;entities[30].parent_id=65535;now=now+3001;p.update()
assert(objects[30]==item and entities[30]and not memory.netcoop_owned[30]and not memory.netcoop_props[signature.uid])
-- Checkpoint interruption before detach: restart releases only the phase lock, retaining the held original.
item.no_shell=false;item.holder=actor;entities[30].parent_id=1
assert(p.action(1,30,'pp 1 .1 0 0 0 0','owner')=='')
fresh={};setfenv(assert(loadstring(server_source)),setmetatable(fresh,{__index=_G}))();netcoop_props=fresh;p=fresh;p.load_state();p.update()
assert(item.holder==actor and not memory.netcoop_owned[30]and not memory.netcoop_props[signature.uid])
-- After detach but before completion: durable intent recovers by UID and saved fields.
assert(p.action(1,30,'pp 1 .1 0 0 0 0','owner')=='');item.holder=nil;entities[30].parent_id=65535
fresh={};setfenv(assert(loadstring(server_source)),setmetatable(fresh,{__index=_G}))();netcoop_props=fresh;p=fresh;p.load_state()
assert(not p.allow_take(1,30)and p.action(1,30,'pm 2 .1 0 0 0 0','owner')~='','cannot overwrite un-restored state')
p.update();assert(memory.netcoop_props[signature.uid].phase==nil and p.allow_take(1,30)and item.rounds==9)
local good_snapshot=memory.netcoop_props[signature.uid].snapshot
memory.netcoop_props[signature.uid].snapshot='wrong_uid|2|9|.4';p.load_state();p.update()
assert(not p.allow_take(1,30)and objects[30]==item and item.rounds==9,'invalid saved state must remain fenced without deleting or cloning')
memory.netcoop_props[signature.uid].snapshot=good_snapshot;p.load_state();p.update();assert(p.allow_take(1,30))
''')
# Execute the real shared access policy too, including non-item ID reuse.
policy=(root/'server/netcoop_server_compat.script').read_text(encoding='utf-8')
start=policy.index('local function owned()');end=policy.index('local function indoor(',start)
lua.execute(policy[start:end]+r'''
local id=10;memory.netcoop_owned[id]={kind='prop',uid='old-uid',owner='owner',section='old-section',access={}}
uids[id]='';assert(can_access(id,'other')and not memory.netcoop_owned[id],'an unrelated reused non-inventory ID cannot inherit placement restrictions')
memory.netcoop_owned[id]={kind='prop',uid='new-uid',owner='owner',section=objects[id]:section(),access={other=true}}
uids[id]='new-uid';assert(can_access(id,'owner')and can_access(id,'other')and not can_access(id,'third'))
memory.netcoop_owned[id].prop_pending=true;assert(not can_access(id,'owner'));memory.netcoop_owned[id].prop_pending=nil
uids[id]='';assert(not can_access(id,'owner'),'unready same-section identity cannot bypass the reservation')
uids[id]='newer-uid';assert(can_access(id,'other')and not memory.netcoop_owned[id],'known changed UID retires stale access metadata')
''')
# Client native UI/preview integration uses closure doubles with the actual HF upvalue names.
lua.execute(r'''
function netcoop_pure_client()return true end
db={actor=actor};commands={};function netcoop_item_action(kind,id,target,action)commands[#commands+1]={kind,id,target,action};return true end
function RegisterScriptCallback(name,fn)callbacks=callbacks or{};callbacks[name]=fn end
local state=1;local item_id;local bbox,base_loc,base_rot
fallback=0
placeable_furniture={states={IDLE=1,HOLDING=2},get_state=function()return state end,set_state=function(s)state=s end,
 func_place_item=function(o)item_id=o:id()end,
 start_placing_item=function(section)if state~=1 then item_id=nil;return end;state=2;bbox={};base_loc=vector():set(0,0,0);base_rot=0 end,
 create_object=function()fallback=fallback+1 end}
stopped_preview=0;local bbox_drawer={Stop=function()stopped_preview=stopped_preview+1 end}
local function on_key_press()bbox_drawer:Stop()end
placeable_furniture.on_game_start=function()return on_key_press end
function preview_bbox()return bbox,base_loc,base_rot end
function preview_id()return item_id end
game={translate_string=function(s)return s end};actor_menu={set_msg=function()end}
function key_state()return 1 end;key_bindings={kUSE=1};DIK_keys={DIK_LMENU=2}
level.get_target_obj=function()return item end;level.get_target_dist=function()return 1 end
function set_client_item()item.no_shell=false;item.holder=actor end;set_client_item()
''')
load('netcoop_props_view',root/'client/netcoop_props_view.script')
lua.execute(r'''
local v=netcoop_props_view;v.on_game_start();assert(v.can_place(item)and v.start(item))
assert(preview_id()==30)
local shape=preview_bbox();shape:CheckForCollisions();assert_factory_restored()
local quaternion=aol_rotation.Quaternion(vector():set(0,0,0))
placeable_furniture.create_object(item:section(),vector():set(1,2,3),quaternion)
assert(commands[#commands][1]==1 and commands[#commands][2]==30 and commands[#commands][4]=='pp 1.000 2.100 3.000 0.000 0.000 0.000')
assert(item.holder==actor and item.rounds==9,'preview cannot locally consume/drop/clone the original')
placeable_furniture.set_state(1);item.holder=nil;v.receive('30|wpn_fixture\n');assert(v.is_prop(30))
local flags={ret_value=true};callbacks.on_before_key_press(1,1,false,flags);assert(not flags.ret_value)
placeable_furniture.create_object(item:section(),vector():set(2,2,3),quaternion)
assert(commands[#commands][1]==2 and commands[#commands][4]:sub(1,3)=='pm ')
placeable_furniture.set_state(1);placeable_furniture.create_object('normal_furniture',vector():set(0,0,0),quaternion);assert(fallback==1)
placeable_furniture.set_state(2);v.netcoop_reset_actor();assert(not v.is_prop(30)and stopped_preview==1)
''')
print('PASS actual RP adapters: original UID/ammo/uses/children, deferred detach, replay, owner/grants/NPC policy, geometry failure scope, malformed positions, ID reuse/rebind, pickup, timeout retention, native-UI closure routing and precise preview origin; no game acceptance')
