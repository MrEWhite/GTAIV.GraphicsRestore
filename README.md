# GTAIV.GraphicsRestore

Brings back graphics features from older and console versions of Grand Theft Auto IV in the current Steam version
(1.2.0.59, the "Complete Edition"). It runs on top of
[FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix).

> [!WARNING]
> # AI disclaimer
> **This mod was written entirely by AI.** All of the code, shader changes, build tools and documentation
> (including this README) were produced by an AI model, Anthropic's Claude, under the direction of the project's
> author, who tested it in the game.

## Goal

This mod is intended to add graphical features missing from the PC port, or fix present ones. That
includes 2x MSAA, finally ported over from the Xbox 360 version; vanilla-as-possible depth of field with resolution
scaling; the original shadow system (derived from 1.0.4.0 in this case); the original stipple pattern (which is
handled much better here with MSAA than it was originally); and even the original static blur and stipple blur with
resolution scaling (the latter gives the Xbox 360 version that "oil painting" look), if you want those things for
some reason.

## Features

| Feature | What it brings back | Faithful to |
| --- | --- | --- |
| **Shadows** | The whole 1.0.4.0 shadow system: sun, lamp and headlight shadows, vehicles, trees, and the Shadow Density slider | GTA IV 1.0.4.0 |
| **Definition** | The "Definition Off" look that FusionFix leaves out (static blur and stipple smoothing), plus the original depth of field | 1.2.0.59 on PC, or the Xbox 360 |
| **Stipple** | The game's original stipple dot patterns for fading objects, leaves, grass, hair and fences | 1.2.0.59 |
| **MSAA** | A 2x MSAA G-buffer, edge blend and alpha-to-mask | Xbox 360 |

Each feature has its own switch and its own files. Turn one off and the mod leaves that part of the game exactly as
FusionFix has it.

## Requirements

- GTA IV 1.2.0.59 (Steam)
- [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix) 5.1.2 or a newer dev build. The mod does nothing
  without it.
- For MSAA, FusionFix's Graphics API has to be set to **Vulkan**. With any other API the MSAA part stays off and
  everything else still works.

## Installation

Download the latest release from the [Releases](../../releases) page and unpack it.

1. Copy `plugins` into the game folder. It holds `GTAIV.GraphicsRestore.asi` and `GTAIV.GraphicsRestore.ini`.
2. For each feature you want, copy the `update` folder from that feature's folder into the game folder. Shadows,
   Stipple and Msaa come in two versions, so pick `FusionFix 5.1.2` or `FusionFix dev` to match your FusionFix.
3. Mind the order: **Definition, Stipple and Msaa in any order, then Shadows last.** They share shader files, and
   the Shadows versions already include the others' changes.

These files replace FusionFix's shader files of the same names in `update\common\shaders\win32_30`, so keep a copy
of FusionFix's in case you want them back.

The mod writes `GTAIV.GraphicsRestore.log` next to the plugin. It tells you what was installed and whether each
feature's files are in place.

## Settings

Everything is in `GTAIV.GraphicsRestore.ini`, which describes each value and what it's faithful to. Changes take
effect the next time you start the game.

For 1.0.4.0's shadows at their highest setting, set **Shadow Density** to 16 in the Graphics menu. The mod turns
the game's Night Shadows option back into 1.0.4.0's 0-16 slider.

## How it works

- **Shadows.** The mod loads 1.0.4.0's shadow code into the game and links it to 1.2.0.59, replacing the cascade
  shadows. FusionFix's shaders are changed to read the 1.0.4.0 shadow maps.
- **Definition.** FusionFix's final composite shader gets 1.2.0.59's blur and depth of field back, each behind its
  own switch. Above 720p they can be scaled so the picture is as soft as the original was at 720p.
- **Stipple.** FusionFix's material shaders get 1.2.0.59's stipple cut back, and the mod binds the original stipple
  texture.
- **MSAA.** While the game draws its G-buffer, the mod hands it 2x targets. It then uses DXVK's Vulkan interop to
  copy the first sample of each target for the lighting and to run the 360's edge pass, and the final composite
  blends the edge pixels with a neighbour. Alpha-tested and fading surfaces are drawn once per sample with the 360's
  thresholds and dither. This takes about 400 MB of video memory at 3840x2160, or about 500 MB with FusionFix's dev
  builds.

The shaders are built by tools that check every changed program against the original. With a feature switched off,
each program does exactly what FusionFix's did.

## Building

The plugin is plain C with no C runtime. You need LLVM (`clang`, `lld-link` and `llvm-dlltool`). In `src`, run:

```
build.bat      (Windows)
sh build.sh    (Linux, cross-compiles)
```

That builds `GTAIV.GraphicsRestore.asi`. The shader files aren't built from this repository; they come with each
release. `src/BUILD.txt` explains how the source is laid out and how the shader files and generated headers are
made.

## Compatibility

- The mod is written for FusionFix 5.1.2 and its dev builds. If a FusionFix update changes its shaders, this mod
  needs new shader files to match, and the log will tell you when the files in place don't.
- Before changing anything in the game's code, the mod checks that the code is what it expects. If it isn't (a
  different game version, or another mod has changed the same code), that part is skipped and the log says why.

## Credits

- [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix) by ThirteenAG and contributors (GPL-3.0). This
  mod's shader files are built from FusionFix's shaders, and the mod runs alongside it.
- [Xenia Edge](https://github.com/has207/xenia-edge), a fork of the Xenia Xbox 360 emulator (BSD 3-Clause). It was
  the reference for the Xbox 360's MSAA resolve and alpha-to-mask behaviour.
- [DXVK](https://github.com/doitsujin/dxvk), whose Vulkan interop the MSAA part relies on.

## License

GTAIV.GraphicsRestore is licensed under the [GNU General Public License v3.0](LICENSE).

Parts derived from Xenia are used under the BSD 3-Clause license. Its copyright notice and license text are in
[`LICENSE-xenia`](LICENSE-xenia).

Grand Theft Auto IV is a trademark of Rockstar Games. This project isn't affiliated with or endorsed by Rockstar
Games or Take-Two Interactive.
