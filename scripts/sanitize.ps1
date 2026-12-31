# AddressSanitizer sull'intera suite e libFuzzer sui componenti propri. Richiede build.ps1 gia' eseguito.
param([int]$Seconds = 180, [switch]$SkipSuite, [switch]$SkipFuzz, [switch]$InstrumentDll)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
. "$PSScriptRoot\vsenv.ps1"
$runtime = (Get-Command clang_rt.asan_dynamic-x86_64.dll -ErrorAction SilentlyContinue).Source
if (-not $runtime) { $runtime = Join-Path (Split-Path (Get-Command cl.exe).Source) 'clang_rt.asan_dynamic-x86_64.dll' }

function Build([string]$name, [string]$option) {
    cmake -S $root -B "$root\build\$name" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo "-D$option=ON" | Out-Null
    cmake --build "$root\build\$name"
    if ($LASTEXITCODE) { throw "compilazione fallita: $name" }
    Copy-Item $runtime "$root\build\$name\bin"
}

if (-not $SkipSuite) {
    Build 'asan' 'DZ_ASAN'
    Copy-Item "$root\build\bin\7z.dll" "$root\build\asan\bin"
    if ($InstrumentDll) {  # anche il decoder sotto AddressSanitizer (build-7zip.ps1 -Variant asan)
        if (-not (Test-Path "$root\build\7z-asan.dll")) { & "$PSScriptRoot\build-7zip.ps1" -Variant asan }
        Copy-Item "$root\build\7z-asan.dll" "$root\build\asan\bin\7z.dll"
    }
    $env:DZ_BIN = "$root\build\asan\bin"
    python -X utf8 "$root\tests\run_prototype_tests.py"
    $code = $LASTEXITCODE
    Remove-Item Env:DZ_BIN
    "suite con AddressSanitizer: codice $code"
}

if (-not $SkipFuzz) {
    Build 'fuzz' 'DZ_FUZZ'
    foreach ($target in 'names', 'destination', 'journal', 'protocol') {
        $work = "$root\build\fuzz-run\$target"
        if (Test-Path $work) { Remove-Item -Recurse -Force $work }
        New-Item -ItemType Directory -Force "$work\semi", "$work\dir" | Out-Null
        if ($target -eq 'names' -and (Test-Path "$root\build\corpus")) {
            $i = 0
            foreach ($f in Get-ChildItem -Recurse -File "$root\build\corpus") {
                $bytes = New-Object byte[] 512
                $stream = [IO.File]::OpenRead($f.FullName); $n = $stream.Read($bytes, 0, 512); $stream.Close()
                if ($n) { [IO.File]::WriteAllBytes("$work\semi\$((++$i))", $bytes[0..($n - 1)]) }
            }
        }
        if ($target -eq 'protocol') { python "$root\tests\fuzz\protocol_seeds.py" "$work\semi" }
        $env:DZ_FUZZ_DIR = "$work\dir"
        Push-Location $work
        try {
            # libFuzzer scrive su stderr: si passa da cmd per non trasformare le righe in errori PowerShell.
            cmd /c "`"$root\build\fuzz\bin\fuzz_$target.exe`" -max_total_time=$Seconds -max_len=4096 -print_final_stats=1 semi > log.txt 2>&1"
            $code = $LASTEXITCODE
        } finally { Pop-Location }
        "fuzz_${target}: codice $code"
        Get-Content "$work\log.txt" | Select-String 'ERROR|SUMMARY|number_of_executed_units|cov:' | Select-Object -Last 4
    }
    Remove-Item Env:DZ_FUZZ_DIR
}