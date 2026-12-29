#!/usr/bin/env python3
"""
FR3-SWITCH Bilibili (B站) 1080p 60FPS Showcase Video Recorder & Assembler.
- Boots the final FAT32 Native NCA LZ4 NSP in isolated Ryujinx Vulkan (--no-sd-game-data)
- Captures pure Switch 16:9 viewport (strips Ryujinx menu/status bars) via PrintWindow
  on a dedicated background capture thread + rock-solid fixed 60 FPS ffmpeg pipe
- Drives an event-synced live gameplay demo:
    1. Simplified Chinese Title & Main Menu (Horizon shared CJK font)
    2. Collection Mode -> Car Select in Personal Save (1/15 cars unlocked, 14 locked)
    3. L+R+Minus Switch Control Submenu:
       - Live 16:9 Hor+ <-> 4:3 Pillarbox aspect comparison
       - Graphics & Controls tabs
       - Live Save Profile switch: Personal Save <-> 100% Full Save (physically isolated)
    4. Instant in-place unlock of all 15/15 cars on Car Select + Performance Supercars + 26 Tracks
    5. Live 60 FPS libdeko3d race with Right-Stick/ZR throttle, live L+R+X 16:9<->4:3 toggle,
       and live Minus camera switch (Chase <-> Bumper/Hood cam)
- Renders crisp 1080p Chinese Intro/Outro cards & non-obstructive chapter callouts with PIL
- Mixes real Ford Racing 3 stereo soundtracks (MFVAPOUR.WAV -> spdfreak.wav crossfade)
- Outputs Bilibili-ready 1080p60 H.264/AAC MP4 (+faststart).
"""

from __future__ import annotations

import ctypes
from ctypes import wintypes
import json
import os
import pathlib
import shutil
import subprocess
import sys
import threading
import time
from typing import Dict, List, Optional, Tuple

from PIL import Image, ImageDraw, ImageFilter, ImageFont

WORKSPACE = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(WORKSPACE / "tools"))
import run_ryujinx_qa as rqa  # noqa: E402

NSP_PATH = WORKSPACE / "build-switch" / "release_nsp_lz4" / "FordRacing3-Switch-v0.3.0-CN-LZ4-FAT32.nsp"
ICON_PATH = WORKSPACE / "packaging" / "fr3_icon_256.jpg"
MENU_BGM = WORKSPACE / "retail_ro" / "game_data" / "Program_Executable_Files" / "SND" / "MUSIC" / "FRONTEND" / "MFVAPOUR.WAV"
RACE_BGM = WORKSPACE / "retail_ro" / "game_data" / "Program_Executable_Files" / "SND" / "MUSIC" / "INGAME" / "spdfreak.wav"
TMP_DIR = WORKSPACE / "build-switch" / "video_tmp"
OUT_MP4 = WORKSPACE / "build-switch" / "release_nsp_lz4" / "FR3-Switch-Bilibili-Showcase.mp4"

FONT_BOLD = r"C:\Windows\Fonts\msyhbd.ttc"
FONT_REG = r"C:\Windows\Fonts\msyh.ttc"

TARGET_W = 1920
TARGET_H = 1080
TARGET_FPS = 60

# Exact Switch 16:9 viewport inside Ryujinx 1280x791 client window (measured from PrintWindow)
CROP_X = 8
CROP_Y = 42
CROP_W = 1272
CROP_H = 716

user32 = ctypes.windll.user32
gdi32 = ctypes.windll.gdi32

RYU_VK = {
    "A": 0x5A,
    "B": 0x58,
    "X": 0x43,
    "Y": 0x56,
    "PLUS": 0xBB,
    "MINUS": 0xBD,
    "UP": 0x26,
    "DOWN": 0x28,
    "LEFT": 0x25,
    "RIGHT": 0x27,
    "STICK_UP": 0x57,
    "STICK_DOWN": 0x53,
    "STICK_LEFT": 0x41,
    "STICK_RIGHT": 0x44,
    "RSTICK_UP": 0x49,
    "RSTICK_DOWN": 0x4B,
    "ZR": 0x4F,
    "ZL": 0x51,
    "L": 0x45,
    "R": 0x55,
}
EXTENDED_VKS = {0x25, 0x26, 0x27, 0x28}


def _lparam(vk: int, is_up: bool) -> int:
    scan = user32.MapVirtualKeyW(vk, 0)
    ext = (1 << 24) if vk in EXTENDED_VKS else 0
    if is_up:
        return 1 | (scan << 16) | ext | (1 << 30) | (1 << 31)
    return 1 | (scan << 16) | ext


def key_down(hwnd: int, name: str) -> None:
    vk = RYU_VK[name]
    user32.PostMessageW(hwnd, 0x0100, vk, _lparam(vk, False))


def key_up(hwnd: int, name: str) -> None:
    vk = RYU_VK[name]
    user32.PostMessageW(hwnd, 0x0101, vk, _lparam(vk, True))


def tap_key(hwnd: int, name: str, hold_ms: int = 170) -> None:
    user32.ShowWindowAsync(hwnd, 9)
    user32.SetForegroundWindow(hwnd)
    parts = [p.strip() for p in name.split("+") if p.strip()]
    for idx, p in enumerate(parts):
        key_down(hwnd, p)
        if len(parts) > 1 and idx < len(parts) - 1:
            time.sleep(0.04)
    time.sleep(hold_ms / 1000.0)
    for p in reversed(parts):
        key_up(hwnd, p)
        if len(parts) > 1:
            time.sleep(0.02)


class WindowVideoRecorder:
    """Dedicated high-speed PrintWindow capture + fixed-FPS ffmpeg rawvideo pipe."""

    def __init__(self, hwnd: int, out_path: pathlib.Path, fps: int = TARGET_FPS) -> None:
        self.hwnd = hwnd
        self.out_path = out_path
        self.fps = fps
        self.stop_evt = threading.Event()
        self.lock = threading.Lock()
        self.latest_frame: Optional[bytes] = None
        self.capture_count = 0
        self.written_frames = 0
        self.start_monotonic = 0.0

        r = rqa.RECT()
        if not user32.GetClientRect(hwnd, ctypes.byref(r)):
            raise RuntimeError("GetClientRect failed")
        self.w = r.right - r.left
        self.h = r.bottom - r.top
        if self.w < 640 or self.h < 360:
            raise RuntimeError(f"Unexpected Ryujinx client size {self.w}x{self.h}")

        # Clamp crop cleanly if window size differs slightly
        cx = min(CROP_X, max(0, self.w - 320))
        cy = min(CROP_Y, max(0, self.h - 240))
        cw = min(CROP_W, self.w - cx)
        ch = min(CROP_H, self.h - cy)
        cw -= cw % 2
        ch -= ch % 2
        self.crop_expr = f"crop={cw}:{ch}:{cx}:{cy},scale={TARGET_W}:{TARGET_H}:flags=lanczos"
        self.ffproc: Optional[subprocess.Popen] = None
        self.cap_thread: Optional[threading.Thread] = None
        self.write_thread: Optional[threading.Thread] = None

    def _capture_loop(self) -> None:
        w, h = self.w, self.h
        hwnd_dc = user32.GetWindowDC(self.hwnd)
        mem_dc = gdi32.CreateCompatibleDC(hwnd_dc)
        hbmp = gdi32.CreateCompatibleBitmap(hwnd_dc, w, h)
        old_obj = gdi32.SelectObject(mem_dc, hbmp)

        bmi = rqa.BITMAPINFOHEADER()
        bmi.biSize = ctypes.sizeof(rqa.BITMAPINFOHEADER)
        bmi.biWidth = w
        bmi.biHeight = -h
        bmi.biPlanes = 1
        bmi.biBitCount = 32
        bmi.biCompression = 0
        buf = ctypes.create_string_buffer(w * h * 4)

        try:
            while not self.stop_evt.is_set():
                ok = bool(user32.PrintWindow(self.hwnd, mem_dc, 2))
                if not ok:
                    ok = bool(gdi32.BitBlt(mem_dc, 0, 0, w, h, hwnd_dc, 0, 0, 0x00CC0020))
                if ok:
                    lines = gdi32.GetDIBits(mem_dc, hbmp, 0, h, buf, ctypes.byref(bmi), 0)
                    if lines > 0:
                        data = buf.raw
                        with self.lock:
                            self.latest_frame = data
                            self.capture_count += 1
                else:
                    time.sleep(0.01)
        finally:
            gdi32.SelectObject(mem_dc, old_obj)
            gdi32.DeleteObject(hbmp)
            gdi32.DeleteDC(mem_dc)
            user32.ReleaseDC(self.hwnd, hwnd_dc)

    def _writer_loop(self) -> None:
        assert self.ffproc is not None and self.ffproc.stdin is not None
        period = 1.0 / float(self.fps)
        frame_idx = 0
        # Wait for first valid captured frame
        while not self.stop_evt.is_set():
            with self.lock:
                if self.latest_frame is not None:
                    break
            time.sleep(0.005)
        self.start_monotonic = time.monotonic()
        try:
            while not self.stop_evt.is_set():
                target_t = self.start_monotonic + frame_idx * period
                now = time.monotonic()
                if target_t > now:
                    time.sleep(target_t - now)
                with self.lock:
                    frame = self.latest_frame
                if frame is not None:
                    self.ffproc.stdin.write(frame)
                    frame_idx += 1
                    self.written_frames = frame_idx
        except BrokenPipeError:
            pass

    def start(self) -> float:
        self.out_path.parent.mkdir(parents=True, exist_ok=True)
        cmd = [
            "ffmpeg",
            "-y",
            "-loglevel",
            "warning",
            "-f",
            "rawvideo",
            "-pix_fmt",
            "bgra",
            "-s",
            f"{self.w}x{self.h}",
            "-r",
            str(self.fps),
            "-i",
            "pipe:0",
            "-vf",
            self.crop_expr,
            "-c:v",
            "libx264",
            "-preset",
            "veryfast",
            "-crf",
            "15",
            "-pix_fmt",
            "yuv420p",
            str(self.out_path),
        ]
        self.ffproc = subprocess.Popen(cmd, stdin=subprocess.PIPE)
        self.cap_thread = threading.Thread(target=self._capture_loop, daemon=True)
        self.write_thread = threading.Thread(target=self._writer_loop, daemon=True)
        self.cap_thread.start()
        self.write_thread.start()
        # Wait until writer stamps start_monotonic
        t_wait = time.monotonic()
        while self.start_monotonic == 0.0 and time.monotonic() - t_wait < 5.0:
            time.sleep(0.01)
        return self.start_monotonic

    def elapsed(self) -> float:
        if self.start_monotonic == 0.0:
            return 0.0
        return max(0.0, time.monotonic() - self.start_monotonic)

    def stop(self) -> Dict[str, float]:
        self.stop_evt.set()
        if self.write_thread:
            self.write_thread.join(timeout=5.0)
        if self.cap_thread:
            self.cap_thread.join(timeout=5.0)
        if self.ffproc:
            try:
                if self.ffproc.stdin:
                    self.ffproc.stdin.close()
            except OSError:
                pass
            self.ffproc.wait(timeout=30)
        dur = self.written_frames / float(self.fps)
        eff_cap_fps = self.capture_count / max(0.001, dur)
        return {
            "written_frames": self.written_frames,
            "captured_frames": self.capture_count,
            "duration_s": round(dur, 3),
            "capture_fps": round(eff_cap_fps, 1),
        }


def wait_log_marker(boot_log: pathlib.Path, marker: str, start_pos: int = 0, timeout_s: float = 35.0) -> Tuple[bool, int]:
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout_s:
        if boot_log.is_file():
            txt = boot_log.read_text(encoding="utf-8", errors="ignore")
            idx = txt.find(marker, start_pos)
            if idx >= 0:
                return True, idx + len(marker)
        time.sleep(0.08)
    return False, start_pos


def current_log_len(boot_log: pathlib.Path) -> int:
    if not boot_log.is_file():
        return 0
    return len(boot_log.read_text(encoding="utf-8", errors="ignore"))


def _font(size: int, bold: bool = False) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(FONT_BOLD if bold else FONT_REG, size)


def _draw_rounded_rect(draw: ImageDraw.ImageDraw, xy: Tuple[int, int, int, int], radius: int, fill, outline=None, width: int = 2) -> None:
    draw.rounded_rectangle(xy, radius=radius, fill=fill, outline=outline, width=width)


def _make_motorsport_bg(w: int, h: int) -> Image.Image:
    """Deep Ford Motorsport dark slate-blue vertical gradient + subtle diagonal light bands."""
    import numpy as np

    y = np.linspace(0.0, 1.0, h, dtype=np.float32)[:, None]
    x = np.linspace(0.0, 1.0, w, dtype=np.float32)[None, :]
    r = 8.0 + 10.0 * (1.0 - y) + 12.0 * np.exp(-((x - 0.18) ** 2 + (y - 0.28) ** 2) / 0.10)
    g = 15.0 + 22.0 * (1.0 - y) + 46.0 * np.exp(-((x - 0.18) ** 2 + (y - 0.28) ** 2) / 0.10)
    b = 30.0 + 42.0 * (1.0 - y) + 92.0 * np.exp(-((x - 0.18) ** 2 + (y - 0.28) ** 2) / 0.10)

    # Diagonal racing speed-stripe glow
    diag = np.abs((x * 1.4 - y) - 0.55)
    stripe = np.exp(-(diag ** 2) / 0.0025) * 34.0
    r += stripe * 0.2
    g += stripe * 0.85
    b += stripe * 1.15

    rgb = np.stack([np.clip(r, 0, 255), np.clip(g, 0, 255), np.clip(b, 0, 255)], axis=-1).astype(np.uint8)
    img = Image.fromarray(rgb, mode="RGB").convert("RGBA")
    draw = ImageDraw.Draw(img)
    # Subtle HUD grid lines
    for gx in range(0, w, 96):
        draw.line([(gx, 0), (gx, h)], fill=(64, 120, 188, 16), width=1)
    for gy in range(0, h, 96):
        draw.line([(0, gy), (w, gy)], fill=(64, 120, 188, 16), width=1)
    # Top & bottom cyan motorsport trim bars
    draw.rectangle([0, 0, w, 6], fill=(14, 148, 255, 255))
    draw.rectangle([0, h - 6, w, h], fill=(56, 210, 240, 255))
    return img


def render_intro_card(out_png: pathlib.Path) -> None:
    img = _make_motorsport_bg(TARGET_W, TARGET_H)
    draw = ImageDraw.Draw(img)

    # Embed official Ford Racing 3 Switch cover icon on the left
    if ICON_PATH.is_file():
        icon = Image.open(ICON_PATH).convert("RGBA").resize((320, 320), Image.Resampling.LANCZOS)
        mask = Image.new("L", (320, 320), 0)
        ImageDraw.Draw(mask).rounded_rectangle([0, 0, 319, 319], radius=28, fill=255)
        # Soft glow behind cover
        glow = Image.new("RGBA", (360, 360), (0, 0, 0, 0))
        ImageDraw.Draw(glow).rounded_rectangle([14, 14, 345, 345], radius=34, fill=(14, 148, 255, 110))
        glow = glow.filter(ImageFilter.GaussianBlur(14))
        img.alpha_composite(glow, (140, 340))
        img.paste(icon, (160, 360), mask)
        draw = ImageDraw.Draw(img)
        _draw_rounded_rect(draw, (160, 360, 480, 680), 28, fill=None, outline=(72, 216, 240, 230), width=4)

    tx = 540
    # Top badge pill
    _draw_rounded_rect(draw, (tx, 270, tx + 640, 324), 27, fill=(10, 86, 168, 220), outline=(72, 216, 240, 240), width=2)
    draw.text((tx + 28, 281), "NINTENDO SWITCH 原生移植版  ·  FR3-SWITCH v0.3.0", font=_font(22, True), fill=(228, 246, 255, 255))

    # Main title
    draw.text((tx, 355), "《福特赛车 3》Switch 版", font=_font(82, True), fill=(248, 252, 255, 255))
    draw.text((tx + 4, 464), "Ford Racing 3 — 原生 libdeko3d 60 FPS · 完整中文汉化 · 双存档热切换", font=_font(31, False), fill=(120, 218, 248, 255))

    # Feature pills grid (2x3)
    badges = [
        ("60 FPS 原生 Maxwell", "libdeko3d 0.5.0 + 离线着色器"),
        ("16:9 真宽屏 Hor+", "视野拓宽零拉伸 · 随时切 4:3"),
        ("全游戏简体中文汉化", "原生 Switch 共享字库清晰显示"),
        ("自己存档 / 全存档", "SD卡物理隔离 · 实时热切 100%"),
        ("右摇杆 + 六轴体感", "线性油门刹车 · 倾斜机身转向"),
        ("FAT32 原生 LZ4 单包", "HOS 12.0+ 单 NSP 仅 232 MiB"),
    ]
    for i, (title, sub) in enumerate(badges):
        col = i % 3
        row = i // 3
        bx = tx + col * 418
        by = 548 + row * 124
        _draw_rounded_rect(draw, (bx, by, bx + 398, by + 104), 16, fill=(16, 26, 44, 228), outline=(56, 98, 148, 220), width=2)
        draw.rectangle([bx, by + 18, bx + 6, by + 86], fill=(56, 210, 240, 255))
        draw.text((bx + 24, by + 18), title, font=_font(26, True), fill=(242, 248, 255, 255))
        draw.text((bx + 24, by + 58), sub, font=_font(20, False), fill=(158, 186, 216, 255))

    # Footer
    draw.text((160, 965), "基于开源反编译工程 fr3-re 构建  |  实机逻辑演示（Ryujinx Vulkan 1080p 60fps 录制）", font=_font(24, False), fill=(140, 168, 200, 235))
    img.convert("RGB").save(out_png)


def render_outro_card(out_png: pathlib.Path) -> None:
    img = _make_motorsport_bg(TARGET_W, TARGET_H)
    draw = ImageDraw.Draw(img)

    draw.text((120, 108), "《福特赛车 3》Nintendo Switch 原生移植版 — 核心特性一览", font=_font(54, True), fill=(246, 251, 255, 255))
    draw.rectangle([120, 184, 1800, 188], fill=(56, 210, 240, 200))

    # Left panel: 6 Core Port Highlights
    _draw_rounded_rect(draw, (120, 228, 1020, 860), 22, fill=(14, 22, 38, 232), outline=(52, 86, 134, 230), width=2)
    draw.text((160, 262), "移植增强特性", font=_font(34, True), fill=(72, 216, 240, 255))
    features = [
        ("●  原生 libdeko3d 60 FPS：", "Maxwell 离线着色器 + 批上传缓冲池，全程丝滑满帧"),
        ("●  真 16:9 宽屏 Hor+：", "左右视野真实拓宽无形变，菜单与 HUD 自动重排补边"),
        ("●  完整简体中文汉化：", "接入 Horizon 系统共享中文字库，零乱码清晰渲染"),
        ("●  物理隔离双存档热切：", "「自己存档」与「全存档 100%」独立目录互不覆盖"),
        ("●  现代手柄与体感操控：", "右摇杆模拟线性油门/刹车 + 六轴陀螺仪体感方向盘"),
        ("●  FAT32 原生 LZ4 打包：", "HOS 12.0+ 原生 NCA LZ4 压缩，单包仅 232 MiB"),
    ]
    fy = 332
    for head, desc in features:
        draw.text((160, fy), head, font=_font(26, True), fill=(244, 248, 255, 255))
        draw.text((196, fy + 38), desc, font=_font(22, False), fill=(168, 194, 224, 255))
        fy += 84

    # Right panel: Switch Hotkeys Quick Guide
    _draw_rounded_rect(draw, (1060, 228, 1800, 860), 22, fill=(14, 22, 38, 232), outline=(52, 86, 134, 230), width=2)
    draw.text((1100, 262), "Switch 快捷操控速查", font=_font(34, True), fill=(251, 191, 36, 255))
    hotkeys = [
        ("L + R + 减号 (-)", "随时呼出 / 关闭控制菜单"),
        ("L + R + X", "一键切换 16:9 宽屏 / 4:3 黑边"),
        ("L + R + Y", "显示 / 隐藏左上角帧率条"),
        ("右摇杆上推 / ZR", "模拟线性油门加速"),
        ("右摇杆下拉 / ZL", "模拟线性刹车 / 倒车"),
        ("左摇杆 / 十字键 / 体感", "转向控制（支持倾斜体感）"),
        ("减号 (-) / 加号 (+)", "切换驾驶视角 / 暂停比赛"),
    ]
    hy = 336
    for k, v in hotkeys:
        _draw_rounded_rect(draw, (1100, hy, 1388, hy + 52), 10, fill=(20, 48, 82, 240), outline=(72, 216, 240, 180), width=1)
        draw.text((1118, hy + 11), k, font=_font(22, True), fill=(110, 228, 250, 255))
        draw.text((1408, hy + 11), v, font=_font(23, False), fill=(238, 246, 255, 255))
        hy += 72

    # Bottom call to action
    _draw_rounded_rect(draw, (120, 902, 1800, 994), 18, fill=(10, 74, 146, 224), outline=(72, 216, 240, 230), width=2)
    draw.text((160, 928), "感谢观看！欢迎一键三连支持开源主机移植折腾  ·  Ford Racing 3 Switch Port v0.3.0 (TID: 0100F30000038000)", font=_font(30, True), fill=(248, 252, 255, 255))
    img.convert("RGB").save(out_png)


def render_callout_overlay(out_png: pathlib.Path, tag: str, headline: str, subline: str, position: str = "bottom") -> None:
    """Renders a sleek, semi-transparent 1920x1080 RGBA chapter callout bar (strictly non-overlapping)."""
    img = Image.new("RGBA", (TARGET_W, TARGET_H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    if position == "top_right":
        # Aligned neatly in top-right (y=12..84) right alongside the Switch HUD pill (x<1140) and strictly above Lap HUD (y>88)!
        bx0, by0, bx1, by1 = 1152, 12, 1904, 86
        _draw_rounded_rect(draw, (bx0, by0, bx1, by1), 12, fill=(10, 18, 32, 224), outline=(56, 184, 240, 225), width=2)
        draw.rectangle([bx0, by0 + 10, bx0 + 5, by1 - 10], fill=(56, 216, 245, 255))
        _draw_rounded_rect(draw, (bx0 + 16, by0 + 9, bx0 + 152, by0 + 38), 8, fill=(0, 108, 196, 245))
        draw.text((bx0 + 26, by0 + 11), tag, font=_font(18, True), fill=(245, 251, 255, 255))
        draw.text((bx0 + 164, by0 + 9), headline, font=_font(20, True), fill=(248, 252, 255, 255))
        draw.text((bx0 + 16, by0 + 44), subline, font=_font(17, False), fill=(186, 218, 244, 255))
    else:
        # Clean bottom margin strip (y=994..1072): 4px clean breathing gap below 960x600 submenu (ends at y=990)!
        bx0, by0, bx1, by1 = 140, 994, 1780, 1072
        _draw_rounded_rect(draw, (bx0, by0, bx1, by1), 13, fill=(10, 18, 32, 228), outline=(56, 184, 240, 225), width=2)
        draw.rectangle([bx0, by0 + 10, bx0 + 6, by1 - 10], fill=(56, 216, 245, 255))
        _draw_rounded_rect(draw, (bx0 + 22, by0 + 10, bx0 + 178, by0 + 40), 9, fill=(0, 112, 204, 245))
        draw.text((bx0 + 34, by0 + 12), tag, font=_font(19, True), fill=(248, 252, 255, 255))
        draw.text((bx0 + 196, by0 + 9), headline, font=_font(23, True), fill=(250, 253, 255, 255))
        draw.text((bx0 + 22, by0 + 44), subline, font=_font(19, False), fill=(186, 216, 242, 255))

    img.save(out_png)


def record_live_session() -> Tuple[pathlib.Path, Dict[str, float]]:
    """Boots NSP in isolated Ryujinx Vulkan and records the full showcase script."""
    bin_dir = WORKSPACE / "build-switch" / "ryu_bin"
    env_dir = WORKSPACE / "build-switch" / "ryu_env"
    exe = rqa.ensure_isolated_env(bin_dir, env_dir, rqa.DEFAULT_RYU_SRC, soft_mmu=False, no_sd_game_data=True)

    fr3_sd = env_dir / "sdcard" / "switch" / "fr3"
    # Reset config so showcase ALWAYS begins in Personal Save (自己存档), 16:9 Hor+, zh_CN, 60 FPS
    cfg_file = fr3_sd / "fr3_switch.cfg"
    if cfg_file.exists():
        cfg_file.unlink()
    boot_log = fr3_sd / "fr3_boot.log"
    debug_log = fr3_sd / "DEBUG.LOG"
    for p in (boot_log, debug_log):
        if p.exists():
            p.unlink()

    TMP_DIR.mkdir(parents=True, exist_ok=True)
    raw_mp4 = TMP_DIR / "raw_gameplay.mp4"
    err_log = TMP_DIR / "ryu_showcase_stderr.log"
    err_fp = err_log.open("w", encoding="utf-8", errors="replace")

    cmd = [str(exe), "--root-data-dir", str(env_dir), str(NSP_PATH.resolve())]
    proc = subprocess.Popen(cmd, cwd=str(bin_dir), stdout=subprocess.DEVNULL, stderr=err_fp)
    pid = proc.pid
    print(f"[showcase] Spawned Ryujinx PID={pid}", flush=True)

    events: Dict[str, float] = {}
    recorder: Optional[WindowVideoRecorder] = None

    try:
        ok, pos = wait_log_marker(boot_log, "ui_mod=62", 0, timeout_s=75.0)
        if not ok:
            raise RuntimeError("Timed out waiting for ui_mod=62 (Title Screen)")
        time.sleep(0.8)  # Let Title screen render crisp first frames

        wins = rqa.find_windows_for_pid(pid)
        if not wins:
            raise RuntimeError("No Ryujinx window found")
        hwnd = max(wins, key=lambda x: x[2][2] * x[2][3])[0]
        user32.ShowWindowAsync(hwnd, 9)
        user32.SetForegroundWindow(hwnd)
        time.sleep(0.25)

        recorder = WindowVideoRecorder(hwnd, raw_mp4, fps=TARGET_FPS)
        recorder.start()
        print(f"[showcase] Recording started ({recorder.w}x{recorder.h} -> {recorder.crop_expr})", flush=True)
        events["t_title"] = recorder.elapsed()

        # --- SCENE 1: Title -> Driver Select -> Main Menu -> Singleplayer -> Collection -> Car Select ---
        time.sleep(2.4)
        tap_key(hwnd, "A", 180)  # Leave Title screen
        ok, pos = wait_log_marker(boot_log, "ui_mod=12", pos, timeout_s=15.0)
        time.sleep(1.3)
        tap_key(hwnd, "A", 180)  # Confirm Driver profile
        ok, pos = wait_log_marker(boot_log, "ui_mod=19", pos, timeout_s=15.0)
        events["t_main_menu"] = recorder.elapsed()
        time.sleep(2.8)  # Show crisp Chinese Main Menu + red Ford GT #1

        tap_key(hwnd, "A", 180)  # Enter 单人游戏 (row 1 selected by default)
        ok, pos = wait_log_marker(boot_log, "ui_mod=61", pos, timeout_s=10.0)
        time.sleep(1.6)
        tap_key(hwnd, "DOWN", 150)  # 福特挑战赛
        time.sleep(0.55)
        tap_key(hwnd, "DOWN", 150)  # 福特收藏 (Collection Mode)
        time.sleep(0.75)
        tap_key(hwnd, "A", 180)
        ok, pos = wait_log_marker(boot_log, "ui_mod=3", pos, timeout_s=10.0)
        time.sleep(1.4)
        # First-time Collection Mode popup or direct mode select -> tap A until ui_mod=1
        tap_key(hwnd, "A", 180)
        ok_car, pos_car = wait_log_marker(boot_log, "ui_mod=1", pos, timeout_s=2.6)
        if not ok_car:
            time.sleep(0.6)
            tap_key(hwnd, "A", 180)
            ok_car, pos_car = wait_log_marker(boot_log, "ui_mod=1", pos, timeout_s=8.0)
        pos = pos_car
        if not ok_car:
            raise RuntimeError("Failed to enter Car Select (ui_mod=1)")

        # --- SCENE 2: Personal Save (14/15 cars locked) -> L+R+Minus Submenu -> 16:9<->4:3 & Full Save 100% ---
        events["t_car_personal"] = recorder.elapsed()
        print(f"[showcase] Entered Car Select (Personal Save) at t={events['t_car_personal']:.2f}s", flush=True)
        time.sleep(3.2)  # Viewers see 1 car bright, 14 cars dark/locked + top-left 自存 badge

        tap_key(hwnd, "L+R+MINUS", 180)
        events["t_submenu_display"] = recorder.elapsed()
        time.sleep(2.2)  # Show Tab 0: 画面显示 (16:9 真宽屏 Hor+)
        tap_key(hwnd, "RIGHT", 170)  # Live switch -> 4:3 经典比例（两侧黑边）
        events["t_aspect_43_menu"] = recorder.elapsed()
        time.sleep(2.3)
        tap_key(hwnd, "LEFT", 170)  # Switch back -> 16:9 真宽屏 Hor+
        time.sleep(1.4)

        tap_key(hwnd, "R", 160)  # Tab 1: 图形与界面
        time.sleep(1.8)

        tap_key(hwnd, "R", 160)  # Tab 2: 存档与系统 (Row 0 = 存档模式切换: 自己存档)
        events["t_submenu_save"] = recorder.elapsed()
        time.sleep(2.2)
        tap_key(hwnd, "RIGHT", 180)  # Live hot-switch -> 全存档 100%!!
        events["t_save_switched"] = recorder.elapsed()
        time.sleep(2.8)  # Show bright green confirmation toast + 全存档100% status!

        tap_key(hwnd, "R", 160)  # Tab 3: 按键与状态 (Right Stick + 6-Axis Gyro + Hotkeys)
        events["t_submenu_controls"] = recorder.elapsed()
        time.sleep(2.4)

        tap_key(hwnd, "B", 180)  # Close submenu cleanly (ZERO B bleed-through!)
        events["t_car_unlocked"] = recorder.elapsed()
        print(f"[showcase] Closed submenu -> ALL 15/15 cars live unlocked at t={events['t_car_unlocked']:.2f}s", flush=True)
        time.sleep(3.0)  # Viewers see ALL 15 cars lit up bright + 全存档 badge!

        # --- SCENE 3: Browse Performance Supercars (Iconic Red Ford GT!) & 26 Unlocked Tracks ---
        tap_key(hwnd, "DOWN", 150)  # 现代车
        time.sleep(0.55)
        tap_key(hwnd, "DOWN", 150)  # 性能车 (Performance Supercars!)
        time.sleep(1.5)
        tap_key(hwnd, "A", 180)  # Enter 3D car showroom!
        events["t_showroom"] = recorder.elapsed()
        time.sleep(1.8)
        tap_key(hwnd, "RIGHT", 160)  # Car #2: 1992 Escort RS Cosworth
        time.sleep(0.9)
        tap_key(hwnd, "RIGHT", 160)  # Car #3: Focus Rally
        time.sleep(0.9)
        tap_key(hwnd, "RIGHT", 160)  # Car #4: Iconic Red Ford GT!!
        time.sleep(2.4)  # Let 3D Ford GT finish loading & spin in full glory!
        tap_key(hwnd, "A", 180)  # Confirm Ford GT -> Track Select (ui_mod=63)!

        ok_trk, pos = wait_log_marker(boot_log, "ui_mod=63", pos, timeout_s=10.0)
        events["t_track_select"] = recorder.elapsed()
        time.sleep(2.0)  # Show unlocked tracks!
        tap_key(hwnd, "RIGHT", 160)
        time.sleep(1.1)
        tap_key(hwnd, "A", 180)  # Confirm Track -> Race Options (ui_mod=57)

        ok_ropt, pos = wait_log_marker(boot_log, "ui_mod=57", pos, timeout_s=10.0)
        time.sleep(2.0)  # Wait for Race Options slide-in transition to complete
        tap_key(hwnd, "A", 180)  # Start Race!
        ok_load, pos_load = wait_log_marker(boot_log, "stage=10", pos, timeout_s=3.0)
        if not ok_load:
            tap_key(hwnd, "A", 180)
            ok_load, pos_load = wait_log_marker(boot_log, "stage=10", pos, timeout_s=8.0)
        pos = pos_load

        # --- SCENE 4: 60 FPS libdeko3d Real-Time Racing! ---
        ok_race, pos = wait_log_marker(boot_log, "stage=15", pos, timeout_s=28.0)
        if not ok_race:
            raise RuntimeError("Timed out waiting for race start (stage=15)")
        events["t_race_start"] = recorder.elapsed()
        print(f"[showcase] Race LIVE at t={events['t_race_start']:.2f}s!", flush=True)

        # Hold analog Right Stick Up + ZR throttle smoothly throughout the race
        time.sleep(1.2)
        key_down(hwnd, "RSTICK_UP")
        key_down(hwnd, "ZR")

        # Drive ~8s in Chase Cam (16:9 Hor+) with gentle steering + Nitro boost
        time.sleep(5.0)
        tap_key(hwnd, "X", 260)  # Nitro boost!
        time.sleep(2.0)
        key_down(hwnd, "STICK_LEFT")
        time.sleep(0.35)
        key_up(hwnd, "STICK_LEFT")
        time.sleep(2.0)

        # Live mid-race 16:9 <-> 4:3 FOV comparison (L+R+X) while driving!
        events["t_race_aspect"] = recorder.elapsed()
        tap_key(hwnd, "L+R+X", 170)  # -> 4:3 Pillarbox
        time.sleep(3.2)
        tap_key(hwnd, "L+R+X", 170)  # -> Back to 16:9 Hor+
        time.sleep(2.4)

        # Live mid-race camera toggle (Minus) -> Bumper / Hood Cam!
        events["t_race_cam"] = recorder.elapsed()
        tap_key(hwnd, "MINUS", 170)
        time.sleep(1.2)
        tap_key(hwnd, "X", 260)  # Nitro in Bumper/Hood cam!
        time.sleep(5.3)

        # Cycle back to Chase Cam for final sprint
        tap_key(hwnd, "MINUS", 170)
        time.sleep(1.4)
        tap_key(hwnd, "MINUS", 170)
        time.sleep(4.2)

        key_up(hwnd, "RSTICK_UP")
        key_up(hwnd, "ZR")
        events["t_end"] = recorder.elapsed()
        print(f"[showcase] Gameplay capture complete at t={events['t_end']:.2f}s", flush=True)

    finally:
        if recorder is not None:
            stats = recorder.stop()
            events["capture_stats"] = stats  # type: ignore[assignment]
            print(f"[showcase] Recorder stats: {stats}", flush=True)
        if proc.poll() is None:
            rqa.kill_exact_pid_tree(pid)
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                pass
        try:
            err_fp.close()
        except OSError:
            pass

    (TMP_DIR / "timeline.json").write_text(json.dumps(events, indent=2, ensure_ascii=False), encoding="utf-8")
    return raw_mp4, events


def assemble_final_mp4(raw_mp4: pathlib.Path, events: Dict[str, float]) -> None:
    intro_png = TMP_DIR / "card_intro.png"
    outro_png = TMP_DIR / "card_outro.png"
    render_intro_card(intro_png)
    render_outro_card(outro_png)

    t_main = float(events.get("t_main_menu", 5.0))
    t_pers = float(events.get("t_car_personal", 14.0))
    t_sub_disp = float(events.get("t_submenu_display", 17.5))
    t_sub_save = float(events.get("t_submenu_save", 25.5))
    t_unlocked = float(events.get("t_car_unlocked", 33.5))
    t_race = float(events.get("t_race_start", 48.0))
    t_r_aspect = float(events.get("t_race_aspect", t_race + 10.5))
    t_r_cam = float(events.get("t_race_cam", t_race + 16.5))
    t_end = float(events.get("t_end", t_race + 28.0))

    # Build chapter overlay PNGs with exact timeline windows (relative to raw_gameplay.mp4)
    overlays: List[Tuple[pathlib.Path, float, float]] = []
    specs = [
        ("ov1.png", "1/5 完整汉化", "原生 Switch 系统共享中文字库 · 全界面简体中文",
         "支持实时中英文热切换与字体缩放，无需外挂字库文件，菜单与 HUD 清晰无锯齿",
         "bottom", max(0.3, t_main - 0.5), max(t_main + 3.5, t_pers - 0.6)),
        ("ov2.png", "2/5 双存档隔离", "默认「自己存档」保留个人进度 · 未解锁车辆正常锁定",
         "个人进度存放在 sdmc:/switch/fr3/SAVEDATA/，当前经典车仅解锁 1 辆、其余 14 辆锁定",
         "bottom", t_pers + 0.1, t_sub_disp - 0.2),
        ("ov3.png", "3/5 控制菜单", "L+R+减号随时呼出控制菜单 · 实时切换 16:9 真宽屏 / 4:3",
         "4 页标签涵盖显示比例、图形画质、存档语言与体感设置，改完立即生效无需重启",
         "bottom", t_sub_disp + 0.1, t_sub_save - 0.2),
        ("ov4.png", "双存档热切换", "一键切换「全存档 100%」：全 55 车 / 26 赛道 / 55 挑战赛秒解锁",
         "全存档独立存于 savedata_full/，与个人存档物理隔离互不覆盖，随时无缝来回切回！",
         "bottom", t_sub_save + 0.1, t_unlocked - 0.2),
        ("ov5.png", "实时刷新生效", "关闭菜单停留在原界面 · 全部 15/15 车辆当场点亮解锁！",
         "直接选用全存档解锁的福特性能跑车与 26 条全赛道，告别繁琐刷进度",
         "bottom", t_unlocked + 0.1, min(t_race - 1.0, t_unlocked + 8.5)),
        ("ov6.png", "4/5 60FPS飙车", "原生 libdeko3d 满帧 · 右摇杆油门 + 六轴体感",
         "右摇杆上推/下拉线性油门刹车、倾斜 Switch 体感方向盘、X 键氮气加速",
         "top_right", t_race + 1.5, t_r_aspect - 0.3),
        ("ov7.png", "真宽屏 Hor+", "行车中 L+R+X 实时对比 4:3 黑边 / 16:9 真宽屏",
         "两侧真实补全赛场视野，绝非拉伸形变，画面纯净无黑块与音频爆音",
         "top_right", t_r_aspect + 0.1, t_r_cam - 0.3),
        ("ov8.png", "5/5 视角切换", "按减号 (-) 实时切换追尾 / 引擎盖高速视角",
         "单 NSP 原生 HOS 12.0+ NCA LZ4 压缩仅 232 MiB，完美兼容 FAT32",
         "top_right", t_r_cam + 0.1, max(t_r_cam + 4.0, t_end - 0.4)),
    ]

    for fname, tag, head, sub, pos_mode, t0, t1 in specs:
        if t1 > t0 + 0.5:
            p = TMP_DIR / fname
            render_callout_overlay(p, tag, head, sub, position=pos_mode)
            overlays.append((p, round(t0, 2), round(t1, 2)))

    # Probe exact raw gameplay duration
    probe = subprocess.check_output(
        ["ffprobe", "-v", "error", "-show_entries", "format=duration", "-of", "default=noprint_wrappers=1:nokey=1", str(raw_mp4)],
        text=True,
    ).strip()
    raw_dur = float(probe)
    intro_dur = 4.5
    outro_dur = 5.5
    xfade_d = 0.5
    total_dur = intro_dur + raw_dur + outro_dur - 2.0 * xfade_d

    # Exact timestamp in final video when Race begins (for soundtrack crossfade!)
    race_audio_cut = max(8.0, min(total_dur - 8.0, intro_dur - xfade_d + t_race))
    print(f"[assemble] raw_dur={raw_dur:.2f}s total_dur={total_dur:.2f}s music_crossfade={race_audio_cut:.2f}s", flush=True)

    # Step A: Composite chapter overlays onto gameplay clip cleanly
    gameplay_ov_mp4 = TMP_DIR / "gameplay_with_captions.mp4"
    cmd_ov = ["ffmpeg", "-y", "-loglevel", "warning", "-i", str(raw_mp4)]
    for p, _, _ in overlays:
        cmd_ov.extend(["-i", str(p)])

    fc_parts = []
    prev_lbl = "[0:v]"
    for idx, (_, t0, t1) in enumerate(overlays, start=1):
        out_lbl = f"[v{idx}]"
        fc_parts.append(f"{prev_lbl}[{idx}:v]overlay=0:0:enable='between(t,{t0},{t1})'{out_lbl}")
        prev_lbl = out_lbl

    cmd_ov.extend([
        "-filter_complex", ";".join(fc_parts),
        "-map", prev_lbl,
        "-c:v", "libx264", "-preset", "veryfast", "-crf", "15", "-pix_fmt", "yuv420p",
        str(gameplay_ov_mp4),
    ])
    subprocess.run(cmd_ov, check=True)

    # Step B: Stitch Intro -> Gameplay -> Outro with smooth 0.5s xfade + Ford Racing 3 stereo soundtrack!
    xf1 = round(intro_dur - xfade_d, 3)
    xf2 = round(intro_dur + raw_dur - 2.0 * xfade_d, 3)
    afade_out_st = round(max(1.0, total_dur - 2.2), 3)

    filter_complex = (
        f"[0:v]fps={TARGET_FPS},format=yuv420p,setsar=1[v_in];"
        f"[1:v]fps={TARGET_FPS},format=yuv420p,setsar=1[v_gm];"
        f"[2:v]fps={TARGET_FPS},format=yuv420p,setsar=1[v_out];"
        f"[v_in][v_gm]xfade=transition=fade:duration={xfade_d}:offset={xf1}[v_m1];"
        f"[v_m1][v_out]xfade=transition=fade:duration={xfade_d}:offset={xf2}[v_final];"
        f"[3:a]aresample=48000,atrim=0:{race_audio_cut + 1.5:.3f},asetpts=PTS-STARTPTS,afade=t=in:st=0:d=1.0,volume=0.82[a_menu];"
        f"[4:a]aresample=48000,atrim=4.0:{4.0 + (total_dur - race_audio_cut) + 2.5:.3f},asetpts=PTS-STARTPTS,volume=0.85[a_race];"
        f"[a_menu][a_race]acrossfade=d=1.5:c1=tri:c2=tri,atrim=0:{total_dur:.3f},afade=t=out:st={afade_out_st}:d=2.2[a_final]"
    )

    cmd_final = [
        "ffmpeg",
        "-y",
        "-loglevel",
        "warning",
        "-loop", "1", "-t", str(intro_dur), "-i", str(intro_png),
        "-i", str(gameplay_ov_mp4),
        "-loop", "1", "-t", str(outro_dur), "-i", str(outro_png),
        "-i", str(MENU_BGM),
        "-i", str(RACE_BGM),
        "-filter_complex", filter_complex,
        "-map", "[v_final]",
        "-map", "[a_final]",
        "-c:v", "libx264",
        "-profile:v", "high",
        "-level:v", "4.2",
        "-preset", "medium",
        "-crf", "17",
        "-pix_fmt", "yuv420p",
        "-r", str(TARGET_FPS),
        "-c:a", "aac",
        "-b:a", "192k",
        "-ar", "48000",
        "-ac", "2",
        "-movflags", "+faststart",
        str(OUT_MP4),
    ]
    subprocess.run(cmd_final, check=True)
    print(f"[assemble] Final Bilibili MP4 ready: {OUT_MP4} ({OUT_MP4.stat().st_size:,} bytes)", flush=True)


def main() -> int:
    if "--reassemble-only" in sys.argv:
        raw_mp4 = TMP_DIR / "raw_gameplay.mp4"
        events = json.loads((TMP_DIR / "timeline.json").read_text(encoding="utf-8"))
        assemble_final_mp4(raw_mp4, events)
        return 0
    if not NSP_PATH.is_file():
        print(f"ERROR: NSP not found at {NSP_PATH}", file=sys.stderr)
        return 1
    raw_mp4, events = record_live_session()
    assemble_final_mp4(raw_mp4, events)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
