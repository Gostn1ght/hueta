"""Lua5.1 production corpse prompt/input and per-player original DRX aura."""
from pathlib import Path
from lupa.lua51 import LuaRuntime
import xml.etree.ElementTree as ET
root=Path(__file__).resolve().parents[1]
ui=(root/'scripts/netcoop-overlay/client/ui_hud_dotmarks.script').read_text(encoding='utf-8-sig')
drx=(root/'scripts/netcoop-overlay/server/drx_da_main.script').read_bytes().decode('latin-1')
lua=LuaRuntime(unpack_returned_tuples=True)
lua.compile(ui);lua.compile(drx)
lua.execute(r'''
client=true;network=true;blocked=false;shift=true;sent=0;target=10
cfg={watch_use=false};use_dik=42;key_bindings={kUSE=1};db={actor={old=true}};AC_ID=99
function netcoop_pure_client()return client end
function netcoop_enabled()return network end
function input_killswitch()return blocked end
function get_current_target()return target end
function bind_to_dik()return 42 end
function gts(s)return s end
function IsStalker(o)return o.kind=='npc' end
function IsMonster(o)return o.kind=='mutant' end
function netcoop_corpse_drag_press(id)if shift and id==10 then sent=sent+1;return true end;return false end
''')
lua.execute(ui[ui.index('function netcoop_drag_prompt('):ui.index('function setup_sec_interact_prompt(')])
lua.execute(ui[ui.index('function on_before_key_press('):ui.index('function trigger_fddar_scavenger_effect(')])
lua.execute(r'''
local dead={kind='npc',alive=function()return false end};local args={mode=2,long=true}
assert(netcoop_drag_prompt(args,dead));assert(args.mode==0 and args.long==false and args.key==42 and args.netcoop_drag)
local f={ret_value=true};on_before_key_press(42,1,nil,f);assert(not f.ret_value and sent==1)
blocked=true;on_before_key_press(42,1,nil,f);assert(sent==1);blocked=false
shift=false;f={ret_value=true};on_before_key_press(42,1,nil,f);assert(f.ret_value and sent==1);shift=true
client=false;assert(not netcoop_drag_prompt({},dead));client=true
assert(not netcoop_drag_prompt({},{kind='npc',alive=function()return true end}))
assert(not netcoop_drag_prompt({},{kind='box',alive=function()return false end}))
clsid={script_actor=7};assert(netcoop_drag_prompt({},{kind='player',clsid=function()return 7 end,alive=function()return false end}))
''')
lua.execute(r'''
client=false;clock=100;ready={[1]=true,[2]=true,[3]=true};actors={};calls={};settings={electric_field_modifier=1}
function time_global()return clock end
function printf()end
og_printf=printf
function netcoop_players()return '1 2 3 4 1' end
function netcoop_actor_ready(id)return ready[id] or false end
function pos(x,y,z)return {x=x,y=y,z=z,distance_to_sqr=function(a,b)return (a.x-b.x)^2+(a.y-b.y)^2+(a.z-b.z)^2 end}end
function vector()return {set=function(self,x,y,z)return pos(x,y,z)end}end
function make_actor(id,x)
 return {health=1,id=function()return id end,alive=function()return true end,position=function()return pos(x,0,0)end,
 item_in_slot=function()return nil end,iterate_belt=function()end,
 change_health=function(self,delta)assert(db.actor==self and AC_ID==id);self.health=self.health+delta;calls[id]=(calls[id]or 0)+1 end}
end
for i=1,4 do actors[i]=make_actor(i,i==3 and 100 or 0)end
level={object_by_id=function(id)return actors[id]end}
level_environment={is_actor_immune=function()return immune or false end}
function netcoop_admin_god_enabled(id)return immune or (personal_god==id) or false end
function load_var()return false end
function character_community()return 'actor_stalker' end
game_achievements={has_achievement=function()return false end}
HitTypeID={Shock=1};utils_obj={safe_bone_pos=function(a)return a:position()end}
function ray_main()return nil end
anomaly={section='zone_mine_electric',radius_sqr=16,object={position=function()return pos(0,0,0)end}}
''')
start=drx.index('function netcoop_aura_immune(');end=drx.index('anomalies_near_actor_functions =',start)
lua.execute(drx[start:end])
start=drx.index('zone_mine_electric = function(anomaly, actor,')
end=drx.index('zone_mine_electric_weak = function(',start)
lua.execute('anomalies_near_actor_functions={'+drx[start:end]+'}')
start=drx.index('function netcoop_electric_behaviour(');end=drx.index('bind_anomaly_field_update =',start)
lua.execute(drx[start:end])
lua.execute(r'''
local old=db.actor;assert(netcoop_electric_behaviour(anomaly));assert(db.actor==old and AC_ID==99)
assert(math.abs(actors[1].health-.9985)<1e-8 and math.abs(actors[2].health-.9985)<1e-8)
assert(actors[3].health==1 and actors[4].health==1 and calls[1]==1 and calls[2]==1)
immune=true;netcoop_electric_behaviour(anomaly);assert(calls[1]==1 and calls[2]==1);immune=false
personal_god=1;netcoop_electric_behaviour(anomaly);assert(calls[1]==1 and calls[2]==2);personal_god=nil
actors[1].change_health=function()error('broken actor1')end
netcoop_electric_behaviour(anomaly);assert(calls[2]==3 and db.actor==old and AC_ID==99)
client=true;assert(not netcoop_electric_behaviour(anomaly));client=false
network=false;assert(not netcoop_electric_behaviour(anomaly));network=true
anomaly.section='zone_mine_point';assert(not netcoop_electric_behaviour(anomaly)) -- charging anomaly is not invented shock damage
''')
for lang in ('rus','eng'):
    p=root/'scripts/netcoop-overlay/client/configs/text'/lang/'st_netcoop.xml'
    tree=ET.parse(p);assert len(tree.findall(".//string[@id='st_netcoop_corpse_drag']"))==1
print('PASS actual Lua5.1 B17: corpse single-press hint, UI/input gates, two independent admitted players, aura parity formula, readiness/range/god/error isolation; no dedicated rendering')
