#!/usr/bin/env python3
"""
FR3-SWITCH Isolated Ryujinx Vulkan Emulator QA Runner.
- Isolated --root-data-dir under build-switch/ryu_env/ (never touches %APPDATA%/Ryujinx)
- Isolated hardlinked Ryujinx binary dir under build-switch/ryu_bin/
- Junctions sdmc:/switch/fr3/game_data -> retail_ro/game_data/Program_Executable_Files (zero copy)
- Captures HWND screenshots (PNG) and sends timed inputs (A/B/X/Y/PLUS/UP/DOWN/LEFT/RIGHT)
- Kills ONLY the exact spawned PID tree (`taskkill /PID <pid> /T /F`).
"""

from __future__ import annotations

import argparse
import ctypes
from ctypes import wintypes
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time
from typing import List, Optional, Tuple

WORKSPACE = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_RYU_SRC = pathlib.Path(r"E:\AI\RealRacing3-switch\.tools\emulators\ryubing-mcp-0.2.0")
DEFAULT_FW_SRC = pathlib.Path(
    r"E:\AI\edem\Eden-v0.2.1-23.0\Eden-Windows-v0.2.1-pgo\user\nand\system\Contents\registered"
)
DEFAULT_PROD_KEYS = pathlib.Path(
    r"E:\AI\edem\Eden-v0.2.1-23.0\Eden-Windows-v0.2.1-pgo\user\keys\prod.keys"
)
FALLBACK_PROD_KEYS = pathlib.Path(r"E:\AI\RealRacing3-switch\.build\prod.keys")
RETAIL_GAME_DATA = WORKSPACE / "retail_ro" / "game_data" / "Program_Executable_Files"

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32


class RECT(ctypes.Structure):
    _fields_ = [("left", ctypes.c_long), ("top", ctypes.c_long), ("right", ctypes.c_long), ("bottom", ctypes.c_long)]


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [
        ("biSize", wintypes.DWORD),
        ("biWidth", ctypes.c_long),
        ("biHeight", ctypes.c_long),
        ("biPlanes", wintypes.WORD),
        ("biBitCount", wintypes.WORD),
        ("biCompression", wintypes.DWORD),
        ("biSizeImage", wintypes.DWORD),
        ("biXPelsPerMeter", ctypes.c_long),
        ("biYPelsPerMeter", ctypes.c_long),
        ("biClrUsed", wintypes.DWORD),
        ("biClrImportant", wintypes.DWORD),
    ]


def kill_exact_pid_tree(pid: int) -> None:
    subprocess.run(
        ["taskkill", "/PID", str(pid), "/T", "/F"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
        check=False,
    )


def find_windows_for_pid(pid: int) -> List[Tuple[int, str, Tuple[int, int, int, int]]]:
    results: List[Tuple[int, str, Tuple[int, int, int, int]]] = []
    WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, wintypes.HWND, wintypes.LPARAM)

    def cb(hwnd: int, _lparam: int) -> bool:
        if not user32.IsWindowVisible(hwnd):
            return True
        wpid = wintypes.DWORD(0)
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value != pid:
            return True
        r = RECT()
        user32.GetWindowRect(hwnd, ctypes.byref(r))
        w = r.right - r.left
        h = r.bottom - r.top
        if w < 100 or h < 100:
            return True
        n = user32.GetWindowTextLengthW(hwnd)
        buf = ctypes.create_unicode_buffer(n + 1)
        user32.GetWindowTextW(hwnd, buf, n + 1)
        results.append((hwnd, buf.value, (r.left, r.top, w, h)))
        return True

    user32.EnumWindows(WNDENUMPROC(cb), 0)
    return results


EXTENDED_VKS = {0x25, 0x26, 0x27, 0x28}  # Arrow keys require bit 24 (extended) in Win32 lParam


def send_vk_chord(hwnd: int, vks: List[int], hold_ms: int = 160) -> None:
    WM_KEYDOWN = 0x0100
    WM_KEYUP = 0x0101
    user32.ShowWindowAsync(hwnd, 9)  # SW_RESTORE
    user32.SetForegroundWindow(hwnd)
    time.sleep(0.03)
    lparams = []
    for idx, vk in enumerate(vks):
        scan = user32.MapVirtualKeyW(vk, 0)
        ext = (1 << 24) if vk in EXTENDED_VKS else 0
        lparam_dn = 1 | (scan << 16) | ext
        lparam_up = 1 | (scan << 16) | ext | (1 << 30) | (1 << 31)
        lparams.append((vk, lparam_up))
        user32.PostMessageW(hwnd, WM_KEYDOWN, vk, lparam_dn)
        # Slight stagger before the final trigger key so held modifiers (L+R) are registered first
        if len(vks) > 1 and idx < len(vks) - 1:
            time.sleep(0.04)
    time.sleep(hold_ms / 1000.0)
    for vk, lparam_up in reversed(lparams):
        user32.PostMessageW(hwnd, WM_KEYUP, vk, lparam_up)
        if len(vks) > 1:
            time.sleep(0.02)


def write_png_rgb(path: pathlib.Path, width: int, height: int, rgb: bytes) -> None:
    import struct
    import zlib

    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = bytearray()
    stride = width * 3
    for y in range(height):
        raw.append(0)
        raw.extend(rgb[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def capture_hwnd_png(hwnd: int, out_path: pathlib.Path) -> Tuple[bool, dict]:
    r = RECT()
    if not user32.GetClientRect(hwnd, ctypes.byref(r)):
        return False, {"error": "GetClientRect failed"}
    w = r.right - r.left
    h = r.bottom - r.top
    if w <= 0 or h <= 0:
        return False, {"error": f"invalid size {w}x{h}"}

    hwnd_dc = user32.GetWindowDC(hwnd)
    mem_dc = gdi32.CreateCompatibleDC(hwnd_dc)
    hbmp = gdi32.CreateCompatibleBitmap(hwnd_dc, w, h)
    old_obj = gdi32.SelectObject(mem_dc, hbmp)

    # PW_RENDERFULLCONTENT = 2 (matches proven Vulkan window capture)
    ok = bool(user32.PrintWindow(hwnd, mem_dc, 2))
    if not ok:
        ok = bool(gdi32.BitBlt(mem_dc, 0, 0, w, h, hwnd_dc, 0, 0, 0x00CC0020))

    bmi = BITMAPINFOHEADER()
    bmi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bmi.biWidth = w
    bmi.biHeight = -h  # top-down
    bmi.biPlanes = 1
    bmi.biBitCount = 32
    bmi.biCompression = 0

    buf = ctypes.create_string_buffer(w * h * 4)
    lines = gdi32.GetDIBits(mem_dc, hbmp, 0, h, buf, ctypes.byref(bmi), 0)

    gdi32.SelectObject(mem_dc, old_obj)
    gdi32.DeleteObject(hbmp)
    gdi32.DeleteDC(mem_dc)
    user32.ReleaseDC(hwnd, hwnd_dc)

    if lines == 0:
        return False, {"error": "GetDIBits failed"}

    raw = buf.raw
    rgb = bytearray(w * h * 3)
    nonblack = 0
    luma_sum = 0
    for i in range(w * h):
        b = raw[i * 4 + 0]
        g = raw[i * 4 + 1]
        rv = raw[i * 4 + 2]
        rgb[i * 3 + 0] = rv
        rgb[i * 3 + 1] = g
        rgb[i * 3 + 2] = b
        lum = (rv * 299 + g * 587 + b * 114) // 1000
        luma_sum += lum
        if rv > 8 or g > 8 or b > 8:
            nonblack += 1
    write_png_rgb(out_path, w, h, bytes(rgb))
    return True, {
        "path": str(out_path),
        "width": w,
        "height": h,
        "nonblack_pct": round(100.0 * nonblack / max(1, w * h), 2),
        "mean_luma": round(luma_sum / max(1, w * h), 2),
    }


def ensure_isolated_env(
    bin_dir: pathlib.Path,
    env_dir: pathlib.Path,
    ryu_src: pathlib.Path,
    soft_mmu: bool = False,
    no_sd_game_data: bool = False,
) -> pathlib.Path:
    bin_dir.mkdir(parents=True, exist_ok=True)
    for item in ryu_src.iterdir():
        if item.is_file():
            dst = bin_dir / item.name
            if not dst.exists():
                try:
                    os.link(str(item), str(dst))
                except OSError:
                    shutil.copy2(item, dst)

    for sub in ("system", "sdcard/switch/fr3", "Logs", "bis/system/Contents/registered"):
        (env_dir / sub).mkdir(parents=True, exist_ok=True)

    # Hardlink firmware NCAs
    fw_dst = env_dir / "bis" / "system" / "Contents" / "registered"
    if DEFAULT_FW_SRC.is_dir():
        for f in DEFAULT_FW_SRC.iterdir():
            if not f.is_file() or not f.name.endswith(".nca"):
                continue
            stem = f.name.split(".", 1)[0]
            nca_dir = fw_dst / f"{stem}.nca"
            nca_dir.mkdir(exist_ok=True)
            dst_00 = nca_dir / "00"
            if not dst_00.exists():
                try:
                    os.link(str(f), str(dst_00))
                except OSError:
                    shutil.copy2(f, dst_00)

    # Copy prod.keys
    src_keys = DEFAULT_PROD_KEYS if DEFAULT_PROD_KEYS.is_file() else FALLBACK_PROD_KEYS
    dst_keys = env_dir / "system" / "prod.keys"
    if src_keys.is_file() and (not dst_keys.exists() or dst_keys.stat().st_size != src_keys.stat().st_size):
        shutil.copy2(src_keys, dst_keys)

    # Junction game_data -> retail_ro (or remove junction for standalone NSP RomFS-only L4 proof)
    gd_link = env_dir / "sdcard" / "switch" / "fr3" / "game_data"
    if no_sd_game_data:
        if gd_link.exists() or os.path.lexists(str(gd_link)):
            st = os.lstat(str(gd_link))
            FILE_ATTRIBUTE_REPARSE_POINT = 0x0400
            if getattr(st, "st_file_attributes", 0) & FILE_ATTRIBUTE_REPARSE_POINT:
                os.rmdir(str(gd_link))
                print(f"[fr3-ryu] Removed SD game_data junction for pure RomFS NSP test: {gd_link}", flush=True)
            else:
                raise RuntimeError(f"Refusing to remove non-junction directory {gd_link}")
    elif not gd_link.exists() and RETAIL_GAME_DATA.is_dir():
        subprocess.run(
            ["cmd", "/c", "mklink", "/J", str(gd_link), str(RETAIL_GAME_DATA)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=True,
        )

    tmpl = ryu_src / "portable" / "Config.json"
    cfg = json.loads(tmpl.read_text(encoding="utf-8")) if tmpl.is_file() else {}
    cfg["graphics_backend"] = "Vulkan"
    cfg["audio_backend"] = "Dummy"
    cfg["audio_volume"] = 0
    cfg["docked_mode"] = False
    cfg["enable_vsync"] = True
    cfg["enable_ptc"] = False
    cfg["enable_shader_cache"] = False
    cfg["enable_discord_integration"] = False
    cfg["check_updates_on_start"] = False
    cfg["show_confirm_exit"] = False
    cfg["show_console"] = False
    cfg["start_fullscreen"] = False
    cfg["res_scale"] = 1
    cfg["system_language"] = "AmericanEnglish"
    cfg["memory_manager_mode"] = "SoftwarePageTable" if soft_mmu else "HostMappedUnsafe"
    cfg["logging_enable_guest"] = True
    cfg["logging_enable_info"] = True
    cfg["logging_enable_warn"] = True
    cfg["logging_enable_error"] = True
    cfg["logging_enable_stub"] = False
    cfg["enable_file_log"] = True
    (env_dir / "Config.json").write_text(json.dumps(cfg, indent=2), encoding="utf-8")
    return bin_dir / "Ryujinx.exe"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("nro", nargs="?", default=str(WORKSPACE / "build-switch" / "fr3_switch.nro"))
    ap.add_argument("--duration", type=float, default=18.0)
    ap.add_argument("--capture-at", type=float, nargs="*", default=[6.0, 12.0, 16.0])
    ap.add_argument("--send-keys", type=str, default="")
    ap.add_argument("--shot-dir", type=str, default=str(WORKSPACE / "build-switch" / "shots"))
    ap.add_argument("--shot-prefix", type=str, default="fr3")
    ap.add_argument("--wait-ready", type=str, default="", help="Wait for substring in fr3_boot.log before starting schedule timer")
    ap.add_argument("--soft-mmu", action="store_true", help="Use SoftwarePageTable for guest crash backtraces")
    ap.add_argument("--no-sd-game-data", action="store_true", help="Remove SD game_data junction to verify standalone NSP RomFS boot")
    args = ap.parse_args()

    bin_dir = WORKSPACE / "build-switch" / "ryu_bin"
    env_dir = WORKSPACE / "build-switch" / "ryu_env"
    exe = ensure_isolated_env(
        bin_dir,
        env_dir,
        DEFAULT_RYU_SRC,
        soft_mmu=args.soft_mmu,
        no_sd_game_data=args.no_sd_game_data,
    )

    fr3_sd = env_dir / "sdcard" / "switch" / "fr3"
    boot_log = fr3_sd / "fr3_boot.log"
    debug_log = fr3_sd / "DEBUG.LOG"
    for p in (boot_log, debug_log):
        if p.exists():
            p.unlink()
    logs_dir = bin_dir / "Logs"
    if logs_dir.is_dir():
        for lf in logs_dir.glob("*.log"):
            try:
                lf.unlink()
            except OSError:
                pass

    err_log = bin_dir / "ryu_stderr.log"
    err_fp = err_log.open("w", encoding="utf-8", errors="replace")
    cmd = [str(exe), "--root-data-dir", str(env_dir), str(pathlib.Path(args.nro).resolve())]
    t0 = time.monotonic()
    proc = subprocess.Popen(cmd, cwd=str(bin_dir), stdout=subprocess.DEVNULL, stderr=err_fp)
    pid = proc.pid
    print(f"[fr3-ryu] Spawned PID={pid}: {' '.join(cmd)}", flush=True)

    cap_times = sorted(args.capture_at)
    next_cap = 0
    key_sched = []
    if args.send_keys:
        for item in args.send_keys.split(","):
            item = item.strip()
            if ":" in item:
                parts = item.split(":")
                ts_s = parts[0]
                kname = parts[1].strip().upper()
                hold_ms = int(parts[2]) if len(parts) > 2 else 180
                key_sched.append((float(ts_s), kname, hold_ms))
        key_sched.sort()
    next_key = 0
    ryu_vk = {
        "A": 0x5A, "B": 0x58, "X": 0x43, "Y": 0x56,
        "PLUS": 0xBB, "MINUS": 0xBD,
        "UP": 0x26, "DOWN": 0x28, "LEFT": 0x25, "RIGHT": 0x27,
        "STICK_UP": 0x57, "STICK_DOWN": 0x53, "STICK_LEFT": 0x41, "STICK_RIGHT": 0x44,
        "RSTICK_UP": 0x49, "RSTICK_DOWN": 0x4B,
        "ZR": 0x4F, "ZL": 0x51, "L": 0x45, "R": 0x55, "ENTER": 0x0D,
    }
    shot_dir = pathlib.Path(args.shot_dir)
    ready_seen = (not args.wait_ready)
    boot_t0 = t0

    try:
        while True:
            rc = proc.poll()
            if rc is not None:
                print(f"[fr3-ryu] Process exited at t={time.monotonic() - boot_t0:.1f}s rc={rc:#x}", flush=True)
                break
            if not ready_seen:
                if boot_log.is_file():
                    txt = boot_log.read_text(encoding="utf-8", errors="ignore")
                    if args.wait_ready in txt:
                        ready_seen = True
                        t0 = time.monotonic()
                        print(f"[fr3-ryu] Ready marker {args.wait_ready!r} seen after {t0 - boot_t0:.1f}s; starting schedule timer!", flush=True)
                if not ready_seen:
                    if time.monotonic() - boot_t0 >= 90.0:
                        print("[fr3-ryu] Timed out waiting for ready marker!", flush=True)
                        break
                    time.sleep(0.20)
                    continue
            elapsed = time.monotonic() - t0
            if next_key < len(key_sched) and elapsed >= key_sched[next_key][0]:
                wins = find_windows_for_pid(pid)
                if wins:
                    hwnd = max(wins, key=lambda x: x[2][2] * x[2][3])[0]
                    kname = key_sched[next_key][1]
                    hold_ms = key_sched[next_key][2]
                    chord_names = [p.strip() for p in kname.split("+") if p.strip()]
                    vks = [ryu_vk[p] for p in chord_names if p in ryu_vk]
                    if vks:
                        send_vk_chord(hwnd, vks, hold_ms)
                        print(f"[fr3-ryu] Sent {kname} ({hold_ms}ms) at t={elapsed:.1f}s", flush=True)
                next_key += 1
            if next_cap < len(cap_times) and elapsed >= cap_times[next_cap]:
                wins = find_windows_for_pid(pid)
                if wins:
                    hwnd, title, _ = max(wins, key=lambda x: x[2][2] * x[2][3])
                    ts_tag = f"{elapsed:05.1f}".replace(".", "p")
                    sp = shot_dir / f"{args.shot_prefix}_{next_cap:02d}_t{ts_tag}s.png"
                    ok, info = capture_hwnd_png(hwnd, sp)
                    print(f"[fr3-ryu] Shot #{next_cap:02d} t={elapsed:.1f}s title={title!r} ok={ok} {info}", flush=True)
                next_cap += 1
            if elapsed >= args.duration:
                break
            time.sleep(0.10)
    finally:
        if proc.poll() is None:
            kill_exact_pid_tree(pid)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass
        try:
            err_fp.close()
        except OSError:
            pass
        if err_log.is_file() and err_log.stat().st_size > 0:
            print("\n=== RYUJINX STDERR ===", flush=True)
            print(err_log.read_text(encoding="utf-8", errors="ignore")[-2000:], flush=True)

    time.sleep(0.3)
    print("\n=== FR3_BOOT.LOG ===", flush=True)
    if boot_log.is_file():
        lines = boot_log.read_text(encoding="utf-8", errors="ignore").splitlines()
        for ln in lines[-80:]:
            print(ln)
    else:
        print("(missing)")

    ryu_logs = sorted(logs_dir.glob("*.log"))
    print("\n=== RYUJINX LOG (errors/warnings/tail) ===", flush=True)
    if ryu_logs:
        rtxt = ryu_logs[-1].read_text(encoding="utf-8", errors="ignore").splitlines()
        errs = [ln for ln in rtxt if " |E| " in ln or "InvalidAccess" in ln or "Unhandled" in ln or "Shader" in ln]
        for ln in errs[-25:]:
            print(ln)
        print("--- tail 15 ---")
        for ln in rtxt[-15:]:
            print(ln)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
