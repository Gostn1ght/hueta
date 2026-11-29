"""Actual base/exoskeleton/pricing repair gates and multiplayer policy, Lua 5.1."""
from pathlib import Path
import hashlib,json
from lupa.lua51 import LuaRuntime

here=Path(__file__).resolve().parent
fixtures=here/'fixtures/workshop'
overlay=here/'netcoop-overlay'
for row in json.loads((fixtures/'mechanic_repair_provenance.json').read_text()):
    data=(fixtures/row['fixture']).read_bytes().replace(b'\r\n',b'\n')
    assert hashlib.sha256(data).hexdigest()==row['fixture_sha256']
policy=(overlay/'server/netcoop_mechanic_policy.script').read_text()
assert policy==(overlay/'client/netcoop_mechanic_policy.script').read_text()
for order in (('exo','smooth'),('smooth','exo')):
    lua=LuaRuntime(unpack_returned_tuples=True)
    lua.execute('''
    local kinds={outfit='outfit',helmet='helmet',weapon='weapon',batteries_exo='battery',artefact='artefact',container='container'}
    function IsOutfit(obj,cls)return (obj and obj:clsid() or cls)=='outfit' end
    function IsHeadgear(obj,cls)return (obj and obj:clsid() or cls)=='helmet' end
    function IsWeapon(obj,cls)return (obj and obj:clsid() or cls)=='weapon' end
    function IsArtefact(obj,cls)return (obj and obj:clsid() or cls)=='artefact' end
    function IsItem(kind,sec)return kinds[sec]==kind end
    db={actor={object=function(_,sec)
        if kinds[sec] then return {clsid=function()return kinds[sec]end} end
    end}}
    ini_sys={r_string_ex=function(_,sec,key)if key=='kind' and sec=='container' then return 'i_arty_cont' end end,
             r_bool_ex=function()return false end}
    inventory_upgrades={}
    ''')
    load=lua.eval('function(text) local env=setmetatable({}, {__index=_G});setfenv(assert(loadstring(text)),env)();return env end')
    base=load((fixtures/'mechanic_repair_base.lua').read_bytes().decode('cp1251'))
    lua.globals().inventory_upgrades.can_repair_item=base.can_repair_item
    for name in order:
        module=load((fixtures/('mechanic_repair_'+name+'.lua')).read_bytes().decode('cp1251'))
        lua.globals()['item_exo_device' if name=='exo' else 'smooth_prog_mcm']=module
    lua.execute("assert(not inventory_upgrades.can_repair_item('outfit',.4));assert(not inventory_upgrades.can_repair_item('helmet',.4))")
    repair=load(policy)
    repair.install()
    installed=lua.globals().inventory_upgrades.can_repair_item
    repair.install()
    for section in ('outfit','helmet','weapon'):
        assert installed(section,.4,'mechanic')
    for section in ('batteries_exo','artefact','container','pri_a17_gauss_rifle','missing'):
        assert not installed(section,.4,'mechanic')
    lua.execute("assert(smooth_prog_mcm.wpn_disc_apply==false)")
    installed('weapon',.4,'mechanic')
    lua.execute("assert(smooth_prog_mcm.wpn_disc_apply==true)")
    installed('outfit',.4,'mechanic')
    lua.execute("assert(smooth_prog_mcm.wpn_disc_apply==false)")
print('PASS actual mechanic gates in both addon orders: equipment repair restored, pricing context and excluded items preserved')
