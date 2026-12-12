# Emisor AAC: guía de uso

Emisor AAC hace que tus auriculares Bluetooth suenen en **AAC** desde una PC con Windows 10 o 11.
Windows 10 solo usa SBC, que suena peor. Si tus auriculares no tienen AAC, el programa usa **SBC** igual que Windows.

![Ventana de Emisor AAC](capturas/ventana.png)

## Qué necesitás

- Una PC con Windows 10 u 11 de 64 bits.
- Un adaptador Bluetooth **Realtek RTL8821C** (USB `0BDA:C821`). Es el que traen muchas notebooks con Wi-Fi Realtek. Este fue el único adaptador probado.
- Auriculares Bluetooth con **AAC** (o con SBC, pero así no ganás calidad).

## Instalar (una sola vez)

1. Abrí **EmisorAAC-Instalador-1.0.0.exe** y seguí los pasos. Windows pide permiso: tocá **Sí**.
2. Al terminar, se abre Emisor AAC.
3. Si arriba aparece un **cartel amarillo "Falta VB-CABLE"**, tocá **Instalar VB-CABLE**:
   - Windows pide permiso: **Sí**.
   - En la ventana de VB-CABLE: **Install Driver** y, al final, **Aceptar**.
   - VB-CABLE es una salida de sonido virtual (de VB-Audio, gratis). Sirve para que la notebook no suene mientras usás los auriculares.
4. Abajo, en **Modo**, tocá **Activar modo AAC**. La primera vez se abre **Zadig**:
   - Windows pide permiso: **Sí**.
   - En la lista de arriba elegí el adaptador Bluetooth. Puede llamarse "Bluetooth Radio" o "Realtek Bluetooth Adapter". Abajo tiene que decir **USB ID 0BDA C821**. Si no aparece: menú **Options > List All Devices**.
   - A la derecha de la flecha verde tiene que decir **WinUSB**. Si dice otra cosa, cambialo con las flechitas.
   - Tocá **Replace Driver** y esperá a que termine (alrededor de 1 minuto). Cerrá Zadig.
5. Reiniciá la PC una vez (lo pide VB-CABLE).

Desde la segunda vez, el botón de Modo cambia solo, sin Zadig.

## Uso de todos los días

1. Abrí **Emisor AAC**, desde el escritorio o desde el menú Inicio.
2. Sacá los auriculares del estuche.
3. Se conectan solos a los últimos que usaste. Arriba dice **"Sonando en ..."** con un punto verde y el códec (por ejemplo, *AAC 48 kHz estéreo 201 kbit/s*).
4. Poné música o un video: suena en los auriculares y la notebook queda callada.

**Volumen:** usá las teclas de volumen de la notebook, el parlantito de la barra de tareas o la barra **Volumen** de la ventana. Los toques de los auriculares para subir o bajar el volumen no funcionan.

**Cerrar la ventana** (la X) no corta la música: el programa queda **junto al reloj**, con un ícono de auriculares.
Para apagarlo del todo: clic derecho en ese ícono y **Salir**. El sonido vuelve a la notebook.

**Iniciar con Windows:** marcá la casilla de abajo y el programa se abre solo al prender la PC.

## Conectar otros auriculares

1. Poné los auriculares nuevos en **modo de vinculación**. Casi siempre es mantener apretado el botón (o los dos auriculares) hasta que la luz titile. Mirá el manual de tus auriculares.
2. En **Conectar otros auriculares**, tocá **Buscar**. Tarda unos 10 segundos.
3. Elegí los tuyos de la lista y tocá **Vincular y conectar**.
4. Desde ahí aparecen en **Mis auriculares**. Para cambiar entre unos y otros, elegilos y tocá **Conectar**.

Si no aparecen, destildá **Solo auriculares y parlantes** y volvé a buscar.
Si unos auriculares no tienen AAC, abajo del título dice **"SBC ... (no tienen AAC)"**. Suenan igual que con Windows.

**Olvidar:** elegí unos auriculares en Mis auriculares y tocá **Olvidar**. Para volver a usarlos, hay que vincularlos de nuevo.

## Volver al Bluetooth normal de Windows

Mientras Emisor AAC está en **modo AAC**, Windows no ve el Bluetooth: en *Configuración > Bluetooth* no aparece nada, y el mouse o el teclado Bluetooth no andan.
Para usar el Bluetooth de Windows:

1. En la ventana, abajo, tocá **Usar el Bluetooth de Windows** y aceptá el permiso.
2. Conectá tus aparatos como siempre desde Configuración.

Para volver a AAC: **Activar modo AAC**.

**Si la ventana no abre:** en el menú Inicio, carpeta *Emisor AAC*, abrí **Emergencia - volver al Bluetooth de Windows**. Cierra todo, devuelve el sonido a la notebook y el Bluetooth a Windows. Desinstalar Emisor AAC hace lo mismo.

## Problemas comunes

| Pasa esto | Hacé esto |
|---|---|
| La notebook también suena | Falta VB-CABLE: tocá **Instalar VB-CABLE** en el cartel amarillo. |
| No suena nada en ningún lado | Fijate que el volumen no esté en 0. Si cerraste mal el programa, abrilo y cerralo con **Salir**: el sonido vuelve a la notebook. |
| "No conecta con ..." | Los auriculares tienen que estar prendidos y fuera del estuche. Si los vinculaste con un celular u otra PC, puede que haya que vincularlos de nuevo: **Olvidar** y después **Buscar**. |
| "El Bluetooth lo está usando Windows" | Tocá **Activar modo AAC**. |
| "No encuentro el adaptador Bluetooth" | El adaptador está apagado o desconectado. Revisá que el Wi-Fi o Bluetooth de la notebook no esté desactivado con una tecla. |
| Se corta el sonido | Acercate a la PC. El Wi-Fi y el Bluetooth comparten la antena: una descarga grande puede molestar. |

Para ver qué está pasando, marcá **Ver detalles**: aparece todo lo que hace el emisor.
