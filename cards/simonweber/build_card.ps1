[CmdletBinding()]
param(
    [string]$OutputPath = 'simonweber-1800k.bin',
    [string]$Url = 'http://simon.local/',
    [string]$Number = '5551003',
    [ValidateSet('auto', 'amps', 'rj11')]
    [string]$Mode = 'auto',
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$project = Split-Path (Split-Path $here -Parent) -Parent
if (-not [System.IO.Path]::IsPathRooted($OutputPath)) { $OutputPath = Join-Path $here $OutputPath }
if ((Test-Path -LiteralPath $OutputPath) -and -not $Force) { throw 'Card exists; use a different path or -Force.' }
$nasm = Join-Path $project 'msys64\usr\bin\nasm.exe'
$python = Join-Path $project 'msys64\ucrt64\bin\python.exe'
Push-Location $here
try {
    & $nasm -f bin -I "$here\" weber_main.asm -o weber_main.bin -l weber_main.lst
    if ($LASTEXITCODE) { throw 'SimonWeber assembly failed.' }
    & $python make_card.py --payload weber_main.bin --output $OutputPath --files CARD_FILES --url $Url --number $Number --mode $Mode
    if ($LASTEXITCODE) { throw 'SimonWeber card build failed.' }
}
finally { Pop-Location }
