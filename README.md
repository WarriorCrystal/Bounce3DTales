# Bounce 3D Tales

An unofficial port of **Bounce Tales** (J2ME, version 2.0.25), developed by Rovio Mobile and published by Nokia, to **Android** and the
**Nintendo 3DS**. The game logic is the original; what's new is the platform layer underneath it.

This repository contains **no game code or files**. The build makes everything from your own copy of
the game's `.jar`.

> Not affiliated with or endorsed by Rovio or Nokia. Bounce Tales is its owners' property. Use your own legally
> obtained copy of the game.

## Building

### Linux

```bash
./build.sh --jar path/to/bounce_tales.jar
```

Add `--target android` or `--target 3ds` to build just one. You need
[Python](https://www.python.org/downloads/) 3.10 or newer, `curl`, `unzip`, GNU `tar` (with zstd
support) and an internet connection; a C++ compiler (`g++` or `clang++`, or set `CXX`) renders the
3DS music. The script fetches the rest into `tools/` (nothing is installed system-wide): devkitARM,
makerom, bannertool, a JDK, the Android SDK, a font, a soundfont and two small libraries. The
automatic toolchain downloads are for x86_64 Linux; an existing JDK, Android SDK (`ANDROID_HOME` or
`ANDROID_SDK_ROOT`) or devkitPro (`DEVKITPRO` or `/opt/devkitpro`) is used if found. Delete `tools/`,
`work/` and `dist/` to remove everything.

### Windows

```powershell
.\build.ps1 -Jar path\to\bounce_tales.jar
```

Add `-Target android` or `-Target 3ds` to build just one. The script fetches the same things into
`tools\`, using Windows toolchains (llvm-mingw instead of the system compiler).

The results are in `dist/` on both systems:

| File | For |
|---|---|
| `BounceTales.apk` | Android 7.0 or newer |
| `BounceTales.cia` | 3DS, installed with FBI |
| `BounceTales.3dsx` | 3DS, run from the Homebrew Launcher |

The build warns if your jar isn't the tested release (SHA-1
`EC4A620C0E1C802FC53A8C365D20866B82E4EC1A`). The 3DS lower screen and the Home Menu banner use
specific images and music from that release.

## How it works

- **Android:** the jar's class files are converted to Android's bytecode with `d8`, unchanged.
  `android/src` implements the phone APIs the game expects (MIDP 2.0 and Nokia's UI extensions).
- **3DS:** `scripts/j2cpp.py` translates the class files into C++, which is compiled together with a
  small runtime in `3ds/runtime` (the needed parts of Java, a garbage collector and a software
  renderer). The MIDI music is rendered to the console's ADPCM format during the build.

## 3DS

| Button | Action |
|---|---|
| D-Pad / Circle Pad | roll |
| A, X or Up | jump (A also selects) |
| Y, L or R | change form |
| B or START | pause / back |
| SELECT | left soft key |

The lower screen has touch buttons for pause and changing form. Sound needs `sdmc:/3ds/dspfirm.cdc`
(dump it once with DSP1). Saves are in `sdmc:/3ds/BounceTales/`.

The CIA has been run on a New 3DS. Speed on an original 3DS is untested.

## Android

Touch controls, shown on screen. The first build makes `signing.keystore`; keep it if you want later
builds to update the installed app.

## Testing on PC

`scripts/n3ds.py --pc` builds the 3DS runtime as a headless program that follows a script of key
presses and saves screenshots; see `3ds/runtime/platform_pc.cpp`.
