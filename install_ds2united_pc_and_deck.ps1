<#
.SYNOPSIS
Builds and installs DS2 United on this Windows PC, with an optional Steam Deck install.
.EXAMPLE
.\install_ds2united_pc_and_deck.ps1
.EXAMPLE
.\install_ds2united_pc_and_deck.ps1 -DeckHost steamdeck
.DESCRIPTION
Pass a Deck IP address or hostname to -DeckHost to install on both devices.
The Deck install uses OpenSSH key or agent authentication and defaults to the
internal Steam library. Pass -DeckGamePath for a game in another Deck library.
Close Dead Space 2 and the configurator on the PC before running, and close
Dead Space 2 on the Deck if you are updating it.
#>
[CmdletBinding()]
param(
    [string]$DeckHost,
    [string]$DeckUser = 'deck',
    [ValidateRange(1, 65535)] [int]$Port = 22,
    [string]$DeckGamePath = '/home/deck/.local/share/Steam/steamapps/common/Dead Space 2',
    [string]$LocalGamePath,
    [switch]$DeckOnly,
    [switch]$CheckOnly
)

$ErrorActionPreference = 'Stop'
$updateDeck = ![string]::IsNullOrWhiteSpace($DeckHost)
if ($DeckOnly -and !$updateDeck) { throw 'DeckOnly requires DeckHost.' }
if ($CheckOnly -and !$DeckOnly) { throw 'CheckOnly requires DeckOnly.' }
if ($LocalGamePath) {
    $LocalGamePath = (Resolve-Path -LiteralPath $LocalGamePath).ProviderPath
    if (!(Test-Path -LiteralPath (Join-Path $LocalGamePath 'deadspace2.exe') -PathType Leaf)) {
        throw "No deadspace2.exe in '$LocalGamePath'."
    }
}

function Quote-Shell([string]$value) {
    return "'" + $value.Replace("'", ("'" + '"' + "'" + '"' + "'")) + "'"
}

function Invoke-Deck([string]$script, [string[]]$arguments) {
    $quoted = ($arguments | ForEach-Object { Quote-Shell $_ }) -join ' '
    $script | & $ssh -p $Port @connection $deck "tr -d '\r' | sh -s -- $quoted"
    if ($LASTEXITCODE -ne 0) { throw "Steam Deck command failed (SSH exit $LASTEXITCODE)." }
}

$checkDeck = @'
set -eu
test -f "$1/deadspace2.exe" || { echo "No deadspace2.exe in $1" >&2; exit 1; }
if pgrep -ix 'deadspace2[.]exe' >/dev/null; then
    echo "Close Dead Space 2 on the Steam Deck first." >&2
    exit 1
fi
command -v python3 >/dev/null
command -v sha256sum >/dev/null
command -v flock >/dev/null
'@

$installDeck = @'
set -eu
game=$1
stage=$2
defaults="$game/DS2United_backup/defaults.ini"
old_ini="$game/plugins/DS2United.ini"
backup_root="$game/DS2United_backup"
mkdir -p -- "$backup_root"
exec 9>"$backup_root/.install.lock"
flock -n 9 || { echo "Another Deck install is running." >&2; exit 1; }
cd -- "$stage"
sha256sum --quiet -c SHA256SUMS
python3 update_united_ini.py DS2United.ini "$old_ini" "$defaults" DS2United.updated.ini

if pgrep -ix 'deadspace2[.]exe' >/dev/null; then
    echo "Dead Space 2 started on the Steam Deck before the update could be installed." >&2
    exit 1
fi
mkdir -p -- "$game/plugins"
backup=$(mktemp -d "$backup_root/$(date +%Y-%m-%d_%H-%M-%S).XXXXXXXX")
mkdir -- "$backup/plugins"
for path in dinput8.dll plugins/DS2United.asi plugins/DS2United.ini; do
    if test -f "$game/$path"; then cp -p -- "$game/$path" "$backup/$path"; fi
done
if test -f "$defaults"; then cp -p -- "$defaults" "$backup/defaults.ini"; fi

incoming=$(mktemp -d "$game/.ds2united-install.XXXXXXXX")
trap 'rm -f -- "$incoming/dinput8.dll" "$incoming/DS2United.asi" "$incoming/DS2United.ini" "$incoming/defaults.ini"; rmdir -- "$incoming"' EXIT
install -m 755 -- dinput8.dll "$incoming/dinput8.dll"
install -m 755 -- DS2United.asi "$incoming/DS2United.asi"
install -m 644 -- DS2United.updated.ini "$incoming/DS2United.ini"
install -m 644 -- DS2United.ini "$incoming/defaults.ini"

mv -f -- "$incoming/dinput8.dll" "$game/dinput8.dll"
mv -f -- "$incoming/DS2United.asi" "$game/plugins/DS2United.asi"
mv -f -- "$incoming/DS2United.ini" "$old_ini"
mv -f -- "$incoming/defaults.ini" "$defaults"
for legacy in DS2RandomizerObserver.asi HaferSprawl.asi DS2Coop.asi; do
    if test -f "$game/plugins/$legacy"; then
        mv -- "$game/plugins/$legacy" "$backup/plugins/$legacy"
    fi
done
cmp -- dinput8.dll "$game/dinput8.dll"
cmp -- DS2United.asi "$game/plugins/DS2United.asi"
cmp -- DS2United.updated.ini "$old_ini"
cmp -- DS2United.ini "$defaults"
printf 'Steam Deck installed and verified. Backup: %s\n' "$backup"
'@

if (!$DeckOnly -and (Get-Process -Name deadspace2, DS2UnitedConfig -ErrorAction SilentlyContinue)) {
    throw 'Close Dead Space 2 and DS2UnitedConfig on the PC before running this script.'
}
if ($updateDeck) {
    if ($DeckHost -notmatch '^[a-zA-Z0-9][a-zA-Z0-9.-]*$' -or $DeckUser -notmatch '^[a-zA-Z_][a-zA-Z0-9_.-]*$') {
        throw 'Use an SSH hostname or IPv4 address and a valid SSH username.'
    }
    if (!$DeckGamePath.StartsWith('/') -or $DeckGamePath -match '[\r\n]') {
        throw 'DeckGamePath must be an absolute Linux path.'
    }
    $deck = "$DeckUser@$DeckHost"
    $connection = @('-o', 'BatchMode=yes', '-o', 'ConnectTimeout=10')
    $ssh = (Get-Command ssh.exe).Source
    $scp = (Get-Command scp.exe).Source
    if (!$CheckOnly) { Invoke-Deck $checkDeck @($DeckGamePath) }
}

$mutex = New-Object System.Threading.Mutex($false, 'Global\DS2UnitedAutoUpdate')
$locked = $false
$stage = $null
$localStage = $null
try {
    try { $locked = $mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $locked = $true }
    if (!$locked) { throw 'A DS2 United update is already running on the PC.' }

    if (!$DeckOnly) {
        if ($LocalGamePath) { & "$PSScriptRoot\install_ds2united.cmd" $LocalGamePath }
        else { & "$PSScriptRoot\install_ds2united.cmd" }
        if ($LASTEXITCODE -ne 0) { throw "Windows build or install failed (exit $LASTEXITCODE)." }
        $game = (Get-Content -LiteralPath "$PSScriptRoot\install_path.txt" -Raw).Trim()
        foreach ($file in @(@('build\DS2United.asi', 'plugins\DS2United.asi'), @('build\markerpatch-united\dinput8.dll', 'dinput8.dll'))) {
            if ((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $file[0])).Hash -ne
                (Get-FileHash -LiteralPath (Join-Path $game $file[1])).Hash) {
                throw "The Windows install did not match the build for $($file[1])."
            }
        }
        Write-Host 'Windows install verified.'
        if (!$updateDeck) {
            Write-Host 'Steam Deck skipped because no DeckHost was supplied.'
            return
        }

        $payload = @(
            "$PSScriptRoot\build\DS2United.asi",
            "$PSScriptRoot\build\markerpatch-united\dinput8.dll",
            "$PSScriptRoot\build\DS2United.ini",
            "$PSScriptRoot\tools\update_united_ini.py",
            "$PSScriptRoot\tools\ini_default_history.txt"
        )
    }
    $localStage = Join-Path ([IO.Path]::GetTempPath()) ('ds2united-' + [guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($localStage) | Out-Null
    if ($DeckOnly) {
        if (!$LocalGamePath) {
            $LocalGamePath = (Get-Content -LiteralPath "$PSScriptRoot\install_path.txt" -Raw).Trim()
        }
        if (!(Test-Path -LiteralPath "$LocalGamePath\deadspace2.exe" -PathType Leaf)) {
            throw 'Supply the Windows game folder with -LocalGamePath.'
        }
        # Never transfer the player's personal config, credentials or saves.
        Copy-Item -LiteralPath "$LocalGamePath\DS2United_backup\defaults.ini" -Destination "$localStage\DS2United.ini"
        $payload = @("$LocalGamePath\plugins\DS2United.asi", "$LocalGamePath\dinput8.dll",
                     "$localStage\DS2United.ini", "$PSScriptRoot\tools\update_united_ini.py",
                     "$PSScriptRoot\tools\ini_default_history.txt")
        Write-Host "Copying installed mod from $LocalGamePath to ${deck}:$DeckGamePath"
    }
    $manifest = Join-Path $localStage 'SHA256SUMS'
    $hashLines = foreach ($file in $payload) {
        "$((Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant())  $([IO.Path]::GetFileName($file))"
    }
    [IO.File]::WriteAllText($manifest, ($hashLines -join "`n") + "`n")

    if ($CheckOnly) { Write-Host 'Local payload verified. No SSH connection or install attempted.'; return }
    $remoteStage = & $ssh -p $Port @connection $deck 'mktemp -d /tmp/ds2united.XXXXXXXX'
    if ($LASTEXITCODE -ne 0 -or $remoteStage -isnot [string] -or $remoteStage -notmatch '^/tmp/ds2united\.[A-Za-z0-9]{8}$') {
        throw 'Could not create a staging folder on the Steam Deck.'
    }
    $stage = $remoteStage
    & $scp -P $Port @connection @payload $manifest "${deck}:${stage}/"
    if ($LASTEXITCODE -ne 0) { throw "Upload to the Deck failed (exit $LASTEXITCODE)." }
    Invoke-Deck $installDeck @($DeckGamePath, $stage)
} finally {
    if ($stage) {
        $quotedStage = Quote-Shell $stage
        & $ssh -p $Port @connection $deck "rm -f -- $quotedStage/DS2United.asi $quotedStage/dinput8.dll $quotedStage/DS2United.ini $quotedStage/DS2United.updated.ini $quotedStage/update_united_ini.py $quotedStage/ini_default_history.txt $quotedStage/SHA256SUMS && rmdir -- $quotedStage"
        if ($LASTEXITCODE -ne 0) { Write-Warning "Could not clean Deck staging folder $stage." }
    }
    if ($localStage) {
        Remove-Item -LiteralPath (Join-Path $localStage 'DS2United.ini') -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath (Join-Path $localStage 'SHA256SUMS') -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath $localStage -ErrorAction SilentlyContinue
    }
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}
