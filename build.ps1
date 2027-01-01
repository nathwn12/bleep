# Requires PowerShell 7, Blood, rcedit and LLVM.
param([string]$Database)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    # Single version source: theme.blood VERSION. The manifest version in
    # package.blood is rewritten from it below (no-op when already equal)
    # and the PE file/product versions are stamped from it, so no second
    # hardcoded copy can drift.
    $theme = Get-Content theme.blood -Raw
    if ($theme -notmatch 'pub const VERSION: str = "([^"]+)"') { throw 'VERSION not found in theme.blood' }
    $ver = $Matches[1]
    $pkgPath = Join-Path $PSScriptRoot 'package.blood'
    $pkg = [IO.File]::ReadAllText($pkgPath)
    $pkgNew = [regex]::Replace($pkg, 'version:\s*"[^"]*"', "version: `"$ver`"", 1)
    if ($pkgNew -ne $pkg) {
        [IO.File]::WriteAllText($pkgPath, $pkgNew, (New-Object Text.UTF8Encoding($false)))
    }
    # Ship combo chosen by --self-profile shootout (2026-12-28): opt 3 + lto
    # thin had the fastest internal ultra-fast scan median (25ms vs 27ms for
    # opt z + lto full) with identical 461-app output.
    $options = @('--release', '--opt', '3', '--lto', 'thin')
    if ($Database) { $options += @('--db', $Database) }
    blood build -o bleed-cli.exe @options
    if ($LASTEXITCODE) { throw 'Blood build failed' }
    rcedit.exe bleed-cli.exe --set-icon assets/bleed.ico --set-file-version "$ver.0" --set-product-version "$ver.0" `
        --set-version-string ProductName Bleed --set-version-string FileDescription 'Bleed uninstaller' `
        --set-version-string OriginalFilename bleed.exe --set-version-string InternalName bleed
    if ($LASTEXITCODE) { throw 'Resource embedding failed' }
    llvm-objcopy --subsystem=windows bleed-cli.exe bleed.exe
    if ($LASTEXITCODE) { throw 'GUI packaging failed' }
    $stripped = 'bleed.strip.exe'
    try {
        llvm-strip --strip-all bleed.exe -o $stripped
        if ($LASTEXITCODE) { throw 'Symbol stripping failed' }
        Move-Item -Force $stripped bleed.exe
    } finally {
        if (Test-Path $stripped) { Remove-Item -Force $stripped }
    }
} finally {
    Pop-Location
}
