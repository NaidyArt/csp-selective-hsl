@echo off
setlocal
title SelectiveHSL - Clip Studio Paint EX Installer

echo ========================================================
echo   SelectiveHSL Filter Plugin Installer (Windows x64)
echo   Requires: Clip Studio Paint EX (not PRO / macOS / iPad)
echo ========================================================
echo.

set "SRC="
if exist "%~dp0SelectiveHSL.cpm" set "SRC=%~dp0SelectiveHSL.cpm"
if not defined SRC if exist "%~dp0..\build\SelectiveHSL.cpm" set "SRC=%~dp0..\build\SelectiveHSL.cpm"

if not defined SRC (
    echo [ERROR] SelectiveHSL.cpm was not found next to this script.
    echo         Make sure you extracted the entire ZIP archive first.
    echo.
    pause
    exit /b 1
)

tasklist /FI "IMAGENAME eq CLIPStudioPaint.exe" 2>nul | find /I "CLIPStudioPaint.exe" >nul
if not errorlevel 1 (
    echo [WARNING] Clip Studio Paint is currently running.
    echo           Please save your work, close Clip Studio Paint, and run this script again.
    echo.
    pause
    exit /b 1
)

if exist "%APPDATA%\CELSYSUserData" (
    set "DST_DIR=%APPDATA%\CELSYSUserData\CELSYS\CLIPStudioModule\PlugIn\PAINT"
) else (
    set "DST_DIR=%USERPROFILE%\Documents\CELSYS\CLIPStudioModule\PlugIn\PAINT"
)

if not exist "%DST_DIR%" (
    mkdir "%DST_DIR%"
    if errorlevel 1 (
        echo [ERROR] Could not create plugin directory:
        echo         %DST_DIR%
        echo.
        pause
        exit /b 1
    )
)

copy /Y "%SRC%" "%DST_DIR%\SelectiveHSL.cpm" >nul
if errorlevel 1 (
    echo [ERROR] Failed to copy SelectiveHSL.cpm to:
    echo         %DST_DIR%
    echo.
    pause
    exit /b 1
)

echo [OK] Installed successfully to:
echo      %DST_DIR%\SelectiveHSL.cpm
echo.
echo Open Clip Studio Paint EX and find it under:
echo   EN: Filter ^> Tonal Correction ^> Selective HSL (by Color)
echo   ES: Filtro ^> Correccion tonal ^> HSL selectivo (por color)
echo   JA: Filter ^> Color Correction ^> Selective HSL
echo.
pause
endlocal
