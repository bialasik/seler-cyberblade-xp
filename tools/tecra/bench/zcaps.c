/*
 * ZCAPS [plik]: jakie bufory Z runtime DirectX podaje aplikacji (docs/44, opcja z16).
 * Interfejsy DirectX 5 (pole dwDeviceZBufferBitDepth), 6 i 7 (to samo pole i lista
 * EnumZBufferFormats). Tylko odczyt: bez zmiany trybu i bez kontekstu 3D.
 */
#include "bench.h"
#include <ddraw.h>
#include <d3d.h>
#include "tridev.h"

static int g_ver;

static HRESULT CALLBACK dev(GUID *id, char *desc, char *name, D3DDEVICEDESC *hw, D3DDEVICEDESC *hel, void *ctx)
{
    (void)desc; (void)hel; (void)ctx;
    if (IsEqualGUID(id, &IID_IDirect3DHALDevice))
        out("D3D%d EnumDevices %s: Z=%04lx kolor=%04lx\r\n", g_ver, name, hw->dwDeviceZBufferBitDepth,
            hw->dwDeviceRenderBitDepth);
    return D3DENUMRET_OK;
}

static HRESULT CALLBACK dev7(char *desc, char *name, D3DDEVICEDESC7 *d, void *ctx)
{
    (void)desc; (void)ctx;
    if (IsEqualGUID(&d->deviceGUID, &IID_IDirect3DHALDevice))
        out("D3D7 EnumDevices %s: Z=%04lx kolor=%04lx\r\n", name, d->dwDeviceZBufferBitDepth,
            d->dwDeviceRenderBitDepth);
    return D3DENUMRET_OK;
}

static HRESULT CALLBACK zfmt(DDPIXELFORMAT *f, void *ctx)
{
    (void)ctx;
    out("D3D%d EnumZBufferFormats: %lu bit, szablon %lu, flagi %08lx\r\n", g_ver, f->dwZBufferBitDepth,
        (f->dwFlags & DDPF_STENCILBUFFER) ? f->dwStencilBitDepth : 0, f->dwFlags);
    return D3DENUMRET_OK;
}

void WinMainCRTStartup(void)
{
    char *args = bench_args(), *path = next_arg(&args);
    IDirectDraw *dd = NULL;
    IDirectDraw7 *dd7 = NULL;
    IDirect3D2 *d2 = NULL;
    IDirect3D3 *d3 = NULL;
    IDirect3D7 *d7 = NULL;
    TRIDEV_RING *r;
    HRESULT h2 = E_FAIL, h3 = E_FAIL, h7;

    if (bench_open(path ? path : "C:\\TRIDTEST\\ZCAPS.TXT") < 0)
        ExitProcess(255);
    if (SUCCEEDED(DirectDrawCreate(NULL, &dd, NULL))) {
        IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
        g_ver = 5;
        if (SUCCEEDED(h2 = IDirectDraw_QueryInterface(dd, &IID_IDirect3D2, (void **)&d2))) {
            h2 = IDirect3D2_EnumDevices(d2, dev, NULL);
            IDirect3D2_Release(d2);
        }
        g_ver = 6;
        if (SUCCEEDED(h3 = IDirectDraw_QueryInterface(dd, &IID_IDirect3D3, (void **)&d3))) {
            IDirect3D3_EnumDevices(d3, dev, NULL);
            h3 = IDirect3D3_EnumZBufferFormats(d3, &IID_IDirect3DHALDevice, zfmt, NULL);
            IDirect3D3_Release(d3);
        }
        IDirectDraw_Release(dd);
    }
    g_ver = 7;
    h7 = DirectDrawCreateEx(NULL, (void **)&dd7, &IID_IDirectDraw7, NULL);
    if (SUCCEEDED(h7)) {
        IDirectDraw7_SetCooperativeLevel(dd7, NULL, DDSCL_NORMAL);
        if (SUCCEEDED(h7 = IDirectDraw7_QueryInterface(dd7, &IID_IDirect3D7, (void **)&d7))) {
            IDirect3D7_EnumDevices(d7, dev7, NULL);
            h7 = IDirect3D7_EnumZBufferFormats(d7, &IID_IDirect3DHALDevice, zfmt, NULL);
            IDirect3D7_Release(d7);
        }
        IDirectDraw7_Release(dd7);
    }
    r = bench_ring_ptr();
    out("hr %08lx %08lx %08lx, grupy HAL-a %03lx\r\n", (DWORD)h2, (DWORD)h3, (DWORD)h7, r ? (DWORD)r->new_groups : 0);
    bench_close();
    ExitProcess(FAILED(h2) || FAILED(h3) || FAILED(h7));
}
