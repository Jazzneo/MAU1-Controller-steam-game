@echo off
rem SPDX-License-Identifier: GPL-2.0-only
rem Copyright (c) 2026 Ultimate Alliance Controller Patch contributors
rem Remove Ultimate Alliance Controller Patch.
rem
rem   uninstall.bat                find the game and remove the patch
rem   uninstall.bat "D:\path\to\game"
rem
rem This is install.bat /u under the name people look for, so the two can
rem never disagree about what removing the patch means.
call "%~dp0install.bat" /u %*
