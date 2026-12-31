# Compila le due configurazioni di 7-Zip senza modificare i sorgenti scaricati.
#   osi : 7z.dll senza alcun file RAR (i file vengono cancellati dalla copia)
#   rar : dz-rar.dll con i soli gestori RAR/RAR5
#   tool: 7zz.exe completo, usato SOLO per creare archivi di prova, mai distribuito
param([ValidateSet('osi','rar','tool','all')][string]$Variant = 'all')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
. "$PSScriptRoot\vsenv.ps1"
& "$PSScriptRoot\fetch-7zip.ps1" | Out-Host

$rarCodecs = 'Rar1Decoder','Rar2Decoder','Rar3Decoder','Rar3Vm','Rar5Decoder','RarCodecsRegister'
$rarCrypto = 'Rar20Crypto','Rar5Aes','RarAes'

function Copy-Source([string]$name) {
    $dst = "$root\build\7zip-$name"
    if (Test-Path $dst) { Remove-Item -Recurse -Force $dst }
    New-Item -ItemType Directory -Force $dst | Out-Null
    foreach ($d in 'Asm','C','CPP') { Copy-Item -Recurse "$root\third_party\7zip\$d" "$dst\$d" }
    $dst
}

# Sostituisce in un makefile la definizione di una lista di oggetti.
function Set-ObjList([string]$text, [string]$var, [string[]]$objs) {
    $body = ($objs | ForEach-Object { "  `$O\$_.obj \" }) -join "`r`n"
    $new = "$var = \`r`n$body`r`n`r`n"
    $re = "(?ms)^$var = \\\r?\n.*?(?:\r?\n){2}"
    if ($text -notmatch $re) { throw "Lista $var non trovata" }
    [regex]::Replace($text, $re, { param($m) $new })
}

function Get-ObjList([string]$text, [string]$var) {
    if ($text -notmatch "(?ms)^$var = \\\r?\n(.*?)(?:\r?\n){2}") { throw "Lista $var non trovata" }
    [regex]::Matches($Matches[1], '\$O\\(\w+)\.obj') | ForEach-Object { $_.Groups[1].Value }
}

function Invoke-Nmake([string]$dir, [string]$log) {
    Push-Location $dir
    try { cmd /c "nmake /nologo PLATFORM=x64 > `"$log`" 2>&1" } finally { Pop-Location }
    if ($LASTEXITCODE) { Get-Content $log -Tail 30 | Out-Host; throw "nmake fallito: $log" }
}

function Build-Dll([string]$name, [string]$prog, [scriptblock]$edit) {
    $src = Copy-Source $name
    $bundle = "$src\CPP\7zip\Bundles\Format7zF"
    $arc = [IO.File]::ReadAllText("$bundle\Arc.mak")
    $arc = & $edit $arc $src
    [IO.File]::WriteAllText("$bundle\Arc.mak", $arc)
    $mk = [IO.File]::ReadAllText("$bundle\makefile") -replace 'PROG = 7z\.dll', "PROG = $prog"
    [IO.File]::WriteAllText("$bundle\makefile", $mk)
    Invoke-Nmake $bundle "$root\build\$name.log"
    New-Item -ItemType Directory -Force "$root\build\bin" | Out-Null
    Copy-Item "$bundle\x64\$prog" "$root\build\bin\$prog"
    Get-ChildItem "$bundle\x64\*.obj" | ForEach-Object BaseName | Sort-Object | Set-Content "$root\build\$name.objects.txt"
    "$prog : $((Get-Item "$root\build\bin\$prog").Length) byte"
}

if ($Variant -in 'osi','all') {
    Build-Dll 'osi' '7z.dll' {
        param($arc, $src)
        $arc = Set-ObjList $arc 'RAR_OBJS' @()
        $before = @(Get-ObjList $arc 'COMPRESS_OBJS') + @(Get-ObjList $arc 'CRYPTO_OBJS')
        $arc = Set-ObjList $arc 'COMPRESS_OBJS' @(Get-ObjList $arc 'COMPRESS_OBJS' | Where-Object { $_ -notin $rarCodecs })
        $arc = Set-ObjList $arc 'CRYPTO_OBJS' @(Get-ObjList $arc 'CRYPTO_OBJS' | Where-Object { $_ -notin $rarCrypto })
        $removed = $before.Count - @(Get-ObjList $arc 'COMPRESS_OBJS').Count - @(Get-ObjList $arc 'CRYPTO_OBJS').Count
        if ($removed -ne $rarCodecs.Count + $rarCrypto.Count) { throw "Attesi 9 oggetti RAR rimossi, rimossi $removed" }
        # Garanzia: i file RAR non esistono nell'albero compilato.
        Remove-Item -Recurse -Force "$src\CPP\7zip\Archive\Rar"
        Remove-Item -Force "$src\CPP\7zip\Compress\Rar*", "$src\CPP\7zip\Crypto\Rar*"
        $arc
    }
}

if ($Variant -in 'rar','all') {
    Build-Dll 'rar' 'dz-rar.dll' {
        param($arc, $src)
        foreach ($v in '7Z_OBJS','CAB_OBJS','CHM_OBJS','ISO_OBJS','NSIS_OBJS','TAR_OBJS','UDF_OBJS','WIM_OBJS','ZIP_OBJS','AR_OBJS') {
            $arc = Set-ObjList $arc $v @()
        }
        $arc = Set-ObjList $arc 'COMPRESS_OBJS' (@('BitlDecoder','CopyCoder','CopyRegister','LzOutWindow') + $rarCodecs)
        $arc = Set-ObjList $arc 'CRYPTO_OBJS' (@('HmacSha1','HmacSha256','MyAes','MyAesReg','RandGen') + $rarCrypto)
        $arc
    }
}

if ($Variant -in 'tool','all') {
    $src = Copy-Source 'tool'
    Invoke-Nmake "$src\CPP\7zip\Bundles\Alone2" "$root\build\tool.log"
    New-Item -ItemType Directory -Force "$root\build\tools" | Out-Null
    Copy-Item "$src\CPP\7zip\Bundles\Alone2\x64\7zz.exe" "$root\build\tools\7zz.exe"
    "7zz.exe (solo test)"
}
