#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (c) 2026 Ultimate Alliance Controller Patch contributors
#
# Ultimate Alliance Controller Patch - installer for Linux, Steam Deck and
# Proton.
#
#   bash install.sh                find the game and install the patch
#   bash install.sh /path/to/game  install into that game folder
#   bash install.sh --uninstall    remove the patch again
#   bash install.sh --dry-run      say what would happen, change nothing
#
# The installer finds Marvel: Ultimate Alliance (Steam 433300) and Marvel:
# Ultimate Alliance 2 (Steam 433320) by reading the Steam libraries, so the zip
# can be unpacked wherever you like.  If it finds nothing (a moved folder, a
# Wine prefix) pass the folder that holds Marvel.exe or Alliance.exe.
#
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
name="Ultimate Alliance Controller Patch"
# The marker inside the DLL.  A 1.2.x build carries the older wording, and an
# upgrade has to recognise one it finds already installed.
marker_re='MUA1 Controller Patch|Ultimate Alliance Controller Patch'

say() { printf '%s\n' "$*"; }
warn() { printf 'warning: %s\n' "$*" >&2; }
die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}

usage() {
    cat <<'EOF'
Ultimate Alliance Controller Patch - Linux installer

  bash install.sh                find the game and install the patch
  bash install.sh /path/to/game  install into that game folder
  bash install.sh --uninstall    remove the patch again
  bash install.sh --dry-run      say what would happen and change nothing
  bash install.sh --help

The game folder is the one that holds Marvel.exe (Marvel: Ultimate Alliance) or
Alliance.exe (Marvel: Ultimate Alliance 2).  Without a folder the installer
looks in the current directory, next to this script, and then in every Steam
library it can find (Steam Deck and Flatpak Steam included).
EOF
}

# --- what is being installed ------------------------------------------------

dll_src=""
for candidate in "$here/dinput8.dll" "$here/dist/dinput8.dll"; do
    if [[ -f "$candidate" ]]; then
        dll_src="$candidate"
        break
    fi
done
ini_src="$here/dinput8.ini"

check_payload() {
    [[ -n "$dll_src" ]] || die "dinput8.dll is missing next to this script - unpack the whole zip"
    [[ -f "$ini_src" ]] || die "dinput8.ini is missing next to this script - unpack the whole zip"
    grep -aqE "$marker_re" "$dll_src" ||
        die "$dll_src is not the patch DLL (download it again)"
}

# --- the games this patch knows about ---------------------------------------

game_exes=(Marvel.exe Alliance.exe)
game_appids=(433300 433320)
game_titles=("Marvel: Ultimate Alliance" "Marvel: Ultimate Alliance 2")

is_game_folder() { # a folder holding one of the supported executables
    local dir="$1" exe
    for exe in "${game_exes[@]}"; do
        [[ -f "$dir/$exe" ]] && return 0
    done
    return 1
}

game_title_of() { # the game a folder holds, empty when it holds none
    local dir="$1" i
    for i in "${!game_exes[@]}"; do
        if [[ -f "$dir/${game_exes[$i]}" ]]; then
            printf '%s' "${game_titles[$i]}"
            return 0
        fi
    done
    return 1
}

# --- finding the game -------------------------------------------------------

steam_roots() {
    local root
    for root in "${STEAM_ROOT:-}" \
        "${HOME:-}/.steam/steam" \
        "${HOME:-}/.steam/root" \
        "${HOME:-}/.local/share/Steam" \
        "${HOME:-}/.var/app/com.valvesoftware.Steam/.local/share/Steam" \
        "${HOME:-}/snap/steam/common/.local/share/Steam"; do
        if [[ -n "$root" && -d "$root" ]]; then
            printf '%s\n' "$root"
        fi
    done
    return 0
}

# Every Steam library: the installation itself plus those listed in
# libraryfolders.vdf.  Both the current `"path" "..."` form and the older
# `"1" "/mnt/games/SteamLibrary"` form are read.
steam_libraries() {
    local root vdf library
    while IFS= read -r root; do
        printf '%s\n' "$root"
        vdf="$root/steamapps/libraryfolders.vdf"
        [[ -f "$vdf" ]] || continue
        while IFS= read -r library; do
            if [[ -n "$library" ]]; then
                printf '%s\n' "$library"
            fi
        done < <(tr -d '\r' <"$vdf" |
            sed -n -e 's/^[[:space:]]*"path"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p' \
                -e 's/^[[:space:]]*"[0-9][0-9]*"[[:space:]]*"\(\/.*\)"[[:space:]]*$/\1/p')
    done < <(steam_roots)
    return 0
}

# Game folders: whatever the app manifests name, and otherwise any installed
# game folder that holds a supported executable (install folders get renamed).
game_folders() {
    local library steamapps manifest install_dir app appid
    while IFS= read -r library; do
        steamapps="$library/steamapps"
        [[ -d "$steamapps/common" ]] || continue
        for appid in "${game_appids[@]}"; do
            manifest="$steamapps/appmanifest_$appid.acf"
            [[ -f "$manifest" ]] || continue
            install_dir="$(tr -d '\r' <"$manifest" |
                sed -n 's/^[[:space:]]*"installdir"[[:space:]]*"\(.*\)"[[:space:]]*$/\1/p')"
            install_dir="${install_dir%%$'\n'*}"
            if [[ -n "$install_dir" ]] && is_game_folder "$steamapps/common/$install_dir"; then
                printf '%s\n' "$steamapps/common/$install_dir"
            fi
        done
        for app in "$steamapps"/common/*/; do
            if is_game_folder "${app%/}"; then
                printf '%s\n' "${app%/}"
            fi
        done
    done < <(steam_libraries)
    return 0
}

# One install reached through two paths (Steam Deck links several names to
# one folder) is reported once.
candidate_folders() {
    local folder real seen=""
    while IFS= read -r folder; do
        real="$(readlink -f -- "$folder" 2>/dev/null || printf '%s' "$folder")"
        is_game_folder "$real" || continue
        case "$seen" in
        *"|$real|"*) continue ;;
        esac
        seen="$seen|$real|"
        printf '%s\n' "$real"
    done < <(game_folders)
    return 0
}

game_dir=""

resolve_folder() {
    local dir pick i
    local -a found=() roots=()

    if [[ -n "$game_arg" ]]; then
        [[ -d "$game_arg" ]] || {
            warn "not a folder: $game_arg"
            return 1
        }
        game_dir="$(cd "$game_arg" && pwd)"
        is_game_folder "$game_dir" || {
            warn "$game_dir does not contain Marvel.exe or Alliance.exe"
            return 1
        }
        return 0
    fi

    # Unpacked into the game folder, or run from inside it.
    for dir in "$PWD" "$here" "$(dirname "$here")"; do
        if is_game_folder "$dir"; then
            game_dir="$(cd "$dir" && pwd)"
            return 0
        fi
    done

    mapfile -t found < <(candidate_folders)
    if [[ ${#found[@]} -eq 0 ]]; then
        warn "no Steam library here contains either Ultimate Alliance game"
        mapfile -t roots < <(steam_roots)
        if [[ ${#roots[@]} -gt 0 ]]; then
            say "Looked in the Steam installation at:"
            printf '  %s\n' "${roots[@]}"
        else
            say "No Steam installation was found for this user."
        fi
        say ""
        say "If the game lives somewhere else, name the folder that holds it:"
        say "  bash $(basename "$0") \"/path/to/Marvel - Ultimate Alliance\""
        return 1
    fi

    if [[ ${#found[@]} -eq 1 ]]; then
        game_dir="${found[0]}"
        return 0
    fi

    if [[ ! -t 0 ]]; then
        warn "the game was found more than once; using ${found[0]}"
        warn "name a folder to install somewhere else"
        game_dir="${found[0]}"
        return 0
    fi

    say "The game is installed more than once:"
    for i in "${!found[@]}"; do
        say "  $((i + 1))) ${found[$i]}  ($(game_title_of "${found[$i]}"))"
    done
    printf 'Install into which one? [1] '
    read -r pick || pick=""
    pick="${pick:-1}"
    [[ "$pick" =~ ^[0-9]+$ ]] || {
        warn "not a number: $pick"
        return 1
    }
    if ((pick < 1 || pick > ${#found[@]})); then
        warn "there is no entry $pick"
        return 1
    fi
    game_dir="${found[$((pick - 1))]}"
    return 0
}

# --- installing and removing ------------------------------------------------

install_patch() {
    local folder="$1"
    local dll="$folder/dinput8.dll"
    local bak="$folder/dinput8.dll.bak"

    if [[ $dry_run -eq 1 ]]; then
        say "would copy $dll_src -> $dll"
        if [[ -f "$folder/dinput8.ini" ]]; then
            say "would keep the existing $folder/dinput8.ini"
        else
            say "would write $folder/dinput8.ini"
        fi
        return 0
    fi

    [[ -w "$folder" ]] || die "cannot write to $folder - check the folder permissions"

    # Back up a DLL that is not ours.  Never back up our own build: uninstall
    # would then restore an old patch instead of removing the patch.
    if [[ -f "$dll" ]] && ! grep -aqE "$marker_re" "$dll"; then
        if [[ -f "$bak" ]]; then
            warn "$bak already exists and was left alone, so the DLL in place was not backed up"
        else
            cp -f -- "$dll" "$bak"
            say "backed up the old dinput8.dll to dinput8.dll.bak"
        fi
    fi

    # Unpacked straight into the game folder, the file to install is already
    # the one in place; copying it onto itself is an error, not a no-op.
    if [[ "$dll_src" -ef "$dll" ]]; then
        say "dinput8.dll is already in place"
    else
        cp -f -- "$dll_src" "$dll"
        say "wrote $dll"
    fi

    # Never overwrite tuning that is already there: the config is the user's.
    if [[ -f "$folder/dinput8.ini" ]]; then
        say "kept $folder/dinput8.ini (your settings)"
    else
        cp -f -- "$ini_src" "$folder/dinput8.ini"
        say "wrote $folder/dinput8.ini"
    fi
}

uninstall_patch() {
    local folder="$1"
    local bak="$folder/dinput8.dll.bak"
    local file removed=0

    if [[ $dry_run -eq 1 ]]; then
        say "would remove the patch from $folder"
        return 0
    fi

    [[ -w "$folder" ]] || die "cannot write to $folder - check the folder permissions"

    for file in dinput8.dll dinput8.ini dinput8.log; do
        if [[ -f "$folder/$file" ]]; then
            rm -f -- "$folder/$file"
            say "removed $file"
            removed=1
        fi
    done
    [[ $removed -eq 1 ]] || warn "there was nothing to remove in $folder"

    if [[ -f "$bak" ]]; then
        if grep -aqE "$marker_re" "$bak"; then
            rm -f -- "$bak"
            say "discarded a stale patch backup"
        else
            mv -f -- "$bak" "$folder/dinput8.dll"
            say "restored the previous dinput8.dll"
        fi
    fi

    say ""
    say "Remove the WINEDLLOVERRIDES launch option in Steam if you added it."
}

after_install() {
    local title="${1:-the game}"
    cat <<EOF
done.

  1. In Steam: right-click $title, then Properties >
     General > Launch Options, and paste:

         WINEDLLOVERRIDES="dinput8=n,b" %command%

     Without that Wine uses its own dinput8 and this patch never loads.

  2. Start the game.  It writes dinput8.log next to the game executable; the
     line "pad: product-guid {028E045E-0000-0000-0000-504944564944}" is the fix
     doing its work.

  3. Settings are in dinput8.ini next to the game executable: Profile,
     deadzones and ButtonOrder.  The defaults suit Steam Deck, Xbox and Steam Controller,
     and any pad Steam Input presents as a 360 pad.

Remove it again with:  bash $(basename "$0") --uninstall
EOF
}

# --- command line -----------------------------------------------------------

mode=install
dry_run=0
game_arg=""

while [[ $# -gt 0 ]]; do
    case "$1" in
    -h | --help)
        usage
        exit 0
        ;;
    -u | --uninstall) mode=uninstall ;;
    -n | --dry-run) dry_run=1 ;;
    --)
        shift
        break
        ;;
    -*)
        warn "unknown option $1 (try --help)"
        exit 1
        ;;
    *)
        [[ -z "$game_arg" ]] || die "only one game folder can be given"
        game_arg="$1"
        ;;
    esac
    shift
done
if [[ $# -gt 0 ]]; then
    [[ -z "$game_arg" ]] || die "only one game folder can be given"
    game_arg="$1"
fi

check_payload
resolve_folder || exit 1

if [[ $mode == uninstall ]]; then
    say "$name - uninstall from $game_dir"
    say "  $(game_title_of "$game_dir")"
    uninstall_patch "$game_dir"
else
    game_title="$(game_title_of "$game_dir" || true)"
    say "$name -> $game_dir"
    [[ -z "$game_title" ]] || say "  $game_title"
    install_patch "$game_dir"
    [[ $dry_run -eq 1 ]] || after_install "$game_title"
fi
