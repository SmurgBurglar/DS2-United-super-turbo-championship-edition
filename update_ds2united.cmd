@echo off
:: Updates Dead Space 2 United from a downloaded zip in one go: unpacks it over the source
:: folder, then builds and installs into the game folder (install_ds2united.cmd).
::
::   update_ds2united.cmd                     the newest DS2 United zip (below)
::   update_ds2united.cmd "C:\path\x.zip"     that zip (or drop the zip on this script)
::   update_ds2united.cmd merge               keep your DS2United.ini settings and add the new
::                                            ones (normally it is replaced with the new defaults,
::                                            the old one backed up); also keepini, full, a game
::                                            folder: install_ds2united.cmd's options
::   update_ds2united.cmd keepzip             leave the zip (normally deleted after an update
::                                            that worked)
::   update_ds2united_nolaunch.cmd            the same as "nolaunch" below, as its own file
::   update_ds2united.cmd nolaunch            do not start the game afterwards (normally an
::                                            update that worked starts Dead Space 2 through
::                                            Steam and closes this window)
::
:: The zip: the newest DS2-United-main*.zip that holds the mod's source, in this script's
:: folder, its parent, the game folder (install_path.txt of the last install) or Downloads (an
:: old zip without it is passed over).
:: The source folder: this script's folder when install_ds2united.cmd is in it, else its
:: DS2-United-main subfolder (made by the first update). Every file of the zip replaces its old
:: copy there. Kept as they are: build\ (so only what changed is rebuilt), .git\, .vs\,
:: install_path.txt and files the zip does not have. The zip is deleted once the update worked
:: ("keepzip" leaves it; a failed update always leaves it). The game must be closed.
setlocal EnableExtensions EnableDelayedExpansion

:: A fullscreen or maximized window (Windows Terminal ignores the restore below): the updater opens
:: again in a classic console window of its own, 110 x 40, and this one goes. Once only (DS2U_WINDOWED).
if /i not "%~1"=="--from-temp" if not defined DS2U_WINDOWED if exist "%SystemRoot%\System32\conhost.exe" (
    set "DS2U_WINDOWED=1"
    start "DS2 United update" /normal "%SystemRoot%\System32\conhost.exe" "%ComSpec%" /c ""%~f0" %*"
    exit /b 0
)
if defined DS2U_WINDOWED mode con: cols=110 lines=40 >nul 2>&1

:: A window that opens maximized (a shortcut set so, or the console remembering it) goes back to
:: its normal size: ShowWindow(SW_RESTORE) on this console window. Harmless where it is not.
if /i not "%~1"=="--from-temp" powershell -NoProfile -Command "Add-Type -Name Win -Namespace DS2U -MemberDefinition '[DllImport(\"kernel32.dll\")] public static extern System.IntPtr GetConsoleWindow(); [DllImport(\"user32.dll\")] public static extern bool IsZoomed(System.IntPtr h); [DllImport(\"user32.dll\")] public static extern bool ShowWindow(System.IntPtr h, int c);'; $w=[DS2U.Win]::GetConsoleWindow(); if ($w -ne [System.IntPtr]::Zero -and [DS2U.Win]::IsZoomed($w)) { [void][DS2U.Win]::ShowWindow($w, 9) }" >nul 2>&1

:: The zip has a newer copy of this script: run from a copy in %TEMP%, so it can be replaced.
if /i not "%~1"=="--from-temp" (
    del /q "%TEMP%\ds2united_update_*.cmd" >nul 2>&1
    set "SELF=%TEMP%\ds2united_update_%RANDOM%.cmd"
    copy /y "%~f0" "!SELF!" >nul || (echo Could not copy the updater to %TEMP%. & exit /b 1)
    call "!SELF!" --from-temp "%~dp0" %*
    set "RC=!errorlevel!"
    del "!SELF!" >nul 2>&1
    exit /b !RC!
)
set "HERE=%~2"
if "%HERE:~-1%"=="\" set "HERE=%HERE:~0,-1%"
if exist "%HERE%\install_ds2united.cmd" (set "SRC=%HERE%") else set "SRC=%HERE%\DS2-United-main"
shift
shift
set "ZIP="
set "PASS="
set "MERGE="
set "KEEPZIP="
set "NOLAUNCH="
:args
if "%~1"=="" goto argsdone
if /i "%~x1"==".zip" (set "ZIP=%~f1") else if /i "%~1"=="keepzip" (set "KEEPZIP=1") else if /i "%~1"=="nolaunch" (set "NOLAUNCH=1") else if /i "%~1"=="merge" (set "MERGE=1") else if /i "%~1"=="keepini" (set "MERGE=1" & set PASS=!PASS! "%~1") else set PASS=!PASS! "%~1"
shift
goto args
:argsdone

:: ---- the zip
if not defined ZIP (
    set "LOOK=!HERE!"
    for %%P in ("!HERE!\..") do set "LOOK=!LOOK!;%%~fP"
    rem the game folder too (a browser may save the zip there): install_path.txt of the last install
    if exist "!SRC!\install_path.txt" (
        set "GAMEDIR="
        set /p GAMEDIR=<"!SRC!\install_path.txt"
        if defined GAMEDIR set "LOOK=!LOOK!;!GAMEDIR!"
    )
    for /f "usebackq delims=" %%Z in (`powershell -NoProfile -Command "Add-Type -AssemblyName System.IO.Compression.FileSystem; $dirs=@($env:LOOK -split ';'); try { $dirs += (New-Object -ComObject Shell.Application).NameSpace('shell:Downloads').Self.Path } catch {}; $zips = $dirs | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | ForEach-Object { Get-ChildItem -LiteralPath $_ -Filter 'DS2-United-main*.zip' -File } | Sort-Object FullName -Unique | Sort-Object LastWriteTime -Descending; foreach ($z in $zips) { try { $a=[IO.Compression.ZipFile]::OpenRead($z.FullName); $ok = @($a.Entries | Where-Object { $_.FullName -match '(^|/)install_ds2united\.cmd$' }).Count -gt 0; $a.Dispose(); if ($ok) { $z.FullName; break } } catch {} }"`) do set "ZIP=%%Z"
)
if not defined ZIP (
    echo No DS2 United zip with the mod's source in !HERE!, its parent folder, the game folder or Downloads.
    echo Download it there, or give its path:
    echo   update_ds2united.cmd "C:\path\DS2-United-main-browser.zip"
    goto failed
)
if not exist "!ZIP!" (
    echo "!ZIP!" does not exist.
    goto failed
)
for /f "usebackq delims=" %%T in (`powershell -NoProfile -Command "(Get-Item -LiteralPath '!ZIP!').LastWriteTime.ToString('yyyy-MM-dd HH:mm')"`) do set "ZIPTIME=%%T"
echo Zip:           !ZIP! ^(!ZIPTIME!^)
echo Source folder: !SRC!

tasklist /fi "imagename eq deadspace2.exe" 2>nul | find /i "deadspace2.exe" >nul
if not errorlevel 1 (
    echo Dead Space 2 is running: close it first.
    goto failed
)

:: ---- unpack
set "TMPX=%TEMP%\ds2united_unpack_%RANDOM%%RANDOM%"
echo.
echo === Unpacking
:: 0.226: .NET's own ZipFile, not Expand-Archive: started from PowerShell 7, Windows PowerShell inherits
:: its module path, loads PowerShell 7's Archive module and fails ("Cannot find an overload for
:: ExtractToDirectory"); the folder is new (a random name), so nothing needs overwriting
powershell -NoProfile -Command "$ErrorActionPreference='Stop'; Add-Type -AssemblyName System.IO.Compression.FileSystem; [IO.Compression.ZipFile]::ExtractToDirectory('!ZIP!', '!TMPX!')"
if errorlevel 1 (
    echo The zip could not be unpacked ^(is the download complete?^).
    goto failed
)
:: the folder in the zip that holds the mod (DS2-United-main, or the zip's top)
set "NEW="
if exist "!TMPX!\install_ds2united.cmd" set "NEW=!TMPX!"
if not defined NEW for /d %%D in ("!TMPX!\*") do if exist "%%~fD\install_ds2united.cmd" set "NEW=%%~fD"
if not defined NEW (
    echo The zip holds no DS2 United source ^(no install_ds2united.cmd in it^).
    rmdir /s /q "!TMPX!" >nul 2>&1
    goto failed
)
if not exist "!SRC!" (
    mkdir "!SRC!" || goto failed
    echo   new source folder !SRC!
)
robocopy "!NEW!" "!SRC!" /E /NFL /NDL /NJH /NJS /NP /R:2 /W:1 /XD "!NEW!\build" "!NEW!\.git" "!NEW!\.vs" /XF install_path.txt >nul
set "RC=!errorlevel!"
rmdir /s /q "!TMPX!" >nul 2>&1
if !RC! GEQ 8 (
    echo Copying the new files failed ^(robocopy !RC!^): is a file open in an editor?
    goto failed
)
echo   the source folder is up to date
:: the updater you started (HERE) takes the new version's copy too: it runs from %TEMP% now, so its
:: own file is free to be replaced
if /i not "!SRC!"=="!HERE!" if exist "!SRC!\update_ds2united.cmd" (
    copy /y "!SRC!\update_ds2united.cmd" "!HERE!\update_ds2united.cmd" >nul 2>&1 && echo   the updater itself is up to date
)
if /i not "!SRC!"=="!HERE!" if exist "!SRC!\update_ds2united_nolaunch.cmd" (
    copy /y "!SRC!\update_ds2united_nolaunch.cmd" "!HERE!\update_ds2united_nolaunch.cmd" >nul 2>&1 && echo   the updater without the game start too
)

:: ---- build and install
echo.
:: plugins\DS2United.ini is replaced with the new version's defaults (the old one goes to the
:: backup); "merge" keeps your settings and adds the new ones instead.
if not defined MERGE (
    set PASS=!PASS! "freshini"
    echo DS2United.ini: replaced with the new defaults ^(run with "merge" to keep your settings^)
)
call "!SRC!\install_ds2united.cmd" !PASS!
if errorlevel 1 goto failed
echo.
echo Updated from !ZIP!.
if not defined KEEPZIP (
    del /f /q "!ZIP!" >nul 2>&1
    if exist "!ZIP!" (echo The zip could not be deleted ^(open somewhere?^); it stays.) else echo The zip was deleted.
)
:: the game (through Steam: Dead Space 2 is app 47780), and this window closes
if not defined NOLAUNCH (
    echo Starting Dead Space 2...
    start "" "steam://rungameid/47780"
    rem the window closes now; the copy in %TEMP% goes at the next update
    exit 0
)
if not defined NOPAUSE pause
exit /b 0

:failed
echo.
echo Update stopped.
if not defined NOPAUSE pause
exit /b 1
