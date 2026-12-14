@echo off
:: The DS3 special weapons: cooldowns and aim scoring, then the runtime (pack loader,
:: brushed-variant inventory checks, targets, host validation of co-op requests).
:: Pass the path of DS3Weapons.bin to check the shipped pack as well.
setlocal
call "%~dp0..\tools\vcvars32.cmd"
if %errorlevel% neq 0 exit /b 1
pushd "%~dp0..\"
if not exist build mkdir build
cl /nologo /EHsc /std:c++latest /W4 /wd4100 /Febuild\ds3_weapons_tests.exe /Fobuild\ds3_weapons_tests.obj tests\ds3_weapons_tests.cpp
if %errorlevel% neq 0 (popd & exit /b 1)
build\ds3_weapons_tests.exe
if %errorlevel% neq 0 (popd & exit /b 1)
cl /nologo /EHsc /std:c++latest /W4 /wd4100 /Febuild\ds3_weapons_runtime_tests.exe /Fobuild\ds3_weapons_runtime_tests.obj tests\ds3_weapons_runtime_tests.cpp user32.lib
if %errorlevel% neq 0 (popd & exit /b 1)
build\ds3_weapons_runtime_tests.exe %1
set result=%errorlevel%
popd
exit /b %result%
