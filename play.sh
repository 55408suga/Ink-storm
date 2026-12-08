#!/usr/bin/env bash
# First-time quickstart & launcher for INKSTORM (Linux / WSL2).
# Automatically bootstraps pinned raylib 6.2 (if missing), builds build/play/inkstorm
# using host GCC + GNU Make (no CMake/Ninja/Nix required), and launches the game.

set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
RAYLIB_REF="02566453880e06bec97f5b8160fa6fe1e98397ca"
RAYLIB_URL="https://codeload.github.com/raysan5/raylib/tar.gz/${RAYLIB_REF}"
RAYLIB_DIR="${RAYLIB_DIR:-$HOME/.local/opt/raylib-6.2}"
CC_BIN="${CC:-gcc}"

INSTALL_DEPS=0
BUILD_ONLY=0
DO_CLEAN=0
DO_REBUILD=0
GAME_ARGS=()
TMP_DIR=""

cleanup() {
    if [[ -n "$TMP_DIR" && -d "$TMP_DIR" ]]; then
        rm -rf "$TMP_DIR"
    fi
}
trap cleanup EXIT

usage() {
    cat <<'EOF'
Usage: ./play.sh [play.sh options] [--] [inkstorm options]

First-time quickstart and launcher for INKSTORM (Linux / WSL2).
On first run, automatically fetches and builds pinned raylib 6.2 into
$RAYLIB_DIR (default: $HOME/.local/opt/raylib-6.2), builds build/play/inkstorm,
and starts the game. Subsequent runs launch immediately.

play.sh options:
  --install-deps   Install missing system build/OpenGL/X11 packages (uses sudo)
  --build-only     Prepare raylib 6.2 and build without launching the game
  --rebuild        Clean build/play before building and launching
  --clean          Remove build/play and exit
  -h, --help       Show this help message

Any other arguments (e.g. --demo, --no-post, --showcase, --headless-smoke)
are forwarded directly to inkstorm.

Environment variables:
  RAYLIB_DIR       Path to raylib 6.2 install prefix (default: ~/.local/opt/raylib-6.2)
  CC               C compiler to use (default: gcc)
  GALLIUM_DRIVER   Overrides Mesa driver (auto-set to d3d12 on WSLg if unset)
EOF
}

log() {
    printf '[INKSTORM] %s\n' "$*"
}

die() {
    printf '[INKSTORM] ERROR: %s\n' "$*" >&2
    exit 1
}

cpu_jobs() {
    if command -v nproc >/dev/null 2>&1; then
        nproc
    elif command -v getconf >/dev/null 2>&1; then
        getconf _NPROCESSORS_ONLN 2>/dev/null || printf '2\n'
    else
        printf '2\n'
    fi
}

parse_args() {
    while [[ $# -gt 0 ]]; do
        case "$1" in
            -h|--help)
                usage
                exit 0
                ;;
            --install-deps)
                INSTALL_DEPS=1
                shift
                ;;
            --build-only)
                BUILD_ONLY=1
                shift
                ;;
            --clean)
                DO_CLEAN=1
                shift
                ;;
            --rebuild)
                DO_REBUILD=1
                shift
                ;;
            --)
                shift
                while [[ $# -gt 0 ]]; do
                    GAME_ARGS+=("$1")
                    shift
                done
                ;;
            *)
                GAME_ARGS+=("$1")
                shift
                ;;
        esac
    done
}

raylib_ready() {
    [[ -f "$RAYLIB_DIR/include/raylib.h" && -f "$RAYLIB_DIR/lib/libraylib.a" ]]
}

check_header() {
    local hdr="$1"
    printf '#include <%s>\nint inkstorm_hdr_probe(void);\n' "$hdr" \
        | "$CC_BIN" -fsyntax-only -x c - >/dev/null 2>&1
}

detect_pkg_hint() {
    if command -v apt-get >/dev/null 2>&1; then
        printf 'sudo apt-get update && sudo apt-get install -y build-essential curl libgl1-mesa-dev libx11-dev libxcursor-dev libxi-dev libxinerama-dev libxrandr-dev'
    elif command -v dnf >/dev/null 2>&1; then
        printf 'sudo dnf install -y gcc make curl tar mesa-libGL-devel libX11-devel libXcursor-devel libXi-devel libXinerama-devel libXrandr-devel'
    elif command -v pacman >/dev/null 2>&1; then
        printf 'sudo pacman -S --needed base-devel curl mesa libx11 libxcursor libxi libxinerama libxrandr'
    elif command -v zypper >/dev/null 2>&1; then
        printf 'sudo zypper install -y gcc make curl tar Mesa-libGL-devel libX11-devel libXcursor-devel libXi-devel libXinerama-devel libXrandr-devel'
    else
        printf 'Install GCC, GNU Make, curl/wget, tar, and OpenGL + X11 development headers (GL, X11, Xcursor, Xi, Xinerama, Xrandr).'
    fi
}

install_system_deps() {
    local sudo_prefix=()
    if [[ "$(id -u)" -ne 0 ]]; then
        if command -v sudo >/dev/null 2>&1; then
            sudo_prefix=(sudo)
        else
            die "Root privileges (or sudo) are required for --install-deps."
        fi
    fi

    if command -v apt-get >/dev/null 2>&1; then
        log "Installing build & OpenGL/X11 dependencies via apt-get..."
        "${sudo_prefix[@]}" apt-get update
        "${sudo_prefix[@]}" apt-get install -y \
            build-essential curl tar \
            libgl1-mesa-dev libx11-dev libxcursor-dev libxi-dev libxinerama-dev libxrandr-dev
    elif command -v dnf >/dev/null 2>&1; then
        log "Installing build & OpenGL/X11 dependencies via dnf..."
        "${sudo_prefix[@]}" dnf install -y \
            gcc make curl tar \
            mesa-libGL-devel libX11-devel libXcursor-devel libXi-devel libXinerama-devel libXrandr-devel
    elif command -v pacman >/dev/null 2>&1; then
        log "Installing build & OpenGL/X11 dependencies via pacman..."
        "${sudo_prefix[@]}" pacman -S --needed --noconfirm \
            base-devel curl tar mesa libx11 libxcursor libxi libxinerama libxrandr
    elif command -v zypper >/dev/null 2>&1; then
        log "Installing build & OpenGL/X11 dependencies via zypper..."
        "${sudo_prefix[@]}" zypper install -y \
            gcc make curl tar \
            Mesa-libGL-devel libX11-devel libXcursor-devel libXi-devel libXinerama-devel libXrandr-devel
    else
        die "Unsupported package manager. Please install GCC, Make, curl/wget, tar, and OpenGL/X11 dev libraries manually."
    fi
}

collect_missing_deps() {
    local need_raylib="$1"
    local missing=()

    if ! command -v "$CC_BIN" >/dev/null 2>&1; then
        missing+=("$CC_BIN")
    fi
    if ! command -v make >/dev/null 2>&1; then
        missing+=("make")
    fi
    if [[ "$need_raylib" -eq 1 ]]; then
        if ! command -v tar >/dev/null 2>&1; then
            missing+=("tar")
        fi
        if ! command -v curl >/dev/null 2>&1 && ! command -v wget >/dev/null 2>&1; then
            missing+=("curl (or wget)")
        fi
    fi

    if command -v "$CC_BIN" >/dev/null 2>&1; then
        local hdrs=("GL/gl.h" "X11/Xlib.h")
        if [[ "$need_raylib" -eq 1 ]]; then
            hdrs+=(
                "X11/Xcursor/Xcursor.h"
                "X11/extensions/Xrandr.h"
                "X11/extensions/Xinerama.h"
                "X11/extensions/XInput2.h"
            )
        fi
        local h
        for h in "${hdrs[@]}"; do
            if ! check_header "$h"; then
                missing+=("header:<$h>")
            fi
        done
    fi

    if [[ "${#missing[@]}" -gt 0 ]]; then
        printf '%s\n' "${missing[*]}"
        return 1
    fi
    return 0
}

bootstrap_raylib() {
    local jobs="$1"
    log "raylib 6.2 not found at '$RAYLIB_DIR' — downloading and building once (no CMake/Nix needed)..."

    TMP_DIR="$(mktemp -d)"
    local archive="$TMP_DIR/raylib.tar.gz"
    local src_dir="$TMP_DIR/src"
    local stage_lib="$TMP_DIR/stage/lib"
    mkdir -p "$src_dir" "$stage_lib"

    if command -v curl >/dev/null 2>&1; then
        curl --fail --show-error --silent --location --retry 3 "$RAYLIB_URL" --output "$archive"
    else
        wget -q -O "$archive" "$RAYLIB_URL"
    fi

    tar -xzf "$archive" -C "$src_dir" --strip-components=1

    make -C "$src_dir/src" -j"$jobs" \
        CC="$CC_BIN" \
        PLATFORM=PLATFORM_DESKTOP \
        RAYLIB_LIBTYPE=STATIC \
        GRAPHICS=GRAPHICS_API_OPENGL_33 \
        GLFW_LINUX_ENABLE_WAYLAND=FALSE \
        GLFW_LINUX_ENABLE_X11=TRUE \
        RAYLIB_RELEASE_PATH="$stage_lib"

    mkdir -p "$RAYLIB_DIR/include" "$RAYLIB_DIR/lib"
    cp "$src_dir/src/raylib.h" "$src_dir/src/rlgl.h" "$src_dir/src/raymath.h" "$RAYLIB_DIR/include/"
    cp "$stage_lib/libraylib.a" "$RAYLIB_DIR/lib/.libraylib.a.tmp.$$"
    mv -f "$RAYLIB_DIR/lib/.libraylib.a.tmp.$$" "$RAYLIB_DIR/lib/libraylib.a"

    rm -rf "$TMP_DIR"
    TMP_DIR=""
    log "Installed raylib 6.2 into '$RAYLIB_DIR'."
}

main() {
    parse_args "$@"

    if [[ "$(uname -s)" != "Linux" ]]; then
        die "INKSTORM currently supports Linux / WSL2 (detected: $(uname -s))."
    fi

    if [[ "$DO_CLEAN" -eq 1 ]]; then
        log "Cleaning build/play..."
        rm -rf "$ROOT/build/play"
        exit 0
    fi

    if [[ "$DO_REBUILD" -eq 1 ]]; then
        log "Cleaning build/play for full rebuild..."
        rm -rf "$ROOT/build/play"
    fi

    local need_raylib=0
    if ! raylib_ready; then
        need_raylib=1
    fi

    local missing_msg=""
    if ! missing_msg="$(collect_missing_deps "$need_raylib")"; then
        if [[ "$INSTALL_DEPS" -eq 1 ]]; then
            install_system_deps
            if ! missing_msg="$(collect_missing_deps "$need_raylib")"; then
                die "Dependencies are still missing after installation: $missing_msg"
            fi
        else
            printf '[INKSTORM] Missing required build dependencies: %s\n' "$missing_msg" >&2
            printf '\nInstall them with:\n  %s\n' "$(detect_pkg_hint)" >&2
            printf '\nOr let this script install them automatically and launch:\n  ./play.sh --install-deps\n' >&2
            exit 1
        fi
    fi

    local jobs
    jobs="$(cpu_jobs)"

    if [[ "$need_raylib" -eq 1 ]]; then
        bootstrap_raylib "$jobs"
    fi

    log "Building INKSTORM (build/play/inkstorm)..."
    make -C "$ROOT" -f tools/dist.mk -j"$jobs" \
        CC="$CC_BIN" \
        BUILD_DIR=build/play \
        TARGET=build/play/inkstorm \
        RAYLIB_DIR="$RAYLIB_DIR"
    ln -sfn "$ROOT/assets" "$ROOT/build/play/assets"

    if [[ "$BUILD_ONLY" -eq 1 ]]; then
        log "Build complete: $ROOT/build/play/inkstorm"
        log "Run './play.sh' to play."
        exit 0
    fi

    if [[ -e /dev/dxg && -z "${GALLIUM_DRIVER:-}" ]]; then
        export GALLIUM_DRIVER=d3d12
    fi

    log "Launching INKSTORM..."
    exec "$ROOT/build/play/inkstorm" ${GAME_ARGS[@]+"${GAME_ARGS[@]}"}
}

main "$@"
