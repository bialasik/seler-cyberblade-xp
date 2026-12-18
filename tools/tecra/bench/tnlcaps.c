/*
 * TNLCAPS [plik]: co runtime Direct3D 7 wystawia aplikacji.
 * Enumeracja wszystkich urządzeń bez zmiany trybu i tworzenia kontekstu 3D.
 * Zwykły HAL i TnL HAL mogą mieć odrębne wpisy. Kod 0 oznacza udany
 * odczyt, także gdy lista nie zawiera urządzenia z T&L.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>

static HRESULT CALLBACK device(char *description, char *name, D3DDEVICEDESC7 *d, void *ctx)
{
    DWORD *count = ctx;
    int tnl = IsEqualGUID(&d->deviceGUID, &IID_IDirect3DTnLHalDevice);
    int hal = IsEqualGUID(&d->deviceGUID, &IID_IDirect3DHALDevice);
    (*count)++;
    out("%s (%s) %s GUID.Data1=%08lx\r\n", name, description,
        tnl ? "TnLHAL" : hal ? "HAL" : "inne", d->deviceGUID.Data1);
    out("  DevCaps=%08lx HWTransformAndLight=%d HWRasterization=%d\r\n",
        d->dwDevCaps, !!(d->dwDevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT),
        !!(d->dwDevCaps & D3DDEVCAPS_HWRASTERIZATION));
    out("  VertexProcessingCaps=%08lx MaxActiveLights=%lu MaxVertexBlendMatrices=%u\r\n",
        d->dwVertexProcessingCaps, d->dwMaxActiveLights, d->wMaxVertexBlendMatrices);
    return D3DENUMRET_OK;
}

void WinMainCRTStartup(void)
{
    char *args = bench_args(), *path = next_arg(&args);
    IDirectDraw7 *dd = NULL;
    IDirect3D7 *d3d = NULL;
    DWORD count = 0;
    HRESULT hr;

    if (bench_open(path ? path : "C:\\TRIDTEST\\TNLCAPS.TXT") < 0)
        ExitProcess(255);
    hr = DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL);
    if (SUCCEEDED(hr))
        hr = IDirectDraw7_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
    if (SUCCEEDED(hr))
        hr = IDirectDraw7_QueryInterface(dd, &IID_IDirect3D7, (void **)&d3d);
    if (SUCCEEDED(hr))
        hr = IDirect3D7_EnumDevices(d3d, device, &count);
    out("D3D7 devices=%lu hr=%08lx\r\n", count, (DWORD)hr);
    if (d3d)
        IDirect3D7_Release(d3d);
    if (dd)
        IDirectDraw7_Release(dd);
    bench_close();
    ExitProcess(FAILED(hr) || !count);
}
