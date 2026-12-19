@echo off
rem GTAIV.GraphicsRestore build (LLVM in PATH: clang, lld-link, llvm-dlltool). Objects go to obj\.
rem A new source file or feature folder is added here (compile line and link line) and in build.sh.
cd /d "%~dp0"
set CF=--target=i686-pc-windows-msvc -O2 -ffreestanding -fno-builtin -fno-stack-protector -mno-stack-arg-probe
if not exist obj\core mkdir obj\core
if not exist obj\shadows mkdir obj\shadows
if not exist obj\definition mkdir obj\definition
if not exist obj\stipple mkdir obj\stipple
if not exist obj\msaa mkdir obj\msaa
if not exist obj\grass mkdir obj\grass
llvm-dlltool -m i386 -k -d kernel32.def -l obj\kernel32.lib || goto :err
clang %CF% -c core\core.c -o obj\core\core.obj || goto :err
clang %CF% -c core\fusionfix.c -o obj\core\fusionfix.obj || goto :err
clang %CF% -c core\all_stips.c -o obj\core\all_stips.obj || goto :err
clang %CF% -c shadows\shadows.c -o obj\shadows\shadows.obj || goto :err
clang %CF% -c shadows\settings.c -o obj\shadows\settings.obj || goto :err
clang %CF% -c shadows\transplant.c -o obj\shadows\transplant.obj || goto :err
clang %CF% -c shadows\render_targets.c -o obj\shadows\render_targets.obj || goto :err
clang %CF% -c shadows\sun.c -o obj\shadows\sun.obj || goto :err
clang %CF% -c shadows\lamps.c -o obj\shadows\lamps.obj || goto :err
clang %CF% -c shadows\vehicles.c -o obj\shadows\vehicles.obj || goto :err
clang %CF% -c shadows\lamp_models.c -o obj\shadows\lamp_models.obj || goto :err
clang %CF% -c shadows\device_states.c -o obj\shadows\device_states.obj || goto :err
clang %CF% -c shadows\trees.c -o obj\shadows\trees.obj || goto :err
clang %CF% -c shadows\fusionfix.c -o obj\shadows\fusionfix.obj || goto :err
clang %CF% -c shadows\fusionfix_undo.c -o obj\shadows\fusionfix_undo.obj || goto :err
clang %CF% -c shadows\menu.c -o obj\shadows\menu.obj || goto :err
clang %CF% -c shadows\game_files.c -o obj\shadows\game_files.obj || goto :err
clang %CF% -c definition\definition.c -o obj\definition\definition.obj || goto :err
clang %CF% -c definition\passes.c -o obj\definition\passes.obj || goto :err
clang %CF% -c stipple\stipple.c -o obj\stipple\stipple.obj || goto :err
clang %CF% -c msaa\msaa.c -o obj\msaa\msaa.obj || goto :err
clang %CF% -c msaa\alpha_to_mask.c -o obj\msaa\alpha_to_mask.obj || goto :err
clang %CF% -c msaa\vk_resolve.c -o obj\msaa\vk_resolve.obj || goto :err
clang %CF% -c grass\grass.c -o obj\grass\grass.obj || goto :err
lld-link /dll /entry:DllMain@12 /nodefaultlib /subsystem:windows /machine:x86 /safeseh:no ^
  /out:GTAIV.GraphicsRestore.asi ^
  obj\core\core.obj obj\core\fusionfix.obj obj\core\all_stips.obj ^
  obj\shadows\shadows.obj obj\shadows\settings.obj obj\shadows\transplant.obj obj\shadows\render_targets.obj ^
  obj\shadows\sun.obj obj\shadows\lamps.obj obj\shadows\vehicles.obj obj\shadows\lamp_models.obj ^
  obj\shadows\device_states.obj obj\shadows\trees.obj obj\shadows\fusionfix.obj obj\shadows\fusionfix_undo.obj ^
  obj\shadows\menu.obj obj\shadows\game_files.obj ^
  obj\definition\definition.obj obj\definition\passes.obj ^
  obj\stipple\stipple.obj ^
  obj\msaa\msaa.obj obj\msaa\alpha_to_mask.obj obj\msaa\vk_resolve.obj ^
  obj\grass\grass.obj ^
  obj\kernel32.lib || goto :err
echo built GTAIV.GraphicsRestore.asi
exit /b 0
:err
echo build FAILED
exit /b 1
