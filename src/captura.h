// Captura de todo el sonido de Windows (WASAPI en bucle) en un búfer circular PCM 16 bits estéreo.
#ifndef CAPTURA_H
#define CAPTURA_H
#include <stdint.h>

// Arranca el hilo de captura. Devuelve 0 si salió bien.
int captura_iniciar(void);

// Fija la frecuencia de salida (44100 o 48000) y vacía el búfer.
void captura_fijar_frecuencia(uint32_t hz);

// Saca exactamente 'cuadros' cuadros estéreo. Lo que falte se rellena con silencio.
// Si el búfer junta demasiado retraso, descarta lo viejo. Devuelve cuántos cuadros eran sonido real.
int captura_sacar(int16_t *destino, int cuadros);

// Cuadros guardados ahora en el búfer.
int captura_disponibles(void);

// 1: manda el sonido de Windows a VB-CABLE (la notebook no suena). 0: vuelve a la salida de antes.
void captura_silenciar_parlantes(int silenciar);

// Vuelve a la salida que había antes del emisor (sirve aunque el emisor se haya cerrado mal).
int captura_restaurar_salida(void);

// Si la salida predeterminada quedó en VB-CABLE de una vez anterior, la devuelve a la de antes.
void captura_restaurar_si_quedo_cable(void);

// Nombre de la salida que se está capturando (UTF-8).
const char *captura_nombre_salida(void);

#endif
