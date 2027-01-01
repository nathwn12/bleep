# Requires PowerShell 7, Blood, rcedit and LLVM.
param([string]$Database)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    # Single source of truth: bleep.conf -> generated identity + package version.
    & "$PSScriptRoot\sync-config.ps1"
    if ($LASTEXITCODE) { throw 'Identity sync failed' }
    $c = Get-Content (Join-Path $PSScriptRoot 'bleep.conf') -Raw | ConvertFrom-Json

    # Ship combo chosen by --self-profile shootout (2026-12-28): opt 3 + lto
    # thin had the fastest internal ultra-fast scan median (25ms vs 27ms for
    # opt z + lto full) with identical 461-app output.
    $options = @('--release', '--opt', '3', '--lto', 'thin')
    if ($Database) { $options += @('--db', $Database) }
    blood build -o $c.cli_exe @options
    if ($LASTEXITCODE) { throw 'Blood build failed' }
    $resourceArgs = @(
        '--set-icon', $c.icon
        '--set-file-version', "$($c.version).0"
        '--set-product-version', "$($c.version).0"
        '--set-version-string', 'ProductName', $c.display
        '--set-version-string', 'FileDescription', $c.description
        '--set-version-string', 'InternalName', $c.name
    )
    rcedit.exe $c.cli_exe @resourceArgs --set-version-string OriginalFilename $c.cli_exe
    if ($LASTEXITCODE) { throw 'CLI resource embedding failed' }
    llvm-objcopy --subsystem=windows $c.cli_exe $c.gui_exe
    if ($LASTEXITCODE) { throw 'GUI packaging failed' }
    # objcopy carries the CLI resource section into the GUI binary; restamp the GUI filename.
    rcedit.exe $c.gui_exe @resourceArgs --set-version-string OriginalFilename $c.gui_exe
    if ($LASTEXITCODE) { throw 'GUI resource embedding failed' }
    $stripped = "$($c.name).strip.exe"
    try {
        llvm-strip --strip-all $c.gui_exe -o $stripped
        if ($LASTEXITCODE) { throw 'Symbol stripping failed' }
        Move-Item -Force $stripped $c.gui_exe
    } finally {
        if (Test-Path $stripped) { Remove-Item -Force $stripped }
    }

    # Refresh the config-named Desktop delivery folder with forced overwrite.
    $dest = Join-Path ([Environment]::GetFolderPath('Desktop')) $c.name
    if (-not (Test-Path -LiteralPath $dest)) { New-Item -ItemType Directory -Path $dest -Force | Out-Null }
    foreach ($exe in @($c.cli_exe, $c.gui_exe)) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $exe) -Destination (Join-Path $dest $exe) -Force
    }
} finally {
    Pop-Location
}
