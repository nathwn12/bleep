# Requires PowerShell 7, Blood, rcedit and LLVM.
# Builds build\bleep.exe and build\bleep-cli.exe, then delivers both to Desktop\<name>\.
param([string]$Database)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Push-Location $root
try {
    # Single source of truth: bleep.conf -> generated identity + package version.
    & (Join-Path $PSScriptRoot 'sync-config.ps1') -Root $root
    if ($LASTEXITCODE) { throw 'Identity sync failed' }
    $c = Get-Content (Join-Path $root 'bleep.conf') -Raw | ConvertFrom-Json
    $outDir = Join-Path $root 'build'
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    $cli = Join-Path $outDir $c.cli_exe
    $gui = Join-Path $outDir $c.gui_exe
    $icon = Join-Path $root $c.icon

    # Ship combo chosen by --self-profile shootout (2026-12-28): opt 3 + lto
    # thin had the fastest internal ultra-fast scan median (25ms vs 27ms for
    # opt z + lto full) with identical 461-app output.
    $options = @('--release', '--opt', '3', '--lto', 'thin')
    if ($Database) { $options += @('--db', $Database) }
    blood build -o $cli @options
    if ($LASTEXITCODE) { throw 'Blood build failed' }
    $resourceArgs = @(
        '--set-icon', $icon
        '--set-file-version', "$($c.version).0"
        '--set-product-version', "$($c.version).0"
        '--set-version-string', 'ProductName', $c.display
        '--set-version-string', 'FileDescription', $c.description
        '--set-version-string', 'InternalName', $c.name
    )
    rcedit.exe $cli @resourceArgs --set-version-string OriginalFilename $c.cli_exe
    if ($LASTEXITCODE) { throw 'CLI resource embedding failed' }
    llvm-objcopy --subsystem=windows $cli $gui
    if ($LASTEXITCODE) { throw 'GUI packaging failed' }
    # objcopy carries the CLI resource section into the GUI binary; restamp the GUI filename.
    rcedit.exe $gui @resourceArgs --set-version-string OriginalFilename $c.gui_exe
    if ($LASTEXITCODE) { throw 'GUI resource embedding failed' }
    $stripped = Join-Path $outDir "$($c.name).strip.exe"
    try {
        llvm-strip --strip-all $gui -o $stripped
        if ($LASTEXITCODE) { throw 'Symbol stripping failed' }
        Move-Item -Force $stripped $gui
    } finally {
        if (Test-Path -LiteralPath $stripped) { Remove-Item -Force -LiteralPath $stripped }
    }

    # Refresh the config-named Desktop delivery folder with forced overwrite.
    $dest = Join-Path ([Environment]::GetFolderPath('Desktop')) $c.name
    if (-not (Test-Path -LiteralPath $dest)) { New-Item -ItemType Directory -Path $dest -Force | Out-Null }
    foreach ($exe in @($c.cli_exe, $c.gui_exe)) {
        Copy-Item -LiteralPath (Join-Path $outDir $exe) -Destination (Join-Path $dest $exe) -Force
    }
    Write-Output "built $($c.name) $($c.version): $outDir -> $dest"
} finally {
    Pop-Location
}
