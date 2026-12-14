$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build'
cmake -S $root -B $build -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build $build --config Release --parallel
ctest --test-dir $build -C Release --output-on-failure
if (-not (Test-Path (Join-Path $build 'Release\MKM Voice-to-MIDI.exe'))) {
  throw 'Standalone executable was not produced.'
}
Write-Host 'Standalone build and tests passed. To create the installer, compile packaging/windows/MKMVoiceToMIDI.iss with Inno Setup 6.'
