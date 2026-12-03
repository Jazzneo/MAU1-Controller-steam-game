#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (c) 2026 Ultimate Alliance Controller Patch contributors
#
# Tests for the installers.
#
#   ./test/test_installer.sh
#   PROTON="/path/to/proton" ./test/test_installer.sh   also drive install.bat
#
# Builds a fake Steam installation with its own HOME, its own libraries and
# its own copy of the payload, then exercises detection, install, re-install,
# backup, uninstall and the failure paths.  Nothing outside its temp directory
# is touched, so it is safe to run while the real game is installed - and it
# must stay that way: never point it at the real game folder.
#
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
dll="$root/dist/dinput8.dll"

if [[ ! -f "$dll" ]]; then
    printf 'error: %s is missing - run ./src/build.sh first\n' "$dll" >&2
    exit 1
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

pass=0
fail=0

ok() {
    pass=$((pass + 1))
    printf '  ok   %s\n' "$1"
}
no() {
    fail=$((fail + 1))
    printf '  FAIL %s\n' "$1"
}
want() { # want <description> <string> <substring>
    case "$2" in
    *"$3"*) ok "$1" ;;
    *)
        no "$1"
        printf '       expected to find: %s\n' "$3"
        printf '       got: %s\n' "$2"
        ;;
    esac
}
dont() { # dont <description> <string> <substring>
    case "$2" in
    *"$3"*)
        no "$1"
        printf '       should not contain: %s\n' "$3"
        ;;
    *) ok "$1" ;;
    esac
}

# --- a fake Steam installation ---------------------------------------------

home="$work/home"
lib1="$home/.local/share/Steam"
lib2="$work/lib2"
game="$lib2/steamapps/common/Marvel - Ultimate Alliance"
pkg="$work/pkg"

mkdir -p "$lib1/steamapps" "$game" "$pkg"
: >"$game/Marvel.exe"
printf '"libraryfolders"\n{\n\t"0"\n\t{\n\t\t"path"\t\t"%s"\n\t}\n\t"1"\n\t{\n\t\t"path"\t\t"%s"\n\t}\n}\n' \
    "$lib1" "$lib2" >"$lib1/steamapps/libraryfolders.vdf"

cp "$root/install.sh" "$root/uninstall.sh" "$root/dinput8.ini" "$dll" "$pkg/"
chmod +x "$pkg/install.sh" "$pkg/uninstall.sh"

home_now="$home"
installer() { # installer <cwd> [arguments...]
    local dir="$1"
    shift
    (cd "$dir" && HOME="$home_now" bash "$pkg/install.sh" "$@")
}

printf 'linux installer tests\n'

# 1. Detection through libraryfolders.vdf, and --dry-run changes nothing.
out="$(installer "$work" --dry-run 2>&1)"
want "finds the game through libraryfolders.vdf" "$out" "$game"
want "dry run says what it would copy" "$out" "would copy"
if [[ -f "$game/dinput8.dll" ]]; then no "dry run writes no DLL"; else ok "dry run writes no DLL"; fi

# 2. A game in the main Steam library must be found as well.
mkdir -p "$lib1/steamapps/common/Marvel - Ultimate Alliance"
: >"$lib1/steamapps/common/Marvel - Ultimate Alliance/Marvel.exe"
out="$(installer "$work" --dry-run 2>&1)"
want "finds a game in the main Steam library" "$out" "$lib1/steamapps/common/Marvel - Ultimate Alliance"

# 2b. Two copies installed: with no terminal it picks the first and says so
#     rather than blocking on a menu.
out="$(installer "$work" --dry-run 2>&1 </dev/null)"
want "two copies: says which one it picked" "$out" "found more than once"
want "two copies: picks the first library" "$out" "$lib1/steamapps/common/Marvel - Ultimate Alliance"
rm -rf "$lib1/steamapps/common/Marvel - Ultimate Alliance"

# 3. Real install.
out="$(installer "$work" 2>&1)"
want "reports the folder it installs into" "$out" "$game"
if cmp -s "$game/dinput8.dll" "$dll"; then ok "the DLL is the built one, byte for byte"; else no "the DLL is the built one, byte for byte"; fi
if [[ -f "$game/dinput8.ini" ]]; then ok "writes the default dinput8.ini"; else no "writes the default dinput8.ini"; fi
want "tells the user the launch option" "$out" 'WINEDLLOVERRIDES="dinput8=n,b"'

# 4. Installing again must not clobber the user's settings.
printf 'LeftDeadzone = 9000\n' >>"$game/dinput8.ini"
before="$(md5sum "$game/dinput8.ini")"
out="$(installer "$work" 2>&1)"
after="$(md5sum "$game/dinput8.ini")"
if [[ "$before" == "$after" ]]; then ok "keeps an existing dinput8.ini untouched"; else no "keeps an existing dinput8.ini untouched"; fi
want "says it kept the config" "$out" "kept"

# 5. A foreign DLL is backed up, and uninstall puts it back.
printf 'some other mod\n' >"$game/dinput8.dll"
rm -f "$game/dinput8.dll.bak"
out="$(installer "$work" 2>&1)"
want "backs up a foreign dinput8.dll" "$out" "backed up"
if grep -qx 'some other mod' "$game/dinput8.dll.bak" 2>/dev/null; then
    ok "the backup is the foreign DLL"
else
    no "the backup is the foreign DLL"
fi
if cmp -s "$game/dinput8.dll" "$dll"; then ok "the patch replaced it"; else no "the patch replaced it"; fi

# With a backup present the DLL is restored rather than deleted, so the
# "removed" check belongs in test 6 where there is no backup.
out="$(installer "$work" --uninstall 2>&1)"
if [[ ! -f "$game/dinput8.ini" ]]; then ok "uninstall removes dinput8.ini"; else no "uninstall removes dinput8.ini"; fi
if grep -qx 'some other mod' "$game/dinput8.dll" 2>/dev/null; then
    ok "uninstall restores the previous DLL"
else
    no "uninstall restores the previous DLL"
fi

# 6. A stale patch backup must never be restored as if it were a real DLL.
printf 'MUA1 Controller Patch 1.0.0\n' >"$game/dinput8.dll.bak"
out="$(installer "$work" --uninstall 2>&1)"
if [[ -f "$game/dinput8.dll.bak" ]]; then no "discards a stale patch backup"; else ok "discards a stale patch backup"; fi
if [[ -f "$game/dinput8.dll" ]]; then no "no DLL is left behind"; else ok "no DLL is left behind"; fi

# 7. Uninstalling something that is not installed is not a crash.
out="$(installer "$work" --uninstall 2>&1)"
rc=$?
if [[ $rc -eq 0 ]]; then ok "uninstall of a clean folder exits 0"; else no "uninstall of a clean folder exits 0"; fi
want "uninstall says there was nothing to remove" "$out" "nothing to remove"

# 8. A named folder wins over detection, and is checked.
out="$(installer "$work" /tmp --dry-run 2>&1)"
rc=$?
if [[ $rc -ne 0 ]]; then ok "a folder without Marvel.exe is refused"; else no "a folder without Marvel.exe is refused"; fi
want "the refusal names the file it wants" "$out" "Marvel.exe"

out="$(installer "$work" "$game" --dry-run 2>&1)"
want "an explicit folder is used" "$out" "would copy"
want "an explicit folder wins over detection" "$out" "$game"

# 9. Run from inside the game folder: no Steam database needed.
home_now="$work/no-such-home"
out="$(installer "$game" --dry-run 2>&1)"
want "a game folder as cwd is detected" "$out" "would copy"
dont "no Steam library is consulted then" "$out" "no Steam library"

# 10. Nothing found at all: a clear failure, not a half install.
out="$(installer "$work" --dry-run 2>&1)"
rc=$?
if [[ $rc -ne 0 ]]; then ok "no game found exits nonzero"; else no "no game found exits nonzero"; fi
want "no game found explains itself" "$out" "no Steam library here contains"
home_now="$home"

# 11. The payload guard: a truncated or wrong DLL is refused before anything
#     is written.
badpkg="$work/badpkg"
cp -r "$pkg" "$badpkg"
head -c 1000 "$dll" >"$badpkg/dinput8.dll"
out="$(cd "$work" && HOME="$home" bash "$badpkg/install.sh" --dry-run 2>&1)"
rc=$?
if [[ $rc -ne 0 ]]; then ok "a DLL that is not the patch is refused"; else no "a DLL that is not the patch is refused"; fi
want "the refusal says what is wrong" "$out" "not the patch DLL"

# 12. Unpacked straight into the game folder - the obvious way to use a zip -
#     the DLL being installed is already the file in place.  That is a
#     success, not "cp: same file".
into="$work/intogame"
mkdir -p "$into"
cp "$root/install.sh" "$root/uninstall.sh" "$root/dinput8.ini" "$dll" "$into/"
: >"$into/Marvel.exe"
out="$(cd "$into" && HOME="$home" bash install.sh 2>&1)"
rc=$?
if [[ $rc -eq 0 ]]; then ok "unpacked into the game folder: install succeeds"; else no "unpacked into the game folder: install succeeds"; fi
want "unpacked into the game folder: says the DLL is in place" "$out" "already in place"
out="$(cd "$into" && HOME="$home" bash uninstall.sh 2>&1)"
if [[ ! -f "$into/dinput8.dll" ]]; then ok "unpacked into the game folder: uninstall removes it"; else no "unpacked into the game folder: uninstall removes it"; fi

# 12b. Help and bad options.
out="$($pkg/install.sh --help 2>&1)"
rc=$?
if [[ $rc -eq 0 ]]; then ok "--help exits 0"; else no "--help exits 0"; fi
want "--help documents --uninstall" "$out" "--uninstall"

# 12c. Marvel: Ultimate Alliance 2 (Alliance.exe) is a supported game.
mua2="$lib2/steamapps/common/Marvel - Ultimate Alliance 2"
mkdir -p "$mua2"
: >"$mua2/Alliance.exe"
out="$(installer "$work" "$mua2" --dry-run 2>&1)"
want "mua2: an Alliance.exe folder is accepted" "$out" "would copy"
want "mua2: the game is named" "$out" "Marvel: Ultimate Alliance 2"
out="$(installer "$work" "$mua2" 2>&1)"
if cmp -s "$mua2/dinput8.dll" "$dll"; then ok "mua2: the DLL is the built one"; else no "mua2: the DLL is the built one"; fi
if [[ -f "$mua2/dinput8.ini" ]]; then ok "mua2: writes the config"; else no "mua2: writes the config"; fi
out="$(installer "$work" "$mua2" --uninstall 2>&1)"
if [[ -f "$mua2/dinput8.dll" ]]; then no "mua2: uninstall removes the DLL"; else ok "mua2: uninstall removes the DLL"; fi
if [[ -f "$mua2/dinput8.ini" ]]; then no "mua2: uninstall removes the config"; else ok "mua2: uninstall removes the config"; fi

# 12d. With only MUA2 installed, no argument is needed.
mv "$game" "$work/mua1-parked"
out="$(installer "$work" --dry-run 2>&1)"
want "mua2: found with no argument" "$out" "Marvel - Ultimate Alliance 2"
mv "$work/mua1-parked" "$game"

# 12e. A folder holding neither executable is refused, naming both.
out="$(installer "$work" "$lib2/steamapps/common" --dry-run 2>&1)"
rc=$?
if [[ $rc -ne 0 ]]; then ok "mua2: a folder without either exe is refused"; else no "mua2: a folder without either exe is refused"; fi
want "mua2: the refusal names both executables" "$out" "Alliance.exe"

# 12f. A backup carrying the new marker is a patch copy, not a real DLL.
printf 'Ultimate Alliance Controller Patch 1.3.0\n' >"$mua2/dinput8.dll.bak"
out="$(installer "$work" "$mua2" --uninstall 2>&1)"
if [[ -f "$mua2/dinput8.dll.bak" ]]; then no "mua2: discards a backup with the new marker"; else ok "mua2: discards a backup with the new marker"; fi

# --- optional: the Windows installer, through Proton/Wine -------------------
#
# Wine's cmd is not cmd.exe, so this proves the batch syntax, the detection
# and the file handling rather than every Windows corner.  Much better than
# shipping it blind.
if [[ -n "${PROTON:-}" ]]; then
    printf 'windows installer tests (through proton)\n'

    wpath() { # /tmp/x -> tmp\x
        local p="${1#/}"
        printf '%s' "${p//\//\\}"
    }

    prefix="$work/pfx"
    mkdir -p "$prefix"

    bat="$work/bat"
    steam="$bat/steam"
    wgame="$steam/steamapps/common/Marvel - Ultimate Alliance"
    mkdir -p "$wgame"
    : >"$wgame/Marvel.exe"

    cp "$root/install.bat" "$root/uninstall.bat" "$root/dinput8.ini" "$dll" "$bat/"
    sed -i 's/\r*$/\r/' "$bat/install.bat" "$bat/uninstall.bat"

    # A second library, reachable only through libraryfolders.vdf, in a folder
    # whose name contains parentheses - the two things most likely to break a
    # batch path.
    lib2="$bat/Program Files (x86)/SteamLibrary"
    wgame2="$lib2/steamapps/common/Marvel (Copy)"
    mkdir -p "$wgame2"
    : >"$wgame2/Marvel.exe"
    printf '"libraryfolders"\n{\n\t"0"\n\t{\n\t\t"path"\t\t"Z:\\%s"\n\t}\n\t"1"\n\t{\n\t\t"path"\t\t"Z:\\%s"\n\t}\n}\n' \
        "$(wpath "$steam")" "$(wpath "$lib2")" >"$steam/steamapps/libraryfolders.vdf"

    # `proton run` does not pass a child's console through, and it returns
    # before Wine's process has finished, so every call writes a report and
    # the report is waited for.
    bat_out="$bat/bat-out.txt"
    run_dir="$bat"
    run_bat() { # run_bat <script> [quoted arguments]; payload from $run_dir
        local script="$1" args="${2:-}"
        rm -f "$bat_out"
        {
            printf '@echo off\r\n'
            printf 'reg add "HKCU\\Software\\Valve\\Steam" /v SteamPath /d "Z:\\%s" /f >nul 2>&1\r\n' \
                "$(wpath "$steam")"
            printf 'call "Z:\\%s\\%s" %s < nul > "Z:\\%s\\bat-out.txt" 2>&1\r\n' \
                "$(wpath "$run_dir")" "$script" "$args" "$(wpath "$bat")"
        } >"$bat/wrapper.bat"
        (
            cd "$bat" &&
                STEAM_COMPAT_CLIENT_INSTALL_PATH="${STEAM_COMPAT_CLIENT_INSTALL_PATH:-$HOME/.steam/steam}" \
                    STEAM_COMPAT_DATA_PATH="$prefix" \
                    "$PROTON" run cmd /c "Z:\\$(wpath "$bat")\\wrapper.bat" >/dev/null 2>&1
        )
        local i
        for i in $(seq 1 30); do
            [[ -f "$bat_out" ]] && break
            sleep 1
        done
        cat "$bat_out" 2>/dev/null
    }

    # 13. Install into the folder found through Steam.
    out="$(run_bat install.bat)"
    want "bat: finds the game through the registry" "$out" "game folder: Z:\\"
    if [[ -f "$wgame/dinput8.dll" ]]; then ok "bat: copied the DLL"; else no "bat: copied the DLL"; fi
    if cmp -s "$wgame/dinput8.dll" "$dll"; then ok "bat: the DLL is the built one"; else no "bat: the DLL is the built one"; fi
    if [[ -f "$wgame/dinput8.ini" ]]; then ok "bat: copied the config"; else no "bat: copied the config"; fi
    if [[ -f "$wgame/dinput8.dll.bak" ]]; then no "bat: a fresh install backs up nothing"; else ok "bat: a fresh install backs up nothing"; fi

    # 14. Install again: the config survives and the patch does not back up
    #     its own DLL.
    out="$(run_bat install.bat)"
    want "bat: re-install keeps the config" "$out" "kept the existing dinput8.ini"
    if [[ -f "$wgame/dinput8.dll.bak" ]]; then no "bat: re-install backs up nothing"; else ok "bat: re-install backs up nothing"; fi

    # 15. A foreign DLL is backed up and restored.
    printf 'another mod\r\n' >"$wgame/dinput8.dll"
    rm -f "$wgame/dinput8.dll.bak"
    out="$(run_bat install.bat)"
    want "bat: backs up a foreign DLL" "$out" "backed up"
    printf 'another mod\r\n' >"$work/foreign.dll"
    if cmp -s "$work/foreign.dll" "$wgame/dinput8.dll.bak"; then
        ok "bat: the backup is the foreign DLL"
    else
        no "bat: the backup is the foreign DLL"
    fi
    out="$(run_bat uninstall.bat)"
    want "bat: uninstall reports the restore" "$out" "restored"
    if cmp -s "$work/foreign.dll" "$wgame/dinput8.dll"; then
        ok "bat: uninstall restored the previous DLL"
    else
        no "bat: uninstall restored the previous DLL"
    fi

    # 16. Uninstall after a clean install leaves nothing behind.
    rm -f "$wgame/dinput8.dll" "$wgame/dinput8.dll.bak"
    out="$(run_bat install.bat)"
    out="$(run_bat uninstall.bat)"
    if [[ -f "$wgame/dinput8.dll" ]]; then no "bat: uninstall removes the DLL"; else ok "bat: uninstall removes the DLL"; fi
    if [[ -f "$wgame/dinput8.ini" ]]; then no "bat: uninstall removes the config"; else ok "bat: uninstall removes the config"; fi

    # 16b. Uninstalling an empty folder says so instead of claiming a job.
    out="$(run_bat uninstall.bat)"
    want "bat: empty folder says so" "$out" "nothing to remove"

    # 17. Our DLL replaced somebody else's at some point, and their original is
    #     the .bak.  It must come back, not be thrown away as a patch copy.
    cp "$dll" "$wgame/dinput8.dll"
    printf 'another mod\r\n' >"$wgame/dinput8.dll.bak"
    out="$(run_bat uninstall.bat)"
    want "bat: keeps a real backup" "$out" "restored"
    if cmp -s "$work/foreign.dll" "$wgame/dinput8.dll"; then
        ok "bat: the original DLL came back"
    else
        no "bat: the original DLL came back"
    fi

    # 18. A folder that cannot be written must not be reported as cleaned.
    cp "$dll" "$wgame/dinput8.dll"
    chmod 500 "$wgame"
    out="$(run_bat uninstall.bat)"
    want "bat: read-only folder is reported" "$out" "could not remove"
    dont "bat: read-only folder is not called done" "$out" "removed dinput8.dll"
    if [[ -f "$wgame/dinput8.dll" ]]; then ok "bat: the DLL is still there"; else no "bat: the DLL is still there"; fi
    chmod 700 "$wgame"
    rm -f "$wgame/dinput8.dll" "$wgame/dinput8.dll.bak"

    # 18b. Unpacked straight into the game folder: the payload is the game
    #      folder, so source and destination are the same file.
    into="$bat/into"
    mkdir -p "$into"
    : >"$into/Marvel.exe"
    cp "$dll" "$into/dinput8.dll"
    cp "$root/dinput8.ini" "$into/dinput8.ini"
    cp "$root/install.bat" "$root/uninstall.bat" "$into/"
    sed -i 's/\r*$/\r/' "$into/install.bat" "$into/uninstall.bat"
    run_dir="$into"
    out="$(run_bat install.bat)"
    want "bat: unpacked into the game folder succeeds" "$out" "already in place"
    if [[ -f "$into/dinput8.ini" ]]; then ok "bat: unpacked keeps its own config"; else no "bat: unpacked keeps its own config"; fi
    out="$(run_bat uninstall.bat)"
    run_dir="$bat"
    if [[ ! -f "$into/dinput8.dll" ]]; then ok "bat: unpacked uninstall removes the DLL"; else no "bat: unpacked uninstall removes the DLL"; fi

    # 19. An explicit folder on the command line.
    out="$(run_bat install.bat "\"Z:\\$(wpath "$wgame2")\"")"
    want "bat: uses a folder given on the command line" "$out" "Marvel (Copy)"
    if [[ -f "$wgame2/dinput8.dll" ]]; then ok "bat: installs into a path with parentheses"; else no "bat: installs into a path with parentheses"; fi
    run_bat uninstall.bat "\"Z:\\$(wpath "$wgame2")\"" >/dev/null

    # 18. A library that only libraryfolders.vdf knows about.
    rm -rf "$wgame"
    out="$(run_bat install.bat)"
    want "bat: follows libraryfolders.vdf" "$out" "Marvel (Copy)"
    if [[ -f "$wgame2/dinput8.dll" ]]; then ok "bat: installed into the second library"; else no "bat: installed into the second library"; fi
    run_bat uninstall.bat "\"Z:\\$(wpath "$wgame2")\"" >/dev/null

    # 20. Marvel: Ultimate Alliance 2 - Alliance.exe where Marvel.exe would be.
    wmua2="$bat/steam/steamapps/common/Marvel - Ultimate Alliance 2"
    mkdir -p "$wmua2"
    : >"$wmua2/Alliance.exe"
    out="$(run_bat install.bat "\"Z:\\$(wpath "$wmua2")\"")"
    want "bat: accepts an Alliance.exe folder" "$out" "Marvel - Ultimate Alliance 2"
    want "bat: names MUA2 on install" "$out" "game:        Marvel: Ultimate Alliance 2"
    if [[ -f "$wmua2/dinput8.dll" ]]; then ok "bat: installed into the MUA2 folder"; else no "bat: installed into the MUA2 folder"; fi
    if cmp -s "$wmua2/dinput8.dll" "$dll"; then ok "bat: the DLL is the built one there too"; else no "bat: the DLL is the built one there too"; fi
    run_bat uninstall.bat "\"Z:\\$(wpath "$wmua2")\"" >/dev/null
    if [[ ! -f "$wmua2/dinput8.dll" ]]; then ok "bat: removed it again"; else no "bat: removed it again"; fi

    # 21. With only MUA2 installed, the batch installer finds it with no
    #     argument - the path a MUA2 user actually takes.
    rm -rf "$wgame2"
    out="$(run_bat install.bat)"
    want "bat: finds MUA2 with no argument" "$out" "Marvel - Ultimate Alliance 2"
    want "bat: names MUA2 on detection" "$out" "game:        Marvel: Ultimate Alliance 2"
    if [[ -f "$wmua2/dinput8.dll" ]]; then ok "bat: installed into MUA2 by detection"; else no "bat: installed into MUA2 by detection"; fi
    out="$(run_bat uninstall.bat)"
    want "bat: names MUA2 on uninstall" "$out" "game:        Marvel: Ultimate Alliance 2"
fi

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[[ $fail -eq 0 ]]
