<#
.SYNOPSIS
    WolfArcade -- one-command build for Windows.

.DESCRIPTION
    Detects the CPU, finds an MSYS2 toolchain, checks that everything needed to
    compile is present, configures CMake, builds, copies the runtime DLLs beside
    the exe, and tells you whether it can find Wolfenstein 3D game data.  If
    something is missing it says exactly what to install and how, rather than
    failing halfway through a compile with a header error.

    The build uses MinGW-w64 under MSYS2, because that is the one Windows
    toolchain where SDL2, SDL2_mixer and SDL2_net are a single package-manager
    command away.  (The CMake project can also be built with Visual Studio, but
    then every SDL library has to be downloaded and pointed at by hand.)

    Usually started through build.bat in the top directory, which takes care
    of PowerShell's execution policy for this one run.

.PARAMETER Deps
    Only report what is needed and how to get it.  Do not build.

.PARAMETER InstallDeps
    Install the MSYS2 packages needed (MSYS2 itself must already be present;
    the script prints how to get it if not).

.PARAMETER Reconfigure
    Throw away the CMake cache and configure from scratch.

.PARAMETER Clean
    Clean before building.

.PARAMETER DebugBuild
    Debug build, into build\windows-debug.

.PARAMETER Jobs
    Parallel compile jobs.  Defaults to the number of processors.

.PARAMETER Arch
    Override the -march flag.  Use 'none' for no flag at all.  The default,
    -march=native, is right for a machine building for itself and wrong for
    one building for somebody else: the binary then dies with an illegal-
    instruction fault on an older cabinet PC.  For a binary that will be copied
    to other machines:  -Arch '-march=x86-64 -mtune=generic'
    Passing -Arch implies -Reconfigure.

.PARAMETER Run
    Start the game after a successful build.  Use -GameArgs to pass options.

.PARAMETER GameArgs
    Options for the game when -Run is given, e.g.  -Run -GameArgs '--data wl6'

.EXAMPLE
    build.bat
    build.bat -Deps
    build.bat -InstallDeps
    build.bat -Arch '-march=x86-64 -mtune=generic'

.NOTES
    tools/build.sh is the Linux/macOS/FreeBSD equivalent.  Each platform builds
    into its own directory under build\, so a tree shared with a Linux machine
    through a synced folder never mixes their objects.
#>

[CmdletBinding()]
param(
    [switch]$Deps,
    [switch]$InstallDeps,
    [switch]$Reconfigure,
    [switch]$Clean,
    [switch]$DebugBuild,
    [int]$Jobs = 0,
    [string]$Arch = $null,
    [switch]$Run,
    [string]$GameArgs = ''
)

$ErrorActionPreference = 'Stop'

function Say  { param($m) Write-Host $m }
function Step { param($m) Write-Host ""; Write-Host "== $m" -ForegroundColor Cyan }
function Warn { param($m) Write-Host "warning: $m" -ForegroundColor Yellow }
function Die  { param($m) Write-Host "error: $m" -ForegroundColor Red; exit 1 }

# ---------------------------------------------------------------------------
# Where we are
# ---------------------------------------------------------------------------
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$TopDir    = Split-Path -Parent $ScriptDir

if (-not (Test-Path (Join-Path $TopDir 'CMakeLists.txt')) -or
    -not (Test-Path (Join-Path $TopDir 'src\versiondefs.cmake'))) {
    Die "$TopDir does not look like a WolfArcade checkout. Run build.bat from the top of the source tree."
}

# The exe is named after PRODUCT_NAME in src/versiondefs.cmake, lowercased.
$productName = 'WolfArcade'
$pm = Select-String -Path (Join-Path $TopDir 'src\versiondefs.cmake') -Pattern '^set\(PRODUCT_NAME "(.*)"\)' | Select-Object -First 1
if ($pm) { $productName = $pm.Matches[0].Groups[1].Value }
$binaryName = $productName.ToLower()

# Windows path with forward slashes: C:\a\b -> C:/a/b.  MSYS2's bash and every
# native mingw tool (gcc, cmake, objdump) accept this form, and MSYS2's
# automatic path conversion leaves it alone -- so it is the one spelling that
# means the same thing on both sides of the bash.exe boundary.
function ConvertTo-FwdPath { param([string]$P) return ($P -replace '\\','/') }

# ---------------------------------------------------------------------------
# Detect the machine
# ---------------------------------------------------------------------------
Step "Detecting this machine"

$osCaption = 'Windows'
try { $osCaption = (Get-CimInstance Win32_OperatingSystem).Caption } catch { }
$archRaw = $env:PROCESSOR_ARCHITECTURE
if ($env:PROCESSOR_ARCHITEW6432) { $archRaw = $env:PROCESSOR_ARCHITEW6432 }

# MSYS2 environment to build under, its package prefix, and its compiler.
switch ($archRaw) {
    'AMD64' { $archDesc='64-bit x86'; $msysEnv='ucrt64';     $pkgPrefix='mingw-w64-ucrt-x86_64';   $ccPkg='gcc';   $archFlag='-march=native' }
    'x86'   { $archDesc='32-bit x86'; $msysEnv='mingw32';    $pkgPrefix='mingw-w64-i686';          $ccPkg='gcc';   $archFlag='-march=i686' }
    'ARM64' { $archDesc='64-bit ARM'; $msysEnv='clangarm64'; $pkgPrefix='mingw-w64-clang-aarch64'; $ccPkg='clang'; $archFlag='' }
    default { $archDesc=$archRaw;     $msysEnv='ucrt64';     $pkgPrefix='mingw-w64-ucrt-x86_64';   $ccPkg='gcc';   $archFlag=''
              Warn "unrecognised architecture '$archRaw'; assuming 64-bit x86" }
}

$archSrc = ''
if ($PSBoundParameters.ContainsKey('Arch')) {
    if ($Arch -ieq 'none' -or $Arch -eq '') { $archFlag = '' } else { $archFlag = $Arch }
    $Reconfigure = $true
    $archSrc = ' (from -Arch)'
}

Say "  system    : $osCaption"
Say "  cpu       : $archRaw ($archDesc)"
Say "  arch flag : $(if($archFlag){$archFlag}else{'none'})$archSrc"
Say "  toolchain : MSYS2 $msysEnv"

# ---------------------------------------------------------------------------
# Find MSYS2
# ---------------------------------------------------------------------------
Step "Looking for MSYS2"

$msysRoot = $null
foreach ($c in @($env:MSYS2_ROOT, 'C:\msys64', 'C:\msys32', "$env:USERPROFILE\msys64", 'C:\tools\msys64')) {
    if ($c -and (Test-Path (Join-Path $c 'usr\bin\bash.exe'))) { $msysRoot = $c; break }
}
if (-not $msysRoot) {
    Say "  MSYS2 not found."
    Say ""
    Say "MSYS2 provides the compiler and the SDL libraries.  It is a single"
    Say "installer and the only thing you need to install by hand:"
    Say ""
    Say "    winget install --id MSYS2.MSYS2"
    Say ""
    Say "or download it from https://www.msys2.org/ .  Then run this again with"
    Say "-InstallDeps and it will install everything else:"
    Say ""
    Say "    build.bat -InstallDeps"
    Say ""
    Say "(Installed somewhere other than C:\msys64?  Set MSYS2_ROOT to its folder.)"
    exit 1
}
Say "  found: $msysRoot"

$bash = Join-Path $msysRoot 'usr\bin\bash.exe'

# Run a command inside the chosen MSYS2 environment.  MSYSTEM selects which
# compiler and libraries are on PATH; without it MSYS2's own /usr/bin/gcc is
# used, which targets the MSYS runtime and cannot see the mingw packages.
#
# $ErrorActionPreference is 'Stop', and under that setting *anything* a native
# program writes to stderr becomes a terminating error -- so a probe for a
# missing tool would kill the script before it printed what to install.  It is
# relaxed around every native call; only the exit code is the answer.
#
# Never put a double quote in $Command: PowerShell 5.1 strips unescaped double
# quotes from native-program arguments, silently changing the command.  Use
# single quotes, and write anything complicated to a file instead.
function Invoke-Msys {
    param([string]$Command, [switch]$Quiet)
    $env:MSYSTEM = $msysEnv.ToUpper()
    $env:CHERE_INVOKING = '1'
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        if ($Quiet) { & $bash -lc $Command 2>&1 | Out-Null }
        else        { & $bash -lc $Command 2>&1 | ForEach-Object { Write-Host $_ } }
        return $LASTEXITCODE
    } finally { $ErrorActionPreference = $prev }
}

# Run a command and return its trimmed stdout (empty on failure).
function Get-Msys {
    param([string]$Command)
    $env:MSYSTEM = $msysEnv.ToUpper()
    $env:CHERE_INVOKING = '1'
    $prev = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        $out = & $bash -lc ('{ ' + $Command + ' ; } 2>/dev/null') 2>$null
        if ($null -eq $out) { return '' }
        return ($out | Out-String).Trim()
    } finally { $ErrorActionPreference = $prev }
}

# True/false only.  The braces matter: in `a || b >/dev/null` the redirect
# binds to b alone.
function Test-Msys {
    param([string]$Command)
    return ((Invoke-Msys -Command ('{ ' + $Command + ' ; } >/dev/null 2>&1') -Quiet) -eq 0)
}

# ---------------------------------------------------------------------------
# Check the toolchain and libraries
# ---------------------------------------------------------------------------
Step "Checking what is installed"

$missingPkgs = New-Object System.Collections.ArrayList
$softPkgs    = New-Object System.Collections.ArrayList
function Need     { param($p) [void]$missingPkgs.Add($p) }
function NeedSoft { param($p) [void]$softPkgs.Add($p) }

# Probe sources are written to files with Set-Content rather than passed
# through printf, because of the double-quote problem described above.
$probeDir = Join-Path $env:TEMP ('wabuild-' + [guid]::NewGuid().ToString('N').Substring(0,8))
New-Item -ItemType Directory -Path $probeDir -Force | Out-Null
$probeFwd = ConvertTo-FwdPath $probeDir

# Compile *and link*: a header without its library passes a compile-only test
# and then fails at the very end of a long build.
function Test-Probe {
    param([string]$Compiler, [string]$Ext, [string]$Src, [string]$Flags)
    Set-Content -Path (Join-Path $probeDir "probe.$Ext") -Value $Src -Encoding ASCII
    return (Test-Msys "$Compiler '$probeFwd/probe.$Ext' -o '$probeFwd/probe.exe' $Flags")
}

# -- the toolchain.  "A gcc" is not enough: MSYS2's own /usr/bin/gcc targets
# x86_64-pc-msys, searches only /usr/include, and so reports every mingw
# library missing however many times pacman says it is installed.
# -dumpmachine tells them apart (mingw for gcc, windows-gnu for clang).
$cc = ''; $cxx = ''; $wrongCc = ''
if ($ccPkg -eq 'clang') { $cands = @(@('clang','clang++'), @('cc','c++')) }
else                    { $cands = @(@('gcc','g++'), @('cc','c++')) }
foreach ($pair in $cands) {
    if (Test-Msys "command -v $($pair[0])") {
        $triple = Get-Msys "$($pair[0]) -dumpmachine"
        if ($triple -match 'mingw|windows-gnu') { $cc = $pair[0]; $cxx = $pair[1]; break }
        if (-not $wrongCc) { $wrongCc = (Get-Msys "command -v $($pair[0])") + " ($triple)" }
    }
}
if ($cc) {
    Say "  ok   : C compiler ($cc, $(Get-Msys "$cc -dumpmachine"))"
} elseif ($wrongCc) {
    Say "  MISS : C compiler for $msysEnv"
    Say "         found $wrongCc -- MSYS2's own compiler, which cannot see"
    Say "         the $msysEnv libraries.  $pkgPrefix-$ccPkg is the one needed."
    Need "$pkgPrefix-$ccPkg"
} else {
    Say "  MISS : C compiler"
    Need "$pkgPrefix-$ccPkg"
}

# cmake must be the mingw one.  MSYS2 also ships /usr/bin/cmake, which builds
# for the MSYS runtime and cannot find the mingw SDL packages.
$cmakePath = Get-Msys 'command -v cmake'
if ($cmakePath -and $cmakePath -like "/$msysEnv/*") {
    Say "  ok   : cmake ($cmakePath)"
} elseif ($cmakePath) {
    Say "  MISS : cmake for $msysEnv (found $cmakePath, which is MSYS2's own)"
    Need "$pkgPrefix-cmake"
} else {
    Say "  MISS : cmake"
    Need "$pkgPrefix-cmake"
}
if (Test-Msys 'command -v ninja') { Say "  ok   : ninja" }
else { Say "  MISS : ninja"; Need "$pkgPrefix-ninja" }

if (-not $cc) {
    # Without a compiler every library probe would fail for that one reason,
    # which reads as six problems instead of one.
    Say "         (the libraries cannot be checked until the compiler is installed;"
    Say "          they are listed below for that reason alone)"
    foreach ($p in @('SDL2','SDL2_mixer','SDL2_net','pkgconf')) { Need "$pkgPrefix-$p" }
    foreach ($p in @('zlib','bzip2','libjpeg-turbo')) { NeedSoft "$pkgPrefix-$p" }
} else {
    # C++ -- quote-free source, as everywhere in this script.
    if (Test-Probe $cxx 'cpp' "#include <cstdio>`nint main(){ std::fflush(stdout); return 0; }" '') {
        Say "  ok   : C++ compiler ($cxx)"
    } else {
        Say "  MISS : C++ compiler ($cxx)"
        Need "$pkgPrefix-$ccPkg"
    }

    # SDL probes declare main with argc/argv: sdl2-config adds -Dmain=SDL_main
    # on Windows, and SDL_main.h declares it with that signature, so a
    # main(void) probe fails with "conflicting types for SDL_main" and reports
    # an installed SDL2 as missing.
    $sdl = '$(sdl2-config --cflags --libs 2>/dev/null || pkg-config --cflags --libs sdl2 2>/dev/null || echo -lSDL2)'
    $mainSig = 'int main(int argc, char **argv){ (void)argc; (void)argv;'
    $probes = @(
        @{ Name='SDL2';       Pkg='SDL2';       Hard=$true
           Src="#define SDL_MAIN_HANDLED`n#include <SDL.h>`n$mainSig SDL_Init(0); return 0; }"
           Flags=$sdl },
        @{ Name='SDL2_mixer'; Pkg='SDL2_mixer'; Hard=$true
           Src="#define SDL_MAIN_HANDLED`n#include <SDL.h>`n#include <SDL_mixer.h>`n$mainSig Mix_Init(0); return 0; }"
           Flags="$sdl -lSDL2_mixer" },
        @{ Name='SDL2_net';   Pkg='SDL2_net';   Hard=$true
           Src="#define SDL_MAIN_HANDLED`n#include <SDL.h>`n#include <SDL_net.h>`n$mainSig SDLNet_Init(); return 0; }"
           Flags="$sdl -lSDL2_net" },
        @{ Name='zlib    (recommended; bundled copy used otherwise)'; Pkg='zlib'; Hard=$false
           Src="#include <zlib.h>`nint main(void){ return (int)zlibVersion()[0]; }"
           Flags='-lz' },
        @{ Name='bzip2   (recommended; bundled copy used otherwise)'; Pkg='bzip2'; Hard=$false
           Src="#include <stdio.h>`n#include <bzlib.h>`nint main(void){ return (int)BZ2_bzlibVersion()[0]; }"
           Flags='-lbz2' },
        @{ Name='libjpeg (recommended; bundled copy used otherwise)'; Pkg='libjpeg-turbo'; Hard=$false
           Src="#include <stdio.h>`n#include <jpeglib.h>`nint main(void){ struct jpeg_error_mgr e; jpeg_std_error(&e); return 0; }"
           Flags='-ljpeg' }
    )
    foreach ($p in $probes) {
        if (Test-Probe $cc 'c' $p.Src $p.Flags) {
            Say ("  ok   : " + $p.Name)
        } else {
            Say ("  MISS : " + $p.Name)
            if ($p.Hard) { Need "$pkgPrefix-$($p.Pkg)" } else { NeedSoft "$pkgPrefix-$($p.Pkg)" }
        }
    }
    # CMake's FindPkgConfig is used for some lookups; cheap to have.
    if (-not (Test-Msys 'command -v pkg-config')) { NeedSoft "$pkgPrefix-pkgconf" }
}
Remove-Item -Recurse -Force $probeDir -ErrorAction SilentlyContinue

function Install-Packages {
    param([string[]]$List)
    $l = ($List | Select-Object -Unique) -join ' '
    Step "Installing"
    # Refresh the databases first: on a fresh MSYS2 they are older than the
    # packages being asked for, and pacman then says it cannot find them.
    Invoke-Msys -Command 'pacman -Sy --noconfirm' | Out-Null
    $rc = Invoke-Msys -Command "pacman -S --needed --noconfirm $l"
    if ($rc -ne 0) {
        Die "pacman failed (exit $rc).
       Try it by hand in an MSYS2 shell:  pacman -Syu   then   pacman -S --needed $l"
    }
    Say ""
    Say "Installed. Run build.bat again to build."
    exit 0
}

if ($missingPkgs.Count -gt 0) {
    # The recommended ones ride along: a machine being set up gets everything.
    $all = @($missingPkgs) + @($softPkgs) | Select-Object -Unique
    Say ""
    Say "Missing packages: $($all -join ' ')"
    Say ""
    Say "Install them with:"
    Say "    build.bat -InstallDeps"
    Say "or from an MSYS2 shell:"
    Say "    pacman -S --needed $($all -join ' ')"
    Say ""
    if ($wrongCc) {
        Say "The libraries are probably installed already: they are reported missing"
        Say "because the compiler that was found cannot see them.  Installing"
        Say "$pkgPrefix-$ccPkg should fix all of it at once."
        Say ""
    }
    Say "A freshly installed MSYS2 has none of these -- that is the normal"
    Say "first-run state, not a fault.  If pacman says it cannot find a package,"
    Say "update MSYS2 first (it may ask you to close and reopen the shell):"
    Say "    pacman -Syu"
    Say ""
    if ($InstallDeps) { Install-Packages $all }
    Say "Re-run with -InstallDeps to install them, then build."
    exit 1
}

if ($softPkgs.Count -gt 0) {
    Say ""
    Say "  Bundled copies will be built in place of: $($softPkgs -join ' ')"
    Say "  That works; the packages are just better maintained."
    if ($InstallDeps) { Install-Packages @($softPkgs) }
}

if ($Deps) {
    Say ""
    Say "All required dependencies present."
    exit 0
}
if ($InstallDeps) { Say "  nothing to install." }

# ---------------------------------------------------------------------------
# Configure
# ---------------------------------------------------------------------------
Step "Configuring"

# RelWithDebInfo (-O2 -g): a crash on an unattended cabinet then gives a
# backtrace with file and line.
if ($DebugBuild) { $buildType = 'Debug';          $configName = 'debug' }
else             { $buildType = 'RelWithDebInfo'; $configName = 'release' }
$buildDir = Join-Path $TopDir "build\windows-$configName"
$cache    = Join-Path $buildDir 'CMakeCache.txt'
$topFwd   = ConvertTo-FwdPath $TopDir
$buildFwd = ConvertTo-FwdPath $buildDir

function Get-CacheValue {
    param([string]$Name)
    if (-not (Test-Path $cache)) { return '' }
    $line = Select-String -Path $cache -Pattern "^$Name`:[A-Z]*=(.*)$" | Select-Object -First 1
    if ($line) { return $line.Matches[0].Groups[1].Value }
    return ''
}

# A cache is only reusable if it was made for *this* source tree.  CMake
# records absolute paths, so a tree that was moved, or a build directory that
# arrived from another machine through a synced folder, refuses to configure
# with an error that names neither cause.
if ((Test-Path $cache) -and -not $Reconfigure) {
    $cachedHome = Get-CacheValue 'CMAKE_HOME_DIRECTORY'
    if ($cachedHome -and ($cachedHome -ine $topFwd)) {
        Say "  the CMake cache was made for $cachedHome,"
        Say "  not this tree -- it was moved or synced here.  Reconfiguring."
        $Reconfigure = $true
    }
}
if ($Reconfigure -and (Test-Path $buildDir)) {
    Say "  discarding the old CMake cache"
    Remove-Item -Force -ErrorAction SilentlyContinue $cache
    Remove-Item -Recurse -Force -ErrorAction SilentlyContinue (Join-Path $buildDir 'CMakeFiles')
    $Clean = $false   # a fresh configure rebuilds everything anyway
}
New-Item -ItemType Directory -Path $buildDir -Force | Out-Null

if (Test-Path $cache) {
    # Never re-pass flags into an existing cache: it may have been tuned.
    Say "  using the existing cache in build\windows-$configName"
    Say "  (pass -Reconfigure to start over, or -Arch to change the CPU target)"
    $cfgCmd = "cmake -S '$topFwd' -B '$buildFwd'"
} else {
    Say "  build dir   : build\windows-$configName"
    Say "  generator   : Ninja"
    Say "  build type  : $buildType"
    $cfgCmd = "cmake -S '$topFwd' -B '$buildFwd' -G Ninja -DCMAKE_BUILD_TYPE=$buildType " +
              "'-DCMAKE_C_FLAGS=$archFlag' '-DCMAKE_CXX_FLAGS=$archFlag'"
}
$logFwd = "$buildFwd/configure.log"
$rc = Invoke-Msys -Command "$cfgCmd > '$logFwd' 2>&1" -Quiet
if ($rc -ne 0) {
    Get-Content (Join-Path $buildDir 'configure.log') | ForEach-Object { Write-Host $_ }
    Say ""
    Die "CMake could not configure the build -- its output is above (and in
       build\windows-$configName\configure.log).  If it names a missing
       package, run build.bat -Deps.  If it complains about the cache or the
       generator, run build.bat -Reconfigure."
}
Select-String -Path (Join-Path $buildDir 'configure.log') -Pattern '^-- Using (system|internal)' |
    ForEach-Object { Say ('  ' + ($_.Line -replace '^-- ','')) }

# ---------------------------------------------------------------------------
# Build
# ---------------------------------------------------------------------------
if ($Jobs -le 0) { $Jobs = [int]$env:NUMBER_OF_PROCESSORS; if ($Jobs -le 0) { $Jobs = 2 } }
Step "Building ($Jobs jobs)"
if ($Clean) {
    Say "  cleaning"
    Invoke-Msys -Command "cmake --build '$buildFwd' --target clean" -Quiet | Out-Null
}
$rc = Invoke-Msys -Command "cmake --build '$buildFwd' --parallel $Jobs"
if ($rc -ne 0) {
    Say ""
    Die "the build failed.  The compiler output above says why.
       If it mentions a missing header, run:  build.bat -Deps
       If the error makes no sense, try:      build.bat -Reconfigure -Clean"
}

$binary = Join-Path $buildDir "$binaryName.exe"
$pk3    = Join-Path $buildDir "$binaryName.pk3"
if (-not (Test-Path $binary)) { Die "the build reported success but $binary is missing." }
if (-not (Test-Path $pk3)) { Warn "$binaryName.pk3 was not produced beside the exe -- the game will not start without it." }

# ---------------------------------------------------------------------------
# Runtime DLLs
# ---------------------------------------------------------------------------
# Windows has no rpath: a MinGW exe finds its DLLs by name, beside itself and
# then on PATH.  Outside an MSYS2 shell neither contains the mingw bin
# directory, so the exe dies on a bare "SDL2.dll was not found" dialog.
#
# The list is not short and not stable -- SDL2_mixer pulls in a codec library
# for every music format and each of those pulls its own -- so it is derived,
# not hardcoded: walk the PE import tables with objdump, breadth-first, and
# keep only names that exist in the mingw bin directory.  Anything else is a
# Windows system DLL (KERNEL32, the api-ms-win-crt-* stubs) and must not be
# shipped.  Done in PowerShell, so no shell quoting is involved.
Step "Staging runtime DLLs"
$mingwBin = Join-Path $msysRoot "$msysEnv\bin"
$objdump  = Join-Path $mingwBin 'objdump.exe'
if (-not (Test-Path $objdump)) { $objdump = Join-Path $mingwBin 'llvm-objdump.exe' }

if (-not (Test-Path $objdump)) {
    Warn "objdump not found in $mingwBin, so the runtime DLLs could not be worked out.
         The exe will only run from an MSYS2 $msysEnv shell until they are copied
         beside it from $mingwBin."
} else {
    $found = @{}
    $queue = New-Object System.Collections.Queue
    Get-ChildItem -Path $buildDir -Filter '*.exe' | ForEach-Object { $queue.Enqueue($_.FullName) }
    while ($queue.Count -gt 0) {
        $cur = $queue.Dequeue()
        $prev = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
        $dump = & $objdump -p $cur 2>$null
        $ErrorActionPreference = $prev
        foreach ($line in $dump) {
            if ($line -match '^\s*DLL Name:\s*(\S+)') {
                $d = $Matches[1]
                $key = $d.ToLower()
                $src = Join-Path $mingwBin $d
                if (-not $found.ContainsKey($key) -and (Test-Path $src)) {
                    $found[$key] = $src
                    $queue.Enqueue($src)
                }
            }
        }
    }
    if ($found.Count -eq 0) {
        Warn "no mingw DLLs found in the exe's imports -- unusual, but if it complains
         about a missing DLL, copy it from $mingwBin."
    } else {
        $names = @()
        foreach ($src in $found.Values) {
            $dst = Join-Path $buildDir (Split-Path -Leaf $src)
            # Copy only when different, so a rebuild does not touch them.
            if (-not (Test-Path $dst) -or
                (Get-Item $dst).Length -ne (Get-Item $src).Length -or
                (Get-Item $dst).LastWriteTimeUtc -ne (Get-Item $src).LastWriteTimeUtc) {
                Copy-Item -Path $src -Destination $dst -Force
            }
            $names += (Split-Path -Leaf $src)
        }
        Say "  $($found.Count) DLLs beside the exe, from $mingwBin"
        Say ("  " + (($names | Sort-Object) -join ', '))
    }
}

# ---------------------------------------------------------------------------
# Game data
# ---------------------------------------------------------------------------
# "It built, now what?" is the most common first-run question.  Look where the
# engine looks (src/wl_iwad.cpp): the program directory, the config directory,
# and one level of folders inside the config directory (so a whole install can
# be dropped in as a folder).  Steam and GOG are found by the engine itself.
Step "Looking for game data"
$appData = Join-Path $env:APPDATA $productName
$dataDirs = @($buildDir, $appData, $TopDir)
if (Test-Path $appData) {
    # Same rule as LookForGameDataInSubfolders: name order, no hidden folders.
    $dataDirs += @(Get-ChildItem -Path $appData -Directory -ErrorAction SilentlyContinue |
                   Where-Object { -not $_.Name.StartsWith('.') } |
                   Sort-Object Name | ForEach-Object { $_.FullName })
}
$games = @{ 'wl6'='Wolfenstein 3D (full)'; 'wl1'='Wolfenstein 3D (shareware)'; 'wl3'='Wolfenstein 3D (episodes 1-3)';
            'sod'='Spear of Destiny'; 'sdm'='Spear of Destiny (demo)'; 'sd2'='Spear of Destiny mission pack';
            'sd3'='Spear of Destiny mission pack'; 'n3d'="Super 3-D Noah's Ark" }
$foundAny = $false
foreach ($d in $dataDirs) {
    if (-not (Test-Path $d)) { continue }
    Get-ChildItem -Path $d -Filter 'vswap.*' -File -ErrorAction SilentlyContinue | ForEach-Object {
        $ext = $_.Extension.TrimStart('.').ToLower()
        $g = $games[$ext]; if (-not $g) { $g = 'game data' }
        Say "  found $g (.$ext) in $d"
        $foundAny = $true
    }
}
if (-not $foundAny) {
    Say "  no game data found in the usual places."
    Say ""
    Say "  The engine needs the original data files (VSWAP, GAMEMAPS, MAPHEAD,"
    Say "  VGAGRAPH, VGAHEAD, VGADICT, AUDIOT, AUDIOHED -- e.g. VSWAP.WL6)."
    Say "  Copy them -- loose, or as a whole install folder under any name --"
    Say "  into the data folder, then run the game:"
    Say ""
    Say "      $appData\<any folder>\VSWAP.WL6 ..."
    Say ""
    Say "  Putting them beside the exe in $buildDir also works."
    Say ""
    Say "  Steam and GOG installs are found automatically.  The free shareware"
    Say "  episode (.WL1) works too."
}

# ---------------------------------------------------------------------------
# Done
# ---------------------------------------------------------------------------
Step "Done"
Say "  built: $binary"
Say ""
Say "  The exe needs the .pk3 and the DLLs beside it, so to install it"
Say "  elsewhere copy the whole build\windows-$configName folder's .exe, .pk3"
Say "  and .dll files together."
Say ""
Say "  $binaryName-console.exe is the same game with console output, for"
Say "  troubleshooting.  Useful options: --data wl6 (skip the game picker),"
Say "  --help (all options).  Settings live in $appData."

if ($Run) {
    Step "Running"
    Push-Location $buildDir
    try {
        $argList = @()
        if ($GameArgs) { $argList = $GameArgs -split '\s+' | Where-Object { $_ -ne '' } }
        & $binary @argList
    } finally { Pop-Location }
}
