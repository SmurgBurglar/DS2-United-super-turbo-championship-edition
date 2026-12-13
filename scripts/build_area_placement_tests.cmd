@echo off
setlocal
call "%~dp0..\tools\vcvars32.cmd"
if %errorlevel% neq 0 exit /b 1
pushd "%~dp0..\"
if not exist build mkdir build
cl /nologo /EHsc /std:c++17 /W4 /WX /Febuild\area_placement_tests.exe /Fobuild\area_placement_tests.obj tests\area_placement_tests.cpp
if %errorlevel% neq 0 exit /b 1
build\area_placement_tests.exe
set result=%errorlevel%
popd
exit /b %result%
