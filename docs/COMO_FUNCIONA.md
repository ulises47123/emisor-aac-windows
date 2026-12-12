# Cómo funciona Emisor AAC

## El problema

Windows 10 LTSC 2019 (y Windows 10 en general) solo manda el audio Bluetooth en **SBC**. AAC por Bluetooth recién
llegó en Windows 11, y no hay forma de agregarle un códec a la pila de Microsoft (`BthA2dp.sys`).
Con los JBL RACE TWS, Windows además los había vinculado por la conexión "-LE", que no lleva sonido. Hubo que volver a vincularlos para que usaran "JBL RACE TWS Stereo" (A2DP con SBC).

## La idea

No usar la pila de Windows: manejar el adaptador USB directamente desde un programa, con una pila Bluetooth propia
que sí sabe negociar AAC.

```
 Apps (YouTube, Spotify, ffplay)
        |  sonido
        v
 VB-CABLE "CABLE Input"   <- salida predeterminada de Windows mientras se transmite (no suena)
        |  WASAPI en bucle (loopback), 48 kHz float
        v
 emisor.exe ---- captura.c: pasa a 16 bits, remuestrea, aplica volumen
        |      \-- emisor.c: fdk-aac (AAC-LC, LATM) o SBC de BTstack
        |      \-- BTstack: A2DP/AVDTP, L2CAP, HCI
        |  USB (WinUSB)
        v
 Adaptador Realtek RTL8821C  ~~~~ radio ~~~~>  auriculares (AAC 48 kHz estéreo)
```

## Las piezas

### 1. El adaptador con WinUSB

Para que un programa hable directo con el adaptador, este tiene que usar el controlador **WinUSB** y no el de Realtek.
La primera vez se hace con **Zadig**, que genera un paquete de controlador firmado en la PC (libwdi) y lo instala.
Después, la ventana alterna entre los dos paquetes que quedan en `C:\Windows\INF` con
`UpdateDriverForPlugAndPlayDevices(..., INSTALLFLAG_FORCE)`. Es lo mismo que hace Zadig, pero sin abrirlo.

- Modo AAC: paquete libwdi (servicio `WinUSB`).
- Modo Windows: paquete de Realtek `rtkfilter.inf` (servicio de Bluetooth de Windows).

Para saber en qué modo está se mira `Win32_PnPEntity.Service`. `Win32_PnPSignedDriver` tarda en actualizarse y engaña.

### 2. Firmware

El RTL8821C necesita que le carguen un parche de firmware cada vez que se enciende. BTstack trae el código para
hacerlo (`btstack_chipset_realtek.c`). El archivo es el mismo que usa el controlador de Realtek en Windows:
`rtl8821c_mp_chip_bt40_fw_asic_rom_patch_new.dat`, idéntico byte a byte. emisor.exe lo copia la primera vez a
`%APPDATA%\EmisorAAC\firmware\rtl8821cu_fw`, que es el nombre que espera BTstack.

### 3. Vinculación

BTstack guarda las claves en `%APPDATA%\EmisorAAC\btstack_<dirección del adaptador>.tlv`.
Para no tener que volver a vincular unos auriculares que ya estaban vinculados con Windows, emisor.exe (como
administrador) lee la clave que guardó Windows en
`HKLM\SYSTEM\CurrentControlSet\Services\BTHPORT\Parameters\Keys\<adaptador>\<auriculares>`. Usa el privilegio de copia de seguridad, porque esa clave
del registro no se deja leer ni por un administrador. Si la clave guardada deja de servir (error 0x05 o 0x06), se borra y
se vincula de nuevo ("Just Works", sin PIN).

### 4. Negociar el códec

BTstack se compila con `ENABLE_A2DP_EXPLICIT_CONFIG`: el programa recibe lo que ofrecen los auriculares y elige.

- Si ofrecen **MPEG-2 AAC LC**, pide AAC con 48 kHz (la mezcla de Windows ya está en 48 kHz), estéreo y el
  bitrate máximo que aceptan. Los JBL dicen "hasta 201728 bit/s".
- Si no, pide **SBC**: 48 kHz, joint stereo, 16 bloques, 8 subbandas, loudness, bitpool hasta 53 (calidad alta).

Hay dos puntos de audio locales, uno AAC y otro SBC, para que el aparato pueda aceptar cualquiera de los dos.

### 5. Codificar y mandar

- **AAC:** fdk-aac en AAC-LC, `TT_MP4_LATM_MCP1` con `AUDIOMUXVER 2` y la configuración en cada cuadro (como Android).
  Cada cuadro AAC son 1024 muestras y va en un paquete RTP. El tope del bitrate se calcula para que un cuadro
  entre en el tamaño máximo de paquete que acepta el canal L2CAP (667 bytes con los JBL).
- **SBC:** cuadros de 128 muestras, varios por paquete (hasta 15), con un byte de cabecera.
- El ritmo lo marca el reloj de la PC (`QueryPerformanceCounter`): cada 5 ms se codifica lo que corresponde.
  Si el Bluetooth se atrasa, se descarta el paquete más viejo (cola de 16). Si la captura no alcanza, se rellena con silencio.

### 6. El sonido de Windows y el volumen

- **No se pueden silenciar los parlantes:** en esta PC, el silencio de la salida también llega a lo que se copia en
  bucle (se midió con `pruebas\prueba_bucle.c`). Por eso, mientras se transmite, la salida predeterminada pasa a
  **VB-CABLE**, con la interfaz `IPolicyConfig`, la misma que usa el panel de Sonido. Al terminar vuelve la salida de antes. Queda guardada en
  `salida_anterior.txt` por si el programa se cierra mal.
- **Volumen:** VB-CABLE no aplica su volumen a la copia en bucle (se midió con `pruebas\prueba_volumen.c`: al 100 %
  y al 10 % llegaba igual). Entonces emisor.exe lee el volumen y el silencio de "CABLE Input" cada 50 ms y los
  aplica él, en decibeles, con una rampa de unos 10 ms para que no se escuchen saltos.

### 7. La ventana y emisor.exe

EmisorAAC.exe lanza `emisor.exe --control --datos %APPDATA%\EmisorAAC [último]` sin consola y le escribe órdenes:

| Orden | Qué hace |
|---|---|
| `buscar` | Búsqueda de 10 s (inquiry) y después pide los nombres que falten |
| `conectar AA:BB:..` | Conecta (vincula si hace falta). Si estaba con otros, primero los suelta |
| `desconectar` | Suelta los auriculares y deja de reintentar |
| `olvidar AA:BB:..` | Borra la vinculación |
| `vinculados` | Lista las vinculaciones |
| `salir` | Apaga ordenadamente (también si se cierra la entrada) |

Y emisor.exe avisa con líneas que empiezan con `@`: `@listo`, `@vinculado`, `@encontrado`, `@nombre`, `@conectando`,
`@conectado`, `@codec`, `@sonando`, `@pausado`, `@desconectado`, `@no_conecta`, `@sin_adaptador`, `@aviso`.
El resto de las líneas se muestra en "Ver detalles".

La ventana guarda en `%APPDATA%\EmisorAAC\config.txt` el último aparato, los nombres y el adaptador.
