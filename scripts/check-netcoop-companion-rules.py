"""Original freeplay predicates, evaluated for two network dialogue speakers."""
from pathlib import Path
from lupa.lua51 import LuaRuntime
root=Path(__file__).resolve().parents[1]
lua=LuaRuntime(unpack_returned_tuples=True)
lua.execute(r'''
db={};AC_ID=0;clsid={script_actor=1};game_object={friend=0,neutral=1,enemy=2}
function printf()end
owners={};netcoop_server_compat={companion_owner=function(id)return owners[id]end}
function netcoop_actor_login(id)return id==0 and '' or 'player'..id end
function get_object_squad(npc)return npc.squad end
dialogs={who_is_npc=function(a,b)return a:clsid()==clsid.script_actor and b or a end}
axr_companions={allow_simulation_squads_as_companions=true,allow_only_friends_as_companions=true,max_actor_squad_size=2,
 get_companion_count=function()return db.actor.count end}
game_achievements={has_achievement=function()return true end}
function actor(id,rank,count)
 return {_id=id,rank=rank,count=count or 0,id=function(self)return self._id end,name=function(self)return 'actor'..self._id end,
 clsid=function()return clsid.script_actor end,alive=function()return true end,character_rank=function(self)return self.rank end}
end
a=actor(10,1000,0);b=actor(20,500,2);anchor=actor(0,100000,0);db.actor=anchor
npc={_id=44,rank=500,squad={id=77},id=function(self)return self._id end,clsid=function()return 2 end,
 alive=function()return true end,character_rank=function(self)return self.rank end,
 relation=function(_,player)return player:id()==10 and game_object.friend or game_object.neutral end}
''')
def load(name,path):
    table=lua.table();lua.globals()[name]=table
    lua.execute('local env,code=...;setfenv(assert(loadstring(code)),setmetatable(env,{__index=_G}))()',table,path.read_text(encoding='utf-8'))
    return table
fixtures=root/'scripts/fixtures/freeplay-companion-rules'
load('grok_get_companions',fixtures/'rank.lua')
load('dialogs_axr_companion',fixtures/'friend.lua')
load('individually_recruitable_companions',fixtures/'capacity.lua')
load('netcoop_companion_rules',root/'scripts/netcoop-overlay/server/netcoop_companion_rules.script')
lua.execute(r'''
netcoop_companion_rules.install()
assert(grok_get_companions.is_actor_stronger(a,npc))
assert(not grok_get_companions.is_actor_stronger(b,npc),'use B rank, not stale100000 rank of the authority anchor')
assert(grok_get_companions.is_actor_stronger(npc,a),'dialogue arguments may be reversed')
assert(not grok_get_companions.is_actor_stronger(a,b),'another player is never a recruitable NPC')
a.rank=750;assert(not grok_get_companions.is_actor_stronger(a,npc),'the original strict1.5 threshold is retained')
a.rank=751;assert(grok_get_companions.is_actor_stronger(a,npc))
assert(dialogs_axr_companion.is_actor_friend(a,npc)and not dialogs_axr_companion.is_actor_friend(b,npc))
assert(individually_recruitable_companions.is_room_for_one_in_actor_squad(a,npc))
assert(not individually_recruitable_companions.is_room_for_one_in_actor_squad(b,npc),'capacity belongs to the requesting player')
assert(db.actor==anchor and AC_ID==0 and game_achievements.has_achievement('patriarch'))
b.rank=50000;assert(individually_recruitable_companions.is_room_for_one_in_actor_squad(b,npc),'original Patriarch rank unlock is per player')
owners[77]='player20';assert(not grok_get_companions.is_actor_stronger(a,npc),'a freeplay predicate never steals another owner companion')
owners[77]=nil
local before=grok_get_companions.is_actor_stronger
for i=1,100 do netcoop_companion_rules.install()end
assert(before==grok_get_companions.is_actor_stronger,'do not stack wrappers each frame')
grok_get_companions.is_actor_stronger=function()error('fixture predicate failure')end
netcoop_companion_rules.install();assert(not grok_get_companions.is_actor_stronger(a,npc))
assert(db.actor==anchor and AC_ID==0 and game_achievements.has_achievement('patriarch'))
print('PASS original freeplay recruitment: strict1.5 rank threshold, friendship, requesting-player capacity/Patriarch, reversed speakers, foreign ownership, unchanged predicates, exception-safe context and idempotent install')
''')
