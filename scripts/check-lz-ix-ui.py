from pathlib import Path
from lupa.lua51 import LuaRuntime
root=Path(__file__).parent/'netcoop-overlay/client'
lua=LuaRuntime()
lua.execute('''
function netcoop_pure_client() return true end
function RegisterScriptCallback() end
function time_global() return 100 end
function netcoop_command(x) sent=x end
game={translate_string=function(s) return s end}
function vector2() return {set=function(self,x,y) return {x=x,y=y} end} end
Frect=vector2
pda_dynamic_tabs={}
pda={set_active_subdialog=function(x) return x end}
ui_events={BUTTON_CLICKED=1}
function noop() end
function widget()
 return {
 Show=function(self,b) self.visible=b end, Enable=function(self,b) self.enabled=b end,
 GetText=function(self) return self.text end,Register=noop,AddCallback=function(self,key,event,fn) self[key]=fn end,
 TextControl=function(self) return self end, SetText=function(self,x) self.text=x end,
 SetWndSize=function(self,v) self.size=v end,SetWndPos=function(self,v) self.pos=v end,
 SetTextureRect=noop,InitTexture=noop,SetAutoDelete=noop,AttachChild=noop,DetachChild=noop,SetWndRect=noop}
end
function CScriptXmlInit() return {ParseFile=noop,InitEditBox=widget,InitStatic=widget,Init3tButton=widget} end
CUIScriptWnd=widget
function class(s)
 return function(base)
  _G[s]=setmetatable({},{__call=function(cls)
    local obj=setmetatable(widget(),{__index=cls})
    obj:__init()
    return obj
  end})
 end
end
netcoop_pdanet_client=setmetatable({},{__index=_G})
''')
lua.execute('setfenv(assert(loadstring(...)),netcoop_pdanet_client)()', (root/'netcoop_pdanet_client.script').read_text('utf8'))
lua.execute((root/'netcoop_pdanet_ui.script').read_text('latin-1').replace(' super()',''))
lua.execute('''
local n=netcoop_pdanet_client
local w=widget()
local v={stage=0,steps=4,dial=42,base=355,shift=-7,freq={340,344,348,352},misses=0,hack_left=5000,at=100}
n.dial_panel(w,v)
for i=1,4 do
 w['ix_freq_'..i]()
 assert(sent=='pdanet tune 42 '..i)
end
v.stage=4
n.dial_panel(w,v)
assert(not w.ix_receiver.keys[1].enabled)
n.dial_panel(w,nil)
for _,z in ipairs(w.ix_receiver.all) do assert(not z.visible) end
pdanet_chats=widget
pdanet_contacts=widget
pdanet_general=widget
pdanet_storage=widget
pdanet_notes=widget
netcoop_pdanet_voice={dictaphone_window=widget}
netcoop_pdanet_photo={gallery_window=widget,photo_window=widget}
ui_pda_contacts_tab={get_ui=widget}
ui_pda_taskboard_tab={get_ui=widget}
on_game_start()
local wnd=pda.set_active_subdialog("eptNetwork")
assert(#wnd.section_buttons==10)
local right=0
for i,b in ipairs(wnd.section_buttons) do
 assert(b.pos.x>=right)
 right=b.pos.x+b.size.x
 assert(right<=792 and b.pos.y>=94 and b.pos.y+b.size.y<=131)
 wnd.nav["b"..i]()
 assert(wnd.selected==i and not b.enabled)
 for k,page in pairs(wnd.pages) do assert(page.visible==(i==k)) end
end
assert(pda.set_active_subdialog("eptTasks")=="eptTasks")
''')
print('PASS 10 native navigation callbacks, original task route, 4 tuning inputs, hide and finish (mock widgets)')

lua.execute('''
CUIScriptWnd=setmetatable({Update=noop},{__call=widget})
netcoop_faction_ui=setmetatable({is_shown=function() return false end,leader=function() return false end},{__index=function() return noop end})
local n=netcoop_pdanet_client
local w=pda.set_active_subdialog("eptNetwork")
n.locked=true
n.slot_device={uid="mock",level=2,serial="1234",at=100,remaining=3,attempt_limit=3}
w:Update()
local g=w.gate
assert(g.visible and g.edit.enabled and not w.nav.visible)
for _,page in pairs(w.pages) do assert(not page.visible and not page.enabled) end
sent=nil
g.b1()
assert(not sent)
g.edit:SetText("sample")
g.b1()
assert(sent=="pdanet unlock sample" and g.edit:GetText()=="")
n.slot_device.hold_ms=30000
w:Update()
assert(not g.edit.enabled and not g.submit.enabled)
time_global=function() return 30101 end
w:Update()
assert(g.edit.enabled and g.submit.enabled)
n.locked=false
n.foreign=true
n.slot_device.lock=false
w:Update()
assert(not g.edit.visible and not g.submit.visible and g.tool.visible)
n.slot_device.lock=true
w:Update()
assert(g.edit.visible and g.submit.visible)
g.b2()
assert(sent=="pdanet hack")
local d=n.slot_device
d.dial,d.hack_left,d.at,d.stage,d.steps,d.freq=8,40000,30101,0,4,{11,12,13,14}
w:Update()
assert(g.ix_receiver.keys[1].visible and not g.edit.visible)
g.b2()
assert(sent=="pdanet hack_stop")
n.foreign=false
w:Update()
assert(not g.visible and w.nav.visible and w.pages[w.selected].visible)
-- First-open password setup for own unprotected PDA
n.locked=false
n.has_lock=false
n.slot_device={uid="own1",own=true,level=1,serial="9999",at=30101}
w:Update()
assert(not g.visible)
n.state_ready_uid="own1"
w:Update()
assert(g.visible and g.setup_mode and g.edit.enabled and g.submit.visible and not g.tool.visible)
sent=nil
g.edit:SetText("ab")
g.b1()
assert(not sent)
g.edit:SetText("stalker99")
g.b1()
assert(sent=="pdanet lockset |stalker99" and g.edit:GetText()=="")
-- Unlocked with password, then auto-locks after 10 minutes (600000 ms) of inactivity
n.has_lock=true
n.slot_device.lock=true
n.touch_activity()
w:Update()
assert(not g.visible and not n.locked)
sent=nil
time_global=function() return 630102 end
w:Update()
assert(n.locked and n.idle_locked and g.visible and sent=="pdanet lock")
''')
print('PASS password UI, empty input, masked field clearing, lock timer, foreign device, receiver, navigation restore, first-open setup and 10-min auto-lock')
