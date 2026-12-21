#!/usr/bin/env bash
# Builds the Android and 3DS versions from your own copy of the game's jar (see README.md).
#
#   ./build.sh --jar path/to/bounce_tales.jar                    both
#   ./build.sh --jar path/to/bounce_tales.jar --target android    APK only
#   ./build.sh --jar path/to/bounce_tales.jar --target 3ds        CIA and 3DSX only
#
# Everything it downloads or makes stays in this folder: tools/ (toolchains), work/ (what comes from
# your jar) and dist/ (the results). Downloads are skipped on the next run.

set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
TOOLS="$ROOT/tools"
WORK="$ROOT/work"
DL="$TOOLS/dl"
THIRD="$TOOLS/third_party"

# The release the port was made with: Bounce Tales 2.0.25.
JAR_SHA1=EC4A620C0E1C802FC53A8C365D20866B82E4EC1A

JAR=
TARGET=all

if [[ -t 1 ]]; then
    CYAN=$'\033[1;36m'; RED=$'\033[1;31m'; YELLOW=$'\033[1;33m'; RESET=$'\033[0m'
else
    CYAN=; RED=; YELLOW=; RESET=
fi

usage() {
    cat <<'USAGE'
Usage: ./build.sh --jar PATH [--target all|android|3ds]

Builds the Android and/or 3DS version from your own copy of the game's jar.
Everything downloaded or made stays in tools/, work/ and dist/.
USAGE
}

step() { printf '\n%s==> %s%s\n' "$CYAN" "$1" "$RESET"; }
note() { printf '    %s\n' "$1" >&2; }   # stderr, so it cannot pollute captured paths
warn() { printf '%sWARNING: %s%s\n' "$YELLOW" "$1" "$RESET" >&2; }
fail() { printf '%sERROR: %s%s\n' "$RED" "$1" "$RESET" >&2; exit 1; }

require() {
    for program in "$@"; do
        command -v "$program" >/dev/null 2>&1 || fail "$program is needed for this build"
    done
}

# The pinned toolchains below are Linux x86_64 builds. Existing installations of
# a tool still work on other architectures.
need_x86_64() {
    case "$(uname -m)" in
        x86_64|amd64) ;;
        *) fail 'automatic toolchain downloads are only available for x86_64 Linux; install the tools yourself' ;;
    esac
}

# Downloads once, and checks the file when its hash is pinned. Prints its path.
download() {
    local url=$1 name=$2 sha=${3:-} file="$DL/$2"
    mkdir -p "$DL"
    if [[ ! -f "$file" ]]; then
        note "downloading $name"
        if ! curl -fsSL --retry 3 --connect-timeout 20 -A 'Bounce3DTales-build/1.0' \
            -o "$file.part" "$url"; then
            rm -f "$file.part"
            fail "could not download $name"
        fi
        mv -f "$file.part" "$file"
    fi
    if [[ -n "$sha" ]]; then
        local got
        got=$(sha256sum -- "$file" | cut -d' ' -f1)
        if [[ "$got" != "$sha" ]]; then
            rm -f "$file"
            fail "$name did not match its expected checksum"
        fi
    fi
    printf '%s\n' "$file"
}

unzip_to() {
    mkdir -p "$2"
    unzip -oq "$1" -d "$2" || fail "could not unzip $(basename -- "$1")"
}

tar_to() {
    local archive=$1 to=$2
    shift 2
    mkdir -p "$to"
    tar --warning=no-unknown-keyword -xf "$archive" -C "$to" "$@" || fail "could not extract $(basename -- "$archive")"
}

while (($#)); do
    case "$1" in
        --jar|-j)
            (($# >= 2)) || fail '--jar needs a path'
            JAR=$2; shift 2 ;;
        --jar=*) JAR=${1#*=}; shift ;;
        --target|-t)
            (($# >= 2)) || fail '--target needs a value'
            TARGET=$2; shift 2 ;;
        --target=*) TARGET=${1#*=}; shift ;;
        -h|--help) usage; exit 0 ;;
        *) fail "unknown argument: $1 (see --help)" ;;
    esac
done

[[ -n "$JAR" ]] || { usage >&2; fail 'missing --jar'; }
case "$TARGET" in
    all|android|3ds) ;;
    *) fail "unknown target: $TARGET (use all, android or 3ds)" ;;
esac
require curl unzip tar sha1sum sha256sum cut

[[ -f "$JAR" ]] || fail "no such file: $JAR"
JAR="$(cd -- "$(dirname -- "$JAR")" && pwd -P)/$(basename -- "$JAR")"
if [[ "$(sha1sum -- "$JAR" | cut -d' ' -f1)" != "${JAR_SHA1,,}" ]]; then
    warn 'this is not the release the port was tested with (2.0.25); it may not work.'
fi

# ---- Python (with Pillow, in a private environment) ---------------------------
PY="$TOOLS/venv/bin/python"
if [[ ! -x "$PY" ]]; then
    step 'Python environment'
    sys_python=$(command -v python3 || command -v python || true)
    [[ -n "$sys_python" ]] || fail 'Python 3.10 or newer is needed (https://www.python.org/downloads/)'
    "$sys_python" -c 'import sys; sys.exit(0 if sys.version_info >= (3, 10) else 1)' || \
        fail 'Python 3.10 or newer is needed'
    "$sys_python" -m venv "$TOOLS/venv" || fail 'could not create a virtual environment (install python3-venv?)'
    "$PY" -m pip install --quiet pillow || fail 'could not install Pillow'
fi

# ---- Android ------------------------------------------------------------------
if [[ "$TARGET" != 3ds ]]; then
    step 'Android tools'
    javac=
    if [[ -n "${JAVA_HOME:-}" && -x "$JAVA_HOME/bin/javac" ]]; then
        javac="$JAVA_HOME/bin/javac"
    else
        javac=$(command -v javac || true)
    fi
    if [[ -z "$javac" ]]; then
        need_x86_64
        jdk_dir="$TOOLS/jdk"
        if [[ ! -x "$jdk_dir/bin/javac" ]]; then
            archive=$(download 'https://api.adoptium.net/v3/binary/latest/21/ga/linux/x64/jdk/hotspot/normal/eclipse' 'jdk.tar.gz')
            rm -rf "$jdk_dir"
            tar_to "$archive" "$jdk_dir" --strip-components=1
        fi
        javac=$(find "$jdk_dir" -type f -name javac -print -quit)
        [[ -n "$javac" ]] || fail 'javac was not found in the downloaded JDK'
    fi
    JDK="$(cd -- "$(dirname -- "$(dirname -- "$javac")")" && pwd -P)"

    sdk=
    for candidate in "${ANDROID_HOME:-}" "${ANDROID_SDK_ROOT:-}" "$HOME/Android/Sdk" "$TOOLS/android-sdk"; do
        if [[ -n "$candidate" && -d "$candidate/build-tools" && -d "$candidate/platforms" ]]; then
            sdk=$candidate
            break
        fi
    done
    if [[ -z "$sdk" ]]; then
        need_x86_64
        sdk="$TOOLS/android-sdk"
        cmdline="$TOOLS/android-cmdline"
        if [[ ! -x "$cmdline/cmdline-tools/bin/sdkmanager" ]]; then
            archive=$(download 'https://dl.google.com/android/repository/commandlinetools-linux-13114758_latest.zip' 'cmdline-tools.zip')
            rm -rf "$cmdline"
            unzip_to "$archive" "$cmdline"
        fi
        export JAVA_HOME="$JDK"
        export PATH="$JDK/bin:$PATH"
        note 'installing the Android SDK, accepting its licences automatically'
        "$cmdline/cmdline-tools/bin/sdkmanager" --sdk_root="$sdk" --licenses < <(yes) >/dev/null || \
            fail 'could not accept the Android SDK licences'
        "$cmdline/cmdline-tools/bin/sdkmanager" --sdk_root="$sdk" \
            'build-tools;36.0.0' 'platforms;android-36' >/dev/null || fail 'could not install the Android SDK packages'
    fi

    step 'Building the APK'
    "$PY" -I "$ROOT/scripts/android.py" --jar "$JAR" --sdk "$sdk" --jdk "$JDK"
fi

# ---- 3DS ----------------------------------------------------------------------
if [[ "$TARGET" != android ]]; then
    step '3DS tools'
    mkdir -p "$WORK" "$THIRD"

    # Native compiler for the program that renders the music.
    hostcxx=${CXX:-$(command -v g++ || command -v clang++ || command -v c++ || true)}
    [[ -n "$hostcxx" ]] || fail 'a C++ compiler is needed for the music renderer (set CXX?)'

    # Libraries, font and soundfont.
    stb=https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7
    tsf=https://raw.githubusercontent.com/schellingb/TinySoundFont/a3621a19c6504885cd9583e6e26c35bc954fc8ec
    cp "$(download "$stb/stb_image.h" 'stb_image.h' 'dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020')" "$THIRD"
    cp "$(download "$tsf/tsf.h" 'tsf.h' '70d55963c98f60ebb81518eaa1f25d46888d5180eb5f5289fd6b74ffc177d197')" "$THIRD"
    cp "$(download "$tsf/tml.h" 'tml.h' '93257db259e0efb2ea2037d7157841bec8cb4a2d7986286e43c8090705326546')" "$THIRD"
    cp "$(download 'https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/684543d5e5efaef08d02be50dcda8d552478fa60/GeneralUser-GS.sf2' \
        'GeneralUser.sf2' '9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe')" "$THIRD"

    fonts="$THIRD/fonts"
    if [[ ! -f "$fonts/DejaVuSansCondensed.ttf" ]]; then
        archive=$(download 'https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.zip' \
            'dejavu.zip' '7576310b219e04159d35ff61dd4a4ec4cdba4f35c00e002a136f00e96a908b0a')
        rm -rf "$WORK/dejavu"
        unzip_to "$archive" "$WORK/dejavu"
        mkdir -p "$fonts"
        find "$WORK/dejavu" -type f -name 'DejaVuSansCondensed*.ttf' -exec cp {} "$fonts" \;
    fi

    # Packaging tools for the .cia.
    if [[ ! -x "$TOOLS/makerom" ]]; then
        need_x86_64
        archive=$(download 'https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.19.0/makerom-v0.19.0-ubuntu_x86_64.zip' \
            'makerom.zip' '287b809dec064e0ad597e3d272c49ecb7eed41693d5ee6fef9d8a8aa24c2497e')
        rm -rf "$WORK/makerom"
        unzip_to "$archive" "$WORK/makerom"
        install -m 755 "$WORK/makerom/makerom" "$TOOLS/makerom"
    fi
    if [[ ! -x "$TOOLS/bannertool" ]]; then
        need_x86_64
        archive=$(download 'https://github.com/carstene1ns/3ds-bannertool/releases/download/1.2.3/bannertool-1.2.3-linux.tar.gz' \
            'bannertool.tar.gz' '748519d200519db18e9fd00c332ac32f5411e41230258291e89953a76c1f7155')
        rm -rf "$WORK/bannertool"
        tar_to "$archive" "$WORK/bannertool" --strip-components=1
        tool=$(find "$WORK/bannertool" -type f -name bannertool -print -quit)
        [[ -n "$tool" ]] || fail 'bannertool was not found in the archive'
        install -m 755 "$tool" "$TOOLS/bannertool"
    fi

    # devkitARM: an existing devkitPro install, or a private one made from devkitPro's packages.
    have_devkit() {
        [[ -n "${1:-}" && -x "$1/devkitARM/bin/arm-none-eabi-g++" &&
           -f "$1/libctru/lib/libctru.a" && -x "$1/tools/bin/3dsxtool" ]]
    }
    devkit=
    for candidate in "${DEVKITPRO:-}" /opt/devkitpro "$TOOLS/devkitpro"; do
        if have_devkit "$candidate"; then
            devkit=$candidate
            break
        fi
    done
    if [[ -z "$devkit" ]]; then
        need_x86_64
        step 'devkitARM (a private install, takes a while)'
        tar --help 2>/dev/null | grep -q -- '--zstd' || fail 'GNU tar with zstd support is needed'
        devkit="$TOOLS/devkitpro"
        mkdir -p "$devkit"
        while read -r name url sha; do
            archive=$(download "$url" "$name" "$sha")
            tar_to "$archive" "$devkit" --strip-components=2 opt/devkitpro
        done <<'PACKAGES'
devkitarm-binutils-2.46.0-1-x86_64.pkg.tar.zst https://pkg.devkitpro.org/packages/linux/x86_64/devkitarm-binutils-2.46.0-1-x86_64.pkg.tar.zst fbca692c5b30008bef6b54c6b6cb48b6a03a656d7cc07beafa4dc7fdaa5838cf
devkitarm-gcc-16.1.0-1-x86_64.pkg.tar.zst https://pkg.devkitpro.org/packages/linux/x86_64/devkitarm-gcc-16.1.0-1-x86_64.pkg.tar.zst 289be1a7a42321e02d8dad037acfdfbbe73cfe283b685b4d3860a2e946ea92d0
devkitarm-newlib-4.6.0.20260123-5-any.pkg.tar.zst https://pkg.devkitpro.org/packages/devkitarm-newlib-4.6.0.20260123-5-any.pkg.tar.zst d314c644c143bd5b104bd82cdc27602f6449cf907cb9c37ccfb8c0707182f89d
devkitarm-rules-1.6.0-4-any.pkg.tar.zst https://pkg.devkitpro.org/packages/devkitarm-rules-1.6.0-4-any.pkg.tar.zst 35023b2b5f07a2dcfb600063854c712206341fb5df3ffbaf8ff825d3cbc15fcc
devkitarm-crtls-1.2.6-1-any.pkg.tar.zst https://pkg.devkitpro.org/packages/devkitarm-crtls-1.2.6-1-any.pkg.tar.zst 65faf10f62c219a1a8a3a182b0c4c56da7992599035ea32b3d79e39e79f964bb
libctru-2.7.1-1-any.pkg.tar.zst https://pkg.devkitpro.org/packages/libctru-2.7.1-1-any.pkg.tar.zst cb47403414c9b1c4f6655d142d424f281b01694b10eb1265a435ef5ae51f9fb3
3dstools-1.3.1-3-x86_64.pkg.tar.zst https://pkg.devkitpro.org/packages/linux/x86_64/3dstools-1.3.1-3-x86_64.pkg.tar.zst 94253eab6b72dfd24cc2273662d67a07bd1a0c274ea71c3eba280fa63d6cad73
general-tools-1.4.4-1-x86_64.pkg.tar.zst https://pkg.devkitpro.org/packages/linux/x86_64/general-tools-1.4.4-1-x86_64.pkg.tar.zst b6b59bd3d22d4f83a7f0668f749df7cf97b1f05083031e629d43ca4f4377c7b5
PACKAGES
        have_devkit "$devkit" || fail 'devkitARM did not install correctly'
    fi

    step 'Building the CIA and 3DSX'
    "$PY" -I "$ROOT/scripts/n3ds.py" --jar "$JAR" --hostcxx "$hostcxx" --devkitpro "$devkit"
fi

step 'Done'
find "$ROOT/dist" -maxdepth 1 -type f -printf '    %p\n' | sort
