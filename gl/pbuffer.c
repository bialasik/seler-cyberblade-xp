/*
 * WGL na Win98. Dodatkowy format poza tabelą GDI: RGBA8 bez Z.
 * Ukryte okno CS_OWNDC daje opengl32 zwykły DC naszego ICD. Mesa rysuje
 * do własnego bufora w RAM niezależnie od formatu pulpitu.
 */
#include "tgl.h"
#include <GL/gl.h>
#include <GL/wglext.h>
#include <string.h>

#define PB_MAX 2048
#define PB_CLASS "TridGL_Pbuffer"
static const struct tgl_pf rgba = {32, 8, 0, 0, 0, 1};
static HINSTANCE module;
static ATOM atom;

void tgl_pb_init(HINSTANCE inst)
{
    module = inst;
}

/* Klasa jest lokalna dla DLL. Uchwyt pbuffer to HWND. */
int tgl_pb_format(HWND w, struct tgl_pf *pf)
{
    if (!atom || !w || GetClassWord(w, GCW_ATOM) != atom ||
        (HINSTANCE)GetWindowLongA(w, GWL_HINSTANCE) != module)
        return 0;
    if (pf)
        *pf = rgba;
    return 1;
}

static const char *WINAPI extensions(HDC dc)
{
    return dc ? "WGL_ARB_extensions_string WGL_ARB_pixel_format WGL_ARB_pbuffer" : NULL;
}

static int attribute(HDC dc, int index, int key, int *out)
{
    struct tgl_pf p;
    int n = tgl_pf_count(dc), v = 0;
    if (key == WGL_NUMBER_PIXEL_FORMATS_ARB) {
        *out = n + 1;
        return 1;
    }
    if (index == n + 1)
        p = rgba;
    else if (!tgl_pf_get(dc, index, &p))
        return 0;
    switch (key) {
    case WGL_DRAW_TO_WINDOW_ARB: v = !p.offscreen; break;
    case WGL_DRAW_TO_PBUFFER_ARB: v = p.offscreen; break;
    case WGL_MAX_PBUFFER_WIDTH_ARB:
    case WGL_MAX_PBUFFER_HEIGHT_ARB: v = p.offscreen ? PB_MAX : 0; break;
    case WGL_MAX_PBUFFER_PIXELS_ARB: v = p.offscreen ? PB_MAX * PB_MAX : 0; break;
    case WGL_SUPPORT_OPENGL_ARB: v = 1; break;
    case WGL_ACCELERATION_ARB: v = WGL_FULL_ACCELERATION_ARB; break; /* ICD */
    case WGL_SWAP_METHOD_ARB: v = p.db ? WGL_SWAP_COPY_ARB : WGL_SWAP_UNDEFINED_ARB; break;
    case WGL_DOUBLE_BUFFER_ARB: v = p.db; break;
    case WGL_PIXEL_TYPE_ARB: v = WGL_TYPE_RGBA_ARB; break;
    case WGL_COLOR_BITS_ARB: v = p.color == 16 ? 16 : 24; break;
    case WGL_RED_BITS_ARB:
    case WGL_BLUE_BITS_ARB: v = p.color == 16 ? 5 : 8; break;
    case WGL_GREEN_BITS_ARB: v = p.color == 16 ? 6 : 8; break;
    case WGL_RED_SHIFT_ARB: v = p.color == 16 ? 11 : 16; break;
    case WGL_GREEN_SHIFT_ARB: v = p.color == 16 ? 5 : 8; break;
    case WGL_ALPHA_BITS_ARB: v = p.alpha; break;
    case WGL_ALPHA_SHIFT_ARB: v = p.alpha ? 24 : 0; break;
    case WGL_DEPTH_BITS_ARB: v = p.depth; break;
    case WGL_STENCIL_BITS_ARB: v = p.stencil; break;
    default:
        /* Pozostałe standardowe atrybuty (stereo, bitmapa, akumulacja itd.) są zerowe. */
        if (!((key >= WGL_DRAW_TO_WINDOW_ARB && key <= WGL_AUX_BUFFERS_ARB) ||
              (key >= WGL_TRANSPARENT_RED_VALUE_ARB && key <= WGL_TRANSPARENT_INDEX_VALUE_ARB)))
            return 0;
    }
    *out = v;
    return 1;
}

static BOOL WINAPI get_i(HDC dc, int index, int layer, UINT n, const int *keys, int *values)
{
    UINT i;
    if (!dc || layer || (n && (!keys || !values)))
        return FALSE;
    for (i = 0; i < n; i++)
        if (!attribute(dc, index, keys[i], &values[i]))
            return FALSE;
    return TRUE;
}

static BOOL WINAPI get_f(HDC dc, int index, int layer, UINT n, const int *keys, FLOAT *values)
{
    UINT i;
    int v;
    if (!values || !keys)
        return FALSE;
    for (i = 0; i < n; i++) {
        if (!get_i(dc, index, layer, 1, keys+i, &v))
            return FALSE;
        values[i] = v;
    }
    return TRUE;
}

static int match(HDC dc, int index, int key, int want)
{
    int v;
    if (!attribute(dc, index, key, &v))
        return -1;
    if (want == -1)
        return 1;
    if ((key >= WGL_COLOR_BITS_ARB && key <= WGL_AUX_BUFFERS_ARB) &&
        key != WGL_RED_SHIFT_ARB && key != WGL_GREEN_SHIFT_ARB &&
        key != WGL_BLUE_SHIFT_ARB && key != WGL_ALPHA_SHIFT_ARB)
        return v >= want;
    return v == want;
}

static BOOL WINAPI choose(HDC dc, const int *ia, const FLOAT *fa, UINT cap, int *formats, UINT *count)
{
    int i, n, j, ok;
    if (!dc || !count || (cap && !formats))
        return FALSE;
    *count = 0;
    n = tgl_pf_count(dc);
    for (i = 1; i <= n+1; i++) {
        ok = 1;
        for (j = 0; ia && ia[j] && ok > 0; j += 2)
            ok = match(dc, i, ia[j], ia[j+1]);
        for (j = 0; fa && fa[j] && ok > 0; j += 2)
            ok = match(dc, i, (int)fa[j], (int)fa[j+1]);
        if (ok < 0)
            return FALSE;
        if (ok && *count < cap)
            formats[(*count)++] = i;
    }
    return TRUE;
}

static HWND WINAPI create_pb(HDC dc, int format, int width, int height, const int *attrs)
{
    WNDCLASSA wc = {0};
    PIXELFORMATDESCRIPTOR desc;
    HWND w;
    HDC own;
    int largest = 0, index;
    if (!dc || format != tgl_pf_count(dc)+1 || width <= 0 || height <= 0)
        return NULL;
    for (; attrs && *attrs; attrs += 2) {
        if (*attrs != WGL_PBUFFER_LARGEST_ARB)
            return NULL;
        largest = attrs[1];
    }
    if (!largest && (width > PB_MAX || height > PB_MAX))
        return NULL;
    if (!atom) {
        wc.style = CS_OWNDC;
        wc.lpfnWndProc = DefWindowProcA;
        wc.hInstance = module;
        wc.lpszClassName = PB_CLASS;
        atom = RegisterClassA(&wc);
        if (!atom)
            return NULL;
    }
    w = CreateWindowExA(WS_EX_TOOLWINDOW, PB_CLASS, "", WS_POPUP, 0, 0,
                        min(width, PB_MAX), min(height, PB_MAX), NULL, NULL, module, NULL);
    if (!w)
        return NULL;
    own = GetDC(w);
    index = tgl_pf_count(own); /* ostatni format okienkowy jest jednobuforowy */
    if (!own || !DescribePixelFormat(own, index, sizeof desc, &desc) ||
        !SetPixelFormat(own, index, &desc)) {
        if (own)
            ReleaseDC(w, own);
        DestroyWindow(w);
        return NULL;
    }
    ReleaseDC(w, own);
    tgl_log("WGL pbuffer %08lx: %dx%d RGBA8", (DWORD)w, width, height);
    return w;
}

static HDC WINAPI get_dc(HWND w)
{
    return tgl_pb_format(w, NULL) ? GetDC(w) : NULL;
}

static int WINAPI release_dc(HWND w, HDC dc)
{
    if (!tgl_pb_format(w, NULL) || WindowFromDC(dc) != w)
        return 0;
    ReleaseDC(w, dc);
    return 1;
}

static BOOL WINAPI destroy_pb(HWND w)
{
    if (!tgl_pb_format(w, NULL) || !DestroyWindow(w))
        return FALSE;
    tgl_drop_window(w);
    return TRUE;
}

static BOOL WINAPI query_pb(HWND w, int key, int *out)
{
    RECT r;
    if (!out || !tgl_pb_format(w, NULL) || !GetClientRect(w, &r))
        return FALSE;
    switch (key) {
    case WGL_PBUFFER_WIDTH_ARB: *out = r.right; break;
    case WGL_PBUFFER_HEIGHT_ARB: *out = r.bottom; break;
    case WGL_PBUFFER_LOST_ARB: *out = FALSE; break;
    default: return FALSE;
    }
    return TRUE;
}

PROC tgl_wgl_proc(const char *name)
{
#define ENTRY(s, f) if (!strcmp(name, "wgl" #s "ARB")) return (PROC)f
    ENTRY(GetExtensionsString, extensions);
    ENTRY(GetPixelFormatAttribiv, get_i);
    ENTRY(GetPixelFormatAttribfv, get_f);
    ENTRY(ChoosePixelFormat, choose);
    ENTRY(CreatePbuffer, create_pb);
    ENTRY(GetPbufferDC, get_dc);
    ENTRY(ReleasePbufferDC, release_dc);
    ENTRY(DestroyPbuffer, destroy_pb);
    ENTRY(QueryPbuffer, query_pb);
#undef ENTRY
    return NULL;
}
