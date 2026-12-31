# Scarica i sorgenti 7-Zip approvati (D6) e verifica il commit fissato.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$lock = Get-Content "$root\third_party\7zip.lock.json" -Raw | ConvertFrom-Json
$dir = "$root\third_party\7zip"
if (-not (Test-Path "$dir\.git")) {
    git -c core.autocrlf=false -c advice.detachedHead=false clone -q --depth 1 --branch $lock.tag $lock.repository $dir
}
$head = git -C $dir rev-parse HEAD
if ($head -ne $lock.commit) { throw "Commit inatteso: $head (atteso $($lock.commit))" }
if (git -C $dir status --porcelain) { throw "Sorgenti 7-Zip modificati: $dir" }
"7-Zip $($lock.tag) $head"
