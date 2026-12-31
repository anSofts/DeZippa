# Prova mirata della selezione in Esplora file. Apre finestre vere (e crea file di prova sul Desktop),
# poi chiude e rimuove solo cio' che ha creato. Uso: tests\explorer_select_test.ps1 [-Exe percorso]
param([string]$Exe = "$PSScriptRoot\..\build\bin\DeZippa.exe")
$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path
$work = Join-Path (Split-Path $PSScriptRoot) 'build\reveal-test'
if (Test-Path $work) { Remove-Item $work -Recurse -Force }
Add-Type -Namespace Dz -Name Win -MemberDefinition '[DllImport("user32.dll")] public static extern System.IntPtr GetForegroundWindow();'
$shell = New-Object -ComObject Shell.Application
$script:failed = 0

function Check($name, $ok, $detail) {
    if ($ok) { "PASS $name" } else { $script:failed++; "FAIL $name  $detail" }
}
function Get-Windows($folder) {
    @($shell.Windows() | Where-Object { try { $_.Document.Folder.Self.Path -eq $folder } catch { $false } })
}
function Open-Window($folder) {
    Start-Process explorer.exe "`"$folder`""
    $end = (Get-Date).AddSeconds(15)
    while (-not (Get-Windows $folder) -and (Get-Date) -lt $end) { Start-Sleep -Milliseconds 200 }
    Start-Sleep -Milliseconds 1500
}
function Get-Selection($folder) {
    (Get-Windows $folder | ForEach-Object { $_.Document.SelectedItems() } | ForEach-Object { Split-Path $_.Path -Leaf }) -join '|'
}
# Crea folder\name.zip con gli elementi indicati ('a.txt' o 'dir\a.txt').
function New-Zip($folder, $name, [string[]]$items) {
    $src = Join-Path $work "src-$name"
    foreach ($item in $items) {
        New-Item -ItemType Directory -Force (Split-Path "$src\$item") | Out-Null
        Set-Content "$src\$item" 'prova'
    }
    New-Item -ItemType Directory -Force $folder | Out-Null
    Compress-Archive -Path "$src\*" -DestinationPath "$folder\$name.zip"
    "$folder\$name.zip"
}
function Invoke-DeZippa($archive) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $p = Start-Process $Exe -ArgumentList "`"$archive`"" -PassThru
    if (-not $p.WaitForExit(20000)) { $p.Kill(); return @{ code = 'bloccato'; ms = 20000 } }
    @{ code = $p.ExitCode; ms = $clock.ElapsedMilliseconds }
}

$target = "$work\finestra"
$other = "$work\altra"
$closed = "$work\chiusa"
$single = New-Zip $target 'singolo' 'unico.txt'
$folder = New-Zip $target 'cartella' 'a.txt', 'b.txt'
$clash = New-Zip $target 'collisione' 'doppio.txt'
Set-Content "$target\doppio.txt" 'gia presente'
$none = New-Zip $closed 'senza-finestra' 'x.txt'
New-Item -ItemType Directory -Force $other | Out-Null
$desktop = [Environment]::GetFolderPath('Desktop')
$mark = "dz-prova-$PID"

try {
    Open-Window $target
    Open-Window $other   # diventa (di norma) la finestra in primo piano
    $count = @($shell.Windows()).Count

    foreach ($case in @(@('singolo-file', $single, 'unico.txt'), @('cartella', $folder, 'cartella'),
                        @('collisione', $clash, 'doppio 2.txt'))) {
        $front = [Dz.Win]::GetForegroundWindow()
        $run = Invoke-DeZippa $case[1]
        $selected = Get-Selection $target
        Check $case[0] ($run.code -eq 0 -and $selected -eq $case[2]) "uscita=$($run.code) selezione=$selected"
        Check "$($case[0])-fuoco-invariato" ([Dz.Win]::GetForegroundWindow() -eq $front) ''
        Check "$($case[0])-nessuna-finestra-nuova" (@($shell.Windows()).Count -eq $count) ''
        "  $($run.ms) ms"
    }

    $run = Invoke-DeZippa $none
    Check 'senza-finestra' ($run.code -eq 0 -and (Test-Path "$closed\x.txt") -and @($shell.Windows()).Count -eq $count) "uscita=$($run.code)"
    "  $($run.ms) ms"

    # Desktop: la selezione si legge dalla vista del Desktop.
    $zip = New-Zip "$work\desk" $mark "$mark.txt"
    Copy-Item $zip $desktop
    Start-Sleep -Seconds 1
    $run = Invoke-DeZippa "$desktop\$mark.zip"
    $hwnd = 0
    $view = $shell.Windows().FindWindowSW(0, $null, 8, [ref]$hwnd, 1)
    $selected = (@($view.Document.SelectedItems()) | ForEach-Object { Split-Path $_.Path -Leaf }) -join '|'
    Check 'desktop' ($run.code -eq 0 -and $selected -eq "$mark.txt") "uscita=$($run.code) selezione=$selected"
    "  $($run.ms) ms"
} finally {
    Get-Windows $target | ForEach-Object { $_.Quit() }
    Get-Windows $other | ForEach-Object { $_.Quit() }
    Remove-Item "$desktop\$mark.zip", "$desktop\$mark.txt" -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 1
    Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue
}
"fallite: $script:failed"
exit $script:failed
