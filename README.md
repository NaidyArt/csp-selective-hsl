# SelectiveHSL for Clip Studio Paint EX

A native Windows x64 filter plugin (`.cpm`) for **Clip Studio Paint EX** that adds Photoshop-style per-channel **Hue / Saturation / Luminosity** adjustments (`Master`, `Reds`, `Yellows`, `Greens`, `Cyans`, `Blues`, `Magentas`) with draggable hue-range and falloff handles.

| Before (`Hue: 0`) | After (`Yellows: Hue -68`) |
| :---: | :---: |
| ![Before](docs/preview_before.jpg) | ![After](docs/preview_after.jpg) |

> **Requirements & Limitations**
> - **Clip Studio Paint EX on Windows 10/11 (64-bit)** only.
> - **Not supported** on Clip Studio Paint PRO (Celsys disables `.cpm` plugin loading in PRO), macOS, iPad, or Android.
> - Applies as a **destructive filter on RGB or CMYK raster layers** (Clip Studio Paint's Filter Plug-in SDK does not support non-destructive correction layers).

---

## Features

- **7 Independent Channels in One Pass:** `Master`, `Reds`, `Yellows`, `Greens`, `Cyans`, `Blues`, `Magentas` with 4 draggable inner/outer range handles and center-drag on dual before/after rainbow spectrum bars.
- **3 Live Screen Eyedroppers (`Set`, `+`, `-`):** Temporarily reveals the unedited layer while sampling a 3×3 pixel average anywhere on screen (CSP canvas, color wheel, or external reference window) to center, expand, or exclude hues from the active range.
- **Perceptual Luma Preservation (Rec.709):** Optional toggle that preserves perceived lightness when shifting across hues with different intrinsic brightness (e.g. Yellow ↔ Blue).
- **Colorize Mode:** Per-channel absolute tint (`0–360°` Hue, `0–100%` Saturation).
- **RGB & CMYK Raster Layers:** Supports both `RasterLayerRGBAlpha` and `RasterLayerCMYKAlpha`, keeping untouched CMYK pixels bit-exact and preserving the original GCR black (`K`) ratio on modified pixels.
- **Multi-Threaded Tile Engine:** Uses the Windows native thread pool (`PTP_WORK`) with fast achromatic/LUT early-exit and dirty-tile tracking so only modified tiles are sent back to Clip Studio Paint.
- **Automatic UI Theme & Localization:** Matches Clip Studio Paint's Light/Dark interface theme and gray density, and localizes automatically into **English**, **Spanish**, and **Japanese**.

---

## Installation (Windows x64)

Download `SelectiveHSL-v1.0.0-win64.zip` from **Releases**, extract it, and **close Clip Studio Paint**.

### Option A — Automatic Script
Run `Install_SelectiveHSL.cmd` from the extracted folder.
*(If Windows SmartScreen warns about an unsigned script, click **More info → Run anyway**, or use Option B below.)*

### Option B — Manual Copy (No Scripts)
1. Press `Win + R`, paste the path below, and press Enter:
   ```text
   %APPDATA%\CELSYSUserData\CELSYS\CLIPStudioModule\PlugIn\PAINT
   ```
   *(If `CELSYSUserData` does not exist on your machine, use `%USERPROFILE%\Documents\CELSYS\CLIPStudioModule\PlugIn\PAINT`.)*
2. Copy `SelectiveHSL.cpm` into that folder.
3. Open **Clip Studio Paint EX** and launch the filter from:
   - **English:** `Filter > Tonal Correction > Selective HSL (by Color)`
   - **Español:** `Filtro > Corrección tonal > HSL selectivo (por color)`
   - **日本語:** `フィルター > 色調補正 > 色域別 色相・彩度・明度`

To remove the plugin, close Clip Studio Paint and run `Uninstall_SelectiveHSL.cmd` (or delete `SelectiveHSL.cpm` from the folder above).

---

## Shortcuts

| Input | Action |
| --- | --- |
| Hold `Space` | Compare Before / After |
| Double-click slider | Reset slider to `0` |
| Mouse wheel over slider / value | Adjust by `±1` (`Shift` + wheel: `±5`) |
| Click numeric box | Type exact value (`Enter` confirms, `Esc` cancels) |
| `Enter` / `Esc` | Accept / Cancel filter |

---

## Building from Source

The Celsys Filter Plug-in SDK is proprietary and is **not** included in this repository.

1. Install **Visual Studio 2022** (or Build Tools) with the **Desktop development with C++** (x64) workload.
2. Download the official **CLIP STUDIO PAINT EX Filter Plug-in SDK** (`FilterPlugIn20210827.zip`) from Celsys and extract it into `sdk\FilterPlugIn20210827\`.
3. Run:
   ```cmd
   test.cmd
   build.cmd
   ```
4. The compiled plugin is written to `build\SelectiveHSL.cpm` (statically linked `/MT` with `/O2 /GL /LTCG /W4 /WX`, zero external runtime DLLs).

---

## Source Layout

- `src/ColorMath.h` — RGB↔HSL, Rec.709 perceptual luma solver, device-CMYK GCR-preserving math, range expand/shrink math, and 3600-entry (`0.1°`) LUT.
- `src/PluginMain.cpp` — `TriglavPlugInSDK` entry point (`TriglavPluginCall`), batched Windows thread-pool rendering, and dirty-tile commit tracking.
- `src/DialogUI.h`, `src/DialogInternal.h`, `src/DialogRender.cpp`, `src/DialogUI.cpp` — Resizable Per-Monitor DPI-aware Win32 dialog, persistent GDI backbuffer, cached 4×4 supersampled eyedropper icons, and persistent 3×3 `BitBlt` screen sampler.
- `src/Theme.h`, `src/Theme.cpp` — Automatic CSP Light/Dark UI theme detection and DWM title bar styling.
- `src/Localization.h`, `src/Localization.cpp` — Automatic `en` / `es` / `ja` localization.
- `tests/TestColorMath.cpp` — Unit tests and single-core throughput benchmark.
- `scripts/` — Windows install/uninstall scripts and end-user install instructions.

---

## License

Source code in this repository is licensed under the [MIT License](LICENSE).
`Clip Studio Paint` and `TriglavPlugInSDK` are trademarks and property of CELSYS, Inc.
