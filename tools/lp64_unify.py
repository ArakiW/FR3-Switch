#!/usr/bin/env python3
"""Deterministic LP64 struct layout unifier for upstream/fr3-re sources.

Problem solved:
  fr3-re files were written to byte-match 32-bit x86 (ILP32) Watcom .obj files.
  Many .c files declare partial local copies of shared engine structs using
  `char unknown_X[N];` padding arrays calibrated for 4-byte pointers.
  On 64-bit AArch64 (LP64), 8-byte pointers shift fields in files that declare
  pointers while files that hide those same pointers inside `char unknown_X[N]`
  do NOT shift!

Solution:
  For each of the core shared struct families that contain both pointers and
  byte-padding across multiple translation units, we maintain the exact set of
  32-bit pointer offsets (and known embedded struct sizes) discovered across
  all definitions. From that set we compute a single canonical 32->64 offset map
  `off64(off32)` that matches natural 64-bit LP64 alignment.

  Every partial struct definition in build/fr3_src/ has its padding adjusted so
  every real member lands at exact canonical `off64(off32)`, AND we append
  `_Static_assert(offsetof(STRUCT, member) == off64, ...)` right after the
  struct so `aarch64-none-elf-gcc` mathematically PROVES cross-TU layout
  equivalence at compile time!
"""
import re
from typing import Dict, List, Optional, Tuple

# Known ILP32 (sizeof32, align32) and LP64 (sizeof64, align64) for common non-pointer types
KNOWN_TYPES: Dict[str, Tuple[int, int, int, int]] = {
    "char": (1, 1, 1, 1),
    "signed char": (1, 1, 1, 1),
    "unsigned char": (1, 1, 1, 1),
    "BYTE": (1, 1, 1, 1),
    "short": (2, 2, 2, 2),
    "signed short": (2, 2, 2, 2),
    "unsigned short": (2, 2, 2, 2),
    "WORD": (2, 2, 2, 2),
    "int": (4, 4, 4, 4),
    "signed int": (4, 4, 4, 4),
    "unsigned int": (4, 4, 4, 4),
    "unsigned": (4, 4, 4, 4),
    "long": (4, 4, 8, 8),
    "unsigned long": (4, 4, 8, 8),
    "DWORD": (4, 4, 4, 4),
    "LONG": (4, 4, 4, 4),
    "ULONG": (4, 4, 4, 4),
    "UINT": (4, 4, 4, 4),
    "BOOL": (4, 4, 4, 4),
    "float": (4, 4, 4, 4),
    "double": (8, 8, 8, 8),
    "object_3d_id_number": (4, 4, 4, 4),
    "OBJECT_3D_ID": (4, 4, 4, 4),
    "OBJECT_3D_ID_BITS": (4, 4, 4, 4),
    "RGB_COLOUR": (4, 4, 4, 4),
    "VECTOR": (16, 4, 16, 4),
    "VECTOR3": (12, 4, 12, 4),
    "VIEWPOINT": (64, 4, 64, 4),
    "MATRIX_4X4": (64, 4, 64, 4),
    "OBJECT_3D_BOUNDS": (24, 4, 24, 4),
    "MODEL_UNKNOWN": (16, 4, 16, 4),
    "LIST_LINK": (8, 4, 16, 8),
    "LIST_ROOT": (8, 4, 16, 8),
    "OBJECT_3D_SURFACES": (16, 4, 32, 8),   # short+bitfields(4) + 3 ptrs (12 vs 24 -> 4+4pad+24=32)
    "UI_DATA_OUTPUT_STRUCT": (0x328, 4, 0x378, 8),
    "RACE_RESULTS": (0x4c, 4, 0x4c, 4),
    "RACE_SETUP": (0x48, 4, 0x58, 8),       # 14 ints (0x38) + 4 ptrs (0x10 -> 0x20) = 0x58
    "CAR_LIVERY": (20, 4, 20, 4),
}

KNOWN_CONSTS: Dict[str, int] = {
    "NUM_WHEELS": 4,
    "NUM_DEPTHS": 5,
    "TRACK_NAME_LENGTH": 16,
    "MAX_PREVIOUS_UI_MODULES": 20,
    "NUM_GAMEFLOW_PLAYERS": 2,
    "PARTICIPANT_NAME_LENGTH": 64,
    "NUMBER_OF_CAR_LIVERIES": 13,
    "MAX_CAR_LIVERIES": 13,
    "CAR_NAME_LENGTH": 32,
    "CAR_FILENAME_LENGTH": 16,
}

# Canonical 32-bit pointer offset sets for every shared LP64-sensitive family.
# Every 32-bit offset in `ptrs` holds a pointer (4B in ILP32 -> 8B, 8-aligned in LP64).
# `base_shift32`: optional offset added to field o32 before mapping (e.g., d3dcaps.c's
# data_5b36f0 starts 4 bytes BEFORE data_5b36f4!).
FAMILIES: Dict[str, Dict] = {
    "D3D_STATE": {
        # Relative to data_5b36f4 (offset 0 = D3D_DEVICE *device)
        # +0x00 device, +0x04 data_4/unknown_4 (int/ptr -> treat as ptr!), +0x08 back_buffer/surface,
        # +0x0c zbuffer, +0x10 screen_surface/effect_surface, +0x14 screen_zbuffer/effect_zbuffer,
        # +0x18 screen_texture
        "ptrs": [0x00, 0x04, 0x08, 0x0c, 0x10, 0x14, 0x18],
        "size32": 0xac,
    },
    "SCREEN_TEXTURE": {
        # Unified SCREEN / TEXTURE (screens.c, obj3d.h, 3dobject.c, 3dobjtex.c, 3dshadow.c,
        # effwrap.c, textlist.c, d3dstate.c, d3dwrap.c, textuser.c)
        # +0x18 palette, +0x1c texture/d3d_texture, +0x20 surface, +0x24 zbuffer,
        # +0x28 cube_texture/d3d_cube_texture, +0x3c data/pixels
        "ptrs": [0x18, 0x1c, 0x20, 0x24, 0x28, 0x3c],
        "size32": 0x40,
    },
    "OBJECT_3D_DATABASE": {
        # Full ILP32 pointer table from \modules5\3d\3dobjdb.c (114_3dload.asm) + 3dobjid.c + 3dobjtex.c:
        # +0x18 objects_file_mem, +0x1c scenes, +0x20 geometries/buffers, +0x24 cameras, +0x28 coverage_meshes,
        # +0x2c..+0x74 scene sub-pools (links, lights, boundaries, joints, locators, anims, sub_objects, lod, liveries),
        # +0x7c surfaces_data, +0x80 indices_data, +0x84 points_file_mem,
        # +0x88..+0xb4 information + 11 name tables, +0xb8 camera_strings_pool,
        # +0xf8 textures, +0x100 texture_information, +0x104 palettes,
        # +0x108 texture_names, +0x10c texture_name_hashes, +0x110 texture_hash_table,
        # +0x114 texture_transform_ids_pool
        "ptrs": [
            0x18, 0x1c, 0x20, 0x24, 0x28,
            0x2c, 0x30, 0x34, 0x38, 0x3c, 0x40, 0x44, 0x48, 0x4c, 0x50, 0x54, 0x58, 0x5c,
            0x60, 0x64, 0x68, 0x6c, 0x70, 0x74,
            0x7c, 0x80, 0x84,
            0x88, 0x8c, 0x90, 0x94, 0x98, 0x9c, 0xa0, 0xa4, 0xa8, 0xac, 0xb0, 0xb4, 0xb8,
            0xf8, 0x100, 0x104, 0x108, 0x10c, 0x110, 0x114,
        ],
        "size32": 0x118,
    },
    "OBJECT_3D_GEOMETRY": {
        # +0x28 opaque (OBJECT_3D_SURFACES: +0x2c indices, +0x30 surfaces, +0x34 points)
        # +0x38 translucent (OBJECT_3D_SURFACES: +0x3c indices, +0x40 surfaces, +0x44 points)
        # +0x48 vertex_buffer, +0x4c index_buffer
        "ptrs": [0x2c, 0x30, 0x34, 0x3c, 0x40, 0x44, 0x48, 0x4c],
        "size32": 0x58,
    },
    "OBJECT_3D_SCENE": {
        # Unified OBJECT_3D_SCENE / OBJECT_3D_ENTRY / OBJECT_CAMERAS
        # +0x1c texture_liveries, +0x20 texture_transformation_ids, +0x24 boundary, +0x28 boundary_points,
        # +0x2c cameras, +0x30 scene_links, +0x34 sub_object_table, +0x38 lights, +0x3c joints,
        # +0x40 locators, +0x44 skeletal_animations (3dobjid.c calls it locators),
        # +0x50 lod_thresholds, +0x54 sub_object_indices, +0x58 hierarchy
        "ptrs": [0x1c, 0x20, 0x24, 0x28, 0x2c, 0x30, 0x34, 0x38, 0x3c, 0x40, 0x44, 0x50, 0x54, 0x58],
        "size32": 0x5c,
    },
    "SUB_OBJECT_DATA": {
        # Unified SUB_OBJECT_DATA (3dconstr.c, 3dobjid.c, 3ddraw.c) & OBJECT_3D_SCENE_OBJECT (3dsubobj.c)
        # +0x08 sub_object_indices, +0x24 parent, +0x28 sub_objects
        "ptrs": [0x08, 0x24, 0x28],
        "size32": 0x2c,
    },
    "OBJECT_3D_CAMERA": {
        # Unified OBJECT_3D_CAMERA (include/3dcamera.h) & SCENE_CAMERA (3dconstr.c)
        # +0x60 animation, +0x64 text
        "ptrs": [0x60, 0x64],
        "size32": 0x68,
    },
    "GEOMETRY_SLOT": {
        # Unified GEOMETRY_SLOT (3dgeobuf.c, 3dr_ffp1/2.c, 3dr_vps1/2.c) & SOLID_OBJECT (3ddraw.c)
        # +0x70 database, +0x74 geometry, +0x78 object, +0x8c surfaces, +0x90 instance_database/object, +0x94 succ
        "ptrs": [0x70, 0x74, 0x78, 0x8c, 0x90, 0x94],
        "size32": 0x98,
    },
    "OBJECT_3D_INSTANCE": {
        # Unified OBJECT_3D_INSTANCE / INSTANCE_3D / TRACK_OBJECT_INSTANCE
        # +0x00 parent, +0x74 light, +0x78 sub_objects, +0x7c textures,
        # +0x80 translucent_textures, +0x84 keyframes/texture_transforms, +0x88 texture_transforms/joint_matrices
        "ptrs": [0x00, 0x74, 0x78, 0x7c, 0x80, 0x84, 0x88],
        "size32": 0x90,
    },
    "OBJECT_3D_SUB_INSTANCE": {
        # +0x00 parent, +0x04 sub_objects
        "ptrs": [0x00, 0x04],
        "size32": 0x30,
    },
    "TRACK_DATA": {
        # Unified TRACK_DATA / TRACK_LENGTH_DATA
        # +0x08 tangents, +0x24 interpolants, +0x28 widths, +0x2c racing_line_offsets,
        # +0x30 radii/vertex_curvature, +0x34 cambers
        "ptrs": [0x08, 0x24, 0x28, 0x2c, 0x30, 0x34],
        "size32": 0x98,
    },
    "RACE_SETUP": {
        # +0x38 bonus_list, +0x3c obstacle_list, +0x40 trigger_list, +0x44 participant_list/participants
        "ptrs": [0x38, 0x3c, 0x40, 0x44],
        "size32": 0x48,
    },
    "GAMEFLOW": {
        # race_setup @ 0x00 (ptrs 0x38..0x44), next_race_setup @ 0x48 (ptrs 0x80..0x8c),
        # ui_data_output @ 0x90 (10x UI_DATA_STRUCT.int_value at 0x90+8+i*0x50+0x4c = 0xe4+i*0x50),
        # current_car_element[0..1] @ 0xc24, 0xc28, current_mode_element @ 0xc2c,
        # current_track_element @ 0xc30, rewards[0..1] @ 0xc90, 0xc94
        "ptrs": [
            0x38, 0x3c, 0x40, 0x44,
            0x80, 0x84, 0x88, 0x8c,
            0xe4, 0x134, 0x184, 0x1d4, 0x224, 0x274, 0x2c4, 0x314, 0x364, 0x3b4,
            0xc24, 0xc28, 0xc2c, 0xc30,
            0xc90, 0xc94,
        ],
        "size32": 0xca4,
    },
    "RIGID_BODY": {
        # Unified RIGID_BODY / CAR_PHYSICS / PHYSICS_CUBE / physics-aliased CAR_MODEL
        # +0x08 name, +0x0c en/obstacle, +0x24 aerofoils, +0x2c body_data/body/state,
        # +0x30 velocity, +0x34 position, +0x38 attitude, +0x9c wheels/collision_points
        "ptrs": [0x08, 0x0c, 0x24, 0x2c, 0x30, 0x34, 0x38, 0x9c],
        "size32": 0xbc,
    },
    "CAR_MODEL": {
        # True CAR_MODEL (model.c, modeldbg.c, controls.c, gp_misc.c, relay.c, bh_highl.c, racing.c, race.c)
        # +0x00 physics/cube, +0x104 object_fader
        "ptrs": [0x00, 0x104],
        "size32": 0x160,
    },
    "CAR_WHEEL_POINT": {
        # Unified CAR_WHEEL_POINT (model.c, bh_highl.c) and car/cr_creat/cr_ai CAR_WHEEL
        # +0xf8 terrain_cache, +0x100 wheel/tyre
        "ptrs": [0xf8, 0x100],
        "size32": 0x10c,
    },
    "CAR_STATE": {
        # CAR_STATE (model.c, controls.c, car.c)
        # +0x1f0 player_index, +0x290 body, +0x294 setup, +0x298 sound, +0x29c brake,
        # +0x2a0 control, +0x2a4 engine, +0x2a8 gearbox, +0x2b0 tyres[0], +0x2b4 tyres[1], +0x2b8 tyres[2]
        "ptrs": [0x1f0, 0x290, 0x294, 0x298, 0x29c, 0x2a0, 0x2a4, 0x2a8, 0x2b0, 0x2b4, 0x2b8],
        "size32": 0x31c,
    },
    "DATABASE_CAR": {
        # DATABASE_CAR_STRUCT (db_car.h), CAR_DATA_208 (ent_data.h),
        # VIBRATION_CAR_DATA_208 (vibrate.c), PHYSICS_BODY_DATA (phy_cons.c)
        # +0x194 body, +0x198 brake, +0x19c setup, +0x1a0 sound, +0x1a4 control,
        # +0x1a8 engine, +0x1ac gearbox, +0x1b4 front_tyre, +0x1b8 back_tyre
        "ptrs": [0x194, 0x198, 0x19c, 0x1a0, 0x1a4, 0x1a8, 0x1ac, 0x1b4, 0x1b8],
        "size32": 0x1bc,
    },
}


def build_offset_map(family_name: str) -> Tuple[Dict[int, int], int]:
    """Compute canonical o32 -> o64 map matching natural LP64 alignment."""
    fam = FAMILIES[family_name]
    ptrs = set(fam["ptrs"])
    size32 = fam["size32"]
    m: Dict[int, int] = {}
    o32 = 0
    o64 = 0
    while o32 <= size32:
        if o32 in ptrs:
            # 8-byte align pointer slot
            o64 = (o64 + 7) & ~7
            m[o32] = o64
            # Also map interior bytes of the 4-byte ptr slot conservatively
            for k in range(1, 4):
                m[o32 + k] = o64 + k
            o32 += 4
            o64 += 8
        else:
            if o32 % 4 == 0:
                o64 = (o64 + 3) & ~3
            m[o32] = o64
            o32 += 1
            o64 += 1
    total64 = (m[size32] + 7) & ~7
    return m, total64


# Map (relative_file_posix, struct_typedef_name) -> (family_name, extra_shift32)
def resolve_family(rel: str, name: str) -> Optional[Tuple[str, int]]:
    if name == "D3D_STATE":
        # d3dcaps.c defines data_5b36f0 (D3D_OBJECT *d3d BEFORE D3D_DEVICE *device!)
        if rel == "unnamed/d3dcaps.c":
            return None  # handled specially in prepare_fr3_sources.py
        return ("D3D_STATE", 0)
    if name == "D3D_OBJECTS" and rel == "modules5/graphics/pc/screens.c":
        return ("D3D_STATE", 0)
    if name in ("SCREEN", "TEXTURE"):
        if rel in (
            "modules5/graphics/pc/screens.c", "include/obj3d.h",
            "modules5/3d/pc/3dobject.c", "modules5/3d/pc/3dobjtex.c",
            "modules5/3d/pc/3dshadow.c", "modules5/3d/pc/effwrap.c",
            "modules5/graphics/textlist.c", "modules5/graphics/pc/d3dstate.c",
            "modules5/graphics/pc/d3dwrap.c", "modules5/graphics/pc/textuser.c",
        ):
            return ("SCREEN_TEXTURE", 0)
    if name == "OBJECT_3D_DATABASE":
        if rel == "modules5/3d/pc/3dobject.c":
            return ("OBJECT_3D_INSTANCE", 0)
        return ("OBJECT_3D_DATABASE", 0)
    if name in ("OBJECT_CAMERA_DATABASE", "TRACK_OBJECT_3D_DATABASE"):
        return ("OBJECT_3D_DATABASE", 0)
    if name in ("OBJECT_3D_GEOMETRY", "OBJECT_3D_BUFFER"):
        return ("OBJECT_3D_GEOMETRY", 0)
    if name in ("OBJECT_3D_SCENE", "OBJECT_3D_ENTRY", "OBJECT_CAMERAS", "TRACK_OBJECT_3D_SCENE"):
        return ("OBJECT_3D_SCENE", 0)
    if name == "SCENE" and rel == "modules5/track/trackpt.c":
        return ("OBJECT_3D_SCENE", 0)
    if name in ("SUB_OBJECT_DATA", "OBJECT_3D_SCENE_OBJECT"):
        return ("SUB_OBJECT_DATA", 0)
    if name in ("OBJECT_3D_CAMERA", "SCENE_CAMERA"):
        return ("OBJECT_3D_CAMERA", 0)
    if name in ("GEOMETRY_SLOT", "SOLID_OBJECT"):
        return ("GEOMETRY_SLOT", 0)
    if name in ("OBJECT_3D_INSTANCE", "INSTANCE_3D", "TRACK_OBJECT_INSTANCE", "OBJECT_INSTANCE", "OBJECT_3D_INSTANCE_REF"):
        # In the four 3dr_*.c renderers, the local `OBJECT_3D_INSTANCE` struct is actually
        # `TRANSLUCENT_OBJECT` from unnamed/3ddraw.c (VIEWPOINT 0x40 + VECTOR 0x10 -> geometry_id at 0x50,
        # NO leading pointers!). Unifying it shifted `id` to 0x54 (`scale.x = 0x3f800000`), breaking ALL
        # translucent 3D geometry (oceans, clouds, glass, fading trees) across every track & car!
        if name == "OBJECT_3D_INSTANCE" and rel in (
            "modules5/3d/pc/3dr_ffp1.c",
            "modules5/3d/pc/3dr_ffp2.c",
            "modules5/3d/pc/3dr_vps1.c",
            "modules5/3d/pc/3dr_vps2.c",
        ):
            return None
        return ("OBJECT_3D_INSTANCE", 0)
    if name == "OBJECT_3D_SUB_INSTANCE":
        return ("OBJECT_3D_SUB_INSTANCE", 0)
    if name in ("TRACK_DATA", "TRACK_LENGTH_DATA", "TRACK_PHYSICS_DATA", "VIBRATION_GEAR_TABLE", "TRACK_WIDTH_DATA", "TRACK_VERTICES"):
        return ("TRACK_DATA", 0)
    if name == "RACE_SETUP":
        return ("RACE_SETUP", 0)
    if name == "GAMEFLOW":
        return ("GAMEFLOW", 0)
    if name in ("RIGID_BODY", "CAR_PHYSICS", "PHYSICS_CUBE", "VIBRATION_CAR_MODEL", "INPUT_PHYSICS_DATA", "PHYSICS_BODY"):
        return ("RIGID_BODY", 0)
    if name in ("VIBRATION_CAR", "CAR_MODEL_INPUT"):
        return ("CAR_MODEL", 0)
    if name == "CAR_MODEL":
        if rel in (
            "fr3/source/app3d/wheeleff.c",
            "fr3/source/entity/mobile/vehicle/car/car.c",
            "fr3/source/entity/mobile/vehicle/car/cr_creat.c",
            "unnamed/cr_ai.c",
        ):
            return ("RIGID_BODY", 0)
        if rel == "fr3/source/entity/people/driver/ai/behave/bh_prcv.c":
            return None  # CAR_DATA_208 has no pointers before +0x194
        return ("CAR_MODEL", 0)
    if name in ("CAR_WHEEL_POINT", "VIBRATION_WHEEL"):
        return ("CAR_WHEEL_POINT", 0)
    if name == "CAR_WHEEL" and rel in (
        "fr3/source/entity/mobile/vehicle/car/car.c",
        "fr3/source/entity/mobile/vehicle/car/cr_creat.c",
        "unnamed/cr_ai.c",
    ):
        return ("CAR_WHEEL_POINT", 0)
    if name in ("CAR_STATE", "PHYSICS_OBJECT"):
        return ("CAR_STATE", 0)
    if name in ("DATABASE_CAR_STRUCT", "CAR_DATA_208", "VIBRATION_CAR_DATA_208", "PHYSICS_BODY_DATA"):
        return ("DATABASE_CAR", 0)
    return None


def eval_int_expr(expr: str) -> int:
    expr = expr.strip()
    for k, v in KNOWN_CONSTS.items():
        expr = re.sub(rf"\b{k}\b", str(v), expr)
    return int(eval(expr, {"__builtins__": {}}, {}))


def split_top_level_decls(body: str) -> List[str]:
    """Split struct body into top-level member declarations, preserving nested braces."""
    out = []
    cur = []
    depth = 0
    i = 0
    n = len(body)
    while i < n:
        ch = body[i]
        if ch == "/" and i + 1 < n and body[i + 1] == "*":
            end = body.find("*/", i + 2)
            i = n if end < 0 else end + 2
            continue
        if ch == "/" and i + 1 < n and body[i + 1] == "/":
            end = body.find("\n", i + 2)
            i = n if end < 0 else end + 1
            continue
        if ch == "{":
            depth += 1
            cur.append(ch)
        elif ch == "}":
            depth -= 1
            cur.append(ch)
        elif ch == ";" and depth == 0:
            s = "".join(cur).strip()
            if s:
                out.append(s)
            cur = []
        else:
            cur.append(ch)
        i += 1
    return out


def is_padding_member(name: str, base_type: str, is_ptr: bool, is_arr: bool, file_text: str) -> bool:
    if is_ptr:
        return False
    if re.match(r"^(?:pad|unknown|unk|data|x)_?[0-9a-fA-F]*$", name):
        if base_type in ("char", "unsigned char", "signed char", "BYTE") and is_arr:
            return True
        if name.startswith("pad_"):
            return True
        # Also treat int/short unknown_XX[N] / data_XX[N] arrays as pure padding if never referenced via -> or .
        if is_arr and not re.search(rf"(?:->|\.)\s*{re.escape(name)}\b", file_text):
            return True
    return False


def parse_decl_sizes(decl: str) -> Tuple[int, int, int, int, str, str, bool, bool, bool]:
    """Return (sz32, al32, sz64, al64, member_name, base_type, is_ptr, is_bitfield, is_arr)."""
    # Nested union/struct (e.g. hierarchy union or anonymous bitfield struct)
    if "{" in decl:
        # Check if union of pointers
        m_name = re.search(r"\}\s*(\w+)\s*(?:\[([^\]]+)\])?\s*$", decl)
        mname = m_name.group(1) if m_name else ""
        arr_n = eval_int_expr(m_name.group(2)) if (m_name and m_name.group(2)) else 1
        if decl.lstrip().startswith("union"):
            inner = decl[decl.find("{") + 1:decl.rfind("}")]
            sub_decls = split_top_level_decls(inner)
            sz32 = al32 = sz64 = al64 = 0
            any_ptr = False
            for sd in sub_decls:
                s32, a32, s64, a64, _, _, ip, _, _ = parse_decl_sizes(sd)
                sz32 = max(sz32, s32); al32 = max(al32, a32)
                sz64 = max(sz64, s64); al64 = max(al64, a64)
                any_ptr = any_ptr or ip
            return (sz32 * arr_n, al32, sz64 * arr_n, al64, mname, "union", any_ptr, False, arr_n > 1)
        else:
            # Inline struct (e.g., model.c unknown_108 { unsigned char flags : 4; })
            return (1 * arr_n, 1, 1 * arr_n, 1, mname, "struct", False, False, arr_n > 1)

    # Bitfield?
    if ":" in decl:
        lhs = decl.split(":", 1)[0].strip()
        m = re.match(r"^(.*?)\s+(\w+)$", lhs)
        btype = re.sub(r"\s+", " ", m.group(1).strip()) if m else "unsigned int"
        mname = m.group(2) if m else ""
        sz32, al32, sz64, al64 = KNOWN_TYPES.get(btype, (4, 4, 4, 4))
        bits = int(decl.split(":", 1)[1].strip())
        return (bits, sz32, bits, sz64, mname, btype, False, True, False)

    # Function pointer? e.g. void (*fn)(...)
    if "(*" in decl:
        m = re.search(r"\(\*\s*(\w+)\s*(?:\[([^\]]+)\])?\s*\)", decl)
        mname = m.group(1) if m else ""
        arr_n = eval_int_expr(m.group(2)) if (m and m.group(2)) else 1
        return (4 * arr_n, 4, 8 * arr_n, 8, mname, "fnptr", True, False, arr_n > 1)

    # Regular field with optional array dims
    # Extract array suffixes
    dims = []
    clean = decl
    while True:
        ma = re.search(r"\[([^\]]+)\]\s*$", clean)
        if not ma:
            break
        dims.insert(0, eval_int_expr(ma.group(1)))
        clean = clean[:ma.start()].strip()
    arr_total = 1
    for d in dims:
        arr_total *= d

    # Pointer?
    is_ptr = "*" in clean
    m = re.search(r"(\w+)\s*$", clean)
    mname = m.group(1) if m else ""
    tpart = clean[:m.start()].strip() if m else clean
    tpart = re.sub(r"\b(?:struct|const|volatile)\b", "", tpart)
    tpart = re.sub(r"\s+", " ", tpart).strip()

    if is_ptr:
        return (4 * arr_total, 4, 8 * arr_total, 8, mname, tpart, True, False, len(dims) > 0)

    if tpart in KNOWN_TYPES:
        s32, a32, s64, a64 = KNOWN_TYPES[tpart]
        return (s32 * arr_total, a32, s64 * arr_total, a64, mname, tpart, False, False, len(dims) > 0)

    # Fallback: unknown scalar/enum -> 4 bytes
    return (4 * arr_total, 4, 4 * arr_total, 4, mname, tpart, False, False, len(dims) > 0)


def rewrite_struct_body(rel: str, struct_name: str, tag: Optional[str], body: str, family_name: str, file_text: str) -> Tuple[str, List[str]]:
    """Rewrite a partial struct definition for LP64 and return (new_struct_text, static_asserts)."""
    off_map, total64 = build_offset_map(family_name)
    decls = split_top_level_decls(body)

    # Pass 1: compute exact ILP32 offset of every member (handling Watcom bitfield packing)
    o32 = 0
    bf_unit = 0
    bf_used_bits = 0
    bf_start_o32 = 0

    parsed = []
    for d in decls:
        sz32, al32, sz64, al64, mname, btype, is_ptr, is_bf, is_arr = parse_decl_sizes(d)
        if is_bf:
            bits = sz32
            unit = al32
            if bf_unit == unit and (bf_used_bits + bits) <= unit * 8:
                member_o32 = bf_start_o32
                bf_used_bits += bits
            else:
                # Start new bitfield storage unit
                o32 = (o32 + unit - 1) & ~(unit - 1)
                bf_start_o32 = o32
                bf_unit = unit
                bf_used_bits = bits
                o32 += unit
                member_o32 = bf_start_o32
            parsed.append((d, member_o32, unit, unit, unit, mname, btype, False, True, False, bits))
        else:
            bf_unit = 0
            bf_used_bits = 0
            o32 = (o32 + al32 - 1) & ~(al32 - 1)
            member_o32 = o32
            o32 += sz32
            parsed.append((d, member_o32, sz32, sz64, al64, mname, btype, is_ptr, False, is_arr, 0))

    # Pass 2: emit LP64-aligned members with exact padding to hit canonical off64(o32)!
    # Keep track of actual LP64 cursor `cur64` and handle bitfield runs together.
    out_lines = []
    asserts = []
    cur64 = 0
    pad_idx = 0
    in_bf_o32 = -1
    bf_cur_unit = 0
    bf_cur_bits = 0

    for (d, m_o32, sz32, sz64, al64, mname, btype, is_ptr, is_bf, is_arr, bits) in parsed:
        # Drop pure byte-padding arrays; we regenerate exact LP64 padding!
        if not is_bf and is_padding_member(mname, btype, is_ptr, is_arr, file_text):
            continue

        # Check if continuing same bitfield unit
        if is_bf and m_o32 == in_bf_o32 and bf_cur_unit == al64 and (bf_cur_bits + bits) <= bf_cur_unit * 8:
            out_lines.append(f"\t{d};")
            bf_cur_bits += bits
            continue

        in_bf_o32 = -1
        bf_cur_unit = 0
        bf_cur_bits = 0

        if m_o32 not in off_map:
            # Past documented family size: just emit naturally
            out_lines.append(f"\t{d};")
            cur64 = ((cur64 + al64 - 1) & ~(al64 - 1)) + sz64
            continue

        target64 = off_map[m_o32]

        # Wait: what if `d` is an `int` or `int arr[N]` sitting at a canonical pointer offset
        # (like `int unknown_0;` in 3dobjvis.c where canonical +0x00 is `void *parent;`)?
        # That's totally fine — target64 is 8-aligned, and `cur64` simply advances by sz64 (4),
        # and the NEXT real member will get padded up to its own target64!
        # What if `cur64` after alignment is LESS than target64? Insert exact char padding!
        aligned_cur = (cur64 + al64 - 1) & ~(al64 - 1)
        if aligned_cur > target64:
            raise RuntimeError(
                f"LP64 overlap in {rel} {struct_name}.{mname}: "
                f"o32=0x{m_o32:x} target64=0x{target64:x} < aligned_cur=0x{aligned_cur:x} (cur64=0x{cur64:x})"
            )
        if aligned_cur < target64:
            # Insert exact padding bytes from cur64 to target64
            delta = target64 - cur64
            out_lines.append(f"\tchar _lp64_pad_{pad_idx}[0x{delta:x}];")
            pad_idx += 1
            cur64 = target64
        else:
            cur64 = aligned_cur

        # Special case: if `d` is a non-pointer array `int arr[N]` that spans canonical pointer slots
        # (like `int data_34[4]` in gf_funcs.h RACE_SETUP where +0x38/+0x3c/+0x40 are pointers!),
        # we still keep it at target64 (and only if nothing overlaps).
        out_lines.append(f"\t{d};")
        if is_bf:
            in_bf_o32 = m_o32
            bf_cur_unit = al64
            bf_cur_bits = bits
            cur64 += al64
        else:
            if mname:
                asserts.append(
                    f'_Static_assert(__builtin_offsetof({struct_name}, {mname}) == 0x{target64:x}, '
                    f'"LP64 offset mismatch: {struct_name}.{mname}");'
                )
            cur64 += sz64

    # Pad tail to canonical total64 ONLY if the struct is a complete/array-element struct
    # (never shrink, only pad upward so arrays like CAR_WHEEL[4] or OBJECT_3D_GEOMETRY[N] have identical stride!)
    if cur64 < total64:
        out_lines.append(f"\tchar _lp64_tail_pad[0x{total64 - cur64:x}];")

    tag_str = f" {tag}" if tag else ""
    new_struct = f"typedef struct{tag_str}\n{{\n" + "\n".join(out_lines) + f"\n}} {struct_name};"
    asserts.append(
        f'_Static_assert(sizeof({struct_name}) == 0x{total64:x}, '
        f'"LP64 sizeof mismatch: {struct_name}");'
    )
    return new_struct, asserts


STRUCT_DEF_RE = re.compile(
    r"typedef\s+struct(?:\s+(\w+))?\s*\{([^{}]*(?:\{[^{}]*\}[^{}]*)*)\}\s*(\w+)\s*;",
    re.S,
)


def unify_file_structs(rel: str, text: str) -> Tuple[str, int]:
    """Rewrite all LP64-sensitive structs in a single file. Returns (new_text, count_rewritten)."""
    count = 0

    def repl(m: re.Match) -> str:
        nonlocal count
        tag, body, sname = m.group(1), m.group(2), m.group(3)
        fam_info = resolve_family(rel, sname)
        if fam_info is None:
            return m.group(0)
        fam_name, _ = fam_info
        new_struct, asserts = rewrite_struct_body(rel, sname, tag, body, fam_name, text)
        count += 1
        return new_struct + "\n" + "\n".join(asserts)

    new_text = STRUCT_DEF_RE.sub(repl, text)
    return new_text, count
