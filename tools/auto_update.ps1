# Dead Space 2 United: automatic updates (0.206; 0.207: every error logged, -UseBasicParsing). Run by the scheduled task that
# tools\install_auto_update.cmd makes (every 10 minutes); safe to run by hand too.
#
# When the update branch on GitHub has a new commit and Dead Space 2 is not running, it downloads
# that branch as a zip and runs update_ds2united.ps1 on it: your DS2United.ini kept (that script's
# default), the game not started, and the zip removed here. That one script builds, puts the build in
# C:\claude\releases, installs it into the game folder and onto the Steam Deck over SSH (skipped when
# the Deck cannot be reached) and reports which version each device updated from. The commit it
# installed is kept in %LOCALAPPDATA%\DS2United\auto_update.txt; a log of every run in auto_update.log
# next to it. Nothing happens while the game, or an update, runs.
param(
    [string]$Repo = "SmurgBurglar/DS2-United-super-turbo-championship-edition",
    [string]$Branch = "auto-update"
)
$ErrorActionPreference = "Stop"
$state = Join-Path $env:LOCALAPPDATA "DS2United"
New-Item -ItemType Directory -Force -Path $state | Out-Null
$shaFile = Join-Path $state "auto_update.txt"
$logFile = Join-Path $state "auto_update.log"
function Log([string]$text) { Add-Content -Path $logFile -Value ("{0:yyyy-MM-dd HH:mm:ss} {1}" -f (Get-Date), $text) }

# the game, or an update already running: nothing now
if (Get-Process -Name "deadspace2" -ErrorAction SilentlyContinue) { exit 0 }
$mutex = New-Object System.Threading.Mutex($false, "Global\DS2UnitedAutoUpdate")
if (-not $mutex.WaitOne(0)) { exit 0 }
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $headers = @{ "User-Agent" = "ds2united-auto-update"; "Accept" = "application/vnd.github+json" }
    try {
        $commit = Invoke-RestMethod -UseBasicParsing -Headers $headers -Uri "https://api.github.com/repos/$Repo/commits/$Branch" -TimeoutSec 30
    } catch {
        Log "could not ask GitHub for the newest commit: $($_.Exception.Message)"
        exit 0
    }
    $sha = $commit.sha
    $have = if (Test-Path $shaFile) { (Get-Content $shaFile -Raw).Trim() } else { "" }
    if ($sha -eq $have) { exit 0 }
    Log "new commit $sha on $Repo/$Branch ($($commit.commit.message.Split("`n")[0])); installed: $(if ($have) { $have } else { 'none' })"

    $zip = Join-Path $env:TEMP ("DS2-United-main-auto-" + $sha.Substring(0, 8) + ".zip")
    # -UseBasicParsing: Windows PowerShell 5.1 otherwise needs Internet Explorer's engine (0.207)
    Invoke-WebRequest -UseBasicParsing -Headers @{ "User-Agent" = "ds2united-auto-update" } -Uri "https://github.com/$Repo/archive/$sha.zip" -OutFile $zip -TimeoutSec 300
    Log "downloaded $zip ($([math]::Round((Get-Item $zip).Length / 1MB, 1)) MB): updating"
    if (Get-Process -Name "deadspace2" -ErrorAction SilentlyContinue) { Log "the game started meanwhile: next time"; Remove-Item $zip -Force; exit 0 }

    # the updater next to this script's folder (tools\..), the source folder
    $updater = Join-Path (Split-Path -Parent $PSScriptRoot) "update_ds2united.ps1"
    if (-not (Test-Path $updater)) { Log "no update_ds2united.ps1 at $updater"; exit 1 }
    # straight through in this run: -NoPause so it does not wait for a key, and no -Launch so the
    # game stays closed. Your settings are kept (the script's default) and -KeepZip leaves the zip
    # to be removed here.
    $powershell = Join-Path $env:SystemRoot "System32\WindowsPowerShell\v1.0\powershell.exe"
    if (-not (Test-Path $powershell)) { $powershell = "powershell.exe" }
    $p = Start-Process -FilePath $powershell `
        -ArgumentList @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$updater`"", "`"$zip`"", "-KeepZip", "-NoPause") `
        -Wait -PassThru -WindowStyle Minimized
    Remove-Item $zip -Force -ErrorAction SilentlyContinue
    if ($p.ExitCode -eq 0) {
        Set-Content -Path $shaFile -Value $sha
        Log "installed $sha"
    } else {
        Log "the updater ended with $($p.ExitCode): tried again next time"
    }
} catch {
    # 0.207: every error goes to the log (0.206 stopped after "new commit" without a word)
    Log "stopped: $($_.Exception.Message) (line $($_.InvocationInfo.ScriptLineNumber))"
} finally {
    $mutex.ReleaseMutex()
}
