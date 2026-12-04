# Build the App's own sources into a desktop DLL that has real MIDI.
#
#   powershell -ExecutionPolicy Bypass -File build.ps1                    # this project, output build/bench/app-host.dll
#   powershell -ExecutionPolicy Bypass -File build.ps1 -Project <dir>     # another App project
#
# Nothing here is compiled into the device build. The SDK's desktop platform model is copied
# into build/bench and patched at build time, so an SDK update is picked up automatically.
param(
    [string]$Project = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path,
    [string]$Lab = '',
    [string]$Gcc = 'gcc'
)
$ErrorActionPreference = 'Stop'
$nl = [string][char]10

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

# The sources are named in the project, not guessed: the App build compiles exactly those.
$project = (Resolve-Path $Project).Path
$meta = Get-Content (Join-Path $project 'resona.project.json') -Raw | ConvertFrom-Json
if ($meta.kind -ne 'app') { throw "$project is a '$($meta.kind)' project, not a box app (kind='app' in resona.project.json)" }

$sdk = (& $Lab sdk status $project --json | ConvertFrom-Json).path
if (-not $sdk) { throw 'resona-lab sdk status gave no SDK path' }

$out = Join-Path $project 'build\bench'
New-Item -ItemType Directory -Force -Path $out | Out-Null

$model = Join-Path $out 'host_bench.c'
Copy-Item (Join-Path $sdk 'host\app_platform.c') $model -Force
Copy-Item (Join-Path $sdk 'host\program_model.inc') $out -Force
Copy-Item (Join-Path $sdk 'host\effects_model.inc') $out -Force
# a copied file can inherit read-only, and the patch below has to write it
foreach ($f in @($model, (Join-Path $out 'program_model.inc'), (Join-Path $out 'effects_model.inc'))) { if (Test-Path $f) { (Get-Item $f).IsReadOnly = $false } }
Copy-Item (Join-Path $sdk 'font\font5x7.inc') $out -Force   # so the bench draws text with the Box's face

# The one change to the model: MIDI leaves through a real port and can come back in.
$old = 'static int midi_send(uint32_t port,const uint8_t*data,uint32_t n){if(!data||!n||n>RESONA_APP_MIDI_SEND_MAX_BYTES||port>RESONA_MIDI_UART)return RESONA_ERR_ARG;return unavailable();}'
$new = 'extern int bench_midi_out(uint32_t,const uint8_t*,uint32_t);' + $nl +
       'static int midi_send(uint32_t port,const uint8_t*data,uint32_t n){if(!data||!n||n>RESONA_APP_MIDI_SEND_MAX_BYTES||port>RESONA_MIDI_UART)return RESONA_ERR_ARG;return bench_midi_out(port,data,n);}'
$text = Get-Content $model -Raw
if (-not $text.Contains($old)) { throw 'the SDK platform model changed: midi_send is not the line this bench patches; check host/app_platform.c' }
$text = $text.Replace($old, $new)
[IO.File]::WriteAllText($model, $text)

# Entry points the driver calls: open the ports, deliver a message, press an encoder, pump.
$extra = Get-Content (Join-Path $PSScriptRoot 'bench_extra.inc') -Raw
[IO.File]::AppendAllText($model, $extra)

# The App's id/name/version come from the project, as they do in the real build.
$ids = Join-Path $out 'app_ids.h'
$idsText = @"
#define RESONA_APP_ID "$($meta.id)"
#define RESONA_APP_NAME "$($meta.name)"
#define RESONA_APP_VERSION "$($meta.version)"
"@
[IO.File]::WriteAllText($ids, $idsText)

$sources = @($meta.sources | ForEach-Object { Join-Path $project $_ })
# mirror the device build: every source directory is an include path
$incDirs = @($project, (Join-Path $project 'src'), (Join-Path $project 'src\mcu'), (Join-Path $project 'src\daw'), $out)
foreach ($s in $sources) { $incDirs += (Split-Path $s -Parent) }
$incDirs = $incDirs | Select-Object -Unique
$incArgs = @($incDirs | ForEach-Object { "-I$_" })
$dll = Join-Path $out 'app-host.dll'
$objDir = Join-Path $out 'obj'
New-Item -ItemType Directory -Force -Path $objDir | Out-Null

# Compile SDK host shim & bench MIDI helper separately (upstream SDK headers are outside our control),
# while compiling every project source with strict warnings enabled.
$objs = @()
foreach ($shim in @($model, (Join-Path $PSScriptRoot 'bench_midi.c'))) {
    $obj = Join-Path $objDir ((Split-Path $shim -Leaf) + '.o')
    $shimArgs = @('-c', '-O1', '-w', "-I$sdk\include") + $incArgs + @('-include', $ids, $shim, '-o', $obj)
    & $Gcc @shimArgs
    if ($LASTEXITCODE -ne 0) { throw "gcc failed on $shim" }
    $objs += $obj
}
foreach ($src in $sources) {
    $obj = Join-Path $objDir ((Split-Path $src -Leaf) + '.o')
    $warnFlags = @('-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation')
    $srcArgs = @('-c', '-O1') + $warnFlags + @("-I$sdk\include") + $incArgs + @('-include', $ids, $src, '-o', $obj)
    & $Gcc @srcArgs
    if ($LASTEXITCODE -ne 0) { throw "gcc failed on $src" }
    $objs += $obj
}
$linkArgs = @('-shared', '-O1') + $objs + @('-lwinmm', '-o', $dll)
& $Gcc @linkArgs
if ($LASTEXITCODE -ne 0) { throw 'gcc link failed' }
'{0} -> {1:N0} bytes ({2} sources)' -f $meta.id, (Get-Item $dll).Length, $sources.Count
