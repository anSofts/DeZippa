# Prova guidata in Esplora file (doppio clic, selezione multipla, «Apri con», rimozione): i gesti li
# fa una persona, i risultati li controlla lo script.
#     powershell -ExecutionPolicy Bypass -File tests\explorer-manual.ps1
# Usa l'estensione .tbz2 per il doppio clic, per non toccare la scelta fatta per .zip.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$exe = "$root\build\bin\DeZippa.exe"
if (-not (Test-Path $exe)) { throw 'Eseguire prima scripts\build.ps1' }
$work = "$root\build\explorer-manual"
if (Test-Path $work) { Remove-Item $work -Recurse -Force }
New-Item -ItemType Directory -Force "$work\sorgente" | Out-Null
$log = "$root\build\explorer-manual.log"
Set-Content $log "DeZippa, prova guidata in Esplora file $(Get-Date -Format s)" -Encoding utf8

foreach ($n in 'doppio', 'multi1', 'multi2', 'multi3') {
    Set-Content "$work\sorgente\$n.txt" "contenuto $n" -Encoding ascii
    & "$env:SystemRoot\System32\tar.exe" -cjf "$work\$n.tbz2" -C "$work\sorgente" "$n.txt"
}
Set-Content "$work\sorgente\apri.txt" 'apri con' -Encoding ascii
Compress-Archive "$work\sorgente\apri.txt" "$work\apri-con.zip"
Remove-Item "$work\sorgente" -Recurse

function Confirm-Step([string]$name, [string]$instruction, [scriptblock]$check) {
    Write-Host "`n$instruction"
    Read-Host 'Premi Invio quando hai fatto' | Out-Null
    $ok = [bool](& $check)
    $seen = Read-Host 'E'' andato tutto come previsto, senza finestre o errori inattesi? (s/n)'
    $line = "{0} {1}  [file={2} visto={3}]" -f $(if ($ok -and $seen -eq 's') { 'PASS' } else { 'FAIL' }), $name, $ok, $seen
    Write-Host $line
    Add-Content $log $line -Encoding utf8
}

Start-Process $exe -ArgumentList '--register' -Wait
try {
    Start-Process explorer.exe $work
    Confirm-Step 'apri-con' "Tasto destro su apri-con.zip > Apri con > DeZippa > 'Solo una volta'." {
        Test-Path "$work\apri.txt" }
    Confirm-Step 'doppio-clic' "Tasto destro su doppio.tbz2 > Apri con > Scegli un'altra app > DeZippa > 'Sempre'. Poi cancella doppio.txt se creato e fai DOPPIO CLIC su doppio.tbz2." {
        Test-Path "$work\doppio.txt" }
    Confirm-Step 'selezione-multipla' 'Seleziona multi1, multi2 e multi3 (.tbz2) e premi Invio.' {
        (Test-Path "$work\multi1.txt") -and (Test-Path "$work\multi2.txt") -and (Test-Path "$work\multi3.txt") }
} finally {
    Start-Process $exe -ArgumentList '--unregister' -Wait
}
Confirm-Step 'rimozione' "Associazione rimossa. Tasto destro su apri-con.zip > Apri con: DeZippa non deve comparire. Il doppio clic su doppio.tbz2 non deve piu' usare DeZippa." {
    -not (Get-ItemProperty 'HKCU:\Software\RegisteredApplications' -Name DeZippa -ErrorAction SilentlyContinue) -and
    -not (Test-Path 'HKCU:\Software\Classes\anSofts.DeZippa.tbz2') }
Write-Host "`nFatto. Risultati in $log"
