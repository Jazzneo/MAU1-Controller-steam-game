#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Copyright (c) 2026 Ultimate Alliance Controller Patch contributors
#
# Build Ultimate Alliance Controller Patch.
#
#   ./src/build.sh              build dist/dinput8.dll and run the logic tests
#   ./src/build.sh --test-only  run the logic tests only
#
# A Windows x86-64 toolchain is required for the DLL:
#   * zig                  (recommended; `zig cc` needs nothing else)
#   * x86_64-w64-mingw32-gcc
# Set ZIG=/path/to/zig if zig is not on PATH.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(dirname "$here")"
dist="$root/dist"
sources=("$here/dinput8.c" "$here/mua_mapping.c" "$here/mua_config.c")

test_only=0
if [[ "${1:-}" == "--test-only" ]]; then
    test_only=1
fi

# ---------------------------------------------------------------- host tests
host_cc="${HOST_CC:-cc}"
printf '== logic tests ==\n'
"$host_cc" -std=c11 -O2 -Wall -Wextra -Wno-unused-parameter \
    -o "$root/.test_logic" \
    "$root/test/test_logic.c" "$here/mua_mapping.c" "$here/mua_config.c"
"$root/.test_logic" "$root/dinput8.ini"
rm -f "$root/.test_logic"

if [[ $test_only -eq 1 ]]; then
    exit 0
fi

# ------------------------------------------------------------- windows build
zig_bin=""
mingw_bin=""

if [[ -n "${ZIG:-}" ]]; then
    zig_bin="$ZIG"
elif command -v zig >/dev/null 2>&1; then
    zig_bin="$(command -v zig)"
elif command -v x86_64-w64-mingw32-gcc >/dev/null 2>&1; then
    mingw_bin="$(command -v x86_64-w64-mingw32-gcc)"
else
    cat >&2 <<'EOF'
error: no Windows cross compiler found.

  Install zig (no root needed):
      https://ziglang.org/download/   -> unpack, then:
      ZIG=/path/to/zig ./src/build.sh

  or install mingw-w64 (package: mingw64-gcc on Fedora,
  gcc-mingw-w64-x86-64 on Debian/Ubuntu).
EOF
    exit 1
fi

mkdir -p "$dist"
common=(-shared -O2 -std=c11 -Wall -Wextra -Wno-unused-parameter
        -o "$dist/dinput8.dll" "${sources[@]}" "$here/dinput8.def")

# No `|| fallback` here on purpose: a host-targeted build would still be called
# dinput8.dll, install cleanly, and then never load in the game.  Fail loudly
# instead of producing a plausible wrong artifact.
if [[ -n "$zig_bin" ]]; then
    printf '== building dinput8.dll with zig cc (x86_64-windows-gnu) ==\n'
    "$zig_bin" cc -target x86_64-windows-gnu "${common[@]}"
else
    printf '== building dinput8.dll with mingw-w64 ==\n'
    "$mingw_bin" "${common[@]}"
fi

# Verify the artifact really is a 64-bit Windows DLL.
if command -v file >/dev/null 2>&1; then
    desc="$(file -b "$dist/dinput8.dll")"
    case "$desc" in
    PE32+*DLL*) ;;
    *)
        echo "error: build produced the wrong kind of file: $desc" >&2
        rm -f "$dist/dinput8.dll"
        exit 1
        ;;
    esac
else
    if [[ "$(head -c 2 "$dist/dinput8.dll")" != "MZ" ]]; then
        echo "error: build produced something that is not a PE image" >&2
        rm -f "$dist/dinput8.dll"
        exit 1
    fi
fi

# The linker drops an import library and a PDB next to the DLL.  Neither belongs
# in a distributed mod, and the PDB embeds absolute build paths.
rm -f "$dist/dinput8.lib" "$dist/dinput8.exp" "$dist/dinput8.pdb"

printf 'built %s (%s)\n' "$dist/dinput8.dll" "$(file -b "$dist/dinput8.dll" 2>/dev/null || echo PE32+)"

# ------------------------------------------------- optional Proton smoke test
# Runs the DLL the way the game will: under Wine/Proton, through the same
# DirectInput calls, checking the product GUID the game matches on.  Opt in
# with:  PROTON="/path/to/proton" ./src/build.sh
if [[ -n "${PROTON:-}" ]]; then
    printf '== proton harness ==\n'
    work="${MUA_PROTON_WORK:-/tmp/mua_proton_test}"
    prefix="${PROTON_PREFIX:-/tmp/mua_proton_pfx}"
    rm -rf "$work"
    mkdir -p "$work" "$prefix"
    cp "$dist/dinput8.dll" "$root/dinput8.ini" "$work/"
    if [[ -n "$zig_bin" ]]; then
        "$zig_bin" cc -target x86_64-windows-gnu -O2 -std=c11 \
            -o "$work/harness.exe" "$root/test/wine_harness.c"
    else
        "$mingw_bin" -O2 -std=c11 -o "$work/harness.exe" "$root/test/wine_harness.c"
    fi
    # `proton run` does not pass the child's console output through, so the
    # harness writes harness_report.txt and the result is read back from there.
    (
        cd "$work"
        WINEDLLOVERRIDES="dinput8=n,b" \
        STEAM_COMPAT_CLIENT_INSTALL_PATH="${STEAM_COMPAT_CLIENT_INSTALL_PATH:-$HOME/.steam/steam}" \
        STEAM_COMPAT_DATA_PATH="$prefix" \
        "$PROTON" run ./harness.exe || true
    )
    if [[ ! -f "$work/harness_report.txt" ]]; then
        echo "error: the proton harness produced no report - it did not run" >&2
        exit 1
    fi
    cat "$work/harness_report.txt"
    if ! grep -q '^RESULT: PASS' "$work/harness_report.txt"; then
        echo "error: proton harness failed" >&2
        exit 1
    fi
fi
