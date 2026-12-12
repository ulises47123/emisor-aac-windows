# Baja lo que hace falta para compilar, en las mismas versiones que se probaron:
#   - BTstack (bluekitchen/btstack)  -> terceros\btstack
#   - fdk-aac (mstorsjo/fdk-aac)     -> terceros\fdk-aac
#   - Zadig 2.9 (pbatard/libwdi)     -> terceros\zadig.exe   (se verifica el SHA-256)
# Uso: powershell -ExecutionPolicy Bypass -File herramientas\obtener_dependencias.ps1
$ErrorActionPreference = 'Stop'
$raiz = Split-Path -Parent $PSScriptRoot
$terceros = Join-Path $raiz 'terceros'
New-Item -ItemType Directory -Force $terceros | Out-Null

function Clonar($url, $carpeta, $commit) {
    $destino = Join-Path $terceros $carpeta
    if (-not (Test-Path (Join-Path $destino '.git'))) {
        Write-Host "Bajando $url ..." -ForegroundColor Cyan
        git clone --quiet $url $destino
    }
    git -C $destino fetch --quiet origin $commit 2>$null
    git -C $destino checkout --quiet $commit
    Write-Host "  $carpeta en $commit" -ForegroundColor Green
}

Clonar 'https://github.com/bluekitchen/btstack.git' 'btstack' '80847419689c627717684551d3dde0e8c47299cf'
Clonar 'https://github.com/mstorsjo/fdk-aac.git' 'fdk-aac' 'ec82feb39662ac77e24ee9b324d5962e91bc79c5'

$zadig = Join-Path $terceros 'zadig.exe'
$hash = '4ECAA95DF3DA3621486A043AEF8B3050B8BAFE7C901402871E816229EF82039B'
if (-not (Test-Path $zadig) -or (Get-FileHash $zadig -Algorithm SHA256).Hash -ne $hash) {
    Write-Host 'Bajando Zadig 2.9 ...' -ForegroundColor Cyan
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest 'https://github.com/pbatard/libwdi/releases/download/v1.5.1/zadig-2.9.exe' -OutFile $zadig -UseBasicParsing
    if ((Get-FileHash $zadig -Algorithm SHA256).Hash -ne $hash) { Remove-Item $zadig; throw 'El SHA-256 de Zadig no coincide' }
}
Write-Host '  zadig.exe verificado' -ForegroundColor Green
Write-Host 'Listo. Ahora: herramientas\compilar.ps1' -ForegroundColor Green
