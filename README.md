# FR3-Switch — *Ford Racing 3* Native Nintendo Switch Port (`v0.3.0`)

**《福特赛车 3》Nintendo Switch 原生移植版（原生 libdeko3d 60 FPS · 16:9 真宽屏 Hor+ · 全游戏简体中文汉化 · 双存档热切换）**

Built on top of the open-source [bulva2/fr3-re](https://github.com/bulva2/fr3-re) reverse-engineering project with clean-room C/C++ implementations of the remaining modules, AArch64 LP64 struct unification (`178` `_Static_assert`-verified structs), a native **Tegra X1 Maxwell (`libdeko3d 0.5.0`)** D3D9 renderer with offline-compiled `.dksh` shaders, Horizon OS `audout` 48 kHz audio + MS-ADPCM decoder, and an interactive in-game Switch Control Menu.

> **Legal / Clean-Source Notice**: This repository contains **source code and build tools only**. No copyrighted *Ford Racing 3* game assets, executables, encryption keys, or firmware files are included. Supply your own legally owned PC copy of *Ford Racing 3*.

---

## 核心特性 / Key Features

- **原生 60 FPS `libdeko3d 0.5.0` Maxwell 渲染后端**
  - 全部 25 个 Vertex Shader、8×2 个 Pixel Shader（`EarlyZ` + `AlphaTest` 双变体）及 FFP/UI 着色器离线转译为原生 Maxwell `.dksh` 二进制；
  - 完整修复 AArch64 LP64 半透明物件偏移（海港海水、湖面、天空盒云层、车窗玻璃全部精准还原）、动态纹理变换指针表越界与超大水面球心裁剪问题。
- **16:9 真宽屏 Hor+ 与 4:3 经典黑边实时切换（`L + R + X`）**
  - 保持垂直视野不变、横向拓展真实 3D 赛车视野（零拉伸形变），并同步重绘/补全宽屏菜单翼板与 HUD 布局；随时一键切回 4:3 经典比例。
- **全游戏简体中文汉化 + 实时中英切换**
  - 直接挂载 Switch 系统共享中文字库（`PlSharedFontType_ChineseSimplified`，省 16–32 MB 体积），覆盖主菜单、全部 55 辆车型/26 条赛道/55 场挑战赛说明、比赛 HUD 及增强子菜单。
- **双存档物理隔离 + 实时热切换**
  - 默认「自己存档」（`sdmc:/switch/fr3/SAVEDATA/`）完整保留个人游玩进度；
  - 随时在控制菜单一键切换「全存档 100%」（`sdmc:/switch/fr3/SAVEDATA_FULL/`），全 55 车 / 26 赛道 / 55 挑战赛无需重启原地解锁，切回个人存档互不覆盖。
- **Switch 专属体感与模拟操控**
  - **右摇杆上推/下拉** + **ZR/ZL**：线性油门与刹车；
  - **六轴体感方向盘**（可调节灵敏度与死区）+ 左摇杆 + 十字键转向；
  - **L + R + 减号 (-)**：随时呼出 4 标签中文控制菜单（显示比例 / 图形画质 / 存档语言 / 操控与状态）。
- **纯净 48 kHz `audout` 音频引擎**
  - 内置 MS-ADPCM 流式解码与高保真混音，消除倒计时及引擎爆音。

---

## 快捷操作 / Controls & Hotkeys

| 按键 / Input | 功能 / Action |
| --- | --- |
| `L + R + 减号 (-)` | 打开 / 关闭 Switch 中文控制菜单 |
| `L + R + X` | 实时切换 `16:9 真宽屏 Hor+` ↔ `4:3 经典黑边` |
| `L + R + Y` | 显示 / 隐藏左上角 FPS 与状态栏 |
| 右摇杆上推 / `ZR` | 线性油门加速 |
| 右摇杆下拉 / `ZL` | 线性刹车 / 倒车 |
| 左摇杆 / 十字键 / 体感 | 转向控制（支持机身倾斜体感） |
| `X` | 氮气加速 / 冲刺 |
| `减号 (-)` / `加号 (+)` | 切换视角 / 暂停 |
| `L + R + 加号 + 减号` | 安全退出游戏 |

---

## 安装与使用（无资产开源版 NRO）/ Installation (Asset-Free Open-Source NRO)

1. 从 [Releases](https://github.com/ArakiW/FR3-Switch/releases) 下载 `fr3-switch-v0.3.0-no-assets.zip` 并解压到 Switch SD 卡 `/switch/fr3/`。
2. 将你正版 PC 版 *Ford Racing 3* 的游戏数据目录内容复制到：
   `sdmc:/switch/fr3/game_data/`
3. 在 Switch 上**按住 `R` 键打开任意游戏进入 Title Takeover 模式**的 Homebrew Menu（确保获得完整应用内存），启动 `fr3_switch.nro`。
4. 如需使用 HOS 12.0+ 原生 NCA LZ4 独立安装版 NSP，请自行运行 `tools/pack_fr3_nsp.py` 基于本地正版资产与密钥打包。

---

## 从源码构建 / Building from Source

### 依赖 / Prerequisites
- `devkitPro` (`devkitA64`, `libnx`, `libdeko3d 0.5.0`, `switch-zlib`, `uam`)
- `CMake >= 3.20`, `Ninja`, `Python >= 3.10`
- 上游反编译源码：`git clone https://github.com/bulva2/fr3-re upstream/fr3-re`

### 编译命令 / Build Commands

```bash
python tools/prepare_fr3_sources.py --upstream upstream/fr3-re/src --out build-switch/fr3_src
cmake -B build-switch -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/SwitchWindows.cmake
cmake --build build-switch -j 8
```

编译产物位于 `build-switch/fr3_switch.elf` 与 `build-switch/fr3_switch.nro`。

---

## 致谢 / Credits

- [bulva2/fr3-re](https://github.com/bulva2/fr3-re) — *Ford Racing 3* 开源反编译基础工程
- `devkitPro` / `libnx` / `libdeko3d` — Nintendo Switch 开源工具链与原生 Maxwell 图形库
