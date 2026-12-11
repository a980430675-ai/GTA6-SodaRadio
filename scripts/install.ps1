param(
    [string]$LarpDir = ""
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot

function Select-LarpFolder {
    try {
        Add-Type -AssemblyName System.Windows.Forms
        $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
        $dlg.Description = "Select your LarpCity folder (the folder containing bin\launch.ps1 and mods\)"
        $dlg.ShowNewFolderButton = $false
        if ($dlg.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) {
            return $dlg.SelectedPath
        }
    } catch {}
    return (Read-Host "Enter full path to your LarpCity folder (e.g. D:\Larp\Larp)").Trim('"')
}

if (-not $LarpDir) {
    $LarpDir = Select-LarpFolder
}
if (-not $LarpDir -or -not (Test-Path -LiteralPath $LarpDir -PathType Container)) {
    throw "Invalid LarpCity folder: $LarpDir"
}

$launchPs1 = Join-Path $LarpDir 'bin\launch.ps1'
if (-not (Test-Path -LiteralPath $launchPs1)) {
    throw "bin\launch.ps1 not found under '$LarpDir'. Please pick the Larp folder that contains bin\ and mods\."
}

$modsDir = Join-Path $LarpDir 'mods'
New-Item -ItemType Directory -Force -Path $modsDir | Out-Null
if (-not (Test-Path -LiteralPath (Join-Path $modsDir 'ViceHook.dll'))) {
    Write-Warning "ViceHook.dll was not found in $modsDir. Make sure ViceHook 0.3.2+ is installed so SodaRadio.asi can load."
}

# 1. Check Python & install dependencies
$py = Get-Command python -ErrorAction SilentlyContinue
if (-not $py) {
    throw "Python 3.10+ not found in PATH. Install Python from https://www.python.org/downloads/ (check 'Add Python to PATH')."
}
Write-Host "[1/4] Installing Python dependencies..." -ForegroundColor Cyan
& $py.Source -m pip install -r (Join-Path $repoRoot 'requirements.txt')
if ($LASTEXITCODE -ne 0) { throw "pip install failed." }

# 2. Deploy SodaRadio.asi
$asiSrc = Join-Path $repoRoot 'dist\SodaRadio.asi'
if (-not (Test-Path -LiteralPath $asiSrc)) {
    Write-Host "[2/4] Pre-built SodaRadio.asi not found, compiling from source..." -ForegroundColor Cyan
    & (Join-Path $PSScriptRoot 'build.ps1') -OutPath $asiSrc
} else {
    Write-Host "[2/4] Deploying SodaRadio.asi to $modsDir..." -ForegroundColor Cyan
}
Copy-Item -LiteralPath $asiSrc -Destination (Join-Path $modsDir 'SodaRadio.asi') -Force

# 3. Deploy controller & config
$sodaDir = Join-Path $LarpDir 'soda-radio'
New-Item -ItemType Directory -Force -Path $sodaDir | Out-Null
Write-Host "[3/4] Deploying controller to $sodaDir..." -ForegroundColor Cyan
Copy-Item -LiteralPath (Join-Path $repoRoot 'controller\soda_radio_controller.py') -Destination (Join-Path $sodaDir 'soda_radio_controller.py') -Force
Copy-Item -LiteralPath (Join-Path $repoRoot 'controller\test_sim.py') -Destination (Join-Path $sodaDir 'test_sim.py') -Force
Copy-Item -LiteralPath (Join-Path $repoRoot 'requirements.txt') -Destination (Join-Path $sodaDir 'requirements.txt') -Force
$dstCfg = Join-Path $sodaDir 'config.ini'
if (-not (Test-Path -LiteralPath $dstCfg)) {
    Copy-Item -LiteralPath (Join-Path $repoRoot 'config.ini') -Destination $dstCfg
} else {
    Write-Host "  Existing config.ini preserved." -ForegroundColor Yellow
}

# 4. Wire auto-start into Larp\user.ps1 (idempotent)
Write-Host "[4/4] Configuring auto-start in user.ps1..." -ForegroundColor Cyan
$userPs1 = Join-Path $LarpDir 'user.ps1'
$beginTag = '# >>> GTA6-SodaRadio >>>'
$endTag   = '# <<< GTA6-SodaRadio <<<'
$block = @"
$beginTag
`$sodaScript = Join-Path `$here 'soda-radio\soda_radio_controller.py'
if ((Test-Path -LiteralPath `$sodaScript) -and -not (Get-NetUDPEndpoint -LocalPort 27654 -ErrorAction SilentlyContinue)) {
    `$pyw = Get-Command pythonw.exe -ErrorAction SilentlyContinue
    if (`$pyw) {
        Start-Process -FilePath `$pyw.Source -ArgumentList @("`"`$sodaScript`"") -WindowStyle Hidden
    } else {
        `$py = Get-Command python.exe -ErrorAction SilentlyContinue
        if (`$py) {
            Start-Process -FilePath `$py.Source -ArgumentList @("`"`$sodaScript`"") -WindowStyle Hidden
        }
    }
    Write-Host "SodaRadio controller started (UDP 127.0.0.1:27654)." -ForegroundColor Green
}
$endTag
"@

$existing = if (Test-Path -LiteralPath $userPs1) { Get-Content -LiteralPath $userPs1 -Raw } else { "" }
$pattern = "(?s)$([regex]::Escape($beginTag)).*?$([regex]::Escape($endTag))"
if ($existing -match $pattern) {
    $updated = [regex]::Replace($existing, $pattern, $block)
} elseif ($existing) {
    $updated = $existing.TrimEnd() + "`r`n`r`n" + $block + "`r`n"
} else {
    $updated = $block + "`r`n"
}
Set-Content -LiteralPath $userPs1 -Value $updated -Encoding UTF8

Write-Host ""
Write-Host "Installation complete! Running controller self-test:" -ForegroundColor Green
& $py.Source (Join-Path $sodaDir 'soda_radio_controller.py') --test
Write-Host ""
Write-Host "Next steps:" -ForegroundColor Cyan
Write-Host "  1. Open Soda Music (or your configured player), play your playlist once, then pause."
Write-Host "  2. In GTA 6 Audio Settings, set 'Vehicle Radio' to OFF."
Write-Host "  3. Launch GTA 6 via LarpCity as usual. Hotkeys: ] / PgDn = Next, [ / PgUp = Prev, F8 = Toggle."
