<#
Builds the Android and 3DS versions from your own copy of the game's jar (see README.md).

  .\build.ps1 -Jar path\to\bounce_tales.jar                    both
  .\build.ps1 -Jar path\to\bounce_tales.jar -Target android    APK only
  .\build.ps1 -Jar path\to\bounce_tales.jar -Target 3ds        CIA and 3DSX only

Everything it downloads or makes stays in this folder: tools\ (toolchains), work\ (what comes from
your jar) and dist\ (the results). Downloads are skipped on the next run.
#>
param(
    [Parameter(Mandatory)][string]$Jar,
    [ValidateSet('all', 'android', '3ds')][string]$Target = 'all'
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$Root = $PSScriptRoot
$Tools = Join-Path $Root 'tools'
$Work = Join-Path $Root 'work'
$Dl = Join-Path $Tools 'dl'
$Third = Join-Path $Tools 'third_party'

# The release the port was made with: Bounce Tales 2.0.25.
$JarSha1 = 'EC4A620C0E1C802FC53A8C365D20866B82E4EC1A'

function Step([string]$Text) { Write-Host ''; Write-Host "==> $Text" -ForegroundColor Cyan }
function Fail([string]$Text) { Write-Host "ERROR: $Text" -ForegroundColor Red; exit 1 }

# Runs a native program; stops the build if it fails. Its stderr is not treated as an error by itself.
function Run([string]$Exe, [string[]]$Arguments, [switch]$MayFail) {
    $eap = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { & $Exe @Arguments; $code = $LASTEXITCODE } finally { $ErrorActionPreference = $eap }
    if ($code -ne 0 -and -not $MayFail) { Fail "$([IO.Path]::GetFileName($Exe)) failed (exit code $code)" }
}

# Downloads once, and checks the file when its hash is pinned.
function Download([string]$Url, [string]$Name, [string]$Sha256) {
    New-Item -ItemType Directory -Force $Dl | Out-Null
    $file = Join-Path $Dl $Name
    if (-not (Test-Path $file)) {
        Write-Host "    downloading $Name"
        Invoke-WebRequest -UseBasicParsing $Url -OutFile "$file.part"
        Move-Item -Force "$file.part" $file
    }
    if ($Sha256 -and (Get-FileHash -Algorithm SHA256 $file).Hash -ne $Sha256) {
        Remove-Item $file
        Fail "$Name did not match its expected checksum"
    }
    return $file
}

function Unzip([string]$Zip, [string]$To) {
    New-Item -ItemType Directory -Force $To | Out-Null
    Expand-Archive -Force -LiteralPath $Zip -DestinationPath $To
}

function Find-Program([string]$Name) {
    $found = Get-Command $Name -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) { return $found.Source }
}

if (-not (Test-Path -LiteralPath $Jar)) { Fail "no such file: $Jar" }
$Jar = (Resolve-Path -LiteralPath $Jar).Path
if ((Get-FileHash -Algorithm SHA1 -LiteralPath $Jar).Hash -ne $JarSha1) {
    Write-Host 'WARNING: this is not the release the port was tested with (2.0.25); it may not work.' -ForegroundColor Yellow
}

# ---- Python (with Pillow, in a private environment) ---------------------------
$Python = Join-Path $Tools 'venv\Scripts\python.exe'
if (-not (Test-Path $Python)) {
    Step 'Python environment'
    $system = Find-Program 'python'
    if (-not $system) { Fail 'Python 3.10 or newer is needed (https://www.python.org/downloads/)' }
    Run $system @('-m', 'venv', (Join-Path $Tools 'venv'))
    Run $Python @('-m', 'pip', 'install', '--quiet', 'pillow')
}

# ---- Android ------------------------------------------------------------------
if ($Target -ne '3ds') {
    Step 'Android tools'
    $javac = Find-Program 'javac'
    if ($env:JAVA_HOME -and (Test-Path (Join-Path $env:JAVA_HOME 'bin\javac.exe'))) { $javac = Join-Path $env:JAVA_HOME 'bin\javac.exe' }
    if (-not $javac) {
        $jdkDir = Join-Path $Tools 'jdk'
        if (-not (Test-Path $jdkDir)) {
            Unzip (Download 'https://api.adoptium.net/v3/binary/latest/21/ga/windows/x64/jdk/hotspot/normal/eclipse' 'jdk.zip') $jdkDir
        }
        $javac = (Get-ChildItem $jdkDir -Recurse -Filter javac.exe | Select-Object -First 1).FullName
    }
    $Jdk = Split-Path (Split-Path $javac)

    $Sdk = @($env:ANDROID_HOME, (Join-Path $env:LOCALAPPDATA 'Android\Sdk'), (Join-Path $Tools 'android-sdk')) |
        Where-Object { $_ -and (Test-Path (Join-Path $_ 'build-tools')) -and (Test-Path (Join-Path $_ 'platforms')) } |
        Select-Object -First 1
    if (-not $Sdk) {
        $Sdk = Join-Path $Tools 'android-sdk'
        $cmdline = Join-Path $Tools 'android-cmdline'
        if (-not (Test-Path $cmdline)) {
            Unzip (Download 'https://dl.google.com/android/repository/commandlinetools-win-13114758_latest.zip' 'cmdline-tools.zip') $cmdline
        }
        $env:JAVA_HOME = $Jdk
        Write-Host '    installing the Android SDK; read and accept its licence when asked'
        Run (Join-Path $cmdline 'cmdline-tools\bin\sdkmanager.bat') @("--sdk_root=$Sdk", 'build-tools;36.0.0', 'platforms;android-36')
    }

    Step 'Building the APK'
    Run $Python @('-I', (Join-Path $Root 'scripts\android.py'), '--jar', $Jar, '--sdk', $Sdk, '--jdk', $Jdk)
}

# ---- 3DS ----------------------------------------------------------------------
if ($Target -ne 'android') {
    Step '3DS tools'
    New-Item -ItemType Directory -Force $Work, $Third | Out-Null

    # PC compiler, for the program that renders the music.
    $mingw = Join-Path $Tools 'llvm-mingw'
    if (-not (Test-Path $mingw)) {
        Unzip (Download 'https://github.com/mstorsjo/llvm-mingw/releases/download/20261202/llvm-mingw-20261202-ucrt-x86_64.zip' 'llvm-mingw.zip') $Tools
        Move-Item (Join-Path $Tools 'llvm-mingw-20261202-ucrt-x86_64') $mingw
    }
    $HostCxx = Join-Path $mingw 'bin\x86_64-w64-mingw32-g++.exe'

    # Libraries, font and soundfont.
    $stb = 'https://raw.githubusercontent.com/nothings/stb/21866938dc8288aec83f31bb02e655a0d3847cd7'
    $tsf = 'https://raw.githubusercontent.com/schellingb/TinySoundFont/a3621a19c6504885cd9583e6e26c35bc954fc8ec'
    Copy-Item (Download "$stb/stb_image.h" 'stb_image.h' 'dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020') $Third
    Copy-Item (Download "$tsf/tsf.h" 'tsf.h' '70d55963c98f60ebb81518eaa1f25d46888d5180eb5f5289fd6b74ffc177d197') $Third
    Copy-Item (Download "$tsf/tml.h" 'tml.h' '93257db259e0efb2ea2037d7157841bec8cb4a2d7986286e43c8090705326546') $Third
    Copy-Item (Download 'https://raw.githubusercontent.com/mrbumpy409/GeneralUser-GS/684543d5e5efaef08d02be50dcda8d552478fa60/GeneralUser-GS.sf2' `
        'GeneralUser.sf2' '9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe') $Third
    $fonts = Join-Path $Third 'fonts'
    if (-not (Test-Path (Join-Path $fonts 'DejaVuSansCondensed.ttf'))) {
        $zip = Download 'https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.zip' `
            'dejavu.zip' '7576310b219e04159d35ff61dd4a4ec4cdba4f35c00e002a136f00e96a908b0a'
        Unzip $zip (Join-Path $Work 'dejavu')
        New-Item -ItemType Directory -Force $fonts | Out-Null
        Get-ChildItem (Join-Path $Work 'dejavu') -Recurse -Filter 'DejaVuSansCondensed*.ttf' | Copy-Item -Destination $fonts
    }

    # Packaging tools for the .cia.
    if (-not (Test-Path (Join-Path $Tools 'makerom.exe'))) {
        Unzip (Download 'https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.19.0/makerom-v0.19.0-win_x86_64.zip' `
            'makerom.zip' '88df4455e60556374e202d507f54ee03fac7493ec9554ab853157524b6d69db0') $Tools
    }
    if (-not (Test-Path (Join-Path $Tools 'bannertool.exe'))) {
        $zip = Download 'https://github.com/carstene1ns/3ds-bannertool/releases/download/1.2.3/bannertool-1.2.3-windows.zip' `
            'bannertool.zip' 'd0f277bd875e2ad411844378155d27afe124780fcccbd81d9a594e886e2dd3c4'
        Unzip $zip (Join-Path $Work 'bannertool')
        Get-ChildItem (Join-Path $Work 'bannertool') -Recurse -Filter bannertool.exe | Copy-Item -Destination $Tools
    }

    # devkitARM: an existing devkitPro install, or a private one through MSYS2.
    function Test-Devkit([string]$Path) {
        $Path -and (Test-Path (Join-Path $Path 'devkitARM\bin\arm-none-eabi-g++.exe')) -and
            (Test-Path (Join-Path $Path 'libctru\lib\libctru.a')) -and (Test-Path (Join-Path $Path 'tools\bin\3dsxtool.exe'))
    }
    $msys = Join-Path $Tools 'msys64'
    $Devkit = @($env:DEVKITPRO, 'C:\devkitPro', (Join-Path $msys 'opt\devkitpro')) | Where-Object { Test-Devkit $_ } | Select-Object -First 1
    if (-not $Devkit) {
        Step 'devkitARM (a private MSYS2, takes a while)'
        # The script goes through a file: Windows PowerShell mangles quoted arguments to native programs.
        function Bash([string]$Command, [switch]$MayFail) {
            $env:MSYSTEM = 'MSYS'; $env:CHERE_INVOKING = '1'
            $sh = Join-Path $Work 'step.sh'
            [IO.File]::WriteAllText($sh, "set -e`n$Command`n")
            $posix = '/' + $sh.Substring(0, 1).ToLower() + ($sh.Substring(2) -replace '\\', '/')
            Run (Join-Path $msys 'usr\bin\bash.exe') @('-l', $posix) -MayFail:$MayFail
        }
        if (-not (Test-Path (Join-Path $msys 'usr\bin\bash.exe'))) {
            $sfx = Download 'https://github.com/msys2/msys2-installer/releases/download/nightly-x86_64/msys2-base-x86_64-latest.sfx.exe' 'msys2-base.sfx.exe'
            Run $sfx @('-y', "-o$Tools\")
            Bash 'pacman -Syuu --noconfirm' -MayFail   # ends itself after updating MSYS2's core
            Bash 'pacman -Syuu --noconfirm'
        }
        Bash (@(
            'grep -q "^\[dkp-libs\]" /etc/pacman.conf || {',
            '  pacman-key --recv BC26F752D25B92CE272E0F44F7FD5492264BB9D0 --keyserver keyserver.ubuntu.com &&',
            '  pacman-key --lsign BC26F752D25B92CE272E0F44F7FD5492264BB9D0 &&',
            '  pacman -U --noconfirm https://pkg.devkitpro.org/devkitpro-keyring.pkg.tar.zst &&',
            '  printf "\n[dkp-libs]\nServer = https://pkg.devkitpro.org/packages\n\n[dkp-windows]\nServer = https://pkg.devkitpro.org/packages/windows/\$arch/\n" >> /etc/pacman.conf; }',
            'pacman -Sy --noconfirm',
            'pacman -S --noconfirm --needed devkitARM devkitarm-rules libctru 3dstools general-tools'
        ) -join "`n")
        $Devkit = Join-Path $msys 'opt\devkitpro'
        if (-not (Test-Devkit $Devkit)) { Fail 'devkitARM did not install correctly' }
    }

    Step 'Building the CIA and 3DSX'
    Run $Python @('-I', (Join-Path $Root 'scripts\n3ds.py'), '--jar', $Jar, '--hostcxx', $HostCxx, '--devkitpro', $Devkit)
}

Step 'Done'
Get-ChildItem (Join-Path $Root 'dist') | ForEach-Object { Write-Host "    $($_.FullName)" }
