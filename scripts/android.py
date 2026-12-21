#!/usr/bin/env python3
"""Builds the Android APK around the game's own class files.

The game's bytecode is converted with d8 unchanged; android/src provides the
phone APIs it expects. Called by build.ps1 / build.sh.
"""
import argparse
import os
import pathlib
import shutil
import subprocess
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
WINDOWS = os.name == 'nt'


def win_tool(folder, name, extension='.exe'):
    """A build tool with the file extension its Windows build uses."""
    return folder / (name + extension if WINDOWS else name)


def newest(folder):
    def key(p):
        return [int(x) if x.isdigit() else 0 for x in p.name.replace('android-', '').split('.')]
    found = sorted((p for p in folder.iterdir() if p.is_dir()), key=key)
    if not found:
        raise SystemExit('nothing installed in %s' % folder)
    return found[-1]


def main():
    args = argparse.ArgumentParser()
    args.add_argument('--jar', required=True, type=pathlib.Path)
    args.add_argument('--sdk', required=True, type=pathlib.Path)
    args.add_argument('--jdk', required=True, type=pathlib.Path)
    args = args.parse_args()

    tools = newest(args.sdk / 'build-tools')
    platform = newest(args.sdk / 'platforms') / 'android.jar'
    build = ROOT / 'work' / 'android'
    shutil.rmtree(build, ignore_errors=True)
    (build / 'classes').mkdir(parents=True)
    (build / 'dex').mkdir()
    env = dict(os.environ, JAVA_HOME=str(args.jdk))
    env['PATH'] = str(args.jdk / 'bin') + os.pathsep + env['PATH']

    def run(*command):
        command = [str(c) for c in command]
        command[0] = shutil.which(command[0], path=env['PATH']) or command[0]
        subprocess.run(command, check=True, cwd=build, env=env)

    # The launcher icon is the game's own, so it is not part of this repository.
    icons = build / 'res' / 'mipmap-xxxhdpi'
    icons.mkdir(parents=True)
    with zipfile.ZipFile(args.jar) as jar:
        (icons / 'icon.png').write_bytes(jar.read('icon.png'))

    sources = sorted((ROOT / 'android' / 'src').rglob('*.java'))
    run('javac', '-nowarn', '-source', '8', '-target', '8', '-bootclasspath', platform, '-d', 'classes', *sources)
    run('jar', 'cf', 'port.jar', '-C', 'classes', '.')

    with zipfile.ZipFile(args.jar) as src, zipfile.ZipFile(build / 'game.jar', 'w') as out:
        for name in src.namelist():
            if name.endswith('.class'):
                out.writestr(name, src.read(name))
    run(win_tool(tools, 'd8', '.bat'), '--release', '--min-api', '24', '--lib', platform, '--output', 'dex', 'game.jar', 'port.jar')

    run(win_tool(tools, 'aapt2'), 'compile', '--dir', 'res', '-o', 'res.zip')
    run(win_tool(tools, 'aapt2'), 'link', '-I', platform, '--manifest', ROOT / 'android' / 'AndroidManifest.xml',
        '-o', 'unaligned.apk', 'res.zip')
    with zipfile.ZipFile(args.jar) as src, zipfile.ZipFile(build / 'unaligned.apk', 'a', zipfile.ZIP_DEFLATED) as apk:
        apk.write(build / 'dex' / 'classes.dex', 'classes.dex')
        for name in src.namelist():
            if not name.endswith('.class') and not name.endswith('/'):
                apk.writestr(name, src.read(name))
    run(win_tool(tools, 'zipalign'), '-f', '-p', '4', 'unaligned.apk', 'aligned.apk')

    # Your own signing key, made on the first build. Keep it to be able to update the installed app.
    key = ROOT / 'signing.keystore'
    if not key.exists():
        run('keytool', '-genkeypair', '-keystore', key, '-storepass', 'bouncetales', '-keypass', 'bouncetales',
            '-alias', 'key', '-keyalg', 'RSA', '-keysize', '2048', '-validity', '10000',
            '-dname', 'CN=Bounce Tales port')
    (ROOT / 'dist').mkdir(exist_ok=True)
    apk = ROOT / 'dist' / 'BounceTales.apk'
    # v1 signing stays off so the game's own META-INF/MANIFEST.MF is left untouched (it reads it at start-up).
    run(win_tool(tools, 'apksigner', '.bat'), 'sign', '--ks', key, '--ks-pass', 'pass:bouncetales',
        '--v1-signing-enabled', 'false', '--v4-signing-enabled', 'false', '--out', apk, 'aligned.apk')
    run(win_tool(tools, 'apksigner', '.bat'), 'verify', '--min-sdk-version', '24', apk)
    print('built %s (%d KB)' % (apk, apk.stat().st_size // 1024))


if __name__ == '__main__':
    main()
