@echo off
setlocal
call "%~dp0..\tools\vcvars32.cmd"
if errorlevel 1 exit /b 1
pushd "%~dp0.."
if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /Isrc /Fobuild\grab_sequence_tests.obj /Febuild\grab_sequence_tests.exe tests\grab_sequence_tests.cpp
if not errorlevel 1 build\grab_sequence_tests.exe
set result=%errorlevel%
popd
exit /b %result%
