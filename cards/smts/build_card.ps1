param(
    [string]$OutputPath = 'simon-smts-card-clean-1800k.bin',
    [string]$Nasm = '',
    [string]$Python = '',
    [switch]$Force
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$project = Split-Path (Split-Path $here -Parent) -Parent
if (-not $Nasm) {
    $bundledNasm = Join-Path $project 'msys64\usr\bin\nasm.exe'
    $Nasm = if (Test-Path -LiteralPath $bundledNasm) { $bundledNasm } else { (Get-Command nasm -ErrorAction Stop).Source }
}
if (-not $Python) {
    $bundledPython = Join-Path $project 'msys64\ucrt64\bin\python.exe'
    $Python = if (Test-Path -LiteralPath $bundledPython) { $bundledPython } else { (Get-Command python -ErrorAction Stop).Source }
}

if (-not (Test-Path -LiteralPath $nasm)) { throw "NASM not found: $nasm" }
if (-not (Test-Path -LiteralPath $python)) { throw "Python not found: $python" }
if (-not [System.IO.Path]::IsPathRooted($OutputPath)) {
    $OutputPath = Join-Path $here $OutputPath
}
if ((Test-Path -LiteralPath $OutputPath) -and -not $Force) {
    throw "Output already exists: $OutputPath (pass -Force to replace it)"
}

Push-Location $here
try {
    & $nasm -f bin '.\smts_native.asm' -o '.\smts_native.bin' -l '.\smts_native.lst'
    if ($LASTEXITCODE -ne 0) { throw "SMTS NASM build failed: $LASTEXITCODE" }
    & $nasm -f bin -DSMTS_PAGE=1 '.\smts_native.asm' -o '.\smts_dump.bin' -l '.\smts_dump.lst'
    if ($LASTEXITCODE -ne 0) { throw "SMTS dump NASM build failed: $LASTEXITCODE" }
    & $nasm -f bin -DSMTS_PAGE=2 '.\smts_native.asm' -o '.\smts_copy.bin' -l '.\smts_copy.lst'
    if ($LASTEXITCODE -ne 0) { throw "SMTS copy NASM build failed: $LASTEXITCODE" }
    & $nasm -f bin '.\smts_dos.asm' -o '.\smts_dos.bin'
    if ($LASTEXITCODE -ne 0) { throw "DOS launcher NASM build failed: $LASTEXITCODE" }
    & $python '.\make_smts_card.py' --payload '.\smts_native.bin' --dos-payload '.\smts_dos.bin' --dump-payload '.\smts_dump.bin' --copy-payload '.\smts_copy.bin' --exe '.\CARDTOOL.EXE' --card $OutputPath --size-bytes 1835008
    if ($LASTEXITCODE -ne 0) { throw "Card image generation failed: $LASTEXITCODE" }
}
finally {
    Pop-Location
}

Write-Host "Built SMTS Simon card: $OutputPath"
