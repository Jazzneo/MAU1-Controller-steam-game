#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (c) 2026 Ultimate Alliance Controller Patch contributors
#
# Build the release zip: dist/UltimateAlliance_ControllerPatch-<version>.zip
#
#   ./make-release.sh
#
# The zip holds the DLL, the default config, the installers and README.txt,
# and nothing else.  After writing it the script checks itself: archive
# integrity, exact file list, the DLL inside the zip is the built one byte for
# byte, the batch files kept their CRLF line endings, and the shell scripts
# still parse.
#
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
dist="$here/dist"

die() {
    printf 'error: %s\n' "$*" >&2
    exit 1
}
note() { printf '%s\n' "$*"; }

version="$(sed -n 's/^#define MUA_PATCH_VERSION "\([^"]*\)"$/\1/p' "$here/src/dinput8.c")"
[[ -n "$version" ]] || die "no MUA_PATCH_VERSION in src/dinput8.c"

dll="$dist/dinput8.dll"
[[ -f "$dll" ]] || die "dist/dinput8.dll is missing - run ./src/build.sh first"
grep -aqE 'MUA1 Controller Patch|Ultimate Alliance Controller Patch' "$dll" || die "dist/dinput8.dll is not the patch DLL"

dll_desc="$(file -b "$dll" 2>/dev/null || echo PE32+)"
case "$dll_desc" in
PE32+*) ;;
*) die "dist/dinput8.dll is not a 64-bit Windows DLL: $dll_desc" ;;
esac

# A stale DLL is the one mistake this script can make silently, so say it.
stale="$(find "$here/src" \( -name '*.c' -o -name '*.h' \) -newer "$dll" -print -quit)"
if [[ -n "$stale" ]]; then
    note "warning: src/$(basename "$stale") is newer than dist/dinput8.dll"
    note "         run ./src/build.sh first if you changed the sources"
fi

printf '== installer tests ==\n'
if [[ -z "${PROTON:-}" ]]; then
    note "PROTON is not set: the Windows installer tests are skipped"
    note "  PROTON=\"/path/to/proton\" $0   runs them too"
fi
bash "$here/test/test_installer.sh"

files=(dinput8.dll dinput8.ini install.bat uninstall.bat install.sh uninstall.sh README.txt LICENSE)

for f in "${files[@]}"; do
    src="$here/$f"
    [[ "$f" == dinput8.dll ]] && src="$dll"
    [[ -f "$src" ]] || die "missing $f"
done

# README.md and README.txt are separate documents and nothing else checks that
# they agree, so a release naming the wrong version, or a launch option that
# drifted out of one of them, would only be found by a user.
for f in "$here/README.md" "$here/README.txt"; do
    grep -qF "$version" "$f" || die "$(basename "$f") does not name version $version"
    grep -qF 'WINEDLLOVERRIDES="dinput8=n,b"' "$f" ||
        die "$(basename "$f") does not document the WINEDLLOVERRIDES launch option"
done

# The download ships the licence, so it has to be the GPL itself.  A restriction
# edited into the text is no longer GPL-2.0 - and a grep for the title would not
# notice, so this compares the whole file.
licence_sha=edaef632cbb643e4e7a221717a6c441a4c1a7c918e6e4d56debc3d8739b233f6
got_sha="$(sha256sum "$here/LICENSE" | cut -d' ' -f1)"
[[ "$got_sha" == "$licence_sha" ]] ||
    die "LICENSE is not the GPL-2.0 text (sha256 $got_sha) - it should match gnu.org/licenses/old-licenses/gpl-2.0.txt"
for f in "$here/README.md" "$here/README.txt"; do
    grep -qF 'GPL-2.0' "$f" || die "$(basename "$f") does not name the licence"
done

# The two installers carry the same game list in different languages - a table
# in bash, repeated `if exist` lines in batch.  A game added to one and not the
# other would silently stop working on that platform.
game_exes="$(sed -n 's/^game_exes=(\(.*\))$/\1/p' "$here/install.sh")"
[[ -n "$game_exes" ]] || die "could not read game_exes from install.sh"
[[ -f "$here/RELEASE_NOTES.md" ]] || die "RELEASE_NOTES.md is missing"
app_ids="$(sed -n 's/^game_appids=(\(.*\))$/\1/p' "$here/install.sh")"
[[ -n "$app_ids" ]] || die "could not read game_appids from install.sh"
for id in $app_ids; do
    grep -qF "$id" "$here/RELEASE_NOTES.md" ||
        die "RELEASE_NOTES.md does not mention app id $id"
done
for exe in $game_exes; do
    grep -Eq '^[[:space:]]*if exist "[^"]*\\'"$exe"'"' "$here/install.bat" ||
        die "install.bat has no 'if exist' check for $exe"
done

name="UltimateAlliance_ControllerPatch-$version"
zip="$dist/$name.zip"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

stage="$tmp/$name"
mkdir -p "$stage"
for f in "${files[@]}"; do
    src="$here/$f"
    [[ "$f" == dinput8.dll ]] && src="$dll"
    cp "$src" "$stage/$f"
done

# Windows tools want CRLF; bash and the log want LF.  The repository keeps
# both LF and the zip gets what each platform expects.
for f in install.bat uninstall.bat README.txt; do
    sed -i 's/\r*$/\r/' "$stage/$f"
done
for f in install.sh uninstall.sh; do
    sed -i 's/\r*$//' "$stage/$f"
done
chmod 644 "$stage"/*
chmod 755 "$stage/install.sh" "$stage/uninstall.sh"

rm -f "$zip"
(cd "$tmp" && zip -r -q "$zip" "$name") || die "zip failed"

# --- check what was just written -------------------------------------------

unzip -tqq "$zip" >/dev/null || die "the archive does not pass its own integrity test"

mapfile -t entries < <(unzip -Z1 "$zip")
contains() {
    local want="$1" entry
    for entry in "${entries[@]}"; do
        [[ "$entry" == "$want" ]] && return 0
    done
    return 1
}

for f in "${files[@]}"; do
    contains "$name/$f" || die "the archive is missing $name/$f"
done
for entry in "${entries[@]}"; do
    [[ "$entry" == "$name/" ]] && continue
    case "$entry" in
    "$name"/*) ;;
    *) die "unexpected entry in the archive: $entry" ;;
    esac
    case "$entry" in
    *.pdb | *.lib | *.exp | *.bak | *.log | */.git* | */src/* | */test/*)
        die "unexpected entry in the archive: $entry"
        ;;
    esac
done

unzip -p "$zip" "$name/dinput8.dll" | cmp -s - "$dll" ||
    die "the DLL inside the archive is not the one that was built"

mkdir -p "$tmp/x"
unzip -q "$zip" -d "$tmp/x"
x="$tmp/x/$name"

# Every LF in a batch file must be preceded by a CR, and none in a script.
for f in install.bat uninstall.bat README.txt; do
    lf="$(wc -l <"$x/$f")"
    cr="$(tr -cd '\r' <"$x/$f" | wc -c)"
    [[ "$lf" -eq "$cr" ]] || die "$f did not keep CRLF line endings ($cr CR for $lf lines)"
done
for f in install.sh uninstall.sh; do
    cr="$(tr -cd '\r' <"$x/$f" | wc -c)"
    [[ "$cr" -eq 0 ]] || die "$f has CRLF line endings; bash will not run it"
    bash -n "$x/$f" || die "$f has a syntax error"
done

note ""
note "wrote $zip"
note "  $(stat -c %s "$zip") bytes"
note "  sha256 $(sha256sum "$zip" | awk '{print $1}')"
note ""
unzip -l "$zip"
