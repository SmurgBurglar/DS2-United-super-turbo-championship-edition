@echo off
setlocal
call "%~dp0..\tools\vcvars32.cmd"
if %errorlevel% neq 0 exit /b 1
pushd "%~dp0..\"
if not exist build mkdir build
cl /nologo /EHsc /std:c++17 /W4 /Febuild\pregnant_brood_tests.exe /Fobuild\pregnant_brood_tests.obj tests\pregnant_brood_tests.cpp
if %errorlevel% neq 0 exit /b 1
build\pregnant_brood_tests.exe
set result=%errorlevel%
popd
exit /b %result%
