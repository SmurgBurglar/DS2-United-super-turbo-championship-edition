@echo off
:: Dead Space 2 United: turns automatic updates on (0.206). Makes the scheduled task
:: "DS2 United auto update", every 10 minutes while you are logged on: tools\auto_update.ps1
:: installs a new version from the update branch when Dead Space 2 is not running.
::   install_auto_update.cmd          on
::   install_auto_update.cmd off      the task removed again
setlocal
set "TASK=DS2 United auto update"
if /i "%~1"=="off" (
    schtasks /delete /tn "%TASK%" /f && echo Automatic updates are off.
    exit /b
)
set "PS1=%~dp0auto_update.ps1"
if not exist "%PS1%" (echo %PS1% is missing. & exit /b 1)
schtasks /create /tn "%TASK%" /sc minute /mo 10 /f /tr "powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"%PS1%\"" || exit /b 1
echo Automatic updates are on: every 10 minutes, when Dead Space 2 is not running.
echo The log: %LOCALAPPDATA%\DS2United\auto_update.log
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%PS1%"
