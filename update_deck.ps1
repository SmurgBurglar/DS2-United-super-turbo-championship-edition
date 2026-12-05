# Copy the installed Windows mod to an existing Deck game. Requires SSH key authentication.
# Check with -CheckOnly, then close the Deck game and run without -CheckOnly.
# Expect "Steam Deck installed and verified" and a backup path. Launch on the
# Deck and check the version in plugins/DS2United.log against the PC install.
[CmdletBinding()]
param(
    [string]$DeckHost,
    [string]$DeckUser,
    [int]$Port,
    [string]$DeckGamePath,
    [string]$LocalGamePath,
    [switch]$CheckOnly
)
$ErrorActionPreference = 'Stop'
if (!$PSBoundParameters.ContainsKey('DeckHost')) {
    $saved = Join-Path $PSScriptRoot 'deck_host.local'
    if (!(Test-Path -LiteralPath $saved)) { throw 'Supply -DeckHost or put the address in deck_host.local.' }
    $PSBoundParameters['DeckHost'] = (Get-Content -LiteralPath $saved -Raw).Trim()
}
& "$PSScriptRoot\install_ds2united_pc_and_deck.ps1" -DeckOnly @PSBoundParameters
