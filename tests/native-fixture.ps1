# Native fixture matrix for bleep gap-closure. Drives bleep-cli.exe force-batch /
# purge / schedule-delete against temp HKCU ARP keys + temp folders.
# Run: pwsh -File tests/native-fixture.ps1
# BLEEP_CLI overrides the CLI exe; BLEEP_FIXTURE_ROOT overrides the temp fixture root
# (default: <TEMP>\bleep-native-fixture).
$ErrorActionPreference = 'Continue'
$Root = if ($env:BLEEP_FIXTURE_ROOT) { $env:BLEEP_FIXTURE_ROOT } else { Join-Path $env:TEMP 'bleep-native-fixture' }
$Cli = if ($env:BLEEP_CLI) { $env:BLEEP_CLI } else { Join-Path $PSScriptRoot '..\build\bleep-cli.exe' }
$results = @()
function Check($name, $ok, $evidence) {
    $script:results += [pscustomobject]@{ Name = $name; Pass = [bool]$ok; Evidence = $evidence }
    Write-Host "[$(if ($ok) {'PASS'} else {'FAIL'})] $name :: $evidence"
}
function Invoke-Cli([string[]]$A) {
    $out = & $Cli @A 2>&1 | Out-String
    return @{ Text = $out.Trim(); Code = $LASTEXITCODE }
}
function Clear-Ro($p) {
    if (Test-Path $p) { Get-ChildItem $p -Recurse -Force -ErrorAction SilentlyContinue | ForEach-Object { try { $_.IsReadOnly = $false } catch {} } }
}
function Setup-App($name, $folder, $arpLeaf, $locMode, $uninstMode, $wow) {
    Clear-Ro $folder
    Remove-Item $folder -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force $folder | Out-Null
    $exe = Join-Path $folder "$name.exe"
    Copy-Item 'C:\Windows\System32\ping.exe' $exe -Force
    Copy-Item 'C:\Windows\System32\ping.exe' (Join-Path $folder 'unins000.exe') -Force
    Set-Content (Join-Path $folder 'data.txt') 'x' -Encoding Ascii
    $base = if ($wow) { 'HKCU:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall' } else { 'HKCU:\SOFTWARE\Microsoft\WindowsCurrentVersion\Uninstall' -replace 'WindowsCurrentVersion', 'Windows\CurrentVersion' }
    $key = Join-Path $base $arpLeaf
    Remove-Item $key -Recurse -Force -ErrorAction SilentlyContinue
    New-Item -Force $key | Out-Null
    New-ItemProperty $key -Name DisplayName -Value $name -PropertyType String -Force | Out-Null
    New-ItemProperty $key -Name Publisher -Value 'BleepFixture' -PropertyType String -Force | Out-Null
    New-ItemProperty $key -Name DisplayVersion -Value '1.0' -PropertyType String -Force | Out-Null
    if ($locMode -eq 'set') { New-ItemProperty $key -Name InstallLocation -Value "$folder\" -PropertyType String -Force | Out-Null }
    elseif ($locMode -eq 'blank') { New-ItemProperty $key -Name InstallLocation -Value '' -PropertyType String -Force | Out-Null }
    New-ItemProperty $key -Name DisplayIcon -Value "$exe,0" -PropertyType String -Force | Out-Null
    $un = switch ($uninstMode) {
        'quoted' { "`"$exe`" /SILENT" }
        'unquoted' { "$(Join-Path $folder 'unins000.exe') /SILENT" }
        'unquoted-named' { "$exe /SILENT" }
        default { "`"$exe`"" }
    }
    New-ItemProperty $key -Name UninstallString -Value $un -PropertyType String -Force | Out-Null
    New-ItemProperty $key -Name EstimatedSize -Value 1024 -PropertyType DWord -Force | Out-Null
    return @{ Key = $key; Exe = $exe; Folder = $folder }
}
function NoIcon($fx) { Remove-ItemProperty $fx.Key -Name DisplayIcon -ErrorAction SilentlyContinue }
function Teardown-App($fx) {
    Remove-Item $fx.Key -Recurse -Force -ErrorAction SilentlyContinue
    Clear-Ro $fx.Folder
    Remove-Item $fx.Folder -Recurse -Force -ErrorAction SilentlyContinue
    Get-ChildItem (Split-Path $fx.Folder) -Directory -Filter "$(Split-Path $fx.Folder -Leaf).bleep-*" -ErrorAction SilentlyContinue | ForEach-Object { Clear-Ro $_.FullName; Remove-Item $_.FullName -Recurse -Force -ErrorAction SilentlyContinue }
}
New-Item -ItemType Directory -Force $Root | Out-Null

# 1 blank-location quoted uninstaller: scan gate + native both resolve via icon/uninstaller
$fx = Setup-App 'DummyApp' (Join-Path $Root 'DummyApp') 'BleepFixDummy' 'blank' 'quoted' $false
NoIcon $fx
$r = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--yes')
Check '1 blank-loc quoted force exit0 removed' ($r.Code -eq 0 -and $r.Text -match 'removed') "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
Check '1 folder+ARP gone' (-not (Test-Path $fx.Folder) -and -not (Test-Path $fx.Key)) "dir=$(Test-Path $fx.Folder) arp=$(Test-Path $fx.Key)"
Teardown-App $fx

# 2 blank-location UNQUOTED uninstaller (spaces in folder path)
$fx = Setup-App 'Dummy App' (Join-Path $Root 'Dummy App') 'BleepFixDummySpace' 'blank' 'unquoted' $false
NoIcon $fx
$r = Invoke-Cli @('--batch', 'Dummy App', '--force-batch', '--yes')
Check '2 blank-loc unquoted force exit0 removed' ($r.Code -eq 0 -and $r.Text -match 'removed') "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
Check '2 folder+ARP gone' (-not (Test-Path $fx.Folder) -and -not (Test-Path $fx.Key)) "dir=$(Test-Path $fx.Folder) arp=$(Test-Path $fx.Key)"
Teardown-App $fx

# 3 locked exe: holder opens exe FileShare.None (not a process in folder) -> move fails -19, recovery cleaned, folder intact
$fx = Setup-App 'DummyApp' (Join-Path $Root 'DummyApp') 'BleepFixDummy' 'set' 'quoted' $false
$recBefore = @(Get-ChildItem 'HKCU:\SOFTWARE\Bleep\Recovery' -ErrorAction SilentlyContinue | ForEach-Object { $_.PSChildName })
$holder = Start-Process pwsh -ArgumentList @('-NoProfile', '-Command', "`$fs=[IO.File]::Open('$($fx.Exe)',[IO.FileMode]::Open,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None); Start-Sleep 120") -PassThru -WindowStyle Hidden
Start-Sleep 2
try {
    $r = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--yes')
    $quar = @(Get-ChildItem $Root -Directory -Filter 'DummyApp.bleep-*' -ErrorAction SilentlyContinue)
    $recNew = @(Get-ChildItem 'HKCU:\SOFTWARE\Bleep\Recovery' -ErrorAction SilentlyContinue | Where-Object { $recBefore -notcontains $_.PSChildName })
    $recOurs = 0
    foreach ($rk in $recNew) { $v = (Get-ItemProperty $rk.PSPath -ErrorAction SilentlyContinue).BleepQuarantinePath; if ($v -like "$($fx.Folder)*") { $recOurs++ } }
    Check '3 locked exe nonzero -19 failed' ($r.Code -ne 0 -and $r.Text -match 'could not move') "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
    Check '3 recovery cleaned + folder intact' ($quar.Count -eq 0 -and $recOurs -eq 0 -and (Test-Path $fx.Exe) -and (Test-Path $fx.Key)) "quar=$($quar.Count) recOurs=$recOurs exe=$(Test-Path $fx.Exe) arp=$(Test-Path $fx.Key)"
} finally { Stop-Process -Id $holder.Id -Force -ErrorAction SilentlyContinue; Start-Sleep 1 }
Teardown-App $fx

# 4 running process in folder -> -27, no kill
$fx = Setup-App 'DummyApp' (Join-Path $Root 'DummyApp') 'BleepFixDummy' 'set' 'quoted' $false
$proc = Start-Process $fx.Exe -ArgumentList '-t 127.0.0.1' -PassThru -WindowStyle Hidden
Start-Sleep 1
try {
    $r = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--yes')
    Check '4 running process -27 refused' ($r.Code -ne 0 -and $r.Text -match 'background process') "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
    Check '4 process not killed, fixture intact' (-not $proc.HasExited -and (Test-Path $fx.Exe) -and (Test-Path $fx.Key)) "exited=$($proc.HasExited)"
} finally { Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue; Start-Sleep 1 }
Teardown-App $fx

# 5 read-only files inside quarantined folder: force + purge must succeed
$fx = Setup-App 'DummyApp' (Join-Path $Root 'DummyApp') 'BleepFixDummy' 'set' 'quoted' $false
$ro = Join-Path $fx.Folder 'readonly.txt'; Set-Content $ro 'ro' -Encoding Ascii; (Get-Item $ro).IsReadOnly = $true
$r = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--yes')
$quar = @(Get-ChildItem $Root -Directory -Filter 'DummyApp.bleep-*' -ErrorAction SilentlyContinue)
Check '5 read-only purge succeeds exit0' ($r.Code -eq 0 -and $r.Text -match 'removed' -and $quar.Count -eq 0) "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ') quar=$($quar.Count)"
Teardown-App $fx

# 6 stranded -3 retry: folder already at <path>.bleep-{TAG}, recovery record saved, ARP still present
$fx = Setup-App 'DummyApp' (Join-Path $Root 'DummyApp') 'BleepFixDummy' 'set' 'quoted' $false
$tag = '{' + [guid]::NewGuid().ToString().ToUpper() + '}'
$quarPath = "$($fx.Folder).bleep-$tag"
Move-Item $fx.Folder $quarPath
$recKey = "HKCU:\SOFTWARE\Bleep\Recovery\$tag"
New-Item -Force $recKey | Out-Null
foreach ($prop in (Get-ItemProperty $fx.Key).PSObject.Properties) {
    if ($prop.Name -match '^PS') { continue }
    New-ItemProperty $recKey -Name $prop.Name -Value $prop.Value -PropertyType $prop.TypeName -Force -ErrorAction SilentlyContinue | Out-Null
}
New-ItemProperty $recKey -Name BleepOriginalSource -Value "HKCU\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\BleepFixDummy" -PropertyType String -Force | Out-Null
New-ItemProperty $recKey -Name BleepQuarantinePath -Value $quarPath -PropertyType String -Force | Out-Null
$dry = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--dry-run')
Check '6 stranded dry-run eligible' ($dry.Text -match 'force eligible') "exit=$($dry.Code) out=$($dry.Text -replace "`n", ' | ')"
$r = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--yes')
Check '6 stranded apply finishes ARP exit0' ($r.Code -eq 0 -and -not (Test-Path $fx.Key)) "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ') arp=$(Test-Path $fx.Key)"
Remove-Item $recKey -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item $quarPath -Recurse -Force -ErrorAction SilentlyContinue

# 7 WOW6432Node HKCU entry
$fx = Setup-App 'DummyWow' (Join-Path $Root 'DummyWow') 'BleepFixWow' 'set' 'quoted' $true
$r = Invoke-Cli @('--batch', 'DummyWow', '--force-batch', '--yes')
Check '7 WOW6432Node HKCU force exit0' ($r.Code -eq 0 -and $r.Text -match 'removed' -and -not (Test-Path $fx.Key)) "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
Teardown-App $fx

# 8 per-user LocalAppData app eligible
$localFolder = Join-Path $env:LOCALAPPDATA 'BleepFixtureLocalApp'
$fx = Setup-App 'LocalApp' $localFolder 'BleepFixLocal' 'set' 'quoted' $false
$r = Invoke-Cli @('--batch', 'LocalApp', '--force-batch', '--yes')
Check '8 fresh CLI recycled the registered folder' (-not (Test-Path -LiteralPath $fx.Folder)) "dir=$(Test-Path -LiteralPath $fx.Folder)"
Check '8 LocalAppData per-user force exit0' ($r.Code -eq 0 -and $r.Text -match 'removed' -and -not (Test-Path $fx.Key)) "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
Teardown-App $fx

# 9 schedule-delete alignment (dry-run only; never schedules a real reboot delete)
$fx = Setup-App 'DummyApp' (Join-Path $Root 'DummyApp') 'BleepFixDummy' 'blank' 'unquoted-named' $false
NoIcon $fx
$r = Invoke-Cli @('--schedule-delete', $fx.Folder, '--dry-run')
Check '9 blank-loc schedule-delete eligible' ($r.Code -eq 0) "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
$unowned = Join-Path $Root 'UnownedFolder'
New-Item -ItemType Directory -Force $unowned | Out-Null
$r2 = Invoke-Cli @('--schedule-delete', $unowned, '--dry-run')
Check '9 unowned schedule-delete refused' ($r2.Code -ne 0) "exit=$($r2.Code) out=$($r2.Text -replace "`n", ' | ')"
Remove-Item $unowned -Recurse -Force -ErrorAction SilentlyContinue
Teardown-App $fx

# 10 unquoted uninstaller under a ".exe.dir" folder segment (G1 native alignment):
# standard launch must parse past the folder segment, not truncate at the first .exe.
$fx = Setup-App 'DummyApp' (Join-Path $Root 'Dummy.exe.dir App') 'BleepFixExeDir' 'blank' 'unquoted' $false
NoIcon $fx
$r = Invoke-Cli @('--batch', 'DummyApp', '--yes')
Check '10 unquoted .exe.dir standard launches uninstaller' ($r.Text -match 'still registered' -and $r.Text -notmatch 'refused|unsupported') "exit=$($r.Code) out=$($r.Text -replace "`n", ' | ')"
$r2 = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--yes')
Check '10 unquoted .exe.dir force exit0 removed' ($r2.Code -eq 0 -and $r2.Text -match 'removed' -and -not (Test-Path $fx.Folder) -and -not (Test-Path $fx.Key)) "exit=$($r2.Code) out=$($r2.Text -replace "`n", ' | ')"
Teardown-App $fx

# 11 vendor-folder cleanup: a Start Menu vendor subdir holding only the app
# shortcut is removed after the shortcut is cleaned (vendor items run last).
$fx = Setup-App 'DummyApp' (Join-Path $Root 'DummyApp') 'BleepFixDummy' 'set' 'quoted' $false
$vendorDir = Join-Path $env:APPDATA 'Microsoft\Windows\Start Menu\Programs\BleepFixVendor'
New-Item -ItemType Directory -Force $vendorDir | Out-Null
$ws = New-Object -ComObject WScript.Shell
$lnk = $ws.CreateShortcut((Join-Path $vendorDir 'DummyApp.lnk'))
$lnk.TargetPath = $fx.Exe; $lnk.Save()
$r = Invoke-Cli @('--batch', 'DummyApp', '--force-batch', '--yes')
Check '11 vendor subdir shortcut+dir gone' ($r.Code -eq 0 -and $r.Text -match 'removed' -and -not (Test-Path $vendorDir) -and -not (Test-Path $fx.Key)) "exit=$($r.Code) vendor=$(Test-Path $vendorDir) out=$($r.Text -replace "`n", ' | ')"
Remove-Item $vendorDir -Recurse -Force -ErrorAction SilentlyContinue
Teardown-App $fx

$failed = @($results | Where-Object { -not $_.Pass })
Write-Host "NATIVE-FIXTURE done passed=$(@($results | Where-Object Pass).Count) failed=$($failed.Count)"
$failed | ForEach-Object { Write-Host "FAILED: $($_.Name) :: $($_.Evidence)" }
if ($failed.Count -gt 0) { exit 1 } else { exit 0 }
