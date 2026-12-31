# Scarica i sorgenti 7-Zip approvati (D6) e li verifica: commit fissato e SHA-256 di ogni file.
# -WriteManifest rigenera il manifesto: usarlo solo quando si aggiorna la versione, rivedendo il diff.
param([switch]$WriteManifest)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$lock = Get-Content "$root\third_party\7zip.lock.json" -Raw | ConvertFrom-Json
$dir = "$root\third_party\7zip"
$manifest = "$root\third_party\7zip.sha256"
if (-not (Test-Path "$dir\.git")) {
    git -c core.autocrlf=false -c advice.detachedHead=false clone -q --depth 1 --branch $lock.tag $lock.repository $dir
    if ($LASTEXITCODE) { throw 'clone fallito' }
}
$head = git -C $dir rev-parse HEAD
if ($head -ne $lock.commit) { throw "Commit inatteso: $head (atteso $($lock.commit))" }

$lines = git -C $dir -c core.quotepath=false ls-files | ForEach-Object {
    "$((Get-FileHash -LiteralPath "$dir\$_" -Algorithm SHA256).Hash.ToLower())  $_"
}
if ($WriteManifest) {
    [IO.File]::WriteAllText($manifest, (($lines -join "`n") + "`n"))
} else {
    $expected = [IO.File]::ReadAllText($manifest).TrimEnd("`n") -split "`n"
    if (Compare-Object $expected $lines -CaseSensitive) { throw 'SHA-256 dei sorgenti 7-Zip non corrispondenti al manifesto' }
}
if (git -C $dir status --porcelain) { throw "Sorgenti 7-Zip modificati: $dir" }
"7-Zip $($lock.tag) $head, $($lines.Count) file verificati"
