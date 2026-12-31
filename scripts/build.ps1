# Compila il prototipo (le DLL si compilano con build-7zip.ps1).
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
. "$PSScriptRoot\vsenv.ps1"
cmake -S $root -B "$root\build\cmake" -G Ninja -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE) { throw 'cmake: configurazione fallita' }
cmake --build "$root\build\cmake"
if ($LASTEXITCODE) { throw 'cmake: compilazione fallita' }
