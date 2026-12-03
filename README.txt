Ultimate Alliance Controller Patch 1.3.4
========================================

Controller support for Marvel: Ultimate Alliance (Steam 433300) and Marvel:
Ultimate Alliance 2 (Steam 433320) on Steam Deck, Xbox, Steam Controller,
DualShock/DualSense and Switch Pro pads.

This is a drop-in dinput8.dll plus one config file.  It adds no services, no
launcher and no background process.

Both games are supported.  Marvel: Ultimate Alliance 2's Alliance.exe imports
the same DirectInput function and carries the same controller layout tables and
product GUIDs, so it is the same patch; the installers look for either
Marvel.exe or Alliance.exe.


WHAT IT FIXES
-------------

The game is a DirectInput title with its own table of controller layouts, and
it picks one from the product GUID the controller reports.  Only its wired
Xbox 360 entry is mapped correctly.  A pad it does not recognise - a DualSense,
a Switch Pro Controller, a wireless 360 pad, or the virtual pad Steam Input
creates - lands in a generic layout, which is why the face buttons come out
shuffled (A and X swapped) and the triggers do nothing.

The DLL answers the game's DirectInput calls and presents a wired Xbox 360
pad: same name, same product GUID, same axis/button/POV shape.  The game then
uses its working layout.  Every modern controller reaches the game through
Steam Input (or DS4Windows on Windows) as an Xbox pad, so one translation
covers all of them.


FILES
-----

  dinput8.dll    the patch itself
  dinput8.ini    settings - profile, deadzones, remapping
  install.bat    Windows installer (double-click)
  uninstall.bat  removes it again (Windows)
  install.sh     Linux / Steam Deck installer
  uninstall.sh   removes it again (Linux)
  README.txt     this file
  LICENSE        GPL-2.0, with the warranty and liability terms


INSTALL ON WINDOWS
------------------

  1. Double-click install.bat.

     It looks for the game through Steam's registry entry and library
     folders.  If it cannot find it, drag the game folder (the one holding
     Marvel.exe or Alliance.exe) into the window and press Enter.

  2. Start the game from Steam as usual.  No launch options are needed.

  If Windows refuses to write the files, right-click install.bat and choose
  "Run as administrator" - a Steam library under Program Files can need it.


INSTALL ON LINUX / STEAM DECK
-----------------------------

  1. Open a terminal in this folder and run:

         bash install.sh

     Use "bash" even if the file looks executable: a zip made on Windows
     loses the executable bit.  On a Steam Deck: switch to Desktop Mode,
     open Konsole in this folder, run the same command.

  2. In Steam: right-click the game, then
     Properties > General > Launch Options, and paste:

         WINEDLLOVERRIDES="dinput8=n,b" %command%

     This is required under Proton/Wine.  Without it Wine uses its own
     dinput8 and the patch never loads.

  3. Start the game.

  The installer finds the game by reading your Steam libraries, so it does not
  matter where you unpacked this zip.  For a non-Steam copy (GOG, a manual Wine
  prefix) name the folder that holds the game's exe:

         bash install.sh "/path/to/Marvel - Ultimate Alliance"


CHECKING THAT IT WORKS
----------------------

After the first launch, dinput8.log appears next to the game's exe.  It should
contain:

    pad: product-guid {028E045E-0000-0000-0000-504944564944}

That GUID is the one the game matches to choose its correct button layout.
If the file is not there at all, the DLL was not loaded - on Linux that almost
always means the launch option is missing or mistyped.


PICKING A PROFILE
-----------------

Open dinput8.ini and change one line:

    Profile = xbox360

  xbox360         default; right for Steam Deck, Xbox, Steam Controller,
                  DualShock/DualSense and loose gamepads
  nintendo        identical except A/B and X/Y are swapped, for a pad with
                  Nintendo's labels printed on it
  xboxone, ps4, steamdeck, steamcontroller, generic
                  accepted aliases of xbox360

Every profile reports the same device to the game - the wired 360 pad.  That
is deliberate: claiming anything else is exactly what makes the game shuffle
the buttons.  A profile only changes how your pad's face buttons are read.

Other settings, all explained inside the file:

  Slots           1    virtual pads to report; 4 for four-player local co-op
  AlwaysPresent   1    keep the pad available if it is connected after launch
  LeftDeadzone    2000 raise if the hero drifts on his own
  RightDeadzone   2000 same for the camera stick
  AxisRange       0, 65535   try -32767, 32767 if the sticks behave oddly
  ButtonOrder     ...  remap buttons; the only remapping the game allows
  Dpad            POV  set to Buttons if the D-pad does nothing
  InvertX/Y/RX/RY 0    flip one axis direction

The game reads both triggers from a single combined Z axis, which is the only
form it understands; there is deliberately no setting for a split trigger.


IF SOMETHING IS WRONG
---------------------

A and X are swapped, or the layout is scrambled
    The game is falling back to its generic table.  Reinstall the current
    dinput8.dll and check that dinput8.log names the product GUID above.  If
    you edited ButtonOrder, put the shipped default back first.

Nothing changed at all
    No dinput8.log next to the game's exe (Marvel.exe or Alliance.exe) means
    the DLL is not loaded.  On Linux check the WINEDLLOVERRIDES launch option;
    on Windows check that dinput8.dll really sits beside it.

The D-pad does nothing
    Replace these two lines together:
        Dpad = Buttons
        ButtonOrder = A,B,X,Y,LB,RB,BACK,START,LS,RS,NONE,NONE,DPAD_UP,DPAD_DOWN,DPAD_LEFT,DPAD_RIGHT

A trigger does nothing
    The pad is not delivering it through XInput.  Check that Steam Input (or
    DS4Windows) is running and the controller is in Gamepad mode.

No rumble
    The PC release does not drive rumble through DirectInput.  Nothing here
    can restore it.

Send dinput8.log with any problem report.  It records the profile, the device
identity, the mapping and the interface variant the game asked for.


UNINSTALL
---------

  Windows:  double-click uninstall.bat
  Linux:    bash uninstall.sh

Both remove dinput8.dll, dinput8.ini and dinput8.log, and put back a
dinput8.dll that was there before.  On Linux, also clear the launch option.


LICENCE
-------

GPL-2.0, version 2 only - not "or later" - free and open source.  Use it,
change it, share it and ship your own build; anyone passing on a changed
version has to use the same licence and include the source.  The author sells
nothing and makes no money from this patch - no price, no paid build, no "pro"
version - though the GPL does let anyone redistribute it, even for a fee.

Use it at your own risk.  There is no warranty of any kind, and no liability
for a game that stops working, lost saves, a broken Steam or Proton setup or
anything else that follows from installing it - sections 11 and 12 of the
licence.  Back up your saves first.  The full text is in LICENSE.

Copyright (c) 2026 Ultimate Alliance Controller Patch contributors.  The
complete source, including the code that builds dinput8.dll, is at
https://github.com/Jazzneo/MAU1-Controller-steam-game
