param(
    [string]$LarpDir = ""
)
$ErrorActionPreference = 'Stop'

if (-not $LarpDir) {
    try {
        Add-Type -AssemblyName System.Windows.Forms
        $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
        $dlg.Description = "Select your LarpCity folder to uninstall GTA6-SodaRadio"
        $dlg.ShowNewFolderButton = $false
        if ($dlg.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) {
            $LarpDir = $dlg.SelectedPath
        }
    } catch {}
    if (-not $LarpDir) {
        $LarpDir = (Read-Host "Enter full path to your LarpCity folder").Trim('"')
    }
}

if (-not (Test-Path -LiteralPath $LarpDir -PathType Container)) {
    throw "Invalid LarpCity folder: $LarpDir"
}

# Stop running controller on port 27654 if any
$ep = Get-NetUDPEndpoint -LocalPort 27654 -ErrorAction SilentlyContinue
if ($ep) {
    $ep | ForEach-Object { Stop-Process -Id $_.OwningProcess -Force -ErrorAction SilentlyContinue }
}

$asi = Join-Path $LarpDir 'mods\SodaRadio.asi'
if (Test-Path -LiteralPath $asi) {
    Remove-Item -LiteralPath $asi -Force
    Write-Host "Removed $asi" -ForegroundColor Green
}

$sodaDir = Join-Path $LarpDir 'soda-radio'
if (Test-Path -LiteralPath $sodaDir) {
    Remove-Item -LiteralPath $sodaDir -Recurse -Force
    Write-Host "Removed $sodaDir" -ForegroundColor Green
}

$userPs1 = Join-Path $LarpDir 'user.ps1'
$beginTag = '# >>> GTA6-SodaRadio >>>'
$endTag   = '# <<< GTA6-SodaRadio <<<'
if (Test-Path -LiteralPath $userPs1) {
    $content = Get-Content -LiteralPath $userPs1 -Raw
    $pattern = "(?s)\r?\n*$([regex]::Escape($beginTag)).*?$([regex]::Escape($endTag))\r?\n*"
    if ($content -match $pattern) {
        $cleaned = [regex]::Replace($content, $pattern, "`r`n").Trim()
        Set-Content -LiteralPath $userPs1 -Value ($cleaned + "`r`n") -Encoding UTF8
        Write-Host "Removed SodaRadio auto-start block from $userPs1" -ForegroundColor Green
    }
}

Write-Host "Uninstall complete." -ForegroundColor Green
