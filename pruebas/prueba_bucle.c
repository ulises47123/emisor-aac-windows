// Prueba: ¿la captura en bucle (loopback) de WASAPI recibe sonido cuando la salida está silenciada?
// Reproduce un tono muy bajo en la salida predeterminada y lo captura en bucle,
// primero con la salida normal y después silenciada. Restaura el silencio original al terminar.
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <math.h>
#include <stdio.h>

static double medir(IMMDevice *dev, IAudioEndpointVolume *vol, BOOL silenciar) {
    IAudioEndpointVolume_SetMute(vol, silenciar, NULL);
    IAudioClient *rc = NULL, *cc = NULL;
    IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&rc);
    IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&cc);
    WAVEFORMATEX *wf = NULL;
    IAudioClient_GetMixFormat(rc, &wf);
    IAudioClient_Initialize(rc, AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, wf, NULL);
    IAudioClient_Initialize(cc, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, wf, NULL);
    IAudioRenderClient *r = NULL; IAudioCaptureClient *c = NULL;
    IAudioClient_GetService(rc, &IID_IAudioRenderClient, (void **)&r);
    IAudioClient_GetService(cc, &IID_IAudioCaptureClient, (void **)&c);
    UINT32 tam; IAudioClient_GetBufferSize(rc, &tam);
    IAudioClient_Start(rc); IAudioClient_Start(cc);
    double fase = 0, pico = 0; int ch = wf->nChannels;
    DWORD fin = GetTickCount() + 1500;
    while (GetTickCount() < fin) {
        UINT32 pend; IAudioClient_GetCurrentPadding(rc, &pend);
        UINT32 libres = tam - pend;
        if (libres) {
            float *b; IAudioRenderClient_GetBuffer(r, libres, (BYTE **)&b);
            for (UINT32 i = 0; i < libres; i++) {
                float v = 0.01f * (float)sin(fase); fase += 2 * 3.14159265 * 440 / wf->nSamplesPerSec;
                for (int k = 0; k < ch; k++) b[i * ch + k] = v;
            }
            IAudioRenderClient_ReleaseBuffer(r, libres, 0);
        }
        UINT32 n; BYTE *d; DWORD fl;
        while (IAudioCaptureClient_GetNextPacketSize(c, &n) == S_OK && n) {
            IAudioCaptureClient_GetBuffer(c, &d, &n, &fl, NULL, NULL);
            if (!(fl & AUDCLNT_BUFFERFLAGS_SILENT))
                for (UINT32 i = 0; i < n * ch; i++) { double a = fabs(((float *)d)[i]); if (a > pico) pico = a; }
            IAudioCaptureClient_ReleaseBuffer(c, n);
        }
        Sleep(10);
    }
    IAudioClient_Stop(rc); IAudioClient_Stop(cc);
    IAudioRenderClient_Release(r); IAudioCaptureClient_Release(c);
    IAudioClient_Release(rc); IAudioClient_Release(cc); CoTaskMemFree(wf);
    return pico;
}

int main(void) {
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL; IAudioEndpointVolume *vol = NULL;
    CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
    IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev);
    IMMDevice_Activate(dev, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&vol);
    BOOL antes; IAudioEndpointVolume_GetMute(vol, &antes);
    float nivel; IAudioEndpointVolume_GetMasterVolumeLevelScalar(vol, &nivel);
    double normal = medir(dev, vol, FALSE);
    double mudo = medir(dev, vol, TRUE);
    IAudioEndpointVolume_SetMute(vol, antes, NULL);
    printf("volumen %.0f%%  silencio original %d\n", nivel * 100, antes);
    printf("pico capturado normal:    %.5f (tono 0.01)\n", normal);
    printf("pico capturado silenciado: %.5f\n", mudo);
    return 0;
}
