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
