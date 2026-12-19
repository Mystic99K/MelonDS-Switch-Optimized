<p align="center">
  <img src="icon/melon_128x128.png" alt="MelonDS Switch Optimized" width="128" height="128">
</p>

<h1 align="center">MelonDS Switch Optimized</h1>

<p align="center">
  <strong>High-performance Nintendo DS / DSi emulator for Nintendo Switch (HOS 19/20/21+)</strong><br>
  AArch64 JIT Direct Block Linking &bull; 3-Core Async Pipeline &bull; Hardware <code>deko3d</code> 1x–4x 3D GPU &bull; Touch UI &bull; Dark Mode
</p>

<p align="center">
  <a href="https://github.com/Mystic99K/MelonDS-Switch-Optimized/releases/latest">
    <img src="https://img.shields.io/github/v/release/Mystic99K/MelonDS-Switch-Optimized?color=1B7A4E&label=Release" alt="Latest Release">
  </a>
  <a href="https://github.com/Mystic99K/MelonDS-Switch-Optimized/blob/main/LICENSE">
    <img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPLv3">
  </a>
  <img src="https://img.shields.io/badge/Platform-Nintendo%20Switch-e60012.svg" alt="Platform: Nintendo Switch">
  <img src="https://img.shields.io/badge/Author-Mystic99K-1D5FA7.svg" alt="Author: Mystic99K">
</p>

---

## Performance Benchmarks

Tested on real Nintendo Switch hardware in **Pokémon HeartGold / SoulSilver** with the **FPS limiter disabled (uncapped)** to measure maximum emulation throughput (100% full 1x DS CPU speed, hardware `deko3d` 2D+3D renderer, 3-core async pipeline, 2-column PerfStats HUD active):

| Mode | Clocks (CPU / GPU / RAM) | Average FPS | Instant FPS | Frame Time |
| :--- | :--- | :---: | :---: | :---: |
| **Handheld Stock** | `1020 / 307 / 1333 MHz` | **103.9 FPS** | **106.4 FPS** | `9.63 ms` |
| **Overclocked** | `2091 / 883 / 1993 MHz` | **207.7 FPS** | **215.1 FPS** | `4.82 ms` |

<table>
  <tr>
    <td align="center">
      <img src="docs/screenshots/perf_stock.jpg" alt="Handheld Stock 103.9 FPS"><br>
      <sub><b>Handheld Stock (1020 / 307 / 1333 MHz) — 103.9 FPS</b></sub>
    </td>
    <td align="center">
      <img src="docs/screenshots/perf_oc.jpg" alt="Overclocked 207.7 FPS"><br>
      <sub><b>Overclocked (2091 / 883 / 1993 MHz) — 207.7 FPS</b></sub>
    </td>
  </tr>
</table>

> [!NOTE]
> **Screenshot Quality:** All screenshots below were captured directly using the Nintendo Switch's built-in screenshot utility, which encodes images as lossy JPEG files. Live output on the Switch display is noticeably sharper and completely free of JPEG compression artifacts.

---

## Native 2x / 3x / 4x 3D Render Resolution

Powered by the native Tegra X1 Maxwell hardware graphics pipeline (`deko3d`), 3D geometry renders directly at up to **4x native resolution (`1024×768`)** with instant, zero-reallocation live switching via **`L + R + X`** while keeping 2D layers and sprites pixel-crisp. All three comparison screenshots below were captured in **Handheld Mode at Stock Clocks (`1020 / 307 / 1333 MHz`, uncapped FPS)**:

<table>
  <tr>
    <td align="center">
      <img src="docs/screenshots/render_res_1x.jpg" alt="1x Native (256x192) — No Upscaler"><br>
      <sub><b>1x Native (256×192) — No Upscaler</b></sub>
    </td>
    <td align="center">
      <img src="docs/screenshots/render_res_4x.jpg" alt="4x Native (1024x768) — No Upscaler"><br>
      <sub><b>4x Native (1024×768) — No Upscaler</b></sub>
    </td>
    <td align="center">
      <img src="docs/screenshots/render_res_4x_fsr.jpg" alt="4x Native (1024x768) + CAS / FSR Upscaler"><br>
      <sub><b>4x Native (1024×768) + CAS / FSR Upscaler</b></sub>
    </td>
  </tr>
</table>

---

## UI & Themes Showcase

Full touchscreen support across all menus, sliders, scrollable lists, and modal dialogs, with **Dark Slate** (default), **Midnight OLED**, and **Classic Melon** themes plus live Battery % & System Clock status.

<table>
  <tr>
    <td align="center">
      <img src="docs/screenshots/ui_dark_slate.jpg" alt="Dark Slate Theme"><br>
      <sub><b>Dark Slate Theme</b></sub>
    </td>
    <td align="center">
      <img src="docs/screenshots/ui_midnight_oled.jpg" alt="Midnight OLED Theme"><br>
      <sub><b>Midnight OLED Theme</b></sub>
    </td>
    <td align="center">
      <img src="docs/screenshots/ui_pause_savestates.jpg" alt="Pause Menu & Savestates"><br>
      <sub><b>In-Game Pause & Savestates</b></sub>
    </td>
  </tr>
</table>

---

## Architecture & Optimizations

### 3-Core + Tegra X1 GPU Pipeline
- **Core 0 — UI, Presentation & Audio:** `Gfx` (`deko3d` PresentQueue), Touch UI, HUD, `AudioThread`, and lock-free **`AsyncSPU`** sample mixing (`SpuWait < 0.5 µs`).
- **Core 1 — Dedicated Emulation (`EmuThread`):** ARM9 & ARM7 AArch64 JIT, DMA, Timers, and event scheduler, completely decoupled from VSync/Present stalls.
- **Core 2 — Lock-Free `AsyncGPU3D` Geometry Engine:** Dedicated SPSC ring buffer draining GXFIFO geometry commands in parallel with ARM9/ARM7 execution.
- **Tegra X1 Maxwell GPU (`deko3d`):** Hardware-accelerated 2D compositing, **Native 1x / 2x / 3x / 4x Internal 3D Render Resolution (`256×192` up to `1024×768`)** powered by the Maxwell hardware graphics pipeline, and companion **Screen Upscaler** fragment shaders (**Sharp Bilinear**, **CAS / FSR Sharpen**, and **Edge-Directed xBR**).

### Low-Level & AArch64 JIT Optimizations
- **Direct Block-to-Block Linking (`B targetBlock`):** Cycle-exact inline timestamp/target checks with 1-cycle direct AArch64 branches for unconditional, conditional, and sequential fallthrough exits, with automatic link patching and icache unlinking.
- **AArch64 `ARM_FastIndirectJump` Trampoline:** Zero-push/pop assembly fast-lookup for `BX LR` / `POP {pc}` / `MOV PC, reg` without returning to C++.
- **L1I Cache De-Bloat & Pinned `RMemBase`:** Loads `FastMem9Start`/`FastMem7Start` (`X26`) once per slice in `ARM_Dispatch` and loads `TimestampPtr`/`TargetPtr`/`JitRXBase` via single `LDP` from `ARM` (`[RCPU, #...]`), preserving Cortex-A57's 48 KB L1I cache.
- **Hardware `NZCV` Condition Evaluation & `LDP`/`STP`:** Uses hardware `MSR NZCV` + `B.<cc>` in `CheckCondition` and paired 64-bit `LDP`/`STP` for `LDM`/`STM`.
- **MainRAM → GXFIFO DMA Burst Fast-Path:** Direct 32-bit burst streaming into `GPU3D::WriteToGXFIFO`, cutting `DmaTimers` time in half.
- **NEON SIMD & Core Tuning:** NEON-accelerated `GPU3D` lighting/clipping with per-axis frustum guards, NEON `SPU::Mix`, cached `NextEventTimestamp` with `__builtin_ctz` scheduler dispatch, configurable **CPU Sync Slice** (`64`–`1024`), and Cortex-A57 `-mcpu=cortex-a57 -falign-functions=16 -falign-loops=16` + LTO.
- **Latest Switch Firmware Ready:** Built against 2026 `libnx` + `libdeko3d` + `devkitA64` (GCC 16.1.0), hardened ASLR JIT code-memory search (`virtmemFindCodeMemory` fallback), safe `clkrst` handling, and external `sys-clk` overclock preservation.

---

## Features & Controls

| Feature / Action | Default Control / Setting |
| :--- | :--- |
| **Touchscreen UI** | Tap buttons/options/Back, drag sliders horizontally, drag lists vertically |
| **UI Themes** | **Display Settings → UI Theme** (`Dark Slate`, `Midnight OLED`, `Classic Melon`) |
| **2-Column PerfStats HUD** | **`L + R + Minus`** (cycles `Off` / `Compact FPS` / `Detailed 2-Col Bottleneck Stats`) |
| **Dump Perf Report to SD** | **Display Settings → Dump Perf Stats to SD** (`sdmc:/switch/melonDS/perf_stats.txt`) |
| **Turbo / Fast-Forward** | **Input Settings → Turbo** (selectable button, `Hold`/`Toggle`, `1.5x`–`Unlimited`) |
| **Rapid Fire** | **Input Settings → Rapid Fire** (hold selectable modifier + any DS button at `30`/`15`/`10 Hz`) |
| **Quick Save / Quick Load** | **`L + R + ZL`** (Save Slot 1) / **`L + R + ZR`** (Load Slot 1) with toast notification |
| **Internal 3D Render Resolution** | **`L + R + X`** or **Display Settings → Render Resolution** (`1x Native 256×192`, `2x 512×384`, `3x 768×576`, `4x 1024×768`) |
| **Screen Upscaler** | **Display Settings → Screen Upscaler** (`Off`, `Sharp Bilinear`, `CAS / FSR Sharpen`, `Edge-Directed (xBR)`) |
| **Quick Screen Swap** | **`L + R + Y`** |
| **Pause Menu** | **`L + R`** (or configured pause combo) |

---

## Installation

1. Download the latest `melonDS.nro` from [**Releases**](https://github.com/Mystic99K/MelonDS-Switch-Optimized/releases/latest).
2. Copy `melonDS.nro` to `sdmc:/switch/melonDS/melonDS.nro` on your Switch SD card.
3. Place your legally dumped DS BIOS & firmware files in `sdmc:/switch/melonDS/`:
   - `bios7.bin`, `bios9.bin`, `firmware.bin` (for DS mode)
   - `biosdsi7.rom`, `biosdsi9.rom`, `firmware_dsi.bin`, `nand.bin` (optional, for DSi mode)
4. Launch via Homebrew Menu using **Title Override** (hold `R` while launching a game) for full RAM access.

---

## Building from Source

Requires [devkitPro](https://devkitpro.org/) with `devkitA64`, `libnx`, `libdeko3d`, `uam`, `nacptool`, `elf2nro`, `CMake`, and `Ninja`.

```bash
cmake -S . -B build-switch -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/Toolchain-cross-Switch.cmake \
  -DCMAKE_BUILD_TYPE=Release
ninja -C build-switch
```

The self-contained Switch homebrew binary is output to `build-switch/melonDS.nro`.

---

## Credits & License

- **MelonDS Switch Optimized:** [Mystic99K](https://github.com/Mystic99K)
- **Original melonDS & Switch Port:** Arisotura, RSDuck, Hydr8gon, and the melonDS contributors.
- Licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE) for details.
