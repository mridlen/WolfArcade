#!/bin/sh
#
# WolfArcade -- one-command build for Unix-like systems.
#
# Detects the OS, the distribution family and the CPU, checks that everything
# needed to compile is present, configures CMake for this machine, builds, and
# then tells you whether it can find Wolfenstein 3D game data to run with.  If
# something is missing it says which package to install and stops, rather than
# failing halfway through a compile with a header error.
#
#   ./tools/build.sh                 detect, check, build
#   ./tools/build.sh --deps          only say what is needed and how to get it
#   ./tools/build.sh --install-deps  run the install command (asks for sudo)
#   ./tools/build.sh --reconfigure   throw away the CMake cache and configure again
#   ./tools/build.sh --clean         clean first
#   ./tools/build.sh --debug         debug build, into build/<os>-debug
#   ./tools/build.sh --jobs N        parallel compile jobs (default: all cores)
#   ./tools/build.sh --arch FLAG     override the -march flag ('none' for no flag)
#                                    e.g. --arch '-march=x86-64 -mtune=generic'
#                                    for a binary that will run on another PC
#   ./tools/build.sh --run [ARGS]    after building, start the game; anything
#                                    after --run is passed to it (--data wl6 ...)
#
# The binary lands in build/<os>-release/ (or -debug) next to its .pk3, which it
# must sit beside.  Each platform gets its own build directory, so a tree shared
# between machines through a synced folder never mixes Linux and Windows objects.
#
# Written for /bin/sh: it has to run on a machine that may not have bash.
# tools/build.ps1 (via build.bat) is the Windows equivalent.

set -eu

# --------------------------------------------------------------------------
# Where we are.  The script may be invoked from anywhere.
# --------------------------------------------------------------------------
script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
top_dir=$(CDPATH= cd -- "$script_dir/.." && pwd)

[ -f "$top_dir/CMakeLists.txt" ] && [ -f "$top_dir/src/versiondefs.cmake" ] || {
    echo "error: $top_dir does not look like a WolfArcade checkout" >&2
    echo "       (no CMakeLists.txt / src/versiondefs.cmake).  Run tools/build.sh" >&2
    echo "       from inside the source tree." >&2
    exit 1
}

# --------------------------------------------------------------------------
# Options
# --------------------------------------------------------------------------
do_deps_only=0
do_install_deps=0
do_reconfigure=0
do_clean=0
do_debug=0
do_run=0
jobs=""
arch_override=""      # set by --arch; empty means "detect from this CPU"
arch_given=0

while [ $# -gt 0 ]; do
    case "$1" in
      --deps)          do_deps_only=1 ;;
      --install-deps)  do_install_deps=1 ;;
      --reconfigure)   do_reconfigure=1 ;;
      --clean)         do_clean=1 ;;
      --debug)         do_debug=1 ;;
      --jobs)          shift; jobs="${1:-}" ;;
      --jobs=*)        jobs="${1#--jobs=}" ;;
      --arch)          shift; arch_override="${1:-}"; arch_given=1; do_reconfigure=1 ;;
      --arch=*)        arch_override="${1#--arch=}"; arch_given=1; do_reconfigure=1 ;;
      # Everything after --run belongs to the game, not to this script.
      --run)           do_run=1; shift; break ;;
      # Print the comment block at the top of this file, stopping at the first
      # line that is not a comment, so the help never goes stale.
      -h|--help)       awk 'NR>1 { if (!/^#/) exit; sub(/^# ?/, ""); print }' "$0"; exit 0 ;;
      *) echo "error: unknown option '$1' (try --help)" >&2; exit 1 ;;
    esac
    shift
done

case "$jobs" in
  ''|*[!0-9]*) [ -z "$jobs" ] || { echo "error: --jobs needs a number, got '$jobs'" >&2; exit 1; } ;;
esac

say()  { printf '%s\n' "$*"; }
step() { printf '\n== %s\n' "$*"; }
warn() { printf 'warning: %s\n' "$*" >&2; }
die()  { printf 'error: %s\n' "$*" >&2; exit 1; }
have_cmd() { command -v "$1" >/dev/null 2>&1; }

# The binary is named after PRODUCT_NAME in src/versiondefs.cmake (lowercased).
# Read it rather than hardcode it, so renaming the product does not break this.
product_name=$(sed -n 's/^set(PRODUCT_NAME "\(.*\)")$/\1/p' "$top_dir/src/versiondefs.cmake" | head -n 1)
[ -n "$product_name" ] || product_name=WolfArcade
binary_name=$(printf '%s' "$product_name" | tr '[:upper:]' '[:lower:]')

# --------------------------------------------------------------------------
# Detect the machine
# --------------------------------------------------------------------------
step "Detecting this machine"

uname_s=$(uname -s)
uname_m=$(uname -m)

os_family=""       # linux | macos | freebsd
distro_family=""   # debian | fedora | arch | suse | unknown  (linux only)
distro_pretty=""

case "$uname_s" in
  Linux)   os_family=linux ;;
  Darwin)  os_family=macos ;;
  FreeBSD) os_family=freebsd ;;
  MINGW*|MSYS*|CYGWIN*)
      die "this is an MSYS2/Cygwin shell on Windows.
       Use build.bat (or tools/build.ps1) from Windows instead -- it finds
       MSYS2 itself, checks the right toolchain and copies the runtime DLLs." ;;
  *) die "unsupported system '$uname_s'.  This script covers Linux, macOS and
       FreeBSD.  Elsewhere, configure by hand:
           cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build" ;;
esac

if [ "$os_family" = linux ]; then
    if [ -r /etc/os-release ]; then
        # shellcheck disable=SC1091
        . /etc/os-release
        distro_pretty="${PRETTY_NAME:-${NAME:-Linux}}"
        # ID_LIKE is what makes derivatives work: Mint says debian, Manjaro
        # says arch, Rocky says rhel/fedora.  Check ID first, then ID_LIKE.
        for id in ${ID:-} ${ID_LIKE:-}; do
            case "$id" in
              debian|ubuntu|raspbian)       distro_family=debian; break ;;
              fedora|rhel|centos)           distro_family=fedora; break ;;
              arch|archlinux)               distro_family=arch;   break ;;
              opensuse*|suse|sles)          distro_family=suse;   break ;;
            esac
        done
        [ -n "$distro_family" ] || distro_family=unknown
    else
        distro_pretty="Linux (no /etc/os-release)"
        distro_family=unknown
    fi
fi

# CPU.  -march=native lets the compiler use everything this CPU has, but it
# does not exist on every target, so it is chosen per architecture.
arch_flag="-march=native"
arch_note=""
arch_src=""
case "$uname_m" in
  x86_64|amd64)          arch_desc="64-bit x86" ;;
  i386|i486|i586|i686)   arch_desc="32-bit x86" ;;
  aarch64|arm64)         arch_desc="64-bit ARM" ;;
  armv7*|armv6*)         arch_desc="32-bit ARM" ;;
  ppc64le|ppc64|ppc)     arch_desc="PowerPC"
                         # GCC uses -mcpu for PowerPC, not -march.
                         arch_flag="-mcpu=native" ;;
  riscv64)               arch_desc="64-bit RISC-V" ;;
  *)                     arch_desc="$uname_m"
                         arch_flag=""
                         arch_note="unrecognised CPU: building without a -march flag" ;;
esac

# Apple clang does not accept -march=native on Apple silicon.
if [ "$os_family" = macos ] && [ "$uname_m" = arm64 ]; then
    arch_flag=""; arch_note="Apple silicon: building without a -march flag"
fi

# --arch overrides all of the above.  -march=native is right for a machine
# building for itself and wrong for one building for somebody else: it bakes
# in whatever the *builder's* CPU supports, and the binary then dies with
# "Illegal instruction" on an older cabinet PC.  A binary that will be copied
# elsewhere should name a baseline:  --arch '-march=x86-64 -mtune=generic'
# --arch implies --reconfigure, or the cached flags would silently win.
if [ "$arch_given" = 1 ]; then
    case "$arch_override" in
      none|NONE|'') arch_flag="" ;;
      *)            arch_flag="$arch_override" ;;
    esac
    arch_note=""
    arch_src=" (from --arch)"
fi

say "  system      : ${distro_pretty:-$uname_s}"
say "  cpu         : $uname_m ($arch_desc)"
say "  arch flag   : ${arch_flag:-none}${arch_src}"
[ -z "$arch_note" ] || warn "$arch_note"

# --------------------------------------------------------------------------
# What the build needs, and how to ask for it
# --------------------------------------------------------------------------
#
# Required: CMake, a C *and* C++ compiler, ninja or make, and SDL2 with
# SDL2_mixer and SDL2_net.  The source tree has git submodules for the SDL
# libraries (deps/SDL*), but their URLs are relative to upstream ECWolf's
# server, so in this repository they are empty and the system libraries are
# the only option.
#
# Recommended: zlib, bzip2 and libjpeg.  CMake falls back to copies vendored
# in deps/ when they are absent, so a miss here is a warning, not a stop.
#
# Everything is *probed* by compiling and linking, not looked up in the package
# database.  Package names drift: on Fedora this build is satisfied by
# sdl2-compat-devel and zlib-ng-compat-devel, neither of which is called
# SDL2-devel or zlib-devel.  The package lists are hints printed on a miss.

pkg_refresh=""
case "$distro_family" in
  debian) pkg_refresh="sudo apt-get update"
          pkg_install="sudo apt-get install -y"
          pkg_list="build-essential cmake ninja-build pkg-config libsdl2-dev libsdl2-mixer-dev libsdl2-net-dev zlib1g-dev libbz2-dev libjpeg-dev" ;;
  fedora) pkg_install="sudo dnf install -y"
          pkg_list="gcc gcc-c++ make cmake ninja-build pkgconf-pkg-config SDL2-devel SDL2_mixer-devel SDL2_net-devel zlib-devel bzip2-devel libjpeg-turbo-devel" ;;
  arch)   pkg_install="sudo pacman -S --needed"
          pkg_list="base-devel cmake ninja pkgconf sdl2 sdl2_mixer sdl2_net zlib bzip2 libjpeg-turbo" ;;
  suse)   pkg_install="sudo zypper install -y"
          pkg_list="gcc gcc-c++ make cmake ninja pkg-config libSDL2-devel libSDL2_mixer-devel libSDL2_net-devel zlib-devel libbz2-devel libjpeg8-devel" ;;
  *)      pkg_install=""
          pkg_list="" ;;
esac
if [ "$os_family" = macos ]; then
    pkg_install="brew install"
    pkg_list="cmake ninja pkg-config sdl2 sdl2_mixer sdl2_net jpeg-turbo"
elif [ "$os_family" = freebsd ]; then
    pkg_install="sudo pkg install -y"
    pkg_list="cmake ninja pkgconf sdl2 sdl2_mixer sdl2_net jpeg-turbo"
fi

# --------------------------------------------------------------------------
# Probe
# --------------------------------------------------------------------------
step "Checking what is installed"

CC="${CC:-cc}";   have_cmd "$CC"  || CC=gcc
CXX="${CXX:-c++}"; have_cmd "$CXX" || CXX=g++
missing=""
soft_missing=""
need()      { missing="$missing $1"; }
need_soft() { soft_missing="$soft_missing $1"; }

probe_tmp=$(mktemp -d 2>/dev/null || { mkdir -p "/tmp/wabuild.$$" && echo "/tmp/wabuild.$$"; })
trap 'rm -rf "$probe_tmp"' EXIT INT TERM

# Compile *and link* a tiny program.  Compiling alone passes with the header
# present and the library absent -- exactly the case that otherwise fails at
# the very end of a long build.  $1 = label, $2 = compiler, $3 = file
# extension, $4 = source, $5 = flags.
probe_link() {
    printf '%s\n' "$4" > "$probe_tmp/probe.$3"
    # shellcheck disable=SC2086
    if "$2" "$probe_tmp/probe.$3" -o "$probe_tmp/probe" $5 >"$probe_tmp/err" 2>&1; then
        say "  ok   : $1"; return 0
    fi
    say "  MISS : $1"; return 1
}

# -- tools --
if have_cmd cmake; then
    cmake_ver=$(cmake --version 2>/dev/null | sed -n 's/^cmake version \([0-9][0-9.]*\).*/\1/p')
    say "  ok   : cmake ${cmake_ver:-(version unknown)}"
    case "$cmake_ver" in
      2.*|3.[0-5]|3.[0-5].*) say "         CMake 3.6 or newer is required"; need "cmake>=3.6" ;;
    esac
else
    say "  MISS : cmake"; need "cmake"
fi

generator=""
if have_cmd ninja; then
    generator="Ninja"; say "  ok   : ninja"
elif have_cmd ninja-build; then
    generator="Ninja"; say "  ok   : ninja (as ninja-build)"
elif have_cmd make || have_cmd gmake; then
    generator="Unix Makefiles"; say "  ok   : make (ninja not found -- fine, just slower to start)"
else
    say "  MISS : ninja or make"; need "ninja"
fi

have_cc=0; have_cxx=0
if have_cmd "$CC" && probe_link "C compiler ($CC)" "$CC" c 'int main(void){return 0;}' ""; then
    have_cc=1
else
    [ -n "$(command -v "$CC" 2>/dev/null)" ] || say "  MISS : C compiler"
    need "C compiler"
fi
# A C++ compiler is the classic trap on a fresh install: gcc is there, g++ is a
# separate package (gcc-c++ on Fedora/SUSE), and CMake's error for it is opaque.
if have_cmd "$CXX" && probe_link "C++ compiler ($CXX)" "$CXX" cpp '#include <cstdio>
int main(){ std::puts(""); return 0; }' ""; then
    have_cxx=1
else
    [ -n "$(command -v "$CXX" 2>/dev/null)" ] || say "  MISS : C++ compiler"
    need "C++ compiler"
fi

if [ "$have_cc" = 0 ]; then
    say "         (libraries cannot be checked until a C compiler is installed)"
    need "SDL2 SDL2_mixer SDL2_net"
else
    # SDL2 flags: sdl2-config, then pkg-config, then a bare guess.
    sdl_flags=""
    if have_cmd sdl2-config; then
        sdl_flags="$(sdl2-config --cflags --libs 2>/dev/null || true)"
    elif have_cmd pkg-config && pkg-config --exists sdl2 2>/dev/null; then
        sdl_flags="$(pkg-config --cflags --libs sdl2)"
    fi
    [ -n "$sdl_flags" ] || sdl_flags="-I/usr/include/SDL2 -I/usr/local/include/SDL2 -I/opt/homebrew/include/SDL2 -lSDL2"

    # argc/argv rather than (void): SDL may #define main SDL_main and declare
    # it with that signature.
    probe_link "SDL2" "$CC" c '#include <SDL.h>
int main(int argc, char **argv){ (void)argc; (void)argv; SDL_Init(0); return 0; }' \
        "$sdl_flags" || need "SDL2"
    probe_link "SDL2_mixer" "$CC" c '#include <SDL.h>
#include <SDL_mixer.h>
int main(int argc, char **argv){ (void)argc; (void)argv; Mix_Init(0); return 0; }' \
        "$sdl_flags -lSDL2_mixer" || need "SDL2_mixer"
    probe_link "SDL2_net" "$CC" c '#include <SDL.h>
#include <SDL_net.h>
int main(int argc, char **argv){ (void)argc; (void)argv; SDLNet_Init(); return 0; }' \
        "$sdl_flags -lSDL2_net" || need "SDL2_net"

    # Recommended, with vendored fallbacks.
    probe_link "zlib    (recommended; bundled copy used otherwise)" "$CC" c '#include <zlib.h>
int main(void){ return (int)zlibVersion()[0]; }' "-lz" || need_soft "zlib"
    probe_link "bzip2   (recommended; bundled copy used otherwise)" "$CC" c '#include <stdio.h>
#include <bzlib.h>
int main(void){ return (int)BZ2_bzlibVersion()[0]; }' "-lbz2" || need_soft "bzip2"
    probe_link "libjpeg (recommended; bundled copy used otherwise)" "$CC" c '#include <stdio.h>
#include <jpeglib.h>
int main(void){ struct jpeg_error_mgr e; jpeg_std_error(&e); return 0; }' "-ljpeg" || need_soft "libjpeg"
fi

# GTK3 is picked up automatically for a graphical game-data picker.  Purely
# informational: without it the picker is a console prompt, and a cabinet
# starts with --data <ext> so it never shows a picker at all.
if [ "$os_family" != macos ]; then
    if have_cmd pkg-config && pkg-config --exists gtk+-3.0 2>/dev/null; then
        say "  info : GTK3 found -- the game-data picker will be a GTK dialog"
    else
        say "  info : no GTK3 -- the game-data picker will be a console prompt"
    fi
fi

print_install_hint() {
    if [ -n "$pkg_list" ]; then
        say "Install with:"
        [ -z "$pkg_refresh" ] || say "    $pkg_refresh"
        say "    $pkg_install $pkg_list"
        if [ "$distro_family" = fedora ]; then
            say ""
            say "(Fedora satisfies SDL2-devel with sdl2-compat-devel and zlib-devel with"
            say " zlib-ng-compat-devel -- dnf resolves those names for you.)"
        fi
    else
        say "This script does not know the package names for this system.  You need:"
        say "CMake 3.6+, a C and C++ compiler, ninja or make, and the *development*"
        say "packages for SDL2, SDL2_mixer and SDL2_net (plus, ideally, zlib, bzip2"
        say "and libjpeg)."
    fi
}

run_install() {
    step "Installing dependencies"
    if [ -n "$pkg_refresh" ]; then
        say "  refreshing the package index"
        # A stale apt index asks the mirror for superseded .debs and 404s.
        # shellcheck disable=SC2086
        $pkg_refresh || warn "could not refresh the package index; the install may 404"
    fi
    # shellcheck disable=SC2086
    $pkg_install $pkg_list || die "the install command failed (see above)."
    say ""
    say "Dependencies installed.  Run the script again to build."
    exit 0
}

if [ -n "$missing" ]; then
    say ""
    say "Missing:$missing"
    [ -z "$soft_missing" ] || say "Recommended, also missing:$soft_missing"
    say ""
    print_install_hint
    say ""
    if [ "$do_install_deps" = 1 ] && [ -n "$pkg_list" ]; then
        run_install
    fi
    say "Re-run with --install-deps to install them, then build."
    exit 1
fi

if [ -n "$soft_missing" ]; then
    say ""
    say "  The bundled copies of$soft_missing will be built instead.  That works;"
    say "  the system packages are just better maintained."
    if [ "$do_install_deps" = 1 ] && [ -n "$pkg_list" ]; then
        run_install
    fi
fi

if [ "$do_deps_only" = 1 ]; then
    say ""
    say "All required dependencies present."
    [ -z "$soft_missing" ] || { say ""; print_install_hint; }
    exit 0
fi
[ "$do_install_deps" = 0 ] || say "  nothing to install."

# --------------------------------------------------------------------------
# Configure
# --------------------------------------------------------------------------
step "Configuring"

build_type=RelWithDebInfo      # -O2 -g: a crash on an unattended cabinet
config_name=release            # gives a backtrace with file and line.
if [ "$do_debug" = 1 ]; then
    build_type=Debug
    config_name=debug
fi
build_dir="$top_dir/build/$os_family-$config_name"
cache="$build_dir/CMakeCache.txt"

cache_get() { sed -n "s/^$1:[A-Z]*=//p" "$cache" 2>/dev/null | head -n 1; }

# A cache is only reusable if it was made for *this* source tree.  CMake
# records absolute paths, so a tree that was moved, or a build directory that
# arrived from another machine through a synced folder, refuses to configure
# with an error that names neither cause.
if [ -f "$cache" ] && [ "$do_reconfigure" = 0 ]; then
    cached_home=$(cache_get CMAKE_HOME_DIRECTORY)
    if [ -n "$cached_home" ] && [ "$cached_home" != "$top_dir" ]; then
        say "  the CMake cache was made for $cached_home,"
        say "  not this tree -- it was moved or synced here.  Reconfiguring."
        do_reconfigure=1
    fi
    cached_gen=$(cache_get CMAKE_GENERATOR)
    [ -z "$cached_gen" ] || generator="$cached_gen"
fi

if [ "$do_reconfigure" = 1 ] && [ -d "$build_dir" ]; then
    say "  discarding the old CMake cache"
    rm -rf "$build_dir/CMakeCache.txt" "$build_dir/CMakeFiles"
    do_clean=0     # a fresh configure rebuilds everything anyway
fi

mkdir -p "$build_dir"
if [ -f "$cache" ]; then
    # Never re-pass flags into an existing cache: someone may have tuned it
    # with ccmake.  --reconfigure is the way to start over.
    say "  using the existing cache in build/$os_family-$config_name"
    say "  (pass --reconfigure to start over, or --arch to change the CPU target)"
    cmake_args=""
else
    say "  build dir   : build/$os_family-$config_name"
    say "  generator   : $generator"
    say "  build type  : $build_type"
    cmake_args="new"
fi

# ("$@" still holds the arguments for --run, so no `set --` here.)
run_cmake_configure() {
    if [ -n "$cmake_args" ]; then
        cmake -S "$top_dir" -B "$build_dir" -G "$generator" \
              -DCMAKE_BUILD_TYPE="$build_type" \
              -DCMAKE_C_FLAGS="$arch_flag" -DCMAKE_CXX_FLAGS="$arch_flag"
    else
        cmake -S "$top_dir" -B "$build_dir"
    fi
}
if ! run_cmake_configure >"$build_dir/configure.log" 2>&1; then
    cat "$build_dir/configure.log"
    say ""
    die "CMake could not configure the build -- its output is above (and in
       build/$os_family-$config_name/configure.log).  If it names a missing
       package, run this script with --deps.  If it complains about the cache
       or the generator, run it with --reconfigure."
fi
# Show the lines that matter: which copy of each library is in use.
grep -E '^-- Using (system|internal)|^-- Found gtk|GTK' "$build_dir/configure.log" \
    | sed 's/^-- /  /' || true

# --------------------------------------------------------------------------
# Build
# --------------------------------------------------------------------------
if [ -z "$jobs" ]; then
    jobs=$( (nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2) )
fi

step "Building ($jobs jobs)"
if [ "$do_clean" = 1 ]; then
    say "  cleaning"
    cmake --build "$build_dir" --target clean >/dev/null 2>&1 || true
fi
if ! cmake --build "$build_dir" --parallel "$jobs"; then
    say ""
    die "the build failed.  The compiler output above says why.
       If it mentions a missing header, run:  tools/build.sh --deps
       If the error makes no sense, try:      tools/build.sh --reconfigure --clean"
fi

binary="$build_dir/$binary_name"
pk3="$build_dir/$binary_name.pk3"
[ -x "$binary" ] || die "the build reported success but $binary is missing."
[ -f "$pk3" ]    || warn "$binary_name.pk3 was not produced beside the binary -- the game will not start without it."

# --------------------------------------------------------------------------
# Game data
#
# The engine is useless without the original data files, and the most common
# first-run failure is "it built, now what?".  Look where the engine itself
# looks (src/wl_iwad.cpp): the current directory, the program directory, the
# config and data directories, one level of folders inside the data directory
# (so a whole install can be dropped in as a folder), and the system-wide game
# directories.  Steam and GOG installs are found by the engine on its own and
# are not checked.
# --------------------------------------------------------------------------
step "Looking for game data"

xdg_config="${XDG_CONFIG_HOME:-$HOME/.config}"
xdg_data="${XDG_DATA_HOME:-$HOME/.local/share}"
if [ "$os_family" = macos ]; then
    docs_dir="$HOME/Documents/$product_name"
    data_dirs="$build_dir|$HOME/Library/Application Support/$product_name|$docs_dir|$top_dir"
else
    docs_dir="$xdg_data/$binary_name"
    data_dirs="$build_dir|$xdg_config/$binary_name|$docs_dir|/usr/share/games/wolf3d|/usr/local/share/games/wolf3d|$top_dir"
fi
# Folders inside the data directory, as the engine searches them
# (LookForGameDataInSubfolders in src/wl_iwad.cpp).  The glob skips hidden
# folders, as the engine does; the save folder is skipped too.
if [ -d "$docs_dir" ]; then
    for sub in "$docs_dir"/*/; do
        [ -d "$sub" ] || continue
        sub=${sub%/}
        case "${sub##*/}" in savegames|Savegames) continue ;; esac
        data_dirs="$data_dirs|$sub"
    done
fi

found_any=0
old_ifs=$IFS; IFS='|'
for d in $data_dirs; do
    IFS=$old_ifs
    [ -d "$d" ] || continue
    # VSWAP.<ext> is present in every data set; the extension names the game.
    exts=$(find "$d" -maxdepth 1 -type f -iname 'vswap.*' 2>/dev/null \
           | sed 's/.*\.//' | tr '[:upper:]' '[:lower:]' | sort -u | tr '\n' ' ')
    if [ -n "$exts" ]; then
        found_any=1
        for e in $exts; do
            case "$e" in
              wl6) g="Wolfenstein 3D (full)" ;;
              wl1) g="Wolfenstein 3D (shareware)" ;;
              wl3) g="Wolfenstein 3D (episodes 1-3)" ;;
              sod) g="Spear of Destiny" ;;
              sdm) g="Spear of Destiny (demo)" ;;
              sd2|sd3) g="Spear of Destiny mission pack" ;;
              n3d) g="Super 3-D Noah's Ark" ;;
              *)   g="game data" ;;
            esac
            say "  found $g (.$e) in $d"
        done
    fi
    IFS='|'
done
IFS=$old_ifs

if [ "$found_any" = 0 ]; then
    say "  no game data found in the usual places."
    say ""
    say "  The engine needs the original data files (VSWAP, GAMEMAPS, MAPHEAD,"
    say "  VGAGRAPH, VGAHEAD, VGADICT, AUDIOT, AUDIOHED -- e.g. VSWAP.WL6).  Copy"
    say "  them -- loose, or as a whole install folder under any name -- into the"
    say "  data directory, then run the game:"
    say ""
    say "      $docs_dir/<any folder>/VSWAP.WL6 ..."
    say ""
    say "  Putting them beside the binary in $build_dir also works."
    say ""
    say "  Steam and GOG installs are found automatically.  The free shareware"
    say "  episode (.WL1) works too."
fi

# --------------------------------------------------------------------------
# Done
# --------------------------------------------------------------------------
step "Done"
say "  built: $binary"
say ""
say "  Run it from its own directory (the .pk3 must sit beside it):"
say ""
say "      cd \"$build_dir\" && ./$binary_name"
say ""
say "  Useful options: --data wl6 (skip the game picker), --help (all options)."
if [ "$os_family" = macos ]; then
    say "  Settings live in ~/Library/Preferences/$product_name."
else
    say "  Settings live in $xdg_config/$binary_name, saves in $xdg_data/$binary_name."
fi

if [ "$do_run" = 1 ]; then
    step "Running"
    rm -rf "$probe_tmp"     # exec skips the EXIT trap
    cd "$build_dir"
    exec "./$binary_name" "$@"
fi
