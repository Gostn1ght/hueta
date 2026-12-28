"""Real workshop request dispatcher and UI acknowledgements; world/native boundaries stubbed."""
from pathlib import Path
import re,runpy
from lupa.lua51 import LuaRuntime
here=Path(__file__).resolve().parent
lua=LuaRuntime(unpack_returned_tuples=True)
source=(here/'netcoop-overlay/server/netcoop_server_compat.script').read_text(encoding='latin-1')
lua.execute('''
db={storage={[1]={}}};calls=0;replies={};mode='ok'
game={translate_string=function(s)return s end}
function printf()end
level={object_by_id=function(id)return {id=function()return id end} end}
function leaf()calls=calls+1;if mode=='throw' then error('bad native boundary') end
 if mode=='nil' then return nil end
 return mode=='ok' and '' or 'need upgrade kit' end
netcoop_workshop={craft=leaf,upgrade=leaf}
function netcoop_send_to_actor(id,channel,text)assert(id==1 and channel=='workshop_result');replies[#replies+1]=text end
''')
lua.execute(re.search(r'^function item_action\(.*?^end',source,re.M|re.S)[0])
lua.execute('''
local function run(s)return item_action(1,1,7,65535,s,'owner') end
local key='0123456789abcdef'
assert(run('ws 1 craft_recipe 6 '..key)=='')
assert(calls==1 and replies[1]=='1|craft|ok|')
assert(run('ws 1 craft_recipe 6 '..key)=='' and calls==1)
assert(run('ws 1 upgrade 0 1.1')=='workshop request changed' and calls==1)
assert(run('ws 01 upgrade 0 1.1')=='bad workshop request')
assert(run('ws 2 ws 3 upgrade 0 1.1')=='bad workshop request')
mode='throw';assert(run('ws 2 upgrade 0 1.1')=='st_netcoop_workshop_failed')
assert(calls==2 and replies[#replies]=='2|upgrade|failed|st_netcoop_workshop_failed')
assert(run('ws 2 upgrade 0 1.1')=='st_netcoop_workshop_failed' and calls==2)
mode='nil';assert(run('ws 3 upgrade 0 1.1')=='st_netcoop_workshop_failed' and calls==3)
mode='missing';assert(run('ws 4 upgrade 0 1.1')=='need upgrade kit')
''')
state=runpy.run_path(str(here/'check-netcoop-workshop.py'))
lua,g,view=state['lua'],state['g'],state['view']
lua.execute('''
callbacks.actor_on_net_destroy()
events={}
function CreateTimeEvent(_,name,_,fn)events[name]=fn end
local recipe={sec='result',tool=1,rsp='',{'part',1}}
panel={craft_allow_r=true,last_type=1,selected_index=1,recipes={{recipe}},
 info_text={SetText=function(self,t)self.text=t end},
 btn_craft={Enable=function(self,b)self.enabled=b end},UpdateUi=function(self)self.refreshes=(self.refreshes or 0)+1 end}
netcoop_workshop_view.opened_from={kind=1,id=7}
''')
panel=g.panel
g.ui_workshop.UIWorkshopCraft.Craft(panel)
command=g.actions[len(g.actions)]
serial=re.search(r' ws (\d+) ',command)[1]
before=len(g.actions);sounds=len(g.sounds)
g.ui_workshop.UIWorkshopCraft.Craft(panel)
assert len(g.actions)==before and not panel.btn_craft.enabled
g.events.reply()
assert panel.btn_craft.enabled
g.ui_workshop.UIWorkshopCraft.Craft(panel)
assert g.actions[len(g.actions)]==command,'timeout retry must reuse the same request identity'
view.on_workshop_result('999999|craft|ok|')
assert len(g.sounds)==sounds and not panel.btn_craft.enabled
view.on_workshop_result(serial+'|craft|failed|need kit')
assert len(g.sounds)==sounds and panel.btn_craft.enabled and panel.info_text.text=="need kit"
g.ui_workshop.UIWorkshopCraft.Craft(panel)
new_serial=re.search(r' ws (\d+) ',g.actions[len(g.actions)])[1]
assert new_serial!=serial
view.on_workshop_result(new_serial+'|craft|ok|')
view.on_workshop_result(new_serial+'|craft|ok|')
assert len(g.sounds)==sounds+1 and g.sounds[len(g.sounds)]=='inv_repair_kit'
g.events.refresh()
assert panel.refreshes==1
print('PASS real request cache: single execution/replay/conflict, exception/nil rejection, UI timeout same-ID retry, stale/repeated replies and confirmed sound/refresh')
