"""Headless Blender + io_scene_xray converter for Lost Zone Metro Mutants.

Converts the 10 Metro Mutant GLBs (+ real Metro Exodus FBX animations for
lz_forest_god) into 11 X-Ray OGF4 skeletal models with:
  - Guaranteed X-Ray forward facing (+Y in Blender -> +Z in X-Ray)
  - Horizontal centering at (0, 0) (fixes lz_bear_cub off-center offset)
  - Grounded lowest vertex at Z = 0
  - Bone collision shapes (<= 58 bones) and DXT5 DDS textures
  - Clean, world-space anatomical 30 FPS animations tailored per species
    archetype (plus real Metro Exodus FBX retargeting for lz_forest_god).

Usage (inside GitHub Actions ubuntu-latest):
    blender --background --python tools/convert_metro_mutants.py -- \
        --input-dir /tmp/metro_src \
        --fbx-dir /tmp/god_forest_fbx \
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
from mathutils import Euler, Matrix, Quaternion, Vector


# Species definitions:
#   (output_id, glb_filename, scale_factor, mesh_filter_or_None, base_class, archetype)
SPECIES = [
    ("lz_forest_god",       "forest_god.glb",              0.0254, None,     "pseudogigant", "bear"),
    ("lz_mother_bear",      "mother.glb",                  0.55,   "mother", "pseudogigant", "bear"),
    ("lz_mother_bear_solo", "mother_solo.glb",             0.55,   None,     "pseudogigant", "bear"),
    ("lz_bear_cub",         "mother.glb",                  0.55,   "cub",    "boar",         "bear_cub"),
    ("lz_nosalis",          "nosach_2033_concept.glb",     0.0254, None,     "chimera",      "nosalis"),
    ("lz_demon",            "demon.glb",                   0.0254, None,     "chimera",      "demon"),
    ("lz_librarian_metro",  "bibliotekar_novosibirsk.glb", 0.0254, None,     "fracture",     "librarian"),
    ("lz_watchman",         "watchman_new.glb",            0.022,  None,     "pseudodog",    "canine"),
    ("lz_humanimal",        "humanimal.glb",               0.0254, None,     "snork",        "humanimal"),
    ("lz_attack_dog",       "attack_dog.glb",              0.0254, None,     "dog",          "canine"),
    ("lz_rat_metro",        "rat.glb",                     0.045,  None,     "tushkano",     "rat"),
]

# Required X-Ray AddAnim motion prefixes per monster base class -> semantic category
CLASS_MOTIONS = {
    "pseudogigant": {
        "stand_idle_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_fwd_dmg_0": "walk_dmg",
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
        "death_init": "die",
        "stand_turn_ls_0": "turn_l",
        "stand_turn_rs_0": "turn_r",
        "stand_eat_0": "eat",
        "stand_steal_0": "walk",
        "stand_lie_down_0": "lie_down",
        "lie_to_sleep_0": "sleep",
        "stand_sleep_0": "sleep",
        "sit_idle_0": "sit_idle",
        "stand_die_0": "die",
    },
    "boar": {
        "stand_idle_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_fwd_dmg_0": "walk_dmg",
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
        "stand_walk_damaged_0": "walk_dmg",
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
        "stand_walk_dmg_0": "walk_dmg",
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
        "stand_walk_dmg_0": "walk_dmg",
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
        "sit_idle_0": "sit_idle",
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
        "stand_walk_dmg_0": "walk_dmg",
        "stand_walk_smelling_0": "look",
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
        "sit_idle_0": "sit_idle",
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
        "stand_walk_fwd_dmg_0": "walk_dmg",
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
        "sit_idle_0": "sit_idle",
        "sit_eat_0": "eat",
        "sit_stand_up_0": "stand_up",
        "stand_die_0": "die",
    },
    "tushkano": {
        "stand_idle_0": "idle",
        "stand_idle_dmg_0": "idle",
        "stand_walk_fwd_0": "walk",
        "stand_walk_fwd_dmg_0": "walk_dmg",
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
        "sit_idle_0": "sit_idle",
        "sit_eat_0": "eat",
        "sit_stand_up_0": "stand_up",
        "stand_die_0": "die",
    },
}

# Real Metro Exodus FBX clips for lz_forest_god (category -> fbx filename)
FOREST_GOD_FBX_CLIPS = {
    "idle":     "forest_god_new@idle.fbx",
    "walk":     "forest_god_new@walk_fwd.fbx",
    "run":      "forest_god_new@bear_run.fbx",
    "threat":   "forest_god_new@forest_god_roar.fbx",
    "attack":   "forest_god_new@forest_god_walk_attack_idle_l.fbx",
    "attack2":  "forest_god_new@forest_god_walk_attack_idle_r.fbx",
    "look":     "forest_god_new@forest_god_search_01.fbx",
    "lie_down": "forest_god_new@forest_god_sit_in.fbx",
    "sit_idle": "forest_god_new@forest_god_sit_idle.fbx",
    "stand_up": "forest_god_new@forest_god_sit_out.fbx",
    "die":      "forest_god_new@12_valley_bear_death.fbx",
    "fx_f":     "forest_god_new@bear_crit_hit_short_0.fbx",
}

# Mapping between Metro Exodus forest_god_new.fbx bone names and forest_god.glb ValveBiped names
FOREST_GOD_FBX_TO_GLB = {
    "bip_forest_god_pelvis":    "ValveBiped.Bip01_Pelvis",
    "bip_forest_god_spine":     "ValveBiped.Bip01_Spine",
    "bip_forest_god_spine1":    "ValveBiped.Bip01_Spine1",
    "bip_forest_god_spine2":    "ValveBiped.Bip01_Spine2",
    "bip_forest_god_neck":      "ValveBiped.Bip01_Neck1",
    "bip_forest_god_neck1":     "bip_forest_god_neck1",
    "bip_forest_god_head":      "ValveBiped.Bip01_Head1",
    "bip_forest_god_l_clavicle":"ValveBiped.Bip01_L_Clavicle",
    "bip_forest_god_l_upperarm":"ValveBiped.Bip01_L_UpperArm",
    "bip_forest_god_l_forearm": "ValveBiped.Bip01_L_Forearm",
    "bip_forest_god_l_hand":    "ValveBiped.Bip01_L_Hand",
    "bip_forest_god_r_clavicle":"ValveBiped.Bip01_R_Clavicle",
    "bip_forest_god_r_upperarm":"ValveBiped.Bip01_R_UpperArm",
    "bip_forest_god_r_forearm": "ValveBiped.Bip01_R_Forearm",
    "bip_forest_god_r_hand":    "ValveBiped.Bip01_R_Hand",
    "bip_forest_god_l_thigh":   "ValveBiped.Bip01_L_Thigh",
    "bip_forest_god_l_calf":    "ValveBiped.Bip01_L_Calf",
    "bip_forest_god_l_foot":    "ValveBiped.Bip01_L_Foot",
    "bip_forest_god_r_thigh":   "ValveBiped.Bip01_R_Thigh",
    "bip_forest_god_r_calf":    "ValveBiped.Bip01_R_Calf",
    "bip_forest_god_r_foot":    "ValveBiped.Bip01_R_Foot",
    "bip_forest_god_tail":      "bip_forest_god_tail",
    "jaw_forest_god":           "jaw_forest_god",
}

# Helper bones merged first when reducing to <= 58 bones; never protect over primary limbs
MERGE_FIRST_RE = re.compile(
    r"(skin_bone|const_|dyn_|_extra_|_leash_|_toe|_finger|footindex|footmiddle|footpinky|footring|"
    r"handindex|handmiddle|handpinky|handring|handthumb|eye|eyelid|veko|yzik|tongue|lip|brow|cheek|"
    r"chiks|mouth|frown|whisker|moustache|fur|feather|cloth|gear|handle|genital|twist|xtra|brest|belly|"
    r"bones_hshoulder|bones_sholder|bones__upperarm|bones_hand|bones_spine|bones_pelvis|bone_nose|nose_|"
    r"driv_l_|driv_r_)",
    re.IGNORECASE,
)

PROTECT_BONE_RE = re.compile(
    r"(pelvis|spine|chest|neck|head|jaw|tail|wing|clavicle|upperarm|forearm|hand|thigh|calf|"
    r"horselink|foot|front_|hind_|hip_|back_knee|back_foot|arm_|elbow_|ear|uho|ass_1)",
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


def reduce_bones_to_limit(arm_obj, mesh_objs, max_bones=58):
    """Iteratively merge leaf/helper bones into their parent until <= max_bones."""
    if len(arm_obj.data.bones) <= max_bones:
        return

    bpy.context.view_layer.objects.active = arm_obj
    bpy.ops.object.mode_set(mode="EDIT")
    ebones = arm_obj.data.edit_bones

    merges = []
    while len(ebones) > max_bones:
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

        def priority(b):
            nm = b.name
            is_helper = 0 if MERGE_FIRST_RE.search(nm) else 1
            is_protected = 1 if (PROTECT_BONE_RE.search(nm) and not MERGE_FIRST_RE.search(nm)) else 0
            return (is_helper, is_protected, -bone_depth(b), nm)

        leaves.sort(key=priority)
        victim = leaves[0]
        merges.append((victim.name, victim.parent.name))
        ebones.remove(victim)

    bpy.ops.object.mode_set(mode="OBJECT")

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


def bone_world_centroids(arm_obj, mesh_objs):
    """Compute vertex-weighted world centroid for each bone (fallback: bone head_local)."""
    sums = {}
    weights = {}
    for mobj in mesh_objs:
        vg_names = {vg.index: vg.name for vg in mobj.vertex_groups}
        mw = mobj.matrix_world
        for v in mobj.data.vertices:
            wp = mw @ v.co
            for g in v.groups:
                if g.weight > 0.05 and g.group in vg_names:
                    bn = vg_names[g.group]
                    if bn not in sums:
                        sums[bn] = Vector((0.0, 0.0, 0.0))
                        weights[bn] = 0.0
                    sums[bn] += wp * g.weight
                    weights[bn] += g.weight
    out = {}
    for b in arm_obj.data.bones:
        if b.name in sums and weights[b.name] > 1e-4:
            out[b.name] = sums[b.name] / weights[b.name]
        else:
            out[b.name] = arm_obj.matrix_world @ b.head_local
    return out


def compute_facing_y(arm_obj, mesh_objs):
    """Return (head_y - pelvis_y) in Blender world space. Positive = facing +Y (+Z in X-Ray)."""
    centers = bone_world_centroids(arm_obj, mesh_objs)
    names = [b.name for b in arm_obj.data.bones]
    low = {n.lower(): n for n in names}

    def pick_pos(pats):
        for pat in pats:
            for k, orig in low.items():
                if pat in k and not any(x in k for x in ("skin_bone", "head_b", "head_l", "head_r", "head_t")):
                    return centers[orig], orig
        root = next((b.name for b in arm_obj.data.bones if b.parent is None), names[0])
        return centers[root], root

    head_p, head_n = pick_pos(["head1", "head", "jaw", "neck1", "neck"])
    pelv_p, pelv_n = pick_pos(["pelvis", "ass_1", "tail", "spine_0", "dog_spine", "spine"])
    # For nearly upright bipeds (humanimal/librarian), jaw/nose/hand or eye is reliably forward of spine/pelvis
    if abs(head_p.y - pelv_p.y) < 0.05:
        for pat in ("jaw", "nose", "eye", "hand", "toe"):
            for k, orig in low.items():
                if pat in k and "skin_bone" not in k:
                    cand = centers[orig]
                    if abs(cand.y - pelv_p.y) > abs(head_p.y - pelv_p.y):
                        head_p, head_n = cand, orig
    return head_p.y - pelv_p.y, head_n, pelv_n


def orient_and_ground(arm_obj, meshes, scale):
    """Apply scale, orient head toward +Y (X-Ray +Z), center (X,Y)=(0,0), ground min Z=0."""
    arm_obj.scale = (arm_obj.scale.x * scale, arm_obj.scale.y * scale, arm_obj.scale.z * scale)
    bpy.context.view_layer.update()

    def apply_xform(loc=False, rot=False, scl=False):
        bpy.ops.object.select_all(action="DESELECT")
        arm_obj.select_set(True)
        for m in meshes:
            m.select_set(True)
        bpy.context.view_layer.objects.active = arm_obj
        bpy.ops.object.transform_apply(location=loc, rotation=rot, scale=scl)
        bpy.context.view_layer.update()

    apply_xform(loc=False, rot=True, scl=True)

    # Check facing direction; rotate 180 deg around Z if facing -Y
    # Note: glTF imports armatures with rotation_mode == 'QUATERNION', so edit matrix_world directly!
    dy, head_n, pelv_n = compute_facing_y(arm_obj, meshes)
    print(f"  Initial facing dy ({head_n} - {pelv_n}) = {dy:+.4f}")
    if dy < 0.0:
        arm_obj.rotation_mode = "XYZ"
        for m in meshes:
            m.rotation_mode = "XYZ"
        arm_obj.matrix_world = Matrix.Rotation(math.pi, 4, "Z") @ arm_obj.matrix_world
        bpy.context.view_layer.update()
        apply_xform(loc=False, rot=True, scl=False)
        dy2, _, _ = compute_facing_y(arm_obj, meshes)
        print(f"  Rotated 180 deg around Z -> new facing dy = {dy2:+.4f}")
        dy = dy2
    if dy <= 0.0:
        raise RuntimeError(f"Model still not facing +Y after orientation fix: dy={dy}")

    # Center horizontally (X, Y) = (0, 0) and plant lowest vertex at Z = 0
    xs, ys, zs = [], [], []
    for m in meshes:
        mw = m.matrix_world
        for v in m.data.vertices:
            wp = mw @ v.co
            xs.append(wp.x)
            ys.append(wp.y)
            zs.append(wp.z)
    cx = 0.5 * (min(xs) + max(xs))
    cy = 0.5 * (min(ys) + max(ys))
    min_z = min(zs)
    arm_obj.location.x -= cx
    arm_obj.location.y -= cy
    arm_obj.location.z -= min_z
    bpy.context.view_layer.update()
    apply_xform(loc=True, rot=False, scl=False)

    bbox = {
        "width": max(xs) - min(xs),
        "length": max(ys) - min(ys),
        "height": max(zs) - min_z,
        "facing_dy": dy,
    }
    print(f"  Normalized bbox: W={bbox['width']:.2f}m L={bbox['length']:.2f}m H={bbox['height']:.2f}m (shifted by {-cx:+.2f}, {-cy:+.2f}, {-min_z:+.2f})")
    return bbox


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
            if mat is None or mat.name in exported:
                continue
            img = None
            if mat.use_nodes and mat.node_tree:
                for node in mat.node_tree.nodes:
                    if node.type == "TEX_IMAGE" and node.image is not None:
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
                w, h = img.size[0], img.size[1]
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
                res = subprocess.run(cmd, capture_output=True, text=True)
                if res.returncode != 0 or not dds_abs.exists():
                    subprocess.run([
                        "convert", str(png_path),
                        "-resize", f"{target_w}x{target_h}!",
                        "-define", "dds:compression=dxt5",
                        str(dds_abs),
                    ], check=True)

                new_img = bpy.data.images.load(str(dds_abs), check_existing=True)
                if mat.use_nodes and mat.node_tree:
                    nt = mat.node_tree
                    tex_nodes = [n for n in nt.nodes if n.type == "TEX_IMAGE"]
                    bsdf = next((n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"), None)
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

            if hasattr(mat, "xray"):
                mat.xray.eshader = "models\\model"
                mat.xray.cshader = "default"
                mat.xray.gamemtl = "default_object"
                mat.xray.flags_twosided = True

            exported[mat.name] = dds_rel
    return exported


def setup_bone_shapes_and_xray_props(arm_obj, mesh_objs):
    """Give every bone a valid non-zero X-Ray collision shape and mass."""
    bone_pts = {b.name: [] for b in arm_obj.data.bones}
    inv_arm = arm_obj.matrix_world.inverted()
    for mobj in mesh_objs:
        vg_names = {vg.index: vg.name for vg in mobj.vertex_groups}
        mw = inv_arm @ mobj.matrix_world
        for v in mobj.data.vertices:
            best_g, best_w = None, 0.0
            for g in v.groups:
                if g.weight > best_w:
                    best_w, best_g = g.weight, g.group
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
        b.xray.shape.type = "2"  # Sphere
        pts = bone_pts.get(b.name, [])
        if pts:
            center = sum(pts, Vector((0, 0, 0))) / len(pts)
            rad = max(0.06, min(0.65, max((p - center).length for p in pts) * 0.6))
            local_c = b.matrix_local.inverted() @ center
            b.xray.shape.sph_pos = (local_c.x, local_c.y, local_c.z)
            b.xray.shape.sph_rad = rad
        else:
            b.xray.shape.sph_pos = (0.0, 0.0, 0.0)
            b.xray.shape.sph_rad = 0.08
        b.xray.ikjoint.type = "2"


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
    head = pick(["head1", "head", "skull", "neck"], root)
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


# ==============================================================================
# WORLD-SPACE ANATOMICAL RIG MAP & PROCEDURAL ANIMATOR (30 FPS, +Y FORWARD)
# ==============================================================================
# Coordinate convention of normalized armature in Blender:
#   +X = Right, +Y = Forward (maps to +Z in X-Ray), +Z = Up (maps to +Y in X-Ray)
# Right-hand rotations around world axes:
#   +RX (about +X): pitches +Y up toward +Z; swings hanging limb (-Z) FORWARD (+Y)
#                   flexes front forearm forward/up (+RX); flexes hind knee backward/up (-RX)
#   +RY (about +Y): rolls right side down; lifts LEFT wing UP (+Z), drops RIGHT wing DOWN (-Z)
#   +RZ (about +Z): turns LEFT (CCW from above); -RZ turns RIGHT (CW from above)

def _rest_rot_3x3(bone):
    """Pure orthonormal 3x3 rest rotation of bone in armature space."""
    return bone.matrix_local.to_quaternion().to_matrix()


def _world_euler_to_bone_quat(bone, rx_deg=0.0, ry_deg=0.0, rz_deg=0.0):
    """Project a world-space XYZ Euler delta into bone-local quaternion basis."""
    if abs(rx_deg) < 1e-5 and abs(ry_deg) < 1e-5 and abs(rz_deg) < 1e-5:
        return Quaternion((1.0, 0.0, 0.0, 0.0))
    r_w = Euler((math.radians(rx_deg), math.radians(ry_deg), math.radians(rz_deg)), "XYZ").to_matrix()
    m_rest = _rest_rot_3x3(bone)
    r_local = m_rest.inverted() @ r_w @ m_rest
    return r_local.to_quaternion()


def _world_delta_to_bone_loc(bone, dx=0.0, dy=0.0, dz=0.0):
    """Project a world-space translation delta into bone-local location."""
    if abs(dx) < 1e-6 and abs(dy) < 1e-6 and abs(dz) < 1e-6:
        return Vector((0.0, 0.0, 0.0))
    m_rest = _rest_rot_3x3(bone)
    return m_rest.inverted() @ Vector((dx, dy, dz))


def build_rig_map(arm_obj, bbox):
    """Classify every surviving bone of any Metro mutant into anatomical slots."""
    bones = list(arm_obj.data.bones)
    by_low = {b.name.lower(): b.name for b in bones}
    root = next((b.name for b in bones if b.parent is None), bones[0].name)

    def find_all(patterns, exclude=()):
        found = []
        for b in bones:
            ln = b.name.lower()
            if any(ex in ln for ex in exclude):
                continue
            if any(re.search(p, ln) for p in patterns):
                found.append(b.name)
        return found

    def depth(bn):
        d, cur = 0, arm_obj.data.bones[bn]
        while cur.parent is not None:
            d += 1
            cur = cur.parent
        return d

    # Spine chain (ordered root -> chest, excluding root itself and helper bones)
    spines = find_all(
        [r"(?:^|[._])spine\d*$", r"(?:^|[._])chest$"],
        exclude=("bones_spine", "skin_bone", "const_", "driv_", "dyn_", "extra"),
    )
    spines = [b for b in spines if b != root]
    spines.sort(key=depth)

    necks = find_all(
        [r"(?:^|[._])neck\d*$", r"_neck\d*$"],
        exclude=("skin_bone", "const_", "driv_", "dyn_", "_t$", "_b$", "_l$", "_r$", "_tl$", "_tr$", "_bl$", "_br$"),
    )
    necks.sort(key=depth)

    heads = find_all(
        [r"(?:^|[._])head\d*$", r"_head\d*$"],
        exclude=("skin_bone", "const_", "driv_", "dyn_", "_t$", "_b$", "_l$", "_r$", "_tl$", "_tr$"),
    )
    heads.sort(key=depth)
    head = heads[0] if heads else (necks[-1] if necks else (spines[-1] if spines else root))

    jaws = find_all([r"jaw"], exclude=("skin_bone",))
    jaw = jaws[0] if jaws else None

    tails = find_all([r"tail", r"^ass_1$"], exclude=("skin_bone", "const_", "dyn_"))
    tails.sort(key=depth)

    ears_l = find_all([r"(ear_l|l_ear|l_uho)"], exclude=("skin_bone",))
    ears_r = find_all([r"(ear_r|r_ear|r_uho)"], exclude=("skin_bone",))

    def pick_side(pats_l, pats_r):
        bl = find_all(pats_l, exclude=("twist", "skin_bone", "const_", "dyn_", "extra", "bones_"))
        br = find_all(pats_r, exclude=("twist", "skin_bone", "const_", "dyn_", "extra", "bones_"))
        bl.sort(key=depth)
        br.sort(key=depth)
        return (bl[0] if bl else None), (br[0] if br else None)

    fl_clav, fr_clav = pick_side([r"l_clavicle|clavicle_l"], [r"r_clavicle|clavicle_r"])
    fl_up, fr_up     = pick_side([r"l_upperarm|front_l_upper|^arm_l$"], [r"r_upperarm|front_r_upper|^arm_r$"])
    fl_lo, fr_lo     = pick_side([r"l_forearm|front_l_lower|^elbow_l$"], [r"r_forearm|front_r_lower|^elbow_r$"])
    fl_paw, fr_paw   = pick_side([r"l_hand|front_l_paw|^hand_l$"], [r"r_hand|front_r_paw|^hand_r$"])

    hl_up, hr_up     = pick_side([r"l_thigh|hind_l_upper|^hip_l$"], [r"r_thigh|hind_r_upper|^hip_r$"])
    hl_lo, hr_lo     = pick_side([r"l_calf|hind_l_lower|^back_knee_l$"], [r"r_calf|hind_r_lower|^back_knee_r$"])
    hl_hock, hr_hock = pick_side([r"l_horselink"], [r"r_horselink"])
    hl_paw, hr_paw   = pick_side([r"l_foot|hind_l_paw|^back_foot_l$"], [r"r_foot|hind_r_paw|^back_foot_r$"])

    wings_l = sorted(find_all([r"l_wing_"], exclude=("skin_bone",)), key=depth)
    wings_r = sorted(find_all([r"r_wing_"], exclude=("skin_bone",)), key=depth)

    root_z = max(0.10, arm_obj.data.bones[root].head_local.z)
    rig = {
        "root": root,
        "root_z": root_z,
        "height": max(0.20, bbox["height"]),
        "spines": spines,
        "necks": necks,
        "head": head,
        "jaw": jaw,
        "tails": tails,
        "ears_l": ears_l,
        "ears_r": ears_r,
        "front_l": {"clav": fl_clav, "up": fl_up, "lo": fl_lo, "paw": fl_paw},
        "front_r": {"clav": fr_clav, "up": fr_up, "lo": fr_lo, "paw": fr_paw},
        "hind_l":  {"up": hl_up, "lo": hl_lo, "hock": hl_hock, "paw": hl_paw},
        "hind_r":  {"up": hr_up, "lo": hr_lo, "hock": hr_hock, "paw": hr_paw},
        "wings_l": wings_l,
        "wings_r": wings_r,
    }
    print(f"  RigMap: root={root} (z={root_z:.2f}m) spines={len(spines)} necks={len(necks)} head={head} jaw={jaw} "
          f"FL={fl_up}/{fl_lo} HL={hl_up}/{hl_lo} wings={len(wings_l)}/{len(wings_r)}")
    return rig


def _smoothstep(edge0, edge1, x):
    if edge1 <= edge0:
        return 1.0 if x >= edge1 else 0.0
    t = max(0.0, min(1.0, (x - edge0) / (edge1 - edge0)))
    return t * t * (3.0 - 2.0 * t)


def _bell(t, center, half_width):
    """Smooth raised-cosine impulse centered at `center` with half-width `half_width`."""
    d = abs(t - center)
    if d >= half_width:
        return 0.0
    return 0.5 * (1.0 + math.cos(math.pi * d / half_width))


def _quad_leg_angles(phase, stride_up, stride_lo, lift_gain=1.0, is_front=True):
    """Anatomical leg cycle (phase in [0, 2pi]): returns (upper_rx, lower_rx, hock_rx, paw_rx).

    Stance sweeps backward (-RX), swing lifts and reaches forward (+RX) with natural
    elbow (+RX) or knee (-RX) flexion during the forward swing phase so paws clear the ground!
    """
    s = math.sin(phase)
    c = math.cos(phase)
    # Swing phase is when cos(phase) > 0 (leg moving from back to front)
    swing = max(0.0, c) ** 1.4
    up_rx = stride_up * s
    if is_front:
        # Front elbow bends FORWARD (+RX) during swing, straightens slightly on weight plant
        lo_rx = stride_lo * (0.95 * swing - 0.18 * max(0.0, -c)) * lift_gain
        paw_rx = -0.55 * lo_rx - 0.25 * up_rx
        return up_rx, lo_rx, 0.0, paw_rx
    else:
        # Hind knee bends BACKWARD (-RX) during swing, extends on push-off
        lo_rx = -stride_lo * (0.90 * swing - 0.15 * max(0.0, -c)) * lift_gain
        hock_rx = -0.65 * lo_rx
        paw_rx = -0.35 * up_rx - 0.30 * lo_rx
        return up_rx, lo_rx, hock_rx, paw_rx


# Archetype parameter profiles (all amplitudes in degrees / fractions of root_z)
ARCHETYPES = {
    "bear": {
        "biped": False, "knuckle": False, "winged": False,
        "walk_frames": 36, "run_frames": 22, "idle_frames": 90,
        "walk_up_f": 24.0, "walk_lo_f": 32.0, "walk_up_h": 26.0, "walk_lo_h": 34.0,
        "run_up_f": 38.0,  "run_lo_f": 46.0,  "run_up_h": 40.0,  "run_lo_h": 48.0,
        "bob_walk": 0.045, "bob_run": 0.095,  "spine_flex_run": 16.0, "sway_walk": 6.5,
        "gallop_lag": 0.38, "breath_deg": 3.5, "attack_rear": 34.0,
    },
    "bear_cub": {
        "biped": False, "knuckle": False, "winged": False,
        "walk_frames": 28, "run_frames": 18, "idle_frames": 76,
        "walk_up_f": 28.0, "walk_lo_f": 36.0, "walk_up_h": 30.0, "walk_lo_h": 38.0,
        "run_up_f": 42.0,  "run_lo_f": 50.0,  "run_up_h": 44.0,  "run_lo_h": 52.0,
        "bob_walk": 0.055, "bob_run": 0.115,  "spine_flex_run": 18.0, "sway_walk": 8.0,
        "gallop_lag": 0.35, "breath_deg": 4.5, "attack_rear": 28.0,
    },
    "canine": {
        "biped": False, "knuckle": False, "winged": False,
        "walk_frames": 26, "run_frames": 16, "idle_frames": 72,
        "walk_up_f": 30.0, "walk_lo_f": 40.0, "walk_up_h": 32.0, "walk_lo_h": 42.0,
        "run_up_f": 48.0,  "run_lo_f": 58.0,  "run_up_h": 50.0,  "run_lo_h": 58.0,
        "bob_walk": 0.050, "bob_run": 0.130,  "spine_flex_run": 24.0, "sway_walk": 5.5,
        "gallop_lag": 0.30, "breath_deg": 4.0, "attack_rear": 22.0,
    },
    "nosalis": {
        "biped": False, "knuckle": False, "winged": False,
        "walk_frames": 28, "run_frames": 17, "idle_frames": 76,
        "walk_up_f": 28.0, "walk_lo_f": 38.0, "walk_up_h": 30.0, "walk_lo_h": 40.0,
        "run_up_f": 46.0,  "run_lo_f": 54.0,  "run_up_h": 48.0,  "run_lo_h": 56.0,
        "bob_walk": 0.055, "bob_run": 0.135,  "spine_flex_run": 26.0, "sway_walk": 7.5,
        "gallop_lag": 0.32, "breath_deg": 4.5, "attack_rear": 30.0,
    },
    "demon": {
        "biped": False, "knuckle": False, "winged": True,
        "walk_frames": 30, "run_frames": 24, "idle_frames": 84,
        "walk_up_f": 25.0, "walk_lo_f": 34.0, "walk_up_h": 26.0, "walk_lo_h": 36.0,
        "run_up_f": 24.0,  "run_lo_f": 32.0,  "run_up_h": 22.0,  "run_lo_h": 30.0,
        "bob_walk": 0.045, "bob_run": 0.220,  "spine_flex_run": 14.0, "sway_walk": 6.0,
        "gallop_lag": 0.35, "breath_deg": 4.0, "attack_rear": 26.0,
    },
    "librarian": {
        "biped": True, "knuckle": True, "winged": False,
        "walk_frames": 34, "run_frames": 20, "idle_frames": 86,
        "walk_up_f": 28.0, "walk_lo_f": 26.0, "walk_up_h": 26.0, "walk_lo_h": 36.0,
        "run_up_f": 44.0,  "run_lo_f": 42.0,  "run_up_h": 40.0,  "run_lo_h": 50.0,
        "bob_walk": 0.055, "bob_run": 0.110,  "spine_flex_run": 18.0, "sway_walk": 9.0,
        "gallop_lag": 0.42, "breath_deg": 4.5, "attack_rear": 28.0,
    },
    "humanimal": {
        "biped": True, "knuckle": False, "winged": False,
        "walk_frames": 30, "run_frames": 18, "idle_frames": 80,
        "walk_up_f": 26.0, "walk_lo_f": 28.0, "walk_up_h": 30.0, "walk_lo_h": 42.0,
        "run_up_f": 46.0,  "run_lo_f": 48.0,  "run_up_h": 46.0,  "run_lo_h": 58.0,
        "bob_walk": 0.050, "bob_run": 0.095,  "spine_flex_run": 12.0, "sway_walk": 7.5,
        "gallop_lag": 0.50, "breath_deg": 4.0, "attack_rear": 18.0,
    },
    "rat": {
        "biped": False, "knuckle": False, "winged": False,
        "walk_frames": 18, "run_frames": 12, "idle_frames": 56,
        "walk_up_f": 32.0, "walk_lo_f": 42.0, "walk_up_h": 34.0, "walk_lo_h": 44.0,
        "run_up_f": 48.0,  "run_lo_f": 56.0,  "run_up_h": 50.0,  "run_lo_h": 58.0,
        "bob_walk": 0.065, "bob_run": 0.145,  "spine_flex_run": 24.0, "sway_walk": 8.0,
        "gallop_lag": 0.28, "breath_deg": 5.0, "attack_rear": 24.0,
    },
}


def synthesize_procedural_action(arm_obj, rig, archetype, category, action_name):
    """Create a smooth, grounded, 30 FPS anatomical Blender Action for `category`."""
    cfg = ARCHETYPES[archetype]
    root_z = rig["root_z"]
    is_biped = cfg["biped"]
    is_knuckle = cfg["knuckle"]
    is_winged = cfg["winged"]

    # Choose frame count (30 FPS)
    if category == "idle":
        n_frames = cfg["idle_frames"]
    elif category in ("walk", "walk_dmg"):
        n_frames = cfg["walk_frames"] + (6 if category == "walk_dmg" else 0)
    elif category == "run":
        n_frames = cfg["run_frames"]
    elif category in ("turn_l", "turn_r"):
        n_frames = max(18, cfg["walk_frames"] - 4)
    elif category in ("attack", "attack2"):
        n_frames = 28 if archetype in ("bear", "librarian") else 22
    elif category == "threat":
        n_frames = 54
    elif category == "look":
        n_frames = 66
    elif category == "eat":
        n_frames = 44
    elif category in ("lie_down", "stand_up"):
        n_frames = 36
    elif category in ("sleep", "sit_idle"):
        n_frames = 84
    elif category == "die":
        n_frames = 30
    elif category.startswith("fx_"):
        n_frames = 12
    else:
        n_frames = 48

    act = bpy.data.actions.new(name=action_name)
    arm_obj.animation_data_create()
    arm_obj.animation_data.action = act

    # Reset all pose bones
    for pb in arm_obj.pose.bones:
        pb.rotation_mode = "QUATERNION"
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
        pb.scale = Vector((1.0, 1.0, 1.0))

    bones = arm_obj.data.bones
    pbones = arm_obj.pose.bones

    def set_rot(bname, rx=0.0, ry=0.0, rz=0.0):
        if bname and bname in pbones:
            pbones[bname].rotation_quaternion = _world_euler_to_bone_quat(bones[bname], rx, ry, rz)

    def set_root_loc(dx=0.0, dy=0.0, dz=0.0):
        rname = rig["root"]
        pbones[rname].location = _world_delta_to_bone_loc(bones[rname], dx, dy, dz)

    def distribute_chain(chain, total_rx=0.0, total_ry=0.0, total_rz=0.0, weights=None):
        if not chain:
            return
        n = len(chain)
        if weights is None:
            ws = [1.0 / n] * n
        else:
            s = sum(weights[:n]) or 1.0
            ws = [w / s for w in weights[:n]]
        for bn, w in zip(chain, ws):
            set_rot(bn, total_rx * w, total_ry * w, total_rz * w)

    def set_front(side, up_rx, lo_rx, paw_rx=0.0, up_ry=0.0, up_rz=0.0, clav_rx=0.0):
        limb = rig["front_l" if side == "l" else "front_r"]
        if limb["clav"]:
            set_rot(limb["clav"], clav_rx, 0.0, 0.0)
        if limb["up"]:
            set_rot(limb["up"], up_rx, up_ry, up_rz)
        if limb["lo"]:
            set_rot(limb["lo"], lo_rx, 0.0, 0.0)
        if limb["paw"]:
            set_rot(limb["paw"], paw_rx, 0.0, 0.0)

    def set_hind(side, up_rx, lo_rx, hock_rx=0.0, paw_rx=0.0, up_ry=0.0, up_rz=0.0):
        limb = rig["hind_l" if side == "l" else "hind_r"]
        if limb["up"]:
            set_rot(limb["up"], up_rx, up_ry, up_rz)
        if limb["lo"]:
            set_rot(limb["lo"], lo_rx, 0.0, 0.0)
        if limb["hock"]:
            set_rot(limb["hock"], hock_rx, 0.0, 0.0)
        if limb["paw"]:
            set_rot(limb["paw"], paw_rx, 0.0, 0.0)

    def set_wings(flap_deg, sweep_deg=0.0, fold_deg=0.0):
        """Left wing: +RY lifts up; Right wing: -RY lifts up."""
        wl, wr = rig["wings_l"], rig["wings_r"]
        if wl:
            set_rot(wl[0], sweep_deg, +flap_deg, -fold_deg * 0.5)
            if len(wl) > 1:
                set_rot(wl[1], sweep_deg * 0.3, +flap_deg * 0.45 - fold_deg * 0.6, 0.0)
            for wb in wl[2:]:
                set_rot(wb, 0.0, +flap_deg * 0.20 - fold_deg * 0.4, 0.0)
        if wr:
            set_rot(wr[0], sweep_deg, -flap_deg, +fold_deg * 0.5)
            if len(wr) > 1:
                set_rot(wr[1], sweep_deg * 0.3, -flap_deg * 0.45 + fold_deg * 0.6, 0.0)
            for wb in wr[2:]:
                set_rot(wb, 0.0, -flap_deg * 0.20 + fold_deg * 0.4, 0.0)

    def set_tail(pitch_deg, sway_deg, phase_rad=0.0):
        tails = rig["tails"]
        for idx, bn in enumerate(tails):
            lag = phase_rad - idx * 0.65
            amp = 1.0 + 0.35 * idx
            set_rot(bn, pitch_deg / max(1, len(tails)), 0.0, sway_deg * amp * math.sin(lag) / max(1, len(tails)))

    def set_ears(pitch_deg, spread_deg=0.0):
        for bn in rig["ears_l"]:
            set_rot(bn, pitch_deg, +spread_deg, 0.0)
        for bn in rig["ears_r"]:
            set_rot(bn, pitch_deg, -spread_deg, 0.0)

    # Track animated bones to keyframe cleanly
    animated_bones = set()
    for slot in ("root", "head", "jaw"):
        if rig[slot]:
            animated_bones.add(rig[slot])
    for lst in ("spines", "necks", "tails", "ears_l", "ears_r", "wings_l", "wings_r"):
        animated_bones.update(rig[lst])
    for limb in ("front_l", "front_r", "hind_l", "hind_r"):
        for v in rig[limb].values():
            if v:
                animated_bones.add(v)
    animated_bones = [b for b in animated_bones if b in pbones]

    for f in range(n_frames + 1):
        t = f / float(n_frames)        # [0.0 .. 1.0]
        tau = 2.0 * math.pi * t        # [0 .. 2pi]

        # Reset frame
        for bn in animated_bones:
            pbones[bn].rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        set_root_loc(0.0, 0.0, 0.0)

        # ---- IDLE ------------------------------------------------------------
        if category == "idle":
            br = math.sin(tau)
            br2 = math.sin(2.0 * tau)
            look_yaw = 14.0 * math.sin(tau - 0.5) * (0.6 + 0.4 * math.cos(2.0 * tau))
            look_pitch = 4.0 * math.sin(2.0 * tau + 0.3)
            set_root_loc(0.0, 0.0, root_z * 0.015 * br)
            set_rot(rig["root"], 1.2 * br, 1.5 * math.sin(tau), 0.0)
            distribute_chain(rig["spines"], cfg["breath_deg"] * br, 0.0, 2.5 * math.sin(tau))
            distribute_chain(rig["necks"], -0.4 * cfg["breath_deg"] * br + 0.35 * look_pitch, 0.0, 0.45 * look_yaw)
            set_rot(rig["head"], 0.65 * look_pitch, 2.5 * math.sin(tau), 0.55 * look_yaw)
            if rig["jaw"]:
                set_rot(rig["jaw"], -4.5 * (0.5 + 0.5 * br2))
            set_tail(-4.0 + 3.0 * br, 14.0, tau)
            set_ears(5.0 * br2, 4.0 * br)
            if is_biped and not is_knuckle:
                # Subtle feral crouched idle sway on arms
                set_front("l", 14.0 + 3.0 * br, 24.0 + 4.0 * br, 0.0, up_ry=-8.0)
                set_front("r", 14.0 - 3.0 * br, 24.0 - 4.0 * br, 0.0, up_ry=+8.0)
                set_hind("l", 6.0, -12.0, 0.0, 6.0)
                set_hind("r", 6.0, -12.0, 0.0, 6.0)
            elif is_winged:
                set_wings(flap_deg=-26.0 + 6.0 * br, sweep_deg=-10.0, fold_deg=24.0)

        # ---- WALK / WALK_DMG -------------------------------------------------
        elif category in ("walk", "walk_dmg"):
            limp = 1.0 if category == "walk_dmg" else 0.0
            s_gain = 0.78 if limp else 1.0
            bob = root_z * cfg["bob_walk"] * (math.sin(2.0 * tau) - 0.35 * limp * max(0.0, math.sin(tau)))
            set_root_loc(0.0, 0.0, bob)
            sway_rz = cfg["sway_walk"] * math.sin(tau)
            roll_ry = (3.5 + 4.0 * limp) * math.cos(tau)
            pitch_rx = 2.5 * math.sin(2.0 * tau) - (6.0 * limp)
            set_rot(rig["root"], pitch_rx, roll_ry, sway_rz)
            distribute_chain(rig["spines"], -2.0 * math.sin(2.0 * tau) - 5.0 * limp, -0.5 * roll_ry, -1.2 * sway_rz)
            distribute_chain(rig["necks"], 2.0 * math.sin(2.0 * tau) + 3.0 * limp, 0.0, 0.45 * sway_rz)
            set_rot(rig["head"], -2.5 * math.sin(2.0 * tau), -0.4 * roll_ry, -0.35 * sway_rz)
            if rig["jaw"]:
                set_rot(rig["jaw"], -5.0 - 4.0 * max(0.0, math.sin(tau)))
            set_tail(-3.0, 18.0, tau)
            set_ears(4.0 * math.sin(2.0 * tau))

            if is_biped and not is_knuckle:
                # Feral crouched biped walk: opposite arm/leg swing
                fl_u, fl_l, _, fl_p = _quad_leg_angles(tau + math.pi, cfg["walk_up_f"] * s_gain, cfg["walk_lo_f"] * s_gain, 0.8, True)
                fr_u, fr_l, _, fr_p = _quad_leg_angles(tau,           cfg["walk_up_f"] * s_gain, cfg["walk_lo_f"] * s_gain, 0.8, True)
                hl_u, hl_l, hl_k, hl_p = _quad_leg_angles(tau,           cfg["walk_up_h"] * s_gain, cfg["walk_lo_h"] * s_gain, 1.0, False)
                hr_u, hr_l, hr_k, hr_p = _quad_leg_angles(tau + math.pi, cfg["walk_up_h"] * s_gain, cfg["walk_lo_h"] * s_gain, 1.0, False)
                set_front("l", 12.0 + fl_u, 22.0 + max(0.0, fl_l), fl_p * 0.4, up_ry=-7.0)
                set_front("r", 12.0 + fr_u, 22.0 + max(0.0, fr_l), fr_p * 0.4, up_ry=+7.0)
                set_hind("l", hl_u, hl_l, hl_k, hl_p)
                set_hind("r", hr_u, hr_l, hr_k, hr_p)
            else:
                # 4-beat natural quadruped diagonal walk (FL: 0, HR: pi*0.5, FR: pi, HL: pi*1.5)
                # (or knuckle-walker gorilla gait for Librarian)
                ph_fl = tau
                ph_hr = tau + 0.45 * math.pi
                ph_fr = tau + math.pi
                ph_hl = tau + 1.45 * math.pi
                fl_u, fl_l, _, fl_p = _quad_leg_angles(ph_fl, cfg["walk_up_f"] * s_gain, cfg["walk_lo_f"] * s_gain, 1.0, True)
                fr_u, fr_l, _, fr_p = _quad_leg_angles(ph_fr, cfg["walk_up_f"] * s_gain * (1.0 - 0.35 * limp), cfg["walk_lo_f"] * s_gain, 1.0, True)
                hl_u, hl_l, hl_k, hl_p = _quad_leg_angles(ph_hl, cfg["walk_up_h"] * s_gain, cfg["walk_lo_h"] * s_gain, 1.0, False)
                hr_u, hr_l, hr_k, hr_p = _quad_leg_angles(ph_hr, cfg["walk_up_h"] * s_gain, cfg["walk_lo_h"] * s_gain, 1.0, False)
                set_front("l", fl_u, fl_l, fl_p, clav_rx=0.22 * fl_u)
                set_front("r", fr_u, fr_l, fr_p, clav_rx=0.22 * fr_u)
                set_hind("l", hl_u, hl_l, hl_k, hl_p)
                set_hind("r", hr_u, hr_l, hr_k, hr_p)
                if is_winged:
                    # Wings folded neatly on back with subtle walk bounce
                    set_wings(flap_deg=-22.0 + 7.0 * math.sin(2.0 * tau), sweep_deg=-12.0, fold_deg=22.0)

        # ---- RUN (BOUNDING GALLOP / DEMON FLIGHT / FERAL SPRINT) -------------
        elif category == "run":
            if is_winged:
                # Demon: powerful rhythmic wingbeat flight!
                flap = 48.0 * math.sin(tau) + 8.0 * math.sin(2.0 * tau)
                lift_z = root_z * (0.28 + cfg["bob_run"] * math.sin(tau - 0.65))
                set_root_loc(0.0, 0.0, lift_z)
                set_rot(rig["root"], -10.0 + 7.0 * math.sin(tau - 0.5), 3.0 * math.sin(tau), 0.0)
                distribute_chain(rig["spines"], 10.0 * math.sin(tau - 0.3), 0.0, 0.0)
                distribute_chain(rig["necks"], 12.0 - 5.0 * math.sin(tau), 0.0, 0.0)
                set_rot(rig["head"], 10.0 - 4.0 * math.sin(tau), 0.0, 0.0)
                if rig["jaw"]:
                    set_rot(rig["jaw"], -12.0 - 8.0 * max(0.0, math.sin(tau)))
                set_wings(flap_deg=flap, sweep_deg=14.0 * math.cos(tau), fold_deg=4.0 * max(0.0, math.sin(tau)))
                # Tuck legs aerodynamically in flight with trailing motion
                set_front("l", -28.0 + 6.0 * math.sin(tau), 48.0, -15.0)
                set_front("r", -28.0 + 6.0 * math.sin(tau), 48.0, -15.0)
                set_hind("l", -34.0 + 8.0 * math.sin(tau - 0.4), -26.0, 20.0, -25.0)
                set_hind("r", -34.0 + 8.0 * math.sin(tau - 0.4), -26.0, 20.0, -25.0)
                set_tail(-8.0 + 8.0 * math.sin(tau - 0.8), 10.0, tau)
            elif is_biped and not is_knuckle:
                # Humanimal: aggressive forward-leaning feral sprint
                bob = root_z * cfg["bob_run"] * math.sin(2.0 * tau)
                set_root_loc(0.0, 0.0, bob - root_z * 0.06)
                set_rot(rig["root"], -16.0 + 4.0 * math.sin(2.0 * tau), 5.0 * math.sin(tau), 8.0 * math.cos(tau))
                distribute_chain(rig["spines"], -14.0 + 5.0 * math.sin(2.0 * tau), 0.0, -12.0 * math.cos(tau))
                distribute_chain(rig["necks"], 18.0, 0.0, 4.0 * math.cos(tau))
                set_rot(rig["head"], 14.0 - 4.0 * math.sin(2.0 * tau), 0.0, 0.0)
                if rig["jaw"]:
                    set_rot(rig["jaw"], -14.0 - 6.0 * math.sin(2.0 * tau))
                fl_u, fl_l, _, fl_p = _quad_leg_angles(tau + math.pi, cfg["run_up_f"], cfg["run_lo_f"], 1.0, True)
                fr_u, fr_l, _, fr_p = _quad_leg_angles(tau,           cfg["run_up_f"], cfg["run_lo_f"], 1.0, True)
                hl_u, hl_l, hl_k, hl_p = _quad_leg_angles(tau,           cfg["run_up_h"], cfg["run_lo_h"], 1.1, False)
                hr_u, hr_l, hr_k, hr_p = _quad_leg_angles(tau + math.pi, cfg["run_up_h"], cfg["run_lo_h"], 1.1, False)
                set_front("l", 18.0 + fl_u, 36.0 + max(0.0, fl_l), fl_p * 0.3, up_ry=-10.0)
                set_front("r", 18.0 + fr_u, 36.0 + max(0.0, fr_l), fr_p * 0.3, up_ry=+10.0)
                set_hind("l", hl_u, hl_l, hl_k, hl_p)
                set_hind("r", hr_u, hr_l, hr_k, hr_p)
            else:
                # Quadruped / Knuckle-walker dynamic rotary gallop!
                # Front pair leads slightly staggered; hind pair drives ~180 deg offset with spine flexion!
                lag = cfg["gallop_lag"]
                bob = root_z * cfg["bob_run"] * (math.sin(tau) + 0.25 * math.sin(2.0 * tau))
                set_root_loc(0.0, 0.0, bob)
                pitch = 11.0 * math.cos(tau)
                set_rot(rig["root"], pitch, 3.0 * math.sin(tau), 3.0 * math.sin(tau))
                # Spine flexes/extends dramatically in gallop
                distribute_chain(rig["spines"], -cfg["spine_flex_run"] * math.cos(tau), 0.0, 0.0)
                distribute_chain(rig["necks"], 0.45 * cfg["spine_flex_run"] * math.cos(tau) + 4.0, 0.0, 0.0)
                set_rot(rig["head"], -5.0 * math.cos(tau) + 4.0, 0.0, 0.0)
                if rig["jaw"]:
                    set_rot(rig["jaw"], -12.0 - 8.0 * max(0.0, math.sin(tau)))
                set_tail(10.0 * math.cos(tau), 12.0, tau)
                set_ears(-10.0 + 6.0 * math.sin(tau))

                fl_u, fl_l, _, fl_p = _quad_leg_angles(tau,                   cfg["run_up_f"], cfg["run_lo_f"], 1.15, True)
                fr_u, fr_l, _, fr_p = _quad_leg_angles(tau + lag,             cfg["run_up_f"], cfg["run_lo_f"], 1.15, True)
                hl_u, hl_l, hl_k, hl_p = _quad_leg_angles(tau + math.pi,      cfg["run_up_h"], cfg["run_lo_h"], 1.15, False)
                hr_u, hr_l, hr_k, hr_p = _quad_leg_angles(tau + math.pi + lag, cfg["run_up_h"], cfg["run_lo_h"], 1.15, False)
                set_front("l", fl_u, fl_l, fl_p, clav_rx=0.28 * fl_u)
                set_front("r", fr_u, fr_l, fr_p, clav_rx=0.28 * fr_u)
                set_hind("l", hl_u, hl_l, hl_k, hl_p)
                set_hind("r", hr_u, hr_l, hr_k, hr_p)

        # ---- TURN LEFT / TURN RIGHT (no root yaw accumulation!) --------------
        elif category in ("turn_l", "turn_r"):
            sgn = +1.0 if category == "turn_l" else -1.0
            step = math.sin(tau)
            bob = root_z * 0.032 * abs(math.sin(tau))
            set_root_loc(0.0, 0.0, bob)
            # Lean gently into turn, curve spine & lead with head while feet step cleanly
            set_rot(rig["root"], 0.0, -5.0 * sgn, 4.0 * sgn * math.sin(tau))
            distribute_chain(rig["spines"], 0.0, -3.0 * sgn, 16.0 * sgn)
            distribute_chain(rig["necks"], 0.0, 0.0, 14.0 * sgn)
            set_rot(rig["head"], 2.0, 4.0 * sgn, 16.0 * sgn)
            set_tail(-3.0, 16.0 * sgn, tau)
            fl_u, fl_l, _, fl_p = _quad_leg_angles(tau,           16.0, 26.0, 1.0, True)
            fr_u, fr_l, _, fr_p = _quad_leg_angles(tau + math.pi, 16.0, 26.0, 1.0, True)
            hl_u, hl_l, hl_k, hl_p = _quad_leg_angles(tau + math.pi, 15.0, 24.0, 1.0, False)
            hr_u, hr_l, hr_k, hr_p = _quad_leg_angles(tau,           15.0, 24.0, 1.0, False)
            set_front("l", fl_u, fl_l, fl_p, up_rz=8.0 * sgn * step)
            set_front("r", fr_u, fr_l, fr_p, up_rz=8.0 * sgn * step)
            set_hind("l", hl_u, hl_l, hl_k, hl_p, up_rz=-6.0 * sgn * step)
            set_hind("r", hr_u, hr_l, hr_k, hr_p, up_rz=-6.0 * sgn * step)
            if is_winged:
                set_wings(flap_deg=-16.0 + 14.0 * abs(step), sweep_deg=-6.0, fold_deg=14.0)

        # ---- ATTACK (primary right paw swipe / bite lunge, peak at t=0.45) ---
        elif category == "attack":
            wind = _bell(t, 0.20, 0.20)
            hit  = _bell(t, 0.46, 0.22)
            rec  = _bell(t, 0.72, 0.24)
            rear = cfg["attack_rear"]
            set_root_loc(0.0, root_z * (0.14 * hit - 0.06 * wind), root_z * (0.09 * wind - 0.04 * hit))
            set_rot(rig["root"], rear * 0.45 * wind - 12.0 * hit, -6.0 * wind + 8.0 * hit, -12.0 * wind + 16.0 * hit)
            distribute_chain(rig["spines"], rear * 0.65 * wind - 22.0 * hit, 0.0, -14.0 * wind + 20.0 * hit)
            distribute_chain(rig["necks"], -8.0 * wind + 14.0 * hit, 0.0, 6.0 * hit)
            set_rot(rig["head"], 12.0 * wind - 18.0 * hit, 0.0, 10.0 * hit)
            if rig["jaw"]:
                set_rot(rig["jaw"], -34.0 * max(wind, hit) + 12.0 * rec)
            set_tail(16.0 * wind - 10.0 * hit, 18.0, tau)
            # Right arm winds high & slashes fiercely across; left plants/braces
            set_front("r", 62.0 * wind + 28.0 * hit, 52.0 * wind - 18.0 * hit, -18.0 * hit, up_ry=+22.0 * wind - 14.0 * hit, up_rz=-18.0 * wind + 28.0 * hit)
            set_front("l", 18.0 * wind - 14.0 * hit, 24.0 * wind + 16.0 * hit, 0.0, up_ry=-8.0 * wind)
            set_hind("l", -14.0 * wind + 18.0 * hit, -24.0 * wind, 12.0 * wind, 0.0)
            set_hind("r", -18.0 * wind + 12.0 * hit, -28.0 * wind, 14.0 * wind, 0.0)
            if is_winged:
                set_wings(flap_deg=26.0 * wind - 14.0 * hit, sweep_deg=18.0 * hit, fold_deg=6.0)

        # ---- ATTACK2 (heavy double-paw slam / leaping bite, peak at t=0.48) --
        elif category == "attack2":
            wind = _bell(t, 0.22, 0.22)
            hit  = _bell(t, 0.50, 0.22)
            rear = cfg["attack_rear"] * 1.25
            set_root_loc(0.0, root_z * (0.20 * hit - 0.08 * wind), root_z * (0.18 * wind - 0.08 * hit))
            set_rot(rig["root"], rear * 0.55 * wind - 18.0 * hit, 0.0, 0.0)
            distribute_chain(rig["spines"], rear * 0.75 * wind - 28.0 * hit, 0.0, 0.0)
            distribute_chain(rig["necks"], 10.0 * wind - 16.0 * hit, 0.0, 0.0)
            set_rot(rig["head"], 16.0 * wind - 22.0 * hit, 0.0, 0.0)
            if rig["jaw"]:
                set_rot(rig["jaw"], -40.0 * max(wind, hit))
            set_tail(22.0 * wind - 14.0 * hit, 14.0, tau)
            # Both front limbs rear overhead then slam forward & down
            set_front("l", 68.0 * wind + 34.0 * hit, 48.0 * wind - 12.0 * hit, -20.0 * hit, up_ry=-22.0 * wind + 10.0 * hit)
            set_front("r", 68.0 * wind + 34.0 * hit, 48.0 * wind - 12.0 * hit, -20.0 * hit, up_ry=+22.0 * wind - 10.0 * hit)
            set_hind("l", -22.0 * wind + 26.0 * hit, -34.0 * wind, 18.0 * wind, 0.0)
            set_hind("r", -22.0 * wind + 26.0 * hit, -34.0 * wind, 18.0 * wind, 0.0)
            if is_winged:
                set_wings(flap_deg=44.0 * wind - 24.0 * hit, sweep_deg=20.0 * hit, fold_deg=0.0)

        # ---- THREAT / ROAR / HOWL --------------------------------------------
        elif category == "threat":
            rise = _smoothstep(0.0, 0.25, t) * (1.0 - _smoothstep(0.75, 1.0, t))
            tremble = math.sin(10.0 * tau) * rise
            rear = cfg["attack_rear"] * 0.95
            set_root_loc(0.0, 0.0, root_z * 0.12 * rise)
            set_rot(rig["root"], rear * 0.45 * rise, 2.0 * tremble, 0.0)
            distribute_chain(rig["spines"], rear * 0.65 * rise + 2.5 * tremble, 0.0, 3.0 * tremble)
            distribute_chain(rig["necks"], 16.0 * rise, 0.0, 0.0)
            set_rot(rig["head"], 22.0 * rise + 3.0 * tremble, 0.0, 5.0 * math.sin(3.0 * tau) * rise)
            if rig["jaw"]:
                set_rot(rig["jaw"], -42.0 * rise - 4.0 * abs(tremble))
            set_front("l", 34.0 * rise, 36.0 * rise, 0.0, up_ry=-24.0 * rise)
            set_front("r", 34.0 * rise, 36.0 * rise, 0.0, up_ry=+24.0 * rise)
            set_hind("l", -14.0 * rise, -18.0 * rise, 10.0 * rise, 0.0)
            set_hind("r", -14.0 * rise, -18.0 * rise, 10.0 * rise, 0.0)
            set_ears(-18.0 * rise)
            set_tail(14.0 * rise, 20.0, 2.0 * tau)
            if is_winged:
                set_wings(flap_deg=48.0 * rise + 6.0 * tremble, sweep_deg=12.0 * rise, fold_deg=0.0)

        # ---- LOOK / SNIFF ----------------------------------------------------
        elif category == "look":
            dip = _smoothstep(0.0, 0.20, t) * (1.0 - _smoothstep(0.80, 1.0, t))
            scan = math.sin(2.0 * tau) * dip
            sniff = math.sin(6.0 * tau) * dip
            set_root_loc(0.0, 0.0, -root_z * 0.08 * dip)
            set_rot(rig["root"], -10.0 * dip, 2.5 * scan, 0.0)
            distribute_chain(rig["spines"], -14.0 * dip, 0.0, 10.0 * scan)
            distribute_chain(rig["necks"], -18.0 * dip + 3.0 * sniff, 0.0, 14.0 * scan)
            set_rot(rig["head"], -12.0 * dip + 5.0 * sniff, 4.0 * scan, 22.0 * scan)
            if rig["jaw"]:
                set_rot(rig["jaw"], -4.0 - 4.0 * abs(sniff))
            set_front("l", 10.0 * dip, 18.0 * dip)
            set_front("r", 10.0 * dip, 18.0 * dip)
            set_ears(10.0 * dip + 4.0 * sniff)
            set_tail(-4.0, 16.0, tau)
            if is_winged:
                set_wings(flap_deg=-24.0, sweep_deg=-10.0, fold_deg=24.0)

        # ---- EAT / FEED ------------------------------------------------------
        elif category == "eat":
            chew = math.sin(4.0 * tau)
            tug = math.sin(2.0 * tau)
            set_root_loc(0.0, 0.0, -root_z * 0.16)
            set_rot(rig["root"], -18.0 + 3.0 * tug, 0.0, 0.0)
            distribute_chain(rig["spines"], -20.0 + 4.0 * tug, 0.0, 4.0 * math.sin(tau))
            distribute_chain(rig["necks"], -24.0 + 7.0 * tug, 0.0, 5.0 * math.sin(tau))
            set_rot(rig["head"], -16.0 + 10.0 * tug, 4.0 * math.sin(tau), 6.0 * math.sin(tau))
            if rig["jaw"]:
                set_rot(rig["jaw"], -16.0 - 14.0 * (0.5 + 0.5 * chew))
            set_front("l", 16.0, 28.0, -10.0, up_ry=-8.0)
            set_front("r", 16.0, 28.0, -10.0, up_ry=+8.0)
            set_hind("l", 10.0, -22.0, 12.0, 0.0)
            set_hind("r", 10.0, -22.0, 12.0, 0.0)
            set_tail(-6.0, 10.0, tau)
            if is_winged:
                set_wings(flap_deg=-26.0, sweep_deg=-12.0, fold_deg=26.0)

        # ---- LIE_DOWN / SLEEP / SIT_IDLE / STAND_UP --------------------------
        elif category in ("lie_down", "sleep", "sit_idle", "stand_up"):
            if category == "lie_down":
                p = _smoothstep(0.0, 1.0, t)
                br = 0.0
            elif category == "stand_up":
                p = 1.0 - _smoothstep(0.0, 1.0, t)
                br = 0.0
            elif category == "sit_idle":
                p = 0.62
                br = math.sin(tau)
            else:  # sleep
                p = 1.0
                br = math.sin(tau)
            drop = -root_z * 0.52 * p + root_z * 0.015 * br
            set_root_loc(0.0, 0.0, drop)
            set_rot(rig["root"], -8.0 * p + 1.5 * br, 6.0 * p, 0.0)
            distribute_chain(rig["spines"], -10.0 * p + 4.0 * br, 0.0, 10.0 * p)
            distribute_chain(rig["necks"], -14.0 * p, 0.0, 14.0 * p)
            set_rot(rig["head"], -12.0 * p + 2.0 * br, 8.0 * p, 14.0 * p)
            if rig["jaw"]:
                set_rot(rig["jaw"], -3.0 - 3.0 * (0.5 + 0.5 * br))
            set_front("l", 48.0 * p, 58.0 * p, -20.0 * p, up_ry=-14.0 * p)
            set_front("r", 42.0 * p, 54.0 * p, -20.0 * p, up_ry=+14.0 * p)
            set_hind("l", 48.0 * p, -76.0 * p, 40.0 * p, -16.0 * p, up_ry=-10.0 * p)
            set_hind("r", 44.0 * p, -72.0 * p, 38.0 * p, -16.0 * p, up_ry=+10.0 * p)
            set_tail(-12.0 * p, 4.0, tau)
            if is_winged:
                set_wings(flap_deg=-32.0 * p + 3.0 * br, sweep_deg=-16.0 * p, fold_deg=34.0 * p)

        # ---- FX HIT REACTION (short crisp recoil, NEVER death collapse!) -----
        elif category.startswith("fx_"):
            imp = _bell(t, 0.30, 0.30)
            if category == "fx_b":
                px, rz = -14.0 * imp, 0.0
            elif category == "fx_l":
                px, rz = 6.0 * imp, -18.0 * imp
            elif category == "fx_r":
                px, rz = 6.0 * imp, +18.0 * imp
            else:  # fx_f / fx_run
                px, rz = 16.0 * imp, 5.0 * imp
            set_root_loc(0.0, -root_z * 0.05 * imp, -root_z * 0.03 * imp)
            set_rot(rig["root"], px * 0.4, -rz * 0.3, rz * 0.4)
            distribute_chain(rig["spines"], px * 0.8, 0.0, rz * 0.7)
            distribute_chain(rig["necks"], px * 0.6, 0.0, rz * 0.5)
            set_rot(rig["head"], px * 0.9, -rz * 0.4, rz * 0.8)
            if rig["jaw"]:
                set_rot(rig["jaw"], -22.0 * imp)
            if is_winged:
                set_wings(flap_deg=-12.0 + 18.0 * imp, sweep_deg=-8.0, fold_deg=14.0)

        # ---- DIE (dramatic collapse onto side, holds final ground pose) ------
        elif category == "die":
            stagger = _bell(t, 0.16, 0.16)
            fall = _smoothstep(0.18, 0.82, t)
            settle = _smoothstep(0.70, 1.0, t)
            drop = -root_z * 0.68 * fall
            set_root_loc(0.0, -root_z * 0.10 * stagger, drop)
            # Roll onto side (~76 deg) as body drops to the ground
            set_rot(rig["root"], 16.0 * stagger - 12.0 * fall, 76.0 * fall, -14.0 * fall)
            distribute_chain(rig["spines"], 14.0 * stagger - 10.0 * fall, 8.0 * settle, -12.0 * fall)
            distribute_chain(rig["necks"], 12.0 * stagger - 16.0 * fall, 10.0 * settle, -10.0 * fall)
            set_rot(rig["head"], 14.0 * stagger - 18.0 * fall, 12.0 * settle, -14.0 * fall)
            if rig["jaw"]:
                set_rot(rig["jaw"], -28.0 * stagger - 16.0 * fall)
            set_front("l", 32.0 * fall, 24.0 * fall, 0.0, up_ry=-26.0 * fall)
            set_front("r", -18.0 * fall, 38.0 * fall, 0.0, up_ry=+18.0 * fall)
            set_hind("l", 26.0 * fall, -38.0 * fall, 18.0 * fall, 0.0, up_ry=-20.0 * fall)
            set_hind("r", -16.0 * fall, -28.0 * fall, 14.0 * fall, 0.0, up_ry=+14.0 * fall)
            set_tail(-10.0 * fall, 0.0, 0.0)
            if is_winged:
                set_wings(flap_deg=24.0 * stagger - 36.0 * fall, sweep_deg=-20.0 * fall, fold_deg=18.0 * fall)

        # Insert keyframes at frame `f`
        for bn in animated_bones:
            pb = pbones[bn]
            pb.keyframe_insert(data_path="rotation_quaternion", frame=f)
        pbones[rig["root"]].keyframe_insert(data_path="location", frame=f)

    # Set linear/smooth interpolation cleanly across all FCurves
    for fc in act.fcurves:
        for kp in fc.keyframe_points:
            kp.interpolation = "LINEAR"
        fc.update()

    return act


# ==============================================================================
# REAL METRO EXODUS FBX RETARGETER FOR lz_forest_god
# ==============================================================================
def try_import_forest_god_fbx_action(arm_obj, rig, fbx_path, action_name):
    """Transfer a real Metro Exodus FBX animation onto the normalized +Y forest_god armature.

    Returns a Blender Action on success, or None to trigger graceful procedural fallback.
    """
    if not fbx_path.exists():
        return None

    before_objs = set(bpy.data.objects)
    before_acts = set(bpy.data.actions)
    try:
        bpy.ops.import_scene.fbx(filepath=str(fbx_path), use_anim=True, ignore_leaf_bones=False)
    except Exception as exc:
        print(f"  [fbx] import failed for {fbx_path.name}: {exc}")
        return None

    new_objs = [o for o in bpy.data.objects if o not in before_objs]
    new_acts = [a for a in bpy.data.actions if a not in before_acts]
    fbx_arm = next((o for o in new_objs if o.type == "ARMATURE"), None)
    fbx_act = (fbx_arm.animation_data.action if fbx_arm and fbx_arm.animation_data else None) or (new_acts[0] if new_acts else None)

    def cleanup():
        for o in new_objs:
            if o.name in bpy.data.objects:
                bpy.data.objects.remove(o, do_unlink=True)
        for a in new_acts:
            if a.name in bpy.data.actions:
                bpy.data.actions.remove(a, do_unlink=True)

    if fbx_arm is None or fbx_act is None:
        cleanup()
        return None

    # Map FBX bone name -> target arm_obj bone name
    tgt_bones = {b.name: b for b in arm_obj.data.bones}
    tgt_low = {b.name.lower(): b.name for b in arm_obj.data.bones}
    bone_map = {}  # fbx_bone_name -> tgt_bone_name
    for fb in fbx_arm.data.bones:
        fl = fb.name.lower()
        if fl in FOREST_GOD_FBX_TO_GLB and FOREST_GOD_FBX_TO_GLB[fl] in tgt_bones:
            bone_map[fb.name] = FOREST_GOD_FBX_TO_GLB[fl]
        elif fb.name in tgt_bones:
            bone_map[fb.name] = fb.name
        elif fl in tgt_low:
            bone_map[fb.name] = tgt_low[fl]

    if len(bone_map) < 12:
        print(f"  [fbx] too few matched bones ({len(bone_map)}) in {fbx_path.name}")
        cleanup()
        return None

    # Determine FBX facing alignment in world space so FBX +forward matches target +Y
    fbx_mw = fbx_arm.matrix_world.copy()
    fbx_mw_rot = fbx_mw.to_quaternion().to_matrix()

    def fbx_rest_pos(names):
        for n in names:
            for fb in fbx_arm.data.bones:
                if fb.name.lower() == n:
                    return fbx_mw @ fb.head_local
        return None

    p_head = fbx_rest_pos(["bip_forest_god_head", "valvebiped.bip01_head1"])
    p_pelv = fbx_rest_pos(["bip_forest_god_pelvis", "valvebiped.bip01_pelvis"])
    if p_head is None or p_pelv is None:
        cleanup()
        return None

    fwd_vec = Vector((p_head.x - p_pelv.x, p_head.y - p_pelv.y, 0.0))
    if fwd_vec.length < 1e-4:
        cleanup()
        return None
    # Rotate around Z so fwd_vec points along +Y
    cur_yaw = math.atan2(fwd_vec.x, fwd_vec.y)  # angle clockwise from +Y
    r_align = Matrix.Rotation(cur_yaw, 3, "Z")

    # Estimate scale ratio between FBX and normalized target armature using pelvis-to-head length
    tgt_head = arm_obj.data.bones[rig["head"]].head_local
    tgt_pelv = arm_obj.data.bones[rig["root"]].head_local
    fbx_span = max(0.01, (p_head - p_pelv).length)
    tgt_span = max(0.01, (tgt_head - tgt_pelv).length)
    scale_ratio = tgt_span / fbx_span

    # Sample FBX rest world rotations for mapped bones
    fbx_rest_rot = {}
    for fb_name in bone_map:
        fb = fbx_arm.data.bones[fb_name]
        fbx_rest_rot[fb_name] = r_align @ fbx_mw_rot @ _rest_rot_3x3(fb)

    fbx_root_name = next((k for k, v in bone_map.items() if v == rig["root"]), None)
    fbx_root_rest_z = (fbx_mw @ fbx_arm.data.bones[fbx_root_name].head_local).z if fbx_root_name else 0.0

    # Determine frame range (cap to reasonable 30 FPS window)
    f0, f1 = fbx_act.frame_range
    f_start = int(round(f0))
    f_end = int(round(f1))
    span = max(1, f_end - f_start)
    # Sample at up to 90 frames cleanly
    step = max(1, int(math.ceil(span / 90.0)))
    sample_frames = list(range(f_start, f_end + 1, step))
    if sample_frames[-1] != f_end:
        sample_frames.append(f_end)

    # Pre-sample FBX world pose rotations per frame
    fbx_arm.animation_data_create()
    fbx_arm.animation_data.action = fbx_act
    scene = bpy.context.scene

    sampled_deltas = []  # list of (root_dz, {tgt_bone_name: Quaternion})
    max_ang_deg = 0.0

    # Order mapped bones top-down so parent world deltas are known
    def tgt_depth(tn):
        d, cur = 0, tgt_bones[tn]
        while cur.parent is not None:
            d += 1
            cur = cur.parent
        return d

    ordered_pairs = sorted(bone_map.items(), key=lambda kv: tgt_depth(kv[1]))
    tgt_to_fbx = {v: k for k, v in bone_map.items()}

    for sf in sample_frames:
        scene.frame_set(sf)
        bpy.context.view_layer.update()

        world_delta = {}  # fbx_bone_name -> 3x3 world rotation delta from rest
        for fb_name, _ in ordered_pairs:
            fpb = fbx_arm.pose.bones[fb_name]
            r_pose_w = r_align @ fbx_mw_rot @ fpb.matrix.to_quaternion().to_matrix()
            world_delta[fb_name] = r_pose_w @ fbx_rest_rot[fb_name].inverted()

        frame_quats = {}
        for fb_name, tn in ordered_pairs:
            # Find nearest mapped ancestor of tn in target skeleton
            anc_fb = None
            cur = tgt_bones[tn].parent
            while cur is not None:
                if cur.name in tgt_to_fbx:
                    anc_fb = tgt_to_fbx[cur.name]
                    break
                cur = cur.parent

            if anc_fb is not None and anc_fb in world_delta:
                r_local_w = world_delta[anc_fb].inverted() @ world_delta[fb_name]
            else:
                r_local_w = world_delta[fb_name]

            m_tgt = _rest_rot_3x3(tgt_bones[tn])
            r_basis = m_tgt.inverted() @ r_local_w @ m_tgt
            q = r_basis.to_quaternion()
            ang = math.degrees(2.0 * math.acos(max(-1.0, min(1.0, abs(q.w)))))
            if ang > max_ang_deg:
                max_ang_deg = ang
            frame_quats[tn] = q

        root_dz = 0.0
        if fbx_root_name:
            fpb_r = fbx_arm.pose.bones[fbx_root_name]
            cur_z = (fbx_mw @ fpb_r.matrix.translation).z
            root_dz = (cur_z - fbx_root_rest_z) * scale_ratio
            root_dz = max(-0.75 * rig["root_z"], min(0.45 * rig["root_z"], root_dz))
        sampled_deltas.append((root_dz, frame_quats))

    cleanup()

    if max_ang_deg < 2.0 or len(sampled_deltas) < 4:
        print(f"  [fbx] clip {fbx_path.name} had near-zero motion ({max_ang_deg:.1f}deg); using procedural fallback")
        return None

    # Write clean Action onto arm_obj (at 0..len-1 frames, 30 FPS)
    act = bpy.data.actions.new(name=action_name)
    arm_obj.animation_data_create()
    arm_obj.animation_data.action = act
    pbones = arm_obj.pose.bones
    for pb in pbones:
        pb.rotation_mode = "QUATERNION"
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))

    prev_q = {}
    for out_f, (root_dz, frame_quats) in enumerate(sampled_deltas):
        for tn, q in frame_quats.items():
            # Ensure shortest-path quaternion continuity (no 360-deg sign flip!)
            if tn in prev_q and prev_q[tn].dot(q) < 0.0:
                q = -q
            prev_q[tn] = q
            pb = pbones[tn]
            pb.rotation_quaternion = q
            pb.keyframe_insert(data_path="rotation_quaternion", frame=out_f)
        pb_r = pbones[rig["root"]]
        pb_r.location = _world_delta_to_bone_loc(tgt_bones[rig["root"]], 0.0, 0.0, root_dz)
        pb_r.keyframe_insert(data_path="location", frame=out_f)

    for fc in act.fcurves:
        for kp in fc.keyframe_points:
            kp.interpolation = "LINEAR"
        fc.update()

    print(f"  [fbx] RETARGETED Metro Exodus clip {fbx_path.name} -> {action_name} ({len(sampled_deltas)} frames, {len(bone_map)} bones, max_rot={max_ang_deg:.1f}deg)")
    return act


def convert_one(species_id, glb_path, scale, mesh_filter, base_class, archetype, out_dir, fbx_dir=None):
    print(f"\n=== Converting {species_id} from {glb_path.name} (scale={scale}, filter={mesh_filter}, archetype={archetype}) ===")
    clear_scene()
    enable_xray_addon()

    prefs = bpy.context.preferences.addons["io_scene_xray"].preferences
    prefs.textures_folder = str(out_dir / "textures")

    bpy.ops.import_scene.gltf(filepath=str(glb_path))

    armatures = [o for o in bpy.context.scene.objects if o.type == "ARMATURE"]
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH" and len(o.vertex_groups) > 0]
    print(f"  Imported: {len(armatures)} armatures, {len(meshes)} meshes")

    if mesh_filter is not None:
        prefix = "cub_" if mesh_filter == "cub" else "mother_"
        keep_meshes = [m for m in meshes if any(vg.name.lower().startswith(prefix) for vg in m.vertex_groups)]
        keep_set = set(armatures) | set(keep_meshes)
        for o in list(bpy.context.scene.objects):
            if o not in keep_set:
                bpy.data.objects.remove(o, do_unlink=True)
        meshes = keep_meshes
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

    # Discard raw unnormalized GLB actions cleanly before normalizing armature
    if arm_obj.animation_data:
        arm_obj.animation_data_clear()
    for a in list(bpy.data.actions):
        bpy.data.actions.remove(a, do_unlink=True)

    # Unparent from empties while preserving world transform
    for o in [arm_obj] + meshes:
        if o.parent and o.parent.type == "EMPTY":
            mw = o.matrix_world.copy()
            o.parent = None
            o.matrix_world = mw
    for o in list(bpy.context.scene.objects):
        if o.type == "EMPTY":
            bpy.data.objects.remove(o, do_unlink=True)

    for m in meshes:
        if m.parent != arm_obj:
            mw = m.matrix_world.copy()
            m.parent = arm_obj
            m.matrix_world = mw
        if not any(mod.type == "ARMATURE" for mod in m.modifiers):
            mod = m.modifiers.new(name="Armature", type="ARMATURE")
            mod.object = arm_obj

    # Normalize scale, orient head -> +Y (+Z in X-Ray), center (X, Y) = (0, 0), ground Z = 0
    bbox = orient_and_ground(arm_obj, meshes, scale)

    # Single root + bone reduction <= 58 (preserving jaw/tail/wings/primary limbs)
    ensure_single_root_bone(arm_obj)
    reduce_bones_to_limit(arm_obj, meshes, max_bones=58)
    print(f"  Bones after reduction: {len(arm_obj.data.bones)}")

    # Limit skin weights to 4 (OGF4 max)
    for m in meshes:
        bpy.ops.object.select_all(action="DESELECT")
        m.select_set(True)
        bpy.context.view_layer.objects.active = m
        bpy.ops.object.vertex_group_limit_total(group_select_mode="ALL", limit=4)
        bpy.ops.object.vertex_group_normalize_all(group_select_mode="ALL", lock_active=False)

    # Export DDS textures & X-Ray materials
    exported_tex = export_textures_to_dds(meshes, species_id, out_dir)

    # Bone collection ("default") for io_scene_xray
    if hasattr(arm_obj.data, "collections"):
        for c in list(arm_obj.data.collections):
            arm_obj.data.collections.remove(c)
        default_coll = arm_obj.data.collections.new("default")
        for b in arm_obj.data.bones:
            default_coll.assign(b)

    setup_bone_shapes_and_xray_props(arm_obj, meshes)

    # Build anatomical RigMap on the final normalized <=58-bone armature
    rig = build_rig_map(arm_obj, bbox)

    # Build one master Action per needed semantic category
    FX_MOTIONS = {
        "fx_stand_f": "fx_f",
        "fx_stand_b": "fx_b",
        "fx_stand_l": "fx_l",
        "fx_stand_r": "fx_r",
        "fx_run_f":   "fx_f",
    }
    motion_map = dict(CLASS_MOTIONS[base_class])
    for fx_name in FX_MOTIONS:
        motion_map.pop(fx_name, None)

    needed_cats = sorted(set(motion_map.values()) | set(FX_MOTIONS.values()))
    cat_actions = {}
    cat_sources = {}

    for cat in needed_cats:
        act = None
        src = f"procedural:{archetype}"
        # Use authentic Metro Exodus FBX clips for lz_forest_god when available
        if species_id == "lz_forest_god" and fbx_dir is not None and cat in FOREST_GOD_FBX_CLIPS:
            fbx_file = fbx_dir / FOREST_GOD_FBX_CLIPS[cat]
            act = try_import_forest_god_fbx_action(arm_obj, rig, fbx_file, f"src_{cat}")
            if act is not None:
                src = f"metro_fbx:{fbx_file.name}"
        if act is None:
            act = synthesize_procedural_action(arm_obj, rig, archetype, cat, f"src_{cat}")
        cat_actions[cat] = act
        cat_sources[cat] = src

    arm_obj.xray.motions_collection.clear()
    arm_obj.xray.export_motions = True
    used_motions = {}

    ONE_SHOT_CATS = {"die", "attack", "attack2", "lie_down", "stand_up", "fx_f", "fx_b", "fx_l", "fx_r"}

    def add_motion(xray_name, category, is_fx=False):
        base_act = cat_actions.get(category)
        if base_act is None:
            return
        clone = base_act.copy()
        clone.name = xray_name
        if hasattr(clone, "xray"):
            clone.xray.fps = 30.0
            clone.xray.speed = 1.0
            clone.xray.accrue = 2.5
            clone.xray.falloff = 2.5
            clone.xray.flags_fx = bool(is_fx)
            clone.xray.flags_stopatend = bool(is_fx) or (category in ONE_SHOT_CATS)
        item = arm_obj.xray.motions_collection.add()
        item.name = clone.name
        item.export_name = xray_name
        used_motions[xray_name] = cat_sources[category]

    for xray_name, category in motion_map.items():
        add_motion(xray_name, category, is_fx=False)
    for fx_name, category in FX_MOTIONS.items():
        add_motion(fx_name, category, is_fx=True)

    # Reset armature to clean rest pose before export
    arm_obj.animation_data_clear()
    for pb in arm_obj.pose.bones:
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.location = Vector((0.0, 0.0, 0.0))
        pb.scale = Vector((1.0, 1.0, 1.0))

    # Join multiple meshes into one clean OGF mesh
    if len(meshes) > 1:
        bpy.ops.object.select_all(action="DESELECT")
        for m in meshes:
            m.select_set(True)
        bpy.context.view_layer.objects.active = meshes[0]
        bpy.ops.object.join()
        meshes = [bpy.context.view_layer.objects.active]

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
        "archetype": archetype,
        "ogf_rel": f"monsters\\metro\\{species_id}",
        "ogf_bytes": ogf_path.stat().st_size,
        "bone_count": len(arm_obj.data.bones),
        "vert_count": len(meshes[0].data.vertices),
        "bbox": bbox,
        "textures": exported_tex,
        "motion_count": len(used_motions),
        "motion_sources": used_motions,
        "bones": key_bones,
    }
    print(f"  OK: {ogf_path.name} ({info['ogf_bytes']} bytes, {info['bone_count']} bones, {info['motion_count']} motions)")
    return info


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    p = argparse.ArgumentParser()
    p.add_argument("--input-dir", type=Path, required=True)
    p.add_argument("--fbx-dir", type=Path, default=None)
    p.add_argument("--output-dir", type=Path, required=True)
    args = p.parse_args(argv)

    args.output_dir.mkdir(parents=True, exist_ok=True)
    manifest = {}
    errors = {}
    for species_id, glb_name, scale, mesh_filter, base_class, archetype in SPECIES:
        glb_path = args.input_dir / glb_name
        if not glb_path.exists():
            errors[species_id] = f"Missing {glb_path}"
            continue
        try:
            manifest[species_id] = convert_one(
                species_id, glb_path, scale, mesh_filter, base_class, archetype, args.output_dir, args.fbx_dir
            )
        except Exception as exc:
            import traceback
            traceback.print_exc()
            errors[species_id] = str(exc)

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
