# GTAIV.GraphicsRestore

Adds back Xbox 360-like MSAA to the current Steam version of Grand Theft Auto IV (1.2.0.59, the "Complete
Edition"), and can bring back other graphical features from older PC builds and console versions. It runs on top of
[FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix).

> [!WARNING]
> # AI disclaimer
> **This mod was written entirely by AI.** All of the code, shader changes, build tools and documentation
> (including this README) were produced by an AI model, Anthropic's Claude, under the direction of the project's
> author, who tested it in the game.

## Goal

This mod is intended to add graphical features missing from the PC port, or fix present ones. The main one is 2x
MSAA, finally ported over from the Xbox 360 version, and it is the only feature that is on by default.

The rest are optional: vanilla-as-possible depth of field with resolution scaling; the original shadow system
(derived from 1.0.4.0 in this case); the original stipple pattern (which is handled much better here with MSAA than
it was originally), at the size it has on the Xbox 360 if you like; and even the original static blur and stipple
filter with resolution scaling (the latter gives the Xbox 360 version that "oil painting" look), if you want those
things for some reason. It can also fix the grass that goes missing above the default View Distance and Detail
Distance.

## Features

| Feature | What it brings back | Faithful to |
| --- | --- | --- |
| **MSAA** | A 2x MSAA G-buffer, edge blend and alpha-to-mask. The main feature | Xbox 360 |
| **Definition** | The original depth of field, plus the "Definition Off" look that FusionFix leaves out (static blur and stipple smoothing). Off by default | 1.2.0.59 on PC, or the Xbox 360 |
| **Stipple** | The game's original stipple dot patterns for fading objects, leaves, grass, hair and fences, optionally at the size they have on a 720p screen. Off by default | 1.2.0.59, or the Xbox 360 |
| **Shadows** | The whole 1.0.4.0 shadow system: sun, lamp and headlight shadows, vehicles, trees, and the Shadow Density slider. Off by default | GTA IV 1.0.4.0 |
| **Grass** | Grass and the other objects the game scatters over the ground, placed and drawn at any View Distance and Detail Distance as at the defaults 25 and 31. Fixes grass going missing at higher settings. Off by default | The game at its default (and console) distances |

Each feature has its own switch and its own files. With one off, the mod leaves that part of the game exactly as
FusionFix has it.

## Requirements

- GTA IV 1.2.0.59 (Steam)
- [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix) 5.1.2 or a newer dev build. The mod does nothing
  without it.
- FusionFix's Graphics API set to **Vulkan**. MSAA needs it, and MSAA is the only feature on by default, so with
  any other API the mod does nothing until you turn another feature on. The other features work with any API.

## Installation

Download the latest release from the [Releases](../../releases) page and unpack it.

1. Copy `plugins` into the game folder. It holds `GTAIV.GraphicsRestore.asi` and `GTAIV.GraphicsRestore.ini`.
2. For MSAA, copy the `update` folder from the Msaa folder into the game folder. It comes in two versions, so pick
   `FusionFix 5.1.2` or `FusionFix dev` to match your FusionFix. MSAA is on by default, and it is the only thing
   that is.
3. Definition, Stipple, Shadows and Grass are off by default. For each one you want, set `Enabled=1` in its section
   of the ini. Definition's one file is in the Msaa folder too, and Grass needs no files, so there is nothing more
   to copy for those. For Stipple
   and Shadows, copy the `update` folder too (the same two versions). Don't copy the Shadows folder unless you
   turn `[Shadows]` on: its shader files only work with the feature enabled. If you do use it, copy it **last**:
   the folders share shader files, and the Shadows versions already include the others' changes.

These files replace FusionFix's shader files of the same names in `update\common\shaders\win32_30`, so keep a copy
of FusionFix's in case you want them back.

The mod writes `GTAIV.GraphicsRestore.log` next to the plugin. It tells you what was installed and whether each
feature's files are in place.

## Settings

Everything is in `GTAIV.GraphicsRestore.ini`, which describes each value and what it's faithful to. Changes take
effect the next time you start the game.

Out of the box you get the 360's MSAA. Everything else is off until you turn it on.

For the Xbox 360's stipple above 720p, use these settings, copy the Stipple folder, and turn Definition Off in the
Graphics menu:

```ini
[Msaa]
AlphaToMaskScale=1

[Definition]
Enabled=1
StippleFilter=0
StippleFilterScale=1

[Stipple]
Enabled=1
Scale=1
```

The dots and their smoothing then have the size they have on a 720p screen; textures and edges keep the screen's
full resolution.

With `[Shadows]` on, set **Shadow Density** to 16 in the Graphics menu for 1.0.4.0's shadows at their highest
setting. The mod turns the game's Night Shadows option back into 1.0.4.0's 0-16 slider.

If you use [Various Fixes](https://github.com/valentyn-l/GTAIV.EFLC.Various.Fixes) with `[Shadows]` on, also set
`ShadowLightOcclusionFix=1`. Various Fixes gives some tunnels lights that cast shadows, and 1.0.4.0's lighting
leaves such lights almost dark inside a tunnel, so the tunnel goes black around the player. The option, made for
this, dims them the way FusionFix does; it is off by default because it isn't how 1.0.4.0 behaves.

## How it works

- **MSAA.** While the game draws its G-buffer, the mod hands it 2x targets. It then uses DXVK's Vulkan interop to
  copy the first sample of each target for the lighting and to run the 360's edge pass, and the final composite
  blends the edge pixels with a neighbour. Alpha-tested and fading surfaces are drawn once per sample with the 360's
  thresholds and dither. This takes about 400 MB of video memory at 3840x2160, or about 500 MB with FusionFix's dev
  builds.
- **Definition.** FusionFix's final composite shader gets 1.2.0.59's blur and depth of field back, each behind its
  own switch. Above 720p they can be scaled so the picture is as soft as the original was at 720p. The stipple
  smoothing and the depth of field are drawn as passes of their own, in place of FusionFix's stipple filter and
  depth of field pass, so they hold under motion blur. The same shader file draws MSAA's edge blend, so it is in
  the Msaa folder too; with Definition off, the edge blend is all it adds.
- **Stipple.** FusionFix's material shaders get 1.2.0.59's stipple cut back, and the mod binds the original stipple
  texture, read one dot per pixel as 1.2.0.59 reads it. The edge of the phone is the one exception: it keeps
  FusionFix's smooth rim. With `Scale=1` the dots are drawn as large as a pixel of a 720p screen wherever
  the game draws at the screen's size, which is how coarse they are on the Xbox 360.
- **Shadows.** The mod loads 1.0.4.0's shadow code into the game and links it to 1.2.0.59, replacing the cascade
  shadows. FusionFix's shaders are changed to read the 1.0.4.0 shadow maps.
- **Grass.** The game fills the ground triangles within a radius of the camera with grass and other small objects.
  The radius grows with the Detail Distance, but the room for triangles and objects (512 each) does not, so above
  the default the room runs out on far-away ground and the ground near the camera stays bare. The mod keeps the
  radius of Detail Distance 31, and draws and fades these objects with the values of View Distance 25 and Detail
  Distance 31. Every other object follows the sliders as before.

## Building

The plugin is plain C with no C runtime. You need LLVM (`clang`, `lld-link` and `llvm-dlltool`). In `src`, run:

```
build.bat      (Windows)
sh build.sh    (Linux, cross-compiles)
```

That builds `GTAIV.GraphicsRestore.asi`.

The shader files in each release are FusionFix's, changed by this project. They are built with Python 3 from
FusionFix's shader files and the game's own (1.2.0.59's and 1.0.4.0's), one FusionFix version at a time:

```
python src/tools/build_shader_sets.py <FusionFix shaders> <1.2.0.59 shaders> <1.0.4.0 shaders> <output> <label>
```

The files it makes are the release's, byte for byte. `src/BUILD.txt` explains how the source is laid out, what each
script changes, and how the generated headers are made.

## Compatibility

- The mod is written for FusionFix 5.1.2 and its dev builds. If a FusionFix update changes its shaders, this mod
  needs new shader files to match, and the log will tell you when the files in place don't.
- With [Various Fixes](https://github.com/valentyn-l/GTAIV.EFLC.Various.Fixes) and `[Shadows]` on, set
  `ShadowLightOcclusionFix=1`, or some tunnels go black around the player (see Settings above).
- Before changing anything in the game's code, the mod checks that the code is what it expects. If it isn't (a
  different game version, or another mod has changed the same code), that part is skipped and the log says why.

## Credits

- [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix) by ThirteenAG and contributors (GPL-3.0). This
  mod's shader files are built from FusionFix's shaders, and the mod runs alongside it.
- [Xenia Edge](https://github.com/has207/xenia-edge), a fork of the Xenia Xbox 360 emulator (BSD 3-Clause). It was
  the reference for the Xbox 360's MSAA resolve and alpha-to-mask behaviour; none of its code is included.
- [DXVK](https://github.com/doitsujin/dxvk), whose Vulkan interop the MSAA part relies on.

## License

GTAIV.GraphicsRestore is licensed under the [GNU General Public License v3.0](LICENSE).

Its shader files are modified versions of FusionFix's (GPL-3.0); `src/BUILD.txt` lists the changes, and the
scripts that make them are in `src/tools`. Xenia, whose behaviour the MSAA part follows, is credited above; its
license is in [`LICENSE-xenia`](LICENSE-xenia).

Grand Theft Auto IV is a trademark of Rockstar Games. This project isn't affiliated with or endorsed by Rockstar
Games or Take-Two Interactive.
