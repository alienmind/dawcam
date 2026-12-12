#!/bin/sh
# DAWCam installer for Linux, and the script fallback on macOS.
#
# Copies the plugin bundles found next to this script (or in --source) into the plugin
# folders, asks whether to also install the Standalone app, and writes a manifest so
# --uninstall removes exactly what was installed.
#
# Linux: there is no native Linux build of DAWCam yet. This script expects the bundle that
# JUCE makes on Linux: DawCam.vst3/Contents/x86_64-linux/DawCam.so.
# macOS: AAX is EXPERIMENTAL, never run in Pro Tools and not PACE-signed.

set -eu

NAME=DAWCam
ME=$(basename "$0")
HERE=$(cd "$(dirname "$0")" && pwd)
OS=$(uname -s)

usage() {
    cat <<EOF
Usage: $ME [options]

  --user              install for this user only (default when not root)
  --system            install for all users (uses sudo when not root)
  --source DIR        folder holding DawCam.vst3 etc. (default: next to this script,
                      then build/DawCam_artefacts/Release of the repo)
  --vst3-dir DIR      custom VST3 folder
  --au-dir DIR        custom AU folder (macOS)
  --aax-dir DIR       custom AAX folder (macOS, experimental)
  --prefix DIR        Standalone goes to DIR/bin and its menu entry to
                      DIR/share/applications (Linux); on macOS the .app goes to DIR
  --standalone        also install the Standalone app, do not ask
  --no-standalone     do not install the Standalone app, do not ask
  --aax               also install the experimental, unsigned AAX (macOS)
  --no-au             skip the AU (macOS)
  -y, --yes           do not ask anything; the Standalone is skipped unless --standalone
  -n, --dry-run       print what would be done, change nothing
  --uninstall         remove what an earlier run installed (same --user/--system)
  -h, --help          this text
EOF
}

die() { printf '%s: %s\n' "$ME" "$*" >&2; exit 1; }
say() { printf '%s\n' "$*"; }

MODE=
SOURCE=
VST3_DIR=
AU_DIR=
AAX_DIR=
PREFIX=
STANDALONE=ask
AAX=no
AU=yes
YES=no
DRY=no
UNINSTALL=no

need_arg() { [ $# -ge 2 ] && [ -n "$2" ] || die "$1 needs a value"; }

while [ $# -gt 0 ]; do
    case $1 in
        --user) MODE=user ;;
        --system) MODE=system ;;
        --source) need_arg "$@"; SOURCE=$2; shift ;;
        --vst3-dir) need_arg "$@"; VST3_DIR=$2; shift ;;
        --au-dir) need_arg "$@"; AU_DIR=$2; shift ;;
        --aax-dir) need_arg "$@"; AAX_DIR=$2; shift ;;
        --prefix) need_arg "$@"; PREFIX=$2; shift ;;
        --standalone) STANDALONE=yes ;;
        --no-standalone) STANDALONE=no ;;
        --aax) AAX=yes ;;
        --no-au) AU=no ;;
        -y|--yes) YES=yes ;;
        -n|--dry-run) DRY=yes ;;
        --uninstall) UNINSTALL=yes ;;
        -h|--help) usage; exit 0 ;;
        *) usage >&2; die "unknown option: $1" ;;
    esac
    shift
done

case $OS in
    Linux|Darwin) ;;
    *) die "unsupported system: $OS (use the Windows installer on Windows)" ;;
esac

if [ -z "$MODE" ]; then
    if [ "$(id -u)" -eq 0 ]; then MODE=system; else MODE=user; fi
fi

# Everything below writes through run(), so --dry-run changes nothing.
run() {
    if [ "$DRY" = yes ]; then
        printf '  would run:'; printf ' %s' "$@"; printf '\n'
    else
        "$@"
    fi
}

# System mode needs root. Re-run the whole script under sudo instead of sprinkling sudo, so
# every file it writes has the same owner.
if [ "$MODE" = system ] && [ "$(id -u)" -ne 0 ] && [ "$DRY" = no ]; then
    command -v sudo >/dev/null 2>&1 || die "--system needs root and sudo was not found"
    say "System install: asking for your password (sudo)."
    # Rebuild the arguments: the originals were consumed by the parser.
    set -- --system
    [ -n "$SOURCE" ] && set -- "$@" --source "$SOURCE"
    [ -n "$VST3_DIR" ] && set -- "$@" --vst3-dir "$VST3_DIR"
    [ -n "$AU_DIR" ] && set -- "$@" --au-dir "$AU_DIR"
    [ -n "$AAX_DIR" ] && set -- "$@" --aax-dir "$AAX_DIR"
    [ -n "$PREFIX" ] && set -- "$@" --prefix "$PREFIX"
    [ "$STANDALONE" = yes ] && set -- "$@" --standalone
    [ "$STANDALONE" = no ] && set -- "$@" --no-standalone
    [ "$AAX" = yes ] && set -- "$@" --aax
    [ "$AU" = no ] && set -- "$@" --no-au
    [ "$YES" = yes ] && set -- "$@" --yes
    [ "$UNINSTALL" = yes ] && set -- "$@" --uninstall
    exec sudo sh "$HERE/$ME" "$@"
fi

# Default folders. Linux follows the VST3 SDK's search paths; macOS the Apple and Avid ones.
if [ "$OS" = Linux ]; then
    if [ "$MODE" = system ]; then
        : "${VST3_DIR:=/usr/lib/vst3}"
        : "${PREFIX:=/usr/local}"
        STATE_DIR=/usr/local/share/dawcam
    else
        : "${VST3_DIR:=$HOME/.vst3}"
        : "${PREFIX:=$HOME/.local}"
        STATE_DIR=${XDG_DATA_HOME:-$HOME/.local/share}/dawcam
    fi
    AU=no
    [ "$AAX" = yes ] && die "there is no AAX for Linux"
else
    if [ "$MODE" = system ]; then
        LIB=/Library
        : "${PREFIX:=/Applications}"
    else
        LIB=$HOME/Library
        : "${PREFIX:=$HOME/Applications}"
    fi
    : "${VST3_DIR:=$LIB/Audio/Plug-Ins/VST3}"
    : "${AU_DIR:=$LIB/Audio/Plug-Ins/Components}"
    # Pro Tools reads AAX only from the system folder.
    if [ "$AAX" = yes ] && [ "$MODE" = user ] && [ -z "$AAX_DIR" ]; then
        die "the AAX goes to a system folder: add --system, or give --aax-dir"
    fi
    : "${AAX_DIR:=/Library/Application Support/Avid/Audio/Plug-Ins}"
    STATE_DIR=$LIB/Application\ Support/DAWCam
fi
MANIFEST=$STATE_DIR/installed.txt

# --- uninstall ----------------------------------------------------------------------------

# Only these names are ever deleted, whatever the manifest says.
removable() {
    case $(basename "$1") in
        DawCam.vst3|DawCam.component|DawCam.aaxplugin|DawCam.app|DawCam|dawcam.desktop) return 0 ;;
        *) return 1 ;;
    esac
}

if [ "$UNINSTALL" = yes ]; then
    [ -f "$MANIFEST" ] || die "nothing to uninstall: $MANIFEST not found (wrong --user/--system?)"
    say "Removing $NAME ($MODE install):"
    while IFS= read -r path; do
        [ -n "$path" ] || continue
        if ! removable "$path"; then
            say "  skipped, not a DAWCam file: $path"
        elif [ -e "$path" ] || [ -L "$path" ]; then
            say "  $path"
            run rm -rf "$path"
        fi
    done < "$MANIFEST"
    run rm -f "$MANIFEST"
    run rmdir "$STATE_DIR" 2>/dev/null || true
    say "Done."
    exit 0
fi

# --- find the artefacts -------------------------------------------------------------------

if [ -z "$SOURCE" ]; then
    if [ -e "$HERE/DawCam.vst3" ]; then
        SOURCE=$HERE
    elif [ -d "$HERE/../../build/DawCam_artefacts/Release" ]; then
        SOURCE=$(cd "$HERE/../../build/DawCam_artefacts/Release" && pwd)
    else
        die "no DawCam.vst3 next to this script; pass --source DIR"
    fi
fi
[ -d "$SOURCE" ] || die "--source is not a folder: $SOURCE"

# Finds NAME flat in SOURCE (release archive) or in the JUCE build layout (SOURCE/SUB/NAME).
find_artefact() {
    if [ -e "$SOURCE/$1" ]; then printf '%s\n' "$SOURCE/$1"
    elif [ -e "$SOURCE/$2/$1" ]; then printf '%s\n' "$SOURCE/$2/$1"
    fi
}

VST3_SRC=$(find_artefact DawCam.vst3 VST3)
[ -n "$VST3_SRC" ] || die "DawCam.vst3 not found in $SOURCE"
if [ "$OS" = Linux ]; then
    arch=$(uname -m)
    [ -e "$VST3_SRC/Contents/$arch-linux/DawCam.so" ] ||
        die "$VST3_SRC has no Contents/$arch-linux/DawCam.so: not a Linux build for $arch"
    STANDALONE_SRC=$(find_artefact DawCam Standalone)
    # The bundle folder is also called DawCam.* : make sure this is the executable.
    if [ -n "$STANDALONE_SRC" ] && { [ -d "$STANDALONE_SRC" ] || [ ! -x "$STANDALONE_SRC" ]; }; then
        STANDALONE_SRC=
    fi
    AU_SRC=
    AAX_SRC=
else
    STANDALONE_SRC=$(find_artefact DawCam.app Standalone)
    AU_SRC=
    [ "$AU" = yes ] && AU_SRC=$(find_artefact DawCam.component AU)
    AAX_SRC=
    if [ "$AAX" = yes ]; then
        AAX_SRC=$(find_artefact DawCam.aaxplugin AAX)
        [ -n "$AAX_SRC" ] || die "--aax given but DawCam.aaxplugin not found in $SOURCE"
    fi
fi

# --- ask about the Standalone -------------------------------------------------------------

if [ -z "$STANDALONE_SRC" ]; then
    [ "$STANDALONE" = yes ] && die "--standalone given but no Standalone app in $SOURCE"
    STANDALONE=no
elif [ "$STANDALONE" = ask ]; then
    STANDALONE=no
    if [ "$YES" = no ] && [ -r /dev/tty ]; then
        printf 'Also install the Standalone app? [y/N] ' > /dev/tty
        read -r answer < /dev/tty || answer=
        case $answer in [yY]|[yY][eE][sS]) STANDALONE=yes ;; esac
    fi
fi

# --- install ------------------------------------------------------------------------------

INSTALLED=

# Replaces DEST_DIR/NAME with a copy of SRC. cp -R keeps symlinks inside macOS bundles.
put() {
    src=$1; dir=$2; dest=$2/$(basename "$1")
    say "  $dest"
    run mkdir -p "$dir"
    run rm -rf "$dest"
    run cp -R "$src" "$dest"
    if [ "$OS" = Darwin ]; then
        # A downloaded copy is quarantined and Gatekeeper would refuse the unsigned bundle.
        run xattr -dr com.apple.quarantine "$dest" 2>/dev/null || true
    fi
    INSTALLED="$INSTALLED$dest
"
}

say "Installing $NAME ($MODE install) from $SOURCE:"
put "$VST3_SRC" "$VST3_DIR"
[ -n "$AU_SRC" ] && put "$AU_SRC" "$AU_DIR"
[ -n "$AAX_SRC" ] && put "$AAX_SRC" "$AAX_DIR"

if [ "$STANDALONE" = yes ]; then
    if [ "$OS" = Linux ]; then
        put "$STANDALONE_SRC" "$PREFIX/bin"
        run chmod 755 "$PREFIX/bin/DawCam"
        desktop=$PREFIX/share/applications/dawcam.desktop
        say "  $desktop"
        run mkdir -p "$PREFIX/share/applications"
        if [ "$DRY" = no ]; then
            cat > "$desktop" <<EOF
[Desktop Entry]
Type=Application
Name=DAWCam
Comment=Record the webcam and the audio
Exec="$PREFIX/bin/DawCam"
Icon=camera-web
Terminal=false
Categories=AudioVideo;Audio;Video;Recorder;
EOF
        fi
        INSTALLED="$INSTALLED$desktop
"
    else
        put "$STANDALONE_SRC" "$PREFIX"
    fi
fi

run mkdir -p "$STATE_DIR"
if [ "$DRY" = no ]; then
    # Keep entries from earlier runs that went to other folders, then add this run.
    old=
    [ -f "$MANIFEST" ] && old=$(cat "$MANIFEST")
    printf '%s\n%s' "$old" "$INSTALLED" | grep -v '^$' | sort -u > "$MANIFEST"
fi

say "Done. Rescan plugins in your DAW."
[ "$STANDALONE" = yes ] && say "The Standalone can take the audio interface and camera your DAW uses: close one before opening the other."
exit 0
