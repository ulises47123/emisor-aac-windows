// Captura de todo el sonido de Windows con WASAPI en modo bucle (loopback).
// Un hilo propio lee la mezcla de la salida predeterminada, la pasa a 16 bits estéreo,
// la lleva a la frecuencia pedida (interpolación lineal) y la deja en un búfer circular.
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmreg.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include "captura.h"

#define CAPACIDAD (48000 * 2)          // 2 segundos de cuadros estéreo
#define RETRASO_MAXIMO_MS 250          // más que esto: se descarta lo viejo
#define RETRASO_OBJETIVO_MS 80

static CRITICAL_SECTION cs;
static int16_t anillo[CAPACIDAD * 2];
static int leer_pos, escribir_pos, guardados;
static volatile LONG frecuencia_salida = 48000;
static volatile LONG reiniciar_resampleo = 1;
static char nombre_salida[256] = "(desconocida)";

// Volumen: VB-CABLE no aplica su propio volumen a lo que se copia en bucle, así que el emisor
// lee el volumen (y el silencio) de "CABLE Input" y lo aplica él, con una rampa suave.
// En otras salidas (los parlantes) Windows ya lo aplica, y no se toca.
static float ganancia_objetivo = 1.0f, ganancia_actual = 1.0f;


static void guardar_cuadro(int16_t izq, int16_t der) {
    if (guardados == CAPACIDAD) {             // lleno: pisa lo más viejo
        leer_pos = (leer_pos + 1) % CAPACIDAD;
        guardados--;
    }
    anillo[escribir_pos * 2] = izq;
    anillo[escribir_pos * 2 + 1] = der;
    escribir_pos = (escribir_pos + 1) % CAPACIDAD;
    guardados++;
}

static int16_t a16(float v) {
    v *= ganancia_actual;
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    return (int16_t)(v * 32767.0f);
}

// Estado del remuestreo lineal
static double paso, posicion;
static float ultimo_i, ultimo_d;
static int hay_ultimo;

static void empujar(float i, float d) {
    // genera las muestras de salida entre el cuadro anterior y este
    if (!hay_ultimo) { ultimo_i = i; ultimo_d = d; hay_ultimo = 1; return; }
    while (posicion < 1.0) {
        float f = (float)posicion;
        ganancia_actual += (ganancia_objetivo - ganancia_actual) * 0.002f;   // ~10 ms para acomodarse
        guardar_cuadro(a16(ultimo_i + (i - ultimo_i) * f), a16(ultimo_d + (d - ultimo_d) * f));
        posicion += paso;
    }
    posicion -= 1.0;
    ultimo_i = i; ultimo_d = d;
}

static void nombre_de(IMMDevice *dev) {
    IPropertyStore *ps = NULL;
    if (IMMDevice_OpenPropertyStore(dev, STGM_READ, &ps) == S_OK) {
        PROPVARIANT v; PropVariantInit(&v);
        if (IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &v) == S_OK && v.vt == VT_LPWSTR)
            WideCharToMultiByte(CP_UTF8, 0, v.pwszVal, -1, nombre_salida, sizeof(nombre_salida), NULL, NULL);
        PropVariantClear(&v);
        IPropertyStore_Release(ps);
    }
}

static float leer_ganancia(IAudioEndpointVolume *vol) {
    BOOL mudo = FALSE; float db = 0;
    if (IAudioEndpointVolume_GetMute(vol, &mudo) == S_OK && mudo) return 0.0f;
    if (IAudioEndpointVolume_GetMasterVolumeLevel(vol, &db) != S_OK) return 1.0f;
    return (float)pow(10.0, db / 20.0);
}

static DWORD WINAPI hilo_captura(LPVOID nada) {
    (void)nada;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = NULL;
    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
    for (;;) {
        IMMDevice *dev = NULL; IAudioClient *cli = NULL; IAudioCaptureClient *cap = NULL; WAVEFORMATEX *wf = NULL;
        LPWSTR id_actual = NULL;
        if (IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev) != S_OK) { Sleep(1000); continue; }
        IMMDevice_GetId(dev, &id_actual);
        nombre_de(dev);
        if (IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&cli) != S_OK ||
            IAudioClient_GetMixFormat(cli, &wf) != S_OK ||
            IAudioClient_Initialize(cli, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 200000, 0, wf, NULL) != S_OK ||
            IAudioClient_GetService(cli, &IID_IAudioCaptureClient, (void **)&cap) != S_OK) {
            fprintf(stderr, "Captura: no se pudo abrir la salida, reintento en 1 s\n");
            goto limpiar;
        }
        int es_float = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
            (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
             ((WAVEFORMATEXTENSIBLE *)wf)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT);  // subtipo float
        int bits = wf->wBitsPerSample, canales = wf->nChannels;
        printf("Captura: \"%s\" a %lu Hz, %d canales, %d bits%s\n", nombre_salida,
               (unsigned long)wf->nSamplesPerSec, canales, bits, es_float ? " (float)" : "");
        IAudioEndpointVolume *vol = NULL;
        if (strstr(nombre_salida, "CABLE") &&
            IMMDevice_Activate(dev, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&vol) == S_OK) {
            ganancia_objetivo = ganancia_actual = leer_ganancia(vol);
            printf("Volumen: lo aplica el emisor (ahora %.0f%%)\n", ganancia_objetivo * 100);
        } else {
            ganancia_objetivo = ganancia_actual = 1.0f;
        }
        IAudioClient_Start(cli);
        DWORD revisar = GetTickCount() + 2000, revisar_volumen = 0;
        for (;;) {
            if (InterlockedExchange(&reiniciar_resampleo, 0)) {
                EnterCriticalSection(&cs);
                paso = (double)wf->nSamplesPerSec / (double)frecuencia_salida;
                posicion = 0; hay_ultimo = 0;
                leer_pos = escribir_pos = guardados = 0;
                LeaveCriticalSection(&cs);
            }
            if (vol && GetTickCount() >= revisar_volumen) {
                revisar_volumen = GetTickCount() + 50;
                ganancia_objetivo = leer_ganancia(vol);
            }
            UINT32 n = 0; BYTE *datos; DWORD banderas;
            HRESULT hr = IAudioCaptureClient_GetNextPacketSize(cap, &n);
            if (hr != S_OK) break;                      // salida perdida: volver a abrir
            while (n) {
                if (IAudioCaptureClient_GetBuffer(cap, &datos, &n, &banderas, NULL, NULL) != S_OK) break;
                EnterCriticalSection(&cs);
                for (UINT32 k = 0; k < n; k++) {
                    float i = 0, d = 0;
                    if (!(banderas & AUDCLNT_BUFFERFLAGS_SILENT)) {
                        BYTE *c = datos + (size_t)k * wf->nBlockAlign;
                        if (es_float) { i = ((float *)c)[0]; d = canales > 1 ? ((float *)c)[1] : i; }
                        else if (bits == 16) { i = ((int16_t *)c)[0] / 32768.0f; d = canales > 1 ? ((int16_t *)c)[1] / 32768.0f : i; }
                        else if (bits == 32) { i = ((int32_t *)c)[0] / 2147483648.0f; d = canales > 1 ? ((int32_t *)c)[1] / 2147483648.0f : i; }
                        else if (bits == 24) {
                            int32_t a = (c[0] << 8 | c[1] << 16 | c[2] << 24), b = a;
                            if (canales > 1) b = (c[3] << 8 | c[4] << 16 | c[5] << 24);
                            i = a / 2147483648.0f; d = b / 2147483648.0f;
                        }
                    }
                    empujar(i, d);
                }
                LeaveCriticalSection(&cs);
                IAudioCaptureClient_ReleaseBuffer(cap, n);
                if (IAudioCaptureClient_GetNextPacketSize(cap, &n) != S_OK) { n = 0; break; }
            }
            if (GetTickCount() > revisar) {             // ¿cambió la salida predeterminada?
                revisar = GetTickCount() + 2000;
                IMMDevice *otro = NULL; LPWSTR id_otro = NULL; int cambio = 0;
                if (IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &otro) == S_OK) {
                    IMMDevice_GetId(otro, &id_otro);
                    cambio = id_otro && id_actual && wcscmp(id_otro, id_actual) != 0;
                    CoTaskMemFree(id_otro); IMMDevice_Release(otro);
                }
                if (cambio) { printf("Captura: cambió la salida de Windows, la vuelvo a abrir\n"); break; }
            }
            Sleep(5);
        }
        IAudioClient_Stop(cli);
        if (vol) IAudioEndpointVolume_Release(vol);
        InterlockedExchange(&reiniciar_resampleo, 1);
    limpiar:
        if (cap) IAudioCaptureClient_Release(cap);
        if (cli) IAudioClient_Release(cli);
        if (wf) CoTaskMemFree(wf);
        if (id_actual) CoTaskMemFree(id_actual);
        if (dev) IMMDevice_Release(dev);
        Sleep(1000);
    }
    return 0;
}

int captura_iniciar(void) {
    InitializeCriticalSection(&cs);
    HANDLE h = CreateThread(NULL, 0, hilo_captura, NULL, 0, NULL);
    if (!h) return -1;
    SetThreadPriority(h, THREAD_PRIORITY_TIME_CRITICAL);
    CloseHandle(h);
    return 0;
}

void captura_fijar_frecuencia(uint32_t hz) {
    InterlockedExchange(&frecuencia_salida, (LONG)hz);
    InterlockedExchange(&reiniciar_resampleo, 1);
}

int captura_disponibles(void) {
    EnterCriticalSection(&cs);
    int n = guardados;
    LeaveCriticalSection(&cs);
    return n;
}

int captura_sacar(int16_t *destino, int cuadros) {
    EnterCriticalSection(&cs);
    int maximo = (int)(frecuencia_salida * RETRASO_MAXIMO_MS / 1000);
    if (guardados > maximo) {                   // demasiado retraso: tirar lo viejo
        int tirar = guardados - (int)(frecuencia_salida * RETRASO_OBJETIVO_MS / 1000);
        leer_pos = (leer_pos + tirar) % CAPACIDAD;
        guardados -= tirar;
    }
    int reales = guardados < cuadros ? guardados : cuadros;
    for (int k = 0; k < reales; k++) {
        destino[k * 2] = anillo[leer_pos * 2];
        destino[k * 2 + 1] = anillo[leer_pos * 2 + 1];
        leer_pos = (leer_pos + 1) % CAPACIDAD;
    }
    guardados -= reales;
    LeaveCriticalSection(&cs);
    if (reales < cuadros) memset(destino + reales * 2, 0, (size_t)(cuadros - reales) * 4);
    return reales;
}

// ---------- salida virtual (VB-CABLE) ----------
// Mientras suena por los auriculares, Windows manda el sonido a "CABLE Input" (VB-CABLE), que no
// suena en la notebook; el emisor lo copia de ahí. Al terminar vuelve la salida que estaba antes.
// Silenciar los parlantes no sirve: en esta PC el silencio también apaga lo que copia el emisor.
//
// IPolicyConfig no está documentada, pero es la que usa el panel de Sonido de Windows (Vista a 11).
typedef struct IPolicyConfig IPolicyConfig;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IPolicyConfig *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(IPolicyConfig *);
    ULONG (STDMETHODCALLTYPE *Release)(IPolicyConfig *);
    void *GetMixFormat, *GetDeviceFormat, *ResetDeviceFormat, *SetDeviceFormat,
         *GetProcessingPeriod, *SetProcessingPeriod, *GetShareMode, *SetShareMode,
         *GetPropertyValue, *SetPropertyValue;
    HRESULT (STDMETHODCALLTYPE *SetDefaultEndpoint)(IPolicyConfig *, LPCWSTR, ERole);
} IPolicyConfigVtbl;
struct IPolicyConfig { const IPolicyConfigVtbl *lpVtbl; };
static const GUID CLSID_PolicyConfigClient = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
static const GUID IID_IPolicyConfig = {0xf8679f50, 0x850a, 0x41cf, {0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8}};

#define ARCHIVO_SALIDA_ANTERIOR "salida_anterior.txt"
static WCHAR salida_anterior[512];

static int poner_predeterminada(LPCWSTR id) {
    IPolicyConfig *pc = NULL;
    if (CoCreateInstance(&CLSID_PolicyConfigClient, NULL, CLSCTX_ALL, &IID_IPolicyConfig, (void **)&pc) != S_OK) return 0;
    int ok = 1;
    for (int rol = eConsole; rol <= eCommunications; rol++)
        if (pc->lpVtbl->SetDefaultEndpoint(pc, id, (ERole)rol) != S_OK) ok = 0;
    pc->lpVtbl->Release(pc);
    return ok;
}

// Busca una salida activa cuyo nombre contenga 'parte'. Devuelve su id (liberar con CoTaskMemFree) o NULL.
static LPWSTR buscar_salida(IMMDeviceEnumerator *en, const WCHAR *parte) {
    IMMDeviceCollection *col = NULL; LPWSTR encontrado = NULL; UINT n = 0;
    if (IMMDeviceEnumerator_EnumAudioEndpoints(en, eRender, DEVICE_STATE_ACTIVE, &col) != S_OK) return NULL;
    IMMDeviceCollection_GetCount(col, &n);
    for (UINT i = 0; i < n && !encontrado; i++) {
        IMMDevice *dev = NULL; IPropertyStore *ps = NULL;
        if (IMMDeviceCollection_Item(col, i, &dev) != S_OK) continue;
        if (IMMDevice_OpenPropertyStore(dev, STGM_READ, &ps) == S_OK) {
            PROPVARIANT v; PropVariantInit(&v);
            if (IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &v) == S_OK && v.vt == VT_LPWSTR && wcsstr(v.pwszVal, parte))
                IMMDevice_GetId(dev, &encontrado);
            PropVariantClear(&v);
            IPropertyStore_Release(ps);
        }
        IMMDevice_Release(dev);
    }
    IMMDeviceCollection_Release(col);
    return encontrado;
}

static void guardar_salida_anterior(void) {
    FILE *f = fopen(ARCHIVO_SALIDA_ANTERIOR, "wb");
    if (f) { fwrite(salida_anterior, sizeof(WCHAR), wcslen(salida_anterior), f); fclose(f); }
}

static int leer_salida_anterior(void) {
    FILE *f = fopen(ARCHIVO_SALIDA_ANTERIOR, "rb");
    if (!f) return 0;
    size_t n = fread(salida_anterior, sizeof(WCHAR), 511, f);
    fclose(f);
    salida_anterior[n] = 0;
    return n > 0;
}

static CRITICAL_SECTION cs_salida;
static int cs_salida_lista;
static int usando_cable;

// 1: pasar el sonido de Windows a VB-CABLE. 0: devolverlo a la salida de antes.
void captura_silenciar_parlantes(int silenciar) {
    if (!cs_salida_lista) { InitializeCriticalSection(&cs_salida); cs_salida_lista = 1; }
    EnterCriticalSection(&cs_salida);
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = NULL;
    if (CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en) != S_OK) {
        LeaveCriticalSection(&cs_salida);
        return;
    }
    if (silenciar && !usando_cable) {
        LPWSTR cable = buscar_salida(en, L"CABLE Input");
        if (!cable) {
            printf("Salida: no encontré VB-CABLE (\"CABLE Input\"); la notebook va a sonar también.\n");
        } else {
            IMMDevice *dev = NULL; LPWSTR actual = NULL;
            if (IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev) == S_OK) {
                IMMDevice_GetId(dev, &actual);
                IMMDevice_Release(dev);
            }
            if (actual && wcscmp(actual, cable) != 0) {      // si ya era el cable (quedó de antes) no pisar
                wcsncpy(salida_anterior, actual, 511);
                guardar_salida_anterior();
            }
            if (poner_predeterminada(cable)) {
                usando_cable = 1;
                printf("Salida: el sonido de Windows va a VB-CABLE; la notebook queda callada.\n");
            } else {
                printf("Salida: Windows no dejó cambiar la salida a VB-CABLE.\n");
            }
            if (actual) CoTaskMemFree(actual);
            CoTaskMemFree(cable);
        }
    } else if (!silenciar && usando_cable) {
        if (salida_anterior[0] || leer_salida_anterior()) {
            if (poner_predeterminada(salida_anterior)) printf("Salida: el sonido vuelve a la notebook.\n");
        }
        usando_cable = 0;
    }
    IMMDeviceEnumerator_Release(en);
    LeaveCriticalSection(&cs_salida);
}

// Para "emisor.exe --restaurar-salida": deja la salida de Windows como estaba antes del emisor,
// aunque el emisor se haya cerrado mal. Si no hay nada guardado, elige una salida que no sea VB-CABLE.
int captura_restaurar_salida(void) {
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (leer_salida_anterior() && poner_predeterminada(salida_anterior)) {
        remove(ARCHIVO_SALIDA_ANTERIOR);
        return 1;
    }
    IMMDeviceEnumerator *en = NULL; int ok = 0;
    if (CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en) != S_OK) return 0;
    LPWSTR parlantes = buscar_salida(en, L"Altavoces");
    if (!parlantes) parlantes = buscar_salida(en, L"Speakers");
    if (parlantes) { ok = poner_predeterminada(parlantes); CoTaskMemFree(parlantes); }
    IMMDeviceEnumerator_Release(en);
    return ok;
}

// Al arrancar: si la salida de Windows quedó en VB-CABLE (el emisor se cerró mal la vez anterior),
// la devuelve a la notebook para no dejarla muda.
void captura_restaurar_si_quedo_cable(void) {
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL;
    if (CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en) != S_OK) return;
    if (IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev) == S_OK) {
        nombre_de(dev);
        IMMDevice_Release(dev);
        if (strstr(nombre_salida, "CABLE") && captura_restaurar_salida())
            printf("Salida: había quedado en VB-CABLE; la devolví a la notebook.\n");
    }
    IMMDeviceEnumerator_Release(en);
}

const char *captura_nombre_salida(void) { return nombre_salida; }
