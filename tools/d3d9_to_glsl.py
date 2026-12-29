#!/usr/bin/env python3
"""Transpile all 25 retail D3D9 .vso vertex shaders and 8 .pso pixel shaders
from Ford Racing 3 into clean, uam-safe GLSL 4.60 shaders for Switch deko3d.

Adheres strictly to Switch Maxwell / uam 1.1.0 rules:
  - No early `return` in main() (prevents PRET crash on Citron)
  - No `invariant` on fragment outputs (preserves FFMA fusion)
  - No `textureGrad` on sampler3D
  - Explicit std140 UBO bindings (binding 0 = VS c[96], binding 1 = PS c[32] + state)
  - Explicit sampler2D bindings 0..3
  - Unified VS->PS interpolant interface across all 25 VS and 8 PS!
  - Generates both AlphaTest and EarlyZ (KILLS_PIXELS == 0) fragment variants.
"""
import argparse
import os
import re
import struct
import sys
from pathlib import Path

sys.stdout.reconfigure(encoding="utf-8", errors="replace")

OPCODES = {
    0: "nop", 1: "mov", 2: "add", 3: "sub", 4: "mad", 5: "mul", 6: "rcp", 7: "rsq",
    8: "dp3", 9: "dp4", 10: "min", 11: "max", 12: "slt", 13: "sge", 14: "exp", 15: "log",
    16: "lit", 17: "dst", 18: "lrp", 19: "frc", 20: "m4x4", 21: "m4x3", 22: "m3x4", 23: "m3x3",
    24: "m3x2", 31: "dcl", 32: "pow", 33: "crs", 35: "abs", 36: "nrm",
    46: "mova", 64: "texcoord", 65: "texkill", 66: "tex", 78: "expp", 79: "logp",
    80: "cnd", 81: "def", 88: "cmp", 90: "dp2add",
    0xfffe: "comment", 0xffff: "end",
}

USAGES = [
    "position", "blendweight", "blendindices", "normal", "psize", "texcoord",
    "tangent", "binormal", "tessfactor", "positiont", "color", "fog", "depth", "sample",
]

# Matches vshader.c vertex_shaders[] order (indices 0..24)
VSHADER_LIST = [
    ("unlit_base",        "VSHADERS/UNLIT/base.vso"),
    ("unlit_bspecenv",    "VSHADERS/UNLIT/bspecenv.vso"),
    ("unlit_specenv",     "VSHADERS/UNLIT/specenv.vso"),
    ("unlit_luminous",    "VSHADERS/UNLIT/luminous.vso"),
    ("shadow_shadow",     "VSHADERS/SHADOW/shadow.vso"),
    ("shadow_shad_1t",    "VSHADERS/SHADOW/shad_1t.vso"),
    ("shadow_shad_2t",    "VSHADERS/SHADOW/shad_2t.vso"),
    ("prelit_t1",         "VSHADERS/PRELIT/t1.vso"),
    ("prelit_t1_tt",      "VSHADERS/PRELIT/t1_tt.vso"),
    ("prelit_t2",         "VSHADERS/PRELIT/t2.vso"),
    ("prelit_t3",         "VSHADERS/PRELIT/t3.vso"),
    ("prelit_t3nodark",   "VSHADERS/PRELIT/t3nodark.vso"),
    ("prelit_refl",       "VSHADERS/PRELIT/refl.vso"),
    ("prelit_spec1",      "VSHADERS/PRELIT/spec1.vso"),
    ("prelit_pretrans",   "VSHADERS/PRELIT/pretrans.vso"),
    ("skinned_unlit_basic",    "VSHADERS/SKINNED/UNLIT/basic.vso"),
    ("skinned_unlit_luminous", "VSHADERS/SKINNED/UNLIT/luminous.vso"),
    ("skinned_prelit_t1",      "VSHADERS/SKINNED/PRELIT/t1.vso"),
    ("skinned_prelit_t1_tt",   "VSHADERS/SKINNED/PRELIT/t1_tt.vso"),
    ("unlit_tt_base",     "VSHADERS/UNLIT/tt_base.vso"),
    ("unlit_tt_lum",      "VSHADERS/UNLIT/tt_lum.vso"),
    ("test_test",         "VSHADERS/TEST/test.vso"),
    ("test_norm",         "VSHADERS/TEST/norm.vso"),
    ("test_spec",         "VSHADERS/TEST/spec.vso"),
    ("unlit_aspecenv",    "VSHADERS/UNLIT/aspecenv.vso"),
]

# Matches pshader.c pixel_shaders[] order (indices 0..7)
PSHADER_LIST = [
    ("effects_blur",    "PSHADERS/EFFECTS/blur.pso"),
    ("unlit_base",      "PSHADERS/UNLIT/base.pso"),
    ("unlit_baseenv",   "PSHADERS/UNLIT/baseenv.pso"),
    ("unlit_bspecenv",  "PSHADERS/UNLIT/bspecenv.pso"),
    ("unlit_env",       "PSHADERS/UNLIT/env.pso"),
    ("unlit_specenv",   "PSHADERS/UNLIT/specenv.pso"),
    ("unlit_passtex",   "PSHADERS/UNLIT/passtex.pso"),
    ("unlit_passcol",   "PSHADERS/UNLIT/passcol.pso"),
]


def reg_type(tok: int) -> int:
    return ((tok >> 28) & 0x7) | (((tok >> 11) & 0x3) << 3)


def parse_tokens(path: Path):
    raw = path.read_bytes()
    words = struct.unpack(f"<{len(raw)//4}I", raw)
    ver = words[0]
    is_ps = (ver >> 16) == 0xffff
    maj, mn = (ver >> 8) & 0xff, ver & 0xff
    insns = []
    i = 1
    while i < len(words):
        ins = words[i]; i += 1
        op = ins & 0xffff
        if op == 0xffff:
            break
        if op == 0xfffe:
            i += (ins >> 16) & 0x7fff
            continue
        if maj >= 2:
            n_params = (ins >> 24) & 0xf
            params = list(words[i:i + n_params]); i += n_params
        else:
            if op == 0: n_params = 0
            elif op == 81: n_params = 5
            elif op == 31: n_params = 2
            elif op in (64, 65, 66): n_params = 1
            elif op in (1, 6, 7, 14, 15, 16, 19, 35, 36, 46, 78, 79): n_params = 2
            elif op in (2, 3, 5, 8, 9, 10, 11, 12, 13, 17, 20, 21, 22, 23, 24, 32, 33): n_params = 3
            elif op in (4, 18, 80, 88, 90): n_params = 4
            else:
                raise RuntimeError(f"Unhandled SM1 op {op} in {path}")
            params = list(words[i:i + n_params]); i += n_params
        insns.append((op, ins, params))
    return is_ps, maj, mn, insns


def swizzle_str(tok: int) -> str:
    sw = (tok >> 16) & 0xff
    ch = "xyzw"
    return "".join(ch[(sw >> (2 * i)) & 3] for i in range(4))


def wmask_str(tok: int) -> str:
    wm = (tok >> 16) & 0xf
    if wm == 0 or wm == 0xf:
        return "xyzw"
    ch = "xyzw"
    return "".join(ch[i] for i in range(4) if (wm >> i) & 1)


def apply_src_mod(tok: int, expr: str) -> str:
    m = (tok >> 24) & 0xf
    if m == 0: return expr
    if m == 1: return f"(-({expr}))"
    if m == 2: return f"(({expr}) - 0.5)"
    if m == 3: return f"(-(({expr}) - 0.5))"
    if m == 4: return f"(({expr}) * 2.0 - 1.0)"
    if m == 5: return f"(-(({expr}) * 2.0 - 1.0))"
    if m == 6: return f"(1.0 - ({expr}))"
    if m == 7: return f"(({expr}) * 2.0)"
    if m == 11: return f"abs({expr})"
    if m == 12: return f"(-abs({expr}))"
    raise RuntimeError(f"Unhandled src mod {m}")


def translate_vs(name: str, path: Path) -> str:
    is_ps, maj, mn, insns = parse_tokens(path)
    assert not is_ps

    # Collect local def constants and declared inputs
    defs = {}
    in_decls = {}
    temps = set()
    used_a0 = False

    for op, ins, params in insns:
        if op == 81:
            num = params[0] & 0x7ff
            fs = [struct.unpack("<f", struct.pack("<I", p))[0] for p in params[1:5]]
            defs[num] = fs
        elif op == 31:
            u, d = params[0], params[1]
            idx = d & 0x7ff
            usage = USAGES[u & 0x1f]
            uidx = (u >> 16) & 0xf
            in_decls[idx] = (usage, uidx)
        else:
            for p in params:
                rt = reg_type(p)
                if rt == 0:
                    temps.add(p & 0x7ff)
                elif rt == 3:
                    used_a0 = True
                if p & (1 << 13):
                    used_a0 = True

    def c_ref(num: int, rel: bool) -> str:
        if not rel and num in defs:
            return f"dc{num}"
        if rel:
            return f"c[clamp({num} + a0x, 0, 95)]"
        return f"c[{num}]"

    def src_expr(tok: int) -> str:
        rt = reg_type(tok)
        num = tok & 0x7ff
        rel = bool(tok & (1 << 13))
        sw = swizzle_str(tok)
        if rt == 0: base = f"r{num}"
        elif rt == 1:
            # D3DDECLTYPE_D3DCOLOR (v5/v6) is uploaded with isBgra=0 for 100% HW/emu parity;
            # swizzle BGRA->RGBA explicitly via v5_rgba / v6_rgba.
            base = f"v{num}_rgba" if num in (5, 6) else f"v{num}"
        elif rt == 2: base = c_ref(num, rel)
        else: raise RuntimeError(f"VS unexpected src rt={rt} in {name}")
        expr = f"{base}.{sw}"
        return apply_src_mod(tok, expr)

    def dst_lhs(tok: int):
        rt = reg_type(tok)
        num = tok & 0x7ff
        wm = wmask_str(tok)
        sat = bool((tok >> 20) & 1)
        if rt == 0: base = f"r{num}"
        elif rt == 3: base = "a0"
        elif rt == 4:
            if num == 0: base = "oPos"
            elif num == 1: base = "oFog_v"
            else: base = "oPts_v"
        elif rt == 5: base = f"oD{num}_v"
        elif rt == 6: base = f"oT{num}_v"
        else: raise RuntimeError(f"VS unexpected dst rt={rt} in {name}")
        return base, wm, sat

    def emit_assign(dst_tok: int, rhs_vec4: str) -> str:
        base, wm, sat = dst_lhs(dst_tok)
        n = len(wm)
        if base == "a0":
            return f"    a0x = int(floor(({rhs_vec4}).x + 0.5));"
        if base == "oFog_v":
            val = f"({rhs_vec4}).x"
            if sat: val = f"clamp({val}, 0.0, 1.0)"
            return f"    oFog_v = {val};"
        rhs = f"({rhs_vec4}).{wm}" if n < 4 else f"({rhs_vec4})"
        if sat:
            rhs = f"clamp({rhs}, 0.0, 1.0)"
        return f"    {base}.{wm} = {rhs};"

    lines = [
        "#version 460",
        f"/* Auto-transpiled from Ford Racing 3 {path.name} (vs_{maj}_{mn}) */",
        "",
        "layout(std140, binding = 0) uniform VsConstants {",
        "    vec4 c[96];",
        "    vec4 u_vs_misc; /* x=flip_y (-1 for D3D9), y=pretransformed_2d, z=inv_w, w=inv_h */",
        "};",
        "",
    ]
    # Standard vertex input attribute slots matching vshader.c declarations:
    # 0=v0(pos), 1=v1(blendweight), 2=v2(blendindices), 3=v3(normal),
    # 5=v5(color), 7=v7(uv0), 8=v8(uv1/tangent), 9=v9(uv2/binormal)
    for loc in sorted(in_decls.keys()):
        usage, uidx = in_decls[loc]
        lines.append(f"layout(location = {loc}) in vec4 v{loc}; /* {usage}{uidx} */")

    lines += [
        "",
        "layout(location = 0) out vec4 oD0;",
        "layout(location = 1) out vec4 oD1;",
        "layout(location = 2) out vec4 oT0;",
        "layout(location = 3) out vec4 oT1;",
        "layout(location = 4) out vec4 oT2;",
        "layout(location = 5) out vec4 oT3;",
        "layout(location = 6) out vec4 oT4;",
        "layout(location = 7) out float oFog;",
        "",
        "void main() {",
        "    vec4 oPos = vec4(0.0, 0.0, 0.0, 1.0);",
        "    vec4 oD0_v = vec4(1.0);",
        "    vec4 oD1_v = vec4(0.0);",
        "    vec4 oT0_v = vec4(0.0);",
        "    vec4 oT1_v = vec4(0.0);",
        "    vec4 oT2_v = vec4(0.0);",
        "    vec4 oT3_v = vec4(0.0);",
        "    vec4 oT4_v = vec4(0.0);",
        "    float oFog_v = 1.0;",
    ]
    if used_a0:
        lines.append("    int a0x = 0;")
    if 5 in in_decls:
        lines.append("    vec4 v5_rgba = v5.bgra;")
    if 6 in in_decls:
        lines.append("    vec4 v6_rgba = v6.bgra;")
    for t in sorted(temps):
        lines.append(f"    vec4 r{t} = vec4(0.0);")
    for k, fs in sorted(defs.items()):
        lines.append(f"    const vec4 dc{k} = vec4({fs[0]:.8g}, {fs[1]:.8g}, {fs[2]:.8g}, {fs[3]:.8g});")

    for op, ins, params in insns:
        if op in (0, 31, 81):
            continue
        opname = OPCODES[op]
        if opname == "mov":
            lines.append(emit_assign(params[0], src_expr(params[1])))
        elif opname == "mova":
            lines.append(f"    a0x = int(floor(({src_expr(params[1])}).x + 0.5));")
        elif opname == "add":
            lines.append(emit_assign(params[0], f"{src_expr(params[1])} + {src_expr(params[2])}"))
        elif opname == "sub":
            lines.append(emit_assign(params[0], f"{src_expr(params[1])} - {src_expr(params[2])}"))
        elif opname == "mul":
            lines.append(emit_assign(params[0], f"{src_expr(params[1])} * {src_expr(params[2])}"))
        elif opname == "mad":
            lines.append(emit_assign(params[0], f"fma({src_expr(params[1])}, {src_expr(params[2])}, {src_expr(params[3])})"))
        elif opname == "min":
            lines.append(emit_assign(params[0], f"min({src_expr(params[1])}, {src_expr(params[2])})"))
        elif opname == "max":
            lines.append(emit_assign(params[0], f"max({src_expr(params[1])}, {src_expr(params[2])})"))
        elif opname == "slt":
            lines.append(emit_assign(params[0], f"vec4(lessThan({src_expr(params[1])}, {src_expr(params[2])}))"))
        elif opname == "sge":
            lines.append(emit_assign(params[0], f"vec4(greaterThanEqual({src_expr(params[1])}, {src_expr(params[2])}))"))
        elif opname == "dp3":
            lines.append(emit_assign(params[0], f"vec4(dot(({src_expr(params[1])}).xyz, ({src_expr(params[2])}).xyz))"))
        elif opname == "dp4":
            lines.append(emit_assign(params[0], f"vec4(dot({src_expr(params[1])}, {src_expr(params[2])}))"))
        elif opname == "rcp":
            lines.append(emit_assign(params[0], f"vec4(1.0 / (({src_expr(params[1])}).x))"))
        elif opname == "rsq":
            lines.append(emit_assign(params[0], f"vec4(inversesqrt(max(abs(({src_expr(params[1])}).x), 1e-20)))"))
        elif opname in ("log", "logp"):
            lines.append(emit_assign(params[0], f"vec4(log2(max(abs(({src_expr(params[1])}).x), 1e-20)))"))
        elif opname in ("exp", "expp"):
            lines.append(emit_assign(params[0], f"vec4(exp2(({src_expr(params[1])}).x))"))
        elif opname == "frc":
            lines.append(emit_assign(params[0], f"fract({src_expr(params[1])})"))
        elif opname == "abs":
            lines.append(emit_assign(params[0], f"abs({src_expr(params[1])})"))
        elif opname in ("m4x4", "m4x3", "m3x3"):
            s0 = src_expr(params[1])
            s1_tok = params[2]
            c_num = s1_tok & 0x7ff
            rel = bool(s1_tok & (1 << 13))
            rows = 4 if opname == "m4x4" else 3
            cols = 4 if opname in ("m4x4", "m4x3") else 3
            comps = []
            for r_i in range(rows):
                cr = c_ref(c_num + r_i, rel)
                if cols == 4:
                    comps.append(f"dot({s0}, {cr})")
                else:
                    comps.append(f"dot(({s0}).xyz, ({cr}).xyz)")
            while len(comps) < 4:
                comps.append("0.0")
            lines.append(emit_assign(params[0], f"vec4({', '.join(comps)})"))
        else:
            raise RuntimeError(f"Unsupported VS opcode '{opname}' in {name}")

    lines += [
        "    if (u_vs_misc.y > 0.5) {",
        "        /* pretransformed screen-space shader (pretrans.vso) */",
        "        gl_Position = vec4(oPos.x * u_vs_misc.z * 2.0 - 1.0, 1.0 - oPos.y * u_vs_misc.w * 2.0, oPos.z, 1.0);",
        "    } else {",
        "        gl_Position = vec4(oPos.x, oPos.y * u_vs_misc.x, oPos.z, oPos.w);",
        "    }",
        "    oD0 = oD0_v;",
        "    oD1 = oD1_v;",
        "    oT0 = oT0_v;",
        "    oT1 = oT1_v;",
        "    oT2 = oT2_v;",
        "    oT3 = oT3_v;",
        "    oT4 = oT4_v;",
        "    oFog = clamp(oFog_v, 0.0, 1.0);",
        "}",
    ]
    return "\n".join(lines) + "\n"


def translate_ps(name: str, path: Path, alpha_test: bool) -> str:
    is_ps, maj, mn, insns = parse_tokens(path)
    assert is_ps

    lines = [
        "#version 460",
        f"/* Auto-transpiled from Ford Racing 3 {path.name} (ps_{maj}_{mn}, alpha_test={int(alpha_test)}) */",
        "",
        "layout(location = 0) in vec4 v0;",
        "layout(location = 1) in vec4 v1;",
        "layout(location = 2) in vec4 t0;",
        "layout(location = 3) in vec4 t1;",
        "layout(location = 4) in vec4 t2;",
        "layout(location = 5) in vec4 t3;",
        "layout(location = 6) in vec4 t4;",
        "layout(location = 7) in float v_fog;",
        "",
        "layout(location = 0) out vec4 out_color;",
        "",
        "layout(binding = 0) uniform sampler2D s0;",
        "layout(binding = 1) uniform sampler2D s1;",
        "layout(binding = 2) uniform sampler2D s2;",
        "layout(binding = 3) uniform sampler2D s3;",
        "",
        "layout(std140, binding = 1) uniform PsConstants {",
        "    vec4 c[32];",
        "    vec4 u_fog_color;   /* rgb=fog color, w=fog_enable */",
        "    vec4 u_alpha_test;  /* x=alpha_ref (0..1), y=alpha_func (0=off,1=GE,2=GT,3=LT,4=LE,5=NE), z=0, w=0 */",
        "};",
        "",
        "void main() {",
        "    vec4 r0 = vec4(0.0);",
        "    vec4 r1 = vec4(0.0);",
        "    vec4 r2 = vec4(0.0);",
        "    vec4 r3 = vec4(0.0);",
        "    vec4 r4 = vec4(0.0);",
        "    vec4 oC0 = vec4(0.0, 0.0, 0.0, 1.0);",
    ]

    if maj == 1:
        # ps_1_1 (only effects/blur.pso!)
        lines += [
            "    vec4 st0 = t0;",
            "    vec4 st1 = t1;",
            "    vec4 st2 = t2;",
            "    vec4 st3 = t3;",
        ]
        for op, ins, params in insns:
            if op in (0, 31, 81):
                continue
            opname = OPCODES[op]
            if opname == "tex":
                n = params[0] & 0x7ff
                lines.append(f"    st{n} = texture(s{n}, t{n}.xy);")
            else:
                def ps1_src(tok):
                    rt = reg_type(tok); num = tok & 0x7ff; sw = swizzle_str(tok)
                    if rt == 0: b = f"r{num}"
                    elif rt == 1: b = f"v{num}"
                    elif rt == 2: b = f"c[{num}]"
                    elif rt == 3: b = f"st{num}"
                    else: raise RuntimeError(f"PS1 src rt={rt}")
                    return apply_src_mod(tok, f"{b}.{sw}")
                dst_n = params[0] & 0x7ff
                wm = wmask_str(params[0])
                sat = bool((params[0] >> 20) & 1)
                if opname == "mov": rhs = ps1_src(params[1])
                elif opname == "mad": rhs = f"fma({ps1_src(params[1])}, {ps1_src(params[2])}, {ps1_src(params[3])})"
                elif opname == "add": rhs = f"({ps1_src(params[1])} + {ps1_src(params[2])})"
                elif opname == "mul": rhs = f"({ps1_src(params[1])} * {ps1_src(params[2])})"
                else: raise RuntimeError(f"PS1 op {opname}")
                if sat: rhs = f"clamp({rhs}, 0.0, 1.0)"
                lines.append(f"    r{dst_n}.{wm} = ({rhs}).{wm};")
        lines.append("    oC0 = r0;")
    else:
        # ps_2_0
        def ps2_src(tok):
            rt = reg_type(tok); num = tok & 0x7ff; sw = swizzle_str(tok)
            if rt == 0: b = f"r{num}"
            elif rt == 1: b = f"v{num}"
            elif rt == 2: b = f"c[{num}]"
            elif rt == 3: b = f"t{num}"
            elif rt == 10: b = f"s{num}"
            else: raise RuntimeError(f"PS2 src rt={rt} in {name}")
            if rt == 10:
                return b
            return apply_src_mod(tok, f"{b}.{sw}")

        def ps2_emit(dst_tok, rhs):
            rt = reg_type(dst_tok); num = dst_tok & 0x7ff; wm = wmask_str(dst_tok)
            sat = bool((dst_tok >> 20) & 1)
            if rt == 0: b = f"r{num}"
            elif rt == 8: b = f"oC{num}"
            else: raise RuntimeError(f"PS2 dst rt={rt} in {name}")
            expr = f"({rhs}).{wm}" if len(wm) < 4 else f"({rhs})"
            if sat: expr = f"clamp({expr}, 0.0, 1.0)"
            return f"    {b}.{wm} = {expr};"

        for op, ins, params in insns:
            if op in (0, 31, 81):
                continue
            opname = OPCODES[op]
            if opname == "tex":
                coord = ps2_src(params[1])
                samp = ps2_src(params[2])
                lines.append(ps2_emit(params[0], f"texture({samp}, ({coord}).xy)"))
            elif opname == "mov":
                lines.append(ps2_emit(params[0], ps2_src(params[1])))
            elif opname == "add":
                lines.append(ps2_emit(params[0], f"{ps2_src(params[1])} + {ps2_src(params[2])}"))
            elif opname == "sub":
                lines.append(ps2_emit(params[0], f"{ps2_src(params[1])} - {ps2_src(params[2])}"))
            elif opname == "mul":
                lines.append(ps2_emit(params[0], f"{ps2_src(params[1])} * {ps2_src(params[2])}"))
            elif opname == "mad":
                lines.append(ps2_emit(params[0], f"fma({ps2_src(params[1])}, {ps2_src(params[2])}, {ps2_src(params[3])})"))
            elif opname == "nrm":
                s = ps2_src(params[1])
                lines.append(ps2_emit(params[0], f"vec4(normalize(({s}).xyz), 1.0)"))
            elif opname == "dp3":
                lines.append(ps2_emit(params[0], f"vec4(dot(({ps2_src(params[1])}).xyz, ({ps2_src(params[2])}).xyz))"))
            elif opname == "pow":
                lines.append(ps2_emit(params[0], f"vec4(pow(max(abs(({ps2_src(params[1])}).x), 1e-6), ({ps2_src(params[2])}).x))"))
            else:
                raise RuntimeError(f"Unsupported PS2 opcode '{opname}' in {name}")

    # Apply D3D9 fog blend
    lines += [
        "    if (u_fog_color.w > 0.5) {",
        "        oC0.rgb = mix(u_fog_color.rgb, oC0.rgb, clamp(v_fog, 0.0, 1.0));",
        "    }",
    ]
    # Only emit discard in AlphaTest variant; EarlyZ variant has KILLS_PIXELS == 0!
    # u_alpha_test.y holds exact D3DCMPFUNC: 1=NEVER, 2=LESS, 3=EQUAL, 4=LEQUAL, 5=GREATER, 6=NOTEQUAL, 7=GEQUAL, 8=ALWAYS
    if alpha_test:
        lines += [
            "    int afunc = int(u_alpha_test.y + 0.5);",
            "    if (afunc > 0 && afunc < 8) {",
            "        float aref = u_alpha_test.x;",
            "        bool kill_px = false;",
            "        if (afunc == 1)      kill_px = true;",
            "        else if (afunc == 2) kill_px = !(oC0.a <  aref - 0.0015);",
            "        else if (afunc == 3) kill_px = !(abs(oC0.a - aref) <= 0.0020);",
            "        else if (afunc == 4) kill_px = !(oC0.a <= aref + 0.0015);",
            "        else if (afunc == 5) kill_px = !(oC0.a >  aref + 0.0015);",
            "        else if (afunc == 6) kill_px = !(abs(oC0.a - aref) >  0.0020);",
            "        else if (afunc == 7) kill_px = !(oC0.a >= aref - 0.0015);",
            "        if (kill_px) {",
            "            discard;",
            "        }",
            "    }",
        ]
    lines += [
        "    out_color = oC0;",
        "}",
    ]
    return "\n".join(lines) + "\n"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--game-data", required=True)
    ap.add_argument("--out-dir", required=True)
    args = ap.parse_args()

    gd = Path(args.game_data)
    out = Path(args.out_dir)
    out.mkdir(parents=True, exist_ok=True)

    for stem, rel in VSHADER_LIST:
        src = gd / rel
        glsl = translate_vs(stem, src)
        (out / f"fr3_{stem}.vert.glsl").write_text(glsl, encoding="utf-8", newline="\n")

    for stem, rel in PSHADER_LIST:
        src = gd / rel
        # EarlyZ (0 discard, KILLS_PIXELS==0) + AlphaTest variants
        (out / f"fr3_{stem}_ez.frag.glsl").write_text(translate_ps(stem, src, False), encoding="utf-8", newline="\n")
        (out / f"fr3_{stem}_at.frag.glsl").write_text(translate_ps(stem, src, True), encoding="utf-8", newline="\n")

    print(f"Generated {len(VSHADER_LIST)} VS + {len(PSHADER_LIST)*2} PS GLSL 4.60 shaders into {out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
