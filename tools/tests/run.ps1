# Build and run the PC unit tests for mcu/ and daw/.
#   powershell -ExecutionPolicy Bypass -File tools/tests/run.ps1
param(
    [string]$Project = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,
    [string]$Lab = 'E:\LIVTRA Creator Lab\LIVTRA Creator Lab\resona-lab.exe',
    [string]$Gcc = 'gcc'
)
$ErrorActionPreference = 'Stop'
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
    (Join-Path $project 'src\daw\daw.c')
)
$args = @('-std=c11', '-Wall', '-Wextra', '-Werror', "-I$sdk\include",
          "-I$project\src\mcu", "-I$project\src\daw") + $sources + @('-o', $exe)
& $Gcc @args
if ($LASTEXITCODE -ne 0) { throw 'gcc failed' }
& $exe (Join-Path $project 'tools\bench\traces')
exit $LASTEXITCODE
