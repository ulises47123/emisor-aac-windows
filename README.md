# Emisor AAC para Windows

Auriculares Bluetooth en **AAC** desde Windows 10 (que solo trae SBC), con una ventana en español
para buscar, vincular y cambiar de auriculares. Si unos auriculares no tienen AAC, usa **SBC**.

![Ventana de Emisor AAC](docs/capturas/ventana.png)

- **Para usarlo:** bajá el instalador de [Releases](../../releases) y seguí la [guía de uso](docs/GUIA_DE_USO.md).
- **Cómo funciona por dentro:** [docs/COMO_FUNCIONA.md](docs/COMO_FUNCIONA.md).
- **Qué se hizo y cómo se probó:** [docs/HISTORIAL.md](docs/HISTORIAL.md).

> Proyecto personal y **no comercial**: usa BTstack, cuya licencia solo permite uso no comercial. Ver [TERCEROS.md](TERCEROS.md).

## En pocas palabras

Windows 10 LTSC 2019 manda el audio Bluetooth solo en SBC y no se le puede agregar AAC.
Este proyecto deja de lado la pila Bluetooth de Windows:

1. El adaptador Bluetooth (Realtek RTL8821C) pasa al controlador genérico **WinUSB** (con Zadig, una sola vez).
2. **emisor.exe** (en C) usa **BTstack** para manejar el adaptador directamente: le carga el firmware, se conecta a los auriculares por A2DP y negocia **AAC** (o SBC).
3. El sonido de Windows se manda a **VB-CABLE**, una salida virtual que no suena. emisor.exe lo copia de ahí (WASAPI en bucle), aplica el volumen, lo codifica en AAC con **fdk-aac** (LATM, como Android) y lo manda.
4. **EmisorAAC.exe** (C#, WinForms) es la ventana: lanza emisor.exe y habla con él por entrada y salida estándar. También cambia el controlador del Bluetooth entre "modo AAC" y "Bluetooth de Windows".

Resultado probado: JBL RACE TWS en **AAC 48 kHz estéreo a 201,7 kbit/s** durante 10 minutos, con 46.500 paquetes enviados, 0 descartados y 0 cortes.

## Programas y bibliotecas que usa

| Qué | Para qué | Dónde |
|---|---|---|
| **BTstack** (BlueKitchen) | Pila Bluetooth: HCI, L2CAP, AVDTP/A2DP, SBC, WinUSB, firmware Realtek | [github.com/bluekitchen/btstack](https://github.com/bluekitchen/btstack) (commit `8084741`) |
| **fdk-aac** (Fraunhofer, fork de mstorsjo) | Codificador AAC-LC | [github.com/mstorsjo/fdk-aac](https://github.com/mstorsjo/fdk-aac) (commit `ec82feb`) |
| **Zadig** / libwdi (Pete Batard) | Poner WinUSB en el adaptador la primera vez | [github.com/pbatard/libwdi](https://github.com/pbatard/libwdi) (Zadig 2.9) |
| **VB-CABLE** (VB-Audio) | Salida de sonido virtual, para que la notebook no suene | [vb-audio.com/Cable](https://vb-audio.com/Cable/) (no se redistribuye: la ventana lo baja de ahí) |
| **MinGW-w64** (gcc 16) | Compilar emisor.exe | [github.com/niXman/mingw-builds-binaries](https://github.com/niXman/mingw-builds-binaries) (o `scoop install mingw`) |
| **csc.exe** de .NET Framework 4 | Compilar la ventana | Viene con Windows 10 |
| **Inno Setup** 6/7 | Armar el instalador | [github.com/jrsoftware/issrc](https://github.com/jrsoftware/issrc) (o `scoop install inno-setup`) |
| **Python 3** + `markdown` | Pasar la guía a HTML (opcional) | [python.org](https://www.python.org/) |

Firmware del Realtek: **no se incluye**. emisor.exe lo copia del controlador de Realtek que ya trae Windows
(`C:\Windows\System32\DriverStore\FileRepository\rtkfilter.inf_*\rtl8821c_mp_chip_bt40_fw_asic_rom_patch_new.dat`).

## Compilar desde el código, paso a paso

En una PC con Windows 10/11 de 64 bits:

1. Instalá las herramientas. Con [scoop](https://scoop.sh):
   ```powershell
   scoop install git mingw python
   scoop bucket add extras
   scoop install inno-setup
   pip install markdown
   ```
2. Bajá el código y las dependencias, en las versiones probadas:
   ```powershell
   git clone https://github.com/ulises47123/emisor-aac-windows.git
   cd emisor-aac-windows
   powershell -ExecutionPolicy Bypass -File herramientas\obtener_dependencias.ps1
   ```
   Clona BTstack y fdk-aac en `terceros\` y baja Zadig 2.9, verificando el SHA-256.
3. Compilá todo:
   ```powershell
   powershell -ExecutionPolicy Bypass -File herramientas\compilar.ps1
   ```
   Hace cuatro cosas:
   - compila `compilar\emisor.exe` (la primera vez tarda unos minutos por fdk-aac);
   - compila `interfaz\EmisorAAC.exe`;
   - arma la carpeta `dist\`;
   - arma el instalador `salida\EmisorAAC-Instalador-1.0.0.exe`.
4. Instalá con ese instalador o probá directo desde `dist\EmisorAAC.exe`.

### Probar emisor.exe sin la ventana

```powershell
cd dist
.\emisor.exe AA:BB:CC:DD:EE:FF                 # se conecta y manda AAC (Ctrl+C para salir)
.\emisor.exe --solo-sbc AA:BB:CC:DD:EE:FF      # fuerza SBC
.\emisor.exe --registro AA:BB:CC:DD:EE:FF      # además guarda emisor.pklg (abrir con Wireshark)
.\emisor.exe --restaurar-salida                # devuelve el sonido de Windows a la notebook
```

Otras opciones:
- `--bitrate N`: bits por segundo de AAC (tope 320000).
- `--sin-cable`: no usa VB-CABLE.
- `--datos CARPETA`: dónde se guardan las vinculaciones. La ventana usa `%APPDATA%\EmisorAAC`.
- `--vid` y `--pid`: otro adaptador USB.

Si emisor.exe se abre como administrador, la primera vez copia la vinculación que Windows ya tenía con esos auriculares, así no hay que vincularlos de nuevo.

## Carpetas

| Carpeta | Contenido |
|---|---|
| `src\` | emisor.c (Bluetooth, códecs, órdenes), captura.c (WASAPI, VB-CABLE, volumen), configuración de BTstack |
| `interfaz\` | EmisorAAC.cs (la ventana), ícono |
| `compilar\` | Makefile de emisor.exe y de fdk-aac |
| `instalador\` | Script de Inno Setup |
| `herramientas\` | Scripts para bajar dependencias, compilar y emergencias |
| `pruebas\` | Pruebas chicas: AAC sin Bluetooth, captura en bucle con silencio y con volumen |
| `docs\` | Guía de uso, cómo funciona e historial |

## Limitaciones conocidas

- Probado solo con Realtek RTL8821C (USB `0BDA:C821`) y JBL RACE TWS. Otros adaptadores Realtek pueden andar con `--pid`. Los de Intel o Broadcom necesitan otro firmware: no está hecho.
- En modo AAC, Windows no ve el Bluetooth: un mouse o teclado Bluetooth no anda mientras tanto.
- No hay control remoto (AVRCP): los botones de volumen y pausa de los auriculares no hacen nada en la PC.
- No hay micrófono (HFP): es solo para escuchar.
- La latencia es mayor que con SBC de Windows: está bien para música y videos, no tanto para juegos.

## Licencia

El código de este repositorio es MIT (ver [LICENSE](LICENSE)). El programa compilado incluye BTstack, que solo permite uso
**no comercial**, y fdk-aac, con su propia licencia. Ver [TERCEROS.md](TERCEROS.md).
