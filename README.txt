GTAIV.GraphicsRestore 0.2.0

Adds the Xbox 360's 2x MSAA with alpha-to-mask to GTA IV 1.2.0.59 (Steam), on top of FusionFix. It can also bring
back other graphics features from older and console versions: 1.2.0.59's "Definition Off" look and depth of
field, the original stipple, and the 1.0.4.0 shadow system. Those are off by default.

This mod was written entirely by AI.


REQUIREMENTS

  - GTA IV 1.2.0.59 (Steam)
  - FusionFix 5.1.2 or a newer dev build. The mod does nothing without it.
  - FusionFix's Graphics API set to Vulkan. MSAA needs it, and MSAA is the only feature on by default, so with
    any other API the mod does nothing until you turn another feature on. The other features work with any API.


INSTALLING

  1. Copy the plugins folder into the game folder. It holds GTAIV.GraphicsRestore.asi and
     GTAIV.GraphicsRestore.ini.
  2. For MSAA, the mod's main feature, copy the update folder from the Msaa folder into the game folder. It comes
     in two versions: pick "FusionFix 5.1.2" or "FusionFix dev" to match your FusionFix. MSAA is on by default,
     and it is the only thing that is.
  3. The other features are off by default. For each one you want, set Enabled=1 in its section of the ini:

       Definition   1.2.0.59's depth of field and the Definition Off blur. Its one file, rage_postfx.fxc, is in
                    the Msaa folder too, so with step 2 done there is nothing more to copy.
       Stipple      The original stipple. Copy its update folder too (the same two versions to pick from).
       Shadows      The 1.0.4.0 shadow system and the Shadow Density menu text. Copy its update folder too.

     Don't copy the Shadows folder unless you turn [Shadows] on: its shader files only work with the feature
     enabled.
  4. Mind the order: Definition, Stipple and Msaa in any order, then Shadows LAST. They share shader files, and
     the Shadows versions already include the others' changes.

  These files replace FusionFix's shader files of the same names in update\common\shaders\win32_30. Keep a copy
  of FusionFix's in case you want them back without reinstalling it.

  If you update or reinstall FusionFix, copy the mod's files again. If a FusionFix update changes its shaders,
  this mod needs new files to match, and the log will tell you when the files in place don't.


SETTINGS

  GTAIV.GraphicsRestore.ini describes every option and what each value is faithful to (1.0.4.0, 1.2.0.59 on PC,
  the Xbox 360 or FusionFix). Changes take effect the next time you start the game.

  For 1.0.4.0's shadows at their highest setting, set Shadow Density to 16 in the Graphics menu.


TURNING A FEATURE OFF

  Set Enabled=0 in its section of the ini. The mod then leaves that part of the game alone.

  Shadows      Also put FusionFix's own shader files back, delete update\common\text\american9.gxt, and set
               Night Shadows again in the Graphics menu.
  Definition   With MSAA on, leave rage_postfx.fxc in place: MSAA's edge blend needs it. Without MSAA, also put
               FusionFix's own rage_postfx.fxc back.
  Stipple      Its files can stay. They draw FusionFix's stipple while the feature is off.
  Msaa         Its material shaders can stay: they change nothing while MSAA or AlphaToMask is off. Its
               rage_postfx.fxc is the Definition folder's file: see Definition.

  You'll find FusionFix's own files in update\common\shaders\win32_30 of its download. After putting them back,
  copy the files of the features you still use again (Shadows last).


UPDATING FROM AN EARLIER VERSION

  Copy everything again: the plugins folder, and the update folder of every feature you use (Shadows last). Every
  shader file changed in 0.2.0. A feature whose files are still an earlier version's stays off, and the log says
  which files those are.

  New in 0.2.0, for the Xbox 360's stipple above 720p (all three are off by default):
  - [Stipple] Scale=1 draws the stipple's dots as large as a pixel of a 720p screen.
  - [Msaa] AlphaToMaskScale=1 does the same for alpha-to-mask's dither pattern.
  - [Definition] StippleFilterScale=2 tests each pixel as the 720p pixel it would be part of, so about as much of
    the picture is smoothed as on a 360. It replaces the earlier 720p grid setting, which gave blocky patches.

  Changed in 0.2.0:
  - MSAA is the mod's main feature now, and its section comes first in the ini.
  - [Shadows], [Definition] and [Stipple] are off by default (Enabled=0). Out of the box the mod gives you the
    360's MSAA and leaves everything else as FusionFix has it. If you used the earlier defaults, set these to 1
    again.
  - [Definition] StippleBlur is now StippleFilter, with the values the other way round: 1 is FusionFix's stipple
    filter (the default), 0 is the mod's stipple smoothing. StippleBlurScale is now StippleFilterScale. Old
    StippleBlur and StippleBlurScale lines in the ini are ignored.
  - MSAA no longer needs [Definition] Enabled=1, and the Msaa folder now has every file MSAA needs, including
    rage_postfx.fxc (the Definition folder's file).

  Fixed since 0.1.0:
  - Stipple: the original stipple texture is now read the way 1.2.0.59 reads it, one dot per pixel. 0.1.0 read
    it with FusionFix's filtering, which made every dot four pixels, so fading objects, and the edge of the phone,
    looked coarser and more solid than in 1.2.0.59.
  - Stipple: the edge of the phone is left out of the stipple and keeps FusionFix's smooth rim. 1.2.0.59 draws a
    rim of dots there.
  - Depth of field: the halo fix now checks every read of the blur instead of four spots, so sharp objects no
    longer leave a rim on the blurred background behind them.


THE LOG

  The mod writes GTAIV.GraphicsRestore.log next to the plugin. It says what the mod did, whether each feature's
  files are in place and for which FusionFix, and why a part was skipped if it was. Please include it when you
  report a problem.


NOTES

  - With the mod's stipple smoothing on (StippleFilter=0), FusionFix's own stipple filter is switched off,
    whatever Definition is set to, so stipple isn't smoothed twice. FusionFix's setting itself isn't changed.
  - MSAA uses about 400 MB of video memory at 3840x2160 (about 500 MB with FusionFix's dev builds).
  - [Shadows] FusionFixShadows=1 is not supported.


LICENSE

  GNU General Public License v3.0 (LICENSE.txt). Parts derived from Xenia are used under the BSD 3-Clause license
  (LICENSE-xenia.txt). Built on FusionFix by ThirteenAG and contributors (GPL-3.0).

  Grand Theft Auto IV is a trademark of Rockstar Games. This mod isn't affiliated with or endorsed by Rockstar
  Games or Take-Two Interactive.
