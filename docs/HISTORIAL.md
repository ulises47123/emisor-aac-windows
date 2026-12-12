# Historial: cómo se hizo Emisor AAC (11/12/2026)

Registro de lo que se hizo, en orden, con las pruebas y los problemas que aparecieron.
PC: notebook con Windows 10 Enterprise LTSC 2019 (17763), Bluetooth Realtek RTL8821C (USB `0BDA:C821`),
sonido Intel Smart Sound. Auriculares: JBL RACE TWS.

## 1. Los auriculares sonaban mal

- Los JBL estaban vinculados por la conexión "-LE" (Bluetooth de bajo consumo), que no lleva sonido. Se los volvió a vincular y
  quedaron como "JBL RACE TWS Stereo" (A2DP), pero con **SBC**, porque Windows 10 no tiene AAC.
- Se buscaron alternativas en GitHub. Se eligió hacer un emisor propio con **BTstack**, que funciona en Windows
  a través de WinUSB y negocia AAC.

## 2. Primer emisor (consola)

- Se compiló fdk-aac (solo el codificador) y BTstack con MinGW-w64. Prueba sin Bluetooth (`pruebas\prueba_aac.c`):
  captura 5 s de Windows, codifica AAC LATM y se decodifica bien con ffmpeg.
- Se comprobó que el firmware que espera BTstack es el mismo archivo del controlador de Realtek para Windows.
- Con Zadig se puso WinUSB en el adaptador. Primera conexión: los JBL ofrecieron AAC (MPEG-2 LC, 44,1/48 kHz,
  hasta 201728 bit/s) y quedó **AAC 48 kHz estéreo 201728 bit/s**. Se copió la vinculación que tenía Windows,
  así que no hubo que vincular de nuevo.

## 3. La notebook también sonaba

- El emisor silenciaba los parlantes, pero en esta PC eso también silencia lo que se copia en bucle: no sonaba en
  ningún lado. Al subir el volumen, sonaba en los dos.
- Solución: instalar **VB-CABLE** (Pack 4.6, firma de Vincent Burel verificada) y, mientras se transmite, poner
  "CABLE Input" como salida predeterminada. Al terminar vuelve la salida anterior. Probado: suena en los JBL y la
  notebook queda callada.

## 4. El volumen no bajaba

- Medido con `pruebas\prueba_volumen.c`: VB-CABLE al 100 % y al 10 % entregaba el mismo nivel a la copia en bucle.
- Solución: el emisor lee el volumen y el silencio de "CABLE Input" y los aplica él, con una rampa suave.
  Probado: las teclas y la barra de volumen cambian el volumen de los auriculares.

## 5. Prueba larga

- Se puso el opening de *Serial Experiments Lain* en bucle durante **10 minutos** (buscado con yt-dlp, elegido con
  fzf y reproducido con ffplay).
- Resultado: **46.500 paquetes AAC, 0 descartados, 0 cortes y 0 desconexiones**. Los 148 cuadros de silencio de relleno
  son del arranque y no aumentaron después.

## 6. Versión con ventana e instalador

- Una junta de tres revisores (estabilidad, usuario final, rendimiento) eligió por unanimidad la interfaz en **C# WinForms** (con el csc
  que trae Windows, sin instalar nada) y el instalador **Inno Setup**. El nombre del repositorio quedó
  `emisor-aac-windows`.
- emisor.exe ahora tiene:
  - **SBC de respaldo**;
  - **búsqueda de dispositivos**;
  - conectar, desconectar y olvidar cualquier aparato;
  - modo control para la ventana;
  - carpeta de datos en `%APPDATA%`;
  - copia automática del firmware;
  - devolución del sonido a la notebook aunque se cierre mal.
- Pruebas de la ventana:
  - se conecta sola a los últimos auriculares en AAC, sin permisos de administrador;
  - **Buscar** encontró la placa "7-1" (receptor Bluetooth de una bocina) sin cortar la música;
  - **SBC** con los JBL (`--solo-sbc`): 48 kHz, estéreo, bitpool 46, sonó y se apagó bien;
  - al cerrar la ventana, el emisor se apaga solo y el sonido vuelve a la notebook;
  - **cambio de modo** ida y vuelta: a Bluetooth de Windows (Windows volvió a ver los JBL) y de nuevo a AAC
    (se reconectó en AAC). Se encontró que `Win32_PnPSignedDriver` informaba el controlador viejo y se cambió
    por `Win32_PnPEntity.Service`.

## Pendiente o posible a futuro

- Control remoto (AVRCP): pausa y volumen desde los auriculares.
- Probar otros adaptadores (Realtek 8822C, Intel).
- Elegir el bitrate AAC desde la ventana.
