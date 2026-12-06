@echo off
setlocal
title SelectiveHSL - Clip Studio Paint EX Uninstaller

echo ========================================================
echo   SelectiveHSL Filter Plugin Uninstaller
echo ========================================================
echo.

tasklist /FI "IMAGENAME eq CLIPStudioPaint.exe" 2>nul | find /I "CLIPStudioPaint.exe" >nul
if not errorlevel 1 (
    echo [WARNING] Clip Studio Paint is currently running.
    echo           Please save your work, close Clip Studio Paint, and run this script again.
    echo.
    pause
    exit /b 1
)

set "REMOVED=0"

set "P1=%APPDATA%\CELSYSUserData\CELSYS\CLIPStudioModule\PlugIn\PAINT\SelectiveHSL.cpm"
if exist "%P1%" (
    del /F /Q "%P1%"
    if not exist "%P1%" (
        echo [OK] Removed: %P1%
        set "REMOVED=1"
    )
)

set "P2=%USERPROFILE%\Documents\CELSYS\CLIPStudioModule\PlugIn\PAINT\SelectiveHSL.cpm"
if exist "%P2%" (
    del /F /Q "%P2%"
    if not exist "%P2%" (
        echo [OK] Removed: %P2%
        set "REMOVED=1"
    )
)

if "%REMOVED%"=="0" (
    echo [INFO] SelectiveHSL.cpm was not found in Clip Studio Paint's plugin folders.
)

echo.
pause
endlocal
