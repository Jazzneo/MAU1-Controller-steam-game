@echo off
rem SPDX-License-Identifier: GPL-2.0-only
rem Copyright (c) 2026 Ultimate Alliance Controller Patch contributors
rem =====================================================================
rem  Ultimate Alliance Controller Patch - Windows installer
rem
rem    install.bat                                  find the game, install
rem    install.bat "D:\Marvel - Ultimate Alliance"   install into that folder
rem    install.bat /u                               remove the patch again
rem
rem  Nothing is registered and nothing is installed outside the game
rem  folder: the DLL is copied next to the game's exe, and the game loads it by
rem  name.  Our own DLL is recognised by its size - the size of the file in
rem  this folder - in both directions, so a DLL of any other size is kept.
rem  The size test is used here and the string in the DLL on Linux because
rem  Wine's find/findstr do not search a binary, and real cmd.exe is not
rem  available to test against.
rem =====================================================================
setlocal EnableExtensions EnableDelayedExpansion
title Ultimate Alliance Controller Patch
set "HERE=%~dp0"
set "MODE=install"
set "ARG="
set "GAME="
set "SRC="
set "OURSIZE="
set "CURSIZE="
set "REMOVED="
set "RC=0"

:args
if "%~1"=="" goto :args_done
if /i "%~1"=="/u" (
    set "MODE=uninstall"
    shift
    goto :args
)
if /i "%~1"=="-u" (
    set "MODE=uninstall"
    shift
    goto :args
)
if /i "%~1"=="--uninstall" (
    set "MODE=uninstall"
    shift
    goto :args
)
if /i "%~1"=="/h" goto :usage
if /i "%~1"=="-h" goto :usage
if /i "%~1"=="--help" goto :usage
set "ARG=%~1"
shift
goto :args
:args_done

rem --- the files that do the work ---------------------------------------
set "SRC=!HERE!dinput8.dll"
if not exist "!SRC!" set "SRC=!HERE!dist\dinput8.dll"
if not exist "!SRC!" set "SRC="
if defined SRC for %%A in ("!SRC!") do set "OURSIZE=%%~zA"

rem --- a folder given on the command line -------------------------------
if not defined ARG goto :no_arg
if "!ARG:~-1!"=="\" set "ARG=!ARG:~0,-1!"
if exist "!ARG!\Marvel.exe" set "GAME=!ARG!"
if exist "!ARG!\Alliance.exe" set "GAME=!ARG!"
if not defined GAME (
    echo.
    echo error: "!ARG!" does not contain Marvel.exe or Alliance.exe
    echo        give the folder that holds the game's executable.
    set "RC=1"
    goto :finish
)
:no_arg
if defined GAME goto :have_game

rem --- where this file was unpacked, or where it was started from -------
if exist "!CD!\Marvel.exe" set "GAME=!CD!"
if not defined GAME if exist "!CD!\Alliance.exe" set "GAME=!CD!"
if not defined GAME if exist "!HERE!Marvel.exe" set "GAME=!HERE!"
if not defined GAME if exist "!HERE!Alliance.exe" set "GAME=!HERE!"
if not defined GAME if exist "!HERE!..\Marvel.exe" set "GAME=!HERE!.."
if not defined GAME if exist "!HERE!..\Alliance.exe" set "GAME=!HERE!.."
if defined GAME goto :have_game

rem --- Steam: the installation itself, then every library it lists ------
set "STEAM="
for /f "tokens=2,*" %%X in ('reg query "HKCU\Software\Valve\Steam" /v SteamPath 2^>nul') do set "STEAM=%%Y"
if not defined STEAM for /f "tokens=2,*" %%X in ('reg query "HKLM\SOFTWARE\WOW6432Node\Valve\Steam" /v InstallPath 2^>nul') do set "STEAM=%%Y"
if not defined STEAM goto :ask
set "STEAM=!STEAM:/=\!"
if not exist "!STEAM!\steamapps" goto :ask

call :scan "!STEAM!"
if defined GAME goto :have_game

set "VDF=!STEAM!\steamapps\libraryfolders.vdf"
if not exist "!VDF!" set "VDF=!STEAM!\config\libraryfolders.vdf"
if not exist "!VDF!" goto :ask
for /f "delims=" %%L in ('type "!VDF!"') do (
    set "VL=%%L"
    set VL=!VL:"=!
    for /f "tokens=1,*" %%A in ("!VL!") do (
        if /i "%%A"=="path" if not defined GAME call :scan "%%B"
    )
)
if defined GAME goto :have_game
goto :ask

rem --- or ask -----------------------------------------------------------
:ask
echo.
echo No supported game was found automatically.
echo Supported: Marvel: Ultimate Alliance, Marvel: Ultimate Alliance 2.
echo.
echo Drag the game folder - the one with the game's exe in it - into this
echo window and press Enter, or press Enter alone to give up.
echo.
set "GAME="
set /p "GAME=Game folder: "
if not defined GAME (
    echo.
    echo cancelled; nothing was changed.
    set "RC=1"
    goto :finish
)
set GAME=!GAME:"=!
if "!GAME:~-1!"=="\" set "GAME=!GAME:~0,-1!"
if not exist "!GAME!\Marvel.exe" if not exist "!GAME!\Alliance.exe" (
    echo error: no Marvel.exe or Alliance.exe in "!GAME!"
    set "RC=1"
    goto :finish
)

rem --- tidy the path, and prove it can be entered ------------------------
:have_game
pushd "!GAME!" 2>nul
if errorlevel 1 (
    echo error: cannot open "!GAME!"
    set "RC=1"
    goto :finish
)
set "GAME=!CD!"
popd

if /i "!MODE!"=="uninstall" goto :do_uninstall

rem --- install ----------------------------------------------------------
if not defined SRC (
    echo error: dinput8.dll is missing next to this file - unpack the whole zip
    set "RC=1"
    goto :finish
)
if not exist "!HERE!dinput8.ini" (
    echo error: dinput8.ini is missing next to this file - unpack the whole zip
    set "RC=1"
    goto :finish
)

echo Ultimate Alliance Controller Patch
echo   game folder: !GAME!
if exist "!GAME!\Marvel.exe" echo   game:        Marvel: Ultimate Alliance
if exist "!GAME!\Alliance.exe" echo   game:        Marvel: Ultimate Alliance 2
echo.

rem Same size as the DLL being installed means this is our own earlier
rem install: re-running the installer must not replace a real backup with a
rem copy of the patch.  Any other size is somebody else's DLL - keep it.
if not exist "!GAME!\dinput8.dll" goto :no_backup
if exist "!GAME!\dinput8.dll.bak" goto :no_backup
for %%A in ("!GAME!\dinput8.dll") do set "CURSIZE=%%~zA"
if "!CURSIZE!"=="!OURSIZE!" goto :no_backup
copy /y "!GAME!\dinput8.dll" "!GAME!\dinput8.dll.bak" >nul 2>nul
if errorlevel 1 (
    echo   warning: could not back up the existing dinput8.dll
) else (
    echo   backed up the dinput8.dll that was here
)
:no_backup

rem Unpacked into the game folder, the source and the destination are the
rem same file and copy would fail; the DLL is already where it belongs.
if /i "!SRC!"=="!GAME!\dinput8.dll" (
    echo   dinput8.dll is already in place
) else (
    copy /y "!SRC!" "!GAME!\dinput8.dll" >nul
    if errorlevel 1 (
        echo error: could not write "!GAME!\dinput8.dll"
        echo.
        echo If the game is running, close it and run this again - Windows
        echo locks a DLL the game has loaded.  If it is not running and the
        echo game is under Program Files, right-click install.bat, choose
        echo "Run as administrator", and run it again.
        set "RC=1"
        goto :finish
    )
    echo   wrote dinput8.dll
)

if exist "!GAME!\dinput8.ini" (
    echo   kept the existing dinput8.ini
) else (
    copy /y "!HERE!dinput8.ini" "!GAME!\dinput8.ini" >nul
    if errorlevel 1 (echo   warning: could not write dinput8.ini) else (echo   wrote dinput8.ini)
)

echo.
echo Done.
echo.
echo   Start the game from Steam as usual - Windows needs no launch options.
echo   Settings:  !GAME!\dinput8.ini
echo   Log:       !GAME!\dinput8.log   (written on the first launch)
echo.
set "RC=0"
goto :finish

rem --- uninstall --------------------------------------------------------
:do_uninstall
echo Ultimate Alliance Controller Patch - removing from !GAME!
if exist "!GAME!\Marvel.exe" echo   game:        Marvel: Ultimate Alliance
if exist "!GAME!\Alliance.exe" echo   game:        Marvel: Ultimate Alliance 2
echo.

rem `del` reports nothing useful, so each file is checked afterwards: an
rem uninstall that could not delete must not say that it did.
for %%F in (dinput8.dll dinput8.ini dinput8.log) do (
    if exist "!GAME!\%%F" (
        set "REMOVED=1"
        del /f /q "!GAME!\%%F" >nul 2>nul
        if exist "!GAME!\%%F" (
            echo   could not remove %%F
            set "RC=1"
        ) else (
            echo   removed %%F
        )
    )
)
if "!RC!"=="1" (
    echo.
    echo Could not remove everything.  Close the game if it is running -
    echo Windows locks a DLL the game has loaded.  If that is not it and the
    echo game is under Program Files, right-click uninstall.bat, choose
    echo "Run as administrator", and run it again.
    goto :finish
)

rem A .bak of the same size as the DLL in this zip is a copy of the patch,
rem not somebody's original: discard it instead of restoring it.
if not exist "!GAME!\dinput8.dll.bak" goto :uninstall_done
set "REMOVED=1"
set "CURSIZE="
for %%A in ("!GAME!\dinput8.dll.bak") do set "CURSIZE=%%~zA"
if defined OURSIZE if "!CURSIZE!"=="!OURSIZE!" (
    del /f /q "!GAME!\dinput8.dll.bak" >nul 2>nul
    echo   discarded a stale patch backup
    goto :uninstall_done
)
move /y "!GAME!\dinput8.dll.bak" "!GAME!\dinput8.dll" >nul
if errorlevel 1 (echo   warning: could not restore dinput8.dll.bak) else (echo   restored the previous dinput8.dll)

:uninstall_done
if not defined REMOVED goto :uninstall_empty
echo.
echo Done.  The game is back to its own DirectInput.
echo.
set "RC=0"
goto :finish

:uninstall_empty
echo.
echo There was nothing to remove - the patch is not installed here.
echo.
set "RC=0"
goto :finish

rem --- the end ---------------------------------------------------------
:finish
echo.
echo Press any key to close this window.
pause >nul
exit /b %RC%

rem --- helpers ---------------------------------------------------------
:scan
rem %1 = a Steam installation or a library folder
set "LIB=%~1"
if not exist "!LIB!\steamapps\common" goto :eof
for /f "delims=" %%A in ('dir /b /ad "!LIB!\steamapps\common" 2^>nul') do (
    if not defined GAME if exist "!LIB!\steamapps\common\%%A\Marvel.exe" set "GAME=!LIB!\steamapps\common\%%A"
    if not defined GAME if exist "!LIB!\steamapps\common\%%A\Alliance.exe" set "GAME=!LIB!\steamapps\common\%%A"
)
goto :eof

:usage
echo Ultimate Alliance Controller Patch installer
echo.
echo   install.bat                      find the game and install
echo   install.bat "D:\path\to\game"    install into that folder
echo   install.bat /u                   remove the patch again
set "RC=0"
goto :finish
