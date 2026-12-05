"""Actual Lua media adapters. Filesystem/audio/UI/transport are boundary doubles."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

root=Path(__file__).resolve().parent/'netcoop-overlay'
lua=LuaRuntime(unpack_returned_tuples=True);g=lua.globals()
def load(name,path):
    table=lua.table()
    lua.execute('local e,s=...;setfenv(assert(loadstring(s)),setmetatable(e,{__index=_G}))()',table,path.read_text(encoding='utf-8'))
    g[name]=table

lua.execute(r'''
now=100;function time_global()return now end
states={};objects={};messages={};commands={}
function ini_file_ex(path)
 local piano=path:find('instruments',1,true)
 return{get_sections=function()return piano and{'instrument_piano'}or{'channel_zone','channel_chpr'}end,r_string_ex=function(_,section,key)
  if piano then if key=='C1'then return'interface\\keyboard\\piano\\notes-00'end;return end
  if key=='frequency'then return section=='channel_zone'and'93.7'or'101.4'end
  local index=section=='channel_zone'and'1'or'2'
  if key=='track_001'then return'radio\\_channel_'..index..'\\first, 2'end
  if key=='track_002'then return'radio\\_channel_'..index..'\\second, 3'end
 end}
end
hf_obj_manager={get_data=function(id)return states[id]end,update_data=function(id,d)states[id]=states[id]or{};for k,v in pairs(d)do states[id][k]=v end end}
netcoop_furniture={kind=function(sec)return sec end}
netcoop_furniture_view={kind=function(o)return o and o:section()end}
function netcoop_players()return'1'end
world={};function game_objects_iter()local i=0;return function()i=i+1;return world[i]end end
function make(id,sec,gap)
 local o={id=function()return id end,section=function()return sec end,parent=function()end,
  position=function()return{distance_to=function()return gap or 0 end}end,alive=function()return true end}
 objects[id]=o;return o
end
level={object_by_id=function(id)return objects[id]end}
function netcoop_broadcast(ch,data)messages[#messages+1]={ch,data}end
function netcoop_send_to_actor(id,ch,data)messages[#messages+1]={ch,data,id}end
function netcoop_item_action(k,id,target,action)assert(k==2 and target==65535);commands[#commands+1]={id,action}end
actor=make(1,'actor');piano=make(2,'piano');radio=make(3,'radio');db={actor=actor}
''')
load('netcoop_furniture_media',root/'server/netcoop_furniture_media.script')
lua.execute(r'''
local m=netcoop_furniture_media
assert(m.action(actor,piano,'hf open radio')~='')
assert(m.action(actor,piano,'hf open piano')==''and messages[#messages][3]==1)
assert(m.action(actor,piano,'hf piano 1 interface\\keyboard\\piano\\notes-00')=='')
assert(messages[#messages][1]=='hf_note')
assert(m.action(actor,piano,'hf piano 1 interface\\arbitrary')~='')
assert(m.action(actor,radio,'hf piano 1 interface\\keyboard\\piano\\notes-00')~='')
assert(m.action(actor,piano,'hf piano 999 interface\\keyboard\\piano\\notes-00')~='')
for i=1,63 do assert(m.action(actor,piano,'hf piano 1 interface\\keyboard\\piano\\notes-00')=='')end
assert(m.action(actor,piano,'hf piano 1 interface\\keyboard\\piano\\notes-00')~='')
now=1100;assert(m.action(actor,piano,'hf piano 1 interface\\keyboard\\piano\\notes-00')=='')
assert(m.action(actor,radio,'hf radio power 1')=='');local d=states[3].radio;local serial=d.serial
assert(d.on and d.channel=='channel_zone'and d.track==1)
assert(m.action(actor,radio,'hf radio power 1')==''and d.serial==serial,'repeated desired state cannot restart a track')
assert(m.action(actor,radio,'hf radio volume 0.70')==''and d.volume==.7 and d.serial==serial)
assert(m.action(actor,radio,'hf radio channel channel_chpr')==''and d.channel=='channel_chpr'and d.serial==serial+1)
assert(m.action(actor,radio,'hf radio channel 99')~='')
assert(m.action(actor,radio,'hf radio volume 2')~='')
world={radio};now=3100;m.update();assert(d.track==2 and messages[#messages][2]:find('second',1,true))
now=6100;m.update();assert(d.track==1)
assert(m.action(actor,radio,'hf radio power 0')==''and not d.on)
now=11100;m.update();assert(d.track==1,'stopped radio must not advance')
''')
lua.execute(r'''
sounds={};sound_object=setmetatable({s3d=0},{__call=function(_,path)
 local s={path=path,active=false,stop=function(self)self.active=false end,playing=function(self)return self.active end,
  play_at_pos=function(self,o,pos,delay,flags)assert(delay==0 and flags==0);self.active=true;self.owner=o:id()end}
 sounds[#sounds+1]=s;return s
end})
function netcoop_pure_client()return true end
function RegisterScriptCallback()end
function RemoveTimeEvent()end
opened={};ui_furniture_piano={start_dialog=function(id)opened[#opened+1]={'piano',id}end,UIFurniturePiano={}}
placeable_radio={start_radio_dialog=function(id)opened[#opened+1]={'radio',id}end,UIFurnitureRadio={}}
local radio_frequencies={'101.4','93.7'}
placeable_radio.UIFurnitureRadio.OnSelectChannel=function(index)return radio_frequencies[index]end
-- Original UI closure boundary: names/table identity mirror PlaySound's captured state.
local playing_piano_id=2;local note2i={C1=1};local notes={'C1'};local note2snd={C1='interface\\keyboard\\piano\\notes-00'};local volume=.8;local transpose=0
ui_furniture_piano.PlaySound=function(note)
 return playing_piano_id,notes[note2i[note]+transpose],note2snd,volume
end
''')
load('netcoop_furniture_media_view',root/'client/netcoop_furniture_media_view.script')
lua.execute(r'''
local v=netcoop_furniture_media_view;v.install();v.install()
ui_furniture_piano.start_dialog(2);assert(commands[#commands][2]=='hf open piano'and #opened==0)
v.open('9|2|piano|piano');assert(#opened==0)
v.open('1|2|piano|piano');assert(opened[1][1]=='piano'and opened[1][2]==2)
ui_furniture_piano.PlaySound('C1');assert(commands[#commands][2]=='hf piano 0.80 interface\\keyboard\\piano\\notes-00')
local count=#commands;ui_furniture_piano.PlaySound('invalid');assert(#commands==count)
assert(v.radio(3,'power',1)and commands[#commands][2]=='hf radio power 1');assert(not v.radio(2,'power',1))
assert(v.radio(3,'channel',1)and commands[#commands][2]=='hf radio channel channel_chpr','UI ordering must map to stable channel keys')
assert(not v.radio(3,'channel',999))
v.note('2|piano|1.0|interface\\keyboard\\piano\\notes-00');assert(#sounds==1 and sounds[1].owner==2)
v.note('2|piano|1.0|arbitrary\\sound');assert(#sounds==1)
v.receive('3|radio|1|channel_zone|0.5|1|radio\\_channel_1\\first');v.update();assert(#sounds==2 and sounds[2].active)
now=now+250;v.receive('3|radio|1|channel_zone|0.7|1|radio\\_channel_1\\first');v.update()
assert(#sounds==2 and sounds[2].volume==.7,'repeated state/volume change cannot restart audio')
v.receive('3|radio|1|channel_zone|0.7|2|radio\\_channel_1\\second');now=now+250;v.update()
assert(not sounds[2].active and #sounds==3 and sounds[3].active)
v.receive('3|radio|0|channel_zone|0.7|3|radio\\_channel_1\\second');now=now+250;v.update();assert(not sounds[3].active)
v.receive('3|radio|1|channel_zone|0.7|4|radio\\_channel_1\\second');now=now+250;v.update();assert(sounds[#sounds].active)
now=now+10001;v.update();assert(not sounds[#sounds].active and not v.radio_state(3))
objects[2]=nil;now=now+250;v.update();assert(not sounds[1].active,'deleted piano must not leave notes playing')
v.netcoop_reset_actor();assert(not sounds[1].active)
''')
print('PASS actual furniture media: note whitelist/rate, type checks, original UI closure routing, desired radio power/channel/volume, playlist duration, no replay restart, stale/reset audio cleanup; no gameplay/audio acceptance')
