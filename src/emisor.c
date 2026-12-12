// Emisor AAC por Bluetooth para Windows 10/11.
//
// Toma el adaptador Bluetooth (con el controlador WinUSB) mediante BTstack, se conecta a unos
// auriculares, les pide AAC (o SBC si no tienen AAC) y les manda todo el sonido de Windows.
// El sonido se copia de VB-CABLE ("CABLE Input"), así la notebook queda callada mientras tanto.
//
// Uso en consola:
//   emisor.exe [AA:BB:CC:DD:EE:FF] [--bitrate 256000] [--solo-sbc] [--sin-cable]
//              [--datos CARPETA] [--vid 0x0bda --pid 0xc821] [--registro]
//   emisor.exe --restaurar-salida     devuelve el sonido de Windows a la notebook y sale
//
// Modo control (lo usa la ventana "Emisor AAC"): emisor.exe --control [--datos CARPETA] [dirección]
//   Lee órdenes por la entrada estándar, una por línea:
//     buscar | conectar AA:BB:.. | desconectar | olvidar AA:BB:.. | vinculados | salir
//   y avisa por la salida estándar con líneas que empiezan con '@':
//     @listo DIRECCION_LOCAL           @sin_adaptador
//     @vinculado DIRECCION             @fin_vinculados
//     @encontrado DIRECCION CLASE RSSI [NOMBRE]     @nombre DIRECCION NOMBRE     @busqueda_fin
//     @conectando DIRECCION            @no_conecta DIRECCION CODIGO
//     @conectado DIRECCION             @codec AAC|SBC HZ CANALES DETALLE
//     @sonando                         @pausado        @desconectado DIRECCION
//     @aviso TEXTO
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

#include "btstack.h"
#include "btstack_run_loop_windows.h"
#include "btstack_stdin.h"
#include "btstack_stdin_windows.h"
#include "btstack_tlv_windows.h"
#include "btstack_chipset_realtek.h"
#include "classic/btstack_link_key_db_tlv.h"
#include "classic/btstack_sbc.h"
#include "classic/btstack_sbc_bluedroid.h"
#include "hci_dump.h"
#include "hci_dump_windows_fs.h"
#include "hci_transport.h"
#include "hci_transport_usb.h"

#include "aacenc_lib.h"
#include "captura.h"

#define VERSION "1.0.0"
#define BITRATE_MAXIMO 320000
#define CUADROS_AAC 1024
#define COLA 16
#define TAM_PAQUETE 1200
#define MAX_ENCONTRADOS 32

// ---------- opciones ----------
static uint16_t usb_vid = 0x0bda, usb_pid = 0xc821;     // Realtek RTL8821C (el de esta notebook)
static uint32_t bitrate_pedido = BITRATE_MAXIMO;
static int usar_cable = 1;
static int solo_sbc;
static int modo_control;
static int con_registro;

// ---------- estado ----------
static bd_addr_t objetivo;          // auriculares a los que queremos estar conectados
static int hay_objetivo, quiero_conectado;

static btstack_packet_callback_registration_t hci_registro;
static btstack_tlv_windows_t tlv_contexto;
static const btstack_tlv_t *tlv;
static char tlv_ruta[100];
static bd_addr_t direccion_local;
static int bluetooth_listo, apagando;

static uint8_t sdp_a2dp[150];
static uint8_t capacidades_aac[] = {
    0x80,             // objeto: MPEG-2 AAC LC
    0x01,             // 44100 Hz
    0x8C,             // 48000 Hz + 1 o 2 canales
    0x84, 0xE2, 0x00  // VBR admitido, hasta 320000 bit/s
};
static uint8_t configuracion_aac[6];
static uint8_t capacidades_sbc[] = {
    (AVDTP_SBC_44100 << 4) | (AVDTP_SBC_48000 << 4) | AVDTP_SBC_JOINT_STEREO | AVDTP_SBC_STEREO | AVDTP_SBC_MONO,
    0xFF,             // todos los bloques, subbandas y métodos
    2, 53             // bitpool de 2 a 53 (53 = calidad alta)
};
static uint8_t configuracion_sbc[4];
static uint8_t seid_aac, seid_sbc;

typedef enum { CODEC_NINGUNO, CODEC_AAC, CODEC_SBC } codec_t;

static struct {
    uint16_t a2dp_cid;
    bd_addr_t direccion;
    uint8_t local_seid;
    // lo que ofrecen los auriculares
    int remoto_tiene_aac, remoto_tiene_sbc;
    uint8_t remoto_aac_seid, remoto_sbc_seid;
    uint8_t remoto_frecuencias, remoto_canales, remoto_vbr;
    uint32_t remoto_bitrate;
    uint8_t sbc_frecuencias, sbc_modos, sbc_bloques, sbc_subbandas, sbc_asignacion, sbc_bitpool_min, sbc_bitpool_max;
    // lo acordado
    codec_t codec;
    int transmitiendo;
    uint32_t frecuencia;
    uint8_t canales;
    uint32_t bitrate;
} conexion;

static HANDLE_AACENCODER codificador;
static const btstack_sbc_encoder_t *sbc;
static btstack_sbc_encoder_bluedroid_t sbc_estado;
static int sbc_largo_cuadro, cuadros_por_bloque, tope_payload;

static btstack_timer_source_t temporizador, reintento, vigia, ordenes, salida_forzada;
static LARGE_INTEGER frecuencia_reloj, inicio_reloj;
static uint64_t cuadros_enviados;
static uint32_t marca_rtp;

static struct { uint8_t datos[TAM_PAQUETE]; uint16_t largo; uint32_t marca; } cola[COLA];
static int cola_ini, cola_cant;
static uint32_t paquetes, descartados, silencios;

static uint8_t sbc_paquete[TAM_PAQUETE];
static int sbc_bytes, sbc_cuadros;
static uint32_t sbc_marca;

// búsqueda de dispositivos
static struct { bd_addr_t dir; uint8_t pscan; uint16_t reloj; int con_nombre; } encontrados[MAX_ENCONTRADOS];
static int cant_encontrados, buscando, pidiendo_nombre = -1;

static void ctrl_c(void);

// ---------- avisos ----------
static void evento(const char *formato, ...) {
    if (!modo_control) return;
    va_list a;
    va_start(a, formato);
    putchar('@');
    vprintf(formato, a);
    putchar('\n');
    va_end(a);
}

static void limpiar_nombre(char *s) {      // los nombres van en una sola línea
    for (; *s; s++) if (*s == '\n' || *s == '\r') *s = ' ';
}

// ---------- firmware del Realtek ----------
// BTstack le carga el firmware al chip. Se usa el mismo que trae el controlador de Realtek
// para Windows (no se redistribuye): si falta, se copia de la carpeta de controladores.
static void preparar_firmware(const char *carpeta_programa) {
    static const struct { uint16_t pid; const char *nombre_btstack; const char *nombre_windows; } tabla[] = {
        {0xc821, "rtl8821cu_fw", "rtl8821c_mp_chip_bt40_fw_asic_rom_patch_new.dat"},
        {0xc820, "rtl8821cu_fw", "rtl8821c_mp_chip_bt40_fw_asic_rom_patch_new.dat"},
        {0xc822, "rtl8822cu_fw", "rtl8822c_mp_chip_bt40_fw_asic_rom_patch_new.dat"},
    };
    CreateDirectoryA("firmware", NULL);
    for (unsigned i = 0; i < sizeof(tabla) / sizeof(tabla[0]); i++) {
        if (tabla[i].pid != usb_pid) continue;
        char destino[MAX_PATH], origen[MAX_PATH];
        snprintf(destino, sizeof(destino), "firmware\\%s", tabla[i].nombre_btstack);
        if (GetFileAttributesA(destino) != INVALID_FILE_ATTRIBUTES) return;
        snprintf(origen, sizeof(origen), "%s\\firmware\\%s", carpeta_programa, tabla[i].nombre_btstack);
        if (CopyFileA(origen, destino, TRUE)) return;
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA("C:\\Windows\\System32\\DriverStore\\FileRepository\\rtkfilter.inf_*", &fd);
        if (h == INVALID_HANDLE_VALUE) break;
        do {
            snprintf(origen, sizeof(origen), "C:\\Windows\\System32\\DriverStore\\FileRepository\\%s\\%s",
                     fd.cFileName, tabla[i].nombre_windows);
            if (CopyFileA(origen, destino, TRUE)) {
                printf("Firmware: copiado del controlador de Realtek (%s)\n", fd.cFileName);
                FindClose(h);
                return;
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    printf("Firmware: no encontré el firmware del Realtek; si el adaptador no arranca, reinstalá el controlador de Realtek.\n");
}

// ---------- clave de vinculación de Windows ----------
static int habilitar_privilegio_copia(void) {
    HANDLE t; TOKEN_PRIVILEGES p;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &t)) return 0;
    LookupPrivilegeValueA(NULL, "SeBackupPrivilege", &p.Privileges[0].Luid);
    p.PrivilegeCount = 1;
    p.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(t, FALSE, &p, 0, NULL, NULL);
    int ok = GetLastError() == ERROR_SUCCESS;
    CloseHandle(t);
    return ok;
}

// Copia la clave que Windows guardó al vincular estos auriculares (hace falta ser administrador).
static int importar_clave_de_windows(bd_addr_t remoto) {
    char ruta[200], valor[16];
    snprintf(ruta, sizeof(ruta), "SYSTEM\\CurrentControlSet\\Services\\BTHPORT\\Parameters\\Keys\\%02x%02x%02x%02x%02x%02x",
             direccion_local[0], direccion_local[1], direccion_local[2], direccion_local[3], direccion_local[4], direccion_local[5]);
    snprintf(valor, sizeof(valor), "%02x%02x%02x%02x%02x%02x",
             remoto[0], remoto[1], remoto[2], remoto[3], remoto[4], remoto[5]);
    if (!habilitar_privilegio_copia()) return 0;
    HKEY k;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, ruta, 0, NULL, REG_OPTION_BACKUP_RESTORE, KEY_READ, NULL, &k, NULL) != ERROR_SUCCESS)
        return 0;
    uint8_t clave[16]; DWORD tam = sizeof(clave), tipo = 0;
    LONG r = RegQueryValueExA(k, valor, NULL, &tipo, clave, &tam);
    RegCloseKey(k);
    if (r != ERROR_SUCCESS || tipo != REG_BINARY || tam != 16) return 0;
    gap_store_link_key_for_bd_addr(remoto, clave, UNAUTHENTICATED_COMBINATION_KEY_GENERATED_FROM_P256);
    SecureZeroMemory(clave, sizeof(clave));
    return 1;
}

static int tengo_clave(bd_addr_t remoto) {
    link_key_t k; link_key_type_t t;
    return gap_get_link_key_for_bd_addr(remoto, k, &t);
}

static void listar_vinculados(void) {
    btstack_link_key_iterator_t it;
    bd_addr_t a; link_key_t k; link_key_type_t t;
    if (gap_link_key_iterator_init(&it)) {
        while (gap_link_key_iterator_get_next(&it, a, k, &t)) {
            evento("vinculado %s", bd_addr_to_str(a));
            if (!modo_control) printf("Vinculado: %s\n", bd_addr_to_str(a));
        }
        gap_link_key_iterator_done(&it);
    }
    evento("fin_vinculados");
}

// ---------- codificadores ----------
static int abrir_aac(void) {
    if (codificador) aacEncClose(&codificador);
    if (aacEncOpen(&codificador, 0, conexion.canales) != AACENC_OK) return 0;
    uint32_t pico = (uint32_t)((uint64_t)tope_payload * 8 * conexion.frecuencia / CUADROS_AAC);
    uint32_t br = conexion.bitrate < pico ? conexion.bitrate : pico;
    struct { AACENC_PARAM p; UINT v; } params[] = {
        {AACENC_AOT, AOT_AAC_LC},
        {AACENC_AUDIOMUXVER, 2},
        {AACENC_SIGNALING_MODE, 1},
        {AACENC_SAMPLERATE, conexion.frecuencia},
        {AACENC_BITRATE, br},
        {AACENC_PEAK_BITRATE, pico},
        {AACENC_CHANNELMODE, conexion.canales == 1 ? MODE_1 : MODE_2},
        {AACENC_TRANSMUX, TT_MP4_LATM_MCP1},
        {AACENC_HEADER_PERIOD, 1},
        {AACENC_BITRATEMODE, 0},
        {AACENC_AFTERBURNER, 1},
    };
    for (unsigned i = 0; i < sizeof(params) / sizeof(params[0]); i++) {
        if (aacEncoder_SetParam(codificador, params[i].p, params[i].v) != AACENC_OK) {
            printf("AAC: no acepta el parámetro 0x%x = %u\n", params[i].p, params[i].v);
            return 0;
        }
    }
    if (aacEncEncode(codificador, NULL, NULL, NULL, NULL) != AACENC_OK) return 0;
    cuadros_por_bloque = CUADROS_AAC;
    printf("AAC: %u Hz, %u canales, %u bit/s (tope por paquete %d bytes -> %u bit/s)\n",
           conexion.frecuencia, conexion.canales, br, tope_payload, pico);
    return 1;
}

static int codificar_aac(const int16_t *pcm, uint8_t *salida, int tam_salida) {
    void *in_ptr = (void *)pcm, *out_ptr = salida;
    INT in_id = IN_AUDIO_DATA, out_id = OUT_BITSTREAM_DATA;
    INT in_tam = CUADROS_AAC * 2 * conexion.canales, in_elem = 2, out_tam = tam_salida, out_elem = 1;
    AACENC_BufDesc in = {1, &in_ptr, &in_id, &in_tam, &in_elem};
    AACENC_BufDesc out = {1, &out_ptr, &out_id, &out_tam, &out_elem};
    AACENC_InArgs ia = {CUADROS_AAC * conexion.canales, 0};
    AACENC_OutArgs oa;
    memset(&oa, 0, sizeof(oa));
    if (aacEncEncode(codificador, &in, &out, &ia, &oa) != AACENC_OK) return -1;
    return oa.numOutBytes;
}

// ---------- envío ----------
static uint64_t cuadros_que_deberian_ir(void) {
    LARGE_INTEGER ahora;
    QueryPerformanceCounter(&ahora);
    return (uint64_t)((double)(ahora.QuadPart - inicio_reloj.QuadPart) / frecuencia_reloj.QuadPart * conexion.frecuencia);
}

static void encolar(const uint8_t *datos, int largo, uint32_t marca) {
    if (cola_cant == COLA) {                 // Bluetooth atrasado: tirar el más viejo
        cola_ini = (cola_ini + 1) % COLA; cola_cant--; descartados++;
    }
    int pos = (cola_ini + cola_cant) % COLA;
    memcpy(cola[pos].datos, datos, largo);
    cola[pos].largo = (uint16_t)largo;
    cola[pos].marca = marca;
    cola_cant++;
}

static void producir(btstack_timer_source_t *ts) {
    if (!conexion.transmitiendo) return;
    static int16_t pcm[CUADROS_AAC * 2], mono[CUADROS_AAC];
    while (cuadros_enviados + cuadros_por_bloque <= cuadros_que_deberian_ir()) {
        int reales = captura_sacar(pcm, cuadros_por_bloque);
        if (reales < cuadros_por_bloque) silencios++;
        const int16_t *entrada = pcm;
        if (conexion.canales == 1) {
            for (int i = 0; i < cuadros_por_bloque; i++) mono[i] = (int16_t)((pcm[2 * i] + pcm[2 * i + 1]) / 2);
            entrada = mono;
        }
        cuadros_enviados += cuadros_por_bloque;
        if (conexion.codec == CODEC_AAC) {
            uint8_t buf[TAM_PAQUETE];
            int n = codificar_aac(entrada, buf, sizeof(buf));
            if (n > 0) encolar(buf, n, marca_rtp);
            marca_rtp += CUADROS_AAC;
        } else {
            // SBC: varios cuadros por paquete, con un byte de cabecera que dice cuántos van
            if (sbc_cuadros == 0) sbc_marca = marca_rtp;
            sbc->encode_signed_16(&sbc_estado, entrada, sbc_paquete + 1 + sbc_bytes);
            sbc_bytes += sbc_largo_cuadro;
            sbc_cuadros++;
            marca_rtp += cuadros_por_bloque;
            if (1 + sbc_bytes + sbc_largo_cuadro > tope_payload || sbc_cuadros == 15) {
                sbc_paquete[0] = (uint8_t)sbc_cuadros;
                encolar(sbc_paquete, 1 + sbc_bytes, sbc_marca);
                sbc_bytes = sbc_cuadros = 0;
            }
        }
    }
    if (cola_cant) a2dp_source_stream_endpoint_request_can_send_now(conexion.a2dp_cid, conexion.local_seid);
    btstack_run_loop_set_timer(ts, 5);
    btstack_run_loop_add_timer(ts);
}

static void enviar_uno(void) {
    if (!cola_cant || !conexion.transmitiendo) return;
    a2dp_source_stream_send_media_payload_rtp(conexion.a2dp_cid, conexion.local_seid, 0,
                                              cola[cola_ini].marca, cola[cola_ini].datos, cola[cola_ini].largo);
    cola_ini = (cola_ini + 1) % COLA;
    cola_cant--;
    paquetes++;
    if (paquetes % 2000 == 0)
        printf("Enviados %u paquetes (descartados %u, con silencio de relleno %u, en búfer %d cuadros)\n",
               paquetes, descartados, silencios, captura_disponibles());
    if (cola_cant) a2dp_source_stream_endpoint_request_can_send_now(conexion.a2dp_cid, conexion.local_seid);
}

static void empezar_transmision(void) {
    if (conexion.transmitiendo) return;
    tope_payload = a2dp_max_media_payload_size(conexion.a2dp_cid, conexion.local_seid);
    if (tope_payload <= 0 || tope_payload > TAM_PAQUETE) tope_payload = TAM_PAQUETE;
    captura_fijar_frecuencia(conexion.frecuencia);
    if (conexion.codec == CODEC_AAC) {
        if (!abrir_aac()) { printf("AAC: no se pudo preparar el codificador\n"); return; }
    } else if (conexion.codec == CODEC_SBC) {
        sbc_bytes = sbc_cuadros = 0;     // el codificador SBC ya quedó listo al acordar la configuración
    } else {
        return;
    }
    cola_ini = cola_cant = 0;
    cuadros_enviados = 0;
    QueryPerformanceCounter(&inicio_reloj);
    conexion.transmitiendo = 1;
    hci_dump_enable_packet_log(false);    // el audio llenaría el registro
    if (usar_cable) captura_silenciar_parlantes(1);
    btstack_run_loop_set_timer_handler(&temporizador, producir);
    btstack_run_loop_set_timer(&temporizador, 5);
    btstack_run_loop_add_timer(&temporizador);
    printf("Sonando por los auriculares en %s.\n", conexion.codec == CODEC_AAC ? "AAC" : "SBC");
    evento("sonando");
}

static void parar_transmision(void) {
    if (!conexion.transmitiendo) return;
    conexion.transmitiendo = 0;
    btstack_run_loop_remove_timer(&temporizador);
    if (usar_cable) captura_silenciar_parlantes(0);
    hci_dump_enable_packet_log(true);
}

// ---------- conexión ----------
static void conectar(btstack_timer_source_t *ts);

static void reintentar_en(uint32_t ms) {
    btstack_run_loop_remove_timer(&reintento);
    btstack_run_loop_set_timer_handler(&reintento, conectar);
    btstack_run_loop_set_timer(&reintento, ms);
    btstack_run_loop_add_timer(&reintento);
}

static void conectar(btstack_timer_source_t *ts) {
    (void)ts;
    if (!bluetooth_listo || apagando || !hay_objetivo || !quiero_conectado || conexion.a2dp_cid) return;
    if (buscando) { reintentar_en(2000); return; }          // primero que termine la búsqueda
    if (!tengo_clave(objetivo)) {
        if (importar_clave_de_windows(objetivo)) printf("Copié la vinculación que tenía Windows con %s.\n", bd_addr_to_str(objetivo));
        else printf("No hay vinculación con %s: si es la primera vez, poné los auriculares en modo de vinculación.\n", bd_addr_to_str(objetivo));
    }
    printf("Conectando con %s...\n", bd_addr_to_str(objetivo));
    evento("conectando %s", bd_addr_to_str(objetivo));
    memset(&conexion, 0, sizeof(conexion));
    bd_addr_copy(conexion.direccion, objetivo);
    uint8_t st = a2dp_source_establish_stream(objetivo, &conexion.a2dp_cid);
    if (st != ERROR_CODE_SUCCESS) {
        printf("No se pudo iniciar la conexión (0x%02x)\n", st);
        conexion.a2dp_cid = 0;
        reintentar_en(5000);
    }
}

static void pedir_conexion(bd_addr_t a) {
    bd_addr_copy(objetivo, a);
    hay_objetivo = 1;
    quiero_conectado = 1;
    if (conexion.a2dp_cid) {
        if (bd_addr_cmp(conexion.direccion, a) == 0) return;     // ya es este
        a2dp_source_disconnect(conexion.a2dp_cid);              // al soltar el otro se conecta a este
        return;
    }
    reintentar_en(100);
}

static void pedir_desconexion(void) {
    quiero_conectado = 0;
    btstack_run_loop_remove_timer(&reintento);
    if (conexion.a2dp_cid) a2dp_source_disconnect(conexion.a2dp_cid);
}

static void elegir_codec(uint16_t cid) {
    if (conexion.remoto_tiene_aac && !solo_sbc) {
        avdtp_configuration_mpeg_aac_t c;
        memset(&c, 0, sizeof(c));
        c.object_type = AVDTP_AAC_MPEG2_LC;
        c.sampling_frequency = (conexion.remoto_frecuencias & 0x08) ? 48000 : 44100;  // 48000 = mezcla de Windows
        c.channels = (conexion.remoto_canales & 0x04) ? 2 : 1;
        uint32_t br = bitrate_pedido;
        if (conexion.remoto_bitrate && conexion.remoto_bitrate < br) br = conexion.remoto_bitrate;
        c.bit_rate = br;
        c.vbr = 0;
        printf("Pido AAC: %u Hz, %u canales, %u bit/s\n", c.sampling_frequency, c.channels, c.bit_rate);
        uint8_t st = a2dp_source_set_config_mpeg_aac(cid, seid_aac, conexion.remoto_aac_seid, &c);
        if (st != ERROR_CODE_SUCCESS) printf("No se pudo pedir AAC (0x%02x)\n", st);
        return;
    }
    if (conexion.remoto_tiene_sbc) {
        avdtp_configuration_sbc_t c;
        memset(&c, 0, sizeof(c));
        c.sampling_frequency = (conexion.sbc_frecuencias & AVDTP_SBC_48000) ? 48000 : 44100;
        if (conexion.sbc_modos & AVDTP_SBC_JOINT_STEREO) c.channel_mode = AVDTP_CHANNEL_MODE_JOINT_STEREO;
        else if (conexion.sbc_modos & AVDTP_SBC_STEREO) c.channel_mode = AVDTP_CHANNEL_MODE_STEREO;
        else if (conexion.sbc_modos & AVDTP_SBC_DUAL_CHANNEL) c.channel_mode = AVDTP_CHANNEL_MODE_DUAL_CHANNEL;
        else c.channel_mode = AVDTP_CHANNEL_MODE_MONO;
        c.block_length = (conexion.sbc_bloques & AVDTP_SBC_BLOCK_LENGTH_16) ? AVDTP_SBC_BLOCK_LENGTH_16 :
                         (conexion.sbc_bloques & AVDTP_SBC_BLOCK_LENGTH_12) ? AVDTP_SBC_BLOCK_LENGTH_12 :
                         (conexion.sbc_bloques & AVDTP_SBC_BLOCK_LENGTH_8) ? AVDTP_SBC_BLOCK_LENGTH_8 : AVDTP_SBC_BLOCK_LENGTH_4;
        c.subbands = (conexion.sbc_subbandas & AVDTP_SBC_SUBBANDS_8) ? AVDTP_SBC_SUBBANDS_8 : AVDTP_SBC_SUBBANDS_4;
        c.allocation_method = (conexion.sbc_asignacion & AVDTP_SBC_ALLOCATION_METHOD_LOUDNESS) ?
                              AVDTP_SBC_ALLOCATION_METHOD_LOUDNESS : AVDTP_SBC_ALLOCATION_METHOD_SNR;
        c.max_bitpool_value = conexion.sbc_bitpool_max < 53 ? conexion.sbc_bitpool_max : 53;
        c.min_bitpool_value = conexion.sbc_bitpool_min < 2 ? 2 : conexion.sbc_bitpool_min;
        if (c.min_bitpool_value > c.max_bitpool_value) c.min_bitpool_value = c.max_bitpool_value;
        printf("Pido SBC: %u Hz, bitpool %u\n", c.sampling_frequency, c.max_bitpool_value);
        uint8_t st = a2dp_source_set_config_sbc(cid, seid_sbc, conexion.remoto_sbc_seid, &c);
        if (st != ERROR_CODE_SUCCESS) printf("No se pudo pedir SBC (0x%02x)\n", st);
        return;
    }
    printf("\nEstos auriculares no ofrecen ni AAC ni SBC; desconecto.\n");
    evento("aviso Los auriculares no aceptan AAC ni SBC");
    quiero_conectado = 0;
    a2dp_source_disconnect(cid);
}

static void manejar_a2dp(uint8_t tipo, uint16_t canal, uint8_t *p, uint16_t tam) {
    (void)canal; (void)tam;
    if (tipo != HCI_EVENT_PACKET || hci_event_packet_get_type(p) != HCI_EVENT_A2DP_META) return;
    uint8_t st;
    switch (hci_event_a2dp_meta_get_subevent_code(p)) {
    case A2DP_SUBEVENT_SIGNALING_CONNECTION_ESTABLISHED: {
        bd_addr_t a;
        a2dp_subevent_signaling_connection_established_get_bd_addr(p, a);
        st = a2dp_subevent_signaling_connection_established_get_status(p);
        if (st != ERROR_CODE_SUCCESS) {
            printf("No conectó con %s (0x%02x). ¿Prendidos y fuera del estuche? Reintento en 5 s.\n", bd_addr_to_str(a), st);
            evento("no_conecta %s %02x", bd_addr_to_str(a), st);
            if (st == ERROR_CODE_AUTHENTICATION_FAILURE || st == ERROR_CODE_PIN_OR_KEY_MISSING) {
                // la clave guardada ya no sirve (por ejemplo, se vincularon con otro equipo): se vuelve a vincular
                gap_drop_link_key_for_bd_addr(a);
                printf("La vinculación guardada no sirve más; la próxima vez se vincula de nuevo.\n");
            }
            conexion.a2dp_cid = 0;
            if (quiero_conectado) reintentar_en(5000);
            break;
        }
        conexion.a2dp_cid = a2dp_subevent_signaling_connection_established_get_a2dp_cid(p);
        bd_addr_copy(conexion.direccion, a);
        printf("Conectado a %s; preguntando qué códecs aceptan...\n", bd_addr_to_str(a));
        evento("conectado %s", bd_addr_to_str(a));
        break;
    }
    case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CAPABILITY:
        conexion.remoto_tiene_sbc = 1;
        conexion.remoto_sbc_seid = a2dp_subevent_signaling_media_codec_sbc_capability_get_remote_seid(p);
        conexion.sbc_frecuencias = a2dp_subevent_signaling_media_codec_sbc_capability_get_sampling_frequency_bitmap(p);
        conexion.sbc_modos = a2dp_subevent_signaling_media_codec_sbc_capability_get_channel_mode_bitmap(p);
        conexion.sbc_bloques = a2dp_subevent_signaling_media_codec_sbc_capability_get_block_length_bitmap(p);
        conexion.sbc_subbandas = a2dp_subevent_signaling_media_codec_sbc_capability_get_subbands_bitmap(p);
        conexion.sbc_asignacion = a2dp_subevent_signaling_media_codec_sbc_capability_get_allocation_method_bitmap(p);
        conexion.sbc_bitpool_min = a2dp_subevent_signaling_media_codec_sbc_capability_get_min_bitpool_value(p);
        conexion.sbc_bitpool_max = a2dp_subevent_signaling_media_codec_sbc_capability_get_max_bitpool_value(p);
        printf("  ofrecen SBC (bitpool %u a %u)\n", conexion.sbc_bitpool_min, conexion.sbc_bitpool_max);
        break;
    case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_MPEG_AAC_CAPABILITY: {
        uint8_t objetos = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_object_type_bitmap(p);
        uint16_t frec = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_sampling_frequency_bitmap(p);
        conexion.remoto_aac_seid = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_remote_seid(p);
        conexion.remoto_frecuencias = (uint8_t)frec;
        conexion.remoto_canales = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_channels_bitmap(p);
        conexion.remoto_bitrate = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_bit_rate(p);
        conexion.remoto_vbr = a2dp_subevent_signaling_media_codec_mpeg_aac_capability_get_vbr(p);
        conexion.remoto_tiene_aac = (objetos & 0x40) != 0;   // MPEG-2 AAC LC
        printf("  ofrecen AAC (objetos 0x%02x, frecuencias 0x%03x, canales 0x%x, hasta %u bit/s, VBR %u)\n",
               objetos, frec, conexion.remoto_canales, conexion.remoto_bitrate, conexion.remoto_vbr);
        break;
    }
    case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_OTHER_CAPABILITY:
        printf("  ofrecen otro códec del fabricante\n");
        break;
    case A2DP_SUBEVENT_SIGNALING_CAPABILITIES_COMPLETE:
        elegir_codec(a2dp_subevent_signaling_capabilities_complete_get_a2dp_cid(p));
        break;
    case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_MPEG_AAC_CONFIGURATION:
        conexion.codec = CODEC_AAC;
        conexion.frecuencia = a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_sampling_frequency(p);
        conexion.canales = a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_num_channels(p);
        conexion.bitrate = a2dp_subevent_signaling_media_codec_mpeg_aac_configuration_get_bit_rate(p);
        if (!conexion.bitrate || conexion.bitrate > bitrate_pedido) conexion.bitrate = bitrate_pedido;
        printf("Acordado AAC: %u Hz, %u canales, %u bit/s\n", conexion.frecuencia, conexion.canales, conexion.bitrate);
        evento("codec AAC %u %u %u", conexion.frecuencia, conexion.canales, conexion.bitrate);
        break;
    case A2DP_SUBEVENT_SIGNALING_MEDIA_CODEC_SBC_CONFIGURATION: {
        conexion.codec = CODEC_SBC;
        conexion.frecuencia = a2dp_subevent_signaling_media_codec_sbc_configuration_get_sampling_frequency(p);
        conexion.canales = a2dp_subevent_signaling_media_codec_sbc_configuration_get_num_channels(p);
        uint8_t bloques = a2dp_subevent_signaling_media_codec_sbc_configuration_get_block_length(p);
        uint8_t subbandas = a2dp_subevent_signaling_media_codec_sbc_configuration_get_subbands(p);
        uint8_t asignacion = a2dp_subevent_signaling_media_codec_sbc_configuration_get_allocation_method(p);
        uint8_t bitpool = a2dp_subevent_signaling_media_codec_sbc_configuration_get_max_bitpool_value(p);
        btstack_sbc_channel_mode_t modo;
        switch ((avdtp_channel_mode_t)a2dp_subevent_signaling_media_codec_sbc_configuration_get_channel_mode(p)) {
        case AVDTP_CHANNEL_MODE_JOINT_STEREO: modo = SBC_CHANNEL_MODE_JOINT_STEREO; break;
        case AVDTP_CHANNEL_MODE_STEREO: modo = SBC_CHANNEL_MODE_STEREO; break;
        case AVDTP_CHANNEL_MODE_DUAL_CHANNEL: modo = SBC_CHANNEL_MODE_DUAL_CHANNEL; break;
        default: modo = SBC_CHANNEL_MODE_MONO; break;
        }
        sbc = btstack_sbc_encoder_bluedroid_init_instance(&sbc_estado);
        sbc->configure(&sbc_estado, SBC_MODE_STANDARD, bloques, subbandas,
                       (btstack_sbc_allocation_method_t)(asignacion - 1), (uint16_t)conexion.frecuencia, bitpool, modo);
        sbc_largo_cuadro = sbc->sbc_buffer_length(&sbc_estado);
        cuadros_por_bloque = sbc->num_audio_frames(&sbc_estado);
        if (conexion.canales > 2) conexion.canales = 2;
        printf("Acordado SBC: %u Hz, %u canales, bitpool %u, %u bloques x %u subbandas\n",
               conexion.frecuencia, conexion.canales, bitpool, bloques, subbandas);
        evento("codec SBC %u %u %u", conexion.frecuencia, conexion.canales, bitpool);
        break;
    }
    case A2DP_SUBEVENT_STREAM_ESTABLISHED:
        st = a2dp_subevent_stream_established_get_status(p);
        if (st != ERROR_CODE_SUCCESS) { printf("No se abrió el canal de audio (0x%02x)\n", st); break; }
        conexion.local_seid = a2dp_subevent_stream_established_get_local_seid(p);
        a2dp_source_start_stream(conexion.a2dp_cid, conexion.local_seid);
        break;
    case A2DP_SUBEVENT_STREAM_STARTED:
        empezar_transmision();
        break;
    case A2DP_SUBEVENT_STREAMING_CAN_SEND_MEDIA_PACKET_NOW:
        enviar_uno();
        break;
    case A2DP_SUBEVENT_STREAM_SUSPENDED:
        printf("Los auriculares pausaron el audio.\n");
        evento("pausado");
        parar_transmision();
        break;
    case A2DP_SUBEVENT_STREAM_RELEASED:
        parar_transmision();
        break;
    case A2DP_SUBEVENT_SIGNALING_CONNECTION_RELEASED:
        parar_transmision();
        printf("Se desconectaron los auriculares %s.\n", bd_addr_to_str(conexion.direccion));
        evento("desconectado %s", bd_addr_to_str(conexion.direccion));
        conexion.a2dp_cid = 0;
        if (quiero_conectado && !apagando) reintentar_en(bd_addr_cmp(conexion.direccion, objetivo) ? 300 : 5000);
        break;
    default:
        break;
    }
}

// ---------- búsqueda ----------
static void pedir_siguiente_nombre(void) {
    for (int i = 0; i < cant_encontrados; i++) {
        if (!encontrados[i].con_nombre) {
            encontrados[i].con_nombre = 1;           // se pide una sola vez
            pidiendo_nombre = i;
            gap_remote_name_request(encontrados[i].dir, encontrados[i].pscan, encontrados[i].reloj | 0x8000);
            return;
        }
    }
    pidiendo_nombre = -1;
    buscando = 0;
    printf("Búsqueda terminada (%d dispositivos).\n", cant_encontrados);
    evento("busqueda_fin");
}

static void empezar_busqueda(void) {
    if (!bluetooth_listo || buscando) return;
    cant_encontrados = 0;
    buscando = 1;
    printf("Buscando dispositivos Bluetooth cercanos (10 s)...\n");
    gap_inquiry_start(8);
}

static void resultado_busqueda(uint8_t *p) {
    bd_addr_t a;
    gap_event_inquiry_result_get_bd_addr(p, a);
    for (int i = 0; i < cant_encontrados; i++) if (bd_addr_cmp(encontrados[i].dir, a) == 0) return;
    if (cant_encontrados == MAX_ENCONTRADOS) return;
    int i = cant_encontrados++;
    bd_addr_copy(encontrados[i].dir, a);
    encontrados[i].pscan = gap_event_inquiry_result_get_page_scan_repetition_mode(p);
    encontrados[i].reloj = gap_event_inquiry_result_get_clock_offset(p);
    uint32_t clase = gap_event_inquiry_result_get_class_of_device(p);
    int rssi = gap_event_inquiry_result_get_rssi_available(p) ? (int8_t)gap_event_inquiry_result_get_rssi(p) : 0;
    char nombre[249] = "";
    if (gap_event_inquiry_result_get_name_available(p)) {
        int largo = gap_event_inquiry_result_get_name_len(p);
        if (largo > 248) largo = 248;
        memcpy(nombre, gap_event_inquiry_result_get_name(p), largo);
        nombre[largo] = 0;
        limpiar_nombre(nombre);
        encontrados[i].con_nombre = 1;
    }
    printf("Encontrado %s (clase 0x%06x) %s\n", bd_addr_to_str(a), (unsigned)clase, nombre);
    if (nombre[0]) evento("encontrado %s %06x %d %s", bd_addr_to_str(a), (unsigned)clase, rssi, nombre);
    else evento("encontrado %s %06x %d", bd_addr_to_str(a), (unsigned)clase, rssi);
}

// ---------- órdenes (modo control) ----------
static CRITICAL_SECTION cs_ordenes;
static char ordenes_cola[16][160];
static int ordenes_cant;

static DWORD WINAPI hilo_entrada(LPVOID nada) {
    (void)nada;
    char linea[160];
    while (fgets(linea, sizeof(linea), stdin)) {
        linea[strcspn(linea, "\r\n")] = 0;
        EnterCriticalSection(&cs_ordenes);
        if (ordenes_cant < 16) strcpy(ordenes_cola[ordenes_cant++], linea);
        LeaveCriticalSection(&cs_ordenes);
    }
    EnterCriticalSection(&cs_ordenes);              // la ventana se cerró: apagar
    if (ordenes_cant < 16) strcpy(ordenes_cola[ordenes_cant++], "salir");
    LeaveCriticalSection(&cs_ordenes);
    return 0;
}

static void ejecutar_orden(char *o) {
    bd_addr_t a;
    if (!strcmp(o, "buscar")) empezar_busqueda();
    else if (!strncmp(o, "conectar ", 9) && sscanf_bd_addr(o + 9, a)) pedir_conexion(a);
    else if (!strcmp(o, "desconectar")) pedir_desconexion();
    else if (!strncmp(o, "olvidar ", 8) && sscanf_bd_addr(o + 8, a)) {
        if (conexion.a2dp_cid && bd_addr_cmp(conexion.direccion, a) == 0) pedir_desconexion();
        if (hay_objetivo && bd_addr_cmp(objetivo, a) == 0) { hay_objetivo = 0; quiero_conectado = 0; }
        gap_drop_link_key_for_bd_addr(a);
        printf("Olvidé %s.\n", bd_addr_to_str(a));
        listar_vinculados();
    }
    else if (!strcmp(o, "vinculados")) listar_vinculados();
    else if (!strcmp(o, "salir")) ctrl_c();
    else if (o[0]) printf("Orden desconocida: %s\n", o);
}

static void revisar_ordenes(btstack_timer_source_t *ts) {
    char copia[16][160]; int n;
    EnterCriticalSection(&cs_ordenes);
    n = ordenes_cant;
    memcpy(copia, ordenes_cola, sizeof(copia));
    ordenes_cant = 0;
    LeaveCriticalSection(&cs_ordenes);
    for (int i = 0; i < n; i++) ejecutar_orden(copia[i]);
    btstack_run_loop_set_timer(ts, 50);
    btstack_run_loop_add_timer(ts);
}

// ---------- HCI ----------
static void manejar_hci(uint8_t tipo, uint16_t canal, uint8_t *p, uint16_t tam) {
    (void)canal; (void)tam;
    if (tipo != HCI_EVENT_PACKET) return;
    switch (hci_event_packet_get_type(p)) {
    case BTSTACK_EVENT_STATE:
        if (btstack_event_state_get_state(p) == HCI_STATE_WORKING) {
            gap_local_bd_addr(direccion_local);
            printf("Bluetooth listo en %s\n", bd_addr_to_str(direccion_local));
            snprintf(tlv_ruta, sizeof(tlv_ruta), "btstack_%s.tlv", bd_addr_to_str_with_delimiter(direccion_local, '-'));
            tlv = btstack_tlv_windows_init_instance(&tlv_contexto, tlv_ruta);
            btstack_tlv_set_instance(tlv, &tlv_contexto);
            hci_set_link_key_db(btstack_link_key_db_tlv_get_instance(tlv, &tlv_contexto));
            bluetooth_listo = 1;
            evento("listo %s", bd_addr_to_str(direccion_local));
            listar_vinculados();
            if (hay_objetivo && quiero_conectado) reintentar_en(500);
        } else if (btstack_event_state_get_state(p) == HCI_STATE_OFF && apagando) {
            btstack_tlv_windows_deinit(&tlv_contexto);
            if (!modo_control) btstack_stdin_reset();
            printf("Listo, emisor apagado.\n");
            exit(0);
        }
        break;
    case GAP_EVENT_INQUIRY_RESULT:
        resultado_busqueda(p);
        break;
    case GAP_EVENT_INQUIRY_COMPLETE:
        pedir_siguiente_nombre();
        break;
    case HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE:
        if (pidiendo_nombre >= 0) {
            bd_addr_t a;
            hci_event_remote_name_request_complete_get_bd_addr(p, a);
            if (hci_event_remote_name_request_complete_get_status(p) == 0) {
                char nombre[249];
                strncpy(nombre, hci_event_remote_name_request_complete_get_remote_name(p), 248);
                nombre[248] = 0;
                limpiar_nombre(nombre);
                printf("Nombre de %s: %s\n", bd_addr_to_str(a), nombre);
                evento("nombre %s %s", bd_addr_to_str(a), nombre);
            }
            pedir_siguiente_nombre();
        }
        break;
    case HCI_EVENT_PIN_CODE_REQUEST: {
        bd_addr_t a; hci_event_pin_code_request_get_bd_addr(p, a);
        gap_pin_code_response(a, "0000");
        break;
    }
    case HCI_EVENT_USER_CONFIRMATION_REQUEST: {
        bd_addr_t a; hci_event_user_confirmation_request_get_bd_addr(p, a);
        gap_ssp_confirmation_response(a);
        break;
    }
    default:
        break;
    }
}

// ---------- apagado ----------
// Si aparece el archivo parar.txt en la carpeta de datos, se apaga ordenadamente.
static void vigilar_parar(btstack_timer_source_t *ts) {
    FILE *f = fopen("parar.txt", "r");
    if (f) { fclose(f); remove("parar.txt"); ctrl_c(); return; }
    btstack_run_loop_set_timer(ts, 1000);
    btstack_run_loop_add_timer(ts);
}

static void al_salir(void) {
    if (usar_cable) captura_silenciar_parlantes(0);
}

// Si cierran la ventana con la X (o se apaga la PC), igual devolver el sonido a la notebook.
static BOOL WINAPI al_cerrar_consola(DWORD tipo) {
    if (tipo == CTRL_CLOSE_EVENT || tipo == CTRL_LOGOFF_EVENT || tipo == CTRL_SHUTDOWN_EVENT || tipo == CTRL_C_EVENT) {
        if (usar_cable) captura_silenciar_parlantes(0);
        if (tipo == CTRL_C_EVENT) ExitProcess(0);
    }
    return FALSE;
}

static void salir_ya(btstack_timer_source_t *ts) {
    (void)ts;
    printf("Listo, emisor apagado.\n");
    exit(0);
}

static void ctrl_c(void) {
    if (apagando) return;
    printf("\nApagando el emisor...\n");
    apagando = 1;
    parar_transmision();
    if (buscando) gap_inquiry_stop();
    if (conexion.a2dp_cid) a2dp_source_disconnect(conexion.a2dp_cid);
    hci_power_control(HCI_POWER_OFF);
    btstack_run_loop_set_timer_handler(&salida_forzada, salir_ya);   // por si el adaptador no contesta
    btstack_run_loop_set_timer(&salida_forzada, 3000);
    btstack_run_loop_add_timer(&salida_forzada);
}

int main(int argc, const char *argv[]) {
    setvbuf(stdout, NULL, _IONBF, 0);
    SetConsoleOutputCP(CP_UTF8);
    const char *dir = NULL, *datos = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--bitrate") && i + 1 < argc) bitrate_pedido = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--datos") && i + 1 < argc) datos = argv[++i];
        else if (!strcmp(argv[i], "--vid") && i + 1 < argc) usb_vid = (uint16_t)strtol(argv[++i], NULL, 16);
        else if (!strcmp(argv[i], "--pid") && i + 1 < argc) usb_pid = (uint16_t)strtol(argv[++i], NULL, 16);
        else if (!strcmp(argv[i], "--sin-cable") || !strcmp(argv[i], "--sin-silenciar")) usar_cable = 0;
        else if (!strcmp(argv[i], "--solo-sbc")) solo_sbc = 1;
        else if (!strcmp(argv[i], "--control")) modo_control = 1;
        else if (!strcmp(argv[i], "--registro")) con_registro = 1;
        else if (!strcmp(argv[i], "--version")) { printf("emisor %s\n", VERSION); return 0; }
        else if (!strcmp(argv[i], "--restaurar-salida")) {
            if (datos) SetCurrentDirectoryA(datos);
            int ok = captura_restaurar_salida();
            printf(ok ? "El sonido de Windows volvió a la notebook.\n" : "No pude cambiar la salida de sonido.\n");
            return ok ? 0 : 1;
        }
        else dir = argv[i];
    }
    char carpeta_programa[MAX_PATH];
    GetModuleFileNameA(NULL, carpeta_programa, sizeof(carpeta_programa));
    *strrchr(carpeta_programa, '\\') = 0;
    if (datos) {
        CreateDirectoryA(datos, NULL);
        if (!SetCurrentDirectoryA(datos)) { printf("No puedo usar la carpeta de datos %s\n", datos); return 1; }
    }
    if (dir) {
        if (!sscanf_bd_addr(dir, objetivo)) { printf("Dirección inválida: %s\n", dir); return 1; }
        hay_objetivo = quiero_conectado = 1;
    }
    if (bitrate_pedido > BITRATE_MAXIMO) bitrate_pedido = BITRATE_MAXIMO;
    QueryPerformanceFrequency(&frecuencia_reloj);
    atexit(al_salir);
    SetConsoleCtrlHandler(al_cerrar_consola, TRUE);

    printf("Emisor AAC %s por Bluetooth (adaptador USB %04x:%04x)\n", VERSION, usb_vid, usb_pid);
    if (usar_cable) captura_restaurar_si_quedo_cable();
    if (captura_iniciar() != 0) { printf("No se pudo iniciar la captura de sonido\n"); return 1; }
    preparar_firmware(carpeta_programa);

    btstack_memory_init();
    btstack_run_loop_init(btstack_run_loop_windows_get_instance());
    if (con_registro) {
        hci_dump_windows_fs_open("emisor.pklg", HCI_DUMP_PACKETLOGGER);
        hci_dump_init(hci_dump_windows_fs_get_instance());
    }

    hci_transport_usb_add_device(usb_vid, usb_pid);
    hci_init(hci_transport_usb_instance(), NULL);
    if (usb_vid == 0x0bda) {
        // chip Realtek: hay que cargarle el firmware
        btstack_chipset_realtek_set_product_id(usb_pid);
        btstack_chipset_realtek_set_firmware_folder_path("firmware");
        btstack_chipset_realtek_set_config_folder_path("firmware");
        hci_set_chipset(btstack_chipset_realtek_instance());
        hci_enable_custom_pre_init();
    }

    hci_registro.callback = &manejar_hci;
    hci_add_event_handler(&hci_registro);

    l2cap_init();
    a2dp_source_init();
    a2dp_source_register_packet_handler(&manejar_a2dp);
    avdtp_stream_endpoint_t *ep = a2dp_source_create_stream_endpoint(AVDTP_AUDIO, AVDTP_CODEC_MPEG_2_4_AAC,
        capacidades_aac, sizeof(capacidades_aac), configuracion_aac, sizeof(configuracion_aac));
    if (!ep) { printf("No se pudo crear el punto de audio AAC\n"); return 1; }
    avdtp_set_preferred_sampling_frequency(ep, 48000);
    seid_aac = avdtp_stream_endpoint_seid(ep);
    ep = a2dp_source_create_stream_endpoint(AVDTP_AUDIO, AVDTP_CODEC_SBC,
        capacidades_sbc, sizeof(capacidades_sbc), configuracion_sbc, sizeof(configuracion_sbc));
    if (!ep) { printf("No se pudo crear el punto de audio SBC\n"); return 1; }
    avdtp_set_preferred_sampling_frequency(ep, 48000);
    seid_sbc = avdtp_stream_endpoint_seid(ep);

    sdp_init();
    a2dp_source_create_sdp_record(sdp_a2dp, sdp_create_service_record_handle(), AVDTP_SOURCE_FEATURE_MASK_PLAYER, NULL, NULL);
    sdp_register_service(sdp_a2dp);

    gap_set_local_name("Emisor AAC");
    gap_set_class_of_device(0x200408);
    gap_discoverable_control(0);
    gap_connectable_control(1);
    gap_set_bondable_mode(1);
    gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
    gap_ssp_set_auto_accept(1);

    if (modo_control) {
        InitializeCriticalSection(&cs_ordenes);
        CloseHandle(CreateThread(NULL, 0, hilo_entrada, NULL, 0, NULL));
        btstack_run_loop_set_timer_handler(&ordenes, revisar_ordenes);
        btstack_run_loop_set_timer(&ordenes, 50);
        btstack_run_loop_add_timer(&ordenes);
    } else {
        btstack_stdin_windows_init();
        btstack_stdin_window_register_ctrl_c_callback(&ctrl_c);
    }

    remove("parar.txt");
    btstack_run_loop_set_timer_handler(&vigia, vigilar_parar);
    btstack_run_loop_set_timer(&vigia, 1000);
    btstack_run_loop_add_timer(&vigia);
    printf("Encendiendo el Bluetooth...\n");
    if (hci_power_control(HCI_POWER_ON) != 0) {
        printf("No encontré el adaptador Bluetooth %04x:%04x con el controlador WinUSB.\n", usb_vid, usb_pid);
        printf("Activá el modo AAC (cambia el controlador del Bluetooth) y volvé a probar.\n");
        evento("sin_adaptador");
        return 2;
    }
    btstack_run_loop_execute();
    return 0;
}
