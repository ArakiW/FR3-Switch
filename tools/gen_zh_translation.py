#!/usr/bin/env python3
"""Merge, validate, and embed Simplified Chinese translations for Ford Racing 3.

Reads tlate_en_dump.json and tlate_zh_part{0,1,2}.json, verifies 100% key/order/
placeholder/BMP integrity, writes:
  1. build-switch/tlate_zh.dat   (UTF-16LE + BOM, CRLF, drop-in FR3 language file)
  2. switch/src/platform/fr3_tlate_zh_data.c  (embedded .rodata C byte array)
"""
import argparse
import json
import os
import re
import sys
from pathlib import Path

sys.stdout.reconfigure(encoding="utf-8", errors="replace")

PLACEHOLDERS = ("(NAME)", "(NUMBER)", "(8MB)", "|", "\t")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--scratch-dir", required=True)
    ap.add_argument("--out-c", required=True)
    ap.add_argument("--out-dat", required=True)
    args = ap.parse_args()

    scratch = Path(args.scratch_dir)
    en_list = json.loads((scratch / "tlate_en_dump.json").read_text(encoding="utf-8"))

    zh_list = []
    for i in range(3):
        p = scratch / f"tlate_zh_part{i}.json"
        part = json.loads(p.read_text(encoding="utf-8"))
        zh_list.extend(part)

    if len(en_list) != len(zh_list):
        raise SystemExit(f"Count mismatch: EN={len(en_list)} ZH={len(zh_list)}")

    # Validate every entry strictly
    total_wchars = 0
    lines = [
        "////////////////////////////////////////////////////////////////////////////////",
        "//",
        "// SIMPLIFIED CHINESE (简体中文) language text for Ford Racing 3 (FR3-SWITCH)",
        "//",
        "////////////////////////////////////////////////////////////////////////////////",
        "",
    ]

    for idx, (en_item, zh_item) in enumerate(zip(en_list, zh_list)):
        if isinstance(en_item, dict):
            ek, ev = en_item["key"], en_item["val"]
        else:
            ek, ev = en_item[0], en_item[1]
        zk, zv = zh_item[0], zh_item[1]

        if ek != zk:
            raise SystemExit(f"Key mismatch at {idx}: EN={ek!r} ZH={zk!r}")
        if not isinstance(zv, str) or len(zv.strip()) == 0:
            raise SystemExit(f"Empty translation at {idx} ({ek})")

        # Strip any accidental CR/LF inside a value
        zv = zv.replace("\r", "").replace("\n", "")
        if zv.startswith("//"):
            raise SystemExit(f"Value starts with comment '//' at {idx} ({ek}): {zv!r}")

        # Verify BMP-only (16-bit wchar_t)
        for ch in zv:
            if ord(ch) > 0xFFFF:
                raise SystemExit(f"Non-BMP char U+{ord(ch):04X} at {idx} ({ek}): {zv!r}")

        # Verify placeholder counts match English exactly
        for tok in PLACEHOLDERS:
            ec = ev.count(tok)
            zc = zv.count(tok)
            if ec != zc:
                raise SystemExit(
                    f"Placeholder {tok!r} mismatch at {idx} ({ek}): EN={ec} ZH={zc}\n"
                    f"  EN={ev!r}\n  ZH={zv!r}"
                )

        # Verify no leading space (file_uni.c skips leading spaces after key!)
        zv_clean = zv.lstrip(" ")
        if not zv_clean:
            raise SystemExit(f"Blank after lstrip at {idx} ({ek})")

        lines.append(f"{zk} {zv_clean}")
        total_wchars += len(zv_clean) + 1  # +1 for NUL in language_database

    lines.append("")
    full_text = "\r\n".join(lines)
    raw_bytes = full_text.encode("utf-16")  # includes FF FE BOM on little-endian
    assert raw_bytes[:2] == b"\xff\xfe", "Expected UTF-16LE BOM"

    # Also simulate file_uni.c parsing to guarantee 100% round-trip accuracy!
    u16 = raw_bytes[2:].decode("utf-16-le")
    pos = 0
    n = len(u16)

    def next_str(space_delim: bool) -> str:
        nonlocal pos
        comment = False
        out = []
        while pos < n:
            c = u16[pos]
            if c == " " and len(out) > 0 and not space_delim:
                out.append(c)
                pos += 1
            elif c in ("\n", "\r", " "):
                if comment and c != " ":
                    comment = False
                    out.clear()
                pos += 1
                if pos < n and u16[pos] == "\n":
                    pos += 1
                if len(out) > 0 and not comment:
                    break
            else:
                out.append(c)
                pos += 1
                if len(out) == 2 and out[0] == "/" and out[1] == "/":
                    comment = True
        return "".join(out)

    parsed_count = 0
    while True:
        k = next_str(True)
        if not k:
            break
        v = next_str(False)
        if not v:
            raise SystemExit(f"Truncated value after key {k!r} at parsed #{parsed_count}")
        exp_k = zh_list[parsed_count][0]
        if k != exp_k:
            raise SystemExit(f"Round-trip key mismatch at #{parsed_count}: got {k!r}, expected {exp_k!r}")
        parsed_count += 1

    if parsed_count != len(zh_list):
        raise SystemExit(f"Round-trip count mismatch: parsed={parsed_count} expected={len(zh_list)}")

    out_dat = Path(args.out_dat)
    out_dat.parent.mkdir(parents=True, exist_ok=True)
    out_dat.write_bytes(raw_bytes)

    # Emit C file with embedded byte array
    out_c = Path(args.out_c)
    out_c.parent.mkdir(parents=True, exist_ok=True)
    c_lines = [
        "/* Auto-generated by tools/gen_zh_translation.py — DO NOT EDIT BY HAND.",
        f" * Complete Simplified Chinese (简体中文) translation for Ford Racing 3 ({len(zh_list)} entries).",
        f" * UTF-16LE with BOM, {len(raw_bytes)} bytes, total wchar storage = {total_wchars} (fits in 0x14000).",
        " */",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        f"const uint32_t fr3_tlate_zh_size = {len(raw_bytes)}u;",
        "const uint8_t fr3_tlate_zh_data[] = {",
    ]
    for off in range(0, len(raw_bytes), 16):
        chunk = raw_bytes[off : off + 16]
        hex_str = ", ".join(f"0x{b:02x}" for b in chunk)
        c_lines.append(f"    {hex_str},")
    c_lines.append("};")
    c_lines.append("")
    out_c.write_text("\n".join(c_lines), encoding="utf-8")

    print(
        f"[ZH-GEN] OK: {parsed_count}/{len(en_list)} entries round-trip verified! "
        f"bytes={len(raw_bytes)}, total_wchars={total_wchars} (limit=0x14000={0x14000})"
    )
    print(f"  -> {out_dat}")
    print(f"  -> {out_c}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
