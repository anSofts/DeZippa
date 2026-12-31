# Verifica la sostituibilita' di 7z.dll (obbligo LGPL): compila una copia MODIFICATA dai sorgenti,
# la mette accanto agli stessi eseguibili gia' compilati e controlla che venga usata e funzioni.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
. "$PSScriptRoot\vsenv.ps1"

$src = "$root\build\7zip-mod"
$test = "$root\build\replace-test"
foreach ($d in $src, $test) { if (Test-Path $d) { Remove-Item -Recurse -Force $d } }
New-Item -ItemType Directory -Force $src, "$test\dati" | Out-Null
foreach ($d in 'Asm','C','CPP') { Copy-Item -Recurse "$root\third_party\7zip\$d" "$src\$d" }

# Modifica riconoscibile e innocua: il nome del codec "Copy".
$file = "$src\CPP\7zip\Compress\CopyRegister.cpp"
$code = Get-Content $file -Raw
if (-not $code.Contains('Copy)')  -and -not $code.Contains('"Copy"')) { throw 'CopyRegister.cpp inatteso' }
$changed = $code.Replace('"Copy"', '"CopyModificato"')
if ($changed -eq $code) { throw 'modifica non applicata: nome del codec non trovato' }
Set-Content $file $changed -Encoding ascii

Push-Location "$src\CPP\7zip\Bundles\Format7zF"
try { cmd /c "nmake /nologo PLATFORM=x64 > `"$test\nmake.log`" 2>&1" } finally { Pop-Location }
if ($LASTEXITCODE) { throw "nmake fallito: $test\nmake.log" }

Copy-Item "$root\build\bin\dzproto.exe", "$root\build\bin\DeZippaWorker.exe" $test
Copy-Item "$src\CPP\7zip\Bundles\Format7zF\x64\7z.dll" $test
Set-Content "$test\dati\prova.txt" 'contenuto di prova'
& "$env:SystemRoot\System32\tar.exe" -a -cf "$test\prova.zip" -C $test dati

$original = & "$root\build\bin\dzproto.exe" --describe 7z.dll
$modified = & "$test\dzproto.exe" --describe 7z.dll
$result = & "$test\dzproto.exe" --journal "$test\journal" "$test\prova.zip"
if ($original -contains 'method CopyModificato') { throw 'la DLL originale risulta gia'' modificata' }
if ($modified -notcontains 'method CopyModificato') { throw 'la DLL modificata non e'' stata caricata' }
if ($result -notcontains 'status ok') { throw "estrazione fallita con la DLL modificata: $result" }
'sostituzione di 7z.dll verificata: stessi eseguibili, DLL ricompilata e modificata, estrazione ok'
