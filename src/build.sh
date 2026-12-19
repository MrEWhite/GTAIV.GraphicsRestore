#!/bin/sh
# GTAIV.GraphicsRestore build (LLVM: clang, lld-link, llvm-dlltool). Objects go to obj/.
set -e
cd "$(dirname "$0")"
CF="--target=i686-pc-windows-msvc -O2 -ffreestanding -fno-builtin -fno-stack-protector -mno-stack-arg-probe"
# every source file of the plugin (a new file or feature folder is added here and in build.bat)
SOURCES="core/core.c core/fusionfix.c core/all_stips.c
         shadows/shadows.c shadows/settings.c shadows/transplant.c shadows/render_targets.c shadows/sun.c
         shadows/lamps.c shadows/vehicles.c shadows/lamp_models.c shadows/device_states.c shadows/trees.c
         shadows/fusionfix.c shadows/fusionfix_undo.c shadows/menu.c shadows/game_files.c
         definition/definition.c definition/passes.c
         stipple/stipple.c
         msaa/msaa.c msaa/alpha_to_mask.c msaa/vk_resolve.c
         grass/grass.c"
mkdir -p obj
llvm-dlltool -m i386 -k -d kernel32.def -l obj/kernel32.lib
OBJS=""
for f in $SOURCES; do
    o="obj/${f%.c}.obj"
    mkdir -p "$(dirname "$o")"
    clang $CF -c "$f" -o "$o"
    OBJS="$OBJS $o"
done
lld-link /dll /entry:DllMain@12 /nodefaultlib /subsystem:windows /machine:x86 /safeseh:no \
    /out:GTAIV.GraphicsRestore.asi $OBJS obj/kernel32.lib
echo built GTAIV.GraphicsRestore.asi
