# Regenerate all identity constants from bleek.conf (single source of truth).
# No version, brand, registry key, AppId or executable name is hardcoded in
# source, build scripts or installer scripts.
param([string]$Root = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
$c = Get-Content (Join-Path $Root 'bleek.conf') -Raw | ConvertFrom-Json
foreach ($k in @('name','display','version','publisher','description','app_id','registry_key','mutex','gui_exe','cli_exe','icon','support','min_os','arch')) {
    if (-not $c.$k) { throw "bleek.conf missing $k" }
}
$verParts = $c.version.Split('.')
if ($verParts.Length -ne 3) { throw 'version must be MAJOR.MINOR.PATCH' }
$osParts = $c.min_os.Split('.')
if ($osParts.Length -lt 2 -or $osParts.Length -gt 3) { throw 'min_os must be MAJOR.MINOR[.BUILD]' }
$osMajor = [int]$osParts[0]
$osMinor = [int]$osParts[1]
$fileVer = "$($c.version).0"
$gen = Join-Path $Root 'generated'
New-Item -ItemType Directory -Force -Path $gen | Out-Null
function Esc([string]$s) { $s.Replace('\', '\\').Replace('"', '\"') }
function Utf8NoBom([string]$path, [string]$text) {
    [IO.File]::WriteAllText($path, $text, (New-Object Text.UTF8Encoding($false)))
}
function QE([string]$s) { $s.Replace('"', '""') }

# Blood constants
$blood = @"
// GENERATED from bleek.conf by sync-config.ps1 -- do not edit.
namespace bleek

pub const NAME: str = "$(Esc $c.name)"
pub const DISPLAY: str = "$(Esc $c.display)"
pub const VERSION: str = "$(Esc $c.version)"
pub const PUBLISHER: str = "$(Esc $c.publisher)"
pub const DESCRIPTION: str = "$(Esc $c.description)"
pub const APP_ID: str = "$(Esc $c.app_id)"
pub const REG_KEY: str = "$(Esc $c.registry_key)"
pub const REG_ROOT: str = "$(Esc $c.registry_key)\\"
pub const MUTEX: str = "$(Esc $c.mutex)"
pub const GUI_EXE: str = "$(Esc $c.gui_exe)"
pub const CLI_EXE: str = "$(Esc $c.cli_exe)"
pub const ICON: str = "$(Esc $c.icon)"
pub const SUPPORT: str = "$(Esc $c.support)"
"@
Utf8NoBom (Join-Path $gen 'identity.blood') $blood

# Native C macros (UTF-16 and ANSI)
$hk = $c.registry_key.Replace('\', '\\')
$hkx = $hk + '\\'
$cHeader = @"
/* GENERATED from bleek.conf by sync-config.ps1 -- do not edit. */
#ifndef BLEEK_IDENTITY_H
#define BLEEK_IDENTITY_H
#define BLEEK_NAME "$(QE $c.name)"
#define BLEEK_NAME_W L"$(QE $c.name)"
#define BLEEK_DISPLAY "$(QE $c.display)"
#define BLEEK_DISPLAY_W L"$(QE $c.display)"
#define BLEEK_VERSION "$(QE $c.version)"
#define BLEEK_VERSION_W L"$(QE $c.version)"
#define BLEEK_PUBLISHER "$(QE $c.publisher)"
#define BLEEK_PUBLISHER_W L"$(QE $c.publisher)"
#define BLEEK_APP_ID "$(QE $c.app_id)"
#define BLEEK_APP_ID_W L"$(QE $c.app_id)"
#define BLEEK_REG_KEY "$(QE $c.registry_key)"
#define BLEEK_REG_KEY_W L"$(QE $hk)"
#define BLEEK_REG_PREFIX_W L"$(QE $hkx)"
#define BLEEK_MUTEX "$(QE $c.mutex)"
#define BLEEK_MUTEX_W L"$(QE $c.mutex)"
#define BLEEK_GUI_EXE "$(QE $c.gui_exe)"
#define BLEEK_GUI_EXE_W L"$(QE $c.gui_exe)"
#define BLEEK_CLI_EXE "$(QE $c.cli_exe)"
#define BLEEK_CLI_EXE_W L"$(QE $c.cli_exe)"
#define BLEEK_MIN_OS "$(QE $c.min_os)"
#define BLEEK_MIN_OS_W L"$(QE $c.min_os)"
#define BLEEK_ICON "$(QE $c.icon)"
#define BLEEK_SUPPORT "$(QE $c.support)"
#define BLEEK_SUPPORT_W L"$(QE $c.support)"
#define BLEEK_RECOVERY_KEY_W L"$(QE $hk)\\Recovery"
#define BLEEK_RESTART_KEY_W L"$(QE $hk)\\RestartChecks"
#endif
"@
# Root copy so `#include "identity.h"` resolves from the C source directory.
Utf8NoBom (Join-Path $gen 'identity.h') $cHeader
Utf8NoBom (Join-Path $Root 'identity.h') $cHeader

# Native asset embed directive (config-driven icon path; quoted #embed resolves
# relative to the including header, so the root copy matches caption.c).
$iconEmbed = @"
/* GENERATED from bleek.conf by sync-config.ps1 -- do not edit. */
#ifndef BLEEK_ICON_EMBED_H
#define BLEEK_ICON_EMBED_H
#embed "$(QE $c.icon)"
#endif
"@
Utf8NoBom (Join-Path $gen 'icon_embed.h') $iconEmbed
Utf8NoBom (Join-Path $Root 'icon_embed.h') $iconEmbed

# Inno Setup preprocessor constants
# Inno resolves [Setup] icon paths relative to the main .iss file (installer/).
$iconRel = if ($c.icon -match '^([A-Za-z]:\\|\\\\|\.\.\\)') { $c.icon.Replace('/', '\') } else { '..\' + $c.icon.Replace('/', '\') }
$iss = @"
; GENERATED from bleek.conf by sync-config.ps1 -- do not edit.
#define SetupIcon "$(QE $iconRel)"
#define AppName "$(QE $c.display)"
#define AppVersion "$(QE $c.version)"
#define VersionInfoVersion "$(QE $fileVer)"
#define AppId "{{$(QE $c.app_id)}"
#define AppPublisher "$(QE $c.publisher)"
#define AppMutex "$(QE $c.mutex)"
#define AppMinVersion "$(QE $c.min_os)"
#define AppArchitectures "$(QE $c.arch)"
#define GuiExe "$(QE $c.gui_exe)"
#define CliExe "$(QE $c.cli_exe)"
#define ProductDesc "$(QE $c.description)"
#define RegKey "$(QE $c.registry_key)"
"@
Utf8NoBom (Join-Path $gen 'installer.inc.iss') $iss

# Package manifest identity sync from bleek.conf (single source of truth)
function SubOnce([string]$text, [string]$pattern, [string]$value) {
    return ([regex]::new($pattern)).Replace($text, $value.Replace('$', '$$'), 1)
}
$pkgPath = Join-Path $Root 'package.blood'
$pkg = [IO.File]::ReadAllText($pkgPath)
$pkgNew = SubOnce $pkg 'version:\s*"[^"]*"' ('version: "' + $c.version + '"')
$pkgNew = ([regex]::new('windows:\s*Windows\s*\{[^}]*\}')).Replace($pkgNew, {
    param($m)
    $w = $m.Value
    $w = SubOnce $w 'icon:\s*"[^"]*"' ('icon: "' + $c.icon + '"')
    $w = SubOnce $w 'product:\s*"[^"]*"' ('product: "' + $c.display + '"')
    $w = SubOnce $w 'description:\s*"[^"]*"' ('description: "' + $c.description + '"')
    return $w
}, 1)
if ($pkgNew -ne $pkg) { Utf8NoBom $pkgPath $pkgNew }
Write-Output "synced identity: $($c.display) $($c.version)"