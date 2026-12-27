@echo off
rem Builds CustomHorn.asi. Needs Visual Studio 2022 (Community or Build Tools) with "Desktop development with C++".
setlocal
cd /d "%~dp0"
echo %CMDCMDLINE% | findstr /I /C:"/c " >nul && set "PAUSE_AT_END=1"

where cl >nul 2>&1 && goto have_cl
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
setlocal EnableDelayedExpansion
for /f "usebackq delims=" %%I in (`""!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do if exist "%%I\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
endlocal & set "VCVARS=%VCVARS%"
:no_vswhere
if not defined VCVARS (echo Visual Studio's C++ compiler was not found: install "Desktop development with C++", or run this from an x64 Native Tools prompt. & goto fail)
call "%VCVARS%" >nul
where cl >nul 2>&1 || (echo cl.exe is still not available. & goto fail)
:have_cl

if not exist build mkdir build
lib /nologo /machine:x64 /def:third_party\vicehook\ViceHook.def /out:build\ViceHook.lib >nul
if errorlevel 1 goto fail

cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS /Iinclude /Ithird_party\vicehook\inc src\CustomHorn.cpp /Fe:CustomHorn.asi /link /NOLOGO /LIBPATH:build ViceHook.lib
if errorlevel 1 goto fail
del CustomHorn.obj CustomHorn.exp CustomHorn.lib 2>nul
echo Built %CD%\CustomHorn.asi
goto done
:fail
echo Build stopped.
set "FAILED=1"
:done
if defined PAUSE_AT_END pause
if defined FAILED exit /b 1
exit /b 0
