"""Build the shader folders of a release - Definition, Stipple, Msaa, Shadows - for one FusionFix version.

Usage: python build_shader_sets.py <FusionFix shaders> <1.2.0.59 shaders> <1.0.4.0 shaders> <output folder> <label>

  <FusionFix shaders>  FusionFix's update\\common\\shaders\\win32_30 folder, from the FusionFix release the files
                       are for (5.1.2, or a dev build)
  <1.2.0.59 shaders>   the game's own common\\shaders\\win32_30 folder (GTA IV 1.2.0.59, Steam)
  <1.0.4.0 shaders>    GTA IV 1.0.4.0's common\\shaders\\win32_30_nv8 folder
  <label>              the name of the version folder: "FusionFix 5.1.2" or "FusionFix dev"

Writes <output folder>\\Definition, and Stipple, Msaa and Shadows each with a <label> folder, laid out as in the
release. The steps (each script checks its own changes; see its comment):
  Definition  build_definition.py: FusionFix's rage_postfx.fxc with 1.2.0.59's Definition Off blur, stipple
              smoothing and depth of field, and the 360's MSAA edge blend
  Stipple     build_stipple.py: 1.2.0.59's stipple put back into FusionFix's material shaders; then each file
              build_a2m.py changes is taken from the Msaa set (the Stipple folder's files carry the alpha-to-mask too)
  Msaa        build_a2m.py on FusionFix's shaders with the Stipple set's in place: the 360's alpha-to-mask; plus
              the Definition folder's rage_postfx.fxc (MSAA's edge blend is drawn by it)
  Shadows     build_shaders_a.py, imposter_transplant.py and shadow_effects.py: the 1.0.4.0 shadows; then
              build_stipple.py and build_a2m.py on the files they made; plus the menu text (make_gxt.py)
"""
import glob
import os
import shutil
import subprocess
import sys
import tempfile

TOOLS = os.path.dirname(os.path.abspath(__file__))
SUB = os.path.join('update', 'common', 'shaders', 'win32_30')


def run(script, *args):
    subprocess.run([sys.executable, os.path.join(TOOLS, script)] + list(args), check=True, stdout=subprocess.DEVNULL)


def names(folder):
    return sorted(os.path.basename(p) for p in glob.glob(os.path.join(folder, '*.fxc')))


def overlay(base, top, dst):
    """FusionFix's files with those of 'top' in their place"""
    os.makedirs(dst, exist_ok=True)
    for f in names(base):
        shutil.copyfile(os.path.join(base, f), os.path.join(dst, f))
    for f in names(top):
        shutil.copyfile(os.path.join(top, f), os.path.join(dst, f))


def copy_files(src, files, dst):
    os.makedirs(dst, exist_ok=True)
    for f in files:
        shutil.copyfile(os.path.join(src, f), os.path.join(dst, f))


def main(ff, game, old, out, label):
    w = tempfile.mkdtemp(prefix='shader_sets_')
    t = lambda name: os.path.join(w, name)

    definition = os.path.join(out, 'Definition', SUB)
    os.makedirs(definition, exist_ok=True)
    run('build_definition.py', os.path.join(ff, 'rage_postfx.fxc'), os.path.join(definition, 'rage_postfx.fxc'))

    # Stipple and Msaa
    run('build_stipple.py', game, ff, t('stipple'))
    overlay(ff, t('stipple'), t('stipple_full'))
    run('build_a2m.py', game, t('stipple_full'), t('msaa'))
    msaa = os.path.join(out, 'Msaa', label, SUB)
    copy_files(t('msaa'), names(t('msaa')), msaa)
    shutil.copyfile(os.path.join(definition, 'rage_postfx.fxc'), os.path.join(msaa, 'rage_postfx.fxc'))
    stipple = os.path.join(out, 'Stipple', label, SUB)
    copy_files(t('stipple'), names(t('stipple')), stipple)
    copy_files(t('msaa'), [f for f in names(t('stipple')) if os.path.exists(os.path.join(t('msaa'), f))], stipple)

    # Shadows
    run('build_shaders_a.py', ff, old, t('shadows'))
    run('imposter_transplant.py', t('shadows'), ff, old)
    run('shadow_effects.py', ff, old, t('shadows'))
    files = names(t('shadows'))
    overlay(ff, t('shadows'), t('shadows_full'))
    run('build_stipple.py', game, t('shadows_full'), t('shadows_stipple'), *files)
    overlay(t('shadows_full'), t('shadows_stipple'), t('shadows_full2'))
    run('build_a2m.py', game, t('shadows_full2'), t('shadows_a2m'), *files)
    shadows = os.path.join(out, 'Shadows', label, SUB)
    copy_files(t('shadows_full2'), files, shadows)
    copy_files(t('shadows_a2m'), names(t('shadows_a2m')), shadows)
    text = os.path.join(out, 'Shadows', label, 'update', 'common', 'text')
    os.makedirs(text, exist_ok=True)
    run('make_gxt.py', os.path.join(text, 'american9.gxt'))

    shutil.rmtree(w)


if __name__ == '__main__':
    if len(sys.argv) != 6:
        sys.exit(__doc__)
    main(*sys.argv[1:6])
