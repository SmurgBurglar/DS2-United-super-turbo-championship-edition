@echo off
setlocal
call "%~dp0..\tools\vcvars32.cmd"
if %errorlevel% neq 0 exit /b 1
pushd "%~dp0..\"
if not exist build mkdir build
cl /nologo /EHsc /std:c++17 /W4 /Febuild\coop_browser_tests.exe /Fobuild\coop_browser_tests.obj tests\coop_browser_tests.cpp
if %errorlevel% neq 0 (popd & exit /b 1)
build\coop_browser_tests.exe
if %errorlevel% neq 0 (popd & exit /b 1)
:: the parser against a real master_server.py on loopback
py -3 tests\browser_live_check.py build\coop_browser_tests.exe
if %errorlevel% neq 0 (popd & exit /b 1)
:: 0.1.3.407: the Online Games page (Options > Extra) and the game type / difficulty fields
cl /nologo /EHsc /std:c++17 /W4 /Febuild\coop_browser_menu_tests.exe /Fobuild\coop_browser_menu_tests.obj tests\coop_browser_menu_tests.cpp
if %errorlevel% neq 0 (popd & exit /b 1)
build\coop_browser_menu_tests.exe
if %errorlevel% neq 0 (popd & exit /b 1)
py -3 tests\browser_menu_live_check.py build\coop_browser_menu_tests.exe
set result=%errorlevel%
popd
exit /b %result%
