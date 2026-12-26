"""Verify Lost Zone .lz Server Browser: domain aliases, Radmin/White-IP discovery, favorites & filtering."""
from pathlib import Path
from tempfile import TemporaryDirectory
from lupa.lua51 import LuaRuntime

root = Path(__file__).resolve().parents[1]
src = (root / "scripts/netcoop-overlay/client/netcoop_server_browser.script").read_text(encoding="utf-8")

lua = LuaRuntime(unpack_returned_tuples=True)
with TemporaryDirectory() as tmp:
    lua.globals().tmp_dir = tmp
    lua.execute('function getFS() return { update_path = function(self, root, name) return tmp_dir .. "/" .. name end } end')
    lua.execute(src)
    lua.execute(r"""
        local list, seen = build_seed_servers('26.44.12.8', '5446')
        assert(#list == 1 and list[1].lz == 'radmin.lz' and list[1].kind == 'radmin', 'radmin seed')
        local raw = 'Lost Zone Official|official.lz|91.200.10.5:5446|18|64|24|white|l01_escape\n'
            .. 'Lost Zone Radmin|clan-rp.lz|26.10.20.30:5446|6|32|15|radmin|l01_escape'
        assert(parse_discovered(raw, list, seen), 'parse discovered')
        assert(#list == 3, 'merged server count')
        assert(toggle_favorite('clan-rp.lz') == true, 'add favorite')
        assert(is_favorite('clan-rp.lz') == true, 'favorite active')
        local favs = filter_servers(list, 'fav', '')
        assert(#favs == 1 and favs[1].lz == 'clan-rp.lz', 'favorites tab')
        assert(#filter_servers(list,'all','')==3)
        local lan={{kind='local',endpoint='26.4.4.4:5446'},{kind='white',endpoint='192.168.10.5:5446'},{endpoint='[::1]:5446'},{endpoint='127.0.0.1:5446'}}
        assert(#filter_servers(lan,'all','')==0)
        local master={id='one',entry='26.1.1.1:5446',name='Lost Zone Test',lz='world.lz'}
        local grouped=world_rows({{endpoint='a'},{endpoint='b'}},{a=master,b=master})
        assert(#grouped==1 and grouped[1].name==master.name)
        local found = resolve_lz_endpoint(list, 'official')
        assert(found and found.endpoint == '91.200.10.5:5446', 'resolve .lz domain')
        local searched = filter_servers(list, 'all', 'clan-rp')
        assert(#searched == 1 and searched[1].lz == 'clan-rp.lz', 'search by .lz')
    """)

print("PASS netcoop_server_browser: .lz domains, Radmin/White-IP discovery, favorites persistence, filters & resolution")
