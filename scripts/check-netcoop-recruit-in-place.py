"""Transfer an online squad member without cloning, releasing or replacing its items."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

lua=LuaRuntime(unpack_returned_tuples=True)
lua.execute(r'''
state={};alife_storage_manager={get_state=function()return state end};created=0;released={}
function printf()end
local function group(id)
 local g={id=id,members={}}
 function g:npc_count()local n=0;for _ in pairs(self.members)do n=n+1 end;return n end
 function g:section_name()return 'sim_stalker_squad'end
 function g:unregister_member(id)assert(self.members[id]);self.members[id]=nil;entities[id].group_id=65535 end
 function g:remove_npc(id,force)assert(not force);self:unregister_member(id)end
 function g:register_member(id)
  if self.fail then error('registration rejected')end
  assert(entities[id].group_id==65535);self.members[id]=true;entities[id].group_id=self.id
 end
 function g:refresh()end
 return g
end
function reset()
 state={};created=0;released={};groups={[1]=group(1)}
 entities={[7]={group_id=1,online=true,character_icon=function()return 'ui_fallback'end},[8]={group_id=1,online=true}}
 groups[1].members={[7]=true,[8]=true}
 npc={_name='same_npc_7',_icon='ui_original',items={101,102},id=function()return 7 end,
 name=function(self)return self._name end,character_icon=function(self)return self._icon end,
 position=function()return {}end,level_vertex_id=function()return 10 end,game_vertex_id=function()return 20 end}
end
function alife_object(id)return entities[id] or groups[id]end
function get_object_squad(npc)return groups[entities[npc:id()].group_id]end
function alife_create()created=created+1;local g=group(100+created);g.fail=fail_create_member;groups[g.id]=g;return g end
function alife_release(g)assert(g:npc_count()==0);released[#released+1]=g.id;groups[g.id]=nil end
reset()
''')
code=(Path(__file__).parent/'netcoop-overlay/server/netcoop_recruit_in_place.script').read_text(encoding='utf-8')
lua.execute(code)
lua.execute(r'''
local original=npc;local inventory=npc.items
assert(split(npc)==7 and rawequal(npc,original) and rawequal(npc.items,inventory))
assert(created==1 and #released==0 and entities[7].group_id==101 and groups[1].members[8] and not groups[1].members[7])
assert(groups[101].members[7] and #npc.items==2 and npc.items[1]==101)
npc._icon='';assert(icon(npc)=='ui_original','preserve original portrait across companion setup')
npc._name='different_npc_7';assert(icon(npc)=='ui_fallback','do not reuse a prior identity portrait')
assert(split(npc)==7 and created==1,'one-member squad needs no replacement')
reset();fail_create_member=true
assert(split(npc)==nil and entities[7].group_id==1 and groups[1].members[7] and #released==1)
assert(#npc.items==2 and npc.items[2]==102)
reset();fail_create_member=false;entities[7].online=false
assert(split(npc)==nil and created==0 and #released==0)
''')
print('PASS in-place NPC identity/inventory, one-member path, original portrait, ID reuse guard and failed-transfer rollback')
