"""Actual campfire prompt lifetime across the SP tutorial / network boundary."""
from pathlib import Path
from lupa.lua51 import LuaRuntime

text = (Path(__file__).parent/"netcoop-overlay/client/ui_hud_dotmarks.script").read_text(encoding="utf-8-sig")
method = text[text.index("function InteractPrompt:CheckForStuckTutorial()"):text.index("function InteractPrompt:GetWoundedSuffix(")]
lua = LuaRuntime(unpack_returned_tuples=True)
lua.execute(r'''
InteractPrompt={};clock=5000;client=true;near=true;burning=false
function time_global()return clock end
function netcoop_pure_client()return client end
function vl()end
function state_monitor()return false end
game={has_active_tutorial=function()return false end}
local fire={is_on=function()return burning end}
function get_nearby_campfire()return near and {get_campfire=function()return fire end} or nil end
function make(tutorial)
 return setmetatable({args={tutorial=tutorial},campfire_tut=true,init_done=1,checks=0,
 CheckCampfireStates=function(self)self.checks=self.checks+1 end,
 Destroy=function(self)self.destroyed=true end},{__index=InteractPrompt})
end
''' + method + r'''
local prompt=make('tutorial_campfire_ignite')
for i=1,100 do clock=clock+100;prompt:CheckForStuckTutorial();assert(not prompt.destroyed)end
assert(prompt.checks==100)
burning=true;prompt:CheckForStuckTutorial();assert(prompt.destroyed)
local off=make('tutorial_campfire_extinguish');off:CheckForStuckTutorial();assert(not off.destroyed)
near=false;off:CheckForStuckTutorial();assert(off.destroyed)
near=true;burning=false;client=false
local sp=make('tutorial_campfire_ignite');sp:CheckForStuckTutorial();assert(sp.destroyed)
client=true;local bolt=make(nil);bolt.campfire_tut=false;bolt:CheckForStuckTutorial();assert(not bolt.destroyed and bolt.checks==0)
''')
print("PASS actual network campfire marker survives inactive SP tutorial, tracks fire/range and preserves bolt/SP behavior")

cleanup=text[text.index('function check_tutorial_states()'):text.index('function start_tutorial_prompt(')]
scan=text[text.index('function scan_nearby_object('):text.index('function scan_nearby_entities(')]
lua.execute(r'''
cfg={tutorial_hints={tutorial_campfire_ignite=true,tutorial_sleep=true},markers={}}
function is_not_empty(t)return next(t)~=nil end
removed={}
function destroy_prompt(k)removed[k]=true;cfg.markers[k]=nil end
''' + cleanup + r'''
client=true
for i=1,100 do
 cfg.tutorials_cleared=false
 cfg.markers.tutorial_campfire_ignite=cfg.markers.tutorial_campfire_ignite or {campfire_tut=true}
 cfg.markers.tutorial_sleep={}
 check_tutorial_states()
 assert(cfg.markers.tutorial_campfire_ignite and not cfg.markers.tutorial_sleep)
end
client=false;cfg.tutorials_cleared=false;check_tutorial_states();assert(not cfg.markers.tutorial_campfire_ignite)
cfg={};scanned={};debug_dump=false;debuglogs=false;verbose=false
markers={};hmm={GetMarker=function(_,id)return markers[id]end}
function valid_id(id)return id and id>0 and id<65535 end
local object={id=function()return 333 end,name=function()return 'world_item333'end,clsid=function()return 20 end,section=function()return 'bandage'end}
function get_game_object(id)return id==333 and object or nil end
function is_object_nearby()return true end
function obj_name_and_id()return 'item'end
function nameid()return 'item'end
function dl()end
function SendScriptCallback()end
function find_best_localization()return 'Bandage'end
ready=false;scans=0
function get_args_for_valid_objects()scans=scans+1;return ready and {texture='dot',is_pickup=true} or nil end
function setup_marker_for_object(id,args)markers[args.mark_id]=args end
''' + scan + r'''
scan_nearby_object(nil,333);assert(scans==1 and not scanned[333])
ready=true;scan_nearby_object(nil,333);assert(scans==2 and scanned[333]=='world_item333' and markers.dotmark_333)
scan_nearby_object(nil,333);assert(scans==2)
''')
print('PASS global tutorial cleanup preserves network campfire100 cycles; initial unclassified world objects retry and cache only a successful marker')

policy=text[text.index('function netcoop_runtime_marker('):text.index('function get_args_for_valid_objects(')]
assert 'args=netcoop_runtime_marker(args,obj)' in text
lua.execute(policy+r'''
client=true
local runtime={parent=function()return nil end}
local args=netcoop_runtime_marker({},runtime)
assert(args.skip_online_checks and args.skip_seobj_check and args.validate_game_object)
-- The original HMM construction/update conditions: both SE checks are
-- separate, so bypassing only one still removes the marker on a client.
local function survives(marker,obj,se)
 if not(marker.skip_online_checks or marker.locked_world_pos or marker.locked_screen_pos)then
  if not se then return false end
 end
 if(marker.validate_game_object and not obj)or(obj and obj:parent()~=nil)then return false end
 if not(marker.locked_world_pos or marker.locked_screen_pos or marker.skip_seobj_check)then
  if not se then return false end
 end
 return true
end
assert(survives(args,runtime,nil))
assert(not survives(args,nil,nil),'destroyed runtime object never leaves a ghost dot')
runtime.parent=function()return {}end
assert(not survives(args,runtime,nil),'picked-up item loses its marker')
client=false;local sp=netcoop_runtime_marker({},runtime)
assert(not sp.skip_online_checks and not sp.skip_seobj_check and not sp.validate_game_object)
''')
print('PASS network world marker policy skips both unavailable ALife checks, retains live-runtime/pickup validation and leaves SP unchanged')
