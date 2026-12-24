# Launch the host (and with -Client a second instance), inject the DLL, wait, then print both logs and take
# screenshots. Set each instance's exec_on_start first with set_ini.ps1.
# -Launcher: start through MetroCoopLauncher.exe (--host; client --join 127.0.0.1 --second once the host is hosting)
# -Steam: as players have it: the mod is installed as dinput8.dll, so nothing is injected, and the two meet in a Steam lobby
# (stand-in for Steam, target steam_mock). The host has to open one ("@steam create"); then the client is started with
# "+connect_lobby <id>", as Steam does when somebody accepts an invite
# -Join: address for the client with -Launcher. A second pair of installs can run beside the first with other ports
# (engine_bind_port in both ini files, e.g. 1002 and 1003, and -Join 127.0.0.1:1002)
# usage: run_test.ps1 [-Client] [-Launcher | -Steam] [-Join <address>] [-Wait 80] [-HostDir <dir>] [-ClientDir <dir>]
param([switch]$Client, [switch]$Launcher, [switch]$Steam, [int]$Wait = 80, [int]$InjectDelay = 3, [int]$Tail = 30,
      [string]$Join = '127.0.0.1',
      [string]$HostDir = $env:METRO_HOST_DIR, [string]$ClientDir = $env:METRO_CLIENT_DIR,
      [string]$Build = "$PSScriptRoot\..\build\Release")
$Build = (Resolve-Path $Build).Path; $inj = "$Build\injector.exe"
$installs = [ordered]@{ host = $HostDir }
if ($Client) { $installs.client = $ClientDir }
foreach ($k in $installs.Keys) { if (-not $installs[$k]) { throw "no $k install folder (-HostDir/-ClientDir or METRO_*_DIR)" } }
function LogDir($install) { "$install\metro_coop" }  # mod folder: DLL, launcher, ini, logs

foreach ($k in $installs.Keys) {  # stop old instances of these installs and clear their logs
    Get-Process metro -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$($installs[$k])\metro.exe" } | Stop-Process -Force
}
Start-Sleep 2
foreach ($k in $installs.Keys) {  # install this build into the mod folder, clear old logs
    $d = LogDir $installs[$k]
    New-Item -ItemType Directory -Force $d | Out-Null
    Copy-Item "$Build\metro_coop.dll", "$Build\MetroCoopLauncher.exe" $d -Force
    if ($Steam) {
        Copy-Item "$Build\steam_mock.dll" $d -Force
        Copy-Item "$Build\metro_coop.dll" "$($installs[$k])\dinput8.dll" -Force
    } else { Remove-Item "$($installs[$k])\dinput8.dll" -ErrorAction SilentlyContinue }
    Remove-Item "$d\*.log" -ErrorAction SilentlyContinue
}

foreach ($k in $installs.Keys) {
    $exe = "$($installs[$k])\metro.exe"
    if ($Launcher -or $Steam) {
        if ($Steam) {
            $env:METRO_COOP_STEAM_MOCK = "$(LogDir $installs[$k])\steam_mock.dll"
            $env:METRO_COOP_MOCK_SLOT = if ($k -eq 'host') { 1 } else { 2 }
        }
        if ($k -eq 'client') {  # a player joins once the host is in its level and hosting
            $hl = "$(LogDir $installs.host)\metro_coop.log"
            $sign = if ($Steam) { 'steam: in a lobby as host' } else { 'engine: net_host' }
            for ($i = 0; $i -lt 120 -and -not ((Test-Path $hl) -and (Select-String $hl -Pattern $sign -Quiet)); $i++) { Start-Sleep 1 }
        }
        [string[]]$la = if ($k -eq 'host') { '--host' } elseif ($Steam) { '--second', '+connect_lobby', '5001' } else { '--join', $Join, '--second' }
        & "$(LogDir $installs[$k])\MetroCoopLauncher.exe" @la | Out-Null  # Out-Null waits for the GUI exe
        "launcher $k exit $LASTEXITCODE"
        continue
    }
    & $inj --launch $exe        # starts the game with the single-instance check patched in memory
    Start-Sleep $InjectDelay
    & $inj $exe "$(LogDir $installs[$k])\metro_coop.dll" | Select-String 'success|fail'
}
Start-Sleep $Wait
foreach ($k in $installs.Keys) {
    $d = LogDir $installs[$k]
    "===== $k metro_coop.log"; Get-Content "$d\metro_coop.log" -ErrorAction SilentlyContinue | Select-String 'engine|exec|heartbeat|ERROR|WARN'
    "===== $k engine.log (last $Tail)"; Get-Content "$d\engine.log" -Tail $Tail -ErrorAction SilentlyContinue
}
Get-Process metro -ErrorAction SilentlyContinue | Select-Object Id, Path, Responding | Format-Table | Out-String
& "$PSScriptRoot\screenshot.ps1" "$env:TEMP"
