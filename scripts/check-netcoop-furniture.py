"""Actual furniture adapters in Lua5.1. Engine/CSE/UI APIs are boundary doubles."""
from pathlib import Path
from lupa.lua51 import LuaRuntime
root=Path(__file__).resolve().parent/'netcoop-overlay'
lua=LuaRuntime(unpack_returned_tuples=True);g=lua.globals()
g.bit_and=lambda a,b:int(a)&int(b);g.bit_not=lambda a:~int(a)
lua.execute(r'''
cfg={lamp={class='SO_HLAMP',placeable_type='light',item_section='lamp_item'},
 lamp_item={placeable_type='light'},chair={class='O_PHYS_S',placeable_type='prop',item_section='chair_item'},
 box={class='S_INVBOX',placeable_type='stash',item_section='box_item'},
 door={class='P_DSTRBL',placeable_type='prop',item_section='door_item',custom_data='scripts\\hf_doors.ltx'},
 radiola={placeable_type='prop',script_binding='placeable_radio.init'},
 workshop={class='O_PHYS_S',script_binding='bind_workshop_furniture.init',item_section='workshop_item'},workshop_item={placeable_type='workshop'}}
ini_sys={r_string_ex=function(_,sec,key)return cfg[sec]and cfg[sec][key]end}
function vector()return{set=function(self,x,y,z)self.x,self.y,self.z=x,y,z;return self end}end
data={};objects={};created={};released={};events={};physics_reads=0;physics_writes=0;nextid=100
function printf()end
function alife_create(sec,pos,lvid,gvid)
 nextid=nextid+1;local o={id=nextid,sec=sec,section_name=function(self)return self.sec end}
 created[#created+1]=o;return o
end
entities={}
function alife_object(id)return entities[id]end
function alife_release(o)local id=type(o.id)=='function'and o:id()or o.id;released[#released+1]=id;entities[id]=nil end
hf_obj_manager={get_data=function(id)return data[id]end,set_data=function(id,d)data[id]=d end,
 update_data=function(id,d)data[id]=data[id]or{};for k,v in pairs(d)do data[id][k]=v end end}
hf_furniture_types={get_func=function(t)
 if t=='light'then return function(id)if fail_init then error('injected init failure')end;data[id].is_on=false end end
end}
utils_stpk={get_physic_data=function(o)assert(cfg[o.sec].class=='O_PHYS_S'or cfg[o.sec].class=='P_DSTRBL','non-physics STATE parsed as physics');physics_reads=physics_reads+1;return{object_flags=255}end,
set_physic_data=function(d,o)assert(d.object_flags==127);physics_writes=physics_writes+1 end}
function SendScriptCallback(name,id)events[#events+1]={name,id}end
now=0;function time_global()return now end
netcoop_players=function()return'1,2'end
sent={};netcoop_broadcast=function(c,d)sent[#sent+1]={channel=c,data=d}end
function game_objects_iter()local i=0;return function()i=i+1;return worldobjects[i]end end
worldobjects={}
bind_hf_base={get_wrapper=function(id)return objects[id]and objects[id].wrapper end,hf_binder_wrapper={}}
allowed=true;netcoop_server_compat={can_access=function(id,login)return allowed and login=='owner'end}
local function object(id,sec,x)
 local o={_id=id,sec=sec,x=x or 0};objects[id]=o
 function o:id()return self._id end;function o:section()return self.sec end;function o:alive()return true end
 function o:parent()return self.holder end
 function o:position()return{distance_to=function(_,p)return math.abs(o.x-p.x)end,x=o.x}end
 return o
end
make_object=object;actor=object(1,'actor');other={};db={actor=other};level={object_by_id=function(id)return objects[id]end}
light=object(10,'lamp');data[10]={condition=.75,is_on=false};light.wrapper={fuel=.75}
charges=0;ui_furniture_light={toggle_light=function(id)
 assert(db.actor==actor);if throw_toggle then error('injected toggle failure')end
 if not data[id].is_on then charges=charges+1 end;data[id].is_on=not data[id].is_on
end}
stash_calls=0;ui_furniture_workshop={GetStash=function(id)stash_calls=stash_calls+1;return 90 end}
anchors={};netcoop_box_anchor=function(box,id)anchors[box]=id end
replies={};netcoop_send_to_actor=function(id,ch,d)replies[#replies+1]={id,ch,d}end
game={translate_string=function(id)return id end}
''')
def load(name,path):
 t=lua.table();lua.execute('local e,s=...;setfenv(assert(loadstring(s)),setmetatable(e,{__index=_G}))()',t,path.read_text(encoding='utf-8'));g[name]=t;return t
server=load('netcoop_furniture',root/'server/netcoop_furniture.script')
lua.execute(r'''
local pos=vector():set(1,0,0);local rot=vector():set(0,0,0)
assert(netcoop_furniture.create('lamp',pos,rot,1,1)==101 and physics_reads==0 and not data[101].is_on)
assert(netcoop_furniture.create('box',pos,rot,1,1)==102 and physics_reads==0)
assert(netcoop_furniture.create('chair',pos,rot,1,1)==103 and physics_reads==1 and physics_writes==1)
fail_init=true;assert(not netcoop_furniture.create('lamp',pos,rot,1,1)and released[#released]==104);fail_init=false
assert(netcoop_furniture.outdoors('chair')and netcoop_furniture.outdoors('workshop')and not netcoop_furniture.outdoors('lamp'))
assert(netcoop_furniture.kind('radiola')=='radio','actual radio binder must override a decorative prop label')
assert(netcoop_furniture.action(1,light,'hf light 1','owner')=='' and charges==1 and data[10].is_on and db.actor==other)
assert(netcoop_furniture.action(1,light,'hf light 1','owner')=='' and charges==1,'replay must not toggle or spend tools again')
local fuel=make_object(70,'charcoal');entities[70]={parent_id=1};actor.object=function(_,sec)return sec=='charcoal'and fuel end
light.wrapper.fuel=.2
assert(netcoop_furniture.action(1,light,'hf refuel','owner')==''and light.wrapper.fuel==1 and not entities[70])
local spent=#released;assert(netcoop_furniture.action(1,light,'hf refuel','owner')==''and #released==spent,'full/replayed refuel costs nothing')
assert(netcoop_furniture.action(1,light,'hf light 0','other')~=''and data[10].is_on)
allowed=false;assert(netcoop_furniture.action(1,light,'hf light 0','owner')~='');allowed=true
light.holder=actor;assert(netcoop_furniture.action(1,light,'hf light 0','owner')~='');light.holder=nil
throw_toggle=true;assert(netcoop_furniture.action(1,light,'hf light 0','owner')~=''and db.actor==other);throw_toggle=false
local work=make_object(20,'workshop');assert(netcoop_furniture.action(1,work,'hf open storage','owner')=='')
assert(anchors[90]==20 and replies[#replies][1]==1 and replies[#replies][3]=='1|20|90|storage')
work.x=6;assert(netcoop_furniture.action(1,work,'hf open workshop','owner')~=''and stash_calls==1);work.x=0
local media_calls=0;netcoop_furniture_media={action=function(a,o,command)assert(a==actor and o==work and command=='hf open piano');media_calls=media_calls+1;return''end}
allowed=false;assert(netcoop_furniture.action(1,work,'hf open piano','owner')~=''and media_calls==0);allowed=true
work.x=6;assert(netcoop_furniture.action(1,work,'hf open piano','owner')~=''and media_calls==0);work.x=0
assert(netcoop_furniture.action(1,work,'hf open piano','owner')==''and media_calls==1)
worldobjects={light};netcoop_furniture.update(true);assert(sent[#sent].data:find('10|lamp|1|1.000000|0',1,true))
db.actor=actor;netcoop_furniture.on_game_start()
local packing=make_object(30,'chair');data[30]={condition=.4};local wrapper={object=packing}
alife_create_item=function()return nil end;local before=#released
assert(not bind_hf_base.hf_binder_wrapper.pickup(wrapper)and #released==before,'failed pack retains original')
alife_create_item=function(sec,owner,props)assert(sec=='chair_item'and owner==actor and props.cond==.4);return{id=150}end
assert(bind_hf_base.hf_binder_wrapper.pickup(wrapper)and released[#released]==30)
assert(netcoop_furniture.create('door',pos,rot,1,1)==105 and physics_reads==2)
local door=make_object(31,'door');data[31]={}
local packed_door=netcoop_furniture.door_wrapper(door);assert(packed_door and packed_door:is_pickupable())
alife_create_item=function(sec)assert(sec=='door_item');return{id=151}end
assert(packed_door:pickup()and released[#released]==31)
data[31].is_world_obj=true;assert(not packed_door:is_pickupable())
assert(not netcoop_furniture.door_wrapper(packing))
''')
# Actual client hooks and actor-bound delayed storage UI.
lua.execute(r'''
netcoop_pure_client=function()return true end
commands={};netcoop_item_action=function(k,id,target,action)commands[#commands+1]={k,id,target,action};return true end
ui_furniture_light.UIFurnitureLight={};ui_furniture_workshop.UIFurnitureWorkshop={}
opened={};ui_furniture_workshop.OpenWorkshop=function(id)opened[#opened+1]={'workshop',id}end
bind_hf_base.get_function_from_field=function(o,key)return function(id)opened[#opened+1]={'dialog',id}end end
objects[10].wrapper=nil;worldobjects={};db.actor=actor
function hide_hud_inventory()end
''')
view=load('netcoop_furniture_view',root/'client/netcoop_furniture_view.script')
lua.execute(r'''
netcoop_furniture_view.install()
assert(hf_obj_manager.get_data(65534).condition==1,'late replica data must not crash a light binder')
netcoop_furniture_view.state('10|lamp|1|0.750000|0\n')
local proxy=bind_hf_base.get_wrapper(10);assert(proxy and proxy.fuel==.75 and proxy:is_pickupable())
ui_furniture_light.toggle_light(10);assert(commands[#commands][4]=='hf light 0')
ui_furniture_workshop.UseWorkshop(20);assert(commands[#commands][4]=='hf open workshop')
netcoop_furniture_view.open('1|20|90|workshop');assert(#opened==0,'wait for replicated box')
local box=make_object(90,'box');function box:use(a)assert(a==actor);opened[#opened+1]={'storage',self:id()}end
netcoop_furniture_view.update();assert(opened[#opened][1]=='workshop'and opened[#opened][2]==90)
netcoop_furniture_view.open('2|20|90|storage');assert(opened[#opened][1]=='workshop','stale owner response refused')
netcoop_furniture_view.open('1|20|90|storage');assert(opened[#opened][1]=='storage')
local before=#commands;netcoop_furniture_view.install();ui_furniture_light.toggle_light(10);assert(#commands==before+1,'install must not stack wrappers')
netcoop_furniture_view.proxies('90|box\n');assert(netcoop_furniture_view.is_proxy(90))
netcoop_furniture_view.netcoop_reset_actor()
assert(not hf_obj_manager.get_data(10).is_on and not netcoop_furniture_view.is_proxy(90),'old-world ids/state must not survive actor replacement')
''')
print('PASS actual furniture creation packet types, outdoor policy, light authority/access/replay, scope recovery, workshop anchor/open and client replica hooks; no gameplay acceptance')
