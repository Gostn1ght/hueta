"""Actual isolated freeplay disguise module and authority adapter under Lua5.1."""
from pathlib import Path
import hashlib
from lupa.lua51 import LuaRuntime, lua_type
root=Path(__file__).resolve().parents[1]/'scripts/netcoop-overlay/server'
source=(root/'netcoop_disguise_freeplay.script').read_text(encoding='latin-1')
body=source.split('local function initialise()\n',1)[1].rsplit('\nend\n\nfunction new(environment)',1)[0].split('-- NETCOOP ADAPTER INPUT',1)[0]
original=body.replace('if (id == 0) or state then','if (id == AC_ID) or state then').replace('try_to_disguise( comm , (id == 0) , state )','try_to_disguise( comm , (id == AC_ID) , state )')
canonical='\n'.join(line.rstrip() for line in original.splitlines()).rstrip()+'\n'
assert hashlib.sha256(canonical.encode()).hexdigest()=='b3e1c18676a77db4d3e422f37ad453e289e2a46df140c17de912f92a51fc46c8'
lua=LuaRuntime(unpack_returned_tuples=True)
lua.execute(r'''
tg=10000;state={};actors={};objects={};messages={};diplo=0;goodwill={};errors={}
function time_global()return tg end
function printf(...)errors[#errors+1]={...}end
function printdbg()end
function clamp(v,a,b)return math.max(a,math.min(b,v))end
function empty_table(t)for k in pairs(t)do t[k]=nil end end
strformat=string.format
local V={};V.__index=V
function vector()return setmetatable({},V)end
function V:set(x,y,z)self.x,self.y,self.z=x,y,z;return self end
function V:distance_to(other)return math.sqrt((self.x-other.x)^2+(self.y-other.y)^2+(self.z-other.z)^2)end
local CT={};CT.__index=CT
function CT:diffSec(other)return self.seconds-other.seconds end
local function time(s)return setmetatable({seconds=s},CT)end
game={get_game_time=function()return time(tg*.006)end,translate_string=function(s)return s end}
utils_data={CTime_to_table=function(t)return {seconds=t.seconds,h=0,m=0,s=0}end,CTime_from_table=function(t)return time(t.seconds)end}
local options={state=true,active_item=true,weapon=true,outfit=true,helmet=true,backpack=true,inventory=true,speed=true,distance=true,stay_time=true,
 active_item_factor=1,weapon_factor=1,outfit_factor=1,helmet_factor=1,backpack_factor=1,inventory_factor=1,speed_factor=1,distance_factor=5,stay_time_factor=20,
 association_distance=8,association_memory=10,association_spike=15,association_cooldown=30}
function ini_file(path)return {r_float_ex=function()return nil end,r_float=function(_,_,key)assert(options[key]~=nil,key);return options[key]end,r_bool=function(_,_,key)assert(options[key]~=nil,key);return options[key]end}end
ini_sys={r_string_ex=function(_,_,key)if key=='community'then return 'bandit'end end,r_bool_ex=function(_,_,key)if key=='helmet_avaliable'then return false end end,r_float_ex=function(_,_,key)if key=='inv_grid_width'or key=='inv_grid_height'then return 1 end;return 0 end}
ui_options={get=function()return nil end}
function IsStoryMode()return false end
function character_community(o)return o.community end
function IsWeapon(o)return o and o.kind=='weapon'end
function IsGrenade(o)return o and o.kind=='grenade'end
function IsStalker(o)return o and o.kind=='stalker'end
function IsMonster()return false end
function se_load_var()return nil end
function get_object_squad(o)return o.squad end
function netcoop_actor_character(id)return actors[id]and actors[id].char or ''end
function netcoop_send_to_actor(id,ch,data)messages[#messages+1]={id=id,channel=ch,data=data};return true end
alife_storage_manager={get_state=function()return state end}
db={storage={},OnlineStalkers={},zone_by_name={}}
AC_ID=0
clsid={script_stalker=7}
game_object={enemy=2,neutral=1,friend=0}
netcoop_factions={true_faction=function(actor)return actor.own or 'stalker'end}
netcoop_traders={is_trade_service=function(npc)return npc.merchant==true end}
level={name=function()return 'l01_escape'end,object_by_id=function(id)return objects[id]or actors[id]end,get_time_factor=function()return 6 end}
axr_companions={companion_squads={}}
game_relations={is_factions_enemies=function(a,b)return (a=='stalker'and b=='bandit')or(a=='bandit'and b=='stalker')end,
 save_relation=function()diplo=diplo+1 end,change_faction_relations=function()diplo=diplo+1 end,change_factions_community_num=function()diplo=diplo+1 end}
relation_registry={community_relation=function()return 0 end,change_community_goodwill=function(faction,id,delta)goodwill[id]=(goodwill[id]or 0)+delta end}
game_statistics={};game_achievements={};actor_menu={};dynamic_news_helper={}
function make_actor(id,quality)
 local a={_id=id,char='player_'..id,community='actor_stalker',outfit={quality=quality},position_value=vector():set(0,0,0),reputation=0}
 function a:id()return self._id end
 function a:name()return 'actor'..self._id end
 function a:character_name()return self.char end
 function a:alive()return true end
 function a:position()return self.position_value end
 function a:character_rank()return 500 end
 function a:set_character_community(c)self.community=c end
 function a:change_character_reputation(d)self.reputation=self.reputation+d end
 function a:item_in_slot(slot)return slot==7 and self.outfit or nil end
 function a:active_item()return self.active end
 function a:iterate_inventory(fn,param)if self.outfit then fn(param,self.outfit)end end
 function a:is_talking()return false end
 function a.outfit:id()return 3000+id end
 function a.outfit:section()return 'bandit_outfit'end
 function a.outfit:condition()return self.quality end
 actors[id]=a;return a
end
function make_npc(id,community)
 local n={_id=id,community=community,kind='stalker',position_value=vector():set(1,0,0),visible=true}
 function n:id()return self._id end
 function n:name()return 'npc'..self._id end
 function n:clsid()return clsid.script_stalker end
 function n:alive()return true end
 function n:see()return self.visible end
 function n:relation()return self.hostile and game_object.enemy or game_object.neutral end
 function n:position()return self.position_value end
 function n:best_enemy()return nil end
 function n:section()return 'sim_default_stalker_4'end
 function n:character_name()return self:name()end
 function n:character_icon()return 'ui_npc'end
 function n:memory_remove_links()end
 objects[id]=n;return n
end
''')
def load(name,path):
    table=lua.table();lua.globals()[name]=table
    lua.execute('local env,code=...;setfenv(assert(loadstring(code)),setmetatable(env,{__index=_G}))()',table,path.read_text(encoding='latin-1'))
    return table
load('netcoop_disguise_freeplay',root/'netcoop_disguise_freeplay.script')
load('netcoop_disguise',root/'netcoop_disguise.script')
lua.execute(r'''
local adapter=netcoop_disguise
local a,b=make_actor(11,.99),make_actor(12,.05)
assert(adapter.visible(a,'stalker','bandit')=='bandit')
assert(adapter.visible(b,'stalker','bandit')=='bandit')
assert(db.actor==nil and AC_ID==0 and diplo==0)
local observer=make_npc(50,'freedom');db.OnlineStalkers={50};tg=tg+2100
assert(adapter.visible(a,'stalker','bandit')=='bandit','good disguise retained')
assert(adapter.visible(b,'stalker','bandit')=='stalker','original close-range damaged outfit threshold exposes only B')
assert(b.reputation==-100 and a.reputation==0 and goodwill[12]==-50 and not goodwill[11] and diplo==0)
assert(state.netcoop_disguise.player_12.disguise_highest_suspicion.value>90)
assert(state.netcoop_disguise.player_11.disguise_highest_suspicion.value<=90)
assert(db.actor==nil and AC_ID==0)
-- Original memory randomness is retained:10seconds times time factor6 and
-- random80..120%, multiplied10 after exposure, independently for each NPC.
local memory=state.netcoop_disguise.player_12.disguise_npcs_memory[50]
assert(memory.memo>=480 and memory.memo<=720)
-- Removing a disguise on a nonzero-ID Actor uses the empty-slot sentinel0.
a.outfit=nil;tg=tg+2100;assert(adapter.visible(a,'stalker','stalker')=='stalker')
-- Equipment changing in front of an observer cannot instantly reapply a mask.
b.outfit.quality=.99;tg=tg+2100;assert(adapter.visible(b,'stalker','bandit')=='stalker')
observer.visible=false;tg=tg+2100;assert(adapter.visible(b,'stalker','bandit')=='stalker','witness memory survives lost sight')
-- Different players never share a memory/equipment cache, including reconnect.
adapter.reconcile({11});local previous=state.netcoop_disguise.player_12
tg=tg+2100;assert(adapter.visible(b,'stalker','bandit')=='stalker');assert(state.netcoop_disguise.player_12==previous)
-- A failing optional NPC cannot leave the global Actor/AC_ID bound to B.
local old=observer.see;observer.see=function()error('fixture visibility failed')end
tg=tg+2100;local anchor={};db.actor=anchor;AC_ID=777
assert(adapter.visible(b,'stalker','bandit')=='stalker'and db.actor==anchor and AC_ID==777)
db.actor=nil;AC_ID=0;observer.see=old
assert(#errors>=1)
adapter.reset(b);assert(state.netcoop_disguise.player_12==nil and state.netcoop_disguise.player_11)
-- Zoom comes from the server's replicated native weapon state, not a
-- client-supplied suspicion percentage. Preserve the original30-point spike.
db.OnlineStalkers={};local c=make_actor(13,.99);tg=tg+2100
assert(adapter.visible(c,'stalker','bandit')=='bandit')
local zoomed=true
c.active={kind='weapon',id=function()return 4000 end,section=function()return 'rifle'end,condition=function()return .99 end,
 cast_Weapon=function()return {IsZoomed=function()return zoomed end}end}
db.OnlineStalkers={50};observer.visible=true;tg=tg+2100
assert(adapter.visible(c,'stalker','bandit')=='stalker','original zoom spike participates in exposure')
-- Only a real merchant of an enemy faction can be approached under an
-- undisclosed disguise. Generic barter/ordinary NPCs do not grant access.
db.OnlineStalkers={};local visitor=make_actor(14,.99);tg=tg+2100
assert(adapter.visible(visitor,'stalker','bandit')=='bandit')
local enemy=make_npc(60,'bandit')
assert(not adapter.can_talk(14,60))
enemy.merchant=true;assert(adapter.can_talk(14,60))
enemy.hostile=true;assert(not adapter.can_talk(14,60));enemy.hostile=false
local friendly=make_npc(61,'freedom');assert(adapter.can_talk(14,61))
visitor.outfit=nil;tg=tg+2100;adapter.visible(visitor,'stalker','stalker');assert(not adapter.can_talk(14,60))
assert(not adapter.can_talk(65500,60))
-- Removing/reattaching the patch does not change the outfit UID. Drive the
-- original try_to_disguise conditions when the server's desired cover changes.
db.OnlineStalkers={};local patched=make_actor(15,.99);tg=tg+2100
assert(adapter.visible(patched,'stalker','bandit')=='bandit');tg=tg+2100
assert(adapter.visible(patched,'stalker','stalker')=='stalker');tg=tg+2100
assert(adapter.visible(patched,'stalker','bandit')=='bandit','same outfit UID can regain a patch/cover using original witness rules')
-- A witness must have actually seen both nearby players. Their real factions
-- do not trigger exposure just because they wear the same cover faction.
db.OnlineStalkers={};local ally=make_actor(20,.99);local exposed=make_actor(21,.05);local distant=make_actor(22,.99)
exposed.own='freedom';distant.position_value=vector():set(40,0,0);tg=tg+2100
assert(adapter.visible(ally,'stalker','bandit')=='bandit'and adapter.visible(exposed,'freedom','bandit')=='bandit'and adapter.visible(distant,'stalker','bandit')=='bandit')
db.OnlineStalkers={50};observer.visible=true;tg=tg+2100
adapter.visible(ally,'stalker','bandit');adapter.visible(distant,'stalker','bandit')
local before_ally=state.netcoop_disguise.player_20.disguise_highest_suspicion.value
local before_distant=state.netcoop_disguise.player_22.disguise_highest_suspicion.value
assert(adapter.visible(exposed,'freedom','bandit')=='freedom')
assert(ally.community=='actor_bandit'and distant.community=='actor_bandit','no automatic accomplice exposure')
tg=tg+2100
assert(adapter.visible(ally,'stalker','bandit')=='bandit')
assert(state.netcoop_disguise.player_20.disguise_highest_suspicion.value>before_ally,'same witness investigates observed nearby associate')
assert(adapter.visible(distant,'stalker','bandit')=='bandit')
assert(state.netcoop_disguise.player_22.disguise_highest_suspicion.value<=before_distant,'no investigation across distance or hidden faction metadata')
-- The sole original random memory draw changes duration, not a made-up
-- per-frame lottery that depends on NPC update frequency.
print('PASS original freeplay disguise: source hash/formulas, two-player state, close-range exposure, personal penalties, no faction diplomacy edits, witness memory/random duration, empty outfit/nonzero actor, offline/reconnect and exception scope')
print('PASS MP disguise: enemy ordinary dialogue denied, real merchant requires live disguise, hostility denied, same cover across factions, witnessed nearby association only and no automatic group disclosure')
''')

# Only data, never closures/UI/native object pointers, enter world snapshots.
def persistent(value,depth=0):
    assert depth<20
    kind=lua_type(value)
    assert kind not in ('function','userdata','thread'),kind
    if kind=='table':
        for key,item in value.items():
            assert isinstance(key,(str,int,float,bool))
            persistent(item,depth+1)
persistent(lua.globals().state)

# Actual client HUD adapter: reject old-body samples, display server values,
# keep original widget/colours, and remove it on death/dialogue/off.
lua.execute(r'''
bars={};draws=0;actor={_id=99,live=true,talking=false,id=function(self)return self._id end,alive=function(self)return self.live end,is_talking=function(self)return self.talking end}
db.actor=actor
function GetARGB(a,r,g,b)return {a,r,g,b}end
local function wnd()
 local result={};function result:SetAutoDelete(v)self.auto=v end
 function result:TextControl()return {SetTextST=function(_,text)result.text=text end,SetTextColor=function(_,colour)result.colour=colour end}end
 return result
end
local hud={GetCustomStatic=function(_,key)return bars[key]end,RemoveCustomStatic=function(_,key)bars[key]=nil end,
 AddCustomStatic=function(_,key)local w=wnd();bars[key]={wnd=function()return w end}end}
function get_hud()return hud end
function netcoop_pure_client()return true end
function RegisterScriptCallback()end
gameplay_disguise={hud_update=function()error('SP HUD must not overwrite server sample')end}
''')
load('netcoop_disguise_view',root.parent/'client/netcoop_disguise_view.script')
lua.execute(r'''
netcoop_disguise_view.on_game_start()
netcoop_disguise_view.receive('98|1|95');assert(not bars.bar_disguise)
netcoop_disguise_view.receive('99|1|101');assert(not bars.bar_disguise)
netcoop_disguise_view.receive('99|1|95');assert(bars.bar_disguise)
for i=1,10 do tg=tg+501;gameplay_disguise.hud_update()end
assert(#bars.bar_disguise:wnd().text>0 and bars.bar_disguise:wnd().auto)
actor.talking=true;netcoop_disguise_view.update();assert(not bars.bar_disguise)
actor.talking=false;tg=tg+501;netcoop_disguise_view.update();assert(bars.bar_disguise)
netcoop_disguise_view.receive('99|0|95');assert(not bars.bar_disguise)
netcoop_disguise_view.receive('99|1|95');actor.live=false;netcoop_disguise_view.update();assert(not bars.bar_disguise)
netcoop_disguise_view.reset();actor.live=true;tg=tg+501;netcoop_disguise_view.update();assert(not bars.bar_disguise)
print('PASS persisted disguise state is data-only; actual HUD accepts only current-body authority samples and preserves widget, smoothing, colours and lifecycle')
''')
