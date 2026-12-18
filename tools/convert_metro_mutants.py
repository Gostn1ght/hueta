"""Headless Blender + io_scene_xray converter for Lost Zone Metro Mutants.

Converts the 10 Metro Mutant GLBs into 11 X-Ray OGF4 skeletal models with
embedded animations, bone collision shapes (<= 60 bones), and DDS textures.

Usage (inside GitHub Actions ubuntu-latest):
    blender --background --python tools/convert_metro_mutants.py -- \
        --input-dir /tmp/metro_src \
        --output-dir /tmp/metro_out
"""
import argparse
import json
import math
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector


# Species definitions:
#   (output_id, glb_filename, scale_factor, mesh_filter_or_None, base_class)
SPECIES = [
    ("lz_forest_god",       "forest_god.glb",              0.0254, None,     "pseudogigant"),
    ("lz_mother_bear",      "mother.glb",                  0.55,   "mother", "pseudogigant"),
    ("lz_mother_bear_solo", "mother_solo.glb",             0.55,   None,     "pseudogigant"),
    ("lz_bear_cub",         "mother.glb",                  0.55,   "cub",    "boar"),
    ("lz_nosalis",          "nosach_2033_concept.glb",     0.0254, None,     "chimera"),
    ("lz_demon",            "demon.glb",                   0.0254, None,     "chimera"),
    ("lz_librarian_metro",  "bibliotekar_novosibirsk.glb", 0.0254, None,     "fracture"),
    ("lz_watchman",         "watchman_new.glb",            0.022,  None,     "pseudodog"),
    ("lz_humanimal",        "humanimal.glb",               0.0254, None,     "snork"),
    ("lz_attack_dog",       "attack_dog.glb",              0.0254, None,     "dog"),
    ("lz_rat_metro",        "rat.glb",                     0.045,  None,     "tushkano"),
]

# Required X-Ray AddAnim motion prefixes per monster base class -> semantic category
CLASS_MOTIONS = {
    "pseudogigant": {
        "stand_idle_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_fwd_dmg_0": "walk",
        "stand_run_fwd_0": "run",
        "stand_run_dmg_0": "run",
        "stand_run_left_0": "turn_l",
        "stand_run_right_0": "turn_r",
        "stand_attack_0": "attack",
        "stand_attack_1": "attack2",
        "stand_attack_2": "attack2",
        "stand_attack_run_0": "attack",
        "jump_attack_1": "attack2",
        "stand_kick_0": "attack2",
        "fx_stand_r": "attack",
        "death_init": "die",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_eat_0": "eat",
        "stand_steal_0": "walk",
        "stand_lie_down_0": "lie_down",
        "lie_to_sleep_0": "sleep",
        "stand_sleep_0": "sleep",
        "sit_idle_0": "idle",
        "stand_die_0": "die",
    },
    "boar": {
        "stand_idle_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_fwd_dmg_0": "walk",
        "stand_run_fwd_0": "run",
        "stand_run_dmg_0": "run",
        "stand_run_look_left_0": "turn_l",
        "stand_run_look_right_0": "turn_r",
        "stand_attack_0": "attack",
        "stand_attack_1": "attack2",
        "stand_attack_2": "attack2",
        "stand_attack_run_0": "attack",
        "stand_attack_run_left_0": "attack",
        "stand_attack_run_right_0": "attack",
        "fx_stand_r": "attack",
        "death_init": "die",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_eat_0": "eat",
        "stand_drag_0": "walk",
        "stand_steal_0": "walk",
        "stand_check_corpse_0": "look",
        "stand_jump_left_0": "turn_l",
        "stand_jump_right_0": "turn_r",
        "stand_lie_down_0": "lie_down",
        "lie_to_sleep_0": "sleep",
        "lie_sleep_0": "sleep",
        "lie_stand_up_0": "stand_up",
        "stand_die_0": "die",
    },
    "snork": {
        "stand_idle_0": "idle",
        "stand_idle_damaged_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_damaged_0": "walk",
        "stand_run_0": "run",
        "stand_run_damaged_0": "run",
        "stand_run_look_left_0": "turn_l",
        "stand_run_look_right_0": "turn_r",
        "stand_attack_0": "attack",
        "stand_attack_1": "attack2",
        "stand_attack_2_1": "attack2",
        "stand_run_attack_left_0": "attack",
        "stand_run_attack_right_0": "attack",
        "death_init": "die",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_eat_0": "eat",
        "stand_steal_0": "walk",
        "stand_check_corpse_0": "look",
        "stand_look_around_0": "look",
        "stand_die_0": "die",
    },
    "chimera": {
        "stand_idle_0": "idle",
        "stand_agressive_idle_0": "threat",
        "stand_walk_0": "walk",
        "stand_walk_dmg_0": "walk",
        "stand_run_fwd_0": "run",
        "stand_run_dmg_0": "run",
        "stand_run_turn_ls_0": "turn_l",
        "stand_run_turn_rs_0": "turn_r",
        "stand_run_turn_90_ls_0": "turn_l",
        "stand_run_turn_90_rs_0": "turn_r",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "jump_attack_0": "attack",
        "jump_attack_1": "attack2",
        "stand_attack_0": "attack",
        "death_init": "die",
        "stand_eat_0": "eat",
        "stand_check_corpse_0": "look",
        "stand_die_0": "die",
    },
    "pseudodog": {
        "stand_idle_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_dmg_0": "walk",
        "stand_run_0": "run",
        "stand_run_dmg_0": "run",
        "stand_run_turn_left_0": "turn_l",
        "stand_run_turn_right_0": "turn_r",
        "stand_attack_0": "attack",
        "run_jamp_1": "attack2",
        "death_init": "die",
        "stand_psi_attack_0": "threat",
        "stand_howling_0": "threat",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_eat_0": "eat",
        "stand_drag_0": "walk",
        "stand_steal_0": "walk",
        "stand_sniff_0": "look",
        "stand_check_corpse_0": "look",
        "jump_glide_0": "attack2",
        "stand_sit_down_0": "lie_down",
        "sit_idle_0": "idle",
        "sit_stand_up_0": "stand_up",
        "sit_lie_down_0": "lie_down",
        "lie_idle_0": "sleep",
        "lie_to_sleep_0": "sleep",
        "lie_sleep_0": "sleep",
        "lie_to_stand_up_0": "stand_up",
        "stand_die_0": "die",
    },
    "dog": {
        "stand_idle_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_dmg_0": "walk",
        "stand_walk_smelling_0": "walk",
        "stand_growl_walk_0": "walk",
        "stand_run_0": "run",
        "stand_run_dmg_0": "run",
        "stand_run_turn_left_0": "turn_l",
        "stand_run_turn_right_0": "turn_r",
        "stand_attack_0": "attack",
        "stand_attack_1": "attack2",
        "stand_attack_2": "attack2",
        "stand_attack_3": "attack2",
        "stand_atack_run_0": "attack",
        "jump_ataka_02": "attack2",
        "death_init": "die",
        "stand_threaten_0": "threat",
        "stand_howling_0": "threat",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_eat_0": "eat",
        "stand_drage_0": "walk",
        "stand_sniff_0": "look",
        "stand_check_corpse_0": "look",
        "stand_jump_left_0": "turn_l",
        "stand_jump_right_0": "turn_r",
        "jump_glide_0": "attack2",
        "stand_sit_down_0": "lie_down",
        "sit_idle_0": "idle",
        "sit_stand_up_0": "stand_up",
        "sit_lie_down_0": "lie_down",
        "lie_idle_0": "sleep",
        "lie_to_sit_0": "stand_up",
        "lie_to_sleep_0": "sleep",
        "lie_sleep_0": "sleep",
        "stand_die_0": "die",
    },
    "fracture": {
        "stand_idle_0": "idle",
        "stand_idle_dmg_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_fwd_dmg_0": "walk",
        "stand_run_0": "run",
        "stand_run_dmg_0": "run",
        "stand_crawl_0": "walk",
        "stand_attack_0": "attack",
        "stand_attack_1": "attack2",
        "stand_attack_2": "attack2",
        "stand_run_fwd_0": "run",
        "death_init": "die",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_check_corpse_0": "look",
        "stand_look_around_0": "look",
        "stand_sit_down_0": "lie_down",
        "sit_idle_0": "idle",
        "sit_eat_0": "eat",
        "sit_stand_up_0": "stand_up",
        "stand_die_0": "die",
    },
    "tushkano": {
        "stand_idle_0": "idle",
        "stand_idle_dmg_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_fwd_dmg_0": "walk",
        "stand_run_0": "run",
        "stand_run_dmg_0": "run",
        "stand_crawl_0": "walk",
        "stand_attack_0": "attack",
        "stand_attack_1": "attack2",
        "stand_attack_2": "attack2",
        "death_init": "die",
        "stand_turn_left_0": "turn_l",
        "stand_turn_right_0": "turn_r",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_check_corpse_0": "look",
        "stand_look_around_0": "look",
        "stand_sit_down_0": "lie_down",
        "sit_idle_0": "idle",
        "sit_eat_0": "eat",
        "sit_stand_up_0": "stand_up",
        "stand_die_0": "die",
    },
}

# Semantic keyword matcher for Russian/English Metro GLB animation names
SEMANTIC_KEYWORDS = {
    "idle":     ["idle", "guard", "дыхание", "поиск", "дозор", "засаде", "на земле", "насторож", "принюхив", "замереть"],
    "walk":     ["walk", "шаг", "походка", "ход на костяш", "крадущ", "подкрад", "рысь", "след"],
    "run":      ["разгон", "бег", "рывок", "полёт", "прыжок", "выпад", "walk", "шаг"],
    "attack":   ["удар", "царап", "выпад", "укус", "замах", "когтями", "roar", "рёв"],
    "attack2":  ["двойной", "наотмашь", "справа", "сверху", "землю", "схватить", "удар"],
    "threat":   ["roar", "рёв", "угроза", "призыв", "встать на дыбы", "раскрыть крылья", "взреветь", "преградить", "лай"],
    "turn_l":   ["влево", "слева"],
    "turn_r":   ["вправо", "справа"],
    "lie_down": ["лечь", "припасть", "притаиться", "снижение", "посадка"],
    "sleep":    ["сон", "лечь"],
    "stand_up": ["подъём", "взлёт", "выбраться"],
    "eat":      ["кормление", "грызть", "умываться", "скрести"],
    "look":     ["осмотреться", "почуять", "слушать", "след", "прислуш", "слежка", "ощупь", "запах"],
    "die":      ["падение", "отшатнуться", "лечь"],
}

MERGE_FIRST_RE = re.compile(
    r"(const_|driv_|dyn_|_extra_|_leash_|_toe|_finger|_ass|eye|yzik|tongue|lip|brow|cheek|ear|whisker|fur|feather|cloth|gear|handle|genital)",
    re.IGNORECASE,
)


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def enable_xray_addon():
    for mod_name in ("io_scene_xray", "bl_ext.user_default.io_scene_xray"):
        try:
            bpy.ops.preferences.addon_enable(module=mod_name)
            print(f"[xray] enabled addon: {mod_name}")
            return
        except Exception:
            pass
    import addon_utils
    for mod in addon_utils.modules():
        if "xray" in mod.__name__.lower():
            bpy.ops.preferences.addon_enable(module=mod.__name__)
            print(f"[xray] enabled addon: {mod.__name__}")
            return
    raise RuntimeError("io_scene_xray addon not found in Blender!")


def pick_action_for_category(actions, category):
    kws = SEMANTIC_KEYWORDS.get(category, [])
    for kw in kws:
        for act in actions:
            if kw in act.name.lower():
                return act
    return actions[0] if actions else None


def reduce_bones_to_limit(arm_obj, mesh_objs, max_bones=58):
    """Iteratively merge leaf/helper bones into their parent until <= max_bones."""
    if len(arm_obj.data.bones) <= max_bones:
        return

    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.object.mode_set(mode="EDIT")
    ebones = arm_obj.data.edit_bones

    merges = []  # list of (child_name, parent_name)
    while len(ebones) > max_bones:
        # Find leaf bones that have a parent
        leaves = [b for b in ebones if b.parent is not None and len(b.children) == 0]
        if not leaves:
            break

        def bone_depth(b):
            d = 0
            cur = b
            while cur.parent is not None:
                d += 1
                cur = cur.parent
            return d

        # Sort: helper/finger/toe/facial bones first, then deepest leaves
        leaves.sort(key=lambda b: (0 if MERGE_FIRST_RE.search(b.name) else 1, -bone_depth(b), b.name))
        victim = leaves[0]
        v_name = victim.name
        p_name = victim.parent.name
        merges.append((v_name, p_name))
        ebones.remove(victim)

    bpy.ops.object.mode_set(mode="OBJECT")

    # Transfer vertex group weights from merged bones to their surviving ancestor
    parent_map = dict(merges)

    def resolve_ancestor(name):
        seen = set()
        while name in parent_map and name not in seen:
            seen.add(name)
            name = parent_map[name]
        return name

    for mobj in mesh_objs:
        vgroups = mobj.vertex_groups
        for child_name, _ in merges:
            src_vg = vgroups.get(child_name)
            if src_vg is None:
                continue
            dst_name = resolve_ancestor(child_name)
            dst_vg = vgroups.get(dst_name) or vgroups.new(name=dst_name)
            src_idx = src_vg.index
            for v in mobj.data.vertices:
                for g in v.groups:
                    if g.group == src_idx and g.weight > 0.0:
                        dst_vg.add([v.index], g.weight, "ADD")
                        break
            vgroups.remove(src_vg)


def ensure_single_root_bone(arm_obj):
    """X-Ray OGF requires exactly one root bone."""
    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.object.mode_set(mode="EDIT")
    ebones = arm_obj.data.edit_bones
    roots = [b for b in ebones if b.parent is None]
    if len(roots) > 1:
        main_root = roots[0]
        for other in roots[1:]:
            other.parent = main_root
    bpy.ops.object.mode_set(mode="OBJECT")


def export_textures_to_dds(mesh_objs, species_id, out_dir):
    """Extract embedded GLB images to DXT5 DDS with mipmaps and configure xray material props."""
    tex_rel_dir = Path("act") / "metro"
    tex_abs_dir = out_dir / "textures" / tex_rel_dir
    tex_abs_dir.mkdir(parents=True, exist_ok=True)
    tmp_dir = out_dir / "_tmp_tex"
    tmp_dir.mkdir(parents=True, exist_ok=True)

    exported = {}
    mat_idx = 0
    for mobj in mesh_objs:
        for slot in mobj.material_slots:
            mat = slot.material
            if mat is None:
                continue
            if mat.name in exported:
                continue
            img = None
            if mat.use_nodes and mat.node_tree:
                for node in mat.node_tree.nodes:
                    if node.type == "TEX_IMAGE" and node.image is not None:
                        # Prefer base color texture
                        if any(l.to_socket.name in ("Base Color", "Color") for l in node.outputs[0].links):
                            img = node.image
                            break
                        if img is None:
                            img = node.image

            tex_stem = f"{species_id}_{mat_idx}"
            mat_idx += 1
            dds_rel = f"act\\metro\\{tex_stem}"
            dds_abs = tex_abs_dir / f"{tex_stem}.dds"

            if img is not None:
                png_path = tmp_dir / f"{tex_stem}.png"
                img.filepath_raw = str(png_path)
                img.file_format = "PNG"
                img.save()
                # Convert PNG -> power-of-2 DXT5 DDS with mipmaps using ImageMagick
                w, h = img.size[0], img.size[1]
                # Clamp max texture size to 1024 for fast VRAM/loading in X-Ray
                target_w = min(1024, max(64, 1 << (w - 1).bit_length())) if w > 0 else 512
                target_h = min(1024, max(64, 1 << (h - 1).bit_length())) if h > 0 else 512
                cmd = [
                    "convert", str(png_path),
                    "-resize", f"{target_w}x{target_h}!",
                    "-define", "dds:compression=dxt5",
                    "-define", "dds:mipmaps=fromlist",
                    "-define", "dds:fast-mipmaps=true",
                    str(dds_abs),
                ]
                # Fallback if -define dds:mipmaps=fromlist not supported on IM6
                res = subprocess.run(cmd, capture_output=True, text=True)
                if res.returncode != 0 or not dds_abs.exists():
                    cmd2 = [
                        "convert", str(png_path),
                        "-resize", f"{target_w}x{target_h}!",
                        "-define", "dds:compression=dxt5",
                        str(dds_abs),
                    ]
                    subprocess.run(cmd2, check=True)

                # Repoint Blender image to the generated DDS and remove extra TEX_IMAGE nodes
                # (io_scene_xray errors if a material has >1 image texture node)
                new_img = bpy.data.images.load(str(dds_abs), check_existing=True)
                if mat.use_nodes and mat.node_tree:
                    nt = mat.node_tree
                    tex_nodes = [n for n in nt.nodes if n.type == "TEX_IMAGE"]
                    bsdf = next((n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"), None)
                    # Keep one TEX_IMAGE node, remove the rest
                    keep_node = tex_nodes[0] if tex_nodes else nt.nodes.new("ShaderNodeTexImage")
                    for extra in tex_nodes[1:]:
                        nt.nodes.remove(extra)
                    keep_node.image = new_img
                    if bsdf is not None:
                        base_in = bsdf.inputs.get("Base Color")
                        if base_in is not None:
                            for link in list(base_in.links):
                                nt.links.remove(link)
                            nt.links.new(keep_node.outputs["Color"], base_in)

            # Set X-Ray material properties
            if hasattr(mat, "xray"):
                mat.xray.eshader = "models\\model"
                mat.xray.cshader = "default"
                mat.xray.gamemtl = "default_object"
                mat.xray.flags_twosided = True

            exported[mat.name] = dds_rel
    return exported


def setup_bone_shapes_and_xray_props(arm_obj, mesh_objs):
    """Give every bone a valid non-zero X-Ray collision shape and mass."""
    # Precompute vertex positions per bone in armature local space
    bone_pts = {b.name: [] for b in arm_obj.data.bones}
    inv_arm = arm_obj.matrix_world.inverted()
    for mobj in mesh_objs:
        vg_names = {vg.index: vg.name for vg in mobj.vertex_groups}
        mw = inv_arm @ mobj.matrix_world
        for v in mobj.data.vertices:
            best_g = None
            best_w = 0.0
            for g in v.groups:
                if g.weight > best_w:
                    best_w = g.weight
                    best_g = g.group
            if best_g is not None and best_g in vg_names:
                bname = vg_names[best_g]
                if bname in bone_pts:
                    bone_pts[bname].append(mw @ v.co)

    for b in arm_obj.data.bones:
        if not hasattr(b, "xray"):
            continue
        b.xray.exportable = True
        b.xray.gamemtl = "default_object"
        b.xray.mass.value = 10.0
        b.xray.shape.type = "2"  # 0=None, 1=Box, 2=Sphere, 3=Cylinder
        pts = bone_pts.get(b.name, [])
        if pts:
            center = sum(pts, Vector((0, 0, 0))) / len(pts)
            rad = max(0.06, min(0.65, max((p - center).length for p in pts) * 0.6))
            # Transform center into bone-local space
            local_c = b.matrix_local.inverted() @ center
            b.xray.shape.sph_pos = (local_c.x, local_c.y, local_c.z)
            b.xray.shape.sph_rad = rad
        else:
            b.xray.shape.sph_pos = (0.0, 0.0, 0.0)
            b.xray.shape.sph_rad = 0.08
        b.xray.ikjoint.type = "2"  # RIGID / JOINT


def find_key_bones(arm_obj):
    names = [b.name for b in arm_obj.data.bones]
    low = {b.lower(): b for b in names}

    def pick(patterns, fallback):
        for pat in patterns:
            for k, orig in low.items():
                if pat in k:
                    return orig
        return fallback

    root = next((b.name for b in arm_obj.data.bones if b.parent is None), names[0])
    head = pick(["head", "skull", "neck"], root)
    torso = pick(["spine2", "spine1", "chest", "spine", "pelvis"], root)
    spin = pick(["spine1", "chest", "spine", "pelvis"], torso)
    eye_l = pick(["eye_l", "l_eye", "eye_left", "head"], head)
    eye_r = pick(["eye_r", "r_eye", "eye_right", "head"], head)
    return {
        "root": root,
        "bone_head": head,
        "bone_torso": torso,
        "bone_spin": spin,
        "bone_fire": head,
        "bone_eye_left": eye_l,
        "bone_eye_right": eye_r,
        "all_bones": names,
    }


def convert_one(species_id, glb_path, scale, mesh_filter, base_class, out_dir):
    print(f"\n=== Converting {species_id} from {glb_path.name} (scale={scale}, filter={mesh_filter}) ===")
    clear_scene()
    enable_xray_addon()

    # Configure io_scene_xray textures folder to out_dir/textures
    prefs = bpy.context.preferences.addons["io_scene_xray"].preferences
    prefs.textures_folder = str(out_dir / "textures")

    bpy.ops.import_scene.gltf(filepath=str(glb_path))

    # Find armatures and meshes
    armatures = [o for o in bpy.context.scene.objects if o.type == "ARMATURE"]
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    print(f"  Imported: {len(armatures)} armatures, {len(meshes)} meshes, {len(bpy.data.actions)} actions")

    # Filter out unskinned dummy/helper meshes (e.g. GLB root icospheres)
    meshes = [m for m in meshes if len(m.vertex_groups) > 0]

    # Filter for mother vs cub in mother.glb (both live inside one 34-bone armature!)
    if mesh_filter is not None:
        prefix = "cub_" if mesh_filter == "cub" else "mother_"
        keep_meshes = [
            m for m in meshes
            if any(vg.name.lower().startswith(prefix) for vg in m.vertex_groups)
        ]
        keep_set = set(armatures) | set(keep_meshes)
        for o in list(bpy.context.scene.objects):
            if o not in keep_set:
                bpy.data.objects.remove(o, do_unlink=True)
        meshes = keep_meshes
        # Remove the other half's bones from the shared armature
        arm_obj = armatures[0]
        bpy.context.view_layer.objects.active = arm_obj
        bpy.ops.object.mode_set(mode="EDIT")
        ebones = arm_obj.data.edit_bones
        for b in list(ebones):
            if not b.name.lower().startswith(prefix):
                ebones.remove(b)
        bpy.ops.object.mode_set(mode="OBJECT")

    if not armatures or not meshes:
        raise RuntimeError(f"No armature or mesh found for {species_id}")

    arm_obj = armatures[0]

    # Unparent from any empty root while keeping world transform, then apply scale
    for o in [arm_obj] + meshes:
        if o.parent and o.parent.type == "EMPTY":
            mw = o.matrix_world.copy()
            o.parent = None
            o.matrix_world = mw

    # Remove leftover empties
    for o in list(bpy.context.scene.objects):
        if o.type == "EMPTY":
            bpy.data.objects.remove(o, do_unlink=True)

    # Ensure all meshes are parented to arm_obj and have Armature modifier
    for m in meshes:
        if m.parent != arm_obj:
            mw = m.matrix_world.copy()
            m.parent = arm_obj
            m.matrix_world = mw
        if not any(mod.type == "ARMATURE" for mod in m.modifiers):
            mod = m.modifiers.new(name="Armature", type="ARMATURE")
            mod.object = arm_obj

    # Apply uniform scale to armature (and children follow)
    arm_obj.scale = (arm_obj.scale.x * scale, arm_obj.scale.y * scale, arm_obj.scale.z * scale)
    bpy.context.view_layer.update()

    # Apply transforms cleanly
    bpy.ops.object.select_all(action="DESELECT")
    arm_obj.select_set(True)
    for m in meshes:
        m.select_set(True)
    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)

    # Shift so lowest mesh vertex sits on Z=0 (ground)
    min_z = min((m.matrix_world @ v.co).z for m in meshes for v in m.data.vertices)
    arm_obj.location.z -= min_z
    bpy.context.view_layer.update()
    bpy.ops.object.transform_apply(location=True, rotation=False, scale=False)

    # Ensure single root bone and reduce bones to <= 58
    ensure_single_root_bone(arm_obj)
    reduce_bones_to_limit(arm_obj, meshes, max_bones=58)
    print(f"  Bones after reduction: {len(arm_obj.data.bones)}")

    # Limit vertex weights per vertex to 4 (X-Ray OGF4 max skinning influences)
    for m in meshes:
        bpy.ops.object.select_all(action="DESELECT")
        m.select_set(True)
        bpy.context.view_layer.objects.active = m
        bpy.ops.object.vertex_group_limit_total(group_select_mode="ALL", limit=4)
        bpy.ops.object.vertex_group_normalize_all(group_select_mode="ALL", lock_active=False)

    # Export DDS textures and configure X-Ray material properties
    exported_tex = export_textures_to_dds(meshes, species_id, out_dir)

    # Assign all bones to a single bone collection ("default") as required by io_scene_xray OGF export
    if hasattr(arm_obj.data, "collections"):
        for c in list(arm_obj.data.collections):
            arm_obj.data.collections.remove(c)
        default_coll = arm_obj.data.collections.new("default")
        for b in arm_obj.data.bones:
            default_coll.assign(b)

    # Setup bone collision shapes and X-Ray bone properties
    setup_bone_shapes_and_xray_props(arm_obj, meshes)

    # Scale all Action pose-bone location FCurves by `scale` to match transform_apply(scale=True)
    # Without this, inch-scale GLBs (0.0254) fling bones 39x away on frame 1 (invisible/exploded meshes!).
    bone_set = {b.name for b in arm_obj.data.bones}
    root_name = next((b.name for b in arm_obj.data.bones if b.parent is None), "")
    for act in bpy.data.actions:
        for fc in list(act.fcurves):
            if fc.data_path.startswith('pose.bones["'):
                bname = fc.data_path.split('"')[1]
                if bname not in bone_set:
                    act.fcurves.remove(fc)
                    continue
                if fc.data_path.endswith(".location"):
                    for kp in fc.keyframe_points:
                        if bname == root_name and fc.array_index in (0, 1):
                            # Keep mutant centered on its X-Ray AI capsule (no horizontal root drift)
                            kp.co.y = 0.0
                            kp.handle_left.y = 0.0
                            kp.handle_right.y = 0.0
                        else:
                            kp.co.y *= scale
                            kp.handle_left.y *= scale
                            kp.handle_right.y *= scale
                    fc.update()

    # Collect valid actions (filter for actions that animate bones in arm_obj)
    valid_actions = []
    for act in bpy.data.actions:
        if any(
            fc.data_path.startswith('pose.bones["')
            and fc.data_path.split('"')[1] in bone_set
            for fc in act.fcurves
        ):
            valid_actions.append(act)
    if not valid_actions:
        valid_actions = list(bpy.data.actions)

    # Map every required X-Ray motion name for this base class to a real Metro action
    # plus all 5 engine FX hit-reaction motions (flags_fx = True)
    FX_MOTIONS = {
        "fx_stand_f": "die",
        "fx_stand_b": "die",
        "fx_stand_l": "die",
        "fx_stand_r": "die",
        "fx_run_f":   "die",
    }
    motion_map = dict(CLASS_MOTIONS[base_class])
    for fx_name in FX_MOTIONS:
        motion_map.pop(fx_name, None)

    arm_obj.xray.motions_collection.clear()
    arm_obj.xray.export_motions = True
    used_motions = {}

    def add_motion(xray_name, category, is_fx=False):
        act = pick_action_for_category(valid_actions, category)
        if act is None:
            return
        clone = act.copy()
        clone.name = xray_name
        if hasattr(clone, "xray"):
            clone.xray.fps = 30.0
            clone.xray.speed = 1.0
            clone.xray.accrue = 2.0
            clone.xray.falloff = 2.0
            clone.xray.flags_fx = bool(is_fx)
            clone.xray.flags_stopatend = bool(is_fx) or category in ("die", "attack", "attack2", "lie_down", "stand_up")
        item = arm_obj.xray.motions_collection.add()
        item.name = clone.name
        item.export_name = xray_name
        used_motions[xray_name] = act.name

    for xray_name, category in motion_map.items():
        add_motion(xray_name, category, is_fx=False)
    for fx_name, category in FX_MOTIONS.items():
        add_motion(fx_name, category, is_fx=True)

    # Join multiple meshes into one if needed (keeps single clean OGF)
    if len(meshes) > 1:
        bpy.ops.object.select_all(action="DESELECT")
        for m in meshes:
            m.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.join()
        meshes = [bpy.context.view_layer.objects.active]

    # Mark arm_obj as X-Ray root and export OGF4
    arm_obj.xray.isroot = True
    arm_obj.xray.flags = 1  # Dynamic
    ogf_dir = out_dir / "meshes" / "monsters" / "metro"
    ogf_dir.mkdir(parents=True, exist_ok=True)
    ogf_path = ogf_dir / f"{species_id}.ogf"

    bpy.ops.object.select_all(action="DESELECT")
    arm_obj.select_set(True)
    bpy.context.view_layer.objects.active = arm_obj

    bpy.ops.xray_export.ogf_file(
        filepath=str(ogf_path),
        export_motions=True,
        fmt_version="soc",
        hq_export=False,
    )

    if not ogf_path.exists() or ogf_path.stat().st_size < 1024:
        raise RuntimeError(f"OGF export failed or empty for {species_id}: {ogf_path}")

    key_bones = find_key_bones(arm_obj)
    info = {
        "species_id": species_id,
        "glb": glb_path.name,
        "base_class": base_class,
        "ogf_rel": f"monsters\\metro\\{species_id}",
        "ogf_bytes": ogf_path.stat().st_size,
        "bone_count": len(arm_obj.data.bones),
        "vert_count": len(meshes[0].data.vertices),
        "textures": exported_tex,
        "motion_count": len(used_motions),
        "bones": key_bones,
    }
    print(f"  OK: {ogf_path.name} ({info['ogf_bytes']} bytes, {info['bone_count']} bones, {info['motion_count']} motions)")
    return info


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    p = argparse.ArgumentParser()
    p.add_argument("--input-dir", type=Path, required=True)
    p.add_argument("--output-dir", type=Path, required=True)
    args = p.parse_args(argv)

    args.output_dir.mkdir(parents=True, exist_ok=True)
    manifest = {}
    errors = {}
    for species_id, glb_name, scale, mesh_filter, base_class in SPECIES:
        glb_path = args.input_dir / glb_name
        if not glb_path.exists():
            errors[species_id] = f"Missing {glb_path}"
            continue
        try:
            manifest[species_id] = convert_one(species_id, glb_path, scale, mesh_filter, base_class, args.output_dir)
        except Exception as exc:
            import traceback
            traceback.print_exc()
            errors[species_id] = str(exc)

    # Cleanup temp PNGs
    tmp_dir = args.output_dir / "_tmp_tex"
    if tmp_dir.exists():
        shutil.rmtree(tmp_dir, ignore_errors=True)

    (args.output_dir / "metro_mutants_manifest.json").write_text(
        json.dumps({"converted": manifest, "errors": errors}, indent=2, ensure_ascii=False),
        encoding="utf-8",
    )
    print(f"\nSUMMARY: {len(manifest)}/{len(SPECIES)} converted, {len(errors)} errors")
    if errors:
        print("ERRORS:", errors)
        sys.exit(1)


if __name__ == "__main__":
    main()
