# Compila todo y arma la carpeta dist\ (y el instalador si está Inno Setup).
#   powershell -ExecutionPolicy Bypass -File herramientas\compilar.ps1
# Requisitos: MinGW-w64 (gcc, g++, make) en el PATH, Python 3 (para la guía en HTML, opcional),
# Inno Setup (ISCC.exe, opcional) y las dependencias de herramientas\obtener_dependencias.ps1.
$ErrorActionPreference = 'Stop'
$raiz = Split-Path -Parent $PSScriptRoot
Set-Location $raiz

if (-not (Test-Path 'terceros\btstack\src') -or -not (Test-Path 'terceros\fdk-aac\cpp') -or -not (Test-Path 'terceros\zadig.exe')) {
    throw 'Faltan BTstack, fdk-aac o Zadig: corré primero herramientas\obtener_dependencias.ps1'
}

Write-Host '1/4 emisor.exe (C: BTstack + fdk-aac)' -ForegroundColor Cyan
Push-Location compilar
make SALIDA=emisor.exe emisor.exe
if ($LASTEXITCODE) { throw 'falló la compilación de emisor.exe' }
Pop-Location

Write-Host '2/4 EmisorAAC.exe (ventana, C# con el csc de Windows)' -ForegroundColor Cyan
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $csc -nologo -target:winexe -optimize+ -codepage:65001 -win32icon:interfaz\icono.ico -out:interfaz\EmisorAAC.exe `
    -r:System.Management.dll -r:System.IO.Compression.FileSystem.dll -r:System.IO.Compression.dll `
    -r:System.Drawing.dll -r:System.Windows.Forms.dll interfaz\EmisorAAC.cs
if ($LASTEXITCODE) { throw 'falló la compilación de EmisorAAC.exe' }

Write-Host '3/4 carpeta dist\' -ForegroundColor Cyan
Remove-Item dist -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force dist\herramientas, dist\docs | Out-Null
Copy-Item compilar\emisor.exe, interfaz\EmisorAAC.exe dist\
Copy-Item terceros\zadig.exe dist\herramientas\zadig.exe
Copy-Item herramientas\zadig.ini, herramientas\emergencia_bluetooth_windows.ps1 dist\herramientas\
Copy-Item docs\GUIA_DE_USO.md, docs\capturas dist\docs\ -Recurse -ErrorAction SilentlyContinue
if (Get-Command python -ErrorAction SilentlyContinue) {
    python herramientas\guia_a_html.py docs\GUIA_DE_USO.md dist\docs\GUIA_DE_USO.html
}

Write-Host '4/4 instalador' -ForegroundColor Cyan
$iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) { $iscc = @("$env:USERPROFILE\scoop\apps\inno-setup\current\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1 }
if ($iscc) {
    & $iscc /Q instalador\EmisorAAC.iss
    if ($LASTEXITCODE) { throw 'falló el instalador' }
    Get-ChildItem salida\*.exe | ForEach-Object { Write-Host "Instalador: $($_.FullName)" -ForegroundColor Green }
} else {
    Write-Host 'No encontré Inno Setup (ISCC.exe): quedó solo la carpeta dist\.' -ForegroundColor Yellow
}
