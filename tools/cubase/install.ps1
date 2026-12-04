# Install TOiRE-FADE Cubase MIDI Remote driver script into the local Cubase Scripts folder.
#   powershell -ExecutionPolicy Bypass -File tools/cubase/install.ps1
$ErrorActionPreference = 'Stop'
$docs = [Environment]::GetFolderPath('MyDocuments')
$dstDir = Join-Path $docs 'Steinberg\Cubase\MIDI Remote\Driver Scripts\Local\livtra\toire_fade'
New-Item -ItemType Directory -Force -Path $dstDir | Out-Null
$src = Join-Path $PSScriptRoot 'livtra_toire_fade.js'
$dst = Join-Path $dstDir 'livtra_toire_fade.js'
Copy-Item $src $dst -Force
Write-Output "Installed Cubase MIDI Remote script -> $dst"
