@echo off
setlocal
set "PSModulePath="
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0update_deck.ps1" %*
set "result=%errorlevel%"
if "%~1"=="" pause
exit /b %result%
