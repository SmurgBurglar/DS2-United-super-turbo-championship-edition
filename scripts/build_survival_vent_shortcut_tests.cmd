@echo off
setlocal
call "%~dp0..\tools\vcvars32.cmd"
if %errorlevel% neq 0 exit /b 1
pushd "%~dp0..\"
if not exist build mkdir build
cl /nologo /EHsc /std:c++17 /W4 /WX /Febuild\survival_vent_shortcut_tests.exe /Fobuild\survival_vent_shortcut_tests.obj tests\survival_vent_shortcut_tests.cpp
if %errorlevel% neq 0 (popd & exit /b 1)
build\survival_vent_shortcut_tests.exe DS2Survival.ini
set result=%errorlevel%
popd
exit /b %result%
