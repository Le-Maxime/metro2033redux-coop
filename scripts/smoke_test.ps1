# Two-instance smoke test with pass/fail checks (no human needed). Uses the fast-start save (see docs/DEVELOPING.md).
# usage: smoke_test.ps1 [-Save coop_start] [-Wait 105] [-Death | -Revive] [-Launcher | -Steam]
# -Launcher (the default): start both through MetroCoopLauncher.exe; the DLL hosts/joins by itself (mode in the ini).
# -Steam: as -Launcher, but the two meet in a Steam lobby (stand-in for Steam, target steam_mock) and all packets go
# through it, 40 ms each way and 1 % lost.
# -Death (needs an armed save, e.g. -Save coop_l19): the host shoots at the client's body, which must do nothing, then the
# test kills that body and both have to be back at the checkpoint.
# -Revive: the partner goes down, the host helps them up; down again, nobody comes, and both have to be back at the checkpoint.
# Needs $env:METRO_HOST_DIR / $env:METRO_CLIENT_DIR like run_test.ps1. Exit code 0 = all passed.
param([string]$Save = 'coop_start', [int]$Wait = 105, [switch]$Death, [switch]$Revive, [switch]$Launcher, [switch]$Steam)
$ErrorActionPreference = 'Stop'
$start = Get-Date
# skip_video: a window without the focus keeps the intro video's pause, and the level would begin behind it (FINDINGS 10.3)
$title = "@wait_log playing video 30;@wait 1;@awake;@pad 1000 0 0 200;@wait 2;skip_video;@awake;@pad 0010 0 0 200;@wait 2;@awake;@pad 1000 0 0 200"
if ($env:METRO_HOST_OPTIONS -or $env:METRO_CLIENT_OPTIONS) { $title = "@pass_title" }  # Epic's version takes longer to its title screen
$boot = "$title;@wait 2;" +
        "gameload $Save;@wait_log load save bin 30;@wait 1;@finish_load;@wait 1;@unpause_all;@wait 4"
# host strafes 2 s about 40 s after hosting
# -Death: ~25 s after the strafe the host turns to slot 1's body and fires 3 s; then health -1; both play again about 15 s later
$kill = if ($Death) { ";@wait 20;@aim s1 3000;@wait 4;@pad 0 0 0 3000 0 0 0 255;@wait 4;@poke s1 308 4 BF800000" } else { "" }
if ($Revive) { $kill = ";@wait 20;@revive 1;@down 1;@wait 2;@goto s1 1;@wait 1;@key 12 5000;@wait 9;@down 1 6" }
if (($Death -or $Revive) -and $Wait -lt 165) { $Wait = 165 }
if ($Steam) {  # Esc closes the lobby page, which opens by itself and would take the host's input
    $env:METRO_COOP_MOCK_NET = '40 1'
    & "$PSScriptRoot\set_ini.ps1" host "exec_on_start=$($boot -replace 'gameload', '@steam create;@wait 2;@key 01 100;@wait 13;gameload');@wait 55;@pad 0 -32000 0 2000$kill;@wait 60" exec_delay_s=0 max_players=2 | Out-Null
    & "$PSScriptRoot\set_ini.ps1" client "exec_on_start=@wait_log playing video 30;@wait 1;@awake;@pad 1000 0 0 200;@wait 2;skip_video" exec_delay_s=0 | Out-Null
} else {  # the launcher sets mode / join_address / engine_bind_port; the DLL inserts @host after the load
    & "$PSScriptRoot\set_ini.ps1" host "exec_on_start=$boot;@wait 55;@pad 0 -32000 0 2000$kill;@wait 60" exec_delay_s=0 max_players=2 | Out-Null
    # client presses A / START / A at the title screen like a player; the menu then starts and the DLL joins
    & "$PSScriptRoot\set_ini.ps1" client "exec_on_start=$title" exec_delay_s=0 | Out-Null
}
& "$PSScriptRoot\run_test.ps1" -Client -Launcher:$Launcher -Steam:$Steam -Wait $Wait -Tail 0 | Out-Null

function LogDir($install) { "$install\metro_coop" }  # mod folder: DLL, launcher, ini, logs
function Slots($line) {  # heartbeat "sN=<id>/<state>/(x,y,z)" -> @{N = @{id; st; x; y; z}}
    $r = @{}
    foreach ($m in [regex]::Matches($line, 's(\d)=([0-9A-F]+)/(\d)/\(([-\d.]+),([-\d.]+),([-\d.]+)\)')) {
        $r[[int]$m.Groups[1].Value] = @{ id = $m.Groups[2].Value; st = [int]$m.Groups[3].Value
            x = [double]$m.Groups[4].Value; y = [double]$m.Groups[5].Value; z = [double]$m.Groups[6].Value }
    }
    $r
}
function Beats($dir) { @(Select-String "$dir\metro_coop.log" -Pattern 'heartbeat: .*s1=' | ForEach-Object Line) }
function Near($a, $b) { $a -and $b -and [math]::Abs($a.x - $b.x) -lt 0.3 -and [math]::Abs($a.z - $b.z) -lt 0.3 }
function Same($slot) {  # each game writes its lines when it likes, and somebody who walks is elsewhere seconds later: two of the last three have to agree
    foreach ($h in $hb | Select-Object -Last 3) { foreach ($c in $cb | Select-Object -Last 3) { if (Near (Slots $h)[$slot] (Slots $c)[$slot]) { return $true } } }
    $false
}

$hd = LogDir $env:METRO_HOST_DIR; $cd = LogDir $env:METRO_CLIENT_DIR
$hb = Beats $hd; $cb = Beats $cd
$hl = if ($hb.Count) { Slots $hb[-1] } else { @{} }
$cl = if ($cb.Count) { Slots $cb[-1] } else { @{} }
$c0 = if ($cb.Count) { Slots $cb[0] } else { @{} }
$exes = "$env:METRO_HOST_DIR\metro.exe", "$env:METRO_CLIENT_DIR\metro.exe"  # other test installs may run too
$alive = @(Get-Process metro -ErrorAction SilentlyContinue | Where-Object { $_.Path -in $exes }).Count
$crashes = @(Get-WinEvent -FilterHashtable @{ LogName = 'Application'; Id = 1000; StartTime = $start } -ErrorAction SilentlyContinue |
    Where-Object { $m = "$($_.Message)"; $exes | Where-Object { $m -match [regex]::Escape($_) } }).Count
$checks = [ordered]@{
    'both instances alive'                  = $alive -eq 2
    'no crash (event 1000)'                 = $crashes -eq 0
    'host spawned a body for slot 1'        = [bool](Select-String "$hd\metro_coop.log" -Pattern 'spawn_player \d+ entities, root new id' -Quiet)
    'slot 1 linked on both sides'           = $hl[1].st -eq 5 -and $cl[1].st -eq 5 -and $hl[1].id -eq $cl[1].id
    'client controls its body'              = $cb.Count -and $cb[-1] -match "ctl=$($cl[1].id)@"
    'host moved and the client saw it'      = $c0[0] -and @($cb | ForEach-Object { (Slots $_)[0] } | Where-Object { $_ -and [math]::Abs($_.z - $c0[0].z) + [math]::Abs($_.x - $c0[0].x) -gt 0.5 }).Count
    'slot 0 position equal on both sides'   = Same 0
    'slot 1 position equal on both sides'   = Same 1
    'no errors in the logs'                 = -not (Select-String "$hd\metro_coop.log", "$cd\metro_coop.log" -Pattern '\[ERROR\]' -Quiet)
    'the client never hosts a game itself'  = -not (Select-String "$cd\metro_coop.log" -Pattern 'hosting again|net_host' -Quiet)
    'the client has the tasks on its map'   = [bool](Select-String "$cd\metro_coop.log" -Pattern 'engine: tasks on our map' -Quiet)
}
if ($Death) {
    $checks['shots at the other player do nothing'] = [bool](Select-String "$hd\metro_coop.log" -Pattern 'a shot flies through the other player' -Quiet) -and
        -not ($cb -match ' h=0\.(?!00)')  # never less than full health, until the test takes all of it
}
if ($Revive) {
    $down = @($cb | Select-String ' h=0\.01 ')
    $checks['the partner goes down instead of dying'] = [bool](Select-String "$hd\metro_coop.log" -Pattern 'down instead of dead: the partner' -Quiet) -and $down.Count
    $checks['the host helps them up'] = [bool](Select-String "$hd\metro_coop.log" -Pattern 'up again: helped' -Quiet)
    $checks['nobody comes the second time'] = [bool](Select-String "$hd\metro_coop.log" -Pattern 'nobody helped in time' -Quiet)
}
if ($Death -or $Revive) {
    $eids = @(Select-String "$cd\engine.log" -Pattern '\[net\] pid==1, eid==(\d+)' | ForEach-Object { [int]$_.Matches[0].Groups[1].Value })
    $checks['both were told who died'] = [bool](Select-String "$hd\metro_coop.log" -Pattern 'notice: Your partner died' -Quiet) -and
        [bool](Select-String "$cd\metro_coop.log" -Pattern 'notice: You died' -Quiet)
    $checks['the host loaded the checkpoint again'] = @(Select-String "$hd\metro_coop.log" -Pattern 'spawn_player \d+ entities, root new id').Count -ge 2
    $checks['the client is in it with a new body'] = $eids.Count -ge 2 -and $cl[1].id -eq ('{0:X}' -f $eids[-1])
}
$fail = 0
foreach ($k in $checks.Keys) { $ok = [bool]$checks[$k]; if (-not $ok) { $fail++ }; "{0}  {1}" -f ($(if ($ok) { 'PASS' } else { 'FAIL' })), $k }
"host  last: $(if ($hb.Count) { $hb[-1] -replace '.*(s0=.*?) net=.*', '$1' })"
"client last: $(if ($cb.Count) { $cb[-1] -replace '.*(s0=.*?) net=.*', '$1' })"
"RESULT: $(if ($fail) { "FAIL ($fail of $($checks.Count))" } else { "PASS ($($checks.Count) checks)" })"
exit $fail
