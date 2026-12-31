# Prove che richiedono l'amministratore: FAT32, exFAT, disco pieno, Program Files, condivisione SMB.
# Si esegue a mano da un PowerShell elevato, dopo scripts\build.ps1:
#     powershell -ExecutionPolicy Bypass -File tests\admin-tests.ps1
# Crea dischi virtuali in una cartella temporanea, una condivisione verso se stessi e una cartella in
# Program Files; toglie tutto alla fine. Scrive il risultato in build\admin-tests.log.
#Requires -RunAsAdministrator
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$bin = "$root\build\bin"
if (-not (Test-Path "$bin\dzproto.exe")) { throw 'Eseguire prima scripts\build.ps1' }
$work = Join-Path $env:TEMP "dezippa-admin-$PID"
New-Item -ItemType Directory -Force "$work\dati" | Out-Null
$log = "$root\build\admin-tests.log"
Set-Content $log "DeZippa, prove da amministratore $(Get-Date -Format s)" -Encoding utf8

function Write-Result([string]$name, [bool]$ok, [string]$detail) {
    $line = "{0} {1}  [{2}]" -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $name, $detail
    Write-Host $line
    Add-Content $log $line -Encoding utf8
}

# Archivi di prova: uno piccolo e uno che si espande a 100 MB.
Set-Content "$work\dati\ciao.txt" 'ciao' -Encoding ascii
Compress-Archive "$work\dati\ciao.txt" "$work\piccolo.zip"
$big = [IO.File]::Create("$work\dati\grande.bin"); $big.SetLength(100MB); $big.Close()
Compress-Archive "$work\dati\grande.bin" "$work\grande.zip"

function Invoke-Extract([string]$exe, [string]$archive) {
    $out = & $exe --journal "$work\journal" --max-ratio 0 $archive
    [pscustomobject]@{ Status = (($out | Where-Object { $_ -like 'status *' }) -replace 'status ', ''); Text = ($out -join '; ') }
}

function Test-OnVolume([string]$fs, [int]$sizeMb, [scriptblock]$body) {
    $vhd = "$work\$fs-$sizeMb.vhdx"
    $letter = [char[]](68..90) | Where-Object { -not (Test-Path "${_}:\") } | Select-Object -Last 1
    $script = "$work\diskpart.txt"
    try {
        Set-Content $script @("create vdisk file=`"$vhd`" maximum=$sizeMb type=expandable", "select vdisk file=`"$vhd`"",
            'attach vdisk', 'create partition primary', "format fs=$fs quick", "assign letter=$letter") -Encoding ascii
        diskpart /s $script | Out-Null
        if (-not (Test-Path "${letter}:\")) { Write-Result "volume-$fs" $false 'volume non creato'; return }
        & $body "${letter}:\"
    } finally {
        Set-Content $script @("select vdisk file=`"$vhd`"", 'detach vdisk') -Encoding ascii
        diskpart /s $script | Out-Null
        Remove-Item $vhd -Force -ErrorAction SilentlyContinue
    }
}

foreach ($fs in 'fat32', 'exfat') {
    Test-OnVolume $fs 200 {
        param($drive)
        Copy-Item "$work\piccolo.zip" $drive
        Set-Content "${drive}piccolo.zip" -Stream Zone.Identifier -Value "[ZoneTransfer]`r`nZoneId=3" -ErrorAction SilentlyContinue
        $r = Invoke-Extract "$bin\dzproto.exe" "${drive}piccolo.zip"
        $left = @(Get-ChildItem $drive -Force -Filter '.dezippa-*')
        Write-Result "$fs-estrazione" ($r.Status -eq 'ok' -and (Test-Path "${drive}ciao.txt") -and -not $left) $r.Text
    }
}

Test-OnVolume 'ntfs' 60 {
    param($drive)
    Copy-Item "$work\grande.zip" $drive
    $r = Invoke-Extract "$bin\dzproto.exe" "${drive}grande.zip"
    $left = @(Get-ChildItem $drive -Force | Where-Object Name -notin 'grande.zip', 'System Volume Information', '$RECYCLE.BIN')
    Write-Result 'disco-pieno' ($r.Status -eq 'disk-full' -and -not $left) "$($r.Text) residui=$($left.Count)"
}

# ReFS non si puo' formattare su tutte le edizioni e richiede volumi grandi: si registra l'esito.
Test-OnVolume 'refs' 6000 {
    param($drive)
    Copy-Item "$work\piccolo.zip" $drive
    $r = Invoke-Extract "$bin\dzproto.exe" "${drive}piccolo.zip"
    Write-Result 'refs-estrazione' ($r.Status -eq 'ok') $r.Text
}

$installed = "$env:ProgramFiles\DeZippaTest-$PID"
try {
    New-Item -ItemType Directory $installed | Out-Null
    Copy-Item "$bin\dzproto.exe", "$bin\DeZippaWorker.exe", "$bin\7z.dll" $installed
    Copy-Item "$work\piccolo.zip" "$work\dati\pf.zip"
    Remove-Item "$work\dati\ciao.txt"
    $r = Invoke-Extract "$installed\dzproto.exe" "$work\dati\pf.zip"
    Write-Result 'program-files' ($r.Status -eq 'ok') $r.Text
} finally { Remove-Item $installed -Recurse -Force -ErrorAction SilentlyContinue }

$share = "DeZippaTest$PID"
try {
    New-Item -ItemType Directory "$work\condivisa" | Out-Null
    Copy-Item "$work\piccolo.zip" "$work\condivisa"
    New-SmbShare -Name $share -Path "$work\condivisa" -FullAccess "$env:USERDOMAIN\$env:USERNAME" -Temporary | Out-Null
    $r = Invoke-Extract "$bin\dzproto.exe" "\\$env:COMPUTERNAME\$share\piccolo.zip"
    Write-Result 'unc-smb' ($r.Status -eq 'ok' -and (Test-Path "$work\condivisa\ciao.txt")) $r.Text
} finally { Remove-SmbShare -Name $share -Force -ErrorAction SilentlyContinue }

Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
Write-Host "Fatto. Risultati in $log"
