@echo off
:: Builds Dead Space 2 United and puts it into the game folder in one go.
::
::   install_ds2united.cmd                 build what changed, then install
::   install_ds2united.cmd full            also rebuild the Marker Patch edition (dinput8.dll)
::   install_ds2united.cmd keepini         install everything except plugins\DS2United.ini
::   install_ds2united.cmd freshini        plugins\DS2United.ini as it comes (your settings gone)
::   install_ds2united.cmd "D:\Games\Dead Space 2"   use that game folder (remembered)
::
:: The game folder is looked for in Steam's own library list, the usual Steam, EA app and Origin places, or asked for
:: once; it is kept in install_path.txt next to this script. What the install replaces goes to
:: <game>\DS2United_backup\<date-time>\ first. The game must be closed; the settings window
:: (DS2UnitedConfig.exe) is closed by the script (it asks to save unsaved changes first).
:: plugins\DS2United.ini is updated, not replaced (tools\update_united_ini.py): the settings you
:: changed stay, new settings come with their defaults, and a default this version changed reaches
:: the settings you had left at the old one (the defaults of each install are kept as
:: DS2United_backup\defaults.ini to tell them apart).
setlocal EnableExtensions EnableDelayedExpansion
pushd "%~dp0"
set "FULL=0"
set "KEEPINI=0"
set "FRESHINI=0"
set "GAME="
for %%A in (%*) do (
    if /i "%%~A"=="full" (set "FULL=1") else if /i "%%~A"=="keepini" (set "KEEPINI=1") else if /i "%%~A"=="freshini" (set "FRESHINI=1") else set "GAME=%%~A"
)

:: ---- the game folder
if not defined GAME if exist install_path.txt set /p GAME=<install_path.txt
if defined GAME if not exist "!GAME!\deadspace2.exe" (
    echo "!GAME!" has no deadspace2.exe.
    set "GAME="
)
if not defined GAME (
    rem Steam's own library list: wherever the game was installed or moved to
    for /f "usebackq delims=" %%L in (`powershell -NoProfile -Command "$s = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath; if ($s) { $libs = @($s); $vdf = Join-Path $s 'steamapps\libraryfolders.vdf'; if (Test-Path -LiteralPath $vdf) { $libs += (Select-String -LiteralPath $vdf -Pattern '\x22path\x22\s+\x22([^\x22]+)\x22' -AllMatches | ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value -replace '\\\\', '\' }) }; foreach ($l in $libs) { $g = Join-Path $l 'steamapps\common\Dead Space 2'; if (Test-Path -LiteralPath (Join-Path $g 'deadspace2.exe')) { $g; break } } }"`) do if not defined GAME set "GAME=%%L"
)
if not defined GAME (
    for %%G in ("%ProgramFiles(x86)%\Steam\steamapps\common\Dead Space 2"
                "%ProgramFiles%\Steam\steamapps\common\Dead Space 2"
                "%ProgramFiles%\EA Games\Dead Space 2"
                "%ProgramFiles(x86)%\Origin Games\Dead Space 2"
                "%ProgramFiles%\Origin Games\Dead Space 2"
                "C:\SteamLibrary\steamapps\common\Dead Space 2"
                "D:\SteamLibrary\steamapps\common\Dead Space 2"
                "E:\SteamLibrary\steamapps\common\Dead Space 2"
                "C:\steam\steamapps\common\Dead Space 2"
                "D:\steam\steamapps\common\Dead Space 2") do (
        if not defined GAME if exist "%%~G\deadspace2.exe" set "GAME=%%~G"
    )
)
if not defined GAME (
    echo Where is Dead Space 2 installed? (the folder with deadspace2.exe^)
    set /p "GAME=Folder: "
    set "GAME=!GAME:"=!"
)
if not exist "!GAME!\deadspace2.exe" (
    echo No deadspace2.exe in "!GAME!". Nothing was built or copied.
    goto failed
)
> install_path.txt echo !GAME!
echo Game folder: !GAME!

tasklist /fi "imagename eq deadspace2.exe" 2>nul | find /i "deadspace2.exe" >nul
if not errorlevel 1 (
    echo Dead Space 2 is running: close it first ^(its files cannot be replaced while it runs^).
    goto failed
)

:: The settings window holds DS2UnitedConfig.exe and may write DS2United.ini: closed first, the way
:: its own close button does (with unsaved changes it asks to save them), forced after 30 s.
tasklist /fi "imagename eq DS2UnitedConfig.exe" 2>nul | find /i "DS2UnitedConfig.exe" >nul
if errorlevel 1 goto configclosed
echo The DS2 United settings window is open: closing it.
echo   If it asks whether to save your changes, answer it ^(30 s^).
taskkill /im DS2UnitedConfig.exe >nul 2>&1
for /l %%S in (1,1,30) do (
    tasklist /fi "imagename eq DS2UnitedConfig.exe" 2>nul | find /i "DS2UnitedConfig.exe" >nul
    if errorlevel 1 goto configclosed
    timeout /t 1 /nobreak >nul
)
echo   still open after 30 s: closed without saving.
taskkill /f /im DS2UnitedConfig.exe >nul 2>&1
timeout /t 1 /nobreak >nul
:configclosed

:: ---- build
echo.
echo === DS2United.asi
:: 0.226: helpers by their full path (with NoDefaultCurrentDirectoryInExePath set, cmd does not look in the current folder)
call "%~dp0build_ds2coop.cmd"
if errorlevel 1 goto failed
echo.
echo === DS2UnitedConfig.exe
call "%~dp0build_configurator.cmd"
if errorlevel 1 goto failed
if "%FULL%"=="1" goto markerpatch
if not exist build\markerpatch-united\dinput8.dll goto markerpatch
goto ini
:markerpatch
echo.
echo === Marker Patch United edition (dinput8.dll)
call "%~dp0build_markerpatch_united.cmd"
if errorlevel 1 goto failed
:ini
echo.
echo === DS2United.ini (the merged settings)
python tools\build_united_ini.py build\DS2United.ini
if errorlevel 1 goto failed
echo.
echo === Native settings menus
python tools\build_settings_menus.py --game "!GAME!"
if errorlevel 1 echo   Native menu generation failed. The mod can use the stock scrolling layout.

:: ---- install
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyy-MM-dd_HH-mm-ss"') do set "STAMP=%%T"
set "BACKUP=!GAME!\DS2United_backup\!STAMP!"
mkdir "!BACKUP!\plugins" >nul 2>&1
if not exist "!GAME!\plugins" mkdir "!GAME!\plugins"
echo.
echo === Copying into the game folder (the old files go to DS2United_backup\!STAMP!)
call :put build\DS2United.asi plugins\DS2United.asi || goto failed
call :put build\DS2United.pdb plugins\DS2United.pdb || goto failed
call :put build\DS2UnitedConfig.exe DS2UnitedConfig.exe || goto failed
call :put build\markerpatch-united\dinput8.dll dinput8.dll || goto failed
if "%KEEPINI%"=="1" goto ui_kept
if "%FRESHINI%"=="1" goto ui_fresh
echo.
echo === DS2United.ini: your settings into the new version
python tools\update_united_ini.py build\DS2United.ini "!GAME!\plugins\DS2United.ini" "!GAME!\DS2United_backup\defaults.ini" build\DS2United.updated.ini
if errorlevel 1 goto failed
call :put build\DS2United.updated.ini plugins\DS2United.ini || goto failed
goto ui_defaults
:ui_fresh
:: the new defaults, the player's name ([Nameplate] Name) kept
python tools\keep_ini_name.py "!GAME!\plugins\DS2United.ini" build\DS2United.ini build\DS2United.fresh.ini
if errorlevel 1 goto failed
call :put build\DS2United.fresh.ini plugins\DS2United.ini || goto failed
:ui_defaults
copy /y build\DS2United.ini "!GAME!\DS2United_backup\defaults.ini" >nul
goto ui_done
:ui_kept
echo   kept      plugins\DS2United.ini ^(keepini^)
:ui_done
:: the old names of the plugin must not load next to it
for %%O in (DS2RandomizerObserver.asi HaferSprawl.asi DS2Coop.asi) do (
    if exist "!GAME!\plugins\%%O" (
        move /y "!GAME!\plugins\%%O" "!BACKUP!\plugins\%%O" >nul && echo   moved out plugins\%%O ^(an older build of the mod^)
    )
)
echo.
echo Installed. Start the game as usual.
popd
exit /b 0

:: copy %1 (in this folder) to %2 (in the game folder), the old one to the backup first
:put
if not exist "%~1" (
    echo   missing   %~1
    exit /b 1
)
if exist "!GAME!\%~2" copy /y "!GAME!\%~2" "!BACKUP!\%~2" >nul
copy /y "%~1" "!GAME!\%~2" >nul
if errorlevel 1 (
    echo   FAILED    %~2 ^(is the game or the settings window still open?^)
    exit /b 1
)
echo   installed %~2
exit /b 0

:failed
echo.
echo Install stopped: nothing after the failed step was copied.
popd
exit /b 1
