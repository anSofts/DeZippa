# Pacchetti della pre-release in dist\<versione>: installer, portable, sorgente di 7z.dll e SHA-256.
# Richiede build-7zip.ps1 -Variant dll e build.ps1 gia' eseguiti. Non pubblica nulla.
# -Thumbprint: firma i binari con quel certificato di Cert:\CurrentUser\My (senza marca temporale).
param([string]$Thumbprint)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$cmake = Get-Content "$root\CMakeLists.txt" -Raw
if ($cmake -notmatch 'project\(DeZippa VERSION ([0-9.]+)') { throw 'versione non trovata in CMakeLists.txt' }
$version = $Matches[1]
if ($cmake -match 'set\(DZ_VERSION_SUFFIX "([^"]+)"\)') { $version += "-$($Matches[1])" }
# I sorgenti di 7-Zip che finiscono nel pacchetto devono essere quelli fissati e non modificati.
& "$PSScriptRoot\fetch-7zip.ps1" | Out-Host
$out = "$root\dist\$version"

if ($Thumbprint) {
    $certificate = Get-Item "Cert:\CurrentUser\My\$Thumbprint"
    function Add-Signature([string]$file) {
        $signed = Set-AuthenticodeSignature -FilePath $file -Certificate $certificate -HashAlgorithm SHA256
        # Con un certificato autofirmato lo stato non e' "Valid": conta che la firma sia quella nostra.
        if ($signed.SignerCertificate.Thumbprint -ne $certificate.Thumbprint) { throw "firma non riuscita: $file" }
        "firmato: $(Split-Path $file -Leaf)"
    }
    foreach ($f in 'DeZippa.exe', 'DeZippaWorker.exe', '7z.dll') { Add-Signature "$root\build\bin\$f" }
    . "$PSScriptRoot\vsenv.ps1"
    cmake --build "$root\build\cmake" --target DeZippaSetup  # l'installer contiene i binari firmati
    if ($LASTEXITCODE) { throw 'installer non ricostruito' }
    Add-Signature "$root\build\bin\DeZippaSetup.exe"
}
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
$portable = "$out\stage\DeZippa-$version"
$source = "$out\stage\7-Zip-26.07-source"
New-Item -ItemType Directory -Force "$portable\licenses", "$source\third_party", "$source\scripts" | Out-Null

foreach ($f in 'DeZippa.exe', 'DeZippaWorker.exe', '7z.dll') { Copy-Item "$root\build\bin\$f" $portable }
Copy-Item "$root\LICENSE" "$portable\LICENSE.txt"
Copy-Item "$root\NOTICE" "$portable\NOTICE.txt"
Copy-Item "$root\packaging\README.txt", "$root\THIRD-PARTY.md" $portable
Copy-Item "$root\licenses\*" "$portable\licenses"

# Sorgente corrispondente di 7z.dll, con lo script che la compila (obbligo LGPL).
Copy-Item -Recurse "$root\third_party\7zip" "$source\third_party\7zip"
Copy-Item "$root\third_party\7zip.lock.json", "$root\third_party\7zip.sha256" "$source\third_party"
Copy-Item "$root\scripts\build-7zip.ps1", "$root\scripts\vsenv.ps1", "$root\scripts\fetch-7zip.ps1" "$source\scripts"
Copy-Item "$root\licenses" "$source\licenses" -Recurse

Copy-Item "$root\build\bin\DeZippaSetup.exe" "$out\DeZippa-$version-x64-setup.exe"
# tar.exe di Windows: Compress-Archive di PowerShell 5.1 scrive i percorsi con le barre rovesciate.
$tar = "$env:SystemRoot\System32\tar.exe"
& $tar -a -cf "$out\DeZippa-$version-x64-portable.zip" -C "$out\stage" "DeZippa-$version"
if ($LASTEXITCODE) { throw 'pacchetto portable non creato' }
& $tar -a -cf "$out\7-Zip-26.07-source.zip" -C "$out\stage" '7-Zip-26.07-source'
if ($LASTEXITCODE) { throw 'pacchetto dei sorgenti non creato' }
Remove-Item "$out\stage" -Recurse -Force

$sums = Get-ChildItem $out -File | Sort-Object Name |
    ForEach-Object { "$((Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLower())  $($_.Name)" }
[IO.File]::WriteAllText("$out\SHA256SUMS.txt", ($sums -join "`n") + "`n")
$sums
