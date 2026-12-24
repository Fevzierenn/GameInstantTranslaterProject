# Installs the built setup into a temporary folder, checks it and removes it.
# Refuses to run beside a real installation or an open copy of the app.
param([switch]$Launch, [ValidateSet('turkish', 'english')][string]$Language = 'turkish')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$setup = Join-Path $root 'build\installer\OyunCeviri-Kurulum.exe'
$key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6E0B8E0B-1B0C-4C57-9A53-6F0C2C8B7D41}_is1'
$name = 'Oyun ' + [char]0xC7 + 'eviri Yard' + [char]0x131 + 'mc' + [char]0x131 + 's' + [char]0x131
if ($Language -eq 'english') { $name = 'Game Translation Companion' }
$menu = Join-Path ([Environment]::GetFolderPath('Programs')) "$name.lnk"
$desktop = Join-Path ([Environment]::GetFolderPath('Desktop')) "$name.lnk"
if ((Test-Path $key) -or (Test-Path $menu) -or (Test-Path $desktop)) { throw 'The app is already installed for this user.' }
if (Get-Process oyun_ceviri -ErrorAction SilentlyContinue) { throw 'Close the open app first.' }
# A space and Turkish letters, as in a real user name.
$parent = Join-Path $env:TEMP ('oyunceviri-' + [guid]::NewGuid().ToString('N'))
$app = Join-Path $parent ([string][char]0x15E + [char]0x131 + 'k App')
function Assert-True($value, $message) { if (-not $value) { throw $message } }
function Wait-ForFreeApp {
    # Setup and uninstall stop while any copy of the app is open.
    for ($i = 0; $i -lt 60 -and (Get-Process oyun_ceviri -ErrorAction SilentlyContinue); ++$i) { Start-Sleep 1 }
}
function Invoke-Setup($path, $options) {
    Wait-ForFreeApp
    $process = Start-Process $path -ArgumentList $options -PassThru -Wait
    Assert-True ($process.ExitCode -eq 0) "$path exit code $($process.ExitCode)"
}
$install = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER', '/TASKS=desktopicon', "/LANG=$Language", "/DIR=`"$app`""
$path = $env:PATH
try {
    Invoke-Setup $setup $install
    Assert-True ((Test-Path $menu) -and (Test-Path $desktop) -and (Test-Path $key)) 'Shortcuts or uninstall entry missing'
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    & "$app\python\python.exe" -I -S -B "$PSScriptRoot\check_install.py" $app
    Assert-True ($LASTEXITCODE -eq 0) 'Installed copy check failed'
    $code = @{ turkish = 'tr'; english = 'en' }[$Language]
    Assert-True ((Get-Content "$app\config\local\app.ini") -contains "language=$code") 'The app language was not set'
    if ($Launch) {
        $process = Start-Process "$app\build\release\oyun_ceviri.exe" -PassThru
        Start-Sleep -Seconds 4
        $process.Refresh()
        $title = $process.MainWindowTitle
        $closed = $process.CloseMainWindow() -and $process.WaitForExit(5000)
        if (-not $closed) { Stop-Process -Id $process.Id }
        Assert-True ($title -eq $name) 'Home screen did not open'
        'home_screen=opened'
    }
    # User data and stale program files across an upgrade.
    New-Item -ItemType Directory -Force "$app\config\local\profiles\p1", "$app\build\translation-context\credentials" | Out-Null
    'data' | Out-File "$app\config\local\profiles\p1\name.txt"
    'data' | Out-File "$app\build\translation-context\credentials\test.txt"
    'old' | Out-File "$app\tools\removed_tool.py"
    Invoke-Setup $setup $install
    Assert-True (-not (Test-Path "$app\tools\removed_tool.py")) 'Upgrade kept a stale program file'
    Assert-True (Test-Path "$app\config\local\profiles\p1\name.txt") 'Upgrade removed user data'
    Invoke-Setup "$app\unins000.exe" @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART')
    for ($i = 0; $i -lt 50 -and (Test-Path "$app\unins000.exe"); ++$i) { Start-Sleep -Milliseconds 200 }
    $left = @(Get-ChildItem -Recurse -File $app | ForEach-Object { $_.FullName.Substring($app.Length + 1) } | Sort-Object)
    Assert-True (($left -join '|') -eq 'build\translation-context\credentials\test.txt|config\local\app.ini|config\local\profiles\p1\name.txt') "Left after uninstall: $left"
    Assert-True (-not ((Test-Path $menu) -or (Test-Path $desktop) -or (Test-Path $key))) 'Uninstall left shortcuts or its entry'
    'install, upgrade and uninstall passed; user data kept'
}
finally {
    $env:PATH = $path
    if (Test-Path "$app\unins000.exe") {
        Wait-ForFreeApp
        Start-Process "$app\unins000.exe" -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES' -Wait
        Start-Sleep 2
    }
    # Both checks at the top proved that these belong to this test.
    foreach ($item in $key, $menu, $desktop) { if (Test-Path $item) { Remove-Item -Recurse -Force $item } }
    if (Test-Path $parent) { Remove-Item -Recurse -Force $parent }
}
