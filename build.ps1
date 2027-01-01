# Requires PowerShell 7, Blood, rcedit and LLVM.
param([string]$Database)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    # Single source of truth: bleek.conf -> generated identity + package version.
    & "$PSScriptRoot\sync-config.ps1"
    if ($LASTEXITCODE) { throw 'Identity sync failed' }
    $c = Get-Content (Join-Path $PSScriptRoot 'bleek.conf') -Raw | ConvertFrom-Json

    # Ship combo chosen by --self-profile shootout (2026-12-28): opt 3 + lto
    # thin had the fastest internal ultra-fast scan median (25ms vs 27ms for
    # opt z + lto full) with identical 461-app output.
    $options = @('--release', '--opt', '3', '--lto', 'thin')
    if ($Database) { $options += @('--db', $Database) }
    blood build -o $c.cli_exe @options
    if ($LASTEXITCODE) { throw 'Blood build failed' }
    rcedit.exe $c.cli_exe --set-icon "assets/$($c.name).ico" --set-file-version "$($c.version).0" --set-product-version "$($c.version).0" `
        --set-version-string ProductName $c.display --set-version-string FileDescription $c.description `
        --set-version-string OriginalFilename $c.gui_exe --set-version-string InternalName $c.name
    if ($LASTEXITCODE) { throw 'Resource embedding failed' }
    llvm-objcopy --subsystem=windows $c.cli_exe $c.gui_exe
    if ($LASTEXITCODE) { throw 'GUI packaging failed' }
    $stripped = "$($c.name).strip.exe"
    try {
        llvm-strip --strip-all $c.gui_exe -o $stripped
        if ($LASTEXITCODE) { throw 'Symbol stripping failed' }
        Move-Item -Force $stripped $c.gui_exe
    } finally {
        if (Test-Path $stripped) { Remove-Item -Force $stripped }
    }
} finally {
    Pop-Location
}
