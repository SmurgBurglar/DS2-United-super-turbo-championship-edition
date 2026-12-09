@echo off
rem The United edition of MarkerPatch: MarkerPatch 3.2.0 with third_party\MarkerPatch-United\united.patch.
rem Output: build\markerpatch-united\dinput8.dll (the release packer takes it from there).
setlocal
pushd "%~dp0"
set "WORK=build\markerpatch-united"
set "SRC=%WORK%\src"
if not exist "%SRC%\.git" (
    git clone --quiet --depth 1 --branch 3.2.0 https://github.com/Wemino/MarkerPatch "%SRC%"
    if errorlevel 1 goto :fail
)
git -C "%SRC%" checkout --quiet -- .
git -C "%SRC%" apply --ignore-whitespace "%~dp0third_party\MarkerPatch-United\united.patch"
if errorlevel 1 goto :fail
python -I tools\embed_markerpatch_ini.py third_party\MarkerPatch-United\MarkerPatch.ini "%SRC%\src\united_default_ini.h"
if errorlevel 1 goto :fail
copy /y "src\vr_compat.h" "%SRC%\src\vr_compat.h" >nul
if errorlevel 1 goto :fail
rem Some shells (Git Bash -> cmd) start without ProgramFiles set; default them (as vcvars32.cmd does).
if not defined ProgramFiles set "ProgramFiles=C:\Program Files"
if not defined ProgramFiles(x86) set "ProgramFiles(x86)=C:\Program Files (x86)"
for /f "usebackq delims=" %%m in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -find MSBuild\**\Bin\MSBuild.exe`) do set "MSBUILD=%%m"
rem 0.1.3.348: vswhere on this machine sees no instance at all (it answers empty even with -all),
rem so probe the known folders next, the way vcvars32.cmd probes for vcvars32.bat (VS 18 included).
if not defined MSBUILD for %%r in ("%ProgramFiles%" "%ProgramFiles(x86)%") do for %%v in (2022 2019 18 17) do for %%e in (Professional Community Enterprise BuildTools) do (
    if not defined MSBUILD if exist "%%~r\Microsoft Visual Studio\%%v\%%e\MSBuild\Current\Bin\MSBuild.exe" set "MSBUILD=%%~r\Microsoft Visual Studio\%%v\%%e\MSBuild\Current\Bin\MSBuild.exe"
)
if not defined MSBUILD goto :fail
"%MSBUILD%" "%SRC%\MarkerPatch.sln" -p:Configuration=Release -p:Platform=x86 -m:4 -nologo -v:minimal
if errorlevel 1 goto :fail
copy /y "%SRC%\bin\Release\dinput8.dll" "%WORK%\dinput8.dll" >nul
echo Built %WORK%\dinput8.dll
popd
exit /b 0
:fail
echo MarkerPatch United edition build FAILED
popd
exit /b 1
