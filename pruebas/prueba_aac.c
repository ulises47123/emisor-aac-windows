// Prueba sin Bluetooth: captura 5 s del sonido de Windows, codifica AAC LATM (como el emisor)
// y lo guarda envuelto en LOAS (cabecera de sincronía) para poder decodificarlo con ffmpeg.
#include <windows.h>
#include <stdio.h>
#include "aacenc_lib.h"
#include "captura.h"
int main(void) {
    HANDLE_AACENCODER h; aacEncOpen(&h, 0, 2);
    UINT p[][2] = {{AACENC_AOT, AOT_AAC_LC}, {AACENC_AUDIOMUXVER, 2}, {AACENC_SIGNALING_MODE, 1},
        {AACENC_SAMPLERATE, 48000}, {AACENC_BITRATE, 320000}, {AACENC_PEAK_BITRATE, 330000},
        {AACENC_CHANNELMODE, MODE_2}, {AACENC_TRANSMUX, TT_MP4_LATM_MCP1}, {AACENC_HEADER_PERIOD, 1},
        {AACENC_BITRATEMODE, 0}, {AACENC_AFTERBURNER, 1}};
    for (unsigned i = 0; i < sizeof(p) / sizeof(p[0]); i++)
        if (aacEncoder_SetParam(h, (AACENC_PARAM)p[i][0], p[i][1]) != AACENC_OK) { printf("param %x falla\n", p[i][0]); return 1; }
    if (aacEncEncode(h, NULL, NULL, NULL, NULL) != AACENC_OK) { printf("init falla\n"); return 1; }
    captura_iniciar(); captura_fijar_frecuencia(48000);
    Sleep(300);
    FILE *f = fopen("prueba.loas", "wb");
    int maxb = 0, tot = 0, reales = 0;
    static int16_t pcm[2048]; static uint8_t out[2048];
    for (int fr = 0; fr < 48000 * 5 / 1024; fr++) {
        while (captura_disponibles() < 1024) Sleep(2);
        reales += captura_sacar(pcm, 1024);
        void *ip = pcm, *op = out; INT iid = IN_AUDIO_DATA, oid = OUT_BITSTREAM_DATA, isz = 4096, ies = 2, osz = 2048, oes = 1;
        AACENC_BufDesc in = {1, &ip, &iid, &isz, &ies}, ou = {1, &op, &oid, &osz, &oes};
        AACENC_InArgs ia = {2048, 0}; AACENC_OutArgs oa = {0};
        if (aacEncEncode(h, &in, &ou, &ia, &oa) != AACENC_OK) { printf("encode falla\n"); return 1; }
        if (oa.numOutBytes > 0) {
            uint8_t hdr[3] = {0x56, (uint8_t)(0xE0 | (oa.numOutBytes >> 8)), (uint8_t)oa.numOutBytes};
            fwrite(hdr, 1, 3, f); fwrite(out, 1, oa.numOutBytes, f);
            if (oa.numOutBytes > maxb) maxb = oa.numOutBytes; tot += oa.numOutBytes;
        }
    }
    fclose(f);
    printf("salida: %s\nbytes totales %d, paquete más grande %d, cuadros reales %d\n", captura_nombre_salida(), tot, maxb, reales);
    return 0;
}
