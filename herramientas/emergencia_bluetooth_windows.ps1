# EMERGENCIA: devuelve todo a como estaba, aunque la ventana de Emisor AAC no abra.
#  - cierra Emisor AAC y el emisor,
#  - devuelve el sonido de Windows a la notebook (sale de VB-CABLE),
#  - devuelve el Bluetooth al controlador de Realtek (Bluetooth normal de Windows).
# Uso: clic derecho > "Ejecutar con PowerShell" (pide permiso de administrador).
if (-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Start-Process powershell -Verb RunAs -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $PSCommandPath
    exit
}
$programa = @("$env:ProgramFiles\Emisor AAC", (Join-Path (Split-Path -Parent $PSScriptRoot) 'dist')) | Where-Object { Test-Path (Join-Path $_ 'EmisorAAC.exe') } | Select-Object -First 1
Stop-Process -Name EmisorAAC, emisor -Force -ErrorAction SilentlyContinue
Start-Sleep 2
if ($programa) {
    & (Join-Path $programa 'emisor.exe') --restaurar-salida --datos "$env:APPDATA\EmisorAAC"
    $p = Start-Process (Join-Path $programa 'EmisorAAC.exe') -ArgumentList '--cambiar-modo', 'windows' -Wait -PassThru
    if ($p.ExitCode -eq 0) { Write-Host 'Listo: el Bluetooth volvió a Windows.' -ForegroundColor Green }
    else { Write-Host "No se pudo cambiar el controlador (código $($p.ExitCode)). Probá desde el Administrador de dispositivos: Bluetooth Radio > Actualizar controlador > Realtek." -ForegroundColor Yellow }
} else {
    Write-Host 'No encontré Emisor AAC instalado.' -ForegroundColor Yellow
}
Read-Host 'Enter para cerrar'
