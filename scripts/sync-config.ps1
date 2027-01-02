# Regenerate all identity constants from bleep.conf (single source of truth).
# No version, brand, registry key, AppId or executable name is hardcoded in
# source, build scripts or installer scripts.
param([string]$Root)
$ErrorActionPreference = 'Stop'
if (-not $Root) { $Root = Split-Path $PSScriptRoot -Parent }
$Root = (Resolve-Path -LiteralPath $Root).Path
$c = Get-Content (Join-Path $Root 'bleep.conf') -Raw | ConvertFrom-Json
foreach ($k in @('name','display','version','publisher','description','app_id','registry_key','mutex','gui_exe','cli_exe','icon','support','min_os','arch')) {
    if (-not $c.$k) { throw "bleep.conf missing $k" }
}
if ($c.version -notmatch '^\d+\.\d+\.\d+$') { throw 'version must be numeric MAJOR.MINOR.PATCH' }
if ($c.min_os -notmatch '^\d+\.\d+(\.\d+)?$') { throw 'min_os must be numeric MAJOR.MINOR[.BUILD]' }
$verParts = $c.version.Split('.')
$osParts = $c.min_os.Split('.')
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
// GENERATED from bleep.conf by sync-config.ps1 -- do not edit.
namespace bleep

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
/* GENERATED from bleep.conf by sync-config.ps1 -- do not edit. */
#ifndef BLEEP_IDENTITY_H
#define BLEEP_IDENTITY_H
#define BLEEP_NAME "$(QE $c.name)"
#define BLEEP_NAME_W L"$(QE $c.name)"
#define BLEEP_DISPLAY "$(QE $c.display)"
#define BLEEP_DISPLAY_W L"$(QE $c.display)"
#define BLEEP_VERSION "$(QE $c.version)"
#define BLEEP_VERSION_W L"$(QE $c.version)"
#define BLEEP_PUBLISHER "$(QE $c.publisher)"
#define BLEEP_PUBLISHER_W L"$(QE $c.publisher)"
#define BLEEP_APP_ID "$(QE $c.app_id)"
#define BLEEP_APP_ID_W L"$(QE $c.app_id)"
#define BLEEP_REG_KEY "$(QE $c.registry_key)"
#define BLEEP_REG_KEY_W L"$(QE $hk)"
#define BLEEP_REG_PREFIX_W L"$(QE $hkx)"
#define BLEEP_MUTEX "$(QE $c.mutex)"
#define BLEEP_MUTEX_W L"$(QE $c.mutex)"
#define BLEEP_GUI_EXE "$(QE $c.gui_exe)"
#define BLEEP_GUI_EXE_W L"$(QE $c.gui_exe)"
#define BLEEP_CLI_EXE "$(QE $c.cli_exe)"
#define BLEEP_CLI_EXE_W L"$(QE $c.cli_exe)"
#define BLEEP_MIN_OS "$(QE $c.min_os)"
#define BLEEP_MIN_OS_W L"$(QE $c.min_os)"
#define BLEEP_ICON "$(QE $c.icon)"
#define BLEEP_SUPPORT "$(QE $c.support)"
#define BLEEP_SUPPORT_W L"$(QE $c.support)"
#define BLEEP_RECOVERY_KEY_W L"$(QE $hk)\\Recovery"
#define BLEEP_RESTART_KEY_W L"$(QE $hk)\\RestartChecks"
#endif
"@
Utf8NoBom (Join-Path $gen 'identity.h') $cHeader

# Native asset embed directive (config-driven icon path; #embed resolves
# relative to the including header, so generated/ points back to the repo icon).
$iconFull = if ([IO.Path]::IsPathRooted($c.icon)) { $c.icon } else { Join-Path $Root $c.icon }
if (-not (Test-Path -LiteralPath $iconFull -PathType Leaf)) { throw "bleep.conf icon not found: $($c.icon)" }
$iconEmbedRel = [IO.Path]::GetRelativePath($gen, $iconFull).Replace('\', '/')
$iconEmbed = @"
/* GENERATED from bleep.conf by sync-config.ps1 -- do not edit. */
#ifndef BLEEP_ICON_EMBED_H
#define BLEEP_ICON_EMBED_H
#embed "$(QE $iconEmbedRel)"
#endif
"@
Utf8NoBom (Join-Path $gen 'icon_embed.h') $iconEmbed

# Inno Setup preprocessor constants
# Inno resolves [Setup] icon paths relative to the main .iss file (installer/).
$iconRel = if ($c.icon -match '^([A-Za-z]:\\|\\\\|\.\.\\)') { $c.icon.Replace('/', '\') } else { '..\' + $c.icon.Replace('/', '\') }
$iss = @"
; GENERATED from bleep.conf by sync-config.ps1 -- do not edit.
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

# Package manifest identity sync from bleep.conf (single source of truth)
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