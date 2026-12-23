<#
.SYNOPSIS
  Builds QuickPalette (Release x64) and packages BOTH:
    1. dist\QuickPalette-Setup-<Version>.exe    (Windows Installer via Inno Setup)
    2. dist\QuickPalette-Portable-<Version>.zip (Self-contained Portable build with portable.txt)
#>
param(
    [string]$Version = "2.0.0",
    [string]$BuildDir = "build"
)

$ErrorActionPreference = "Stop"

Write-Host "==> Configuring & Building QuickPalette (Release x64)..." -ForegroundColor Cyan
cmake -S . -B $BuildDir -A x64
cmake --build $BuildDir --config Release

$ExePath = Join-Path $BuildDir "Release\QuickPalette.exe"
if (-not (Test-Path $ExePath)) {
    throw "Could not find built executable at $ExePath"
}

$DistDir = Join-Path (Get-Location) "dist"
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

# 1. Portable ZIP package (includes portable.txt so config.ini always stays inside the extracted folder)
Write-Host "==> Creating Portable ZIP..." -ForegroundColor Cyan
$PortStage = Join-Path $DistDir "QuickPalette-Portable"
if (Test-Path $PortStage) { Remove-Item $PortStage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $PortStage | Out-Null
Copy-Item $ExePath (Join-Path $PortStage "QuickPalette.exe")
Set-Content -Path (Join-Path $PortStage "portable.txt") -Value "Portable mode enabled: config.ini is stored in this folder." -Encoding ASCII

$PortZip = Join-Path $DistDir "QuickPalette-Portable-$Version.zip"
if (Test-Path $PortZip) { Remove-Item $PortZip -Force }
Compress-Archive -Path "$PortStage\*" -DestinationPath $PortZip
Remove-Item $PortStage -Recurse -Force
Write-Host "    Created: $PortZip" -ForegroundColor Green

# 2. Windows Installer EXE via Inno Setup (iscc.exe)
$Iscc = (Get-Command iscc.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source)
if (-not $Iscc) {
    $Candidates = @(
        "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe",
        "${env:ProgramFiles}\Inno Setup 7\ISCC.exe",
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
        "${env:ProgramFiles}\Inno Setup 6\ISCC.exe",
        "$env:LOCALAPPDATA\Programs\Inno Setup 7\ISCC.exe",
        "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
    )
    $Iscc = $Candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
}

if ($Iscc) {
    Write-Host "==> Building Windows Installer with Inno Setup ($Iscc)..." -ForegroundColor Cyan
    & $Iscc "/DMyAppVersion=$Version" "/DMyAppExe=$ExePath" "QuickPalette_Setup.iss"
    Write-Host "    Created: dist\QuickPalette-Setup-$Version.exe" -ForegroundColor Green
} else {
    Write-Warning "Inno Setup (ISCC.exe) not found. Portable ZIP is ready; install Inno Setup via:"
    Write-Host "    winget install --id JRSoftware.InnoSetup.7 -e -s winget -i" -ForegroundColor Yellow
}
