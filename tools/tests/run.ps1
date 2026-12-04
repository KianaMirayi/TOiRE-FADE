# Build and run the PC unit tests for mcu/, daw/, and ui/.
#   powershell -ExecutionPolicy Bypass -File tools/tests/run.ps1
#   powershell -ExecutionPolicy Bypass -File tools/tests/run.ps1 -Lab C:\path\to\resona-lab.exe
param(
    [string]$Project = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,
    [string]$Lab = '',
    [string]$Gcc = 'gcc'
)
$ErrorActionPreference = 'Stop'

function Resolve-ResonaLab([string]$Explicit) {
    if ($Explicit) {
        if (-not (Test-Path $Explicit)) { throw "resona-lab.exe not found at: $Explicit" }
        return $Explicit
    }
    if ($env:RESONA_LAB -and (Test-Path $env:RESONA_LAB)) { return $env:RESONA_LAB }
    $cmd = Get-Command resona-lab -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $candidates = @(
        'C:\Program Files\LIVTRA Creator Lab\resona-lab.exe',
        'E:\LIVTRA Creator Lab\LIVTRA Creator Lab\resona-lab.exe'
    )
    foreach ($c in $candidates) {
        if (Test-Path $c) { return $c }
    }
    throw 'resona-lab.exe not found. Pass -Lab <path>, set $env:RESONA_LAB, or add resona-lab to PATH.'
}

$Lab = Resolve-ResonaLab $Lab
$project = (Resolve-Path $Project).Path
$sdk = (& $Lab sdk status $project --json | ConvertFrom-Json).path
$out = Join-Path $project 'build\tests'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$exe = Join-Path $out 'core-tests.exe'

$sources = @(
    (Join-Path $PSScriptRoot 'tests.c'),
    (Join-Path $project 'src\mcu\mcu.c'),
    (Join-Path $project 'src\daw\gesture.c'),
    (Join-Path $project 'src\daw\store.c'),
    (Join-Path $project 'src\daw\daw.c'),
    (Join-Path $project 'src\ui\ui.c')
)
$ccArgs = @('-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation',
            "-I$sdk\include", "-I$project\src\mcu", "-I$project\src\daw", "-I$project\src\ui") +
          $sources + @('-o', $exe)
& $Gcc @ccArgs
if ($LASTEXITCODE -ne 0) { throw 'gcc failed' }
& $exe (Join-Path $project 'tools\bench\traces')
exit $LASTEXITCODE
