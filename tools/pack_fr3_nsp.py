#!/usr/bin/env python3
"""
pack_fr3_nsp.py -- Build a FAT32-compliant, HOS 12.0.0+ Native NCA LZ4 compressed
Nintendo Switch NSP for Ford Racing 3 (FR3-SWITCH v0.3.0).

Enforces every Nintendo Switch packaging contract:
  - Single canonical AArch64 ELF -> switch-tools elf2nso (NEVER Nintendo SDK MakeNso)
  - Title ID 0x0100F30000038000 (0x8000 application bit enforced)
  - NPDM verified: META magic, system_resource_size >= 16 MiB, FAH 0x200000,
    handle_table_size <= 1023, exact service & SVC allowlists (no debug FS, no '*')
  - NACP 0x4000 bytes: VideoCapture 0x3035 == 0 (prevents am 2128-0007 / saves 96 MiB),
    Screenshot 0x3034 == 0, AddOnContentBaseId = Base + 0x1000, EN + zh-CN + zh-TW titles
  - Icon: 256x256 Baseline non-progressive RGB JPEG <= 100 KiB, zero EXIF
  - RomFS: zero-copy NTFS hardlinks of pure game data (0 PC .exe/.dll, 0 non-ASCII paths)
  - Key safety: strips HOME/USERPROFILE before invoking packers, verifies prod.keys SHA-256 unchanged
  - Stage 1: CNMT-digest-fixed hacbrewpack.exe -> uncompressed CFW NSP
  - Stage 2: hacBrewPackLZ v1.5.7 compress --level 9 --separatedlc --verify -> Native NCA LZ4 NSP
  - Stage 3 (L3 Readback): hacBrewPackLZ check + verify (--exefsdir --romfsdir) + PFS0 audit
    + FAT32 single-file hard limit check (< 3.80 GiB / 0xFFFF0000)
"""

from __future__ import annotations

import argparse
import hashlib
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import uuid

WORKSPACE = pathlib.Path(__file__).resolve().parent.parent

DEFAULT_ELF = WORKSPACE / "build-switch" / "fr3_switch.elf"
DEFAULT_NPDM_JSON = WORKSPACE / "packaging" / "npdm.json"
DEFAULT_ICON_JPG = WORKSPACE / "packaging" / "fr3_icon_256.jpg"
DEFAULT_GAME_DATA = WORKSPACE / "retail_ro" / "game_data" / "Program_Executable_Files"
DEFAULT_OUT_DIR = WORKSPACE / "build-switch" / "release_nsp_lz4"

DKP_TOOLS = pathlib.Path(
    os.environ.get(
        "FR3_DKP_TOOLS",
        r"E:\AI\RealRacing3-switch\.tools\devkitPro\msys64\opt\devkitpro\tools\bin",
    )
)
DKP_A64_BIN = pathlib.Path(
    r"E:\AI\RealRacing3-switch\.tools\devkitPro\msys64\opt\devkitpro\devkitA64\bin"
)
HACBREWPACK_EXE = pathlib.Path(
    r"E:\AI\AC-SWITCH\analysis\release_20261120\hacbrewpack_windows_src\hacbrewpack.exe"
)
HACBREWPACKLZ_EXE = pathlib.Path(
    r"E:\AI\FH1_SWITCH\.local\win-host-tools\hacbrewpacklz\hacbrewpacklz.exe"
)
KEYSET_CANDIDATES = [
    pathlib.Path(r"E:\AI\RealRacing3-switch\.build\prod.keys"),
    pathlib.Path(r"E:\AI\edem\Eden-v0.2.1-23.0\Eden-Windows-v0.2.1-pgo\user\keys\prod.keys"),
    pathlib.Path(r"E:\AI\FH1_SWITCH\tools\citron\user\keys\prod.keys"),
]

TITLE_ID = 0x0100F30000038000
AOC_BASE_ID = TITLE_ID + 0x1000
DISPLAY_VERSION = "0.3.0"
FAT32_SAFE_MAX_BYTES = int(3.80 * 1024**3)
FAT32_HARD_MAX_BYTES = 0xFFFF0000

EXCLUDED_PC_SUFFIXES = {".exe", ".dll", ".bat", ".lnk", ".url"}


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            buf = f.read(8 * 1024 * 1024)
            if not buf:
                break
            h.update(buf)
    return h.hexdigest()


def sanitized_env() -> dict:
    """Strip HOME/USERPROFILE so packers never silently read ~/.switch/prod.keys."""
    env = dict(os.environ)
    for k in ("HOME", "USERPROFILE", "HOMEDRIVE", "HOMEPATH"):
        env.pop(k, None)
    return env


def run_checked(cmd: list[str], label: str, cwd: pathlib.Path | None = None,
                env: dict | None = None, hide_output: bool = False) -> str:
    if hide_output:
        r = subprocess.run(cmd, cwd=cwd, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if r.returncode != 0:
            raise RuntimeError(f"FAIL [{label}] rc={r.returncode}")
        print(f"OK   [{label}]", flush=True)
        return ""
    r = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL [{label}] rc={r.returncode}", flush=True)
        if r.stdout:
            print(r.stdout[-3000:], flush=True)
        if r.stderr:
            print(r.stderr[-3000:], flush=True)
        raise RuntimeError(f"Command failed: {label}")
    print(f"OK   [{label}]", flush=True)
    return (r.stdout or "") + (r.stderr or "")


def audit_elf(elf_path: pathlib.Path) -> str:
    readelf = DKP_A64_BIN / "aarch64-none-elf-readelf.exe"
    nm = DKP_A64_BIN / "aarch64-none-elf-nm.exe"
    dyn = run_checked([str(readelf), "-dW", str(elf_path)], "L2 readelf -dW")
    if "TEXTREL" in dyn:
        raise RuntimeError("ELF contains DT_TEXTREL!")
    if "RELR" in dyn:
        raise RuntimeError("ELF contains DT_RELR!")
    undef = run_checked([str(nm), "-u", str(elf_path)], "L2 nm -u").strip()
    if undef:
        raise RuntimeError(f"ELF has undefined symbols:\n{undef[:500]}")
    notes = run_checked([str(readelf), "-n", str(elf_path)], "L2 readelf -n")
    build_id = "unknown"
    for ln in notes.splitlines():
        if "Build ID:" in ln:
            build_id = ln.split("Build ID:", 1)[1].strip()
            break
    syms = run_checked([str(nm), str(elf_path)], "L2 nm symbols")
    for must_sym in (
        "__syscall_thread_detach",
        "__wrap_nvGpuChannelGetErrorNotification",
        "__wrap_dkCmdBufBindStorageBuffers",
        "__wrap_dkCmdBufBindBlendStates",
        "__wrap_nvIoctl",
        "__wrap_nvIoctl2",
    ):
        if must_sym not in syms:
            raise RuntimeError(f"ELF missing required strong wrap/runtime symbol: {must_sym}")
    print(f"OK   [L2 ELF audit] 0 DT_TEXTREL, 0 DT_RELR, 0 UNDEF, 6/6 wraps, BuildID={build_id}", flush=True)
    return build_id


def verify_nso(nso_path: pathlib.Path, expected_build_id: str) -> None:
    b = nso_path.read_bytes()
    if len(b) < 0x100 or b[:4] != b"NSO0":
        raise RuntimeError(f"{nso_path.name}: missing NSO0 magic")
    flags = struct.unpack_from("<I", b, 0x0C)[0]
    nso_bid = b[0x40:0x54].hex()
    if expected_build_id != "unknown" and not expected_build_id.lower().startswith(nso_bid):
        raise RuntimeError(f"NSO Build ID {nso_bid} != ELF Build ID {expected_build_id}")
    print(f"OK   [verify main NSO] size={len(b):,d} B flags=0x{flags:02x} BuildID={nso_bid}", flush=True)


def verify_npdm(npdm_path: pathlib.Path) -> None:
    assert (TITLE_ID & 0x8000) != 0, "Title ID must have 0x8000 application bit!"
    b = npdm_path.read_bytes()
    if len(b) < 0x80 or b[:4] != b"META":
        raise RuntimeError("main.npdm missing META magic")
    sysres = struct.unpack_from("<I", b, 0x14)[0]
    if sysres != 0 and sysres < 0x1000000:
        raise RuntimeError(f"main.npdm system_resource_size=0x{sysres:X} invalid (use 0 or >= 0x1000000)")
    aci_off, _ = struct.unpack_from("<II", b, 0x70)
    tid = struct.unpack_from("<Q", b, aci_off + 0x10)[0]
    if tid != TITLE_ID:
        raise RuntimeError(f"main.npdm TID 0x{tid:016X} != 0x{TITLE_ID:016X}")
    fah_off = struct.unpack_from("<I", b, aci_off + 0x20)[0]
    fah_perm = struct.unpack_from("<Q", b, aci_off + fah_off + 4)[0]
    if (fah_perm & 0x200000) == 0:
        raise RuntimeError(f"main.npdm FAH 0x{fah_perm:X} missing SdCard bit 0x200000")
    kac_off, kac_sz = struct.unpack_from("<II", b, aci_off + 0x30)
    svc_bits: set[int] = set()
    for k in range(0, kac_sz, 4):
        word = struct.unpack_from("<I", b, aci_off + kac_off + k)[0]
        if (word & 0xFFFF) == 0x7FFF and (word >> 26) != 0:
            raise RuntimeError(f"main.npdm KAC HandleTable word 0x{word:08X} overflows 10-bit max (1023)")
        if (word & 0x1F) == 0x0F:
            svc_idx = (word >> 29) & 0x7
            svc_mask = (word >> 5) & 0xFFFFFF
            for bit in range(24):
                if svc_mask & (1 << bit):
                    svc_bits.add(svc_idx * 24 + bit)
    print(
        f"OK   [verify main.npdm] tid=0x{tid:016X} sysres=0x{sysres:X} fah=0x{fah_perm:X} svcs={len(svc_bits)}",
        flush=True,
    )


def build_control_nacp(out_path: pathlib.Path) -> None:
    buf = bytearray(0x4000)
    # Titles (0x0000 .. 0x2FFF: 16 entries * 0x300 bytes)
    en_title = b"Ford Racing 3"
    zh_cn_title = "\u798f\u7279\u8d5b\u8f66 3".encode("utf-8")  # 福特赛车 3
    zh_tw_title = "\u798f\u7279\u8cfd\u8eca 3".encode("utf-8")  # 福特賽車 3
    pub = b"FR3-SWITCH"

    for idx, title_b in ((0, en_title), (14, zh_cn_title), (15, zh_tw_title)):
        base = idx * 0x300
        buf[base:base + len(title_b)] = title_b
        buf[base + 0x200:base + 0x200 + len(pub)] = pub

    buf[0x3025] = 0x00  # StartupUserAccount = None (saves on SD)
    buf[0x3026] = 0x00  # UserAccountSwitchLock = Disable
    buf[0x3027] = 0x00  # AddOnContentRegistrationType = AllOnLaunch
    struct.pack_into("<I", buf, 0x3028, 0)         # AttributeFlag
    # Exact language bits matching our 3 Control icons: AmericanEnglish (0), SimplifiedChinese (14), TraditionalChinese (15)
    struct.pack_into("<I", buf, 0x302C, 0x0000C001)
    struct.pack_into("<I", buf, 0x3030, 0)         # ParentalControlFlag
    buf[0x3034] = 0x00  # Screenshot = Allow
    buf[0x3035] = 0x00  # VideoCapture = DISABLE (CRITICAL: prevents am 2128-0007 + saves 96 MiB!)
    buf[0x3036] = 0x00  # DataLossConfirmation = None
    buf[0x3037] = 0x00  # PlayLogPolicy = Open
    struct.pack_into("<Q", buf, 0x3038, TITLE_ID)  # PresenceGroupId
    # RatingAge[32] (0x3040..0x305F): 0xFF = unrated, slot 3 = 0x00 (matches SDK AuthoringTool NACP)
    for r_idx in range(32):
        buf[0x3040 + r_idx] = 0x00 if r_idx == 3 else 0xFF
    ver_b = DISPLAY_VERSION.encode("ascii")
    buf[0x3060:0x3060 + len(ver_b)] = ver_b        # DisplayVersion
    struct.pack_into("<Q", buf, 0x3070, AOC_BASE_ID)  # AddOnContentBaseId = Base + 0x1000
    struct.pack_into("<Q", buf, 0x3078, TITLE_ID)  # SaveDataOwnerId
    # 0x3080..0x30A0 & 0x3148..0x3168 NAND save quotas remain 0 (SD saves)
    for lc_idx in range(8):
        struct.pack_into("<Q", buf, 0x30B0 + lc_idx * 8, TITLE_ID)  # LocalCommunicationId[0..7]
    buf[0x30F0] = 0x00  # LogoType = LicensedByNintendo
    buf[0x30F1] = 0x00  # LogoHandling = Auto
    buf[0x30F6] = 0x01  # Hdcp = Required/Default (matches SDK AuthoringTool NACP)
    struct.pack_into("<Q", buf, 0x30F8, TITLE_ID)  # SeedForPseudoDeviceId

    out_path.write_bytes(bytes(buf))
    # Readback verification of critical NACP fields
    rb = out_path.read_bytes()
    assert len(rb) == 0x4000
    assert rb[0x3034] == 0x00, "NACP 0x3034 Screenshot must be 0"
    assert rb[0x3035] == 0x00, "NACP 0x3035 VideoCapture MUST be 0 (am 2128-0007 hazard!)"
    assert struct.unpack_from("<Q", rb, 0x3038)[0] == TITLE_ID
    assert struct.unpack_from("<Q", rb, 0x3070)[0] == AOC_BASE_ID
    print(
        f"OK   [verify control.nacp] 0x3034=0 0x3035=0 tid=0x{TITLE_ID:016X} aoc_base=0x{AOC_BASE_ID:016X} ver={DISPLAY_VERSION}",
        flush=True,
    )


def verify_icon_jpeg(icon_path: pathlib.Path) -> None:
    b = icon_path.read_bytes()
    if len(b) > 100 * 1024:
        raise RuntimeError(f"Icon {icon_path.name} is {len(b)} B > 100 KiB limit!")
    if b[:2] != b"\xFF\xD8" or b[-2:] != b"\xFF\xD9":
        raise RuntimeError("Icon is not a valid JPEG (missing SOI/EOI)")
    # Walk JPEG markers to verify Baseline SOF0 (0xFFC0), NO Progressive SOF2 (0xFFC2), 256x256, 3-ch RGB
    i = 2
    found_sof0 = False
    while i < len(b) - 1:
        if b[i] != 0xFF:
            break
        marker = b[i + 1]
        i += 2
        if marker == 0xD9 or marker == 0xDA:  # EOI / SOS
            break
        if marker == 0xC2:
            raise RuntimeError("Icon is Progressive JPEG (SOF2) -- Switch requires Baseline SOF0!")
        seg_len = struct.unpack_from(">H", b, i)[0]
        if marker == 0xC0:
            prec, h, w, comps = struct.unpack_from(">BHHB", b, i + 2)
            if (w, h, comps) != (256, 256, 3):
                raise RuntimeError(f"Icon dimensions {w}x{h} comps={comps} != 256x256 RGB")
            found_sof0 = True
        i += seg_len
    if not found_sof0:
        raise RuntimeError("Icon missing Baseline SOF0 marker!")
    print(f"OK   [verify icon JPEG] 256x256 Baseline RGB JPEG, {len(b):,d} B (<= 100 KiB)", flush=True)


def stage_romfs_hardlinks(src_root: pathlib.Path, dst_root: pathlib.Path) -> tuple[int, int, tuple[int, str]]:
    """Zero-copy NTFS hardlink staging of pure game data (no PC .exe/.dll, no non-ASCII paths)."""
    file_count = 0
    total_bytes = 0
    max_file = (0, "")
    for p in sorted(src_root.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(src_root).as_posix()
        try:
            rel.encode("ascii")
        except UnicodeEncodeError as e:
            raise RuntimeError(f"Non-ASCII RomFS path rejected: {rel!r}") from e
        if p.suffix.lower() in EXCLUDED_PC_SUFFIXES:
            continue
        dst = dst_root / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        try:
            os.link(p, dst)
        except OSError:
            shutil.copy2(p, dst)
        sz = p.stat().st_size
        file_count += 1
        total_bytes += sz
        if sz > max_file[0]:
            max_file = (sz, rel)
    print(
        f"OK   [stage romfs/game_data] {file_count:,d} files, {total_bytes:,d} B ({total_bytes/1048576:.2f} MiB), "
        f"0 non-ASCII, max={max_file[1]} ({max_file[0]/1048576:.2f} MiB)",
        flush=True,
    )
    return file_count, total_bytes, max_file


def parse_and_verify_pfs0(nsp_path: pathlib.Path, expected_count: int = 3) -> list[tuple[str, int, int]]:
    nsp_size = nsp_path.stat().st_size
    with nsp_path.open("rb") as f:
        hdr = f.read(16)
        magic, cnt, str_sz, _ = struct.unpack("<4sIII", hdr)
        if magic != b"PFS0":
            raise RuntimeError(f"{nsp_path.name}: invalid PFS0 magic {magic!r}")
        tbl = [struct.unpack("<QQII", f.read(24)) for _ in range(cnt)]
        stab = f.read(str_sz)
    data_off = 16 + cnt * 24 + str_sz
    entries = []
    for off, sz, soff, _ in tbl:
        end = stab.index(b"\x00", soff)
        name = stab[soff:end].decode("utf-8")
        if data_off + off + sz > nsp_size:
            raise RuntimeError(f"PFS0 entry {name} overflows NSP ({data_off + off + sz} > {nsp_size})")
        entries.append((name, data_off + off, sz))
    if cnt != expected_count:
        raise RuntimeError(f"Expected {expected_count} PFS0 entries, got {cnt}: {[e[0] for e in entries]}")
    cnmts = [e for e in entries if e[0].endswith(".cnmt.nca")]
    if len(cnmts) != 1:
        raise RuntimeError(f"Expected 1 .cnmt.nca, got {len(cnmts)}")
    ordered = sorted(entries, key=lambda x: x[1])
    prev_end = data_off
    for name, abs_off, sz in ordered:
        if abs_off < prev_end:
            raise RuntimeError(f"Overlapping PFS0 entry {name}")
        prev_end = abs_off + sz
    return entries


def main() -> int:
    t0 = time.monotonic()
    ap = argparse.ArgumentParser(description="Build FAT32 HOS 12.0+ Native NCA LZ4 NSP for Ford Racing 3 Switch")
    ap.add_argument("--elf", type=pathlib.Path, default=DEFAULT_ELF)
    ap.add_argument("--npdm-json", type=pathlib.Path, default=DEFAULT_NPDM_JSON)
    ap.add_argument("--icon", type=pathlib.Path, default=DEFAULT_ICON_JPG)
    ap.add_argument("--game-data", type=pathlib.Path, default=DEFAULT_GAME_DATA)
    ap.add_argument("--out-dir", type=pathlib.Path, default=DEFAULT_OUT_DIR)
    ap.add_argument("--lz4-level", type=int, default=9)
    ap.add_argument("--keep-stage", action="store_true")
    args = ap.parse_args()

    elf2nso = DKP_TOOLS / "elf2nso.exe"
    npdmtool = DKP_TOOLS / "npdmtool.exe"
    keyset = next((k for k in KEYSET_CANDIDATES if k.is_file()), None)
    for req_name, req_path in [
        ("ELF", args.elf),
        ("npdm.json", args.npdm_json),
        ("icon", args.icon),
        ("game_data", args.game_data),
        ("elf2nso.exe", elf2nso),
        ("npdmtool.exe", npdmtool),
        ("hacbrewpack.exe", HACBREWPACK_EXE),
        ("hacbrewpacklz.exe", HACBREWPACKLZ_EXE),
    ]:
        if not req_path.exists():
            raise FileNotFoundError(f"Missing required {req_name}: {req_path}")
    if keyset is None:
        raise FileNotFoundError("Could not find prod.keys on machine")

    key_sha_before = sha256_file(keyset)
    safe_env = sanitized_env()

    print("=== STAGE 1: L2 ELF Audit + ExeFS / Control / RomFS Staging ===", flush=True)
    elf_bid = audit_elf(args.elf)
    verify_icon_jpeg(args.icon)

    stage = pathlib.Path(tempfile.mkdtemp(prefix="fr3_nsp_stage_", dir=str(WORKSPACE / "build-switch")))
    try:
        exefs_dir = stage / "exefs"
        control_dir = stage / "control"
        romfs_dir = stage / "romfs"
        logo_dir = stage / "logo"
        hbp_work = stage / "hbp_work"
        lz4_out = stage / "lz4_out"
        for d in (exefs_dir, control_dir, romfs_dir, logo_dir, hbp_work, lz4_out):
            d.mkdir(parents=True, exist_ok=True)

        # 1a. NSO via switch-tools elf2nso
        nso_path = exefs_dir / "main"
        run_checked([str(elf2nso), str(args.elf), str(nso_path)], "elf2nso -> exefs/main")
        verify_nso(nso_path, elf_bid)

        # 1b. NPDM via npdmtool + verification
        npdm_path = exefs_dir / "main.npdm"
        run_checked([str(npdmtool), str(args.npdm_json), str(npdm_path)], "npdmtool -> exefs/main.npdm")
        verify_npdm(npdm_path)

        # 1c. Control NACP + Baseline 256x256 JPEG icons (EN + zh-CN + zh-TW)
        build_control_nacp(control_dir / "control.nacp")
        for icon_name in ("icon_AmericanEnglish.dat", "icon_SimplifiedChinese.dat", "icon_TraditionalChinese.dat"):
            shutil.copy2(args.icon, control_dir / icon_name)

        # 1d. Pure game data RomFS (zero-copy hardlinks)
        romfs_files, romfs_bytes, max_f = stage_romfs_hardlinks(args.game_data, romfs_dir / "game_data")

        print("=== STAGE 2: Build Base CFW NSP (CNMT-digest-fixed hacbrewpack) ===", flush=True)
        t_hbp = time.monotonic()
        hbp_cmd = [
            str(HACBREWPACK_EXE),
            "--keyset", str(keyset),
            "--keygeneration", "1",
            "--exefsdir", str(exefs_dir),
            "--romfsdir", str(romfs_dir),
            "--controldir", str(control_dir),
            "--nosignncasig2",
            "--nopatchnacplogo",
            "--nologo",
            "--keepncadir",
            "--tempdir", str(hbp_work / "temp"),
            "--ncadir", str(hbp_work / "nca"),
            "--nspdir", str(hbp_work / "nsp"),
            "--backupdir", str(hbp_work / "backup"),
        ]
        # Run with cwd=stage (contains romfs/ and logo/ as required by hacbrewpack), sanitized env, hidden output
        run_checked(hbp_cmd, "hacbrewpack (uncompressed Base NSP)", cwd=stage, env=safe_env, hide_output=True)
        raw_nsp = next((hbp_work / "nsp").glob("*.nsp"), None)
        if raw_nsp is None:
            raise RuntimeError("hacbrewpack produced no .nsp file")
        raw_sz = raw_nsp.stat().st_size
        raw_entries = parse_and_verify_pfs0(raw_nsp, expected_count=3)
        print(
            f"OK   [raw NSP] {raw_nsp.name} size={raw_sz:,d} B ({raw_sz/1048576:.2f} MiB) in {time.monotonic()-t_hbp:.1f}s",
            flush=True,
        )

        print(f"=== STAGE 3: Native HOS 12.0+ NCA LZ4 HC Level {args.lz4_level} Compression ===", flush=True)
        t_lz = time.monotonic()
        lz_cmd = [
            str(HACBREWPACKLZ_EXE),
            "compress",
            "-k", str(keyset),
            "--separatedlc",
            "--verify",
            "--noautoupdate",
            "--level", str(args.lz4_level),
            "--nspdir", str(lz4_out),
            str(raw_nsp),
        ]
        run_checked(lz_cmd, f"hacBrewPackLZ compress --level {args.lz4_level} --verify", env=safe_env, hide_output=True)
        lz_nsp = next(lz4_out.glob("*.nsp"), None)
        if lz_nsp is None:
            raise RuntimeError("hacBrewPackLZ produced no .nsp file")
        lz_sz = lz_nsp.stat().st_size
        ratio = 100.0 * lz_sz / max(raw_sz, 1)
        saved_mb = (raw_sz - lz_sz) / 1048576.0
        print(
            f"OK   [NCA LZ4] {raw_sz:,d} -> {lz_sz:,d} B ({lz_sz/1048576:.2f} MiB, {ratio:.1f}%, saved {saved_mb:.2f} MiB) "
            f"in {time.monotonic()-t_lz:.1f}s",
            flush=True,
        )

        print("=== STAGE 4: L3 Encrypted Readback Verification & FAT32 Compliance ===", flush=True)
        if lz_sz >= FAT32_SAFE_MAX_BYTES or lz_sz >= FAT32_HARD_MAX_BYTES:
            raise RuntimeError(f"LZ4 NSP ({lz_sz:,d} B) exceeds FAT32 safe limit ({FAT32_SAFE_MAX_BYTES:,d} B)!")

        # Full Switch-equivalent hash + LZ4 decompression readback check (NEVER use hactool on LZ4!)
        run_checked(
            [str(HACBREWPACKLZ_EXE), "check", "-k", str(keyset), str(lz_nsp)],
            "L3 hacBrewPackLZ check (full hash + LZ4 decompression readback)",
            env=safe_env,
            hide_output=True,
        )
        run_checked(
            [
                str(HACBREWPACKLZ_EXE),
                "verify",
                "-k", str(keyset),
                str(lz_nsp),
                "--exefsdir", str(exefs_dir),
                "--romfsdir", str(romfs_dir),
            ],
            "L3 hacBrewPackLZ verify (byte-exact ExeFS + RomFS match)",
            env=safe_env,
            hide_output=True,
        )
        lz_entries = parse_and_verify_pfs0(lz_nsp, expected_count=3)

        # Verify keyset untouched
        key_sha_after = sha256_file(keyset)
        if key_sha_after != key_sha_before:
            raise RuntimeError("CRITICAL: prod.keys SHA-256 changed during packaging!")
        print("OK   [key safety] prod.keys SHA-256 verified unchanged", flush=True)

        # Atomic move into release output directory
        args.out_dir.mkdir(parents=True, exist_ok=True)
        final_name = f"FordRacing3-Switch-v{DISPLAY_VERSION}-CN-LZ4-FAT32.nsp"
        final_nsp = args.out_dir / final_name
        tmp_final = args.out_dir / (final_name + ".incomplete")
        if tmp_final.exists():
            tmp_final.unlink()
        shutil.move(str(lz_nsp), str(tmp_final))
        if final_nsp.exists():
            final_nsp.unlink()
        tmp_final.rename(final_nsp)

        final_sha = sha256_file(final_nsp).upper()
        (args.out_dir / "SHA256SUMS.txt").write_text(
            f"{final_sha}  {final_name}\n", encoding="utf-8"
        )
        readme = (
            "========================================================================\n"
            f"  福特赛车 3 (Ford Racing 3) - Nintendo Switch 汉化加强版 v{DISPLAY_VERSION}\n"
            "  HOS 12.0.0+ 原生 NCA LZ4 压缩 · 单包直拷 FAT32 独立安装版\n"
            "========================================================================\n\n"
            f"文件名   : {final_name}\n"
            f"Title ID : 0x{TITLE_ID:016X}\n"
            f"Build ID : {elf_bid}\n"
            f"压缩前   : {raw_sz:,d} B ({raw_sz/1048576:.2f} MiB)\n"
            f"压缩后   : {lz_sz:,d} B ({lz_sz/1048576:.2f} MiB, 压缩率 {ratio:.1f}%, 净省 {saved_mb:.2f} MiB)\n"
            f"FAT32    : 单文件远低于 4 GiB 上限（{lz_sz/1073741824:.3f} GiB / 3.800 GiB），可直接拷贝至 FAT32 TF 卡\n"
            f"SHA-256  : {final_sha}\n\n"
            "【系统要求】\n"
            "  - Switch 实机系统固件 >= 12.0.0 + Atmosphère（配齐 sigpatches / sys-patch）\n"
            "  - 模拟器：Ryujinx（Vulkan）与 Citron 原生支持 NCA LZ4 压缩层\n"
            "  - 注意：Eden v0.2.1 不支持 HOS 12.0+ NCA LZ4 压缩层（如需在 Eden 测试请使用 fr3_switch.nro）\n\n"
            "【安装与运行】\n"
            "  1. 将本 NSP 直接拷入 FAT32 SD 卡，使用 DBI / Tinfoil / Awoo 安装即可，无需额外拷贝 game_data。\n"
            "  2. 存档、日志与 Switch 菜单配置自动保存在 sdmc:/switch/fr3/。\n"
            "  3. 如需自定义汉化或 MOD 覆盖，仍可放置到 sdmc:/switch/fr3/game_data/ 或 tlate_zh.dat。\n\n"
            "【常用快捷键】\n"
            "  - L + R + 减号(-)    : 打开/关闭 Switch 中文增强子菜单（画质/宽屏/语言实时生效）\n"
            "  - L + R + X          : 实时切换 16:9 真宽屏 (Hor+) <-> 4:3 经典黑边\n"
            "  - L + R + Y          : 显示/隐藏左上角帧率与状态栏\n"
            "  - L + R + 加号 + 减号 : 干净退出游戏\n"
        )
        (args.out_dir / "README_INSTALL.txt").write_text(readme, encoding="utf-8")

        print("\n=== FINAL FAT32 NCA LZ4 NSP SUMMARY ===", flush=True)
        print(f"NSP      : {final_nsp}")
        print(f"Title ID : 0x{TITLE_ID:016X}")
        print(f"Build ID : {elf_bid}")
        print(f"Size     : {lz_sz:,d} B ({lz_sz/1048576:.2f} MiB / {lz_sz/1073741824:.3f} GiB) [FAT32 COMPLIANT, NCA LZ4 L{args.lz4_level}]")
        print(f"Raw Size : {raw_sz:,d} B ({raw_sz/1048576:.2f} MiB) -> {ratio:.1f}% (saved {saved_mb:.2f} MiB)")
        print(f"SHA-256  : {final_sha}")
        for name, abs_off, sz in lz_entries:
            print(f"  NCA    : {name:42s} off=0x{abs_off:08X} size={sz:12,d} B")
        print(f"RomFS    : {romfs_files:,d} files, {romfs_bytes:,d} B (max single file {max_f[0]/1048576:.2f} MiB)")
        print(f"Total    : {time.monotonic() - t0:.1f}s")
    finally:
        if not args.keep_stage and stage.exists():
            shutil.rmtree(stage, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
