@echo off
rem Finds the Visual Studio x86 build environment, whichever edition and
rem version is installed, and loads it. Called by every build_*.cmd next to this folder.
rem Some shells (Git Bash -> cmd) start without ProgramFiles set; default them.
if not defined ProgramFiles set "ProgramFiles=C:\Program Files"
if not defined ProgramFiles(x86) set "ProgramFiles(x86)=C:\Program Files (x86)"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
rem VS's own vcvars scripts call vswhere.exe by name; without it on PATH they
rem print "vswhere.exe" not found on every build.
if exist "%VSWHERE%" for %%d in ("%VSWHERE%") do set "PATH=%%~dpd;%PATH%"
if exist "%VSWHERE%" (
  for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
)
if defined VSDIR if exist "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" (
  call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul
  exit /b %errorlevel%
)
for %%v in (2022 2019 18 17) do for %%e in (Professional Community Enterprise BuildTools) do (
  if exist "%ProgramFiles%\Microsoft Visual Studio\%%v\%%e\VC\Auxiliary\Build\vcvars32.bat" (
    call "%ProgramFiles%\Microsoft Visual Studio\%%v\%%e\VC\Auxiliary\Build\vcvars32.bat" >nul
    exit /b %errorlevel%
  )
)
rem Any other installed version directory as a last resort.
for /d %%v in ("%ProgramFiles%\Microsoft Visual Studio\*") do for %%e in (Professional Community Enterprise BuildTools) do (
  if exist "%%v\%%e\VC\Auxiliary\Build\vcvars32.bat" (
    call "%%v\%%e\VC\Auxiliary\Build\vcvars32.bat" >nul
    exit /b %errorlevel%
  )
)
echo Visual Studio with the C++ x86 tools was not found.
exit /b 1
