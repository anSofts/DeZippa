# Procedura ripetibile, dalla toolchain ai pacchetti verificati in dist\<versione>. NON pubblica nulla:
# niente push, tag o release. Si ferma al primo errore.
#   -SkipTests   : senza suite (i pacchetti risultanti non sono da consegnare)
#   -Headless    : suite senza finestre e senza WinRAR (CI)
#   -Thumbprint  : firma con quel certificato (vedi package.ps1; oggi esiste solo quello di PROVA)
param([string]$Thumbprint, [switch]$SkipTests, [switch]$Headless)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot

function Step([string]$name, [scriptblock]$body) {
    "== $name"
    $global:LASTEXITCODE = 0
    & $body
    if ($LASTEXITCODE) { throw "fallito: $name (codice $LASTEXITCODE)" }
}

Step 'albero di lavoro' {
    if (git -C $root status --porcelain) { 'ATTENZIONE: ci sono modifiche non registrate' }
    git -C $root rev-parse HEAD
}
# Compilazione pulita: nulla di vecchio puo' finire nei pacchetti.
Step 'pulizia' { foreach ($d in 'cmake', 'bin') { if (Test-Path "$root\build\$d") { Remove-Item "$root\build\$d" -Recurse -Force } } }
Step '7-Zip (sorgenti verificati)' { & "$PSScriptRoot\build-7zip.ps1" }
Step 'compilazione' { & "$PSScriptRoot\build.ps1" }
if (-not $SkipTests) {
    Step 'suite' {
        $extra = @(); if ($Headless) { $extra = @('--headless') }
        python -X utf8 "$root\tests\run_prototype_tests.py" @extra
    }
}
Step 'pacchetti' { & "$PSScriptRoot\package.ps1" -Thumbprint $Thumbprint }
Step 'verifica dei pacchetti' { python -X utf8 "$root\scripts\verify-release.py" }
