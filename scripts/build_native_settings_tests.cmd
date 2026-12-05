@echo off
setlocal
call "%~dp0..\tools\vcvars32.cmd"
if errorlevel 1 exit /b 1
pushd "%~dp0.."
if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /Isrc /Fobuild\native_settings_viewport_tests.obj /Febuild\native_settings_viewport_tests.exe tests\native_settings_viewport_tests.cpp
if not errorlevel 1 build\native_settings_viewport_tests.exe
set result=%errorlevel%
popd
exit /b %result%
