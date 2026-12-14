<#
.SYNOPSIS
One script that updates Dead Space 2 United everywhere: it builds the mod, places that build in a new
release folder under C:\claude\releases, installs it into the local game folder, copies the same files
to the Steam Deck over SSH, and finishes by saying which version each device updated from.

.DESCRIPTION
This one script replaces update_ds2united.cmd, update_ds2united_nolaunch.cmd, install_ds2united.cmd,
install_ds2united_pc_and_deck.ps1, update_deck.cmd and update_deck.ps1. The build scripts are left
alone: build_ds2coop.cmd, build_configurator.cmd and build_markerpatch_united.cmd still build into the
source tree's build\ folder (so only what changed is rebuilt), and this script copies what they made to
C:\claude\releases\DS2-United-<version>\. Everything after that installs from that release folder, so
what sits there is exactly what was installed.

  .\update_ds2united.ps1                    the newest release from GitHub (into auto-build\, see below)
  .\update_ds2united.ps1 "C:\path\x.zip"    that zip (or drop the zip on a shortcut to this file)
  .\update_ds2united.ps1 -GamePath "D:\Games\Dead Space 2"   use that game folder (remembered)
  .\update_ds2united.ps1 -DeckHost steamdeck                 Deck address, else deck_host.local
  .\update_ds2united.ps1 -SkipDeck                           the PC only
  .\update_ds2united.ps1 -ReportOnly                         build nothing: just report both versions
  .\update_ds2united.ps1 -FreshIni                           new default settings (your changes gone,
                                                            your player name kept)
  .\update_ds2united.ps1 -KeepIni                            leave plugins\DS2United.ini as it is
  .\update_ds2united.ps1 -Full                               rebuild the Marker Patch edition too
  .\update_ds2united.ps1 -Launch                             start Dead Space 2 through Steam at the end
  .\update_ds2united.ps1 -NoPause                            no "press a key" at the end (scheduled runs)

The source: the newest commit of the auto-update branch on GitHub is downloaded into auto-build\ next
to this tree (C:\claude\DS2-United-main-browser\auto-build) and the build runs there, so this tree -
your working copy - is never overwritten by an update. The commit auto-build\ holds is remembered in
auto-build\.ds2united-source and skipped when it has not changed. A given zip (-Zip) is unpacked into
auto-build\ instead; offline, the release already in auto-build\ is reused, and only when there is none
at all (and no waiting DS2-United-main*.zip in this folder, its parent, the game folder or Downloads)
does the old path build this tree, saying so. A zip given with -Zip is deleted once everything worked
(-KeepZip leaves it; a failed run always leaves it).

The Deck: OpenSSH key authentication as user deck. The address comes from -DeckHost or from
deck_host.local next to this script. Nothing personal goes over SSH: only the plugin, the Marker Patch
dll, the default settings and the settings-merge helper. If the Deck cannot be reached (no address, the
machine off, the key not accepted) that step is skipped with a line saying why; the PC install still
happens and the run still counts as successful.

Close Dead Space 2 on both machines first. What an install replaces goes to <game>\DS2United_backup\
<date-time>\ on each device, and the settings window (DS2UnitedConfig.exe) is closed for you.
#>
[CmdletBinding()]
param(
    [Parameter(Position = 0)][string]$Zip,
    [string]$GamePath,
    [string]$DeckHost,
    [string]$DeckUser = 'deck',
    [ValidateRange(1, 65535)][int]$Port = 22,
    [string]$DeckGamePath = '/home/deck/.local/share/Steam/steamapps/common/Dead Space 2',
    [string]$ReleasesRoot = 'C:\claude\releases',
    [switch]$FreshIni,
    [switch]$KeepIni,
    [switch]$Full,
    [switch]$SkipDeck,
    [switch]$ReportOnly,
    [switch]$Launch,
    [switch]$NoPause,
    [switch]$KeepZip
)

$ErrorActionPreference = 'Stop'
$SRC = $PSScriptRoot
$failExit = 0              # set when a device was left behind, so the run ends with exit code 1
$pcFrom = $null            # what this PC had before the install (Installed / LastRun)
$deckFrom = $null          # what the Deck had before the install

function Say([string]$text) { Write-Host $text }
function Line([string]$label, [string]$value) { Write-Host ('{0,-22} {1}' -f ($label + ':'), $value) }

# does this folder hold the mod's source?
function Test-SourceFolder([string]$root) { return Test-Path -LiteralPath (Join-Path $root 'build_ds2coop.cmd') -PathType Leaf }

# the version string a source folder carries (src\united_version.h), '' when it has none
function Get-SourceVersion([string]$root) {
    $vf = Join-Path $root 'src\united_version.h'
    if (Test-Path -LiteralPath $vf -PathType Leaf) {
        $m = [regex]::Match((Get-Content -LiteralPath $vf -Raw), 'DS2UNITED_VERSION\s+"([^"]+)"')
        if ($m.Success) { return $m.Groups[1].Value }
    }
    return ''
}

# unpack a source archive and overlay it onto the build folder (build\, .git\, .vs\ and
# install_path.txt are never touched)
function Sync-SourceFromArchive([string]$archive, [string]$destRoot) {
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ('ds2united-unpack-' + [guid]::NewGuid().ToString('N'))
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    try {
        [IO.Compression.ZipFile]::ExtractToDirectory($archive, $tmp)
    } catch {
        throw 'The zip could not be unpacked (is the download complete?).'
    }
    try {
        $new = if (Test-Path -LiteralPath (Join-Path $tmp 'build_ds2coop.cmd')) { $tmp }
               else { Get-ChildItem -LiteralPath $tmp -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'build_ds2coop.cmd') } | Select-Object -First 1 -ExpandProperty FullName }
        if (!$new) { throw 'The zip holds no DS2 United source (no build_ds2coop.cmd in it).' }
        New-Item -ItemType Directory -Force -Path $destRoot | Out-Null
        robocopy $new $destRoot /E /NFL /NDL /NJH /NJS /NP /R:2 /W:1 /XD "$new\build" "$new\.git" "$new\.vs" /XF install_path.txt | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "Copying the new files failed (robocopy $LASTEXITCODE): is a file open in an editor?" }
    } finally {
        Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
    }
}

# ---------------------------------------------------------------- the game folder (as install_ds2united.cmd found it)
function Find-GameFolder {
    $saved = Join-Path $SRC 'install_path.txt'
    if (Test-Path -LiteralPath $saved) {
        $p = (Get-Content -LiteralPath $saved -Raw).Trim()
        if ($p -and (Test-Path -LiteralPath (Join-Path $p 'deadspace2.exe') -PathType Leaf)) { return $p }
    }
    # Steam's own library list: wherever the game was installed or moved to
    $steam = (Get-ItemProperty -Path 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamPath
    $libs = @()
    if ($steam) {
        $libs += $steam
        $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
        if (Test-Path -LiteralPath $vdf) {
            $libs += (Select-String -LiteralPath $vdf -Pattern '\x22path\x22\s+\x22([^\x22]+)\x22' -AllMatches |
                      ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value -replace '\\\\', '\' })
        }
    }
    foreach ($l in $libs) {
        $g = Join-Path $l 'steamapps\common\Dead Space 2'
        if (Test-Path -LiteralPath (Join-Path $g 'deadspace2.exe') -PathType Leaf) { return $g }
    }
    foreach ($g in @("$env:ProgramFiles\Steam\steamapps\common\Dead Space 2",
                     "${env:ProgramFiles(x86)}\Steam\steamapps\common\Dead Space 2",
                     "$env:ProgramFiles\EA Games\Dead Space 2",
                     "${env:ProgramFiles(x86)}\Origin Games\Dead Space 2",
                     'C:\SteamLibrary\steamapps\common\Dead Space 2',
                     'D:\SteamLibrary\steamapps\common\Dead Space 2',
                     'E:\SteamLibrary\steamapps\common\Dead Space 2',
                     'C:\steam\steamapps\common\Dead Space 2',
                     'D:\steam\steamapps\common\Dead Space 2')) {
        if (Test-Path -LiteralPath (Join-Path $g 'deadspace2.exe') -PathType Leaf) { return $g }
    }
    # asked for once, then remembered in install_path.txt; a scheduled run cannot answer, so it stops here
    if ([Environment]::UserInteractive) {
        $p = Read-Host 'Where is Dead Space 2 installed? (the folder with deadspace2.exe)'
        return ($p -replace '"', '')
    }
    return ''
}

# ------------------------------------------------- the version a device is running now (before this install)
# Installed: DS2United_backup\installed_version.txt, which every install by this script writes; then
# plugins\DS2UnitedLastRun.txt, written by the mod on every game start; and only if neither exists, a
# version string read out of the plugin file itself (older installs predate both markers).
function Get-DeviceVersions([string]$gameFolder) {
    $lastRun = ''
    $file = Join-Path $gameFolder 'plugins\DS2UnitedLastRun.txt'
    if (Test-Path -LiteralPath $file -PathType Leaf) {
        $v = (Get-Content -LiteralPath $file -Raw).Trim()
        if ($v -match '^\d+\.\d+\.\d+\.\d+$') { $lastRun = $v }
    }
    $installed = ''
    $marker = Join-Path $gameFolder 'DS2United_backup\installed_version.txt'
    if (Test-Path -LiteralPath $marker -PathType Leaf) {
        $v = (Get-Content -LiteralPath $marker -Raw).Trim()
        if ($v -match '^\d+\.\d+\.\d+\.\d+$') { $installed = $v }
    }
    if (!$installed) { $installed = $lastRun }
    if (!$installed) {
        $asi = Join-Path $gameFolder 'plugins\DS2United.asi'
        if (Test-Path -LiteralPath $asi -PathType Leaf) {
            $bytes = [System.IO.File]::ReadAllBytes($asi)
            $m = [regex]::Match([System.Text.Encoding]::ASCII.GetString($bytes), '0\.\d+\.\d+\.\d+')
            if ($m.Success) { $installed = $m.Value }
        }
    }
    [pscustomobject]@{ Installed = $installed; LastRun = $lastRun }
}

# remembered by the next run as "which version this device updated from"
function Save-InstalledVersion([string]$gameFolder, [string]$value) {
    Set-Content -LiteralPath (Join-Path $gameFolder 'DS2United_backup\installed_version.txt') -Value $value
}

# "0.1.3.330 -> 0.1.3.331", with a note when the build being replaced had never been run
function Format-Update([string]$before, [string]$after, [string]$lastRunBefore) {
    if (!$before) { return "nothing installed yet -> $after" }
    $text = "$before -> $after"
    if ($lastRunBefore -and $lastRunBefore -ne $before) { $text += " (the build you are replacing last ran as $lastRunBefore)" }
    return $text
}

# ------------------------------------------------------------------------ the Steam Deck over SSH
function Quote-Shell([string]$value) { return "'" + $value.Replace("'", ("'" + '"' + "'" + '"' + "'")) + "'" }

# ssh writes its own messages to stderr, which PowerShell turns into error records: flatten them back
# to plain text so a skip message says "ssh: connect to host ... timed out" and nothing else.
function Read-NativeOutput([object[]]$items) {
    ($items | ForEach-Object { if ($_ -is [System.Management.Automation.ErrorRecord]) { $_.Exception.Message } else { [string]$_ } }) -join "`n"
}

$deckCheck = @'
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

$deckVersion = @'
set -u
game=$1
installed=''
if test -f "$game/DS2United_backup/installed_version.txt"; then installed=$(tr -d '\r\n' < "$game/DS2United_backup/installed_version.txt"); fi
last=''
if test -f "$game/plugins/DS2UnitedLastRun.txt"; then last=$(tr -d '\r\n' < "$game/plugins/DS2UnitedLastRun.txt"); fi
test -n "$installed" || installed="$last"
if test -z "$installed" && test -f "$game/plugins/DS2United.asi"; then
    installed=$(grep -a -m1 -oE '0\.[0-9]+\.[0-9]+\.[0-9]+' "$game/plugins/DS2United.asi" 2>/dev/null || true)
fi
printf '%s\t%s\n' "$installed" "$last"
'@

# the Deck answers "<installed>\t<last run>", same shape as Get-DeviceVersions gives for this PC
function Read-DeckVersions([string]$text) {
    $parts = ($text -split "`t")
    [pscustomobject]@{ Installed = $parts[0].Trim(); LastRun = $(if ($parts.Count -gt 1) { $parts[1].Trim() } else { '' }) }
}

$deckInstall = @'
set -eu
game=$1
stage=$2
version=$3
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
printf '%s\n' "$version" > "$backup_root/installed_version.txt"
printf 'Steam Deck installed and verified. Backup: %s\n' "$backup"
'@

function Invoke-Deck([string]$script, [string[]]$arguments) {
    $ErrorActionPreference = 'Continue'      # ssh writes to stderr; do not let that look like an error
    $quoted = ($arguments | ForEach-Object { Quote-Shell $_ }) -join ' '
    $out = Read-NativeOutput ($script | & $ssh @connection $deck "tr -d '\r' | sh -s -- $quoted" 2>&1)
    if ($LASTEXITCODE -ne 0) { throw "Steam Deck: $($out.Trim()) (exit $LASTEXITCODE)" }
    return $out.Trim()
}

# What went wrong with SSH, in words the player can act on. Returns '' when the Deck answered.
function Try-DeckConnection {
    if ($SkipDeck) { return 'skipped (-SkipDeck)' }
    if (!$DeckHost) {
        $saved = Join-Path $SRC 'deck_host.local'
        if (Test-Path -LiteralPath $saved -PathType Leaf) { $DeckHost = (Get-Content -LiteralPath $saved -Raw).Trim() }
    }
    if (!$DeckHost) { return 'skipped: no Deck address (-DeckHost, or the address in deck_host.local)' }
    if ($DeckHost -notmatch '^[a-zA-Z0-9][a-zA-Z0-9.-]*$' -or $DeckUser -notmatch '^[a-zA-Z_][a-zA-Z0-9_.-]*$') {
        return "skipped: '$DeckHost' is not an SSH hostname or IPv4 address"
    }
    if (!$DeckGamePath.StartsWith('/') -or $DeckGamePath -match '[\r\n]') {
        return 'skipped: the Deck game path must be an absolute Linux path (-DeckGamePath)'
    }
    $sshInfo = Get-Command ssh.exe -ErrorAction SilentlyContinue
    if (!$sshInfo) { return 'skipped: the OpenSSH client (ssh.exe) is not installed' }
    $script:ssh = $sshInfo.Source
    $scpInfo = Get-Command scp.exe -ErrorAction SilentlyContinue
    if (!$scpInfo) { return 'skipped: the OpenSSH copy client (scp.exe) is not installed' }
    $script:scp = $scpInfo.Source
    $script:deck = "$DeckUser@$DeckHost"
    $script:connection = @('-o', 'BatchMode=yes', '-o', 'ConnectTimeout=10')

    $ErrorActionPreference = 'Continue'
    $out = Read-NativeOutput (& $ssh @connection $deck 'true' 2>&1)
    if ($LASTEXITCODE -eq 0) { return '' }
    $text = $out.Trim()
    if ($text -match 'Permission denied') { return "skipped: the Deck refused this key for $script:deck (set up SSH key authentication)" }
    $first = ($text -split "`n")[0].Trim()
    if ($text -match 'timed out|No route| unreachable|Connection refused|host is down') { return "skipped: $DeckHost did not answer ($first)" }
    return "skipped: could not open an SSH session to $script:deck ($first)"
}

# ------------------------------------------------------------------------ the run
$mutex = New-Object System.Threading.Mutex($false, 'Global\DS2UnitedAutoUpdate')
$locked = $false
$release = ''
try {
    try { $locked = $mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $locked = $true }
    if (!$locked) { throw 'Another DS2 United update is already running.' }

    # ---- where the game is, and what each device runs now
    if ($GamePath) {
        $game = (Resolve-Path -LiteralPath $GamePath).ProviderPath
        if (!(Test-Path -LiteralPath (Join-Path $game 'deadspace2.exe') -PathType Leaf)) { throw "No deadspace2.exe in '$game'." }
    } else {
        $game = Find-GameFolder
    }
    if (!$game -or !(Test-Path -LiteralPath (Join-Path $game 'deadspace2.exe') -PathType Leaf)) {
        throw "No Dead Space 2 install found. Give its folder: .\update_ds2united.ps1 -GamePath `"D:\Games\Dead Space 2`""
    }
    Set-Content -LiteralPath (Join-Path $SRC 'install_path.txt') -Value $game   # remembered for the next run

    # ---- the source to build: GitHub first. The newest commit of the release branch (auto-update) is
    #      downloaded into its own folder, auto-build\ next to this tree, and the build runs there, so
    #      this tree - your working copy - is never overwritten by an update. A given zip (-Zip) is used
    #      instead of GitHub. Offline, the release already in auto-build\ is reused; only when there is
    #      none at all (and no waiting zip) does the old path build this tree, saying so loudly.
    $buildRoot = Join-Path (Split-Path -Parent $SRC) 'auto-build'
    $srcMarker = Join-Path $buildRoot '.ds2united-source'
    $zipItem = $null
    $sourceNote = ''
    if ($ReportOnly) {
        # a report downloads nothing
        if (!(Test-SourceFolder $buildRoot)) { $buildRoot = $SRC }
        $sourceNote = "report only, nothing downloaded ($buildRoot)"
    } elseif ($Zip) {
        if (!(Test-Path -LiteralPath $Zip -PathType Leaf)) { throw "`"$Zip`" does not exist." }
        $zipItem = Get-Item -LiteralPath $Zip
        Line 'Zip' "$($zipItem.FullName) ($($zipItem.LastWriteTime.ToString('yyyy-MM-dd HH:mm')))"
        Sync-SourceFromArchive $zipItem.FullName $buildRoot
        $sourceNote = "the zip that was given -> $buildRoot"
    } else {
        $repo = ''
        foreach ($r in @('fork', 'origin')) {
            try {
                $url = ((& git -C $SRC remote get-url $r 2>$null | Out-String)).Trim()
                if ($url -match 'github\.com[:/]+([^/]+)/([^/]+?)(\.git)?\s*$') { $repo = "$($Matches[1])/$($Matches[2])"; break }
            } catch { }
        }
        if (!$repo) { $repo = 'SmurgBurglar/DS2-United-super-turbo-championship-edition' }
        $sha = ''
        try {
            [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
            $commit = Invoke-RestMethod -UseBasicParsing `
                -Headers @{ 'User-Agent' = 'ds2united-auto-update'; 'Accept' = 'application/vnd.github+json' } `
                -Uri "https://api.github.com/repos/$repo/commits/auto-update" -TimeoutSec 30
            $sha = "$($commit.sha)"
        } catch { Say "GitHub: could not read the newest commit ($($_.Exception.Message))." }
        $sha8 = if ($sha.Length -ge 8) { $sha.Substring(0, 8) } else { $sha }
        $have = if (Test-Path -LiteralPath $srcMarker -PathType Leaf) { (Get-Content -LiteralPath $srcMarker -Raw).Trim() } else { '' }
        $have8 = if ($have.Length -ge 8) { $have.Substring(0, 8) } else { $have }
        $ghOk = $false
        if ($sha -and $sha -eq $have -and (Test-SourceFolder $buildRoot)) {
            $sourceNote = "GitHub $repo@$sha8, already in $buildRoot"
        } elseif ($sha) {
            try {
                Say "GitHub: downloading $repo@$sha8 into $buildRoot ..."
                $tmpZip = Join-Path ([IO.Path]::GetTempPath()) ('ds2united-gh-' + [guid]::NewGuid().ToString('N') + '.zip')
                try {
                    Invoke-WebRequest -UseBasicParsing -Headers @{ 'User-Agent' = 'ds2united-auto-update' } `
                        -Uri "https://github.com/$repo/archive/$sha.zip" -OutFile $tmpZip -TimeoutSec 300
                    Sync-SourceFromArchive $tmpZip $buildRoot
                    Set-Content -LiteralPath $srcMarker -Value $sha
                    $sourceNote = "GitHub $repo@$sha8 -> $buildRoot"
                    $ghOk = $true
                } finally {
                    Remove-Item -LiteralPath $tmpZip -Force -ErrorAction SilentlyContinue
                }
            } catch { Say "GitHub: $($_.Exception.Message)" }
        }
        if (!$ghOk) {
            # offline: the release already downloaded, a waiting zip, or - last resort - this tree
            if (Test-SourceFolder $buildRoot) {
                $sourceNote = "GitHub not reached: the release already in $buildRoot (commit $have8)"
                Say "Warning: $sourceNote"
            } else {
                # the newest DS2-United-main*.zip in this folder, its parent, the game folder or Downloads
                # that really holds the mod's source; only used when it is newer than what is built here now
                $dirs = @($SRC, (Split-Path -Parent $SRC), $game)
                $downloads = Join-Path ([Environment]::GetFolderPath('UserProfile')) 'Downloads'
                if (Test-Path -LiteralPath $downloads) { $dirs += $downloads }
                $newestSource = (Get-ChildItem -LiteralPath (Join-Path $SRC 'src') -Recurse -File -ErrorAction SilentlyContinue |
                                 Measure-Object -Property LastWriteTime -Maximum).Maximum
                foreach ($d in $dirs) {
                    if (!(Test-Path -LiteralPath $d)) { continue }
                    foreach ($c in (Get-ChildItem -LiteralPath $d -Filter 'DS2-United-main*.zip' -File |
                                    Sort-Object LastWriteTime -Descending)) {
                        try {
                            Add-Type -AssemblyName System.IO.Compression.FileSystem
                            $a = [IO.Compression.ZipFile]::OpenRead($c.FullName)
                            $holdsSource = @($a.Entries | Where-Object { $_.FullName -match '(^|/)build_ds2coop\.cmd$' }).Count -gt 0
                            $a.Dispose()
                            if ($holdsSource -and (!$newestSource -or $c.LastWriteTime -gt $newestSource)) { $zipItem = $c }
                        } catch { }
                    }
                    if ($zipItem) { break }
                }
                if ($zipItem) {
                    Line 'Zip' "$($zipItem.FullName) ($($zipItem.LastWriteTime.ToString('yyyy-MM-dd HH:mm')))"
                    Sync-SourceFromArchive $zipItem.FullName $buildRoot
                    $sourceNote = "GitHub not reached: the waiting zip -> $buildRoot"
                } else {
                    $buildRoot = $SRC
                    $sourceNote = "GitHub not reached and nothing downloaded: THIS tree (the old path)"
                    Say "Warning: $sourceNote"
                    Say '  Whatever this folder contains right now is what gets installed.'
                }
            }
        }
    }

    # ---- the version this build carries (src\united_version.h in the build folder)
    $version = Get-SourceVersion $buildRoot
    if (!$version) { throw "No version in $buildRoot\src\united_version.h (DS2UNITED_VERSION)." }
    $cfg = Join-Path $buildRoot 'tools\RandomizerConfig\RandomizerConfig.cs'
    if ((Test-Path -LiteralPath $cfg -PathType Leaf) -and
        ((Get-Content -LiteralPath $cfg -Raw) -notmatch [regex]::Escape("`"$version`""))) {
        Say "Warning: the settings window still says another version than $version (ReleaseVersion in RandomizerConfig.cs)."
    }

    $deckProblem = Try-DeckConnection
    if ($ReportOnly) {
        $nowPc = Get-DeviceVersions $game
        Line 'Windows install' ("$(if ($nowPc.Installed) { $nowPc.Installed } else { 'nothing installed yet' })  ($game)")
        if (!$deckProblem) {
            $null = Invoke-Deck $deckCheck @($DeckGamePath)
            $nowDeck = Read-DeckVersions (Invoke-Deck $deckVersion @($DeckGamePath))
            Line 'Steam Deck' ("$(if ($nowDeck.Installed) { $nowDeck.Installed } else { 'nothing installed yet' })  ($script:deck`:$DeckGamePath)")
        } else {
            Line 'Steam Deck' $deckProblem
        }
        Line 'Source' "$version  ($buildRoot)"
        return
    }

    # ---- the game must be closed; the settings window is closed for you
    if (Get-Process -Name deadspace2 -ErrorAction SilentlyContinue) {
        throw 'Dead Space 2 is running: close it first (its files cannot be replaced while it runs).'
    }
    if (Get-Process -Name DS2UnitedConfig -ErrorAction SilentlyContinue) {
        Say 'The DS2 United settings window is open: closing it.'
        Say '  If it asks whether to save your changes, answer it (30 s).'
        Stop-Process -Name DS2UnitedConfig -ErrorAction SilentlyContinue
        for ($i = 0; $i -lt 30; $i++) {
            if (!(Get-Process -Name DS2UnitedConfig -ErrorAction SilentlyContinue)) { break }
            Start-Sleep -Seconds 1
        }
        if (Get-Process -Name DS2UnitedConfig -ErrorAction SilentlyContinue) {
            Say '  still open after 30 s: closed without saving.'
            Stop-Process -Name DS2UnitedConfig -Force -ErrorAction SilentlyContinue
            Start-Sleep -Seconds 1
        }
    }

    # ---- build in the build folder (auto-build\), then make the release folder
    Push-Location $buildRoot
    try {
        Say ''
        Say '=== DS2United.asi'
        & "$buildRoot\build_ds2coop.cmd"
        if ($LASTEXITCODE -ne 0) { throw "Building DS2United.asi failed (exit $LASTEXITCODE)." }

        Say ''
        Say '=== DS2UnitedConfig.exe'
        & "$buildRoot\build_configurator.cmd"
        if ($LASTEXITCODE -ne 0) { throw "Building DS2UnitedConfig.exe failed (exit $LASTEXITCODE)." }

        $marker = Join-Path $buildRoot 'build\markerpatch-united\dinput8.dll'
        if ($Full -or !(Test-Path -LiteralPath $marker)) {
            Say ''
            Say '=== Marker Patch United edition (dinput8.dll)'
            & "$buildRoot\build_markerpatch_united.cmd"
            if ($LASTEXITCODE -ne 0) { throw "Building the Marker Patch edition failed (exit $LASTEXITCODE)." }
        }

        Say ''
        Say '=== DS2United.ini (the settings this version ships)'
        & python tools\build_united_ini.py build\DS2United.ini
        if ($LASTEXITCODE -ne 0) { throw "Building DS2United.ini failed (exit $LASTEXITCODE)." }

        Say ''
        Say '=== Native settings menus'
        & python tools\build_settings_menus.py --game "$game"
        if ($LASTEXITCODE -ne 0) { Say '  Native menu generation failed. The mod can use the stock scrolling layout.' }

        Say ''
        Say '=== Game fonts (PS4 button prompts, the Unitology font)'
        & python tools\build_text_assets.py --game "$game"
        if ($LASTEXITCODE -ne 0) { Say '  The fonts copy was not built. The game keeps its stock fonts.' }
    } finally { Pop-Location }

    # ---- the new build place: C:\claude\releases\DS2-United-<version>
    $release = Join-Path $ReleasesRoot "DS2-United-$version"
    if (Test-Path -LiteralPath $release) {
        $kept = "$release.old-" + (Get-Date).ToString('yyyy-MM-dd_HH-mm-ss')
        Move-Item -LiteralPath $release -Destination $kept
        Say "  the previous release folder went to $kept"
    }
    New-Item -ItemType Directory -Force -Path $release | Out-Null
    foreach ($f in @('build\DS2United.asi', 'build\DS2United.pdb', 'build\DS2UnitedConfig.exe')) {
        $p = Join-Path $buildRoot $f
        if (!(Test-Path -LiteralPath $p)) {
            if ($f -eq 'build\DS2United.asi') { throw "The build produced no $f." }
            Say "  skipped   $f (not built)"
            continue
        }
        Copy-Item -LiteralPath $p -Destination $release
    }
    if (Test-Path -LiteralPath $marker) { Copy-Item -LiteralPath $marker -Destination $release }
    Copy-Item -LiteralPath (Join-Path $buildRoot 'build\DS2United.ini') -Destination $release

    # ---- what this PC updates from, before anything is replaced
    $pcFrom = Get-DeviceVersions $game

    # ---- install into the local game folder, from the release folder
    $stamp = (Get-Date).ToString('yyyy-MM-dd_HH-mm-ss')
    $backup = Join-Path $game "DS2United_backup\$stamp"
    New-Item -ItemType Directory -Force -Path (Join-Path $backup 'plugins') | Out-Null
    if (!(Test-Path -LiteralPath (Join-Path $game 'plugins'))) { New-Item -ItemType Directory -Path (Join-Path $game 'plugins') | Out-Null }
    Say ''
    Say "=== Installing into the game folder (the old files go to DS2United_backup\$stamp)"

    function Put([string]$fromRelease, [string]$inGame) {
        $src = Join-Path $release $fromRelease
        if (!(Test-Path -LiteralPath $src)) { Say "  missing   $fromRelease"; return $false }
        $dst = Join-Path $game $inGame
        try {
            if (Test-Path -LiteralPath $dst) { Copy-Item -LiteralPath $dst -Destination (Join-Path $backup $inGame) -Force }
            Copy-Item -LiteralPath $src -Destination $dst -Force
        } catch {
            Say "  FAILED    $inGame (is the game or the settings window still open?): $($_.Exception.Message)"
            return $false
        }
        Say "  installed $inGame"
        return $true
    }

    if (!(Put 'DS2United.asi' 'plugins\DS2United.asi')) { throw 'Could not install plugins\DS2United.asi.' }
    foreach ($pair in @(@('DS2United.pdb', 'plugins\DS2United.pdb'),
                        @('DS2UnitedConfig.exe', 'DS2UnitedConfig.exe'))) {
        if (!(Test-Path -LiteralPath (Join-Path $release $pair[0]))) { continue }   # not built this time
        if (!(Put $pair[0] $pair[1])) { Say "  the old $($pair[1]) stays in place" }
    }
    if (Test-Path -LiteralPath (Join-Path $release 'dinput8.dll')) {
        if (!(Put 'dinput8.dll' 'dinput8.dll')) { throw 'Could not install dinput8.dll.' }
    }

    # plugins\DS2United.ini: your settings into the new version (-FreshIni / -KeepIni change that)
    $gameIni = Join-Path $game 'plugins\DS2United.ini'
    if ($KeepIni) {
        Say '  kept      plugins\DS2United.ini (-KeepIni)'
    } elseif ($FreshIni) {
        Say ''
        Say '=== DS2United.ini: the new defaults (your player name kept)'
        & python (Join-Path $buildRoot 'tools\keep_ini_name.py') "$gameIni" (Join-Path $release 'DS2United.ini') (Join-Path $release 'DS2United.fresh.ini')
        if ($LASTEXITCODE -ne 0) { throw 'Merging the settings failed.' }
        if (!(Put 'DS2United.fresh.ini' 'plugins\DS2United.ini')) { throw 'Could not install plugins\DS2United.ini.' }
    } else {
        Say ''
        Say '=== DS2United.ini: your settings into the new version'
        & python (Join-Path $buildRoot 'tools\update_united_ini.py') (Join-Path $release 'DS2United.ini') "$gameIni" `
            (Join-Path $game 'DS2United_backup\defaults.ini') (Join-Path $release 'DS2United.updated.ini')
        if ($LASTEXITCODE -ne 0) { throw 'Merging the settings failed.' }
        if (!(Put 'DS2United.updated.ini' 'plugins\DS2United.ini')) { throw 'Could not install plugins\DS2United.ini.' }
    }
    Copy-Item -LiteralPath (Join-Path $release 'DS2United.ini') -Destination (Join-Path $game 'DS2United_backup\defaults.ini') -Force
    Save-InstalledVersion $game $version

    # the old names of the plugin must not load next to it
    foreach ($legacy in @('DS2RandomizerObserver.asi', 'HaferSprawl.asi', 'DS2Coop.asi')) {
        $old = Join-Path $game "plugins\$legacy"
        if (Test-Path -LiteralPath $old) {
            Move-Item -LiteralPath $old -Destination (Join-Path $backup "plugins\$legacy") -Force
            Say "  moved out plugins\$legacy (an older build of the mod)"
        }
    }

    # ---- and the same files onto the Steam Deck
    $deckTo = ''
    if (!$deckProblem) {
        Say ''
        Say "=== Installing on the Steam Deck ($script:deck`:$DeckGamePath)"
        try {
            Invoke-Deck $deckCheck @($DeckGamePath)
            $deckFrom = Read-DeckVersions (Invoke-Deck $deckVersion @($DeckGamePath))
            $payload = @(
                (Join-Path $release 'DS2United.asi'),
                (Join-Path $release 'dinput8.dll'),
                (Join-Path $release 'DS2United.ini'),
                (Join-Path $buildRoot 'tools\update_united_ini.py'),
                (Join-Path $buildRoot 'tools\ini_default_history.txt')
            )
            foreach ($p in $payload) { if (!(Test-Path -LiteralPath $p)) { throw "Nothing to send: $p is missing." } }
            $stageLocal = Join-Path ([IO.Path]::GetTempPath()) ('ds2united-' + [guid]::NewGuid().ToString('N'))
            New-Item -ItemType Directory -Force -Path $stageLocal | Out-Null
            $manifest = Join-Path $stageLocal 'SHA256SUMS'
            $hashLines = foreach ($p in $payload) {
                "$((Get-FileHash -LiteralPath $p).Hash.ToLowerInvariant())  $([IO.Path]::GetFileName($p))"
            }
            [IO.File]::WriteAllText($manifest, ($hashLines -join "`n") + "`n")

            $remoteStage = & $ssh @connection $deck 'mktemp -d /tmp/ds2united.XXXXXXXX'
            if ($LASTEXITCODE -ne 0 -or $remoteStage -isnot [string] -or $remoteStage -notmatch '^/tmp/ds2united\.[A-Za-z0-9]{8}$') {
                throw 'Could not create a staging folder on the Steam Deck.'
            }
            & $scp -P $Port @connection @payload $manifest "${deck}:${remoteStage}/"
            if ($LASTEXITCODE -ne 0) { throw "Upload to the Deck failed (exit $LASTEXITCODE)." }
            Say ('  ' + (Invoke-Deck $deckInstall @($DeckGamePath, $remoteStage, $version)))
            $deckTo = $version
            Remove-Item -LiteralPath $stageLocal -Recurse -Force -ErrorAction SilentlyContinue
        } catch {
            # the PC is already installed: say so in the report and end with a failure code, rather
            # than pretending everything went through or losing the report altogether
            $deckProblem = "FAILED after the PC install: $($_.Exception.Message)"
            $failExit = 1
        } finally {
            if ($remoteStage) {
                $q = Quote-Shell $remoteStage
                & $ssh @connection $deck "rm -f -- $q/DS2United.asi $q/dinput8.dll $q/DS2United.ini $q/DS2United.updated.ini $q/update_united_ini.py $q/ini_default_history.txt $q/SHA256SUMS && rmdir -- $q" 2>&1 | Out-Null
            }
        }
    }

    if ($zipItem -and !$KeepZip -and !$failExit) {
        Remove-Item -LiteralPath $zipItem.FullName -Force -ErrorAction SilentlyContinue
        if (Test-Path -LiteralPath $zipItem.FullName) { Say 'The zip could not be deleted (open somewhere?); it stays.' }
    }

    # ---- the report: which version each device updated from
    Say ''
    Say '=== Done'
    Line 'Built release' "$version  ($release)"
    Line 'Built from' $sourceNote
    $pcNow = Get-DeviceVersions $game
    Line 'Windows install' ("{0}   ({1})" -f (Format-Update $pcFrom.Installed $pcNow.Installed $pcFrom.LastRun), $game)
    if (!$deckProblem) {
        Line 'Steam Deck' ("{0}   ({1}:{2})" -f (Format-Update $deckFrom.Installed $deckTo $deckFrom.LastRun), $script:deck, $DeckGamePath)
    } else {
        Line 'Steam Deck' $deckProblem
    }

    if ($Launch) {
        Say ''
        Say 'Starting Dead Space 2...'
        Start-Process 'steam://rungameid/47780'
    }
} catch {
    Write-Host ''
    Write-Host "Update stopped: $($_.Exception.Message)"
    if ($release) { Write-Host "The release folder built so far is $release." }
    exit 1
} finally {
    if ($locked) { $mutex.ReleaseMutex() }
    $mutex.Dispose()
}

if (-not $NoPause -and [Environment]::UserInteractive) { Read-Host 'Press Enter to close' | Out-Null }
exit $failExit
