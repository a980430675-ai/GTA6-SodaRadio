param(
    [string]$OutPath = ""
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$src = Join-Path $repoRoot 'src\SodaRadio.c'
if (-not $OutPath) {
    $OutPath = Join-Path $repoRoot 'dist\SodaRadio.asi'
}
$outDir = Split-Path -Parent $OutPath
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

# Prefer python -m ziglang cc (zero Visual Studio required), fallback to clang / gcc
$py = Get-Command python -ErrorAction SilentlyContinue
$built = $false

if ($py) {
    & $py.Source -c "import ziglang" 2>$null
    if ($LASTEXITCODE -eq 0) {
        Write-Host "Building $OutPath with ziglang cc..." -ForegroundColor Cyan
        & $py.Source -m ziglang cc -shared -O2 -s -Wall -Wextra -target x86_64-windows-gnu $src -o $OutPath -lws2_32
        if ($LASTEXITCODE -ne 0) { throw "ziglang cc build failed (exit $LASTEXITCODE)" }
        $pdb = [System.IO.Path]::ChangeExtension($OutPath, '.pdb')
        $lib = [System.IO.Path]::ChangeExtension($OutPath, '.lib')
        Remove-Item $pdb, $lib -Force -ErrorAction SilentlyContinue
        $built = $true
    }
}

if (-not $built) {
    $cc = Get-Command gcc -ErrorAction SilentlyContinue
    if (-not $cc) { $cc = Get-Command clang -ErrorAction SilentlyContinue }
    if ($cc) {
        Write-Host "Building $OutPath with $($cc.Name)..." -ForegroundColor Cyan
        & $cc.Source -shared -O2 -Wall -Wextra $src -o $OutPath -lws2_32
        if ($LASTEXITCODE -ne 0) { throw "$($cc.Name) build failed (exit $LASTEXITCODE)" }
        $built = $true
    }
}

if (-not $built) {
    throw "No C compiler found. Install ziglang via 'pip install ziglang' or install MinGW-w64 / Clang."
}

$item = Get-Item $OutPath
Write-Host "Built OK: $($item.FullName) ($($item.Length) bytes)" -ForegroundColor Green
