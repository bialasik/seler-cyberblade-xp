/*
 * TRIDCFG.DLL: zakładki „3D Driver” i „Glide” (glidepg.c) we właściwościach ekranu (Zaawansowane)
 * dla Windows 98.
 *
 * Rozszerzenie arkusza właściwości powłoki (IShellExtInit + IShellPropSheetExt), rejestrowane
 * tak samo jak zakładka Tridenta TDisPlus.dll: w kluczu urządzenia ekranu
 *   HKLM\System\CurrentControlSet\Services\Class\Display\NNNN\shellex\PropertySheetHandlers\<nazwa>
 *   = {CLSID}, HKCR\CLSID\{CLSID}\InProcServer32 = TRIDCFG.DLL, ThreadingModel = Apartment
 * (cfg/tridcfg.reg). Pola wyboru odpowiadają przełącznikom z docs/29-driver-settings.md:
 * OpenGL w C:\TRIDTEST\TRIDGL.INI [gl] (ICD czyta przy starcie programu), DirectDraw/Direct3D
 * w C:\TRIDTEST\HAL.INI (HAL czyta przy starcie Windows; opcje F_GAME przy starcie gry),
 * PCIRetryOff w tConfig klucza sterownika (czyta go oryginalny .drv przy starcie Windows).
 * Wartość równa domyślnej jest usuwana z INI, żeby plik zawierał tylko odstępstwa.
 *
 * Bez CRT (jak HAL), szablon okna budowany w pamięci; napisy jako UTF-16 w źródle, do funkcji
 * ANSI zamieniane przez WideCharToMultiByte(CP_ACP) (polskie litery w Win98 PL, CP1250).
 */
#include "tridcfg.h"

/* {D5E78A86-66B1-4374-8E41-E5184092E057} */
static const GUID CLSID_TridCfg =
    { 0xd5e78a86, 0x66b1, 0x4374, { 0x8e, 0x41, 0xe5, 0x18, 0x40, 0x92, 0xe0, 0x57 } };
static const GUID IID_IUnknown_ =
    { 0x00000000, 0x0000, 0x0000, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID IID_IClassFactory_ =
    { 0x00000001, 0x0000, 0x0000, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID IID_IShellExtInit_ =
    { 0x000214e8, 0x0000, 0x0000, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID IID_IShellPropSheetExt_ =
    { 0x000214e9, 0x0000, 0x0000, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };

static HINSTANCE g_inst;
static volatile LONG g_refs;            /* obiekty, blokady fabryki i otwarte strony */

static int guid_eq(const GUID *a, const GUID *b)
{
    const DWORD *x = (const DWORD *)a, *y = (const DWORD *)b;
    return x[0] == y[0] && x[1] == y[1] && x[2] == y[2] && x[3] == y[3];
}

/* ------------------------------------------------------------- ustawienia */

/* mode w HAL.INI jest napisem (new/orig): on = 1 oznacza "new". */
static const struct opt k_opt[] = {
    { F_GL, "gl", "guard", 1, 0, 1, L"Guard band",
      L"Triangles crossing the screen edge go to the chip unclipped. Faster; slightly "
      L"different interpolation in about 0.4% of pixels, not visible. (guard)" },
    { F_GL, "gl", "bgdefer", 1, 0, 1, L"Sky after world",
      L"Sky drawn after the world that covers it, only where visible. Faster; a few dozen "
      L"pixels differ by 1-2 colour steps. (bgdefer)" },
    { F_GL, "gl", "alphaclip", 2, 0, 2, L"Sprite scissor",
      L"Large transparent sprites drawn only inside the bounds of their visible part. "
      L"Faster; image changes as with ordinary scissoring. (alphaclip=2)" },
    { F_GL, "gl", "lodfix", 1, 0, 1, L"Mipmap LOD fix",
      L"Mipmap selection thresholds follow the OpenGL rule (the chip picks them too low). "
      L"(lodfix)" },
    { F_GL, "gl", "dither", 1, 0, 0, L"Hardware dithering",
      L"Hardware dithering in 16 bpp: a pattern instead of banding, but disables some "
      L"optimizations. (dither)" },
    { F_GL, "gl", "tex32", 1, 0, 0, L"32-bit textures",
      L"Textures without an explicit format stored in 32 bits instead of 16. Better texture "
      L"colours, more memory, slower. (tex32)" },
    { F_GL, "gl", "sqclip", 1, 0, 1, L"Dynamic light clipping",
      L"Dynamic light triangles clipped to the texture square. Faster, image unchanged. "
      L"(sqclip)" },
    { F_GL, "gl", "alphazero", 1, 0, 1, L"Skip zero alpha",
      L"Skips fully transparent fragments when blending. Faster, image unchanged. "
      L"(alphazero)" },
    { F_GL, "gl", "earlyclear", 1, 0, 1, L"Early clear",
      L"Screen clear sent to the chip immediately. Faster, image unchanged. (earlyclear)" },
    { F_GL, "gl", "texstage", 1, 0, 1, L"Staged texture updates",
      L"A texture still in use is updated by a copy in the command list, without waiting "
      L"for the chip. (texstage)" },
    { F_GL, "gl", "sync2d", 1, 0, 1, L"Safe texture copies",
      L"For games that change textures while drawing with them: no wrong triangles, no old "
      L"texture contents and no chip hangs. Speed unchanged. (sync2d)" },
    { F_GL, "gl", "agptex", 1, 0, 1, L"AGP texture overflow",
      L"When video memory is full, new textures go to AGP memory instead of evicting others. "
      L"Quake 3 with highest texture detail about +5%, image unchanged. (agptex)" },
    { F_GL, "gl", "lazyfinish", 1, 0, 1, L"Fast glFinish",
      L"glFinish and the copy to screen do not wait for the chip. Much faster (Quake 3 "
      L"640x480 about +8 fps), but not OpenGL compliant. (lazyfinish)" },
    { F_GL, "gl", "flip", 1, 0, 1, L"Full-screen page flip",
      L"In full screen, the display start address changes instead of copying the frame. "
      L"Faster at high resolutions. (flip)" },
    { F_GL, "gl", "flipbufs", 3, 2, 3, L"Triple buffering",
      L"With page flip, three buffers: the next frame starts without waiting for the screen to "
      L"switch. Quake 3 640x480 about +3%, no added input lag, 0.6-1.5 MB more video memory. "
      L"(flipbufs=3)" },
    { F_GL, "gl", "sgis", 1, 0, 0, L"GL_SGIS_multitexture",
      L"Report the old SGIS extension (Quake 2 3.14). Quake 2 is slower with it. (sgis)" },
    { F_GL, "gl", "log", 1, 0, 0, L"Log to TRIDGL.LOG",
      L"ICD diagnostic log in C:\\TRIDTEST\\TRIDGL.LOG. Off saves disk writes; turn on only to "
      L"look for a problem. (log)" },

    { F_HAL, "hal", "mode", 1, 0, 1, L"New HAL (mode new)",
      L"Our 2D functions and chip access for OpenGL. Off: original Trident HAL only, OpenGL "
      L"falls back to software. Needs a Windows restart. (mode=new)" },
    { F_HAL, "new", "novsync", 1, 0, 0, L"Disable vsync",
      L"Every Flip without waiting for the screen refresh, also in D3D. More fps, possible "
      L"tearing. Needs \"Own Flip\". Windows restart. (novsync)" },
    { F_HAL, "new", "blt", 1, 0, 1, L"Own Blt",
      L"DirectDraw copies and fills done by our code, without waiting for the chip. "
      L"Needs a Windows restart. (blt)" },
    { F_HAL, "new", "lock", 1, 0, 1, L"Own Lock",
      L"CPU access to surfaces without flushing the pipeline. Needs a Windows restart. "
      L"(lock)" },
    { F_HAL, "new", "flip", 1, 0, 1, L"Own Flip",
      L"DirectDraw Flip done by our code (without a D3D context). Required for \"Disable "
      L"vsync\". Needs a Windows restart. (flip)" },
    { F_HAL, "new", "status", 1, 0, 1, L"Own status calls",
      L"GetBltStatus and GetFlipStatus done by our code. Needs a Windows restart. (status)" },
    { F_HAL, "new", "queue", 1, 0, 1, L"Blt write queue",
      L"Blt written to the chip queue without waiting for the previous one. Needs a "
      L"Windows restart. (queue)" },
    { F_HAL, "new", "e1", 1, 0, 0, L"Windowed D3D (E1)",
      L"Experiment: windowed D3D without flushing the pipeline. Faster in a window; "
      L"switching to DOS not tested. Needs a Windows restart. (e1)" },
    { F_HAL, "new", "agpwc", 1, 0, 0, L"AGP textures WC",
      L"Write-combining for AGP texture memory via TRIDMSR.VXD: loading textures into AGP about "
      L"65 -> 540 MB/s. Helps only games that keep textures there. Experimental. Windows restart. "
      L"(agpwc)" },
    { F_GAME, "new", "scale3d", 1, 0, 0, L"3D engine stretch",
      L"Stretched DirectDraw copies drawn by the 3D engine as one textured triangle instead "
      L"of hundreds of 2D copies (Tibia 7.6). Same image in tests. Experimental, needs \"Own "
      L"Blt\". Next game start. (scale3d)" },
    { F_GAME, "new", "texup", 2, 0, 2, L"Smooth texture loading",
      L"Textures that a Direct3D game loads while you play no longer stop the chip. GTA III: no "
      L"more short hitches. Turn off if a texture looks wrong. Next game start. (texup=2)" },
    { F_GAME, "new", "texblt", 1, 0, 1, L"Smooth Blt textures",
      L"The same for textures that older Direct3D games (DirectX 5-7) load with Blt. Half-Life: "
      L"Uplink 57 -> 66 fps, image unchanged. Needs \"Smooth texture loading\". Next game start. "
      L"(texblt)" },
    { F_GAME, "new", "kick", 1, 0, 1, L"Early chip start",
      L"The chip starts drawing while the game is still building the frame, only in games that wait "
      L"for the chip. Carmageddon 2 28.6 -> 38.9 fps, image unchanged. Next game start. (kick)" },
    { F_GAME, "new", "maxq", 2, 0, 2, L"Lower input lag",
      L"Full-screen Direct3D: fewer finished frames wait for the chip, so the game reacts sooner to "
      L"your controls. Speed unchanged. Next game start. (maxq=2)" },
    { F_GAME, "new", "opaque", 1, 0, 1, L"Skip needless blending",
      L"Direct3D triangles without a texture are drawn without blending where it changes "
      L"nothing. Need for Speed III 33.8 -> 35.8 fps, image unchanged. Next game start. (opaque)" },
    { F_GAME, "new", "alphazero", 1, 0, 1, L"Skip zero alpha",
      L"Direct3D skips fully transparent pixels when blending. 3DMark 2000 Helicopter about 3% "
      L"faster, image unchanged. Next game start. (alphazero)" },
    { F_GAME, "new", "texopaque", 1, 0, 0, L"Opaque textures unblended",
      L"No blending for textures without a transparent point. Need for Speed III 35.6 -> 38.9 fps; "
      L"some pixels change by one colour step. Needs \"Smooth texture loading\". Next game start. "
      L"(texopaque)" },
    { F_GAME, "new", "z16", 1, 0, 0, L"16-bit Z in older games",
      L"DirectX 5 and older games get a 16-bit Z buffer. Need for Speed III 27.5 -> 33.6 fps. "
      L"Distant surfaces may flicker. Next game start. (z16)" },
    /* Wartość tekstowa w podkluczu tConfig klucza sterownika; czyta ją oryginalny .drv. */
    { F_REG, NULL, "PCIRetryOff", 1, 0, 0, L"PCI retry off",
      L"The card no longer makes the chipset retry CPU writes: writes to video memory 116 -> "
      L"about 195 MB/s (desktop, texture loading, video). Original Trident option, off by "
      L"default. Windows restart. (PCIRetryOff)" },
};
#define NOPT (int)(sizeof k_opt / sizeof k_opt[0])

#define ID_OPT0     100
#define ID_HELP     300
#define ID_DEFAULTS 301

/* Podklucz tConfig klucza sterownika (Display\NNNN, w którym DEFAULT\drv = trid9910.drv). */
static int drv_key(char *path)
{
    int i;
    for (i = 0; i < 16; i++) {
        char k[96], drv[32];
        DWORD sz = sizeof drv, type = 0;
        HKEY h;
        int ok;
        wsprintfA(k, "System\\CurrentControlSet\\Services\\Class\\Display\\%04d\\DEFAULT", i);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, k, 0, KEY_READ, &h) != ERROR_SUCCESS)
            continue;
        ok = RegQueryValueExA(h, "drv", NULL, &type, (BYTE *)drv, &sz) == ERROR_SUCCESS
             && type == REG_SZ && lstrcmpiA(drv, "trid9910.drv") == 0;
        RegCloseKey(h);
        if (ok) {
            wsprintfA(path, "System\\CurrentControlSet\\Services\\Class\\Display\\%04d\\tConfig", i);
            return 1;
        }
    }
    return 0;
}

/* Wartość "1" = zaznaczone; brak wpisu albo inna wartość = domyślne ustawienie .drv. */
static int reg_read(const char *name)
{
    char path[96], v[8];
    DWORD sz = sizeof v, type = 0;
    HKEY h;
    int on = 0;
    if (!drv_key(path) || RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &h) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExA(h, name, NULL, &type, (BYTE *)v, &sz) == ERROR_SUCCESS && type == REG_SZ)
        on = lstrcmpA(v, "1") == 0;
    RegCloseKey(h);
    return on;
}

static int reg_write(const char *name, int on)
{
    char path[96];
    HKEY h;
    int old = reg_read(name);
    if (old == on || !drv_key(path)
        || RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_WRITE, &h) != ERROR_SUCCESS)
        return 0;
    if (on)
        RegSetValueExA(h, name, 0, REG_SZ, (const BYTE *)"1", 2);
    else
        RegDeleteValueA(h, name);
    RegCloseKey(h);
    return 1;
}

static const char *ini_of(const struct opt *o)
{
    return o->file == F_GL ? TGL_INI : o->file == F_GLIDE ? GLIDE_INI : HAL_INI;
}

int opt_read(const struct opt *o)
{
    int v;

    if (o->file == F_REG)
        return reg_read(o->key);
    if (o->file == F_HAL && o->sec[0] == 'h') {         /* [hal] mode */
        char m[16];
        GetPrivateProfileStringA("hal", "mode", "orig", m, sizeof m, HAL_INI);
        return lstrcmpiA(m, "new") == 0;
    }
    v = (int)GetPrivateProfileIntA(o->sec, o->key, o->def, ini_of(o));
    return o->file == F_GAME ? v != o->off : v == o->on;    /* texup=1 i maxq=1 też są włączone */
}

int ini_write(const char *file, const char *sec, const char *key, int v, int def)
{
    int old = GetPrivateProfileIntA(sec, key, def, file);
    char buf[16];

    wsprintfA(buf, "%d", v);
    WritePrivateProfileStringA(sec, key, v == def ? NULL : buf, file);
    return old != v;
}

int opt_write(const struct opt *o, int checked)
{
    if (o->file == F_REG)
        return reg_write(o->key, checked);
    if (o->file == F_GAME && opt_read(o) == checked)
        return 0;                       /* wpisana ręcznie inna wartość (texup=1, maxq=1) zostaje */
    if (o->file == F_HAL && o->sec[0] == 'h') {
        int old = opt_read(o);
        WritePrivateProfileStringA("hal", "mode", checked ? "new" : "orig", HAL_INI);
        return old != checked;
    }
    return ini_write(ini_of(o), o->sec, o->key, checked ? o->on : o->off, o->def);
}

void set_text(HWND w, const WCHAR *s)
{
    char a[512];
    WideCharToMultiByte(CP_ACP, 0, s, -1, a, sizeof a, NULL, NULL);
    SetWindowTextA(w, a);
}

/* ------------------------------------------------------------- strona */

static void load_page(HWND dlg, int defaults)
{
    int i;
    char path[96];
    for (i = 0; i < NOPT; i++) {
        int on = defaults ? (k_opt[i].def == k_opt[i].on) : opt_read(&k_opt[i]);
        CheckDlgButton(dlg, ID_OPT0 + i, on ? BST_CHECKED : BST_UNCHECKED);
        if (k_opt[i].file == F_REG && !drv_key(path))
            EnableWindow(GetDlgItem(dlg, ID_OPT0 + i), FALSE);
    }
}

static INT_PTR CALLBACK page_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG:
        load_page(dlg, 0);
        set_text(GetDlgItem(dlg, ID_HELP),
                 L"Select an option to see its description. OpenGL changes take effect the next "
                 L"time a program starts; DirectDraw and Direct3D options say when. Settings are "
                 L"in C:\\TRIDTEST: TRIDGL.INI and HAL.INI.");
        return TRUE;
    case WM_COMMAND: {
        int id = LOWORD(wp), code = HIWORD(wp);
        if (id >= ID_OPT0 && id < ID_OPT0 + NOPT) {
            if (code == BN_CLICKED)
                SendMessageA(GetParent(dlg), PSM_CHANGED, (WPARAM)dlg, 0);
            if (code == BN_CLICKED || code == BN_SETFOCUS)
                set_text(GetDlgItem(dlg, ID_HELP), k_opt[id - ID_OPT0].help);
        } else if (id == ID_DEFAULTS && code == BN_CLICKED) {
            load_page(dlg, 1);
            SendMessageA(GetParent(dlg), PSM_CHANGED, (WPARAM)dlg, 0);
        }
        return TRUE;
    }
    case WM_NOTIFY:
        if (((NMHDR *)lp)->code == PSN_APPLY) {
            int i, hal = 0;
            for (i = 0; i < NOPT; i++)
                if (opt_write(&k_opt[i], IsDlgButtonChecked(dlg, ID_OPT0 + i) == BST_CHECKED)
                    && (k_opt[i].file == F_HAL || k_opt[i].file == F_REG))
                    hal = 1;
            if (hal) {
                char t[160], c[64];
                WideCharToMultiByte(CP_ACP, 0, L"Some of these changes take effect after "
                                    L"you restart Windows.", -1, t, sizeof t, NULL, NULL);
                WideCharToMultiByte(CP_ACP, 0, L"3D Driver", -1, c, sizeof c, NULL, NULL);
                MessageBoxA(dlg, t, c, MB_OK | MB_ICONINFORMATION);
            }
            SetWindowLongA(dlg, DWL_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
        }
        return FALSE;
    }
    (void)lp;
    return FALSE;
}

/* Szablon okna w pamięci (DLGTEMPLATE + DLGITEMTEMPLATE, napisy UTF-16, wyrównanie do DWORD). */
static WORD g_tpl[4096];
static WORD *g_tstart, *g_tp, *g_count;

static void tw(WORD v) { *g_tp++ = v; }
static void tdw(DWORD v) { tw(LOWORD(v)); tw(HIWORD(v)); }
static void tstr(const WCHAR *s) { do tw(*s); while (*s++); }

void tpl_begin(WORD *buf, const WCHAR *title)
{
    g_tstart = g_tp = buf;
    tdw(DS_SETFONT | WS_CHILD | WS_DISABLED | WS_CAPTION);
    tdw(0);
    g_count = g_tp;
    tw(0);
    tw(0); tw(0); tw(PAGE_W); tw(PAGE_H);
    tw(0); tw(0);                       /* bez menu, klasa domyślna */
    tstr(title);
    tw(8);
    tstr(L"MS Sans Serif");
}

static void titem(DWORD style, int x, int y, int cx, int cy, int id)
{
    if (((BYTE *)g_tp - (BYTE *)g_tstart) & 3)
        tw(0);
    tdw(style | WS_CHILD | WS_VISIBLE);
    tdw(0);
    tw((WORD)x); tw((WORD)y); tw((WORD)cx); tw((WORD)cy);
    tw((WORD)id);
    (*g_count)++;
}

void tpl_item(DWORD style, int x, int y, int cx, int cy, int id, int cls, const WCHAR *text)
{
    titem(style, x, y, cx, cy, id);
    tw(0xFFFF); tw((WORD)cls);
    tstr(text);
    tw(0);                              /* bez danych tworzenia */
}

void tpl_class(DWORD style, int x, int y, int cx, int cy, int id, const WCHAR *cls)
{
    titem(style, x, y, cx, cy, id);
    tstr(cls);
    tw(0);                              /* bez napisu i danych tworzenia */
    tw(0);
}

static LPCDLGTEMPLATE build_template(void)
{
    int i, ngl = 0, nhal = 0;

    tpl_begin(g_tpl, L"3D Driver");
    tpl_item(BS_GROUPBOX, 6, 3, 122, 166, NO_ID, CLS_BUTTON, L"OpenGL (tridgl.dll)");
    tpl_item(BS_GROUPBOX, 132, 3, 114, 184, NO_ID, CLS_BUTTON, L"DirectDraw / Direct3D");
    for (i = 0; i < NOPT; i++) {
        int gl = k_opt[i].file == F_GL, row = gl ? ngl++ : nhal++;
        /* OpenGL 17 pól w ramce 166, DD/D3D 19 w ramce 184, F_REG razem z HAL-em */
        tpl_item(BS_AUTOCHECKBOX | BS_NOTIFY | WS_TABSTOP, gl ? 12 : 138, 13 + row * 9,
                 gl ? 112 : 104, 9, ID_OPT0 + i, CLS_BUTTON, k_opt[i].label);
    }
    tpl_item(BS_PUSHBUTTON | WS_TABSTOP, 68, 172, 60, 14, ID_DEFAULTS, CLS_BUTTON, L"&Defaults");
    tpl_item(BS_GROUPBOX, 6, 188, 240, 36, NO_ID, CLS_BUTTON, L"Description");
    tpl_item(SS_LEFT, 12, 197, 230, 25, ID_HELP, CLS_STATIC, L"");
    return (LPCDLGTEMPLATE)g_tpl;
}

static UINT CALLBACK page_cb(HWND w, UINT msg, LPPROPSHEETPAGEA p)
{
    (void)w; (void)p;
    if (msg == PSPCB_RELEASE)
        InterlockedDecrement(&g_refs);
    return 1;
}

/* ------------------------------------------------------------- COM */

typedef struct Ext Ext;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(void *);
    ULONG (STDMETHODCALLTYPE *Release)(void *);
    HRESULT (STDMETHODCALLTYPE *Initialize)(void *, const void *, void *, HKEY);
} InitVtbl;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(void *);
    ULONG (STDMETHODCALLTYPE *Release)(void *);
    HRESULT (STDMETHODCALLTYPE *AddPages)(void *, LPFNADDPROPSHEETPAGE, LPARAM);
    HRESULT (STDMETHODCALLTYPE *ReplacePage)(void *, UINT, LPFNADDPROPSHEETPAGE, LPARAM);
} SheetVtbl;
struct Ext {
    const InitVtbl *init;               /* IShellExtInit (i IUnknown) */
    const SheetVtbl *sheet;             /* IShellPropSheetExt */
    LONG ref;
};

#define EXT_FROM_SHEET(p) ((Ext *)((BYTE *)(p) - sizeof(void *)))

static HRESULT ext_qi(Ext *e, REFIID riid, void **out)
{
    if (guid_eq(riid, &IID_IUnknown_) || guid_eq(riid, &IID_IShellExtInit_))
        *out = &e->init;
    else if (guid_eq(riid, &IID_IShellPropSheetExt_))
        *out = &e->sheet;
    else {
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&e->ref);
    return S_OK;
}

static ULONG ext_release(Ext *e)
{
    LONG r = InterlockedDecrement(&e->ref);
    if (!r) {
        HeapFree(GetProcessHeap(), 0, e);
        InterlockedDecrement(&g_refs);
    }
    return (ULONG)r;
}

static HRESULT STDMETHODCALLTYPE i_qi(void *p, REFIID r, void **o) { return ext_qi(p, r, o); }
static ULONG STDMETHODCALLTYPE i_addref(void *p) { return (ULONG)InterlockedIncrement(&((Ext *)p)->ref); }
static ULONG STDMETHODCALLTYPE i_release(void *p) { return ext_release(p); }
static HRESULT STDMETHODCALLTYPE i_init(void *p, const void * f, void *d, HKEY k)
{
    (void)p; (void)f; (void)d; (void)k;
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE s_qi(void *p, REFIID r, void **o) { return ext_qi(EXT_FROM_SHEET(p), r, o); }
static ULONG STDMETHODCALLTYPE s_addref(void *p) { return (ULONG)InterlockedIncrement(&EXT_FROM_SHEET(p)->ref); }
static ULONG STDMETHODCALLTYPE s_release(void *p) { return ext_release(EXT_FROM_SHEET(p)); }

static int add_page(LPFNADDPROPSHEETPAGE add, LPARAM lp, const char *title, LPCDLGTEMPLATE tpl,
                    INT_PTR (CALLBACK *proc)(HWND, UINT, WPARAM, LPARAM))
{
    PROPSHEETPAGEA psp;
    HPROPSHEETPAGE h;

    ZeroMemory(&psp, sizeof psp);
    psp.dwSize = sizeof psp;
    psp.dwFlags = PSP_DLGINDIRECT | PSP_USETITLE | PSP_USECALLBACK;
    psp.hInstance = g_inst;
    psp.pResource = tpl;
    psp.pszTitle = title;
    psp.pfnDlgProc = (DLGPROC)proc;
    psp.pfnCallback = page_cb;
    h = CreatePropertySheetPageA(&psp);
    if (!h)
        return 0;
    InterlockedIncrement(&g_refs);      /* DLL zostaje, dopóki strona istnieje (PSPCB_RELEASE) */
    if (!add(h, lp)) {
        DestroyPropertySheetPage(h);
        return 0;
    }
    return 1;
}

static HRESULT STDMETHODCALLTYPE s_addpages(void *p, LPFNADDPROPSHEETPAGE add, LPARAM lp)
{
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_LISTVIEW_CLASSES };

    (void)p;
    if (!add_page(add, lp, "3D Driver", build_template(), page_proc))
        return E_FAIL;
    if (InitCommonControlsEx(&icc))
        add_page(add, lp, "Glide", glide_template(), glide_proc);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE s_replace(void *p, UINT id, LPFNADDPROPSHEETPAGE f, LPARAM l)
{
    (void)p; (void)id; (void)f; (void)l;
    return E_NOTIMPL;
}

static const InitVtbl k_init = { i_qi, i_addref, i_release, i_init };
static const SheetVtbl k_sheet = { s_qi, s_addref, s_release, s_addpages, s_replace };

/* Fabryka klasy (obiekt statyczny). */
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(void *);
    ULONG (STDMETHODCALLTYPE *Release)(void *);
    HRESULT (STDMETHODCALLTYPE *CreateInstance)(void *, IUnknown *, REFIID, void **);
    HRESULT (STDMETHODCALLTYPE *LockServer)(void *, BOOL);
} FactVtbl;
static const FactVtbl *g_fact_ptr;

static HRESULT STDMETHODCALLTYPE f_qi(void *p, REFIID r, void **o)
{
    if (guid_eq(r, &IID_IUnknown_) || guid_eq(r, &IID_IClassFactory_)) {
        *o = p;
        InterlockedIncrement(&g_refs);
        return S_OK;
    }
    *o = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE f_addref(void *p) { (void)p; InterlockedIncrement(&g_refs); return 2; }
static ULONG STDMETHODCALLTYPE f_release(void *p) { (void)p; InterlockedDecrement(&g_refs); return 1; }
static HRESULT STDMETHODCALLTYPE f_create(void *p, IUnknown *outer, REFIID r, void **o)
{
    Ext *e;
    HRESULT hr;

    (void)p;
    *o = NULL;
    if (outer)
        return CLASS_E_NOAGGREGATION;
    e = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *e);
    if (!e)
        return E_OUTOFMEMORY;
    e->init = &k_init;
    e->sheet = &k_sheet;
    e->ref = 1;
    InterlockedIncrement(&g_refs);
    hr = ext_qi(e, r, o);
    ext_release(e);
    return hr;
}
static HRESULT STDMETHODCALLTYPE f_lock(void *p, BOOL lock)
{
    (void)p;
    if (lock)
        InterlockedIncrement(&g_refs);
    else
        InterlockedDecrement(&g_refs);
    return S_OK;
}
static const FactVtbl k_fact = { f_qi, f_addref, f_release, f_create, f_lock };

__declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void **out)
{
    *out = NULL;
    if (!guid_eq(clsid, &CLSID_TridCfg))
        return CLASS_E_CLASSNOTAVAILABLE;
    g_fact_ptr = &k_fact;
    return f_qi(&g_fact_ptr, riid, out);
}

__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void)
{
    return g_refs ? S_FALSE : S_OK;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID res)
{
    (void)res;
    if (reason == DLL_PROCESS_ATTACH) {
        g_inst = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}
