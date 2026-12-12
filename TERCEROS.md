# Programas de terceros

Emisor AAC usa estos programas. Cada uno tiene su licencia y sus autores.

## BTstack — BlueKitchen GmbH
- Código: https://github.com/bluekitchen/btstack (commit 80847419689c627717684551d3dde0e8c47299cf)
- Va compilado dentro de `emisor.exe`.
- Licencia: BlueKitchen. Permite usar, modificar y redistribuir **solo para uso personal y no comercial**.
  Para uso comercial hay que pedir licencia a BlueKitchen (contact@bluekitchen-gmbh.com).
  Por eso Emisor AAC es un proyecto no comercial.
- Incluye el códec SBC de Bluedroid (Apache 2.0, The Android Open Source Project / Broadcom).

## fdk-aac — Fraunhofer IIS (fork de Martin Storsjö)
- Código: https://github.com/mstorsjo/fdk-aac (commit ec82feb39662ac77e24ee9b324d5962e91bc79c5)
- Va compilado dentro de `emisor.exe` (solo el codificador).
- Licencia: "Software License for The Fraunhofer FDK AAC Codec Library for Android". Permite redistribuir el código
  y los binarios con su aviso de copyright. **No incluye licencias de patentes:** el uso de AAC puede requerir licencias
  de patentes de terceros (Via LA) según el país y el uso.
  © 1995 - 2018 Fraunhofer-Gesellschaft zur Förderung der angewandten Forschung e.V. All rights reserved.

## Zadig / libwdi — Pete Batard / Akeo Consulting
- Código: https://github.com/pbatard/libwdi (Zadig 2.9, release v1.5.1)
- Se incluye `zadig.exe` sin cambios, para poner WinUSB la primera vez.
- Licencia: GPL v3. El código fuente está en el enlace de arriba.

## VB-CABLE — VB-Audio Software (Vincent Burel)
- https://vb-audio.com/Cable/
- **No se incluye.** La ventana lo baja de la página oficial, verifica la firma y abre su instalador.
- Licencia: donationware de VB-Audio. Si te sirve, considerá hacerles una donación.

## Firmware de Realtek
- **No se incluye.** emisor.exe copia el que ya trae el controlador de Realtek instalado en Windows.

## Herramientas para compilar (no van en el programa)
- MinGW-w64 (gcc), .NET Framework csc.exe, Inno Setup (Jordan Russell y Martijn Laan), Python y `markdown`.
