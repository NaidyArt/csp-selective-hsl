@echo off
setlocal
set "PROJ=%~dp0"
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"

set "SDK_INC=%PROJ%\sdk\FilterPlugIn20210827\FilterPlugIn"
if not exist "%SDK_INC%\TriglavPlugInSDK\TriglavPlugInSDK.h" (
    echo [ERROR] Celsys Filter Plug-in SDK not found at:
    echo         %SDK_INC%
    echo Download the official SDK from Celsys and extract it into "%PROJ%\sdk\".
    exit /b 1
)

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VCVARS="
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not defined VCVARS (
    echo [ERROR] Visual Studio C++ x64 build tools ^(vcvars64.bat^) not found.
    exit /b 1
)

set "PATH=%SystemRoot%\System32;%SystemRoot%;%SystemRoot%\System32\Wbem"
call "%VCVARS%"
if errorlevel 1 exit /b 1

if not exist "%PROJ%\build" mkdir "%PROJ%\build"

cl.exe /nologo /LD /O2 /Oi /Ot /GL /MT /EHsc /std:c++17 /W4 /WX /utf-8 ^
  /DWIN32 /DNDEBUG /D_WINDOWS /D_USRDLL /DUNICODE /D_UNICODE ^
  /I"%SDK_INC%" /I"%PROJ%\src" ^
  "%PROJ%\src\PluginMain.cpp" ^
  "%PROJ%\src\DialogUI.cpp" ^
  "%PROJ%\src\DialogRender.cpp" ^
  "%PROJ%\src\Localization.cpp" ^
  "%PROJ%\src\Theme.cpp" ^
  /Fo"%PROJ%\build\\" ^
  /Fe"%PROJ%\build\SelectiveHSL.cpm" ^
  /link /LTCG /OPT:REF /OPT:ICF ^
  /DEF:"%PROJ%\src\SelectiveHSL.def" /SUBSYSTEM:WINDOWS /MACHINE:X64 ^
  user32.lib gdi32.lib shell32.lib
if errorlevel 1 exit /b 1

dumpbin /nologo /exports "%PROJ%\build\SelectiveHSL.cpm"
endlocal
