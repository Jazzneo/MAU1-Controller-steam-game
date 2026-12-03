# Ultimate Alliance Controller Patch

Controller support for **Marvel: Ultimate Alliance** (Steam **433300**) and
**Marvel: Ultimate Alliance 2** (Steam **433320**) on Steam Deck, Xbox, Steam
Controller, PlayStation and Nintendo pads.

It is a drop-in `dinput8.dll` plus a config file. Nothing is overwritten except
the patch's own two files, and the uninstallers put everything back.

**[Download a release](../../releases)** — the zip holds the DLL, the default
config and an installer for Windows and for Linux.

This is an unofficial, fan-made patch. It contains no game files and is not
associated with the game's developers or publishers.

> **Status:** 1.3.0 added Marvel: Ultimate Alliance 2, which runs the same
> controller code and the same layout tables as the first game — see below.
> 1.3.2 put the project under GPL-2.0, 1.3.3 named the copyright holder and
> the source, and 1.3.4 states it as GPL-2.0 only and writes what changed on
> each release. 1.2.1 was confirmed in the first game; MUA2 still needs a
> hands-on check. The mapping, the config, the DLL and both installers are
> tested (see *What has been verified* at the end).

---

## Marvel: Ultimate Alliance 2

The 2016 re-release (`Alliance.exe`, Steam 433320) runs the same controller
code. It imports exactly one function from `DINPUT8.dll` —
`DirectInput8Create`, with no XInput anywhere in it — and it carries the same
seven `kPC_*` layout tables and the same fourteen product GUIDs as `Marvel.exe`,
including the wired 360's `{028E045E-0000-0000-0000-504944564944}`. Reporting
that identity is what fixes both games, so this patch covers MUA2 as well.

Both installers accept either game: they look for `Marvel.exe` or
`Alliance.exe`, and both name the game they found. The Linux installer reads
Steam's app manifests for 433300 and 433320; the Windows one uses Steam's
registry entry and every library in `libraryfolders.vdf`. With both games
installed and no folder named, the Linux installer lists them and asks, and the
Windows one takes the first it finds and prints its path.

---

## Why the game needs a patch

`Marvel.exe` imports exactly one function from `DINPUT8.dll`:
`DirectInput8Create`. There is no XInput code in the game at all — it is a
DirectInput title, and its DirectInput button layout is not the standard one.

The engine keeps a table of controller layouts and picks one from what the
device claims to be:

```
kPC_Xbox360_Default      kPC_Xbox360_Wireless
kPC_XboxOne_Default      kPC_XboxOne_Default_Win10
kPC_PS4_Default          kPC_USB_Nyko_Airflo_13Buttons
kPS2_SmartJoy_12Buttons  kPS2_Pelican_16Buttons ...
```

Only the wired Xbox 360 entry is mapped correctly. Anything else — a wireless
360 pad, a DualSense, a Switch Pro Controller, or the virtual pad Steam Input
creates — lands in a layout the game reads wrongly. In practice that means
shuffled face buttons and triggers that do nothing, with no way to remap them
in-game.

The patch fixes the cause rather than the symptom: it answers
`DirectInput8Create` itself and hands the game a device that is, as far as the
game can tell, a **wired Microsoft Xbox 360 Controller for Windows** — product
name, vendor/product ID, axis count, button count, POV hat and combined trigger
axis all match. The game then picks its working layout. Steam Input, Proton and
DS4Windows expose every modern controller as XInput, so one translation covers
every controller listed above.

---

## Install

Two ways in: use the release zip on either platform, or build the DLL and
install from this repository.

### From the release zip

* **Windows** — double-click `install.bat`. It finds the game through Steam's
  registry entry and its `libraryfolders.vdf`, copies the two files in, and
  keeps a `dinput8.dll` that was already there as `dinput8.dll.bak`. No launch
  options and no registry changes are needed. Double-click `uninstall.bat` to
  undo it.
* **Linux / Steam Deck** — `bash install.sh`. It reads the Steam libraries, so
  the zip can be unpacked anywhere, and it prints the launch option to paste.
  `bash uninstall.sh` undoes it. Use `bash`, not `./`: a zip made on Windows
  loses the executable bit and a file manager will not run it without it.

Both installers find the game the same way (Steam's registry entry on Windows,
`libraryfolders.vdf` on Linux), put back a foreign `dinput8.dll` instead of
losing it, and never overwrite an existing `dinput8.ini`. Both take a folder as
an argument for a copy Steam does not know about, and both refuse a folder that
has neither game's exe in it.

### Steam Deck / Linux (Proton)

1. Build the DLL (once):

   ```bash
   cd "MUA1_ControllerPatch"
   ZIG=/path/to/zig ./src/build.sh
   ```

   `zig`, `x86_64-w64-mingw32-gcc` or any mingw-w64 toolchain works. If
   `dist/dinput8.dll` already exists you can skip this step.

2. Install it next to the game:

   ```bash
   ./install.sh                     # finds the game itself
   ./install.sh "/path/to/game"     # or say where it is
   ```

3. In Steam: right-click the game → **Properties → General → Launch Options**,
   and set:

   ```
   WINEDLLOVERRIDES="dinput8=n,b" %command%
   ```

   This is required under Proton/Wine: without it, Wine prefers its own built-in
   `dinput8` and never loads the one in the game folder.

4. Launch the game. `dinput8.log` appears next to the game's exe.

**Steam Deck note:** leave Steam Input's controller template on the normal
**Gamepad** layout. Steam Input turns the Deck's controls into an Xbox 360 pad
and the patch takes it from there. Do not switch the template to
keyboard-and-mouse; that is a different workaround and not what this does.

### Windows

1. Copy `dist/dinput8.dll` and `dinput8.ini` next to the game's exe
   (`Marvel.exe` or `Alliance.exe`; in the zip both sit at the top level), or
   run `install.bat` from this folder — it falls back to `dist\` for the DLL.
2. Launch normally — no launch options or registry changes are needed.

---

## Pick your controller profile

Open `dinput8.ini` and change one line:

```ini
Profile = xbox360
```

| Controller | `Profile` | Effect |
| --- | --- | --- |
| Anything with Xbox-style labels | `xbox360` | Default — right for Steam Deck, Xbox, Steam Controller, DualShock/DualSense and loose gamepads. |
| Switch Pro / Joy-Con | `nintendo` | Identical, except A/B and X/Y are swapped so the labels match the plastic. |

The other names — `xboxone`, `ps4`, `steamdeck`, `steamcontroller`, `generic` —
are accepted and behave exactly like `xbox360`; they exist so the file can be set
by controller name.

**Read this before choosing:** in practice a profile changes one thing — whether
the face buttons are treated as Nintendo-labelled. Every profile reports the
same device and the same shape: the wired Xbox 360 pad, 5 axes, 10 buttons, one
POV hat, and both triggers combined on Z. That is deliberate. The game keeps its
own table of product GUIDs and picks its button layout by matching one; the 360
entry is the only one it maps correctly, so claiming anything else is exactly
what makes it swap A and X. A profile also cannot make XInput see a controller
XInput cannot see. A DualSense or Switch Pro connected to a Windows PC *without*
Steam Input or DS4Windows will not reach this patch at all. Under Steam
(including Steam Deck and Proton) Steam Input already presents those pads as
Xbox 360 pads, so `xbox360` — the default — is the right choice there for every
controller. Choose `nintendo` only if the buttons on your pad are printed with
Nintendo's labels.

Other settings worth knowing (all documented inline in the file):

| Key | Default | What it does |
| --- | --- | --- |
| `Slots` | `1` | Virtual pads to report. Set `4` for four-player local co-op. |
| `AlwaysPresent` | `1` | Keep the pad available if connected after launch. |
| `LeftDeadzone` / `RightDeadzone` | `2000` | Raise if the hero drifts; lower if small movements are ignored. |
| `AxisRange` | `0, 65535` | Try `-32767, 32767` if the sticks behave oddly. |
| `ButtonOrder` | Xbox order | Reorder or remap buttons; the only remapping the game allows. |
| `Dpad` | `POV` | Set `Buttons` if the D-pad does nothing (see below). |
| `InvertX/Y/RX/RY` | `0` | Flip a single axis direction. |

The axis and button counts the game is told about are derived from the mapping,
so they can never disagree with it.

**Upgrading from 1.2.0:** `TriggerThreshold`, and the `LT`/`RT` axis and button
values, are gone. The game reads both triggers from one combined Z axis, so a
single-trigger setting could only ever produce a stuck trigger. A 1.2.0 `.ini`
still loads — those four lines are reported as ignored in the log and the patch
falls back to the combined axis — but you can simply delete them, or delete the
file to take the new default.

---

## Troubleshooting

**A and X are swapped, or the whole layout is scrambled.** That is the game
falling back to its generic DirectInput table because it did not recognise the
device. Versions 1.2.1 and later fix the cause: the DLL reports the 360 pad's
real product GUID, `{028E045E-0000-0000-0000-504944564944}`, which is the value
both executables match against the table inside themselves. Reinstall the current
`dist/dinput8.dll`, and check that the log says `vid=045E pid=028E`. If you have
been experimenting with `ButtonOrder`, put it back to the shipped default first.

**Nothing changed at all.** Check that `dinput8.log` was created next to the
game's exe. If it was not, the DLL is not being loaded — on Proton that almost
always means the launch option from step 3 is missing or mistyped.

**Buttons are still shuffled.** Set `Profile` to match the controller in your
hands, then relaunch. The log records the profile and the interface variant
(`ansi` or `wide`) the game used.

**Triggers do nothing, or a trigger is stuck on.** The game reads both triggers
from the single Z axis, which is the only form it understands, so this patch
always reports them that way and there is nothing to configure. If a trigger
does nothing at all, the pad is not delivering it through XInput — check that
Steam Input (or DS4Windows) is running and the controller is in Gamepad mode.
An `AxisZ = LT` or `TriggerThreshold` line left over from an older version is no
longer supported; the log reports it as an ignored key.

**The D-pad does nothing.** Replace these two lines together:

```ini
Dpad = Buttons
ButtonOrder = A,B,X,Y,LB,RB,BACK,START,LS,RS,NONE,NONE,DPAD_UP,DPAD_DOWN,DPAD_LEFT,DPAD_RIGHT
```

That advertises 16 buttons instead of 10, which is what some pad drivers expect.

**The hero drifts on its own.** Raise `LeftDeadzone` / `RightDeadzone` in steps
of 1000.

**No rumble.** Marvel: Ultimate Alliance does not drive rumble through
DirectInput on PC; this is not something the patch can restore.

Send `dinput8.log` with any problem report — it records the profile, device
identity, mapping, and the interface variant the game asked for.

---

## Uninstall

```bash
./uninstall.sh                   # finds the game itself
./uninstall.sh "/path/to/game"
```

Removes `dinput8.dll`, `dinput8.ini` and `dinput8.log`, and restores any
`dinput8.dll.bak` that the installer saved. Then clear the launch option. On
Windows, double-click `uninstall.bat` (it is `install.bat /u`); or just delete
the files by hand.

---

## How it works

```
Steam Input / Proton / DS4Windows
        │  every controller looks like an XInput pad
        ▼
   dinput8.dll  (this patch)
        │  XInputGetState  →  normalise (deadzone, Y flip, button swaps)
        │                  →  scale into DIPROP_RANGE
        ▼
   IDirectInputDevice8W  "Controller (XBOX 360 For Windows)"
        │  DIJOYSTATE: X/Y left stick, Z = LT+RT, Rx/Ry right stick,
        │              1 POV hat, 10 buttons
        ▼
     Marvel.exe  →  kPC_Xbox360_Default layout
```

Implementation notes:

* `Marvel.exe` imports only `DirectInput8Create`, so the DLL exports only that
  one symbol; nothing else in the game's import table can be disturbed.
* Device identity is not decoration. The executable carries its own table of
  DirectInput **product GUIDs** — `{028E045E-…}` wired 360 pad,
  `{02A1045E-…}`/`{02D1045E-…}`/`{02FF045E-…}` Xbox One, `{05C4054C-…}`
  DualShock 4, `{11FF28DE-28DE-…}` Steam Controller, plus a few generics — and
  chooses the button layout by matching that value. Windows packs those GUIDs as
  `Data1 = (PID << 16) | VID` with `PIDVID` in the last six bytes of `Data4`
  (which is why the 360 pad reads `{028E045E-0000-0000-0000-504944564944}` and
  not `{028E045E-0000-0000-5049-445649440000}`); a GUID that is merely
  *shaped* like a device matches nothing and drops the game into a generic
  layout where **A and X are swapped**. `mua_product_guid()` builds the exact
  bytes and is unit tested against the values found in the executable.
* Because that table has one entry that provably works, every profile reports
  the same 360 identity; profiles only change how the pad is read. `VendorId`
  and `ProductId` remain in the INI for experiments.
* The game is an **ANSI** build, so both interface variants are served properly.
  Every string-bearing struct (`DIDEVICEINSTANCE`, `DIDEVICEOBJECTINSTANCE`) is
  dispatched on the caller's own `dwSize` and filled in the matching char or
  `WCHAR` layout — including `GetObjectInfo`, which a mismatch would otherwise
  overrun by 260 bytes.
* The COM vtables come from `dinput.h` with designated initialisers, so method
  order cannot drift from the real interfaces. `IDirectInput7` is deliberately
  *not* advertised: its slot 9 is `CreateDeviceEx` where `IDirectInput8` has
  `EnumDevicesBySemantics`, so pretending to support it would be a
  type-confusion crash waiting to happen. Callers get `E_NOINTERFACE`.
* The DLL is fully standalone — it never loads the system `dinput8.dll`, so
  there is no way for a Wine native override to make it recurse into itself.
* A poll is never allowed to fail. If the pad is missing or the game polls
  before `Acquire`, the device reports a neutral state instead of an error.
* An axis the profile does not use reports `0`, as the DirectInput contract
  requires — not its centre value, which would read as a stuck trigger.
* `LoadLibrary` is kept out of `DllMain` to avoid the loader lock; XInput is
  resolved on the first `DirectInput8Create` call.
* All mapping and config logic lives in `src/mua_mapping.c` and
  `src/mua_config.c`, which contain no Windows calls at all — that is what makes
  them testable off-Windows.

---

## Packaging a release

`./make-release.sh` writes `dist/UltimateAlliance_ControllerPatch-1.3.4.zip`: the DLL, the
default config, both installers, both uninstallers, `README.txt` and
`LICENSE`, and nothing else. It runs the installer tests first, then checks the archive it
wrote — the file list, the line endings, and the DLL byte for byte.

The GitHub workflow does the same on a tag and attaches the zip to the release.
The release page text comes from `RELEASE_NOTES.md`, and the attached zip is the
one CI built from the tag rather than the copy in `dist/`, so the two are not
byte-identical.

```bash
git tag v1.3.4 && git push origin v1.3.4
```

A tag that disagrees with `MUA_PATCH_VERSION` in `src/dinput8.c` fails the build
rather than publishing a zip whose name does not match its contents.

---

## What has been verified

* The mapping core: **316 unit assertions**, covering all seven profiles, the
  INI parser, deadzones, combined triggers, POV encoding, the Nintendo swap, derived
  capability counts, and the shipped `dinput8.ini` (every key parses, no typos).
* The DLL: builds warning-free with `-Wall -Wextra`, is a PE32+ x86-64 DLL, and
  exports exactly `DirectInput8Create`. Compile-time assertions pin every
  `DIJOYSTATE` offset the enumeration path hands out, and pin the ANSI/Wide
  struct sizes the interface dispatch depends on. `build.sh` verifies the
  artifact really is a Windows DLL and refuses to install a host binary.
* The DLL **under Proton 10**, the runtime the game actually uses:
  `PROTON=/path/to/proton ./src/build.sh` builds a Windows console harness and
  runs it in a real Wine prefix. **94 checks** pass there — both interface
  variants, the product GUID byte-for-byte
  (`{028E045E-0000-0000-0000-504944564944}`, the value the executable matches),
  button instances 1-4 named A/B/X/Y, 5 axes / 10 buttons / 1 POV,
  `DIPROP_GUIDANDPATH`, and the exact wired-360 rest state.
* **The installers, end to end.** `test/test_installer.sh` runs **81 checks**
  against a fake Steam installation with its own `HOME` and libraries — 46 of
  them on Linux alone, the other 35 driving the batch installers through Wine.
  Both games are covered on both platforms: a folder holding `Alliance.exe` is
  installed into and cleaned out exactly like one holding `Marvel.exe`.
  It finds the game (through `libraryfolders.vdf`, through the main library, or as a
  named folder), installs, re-installs without touching the user's config, backs
  up and restores a foreign DLL, discards a stale patch backup, and refuses a
  folder with neither `Marvel.exe` nor `Alliance.exe`, a missing DLL and an
  unknown option. The Windows
  batch is driven through Wine's `cmd` under Proton, including a library
  reachable only through the VDF and a folder whose name contains parentheses.
  It also runs for real in CI: a `windows-latest` job runs `install.bat` into
  a folder holding a fake `Marvel.exe`, then again into one holding a fake
  `Alliance.exe`, checks the files land and that the DLL is the built one,
  then runs `/u` and checks they are gone.
  `make-release.sh` runs the same tests before writing the zip (set `PROTON` to
  include the Windows half), then checks the zip's file list, line endings and
  DLL byte for byte.
* **In Marvel: Ultimate Alliance, with 1.2.0.** The patch loaded, `EnumDevices` reported the pad
  as *connected*, the game created our device and polled it through the
  **ANSI** interface, and the DLL unloaded cleanly. That run is also where the
  A/X swap was seen, and it is what ruled out the state path — the game polls
  `GetDeviceState`, so buffered delivery could not have been the cause.

The 1.2.1 run shows the fix arriving where it matters:
`pad: product-guid {028E045E-0000-0000-0000-504944564944}`
— the value the engine matches to choose its button table — and the game
creating the device over the ANSI interface. A log cannot show where the
buttons end up, so whether A and X now land where the prompts say is still a
hands-on check.

`GetObjectInfo` (object names and offsets) and the per-axis `DIPROP_RANGE`
override are exercised on every Proton run, not merely by inspection.

---

## Licence

**GPL-2.0, version 2 only** — not "or later". Copyright (c) 2026 Ultimate
Alliance Controller Patch contributors. The complete source, including the code
that builds `dinput8.dll`, is at
[github.com/Jazzneo/MAU1-Controller-steam-game](https://github.com/Jazzneo/MAU1-Controller-steam-game).

Free and open source, and it stays that way: you can use it, read it, change
it, share it and ship your own build, and anyone who passes on a changed
version has to do the same — same licence, source included.

The author sells nothing and makes no money from this patch: no price, no paid
build, no "pro" version. The GPL lets anyone redistribute it, including for a
fee, so you may see it on a paid disc or a paid download; that money does not
reach the author, and the GPL still stops anyone turning it into a closed,
proprietary fork.

No warranty of any kind, and no liability for a game that stops working, lost
saves, a broken Steam or Proton setup, or anything else that follows from
installing it — sections 11 and 12 of [LICENSE](LICENSE) are the warranty and
liability terms. Back up your saves first.

---

## Repository layout

```
src/                  the DLL, and the mapping/config core it shares with the tests
test/                 logic tests, the Proton harness, the installer tests
dist/                 the built dinput8.dll (the zip is a build product)
.github/workflows/    CI: build on Linux, run install.bat on Windows, release on a tag
install.bat,.sh       installers, also shipped inside the zip
make-release.sh       packages the zip and checks what it wrote
```

`dist/dinput8.dll` is committed on purpose, so a clone can be installed without
a Windows toolchain. Rebuilding it changes a few timestamp bytes in the PE
header, so expect a modified file after `./src/build.sh`.
