#!/usr/bin/env bash
# Starts Getting Up on Linux through Wine, umu or Steam's Proton.
#   ./GettingUp.sh                 the launcher: set up the game, change settings, play
#   ./GettingUp.sh /path/game.iso  sets up the game from that disc image or folder of extracted files
#   ./GettingUp.sh --game          the game, without the launcher; --game=/path/game.iso with that copy
#   ./GettingUp.sh --install       adds it to the application menu (--uninstall takes it out again)
# As an AppImage it takes the same, and --folder prints where the game and its saves are.
# GETTINGUP_RUNNER=wine, umu or proton picks what to run it with, PROTONPATH names a Proton folder.
set -euo pipefail

here=$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")
data=${XDG_DATA_HOME:-$HOME/.local/share}
prefix=$data/gettingup
entry=$data/applications/gettingup.desktop

say() {
    printf '%s\n' "$1" >&2
    # started from the menu there is no terminal to read it in
    if [ ! -t 2 ]; then
        if command -v zenity >/dev/null; then zenity --error --title="Getting Up" --text="$1" 2>/dev/null || true
        elif command -v kdialog >/dev/null; then kdialog --title "Getting Up" --error "$1" 2>/dev/null || true
        fi
    fi
}

find_steam() {
    local dir
    for dir in "$HOME/.local/share/Steam" "$HOME/.steam/steam" "$HOME/.steam/root" \
        "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"; do
        if [ -d "$dir/steamapps" ]; then printf '%s\n' "$dir"; return 0; fi
    done
    return 1
}

# the newest Proton: PROTONPATH, one the player added, then Steam's own
find_proton() {
    local steam=$1 found
    if [ -n "${PROTONPATH:-}" ] && [ -f "$PROTONPATH/proton" ]; then printf '%s\n' "$PROTONPATH/proton"; return 0; fi
    found=$(find "$steam/compatibilitytools.d" -mindepth 2 -maxdepth 2 -name proton 2>/dev/null | sort -V | tail -n 1)
    [ -n "$found" ] || found=$(find "$steam/steamapps/common" -mindepth 2 -maxdepth 2 -path '*/Proton*/proton' 2>/dev/null | sort -V | tail -n 1)
    [ -n "$found" ] || return 1
    printf '%s\n' "$found"
}

# a Linux path as Wine and Proton see it
windows_path() { printf 'Z:%s' "$(readlink -f "$1" | tr / '\134')"; }

add_to_menu() {
    mkdir -p "$(dirname "$entry")"
    local start=${APPIMAGE:-$here/GettingUp.sh}  # the AppImage itself, which keeps the game up to date
    local quoted=${start//\\/\\\\}
    quoted=${quoted//\"/\\\"}
    quoted=${quoted//\$/\\\$}
    quoted=${quoted//\`/\\\`}
    quoted=${quoted//%/%%}
    {
        echo "[Desktop Entry]"
        echo "Type=Application"
        echo "Name=Getting Up"
        echo "Comment=Marc Ecko's Getting Up"
        echo "Exec=\"$quoted\""
        echo "Icon=$here/gettingup.png"
        echo "Categories=Game;"
        echo "StartupNotify=true"
    } >"$entry"
    echo "Getting Up is in your application menu."
}

program=GettingUpLauncher.exe
args=()
case "${1:-}" in
    --install) add_to_menu; exit 0 ;;
    --uninstall) rm -f "$entry"; echo "Getting Up is out of your application menu."; exit 0 ;;
    --game) program=GettingUp.exe ;;
    --game=* | --prepare)  # with a copy named on the command line, as RecompLauncher starts it
        program=GettingUp.exe
        for arg in "$@"; do
            case "$arg" in
                --game=*) args+=("--game=$(windows_path "${arg#--game=}")") ;;
                *) args+=("$arg") ;;
            esac
        done
        ;;
    -h | --help) sed -n '2,8s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 0 ;;
    "") ;;
    *)
        if [ ! -e "$1" ]; then say "There is no file or folder named $1"; exit 1; fi
        args=("$(windows_path "$1")")
        ;;
esac

if [ "$(uname -m)" != x86_64 ]; then say "Getting Up needs a 64-bit Intel or AMD processor."; exit 1; fi
if [ -n "${RECOMPLAUNCHER_DATA:-}" ]; then
    # the Wine folder can be made again: apart from the saves
    prefix=$RECOMPLAUNCHER_DATA/cache
    mkdir -p "$prefix"
    RECOMPLAUNCHER_DATA=$(windows_path "$RECOMPLAUNCHER_DATA")
    export RECOMPLAUNCHER_DATA
    unset TMPDIR  # Wine 10 does not survive one with a space in it, and nothing here writes to it
elif [ ! -w "$here" ]; then say "Getting Up keeps its saves and settings in its own folder, and $here cannot be written to. Move it to your home folder."; exit 1; fi

runner=${GETTINGUP_RUNNER:-}
steam=$(find_steam || true)
if [ -z "$runner" ]; then
    if command -v umu-run >/dev/null; then runner=umu
    elif command -v wine >/dev/null; then runner=wine
    elif [ -n "$steam" ] && find_proton "$steam" >/dev/null; then runner=proton
    else
        say "Getting Up needs Wine or Proton. Install wine from your distribution, or Proton Experimental from the Tools in your Steam library."
        exit 1
    fi
fi

mkdir -p "$prefix"
cd "$here"
# the C++ library beside the game instead of Wine's, whose locks do not fit the game's; and no offers to download .NET and
# HTML support, which the game does not use
export WINEDLLOVERRIDES="msvcp140,vcruntime140,vcruntime140_1=n,b;mscoree=d;mshtml=d${WINEDLLOVERRIDES:+;$WINEDLLOVERRIDES}"
export WINEDEBUG=${WINEDEBUG:--all}
case "$runner" in
    wine)
        export WINEPREFIX=$prefix/wine
        exec wine "$here/$program" "${args[@]}"
        ;;
    umu)
        export WINEPREFIX=$prefix/umu GAMEID=${GAMEID:-umu-default}
        exec umu-run "$here/$program" "${args[@]}"
        ;;
    proton)
        if ! proton=$(find_proton "$steam"); then say "No Proton was found in Steam."; exit 1; fi
        mkdir -p "$prefix/proton"
        export STEAM_COMPAT_DATA_PATH=$prefix/proton STEAM_COMPAT_CLIENT_INSTALL_PATH=$steam
        exec "$proton" run "$here/$program" "${args[@]}"
        ;;
    *) say "GETTINGUP_RUNNER is wine, umu or proton, not $runner."; exit 1 ;;
esac
