$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

if (-not (Test-Path ".\build\vetronics_gateway.exe")) {
    Write-Host "[BUILD] Compiling C11/C++20 Vetronics Gateway..." -ForegroundColor Cyan
    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build
}

Write-Host "[LAUNCH] Starting GVA-Vetronics-MFD (Qt 6 QML + C++20 NGVA Gateway)..." -ForegroundColor Green
python .\apps\mfd_qt\mfd_app.py
