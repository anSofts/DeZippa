# Compila 7-Zip dai sorgenti ufficiali NON modificati (copia di lavoro in build/).
#   dll : 7z.dll completa, quella distribuita
#   tool: 7zz.exe, usato SOLO per creare archivi di prova, mai distribuito
param([ValidateSet('dll','tool','all')][string]$Variant = 'all')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
. "$PSScriptRoot\vsenv.ps1"
& "$PSScriptRoot\fetch-7zip.ps1" | Out-Host

$src = "$root\build\7zip-src"
if (Test-Path $src) { Remove-Item -Recurse -Force $src }
New-Item -ItemType Directory -Force $src | Out-Null
foreach ($d in 'Asm','C','CPP') { Copy-Item -Recurse "$root\third_party\7zip\$d" "$src\$d" }

function Invoke-Nmake([string]$bundle, [string]$log) {
    Push-Location "$src\CPP\7zip\Bundles\$bundle"
    try { cmd /c "nmake /nologo PLATFORM=x64 > `"$log`" 2>&1" } finally { Pop-Location }
    if ($LASTEXITCODE) { Get-Content $log -Tail 30 | Out-Host; throw "nmake fallito: $log" }
}

if ($Variant -in 'dll','all') {
    Invoke-Nmake 'Format7zF' "$root\build\7z-dll.log"
    New-Item -ItemType Directory -Force "$root\build\bin" | Out-Null
    $out = "$src\CPP\7zip\Bundles\Format7zF\x64"
    Copy-Item "$out\7z.dll" "$root\build\bin\7z.dll"
    Get-ChildItem "$out\*.obj" | ForEach-Object BaseName | Sort-Object | Set-Content "$root\build\7z-dll.objects.txt"
    $hash = (Get-FileHash "$root\build\bin\7z.dll" -Algorithm SHA256).Hash
    "7z.dll: $((Get-Item "$root\build\bin\7z.dll").Length) byte, SHA-256 $hash"
}

if ($Variant -in 'tool','all') {
    Invoke-Nmake 'Alone2' "$root\build\7zz.log"
    New-Item -ItemType Directory -Force "$root\build\tools" | Out-Null
    Copy-Item "$src\CPP\7zip\Bundles\Alone2\x64\7zz.exe" "$root\build\tools\7zz.exe"
    "7zz.exe (solo test)"
}
