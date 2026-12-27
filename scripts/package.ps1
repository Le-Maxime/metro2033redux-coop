# Builds the mod and makes the zip for players, build\metro2033redux-coop-<tag or commit>.zip, to be extracted into the game folder:
# dinput8.dll (the mod) and metro_coop\ (guide and licenses). Contains only our own files, never game files.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
cmake -S $root -B "$root\build" | Out-Null
cmake --build "$root\build" --config Release --target metro_coop | Out-Null
if ($LASTEXITCODE) { throw 'build failed' }
$rev = git -C $root describe --tags --always --dirty
$stage = "$root\build\package"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force "$stage\metro_coop" | Out-Null
Copy-Item "$root\build\Release\metro_coop.dll" "$stage\dinput8.dll"
Copy-Item "$root\docs\PLAYING.md" "$stage\metro_coop\README.txt"
Copy-Item "$root\LICENSE" "$stage\metro_coop\LICENSE.txt"
Copy-Item "$root\NOTICE" "$stage\metro_coop\NOTICE.txt"
Copy-Item "$root\third_party\minhook\LICENSE.txt" "$stage\metro_coop\LICENSE-MinHook.txt"
Copy-Item "$root\third_party\imgui\LICENSE.txt" "$stage\metro_coop\LICENSE-DearImGui.txt"
$zip = "$root\build\metro2033redux-coop-$rev.zip"
Compress-Archive -Path "$stage\*" -DestinationPath $zip -Force
"$zip"
"SHA-256 $((Get-FileHash $zip).Hash.ToLower())"
