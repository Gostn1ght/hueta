"""Actual authority display adapter. Original showcase geometry API is doubled;
this verifies inventory/proxy ownership and limits, not rendered slot placement."""
from pathlib import Path
from lupa.lua51 import LuaRuntime
lua=LuaRuntime(unpack_returned_tuples=True);g=lua.globals()
lua.execute(r'''
now=0;function time_global()return now end
objects={};entities={};nextid=500;released={};broadcasts={};_G.AC_ID=999
function printf()end
function netcoop_players()return'1'end
function netcoop_broadcast(c,d)broadcasts[#broadcasts+1]={c,d}end
function alife_object(id)return entities[id]end
function alife_release(se)released[#released+1]=se.id;entities[se.id]=nil end
function alife_create_item(sec,where)
 nextid=nextid+1;local se={id=nextid,sec=sec};function se:section_name()return self.sec end
 entities[se.id]=se;return se
end
level={object_by_id=function(id)return objects[id]end}
local function make(id,sec,kind)
 local o={_id=id,sec=sec,kind=kind,items={}};objects[id]=o
 function o:id()return self._id end;function o:section()return self.sec end;function o:alive()return true end
 function o:parent()return self.holder end
 function o:iterate_inventory_box(fn)for _,item in ipairs(self.items)do fn(self,item)end end
 return o
end
make_object=make
actor=make(1,'actor');other={};db={actor=other}
rack=make(10,'rack');display=make(11,'arti');world={rack,display}
function game_objects_iter()local i=0;return function()i=i+1;return world[i]end end
rifle=make(20,'rifle','w_rifle');artifact=make(21,'artifact','i_arty');food=make(22,'food','i_food')
rifle.holder=rack;artifact.holder=display;rack.items={rifle};display.items={artifact}
entities[20]={parent_id=10};entities[21]={parent_id=11};entities[22]={parent_id=1}
ini_sys={r_string_ex=function(_,sec,key)if key=='kind'then for _,o in pairs(objects)do if o.sec==sec then return o.kind end end end end}
function IsWeapon(item)return item.kind=='w_rifle'end
weapon_reads=0;weapon_writes=0
local function get(se)assert(se.sec=='rifle','artefact parsed as weapon');weapon_reads=weapon_reads+1;return{object_flags=255}end
local function set(d,se)assert(se.sec=='rifle');weapon_writes=weapon_writes+1 end
original_get,original_set=get,set;utils_stpk={get_weapon_data=get,set_weapon_data=set}
weapon_showcase={valid_stash={rack=2,arti=1},valid_display_kind={rack={w_rifle=true},arti={i_arty=true}},weapon_displays={},weapon_display_slots={},weapon_display_sections={}}
function weapon_showcase.spawn_displayed_item(case,item,slot,sec)
 assert(db.actor==actor and _G.AC_ID==1)
 local se=weapon_showcase.alife_create_item(sec,{})
 if fail_spawn then error('injected after allocation')end
 local d=utils_stpk.get_weapon_data(se);utils_stpk.set_weapon_data(d,se)
 local ws=weapon_showcase;ws.weapon_displays[case]=ws.weapon_displays[case]or{};ws.weapon_display_slots[case]=ws.weapon_display_slots[case]or{}
 ws.weapon_display_sections[case]=ws.weapon_display_sections[case]or{};ws.weapon_displays[case][item]=se.id
 ws.weapon_display_slots[case][item]=se.id;ws.weapon_display_sections[case][item]=sec
 return se.id
end
function weapon_showcase.remove_displayed_item(item,worldid,case)alife_release(entities[worldid]);return true end
''')
source=(Path(__file__).parent/'netcoop-overlay/server/netcoop_furniture_displays.script').read_text(encoding='utf-8')
env=lua.table();lua.execute('local e,s=...;setfenv(assert(loadstring(s)),setmetatable(e,{__index=_G}))()',env,source);g.netcoop_furniture_displays=env
lua.execute(r'''
local f=netcoop_furniture_displays
assert(not f.allow_take(10,22,0,false),'wrong class refused even in an empty display')
rifle.holder=actor
assert(f.allow_take(10,20,1,false)and not f.allow_take(10,20,2,false),'CSE count fences simultaneous deposits before runtime TAKE')
assert(f.allow_take(10,20,2,true),'canonical idempotent ownership')
rifle.holder=rack
f.update()
local w=weapon_showcase;local rifle_proxy=w.weapon_displays[10][20];local arti_proxy=w.weapon_displays[11][21]
assert(rifle_proxy and arti_proxy and rifle_proxy~=arti_proxy)
assert(weapon_reads==1 and weapon_writes==1,'artefact must bypass weapon packet rewrite')
assert(f.is_proxy(rifle_proxy)and f.is_proxy(arti_proxy))
assert(not f.allow_take(1,rifle_proxy,0,false),'visible proxy must not become loot')
assert(db.actor==other and AC_ID==999 and utils_stpk.get_weapon_data==original_get and utils_stpk.set_weapon_data==original_set)
assert(entities[20].parent_id==10 and entities[21].parent_id==11,'original items stay in boxes')
local count=nextid;now=500;f.update();assert(nextid==count,'unchanged display does not spawn copies')
-- CSE already moved it out; runtime inventory still contains the item.
entities[20].parent_id=1;now=1000;f.update()
assert(not entities[rifle_proxy]and not f.is_proxy(rifle_proxy)and entities[20].parent_id==1)
-- Failure after a new proxy allocation cleans it up and restores context.
entities[20].parent_id=10;fail_spawn=true;now=1500;f.update()
assert(not entities[nextid]and db.actor==other and AC_ID==999 and utils_stpk.get_weapon_data==original_get)
fail_spawn=false
-- Removing a whole display never deletes its stored original item.
world={rack};now=2000;f.update();assert(not entities[arti_proxy]and entities[21].parent_id==11)
''')
print('PASS actual display authority: CSE slot counts, kind restrictions, proxy pickup denial, artefact packet safety, reconciliation/cleanup and scope restoration; geometry delegated to original API')
