"""Actual-code regression checks for Lost Zone addons/kits, weapon cases,
workshop/quick repair, and dual PDA+account recipe persistence."""
from pathlib import Path
import re
from lupa import LuaRuntime

ROOT = Path(__file__).resolve().parents[1]
SERVER = ROOT / "scripts" / "netcoop-overlay" / "server"
CLIENT = ROOT / "scripts" / "netcoop-overlay" / "client"

# 1. Verify config & asset integrity for 4 missing icons, 5 weapon cases, 3DSS shaders, and 3D addon textures
addons_fix = (CLIENT / "configs" / "mod_system_z_lostzone_addons_fix.ltx").read_text(encoding="utf-8")
for sec in ("407", "507", "509", "dppro"):
    assert f"![{sec}]" in addons_fix, f"Missing icon fix for {sec}"
assert "ui\\ui_icon_bas" in addons_fix
assert (SERVER / "configs" / "mod_system_z_lostzone_addons_fix.ltx").read_text(encoding="utf-8") == addons_fix

cases_cfg = (CLIENT / "configs" / "mod_system_z_lostzone_weapon_cases.ltx").read_text(encoding="utf-8")
displays_cfg = (SERVER / "configs" / "items" / "settings" / "hideout_furniture" / "displays" / "display_lostzone_cases.ltx").read_text(encoding="utf-8")
for cat, classes in [
    ("pistols", ("w_pistol", "w_melee", "w_misc")),
    ("smgs", ("w_smg",)),
    ("shotguns", ("w_shotgun",)),
    ("rifles", ("w_rifle",)),
    ("snipers", ("w_sniper",)),
]:
    assert f"[wcase_{cat}_item]" in cases_cfg, f"Missing wcase_{cat}_item"
    assert f"[placeable_wcase_{cat}]" in cases_cfg, f"Missing placeable_wcase_{cat}"
    assert f"[placeable_wcase_{cat}]" in displays_cfg, f"Missing display definition for {cat}"
    for cls in classes:
        assert cls in displays_cfg, f"Missing class {cls} in display_lostzone_cases.ltx"

for sh in ("models_scope_reticle.s", "models_scope_reticle_precise.s"):
    txt = (CLIENT / "shaders" / "r3" / sh).read_text(encoding="latin1")
    assert "$user$sky0" in txt and "$user$sky1" in txt, f"Live sky cubemap missing in {sh}"
    assert "wpn\\\\scope_utility\\\\reflection" not in txt, f"Static fake reflection still in {sh}"

for ps in ("models_scope_reticle.ps", "models_scope_reticle_precise.ps"):
    txt = (CLIENT / "shaders" / "r3" / ps).read_text(encoding="latin1")
    assert "TextureCube s_env0;" in txt and "TextureCube s_env1;" in txt
    assert "lerp(sky0, sky1, L_ambient.w)" in txt

for rel in (
    "wpn/wpn_silencer_45.dds",
    "wpn/wpn_addon_sil_osprey.dds",
    "wpn/wpn_lens_clr.dds",
    "lens/lens_clr_out.dds",
    "wpn/wpn_addon_scope_1p78.dds",
    "wpn/raptr/sight_exps3.dds",
    "wpn/raptr/glass_d.dds",
    "wpn/raptr/reticleexps3.dds",
):
    assert (CLIENT / "textures" / rel).is_file(), f"Missing restored 3D texture: {rel}"

# 2. Test actual Lua: dual recipe persistence (PDA + account/character memory) and Workshop Repair
lua = LuaRuntime(unpack_returned_tuples=True)
lua.execute(r"""
clsid = { inventory_box = 42 }
db = { storage = {} }
store = {}
sent = {}
released = {}
synced_parts = {}
parts_db = {}
objects = {}

function printf() end
function clamp(v, lo, hi) return math.max(lo, math.min(hi, v)) end
function IsWeapon(o) return o and o._weapon == true end
function IsItem(kind, sec) return kind == "recipe" and string.sub(sec or "", 1, 7) == "recipe_" end
game = { translate_string = function(s) return s end }

function netcoop_store_read(b, k) return (store[b] and store[b][k]) or "" end
function netcoop_store_swap(b, k, expected, val)
    store[b] = store[b] or {}
    if (store[b][k] or "") ~= expected then return false end
    store[b][k] = val
    return true
end
function netcoop_actor_character(id) return "mahito_1" end
current_pda_uid = "pda_uid_old"
netcoop_pdanet = {
    held_device = function(actor_id, char_key)
        if not current_pda_uid then return nil end
        return { uid = current_pda_uid, own = true }
    end
}
function netcoop_send_to_actor(id, chan, data)
    sent[#sent + 1] = { id = id, chan = chan, data = data }
end
function alife_release(obj) released[#released + 1] = obj:id() end
function alife_release_id(id) released[#released + 1] = id end

level = { object_by_id = function(id) return objects[id] end }
ini_sys = {
    r_string_ex = function(_, sec, key)
        if key == "parent_section" then return sec end
        return nil
    end
}
itms_manager = {
    ini_parts = {
        r_string_ex = function(_, sec, key)
            if sec == "con_parts_list" and key == "wpn_ak74" then
                return "prt_w_barrel_1, prt_w_bolt_1"
            end
            return nil
        end
    }
}
item_parts = {
    get_parts_con = function(_, id) return parts_db[id] end,
    set_parts_con = function(id, tbl) parts_db[id] = tbl end,
}
netcoop_weapon_parts = {
    ensure = function() end,
    sync_id = function(id) synced_parts[#synced_parts + 1] = id end,
}
netcoop_server_compat = {
    can_access = function(box_id, login) return box_id == 500 and login == "mahito" end
}

local function make_pos(x)
    return { x = x, distance_to = function(self, other) return math.abs(self.x - other.x) end }
end
objects[10] = { id = function() return 10 end, position = function() return make_pos(0) end }
objects[500] = { id = function() return 500 end, clsid = function() return clsid.inventory_box end, position = function() return make_pos(3) end }
objects[501] = { id = function() return 501 end, clsid = function() return clsid.inventory_box end, position = function() return make_pos(3) end }
objects[20] = { id = function() return 20 end, section = function() return "recipe_advanced_1" end }
""")

lua.execute((SERVER / "netcoop_workshop.script").read_text(encoding="utf-8"))

lua.execute(r"""
-- Read a recipe book: must save to BOTH char_recipes and pda_recipes
local err = read_recipe(10, objects[20])
assert(err == "", "read_recipe failed: " .. tostring(err))
assert(store.char_recipes["mahito_1"] == "recipe_advanced_1", "char_recipes not saved")
assert(store.pda_recipes["pda_uid_old"] == "recipe_advanced_1", "pda_recipes not saved")

-- Simulate player losing old PDA while alive and equipping a brand-new PDA
current_pda_uid = "pda_uid_new"
db.storage[10].pstor.netcoop_recipes = ""
local k = known_recipes(10)
assert(k["recipe_advanced_1"] == true, "recipe must survive PDA loss via char_recipes")
assert(store.pda_recipes["pda_uid_new"] == "recipe_advanced_1", "recipe must auto-transfer to new PDA")

-- Simulate permadeath / new_life
clear_character_recipes(10)
assert(store.char_recipes["mahito_1"] == "", "new_life must clear char_recipes")

-- Test Workshop Repair (UIWorkshopRepair server handler)
local function make_obj(id, sec, con, parent_obj, is_wpn)
    local o = { _con = con, _weapon = is_wpn }
    function o:id() return id end
    function o:section() return sec end
    function o:condition() return self._con end
    function o:set_condition(v) self._con = v end
    function o:parent() return parent_obj end
    return o
end

objects[100] = make_obj(100, "wpn_ak74", 0.5, objects[10], true)
parts_db[100] = { wpn_ak74 = 50, prt_w_barrel_1 = 20, prt_w_bolt_1 = -1 }
-- Replacement barrel in accessible nearby stash 500 (cond 90%), bolt in player inventory (cond 80%)
objects[101] = make_obj(101, "prt_w_barrel_1", 0.9, objects[500], false)
objects[102] = make_obj(102, "prt_w_bolt_1", 0.8, objects[10], false)
-- Replacement in inaccessible stash 501 must be rejected
objects[103] = make_obj(103, "prt_w_barrel_1", 0.95, objects[501], false)

assert(repair(10, objects[100], "wrepair 501 1:103", "mahito") ~= "", "inaccessible stash part must be rejected")
assert(repair(10, objects[100], "wrepair 500 1:101 2:102", "mahito") == "", "accessible stash + inventory workshop repair must pass")
-- Old barrel condition (20%) refunded onto part 101; destroyed bolt (-1) released part 102
assert(math.abs(objects[101]:condition() - 0.20) < 0.001, "old part condition must refund to swapped part")
assert(parts_db[100].prt_w_barrel_1 == 90 and parts_db[100].prt_w_bolt_1 == 80, "weapon parts table updated")
assert(released[#released] == 102, "replacement for destroyed part must be released")
assert(synced_parts[#synced_parts] == 100, "weapon parts must sync to clients")
""")

# 3. Test client receive_recipes bypasses 7.5s interaction_delay via direct unlock_note
lua_c = LuaRuntime(unpack_returned_tuples=True)
lua_c.execute(r"""
unlocked = {}
ui_pda_encyclopedia_tab = {
    is_unlocked_note = function(n) return unlocked[n] == true end,
    unlock_note = function(n) unlocked[n] = true end,
}
function SendScriptCallback() error("must use direct unlock_note, not delayed SendScriptCallback") end
""")
lua_c.execute((CLIENT / "netcoop_workshop_view.script").read_text(encoding="utf-8"))
lua_c.execute(r"""
receive_recipes("recipe_advanced_1,recipe_expert_2")
assert(unlocked["encyclopedia__notes_recipe_advanced_1"] == true)
assert(unlocked["encyclopedia__notes_recipe_expert_2"] == true)
""")

print("PASS addons/kits/cases/repair/recipes: icons, 3D textures, live sky reflections, 5 weapon cases, dual PDA+char recipe persistence, workshop repair, and immediate client recipe sync")
