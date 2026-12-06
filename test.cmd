@echo off
setlocal
set "PROJ=%~dp0"
if "%PROJ:~-1%"=="\" set "PROJ=%PROJ:~0,-1%"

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

cl.exe /nologo /O2 /Oi /Ot /GL /MT /EHsc /std:c++17 /W4 /WX /utf-8 ^
  "%PROJ%\tests\TestColorMath.cpp" ^
  /Fo"%PROJ%\build\\" ^
  /Fe"%PROJ%\build\TestColorMath.exe" ^
  /link /LTCG /OPT:REF /OPT:ICF
if errorlevel 1 exit /b 1

"%PROJ%\build\TestColorMath.exe"
if errorlevel 1 exit /b 1
endlocal
