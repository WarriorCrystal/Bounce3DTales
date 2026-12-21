#!/usr/bin/env python3
"""Builds the 3DS version (.cia and .3dsx) from the game jar. Called by build.ps1 / build.sh.

The jar's classes are converted to C++ (j2cpp.py) and compiled with the runtime
in 3ds/runtime. With --pc it builds a headless PC program instead, for testing.
"""
import argparse
import concurrent.futures
import os
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SCRIPTS = ROOT / 'scripts'
RUNTIME = ROOT / '3ds' / 'runtime'
TOOLS = ROOT / 'tools'
THIRD = TOOLS / 'third_party'
WORK = ROOT / 'work' / '3ds'
DIST = ROOT / 'dist'
WINDOWS = os.name == 'nt'


def win_tool(folder, name, extension='.exe'):
    """A build tool with the file extension its Windows build uses."""
    return folder / (name + extension if WINDOWS else name)


def run(*command, **options):
    subprocess.run([str(c) for c in command], check=True, **options)


def script(name, *args):
    run(sys.executable, '-I', SCRIPTS / name, *args)


def compile_all(cxx, flags, sources, objects):
    shutil.rmtree(objects, ignore_errors=True)
    objects.mkdir(parents=True)

    def one(source):
        target = objects / (source.stem + '.o')
        result = subprocess.run([str(cxx), *flags, '-c', str(source), '-o', str(target)],
                                capture_output=True, text=True)
        if result.returncode:
            raise SystemExit('%s failed:\n%s' % (source.name, result.stderr[-4000:]))
        return target

    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count()) as pool:
        return list(pool.map(one, sources))


def main():
    args = argparse.ArgumentParser()
    args.add_argument('--jar', required=True, type=pathlib.Path)
    args.add_argument('--hostcxx', required=True, type=pathlib.Path, help='PC compiler, for the music renderer')
    args.add_argument('--devkitpro', type=pathlib.Path)
    args.add_argument('--pc', action='store_true')
    args = args.parse_args()

    WORK.mkdir(parents=True, exist_ok=True)
    gen, romfs = WORK / 'gen', WORK / 'romfs'
    for old in (gen, romfs, WORK / 'pcm'):
        shutil.rmtree(old, ignore_errors=True)

    print('-- music renderer', flush=True)
    synth = WORK / 'midi2pcm.exe'
    run(args.hostcxx, '-O2', '-static', '-I', THIRD, SCRIPTS / 'midi2pcm.cpp', '-o', synth)
    print('-- game resources, font and music', flush=True)
    script('assets.py', args.jar, romfs, THIRD / 'fonts', THIRD / 'GeneralUser.sf2', synth)
    print('-- converting the game to C++', flush=True)
    script('j2cpp.py', args.jar, gen)

    shared = sorted(gen.glob('*.cpp')) + [RUNTIME / n for n in ('java.cpp', 'midp.cpp', 'lower.cpp')]
    flags = ['-fwrapv', '-fno-strict-aliasing', '-Wno-invalid-offsetof',
             '-I', str(gen), '-I', str(RUNTIME), '-I', str(THIRD)]

    if args.pc:
        print('-- compiling the PC test program', flush=True)
        objects = compile_all(args.hostcxx, ['-std=c++17', '-O1', '-g', *flags],
                              shared + [RUNTIME / 'platform_pc.cpp'], WORK / 'pc')
        run(args.hostcxx, '-static', *objects, '-o', WORK / 'bounce.exe')
        print('built', WORK / 'bounce.exe')
        return

    dkp = args.devkitpro
    cxx = win_tool(dkp / 'devkitARM' / 'bin', 'arm-none-eabi-g++')
    arch = ['-march=armv6k', '-mtune=mpcore', '-mfloat-abi=hard', '-mtp=soft']
    env = dict(os.environ, DEVKITPRO=dkp.as_posix(), DEVKITARM=(dkp / 'devkitARM').as_posix())
    print('-- compiling for the 3DS', flush=True)
    objects = compile_all(cxx, arch + ['-std=gnu++17', '-O2', '-g', '-ffunction-sections', '-D__3DS__',
                                       '-I', str(dkp / 'libctru' / 'include'), *flags],
                          shared + [RUNTIME / 'platform_3ds.cpp'], WORK / 'obj')
    elf = WORK / 'BounceTales.elf'
    run(cxx, '-specs=3dsx.specs', *arch, '-Wl,--gc-sections', *objects,
        '-L', dkp / 'libctru' / 'lib', '-lctru', '-lm', '-o', elf, env=env)

    DIST.mkdir(exist_ok=True)
    print('-- packaging', flush=True)
    dkp_tools = dkp / 'tools' / 'bin'
    smdh = WORK / 'BounceTales.smdh'
    run(win_tool(dkp_tools, 'smdhtool'), '--create', 'Bounce Tales', 'Nokia game, 3DS port', 'Nokia',
        WORK / 'icon48.png', smdh)
    run(win_tool(dkp_tools, '3dsxtool'), elf, DIST / 'BounceTales.3dsx', '--smdh=%s' % smdh, '--romfs=%s' % romfs)

    cia = WORK / 'cia'
    script('banner.py', romfs, cia)
    bannertool = win_tool(TOOLS, 'bannertool')
    run(bannertool, 'makebanner', '-i', cia / 'banner.png', '-a', cia / 'banner.wav', '-o', cia / 'banner.bnr')
    run(bannertool, 'makesmdh', '-s', 'Bounce Tales', '-l', 'Bounce Tales', '-p', 'Nokia',
        '-i', cia / 'icon.png', '-o', cia / 'icon.icn')
    # app.rsf names the romfs folder relative to the working directory.
    run(win_tool(TOOLS, 'makerom'), '-f', 'cia', '-o', DIST / 'BounceTales.cia', '-target', 't', '-exefslogo',
        '-rsf', ROOT / '3ds' / 'cia' / 'app.rsf', '-elf', elf, '-icon', cia / 'icon.icn',
        '-banner', cia / 'banner.bnr', cwd=WORK)
    for name in ('BounceTales.cia', 'BounceTales.3dsx'):
        print('built %s (%d KB)' % (DIST / name, (DIST / name).stat().st_size // 1024))


if __name__ == '__main__':
    main()
