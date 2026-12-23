# Builds the mod and makes the player zip: build\metro2033redux-coop-<commit>.zip with one metro_coop folder to drop into
# the game folder. Contains only our own files, never game files.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
cmake -S $root -B "$root\build" | Out-Null
cmake --build "$root\build" --config Release | Out-Null
if ($LASTEXITCODE) { throw 'build failed' }
$rev = git -C $root rev-parse --short HEAD
if (git -C $root status --porcelain) { $rev += '-dirty' }
$stage = "$root\build\package\metro_coop"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item "$root\build\Release\metro_coop.dll", "$root\build\Release\MetroCoopLauncher.exe", "$root\LICENSE" $stage
Copy-Item "$root\docs\PLAYING.md" "$stage\README.txt"
Copy-Item "$root\third_party\minhook\LICENSE.txt" "$stage\LICENSE-MinHook.txt"
Copy-Item "$root\third_party\imgui\LICENSE.txt" "$stage\LICENSE-DearImGui.txt"
$zip = "$root\build\metro2033redux-coop-$rev.zip"
Compress-Archive -Path $stage -DestinationPath $zip -Force
"$zip"
"SHA-256 $((Get-FileHash $zip).Hash.ToLower())"
