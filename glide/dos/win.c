/*
 * glide2x.ovl: tryb ekranu i bufory (zastępuje ../win.c).
 *
 * Tryb ustawia BIOS karty (VESA, 16 bpp, pamięć liniowa), a całą pamięcią karty rządzi biblioteka: ekran od
 * początku, dalej drugi i trzeci bufor koloru, Z i pamięć obu TMU. Karta Voodoo 1 nie ruszała zwykłej karty
 * graficznej, więc po grSstWinClose gra zastaje tryb, który miała przedtem, razem z treścią i paletą.
 */
#include "dos.h"
#include "../cb.h"

#define DOS_LOW 1024                        /* bufor poniżej 1 MB na odpowiedzi BIOS-u */

double pow(double a, double b);

static struct {
    int open;
    DWORD next;                             /* pierwszy wolny bajt pamięci karty */
    int novsync;                            /* -1: nieznane */
    DWORD serial;
    unsigned long long last, frame;         /* ostatnia zamiana; długość odświeżenia w cyklach */
    int sw, sh, scaled, pback;
    struct g2_surf pres[2];
    WORD old_mode;                          /* tryb gry sprzed otwarcia */
} w;

static BYTE *low;                           /* DOS_LOW bajtów poniżej 1 MB */
static WORD low_seg;
static BYTE *saved;                         /* treść ekranu gry: 64 KB */
static BYTE pal[768];
static int shots;

/* ------------------------------------------------------------------- BIOS */

static DWORD bios(DWORD ax, DWORD bx, DWORD cx, int buf)
{
    struct dos_rm r;

    ZeroMemory(&r, sizeof r);
    r.eax = ax;
    r.ebx = bx;
    r.ecx = cx;
    if (buf)
        r.es = low_seg;
    dos_int(0x10, &r);
    return (r.eax & 0xFFFF) | r.ebx << 16;
}

static struct { WORD nr, w, h, pitch; } modes[32];
static int nmodes;

static int bios_modes(void)
{
    WORD list[128];
    const WORD *p;
    int i, n;

    if (nmodes)
        return 1;
    if (!low && !(low = dos_low(DOS_LOW, &low_seg))) {
        tgl_log("dos: brak pamięci poniżej 1 MB");
        return 0;
    }
    memset(low, 0, 512);
    memcpy(low, "VBE2", 4);
    if ((bios(0x4F00, 0, 0, 1) & 0xFFFF) != 0x004F || memcmp(low, "VESA", 4)) {
        tgl_log("dos: brak VESA");
        return 0;
    }
    p = (const WORD *)(*(WORD *)(low + 14) + ((DWORD)*(WORD *)(low + 16) << 4));
    for (n = 0; n < 127 && p[n] != 0xFFFF; n++)     /* spis może leżeć w tym samym buforze */
        list[n] = p[n];
    for (i = 0; i < n && nmodes < 32; i++) {
        memset(low, 0, 256);
        if ((bios(0x4F01, 0, list[i], 1) & 0xFFFF) != 0x004F)
            continue;
        if ((low[0] & 0x91) != 0x91 || low[25] != 16 || low[27] != 6 || low[31] != 5 || low[33] != 6)
            continue;                               /* grafika z pamięcią liniową, 5:6:5 */
        modes[nmodes].nr = list[i];
        modes[nmodes].pitch = *(WORD *)(low + 16);
        modes[nmodes].w = *(WORD *)(low + 18);
        modes[nmodes++].h = *(WORD *)(low + 20);
    }
    tgl_log("dos: trybów 16 bpp: %d", nmodes);
    return nmodes > 0;
}

/* Tryb dokładnie taki jak gry albo najmniejszy większy. */
static int pick(int wd, int ht)
{
    int i, b = -1;

    for (i = 0; i < nmodes; i++) {
        if (g2_cfg.scale && modes[i].h < 480)
            continue;
        if (modes[i].w >= wd && modes[i].h >= ht
            && (b < 0 || modes[i].w * modes[i].h < modes[b].w * modes[b].h))
            b = i;
    }
    return b;
}

static void save_screen(void)
{
    int i;

    if (!saved)
        saved = dos_alloc(0x10000);
    w.old_mode = (WORD)(bios(0x4F03, 0, 0, 0) >> 16);
    if (!w.old_mode)
        w.old_mode = (WORD)(bios(0x0F00, 0, 0, 0) & 0x7F);
    dos_outb(0x3C7, 0);
    for (i = 0; i < 768; i++)
        pal[i] = dos_inb(0x3C9);
    if (saved && (w.old_mode & 0x3FFF) <= 3)
        memcpy(saved, (void *)0xB8000, 0x8000);
    else if (saved && (w.old_mode & 0x3FFF) == 0x13)
        memcpy(saved, (void *)0xA0000, 0x10000);
}

static void restore_screen(void)
{
    WORD m = w.old_mode & 0x3FFF;
    int i;

    if (m < 0x100)
        bios(m, 0, 0, 0);
    else
        bios(0x4F02, w.old_mode & 0x7FFF, 0, 0);
    if (saved && m <= 3)
        memcpy((void *)0xB8000, saved, 0x8000);
    else if (saved && m == 0x13)
        memcpy((void *)0xA0000, saved, 0x10000);
    dos_outb(0x3C8, 0);
    for (i = 0; i < 768; i++)
        dos_outb(0x3C9, pal[i]);
}

/* ------------------------------------------------------------ pamięć karty */

static int surface(struct g2_surf *s, DWORD pitch, int ht, const char *what)
{
    DWORD fb, size, n = (pitch * (DWORD)ht + 4095) & ~4095u;

    tgl_hw_fb(&fb, &size);
    if (w.next + n > size) {
        tgl_log("win: %s: brak pamięci karty (%lu z %lu KB zajęte)", what, w.next >> 10, size >> 10);
        return 0;
    }
    s->off = w.next;
    s->pitch = pitch;
    s->mem = (BYTE *)fb + w.next;
    s->dd = s;                                  /* przydzielona: tylko o to pyta reszta kodu */
    w.next += n;
    tgl_log("win: %s: w karcie %06lx, pitch %lu", what, s->off, s->pitch);
    return 1;
}

int g2_win_extra(struct g2_surf *s, int wd, int ht, const char *what)
{
    return surface(s, ((DWORD)wd * 2 + 15) & ~15u, ht, what) && s->pitch == 2048;
}

void g2_win_poke(int create) { (void)create; }
void g2_win_passthru(int ours) { (void)ours; }

int g2_win_vblank(void)
{
    return w.open && dos_vblank();
}

/* Cykle procesora na jedno odświeżenie: od powrotu pionowego do następnego. */
static unsigned long long refresh(void)
{
    unsigned long long t0 = tgl_tsc(), lim = tgl_cyc_ms() * 100, t[2];
    int i;

    for (i = 0; i < 2; i++) {
        while (g2_win_vblank() && tgl_tsc() - t0 < lim)
            ;
        while (!g2_win_vblank() && tgl_tsc() - t0 < lim)
            ;
        t[i] = tgl_tsc();
    }
    return tgl_tsc() - t0 < lim ? t[1] - t[0] : tgl_cyc_ms() * 1000 / 60;
}

int g2_win_open(HWND hwnd, int wd, int ht, int nbuf, int naux)
{
    int m, i;
    DWORD pitch, spitch;

    (void)hwnd;
    ZeroMemory(&w, sizeof w);
    w.novsync = -1;
    w.serial = ~0u;
    if (!bios_modes() || (m = pick(wd, ht)) < 0)
        return 0;
    w.sw = modes[m].w;
    w.sh = modes[m].h;
    w.scaled = w.sw != wd || w.sh != ht;
    save_screen();
    if ((bios(0x4F02, modes[m].nr | 0x4000u, 0, 0) & 0xFFFF) != 0x004F) {
        tgl_log("win: BIOS odmówił trybu %x", modes[m].nr);
        return 0;
    }
    w.open = 1;
    /* Voodoo ma stały wiersz 2048 bajtów i część gier DOS-owych nie pyta o niego biblioteki. */
    spitch = modes[m].pitch;
    if (w.sw <= 1024 && spitch != 2048) {
        DWORD r = bios(0x4F06, 0, 1024, 0);

        spitch = (r & 0xFFFF) == 0x004F ? r >> 16 : 0;
        if (spitch != 2048) {
            tgl_log("dos: BIOS nie ustawił wiersza 2048 bajtów (%lx)", r);
            bios(0x4F02, modes[m].nr | 0x4000u, 0, 0);
            spitch = modes[m].pitch;
        }
    }
    g2_dos_hook(1);
    if (!dos_engine_on())
        goto fail;
    w.frame = refresh();
    g2.spare = g2.carry = 0;
    pitch = !w.scaled ? spitch : wd <= 1024 ? 2048 : ((DWORD)wd * 2 + 63) & ~63u;
    for (i = 0; w.scaled && i < 2; i++)
        if (!surface(&w.pres[i], spitch, w.sh, "bufor ekranu"))
            goto fail;
    nbuf = nbuf < 2 ? 2 : nbuf > G2_BUFS ? G2_BUFS : nbuf;
    for (i = 0; i < nbuf; i++)
        if (!surface(&g2.cb[i], pitch, ht, "bufor koloru")) {
            if (i < 2)
                goto fail;
            break;
        }
    g2.nbuf = i;
    g2.has_aux = 0;
    if (naux > 0) {
        if (!surface(&g2.z, pitch, ht, "bufor Z"))
            goto fail;
        g2.has_aux = 1;
    }
    for (i = 0; i < g2_cfg.tmus; i++)
        if (!surface(&g2.tm[i], 2048, 1024, "pamięć TMU"))
            goto fail;
    if (!tgl_list_open())
        goto fail;
    if (g2.nbuf == 2 && g2_cfg.bufs == 3 && g2_cfg.vsync && !w.scaled      /* jak w Windows: ../win.c */
        && w.next + (DWORD)ht * pitch + (5u << 19) <= 16u << 20 && surface(&g2.cb[2], pitch, ht, "trzeci bufor koloru")) {
        g2.nbuf = 3;
        g2.spare = 1;
    }
    g2.w = wd;
    g2.h = ht;
    g2.front = 0;
    g2.back = 1;
    tgl_log("win: %dx%d na ekranie %dx%d, buforów %d, Z %d, odświeżanie %lu us", wd, ht, w.sw, w.sh, g2.nbuf,
            g2.has_aux, (DWORD)(w.frame * 1000 / tgl_cyc_ms()));
    return 1;
fail:
    g2_win_close();
    return 0;
}

void g2_win_close(void)
{
    int i;

    if (!w.open)
        return;
    if (tgl_list.ok) {
        tgl_list_sync();
        if (w.novsync >= 0)
            tgl_hw_novsync(0);
        tgl_list_close();
    }
    dos_engine_off();
    restore_screen();
    g2_dos_hook(0);
    for (i = 0; i < G2_BUFS; i++)
        ZeroMemory(&g2.cb[i], sizeof g2.cb[i]);
    for (i = 0; i < G2_TMUS; i++)
        ZeroMemory(&g2.tm[i], sizeof g2.tm[i]);
    ZeroMemory(&g2.z, sizeof g2.z);
    ZeroMemory(&g2.stage, sizeof g2.stage);
    ZeroMemory(&g2.xc, sizeof g2.xc);
    ZeroMemory(&g2.zcopy, sizeof g2.zcopy);
    g2.zread = 0;
    g2.gamma = 0;
    ZeroMemory(&w, sizeof w);
}

void g2_win_detach(void) { g2_win_close(); }

/* -------------------------------------------------------------- jasność */

/* Tablica DAC działa w 16 bpp po włączeniu SR99 bitu 0 i ma wtedy 8 bitów na składową (docs/09). Zapis w czasie
 * powrotu pionowego, bo w trakcie wyświetlania daje białe kropki. */
void g2_win_ramp(DWORD n, const FxU32 *r, const FxU32 *g, const FxU32 *b)
{
    volatile BYTE *m = dos_mmio();
    unsigned long long t0;
    DWORD i;

    if (!w.open)
        return;
    dos_vga_wr(0x3C4, 0x99, dos_vga_rd(0x3C4, 0x99) | 1);
    t0 = tgl_tsc();
    while (g2_win_vblank() && tgl_tsc() - t0 < w.frame * 2)
        ;
    while (!g2_win_vblank() && tgl_tsc() - t0 < w.frame * 2)
        ;
    m[0x3C8] = 0;
    for (i = 0; i < n && i < 256; i++) {
        m[0x3C9] = (BYTE)(r[i] > 255 ? 255 : r[i]);
        m[0x3C9] = (BYTE)(g[i] > 255 ? 255 : g[i]);
        m[0x3C9] = (BYTE)(b[i] > 255 ? 255 : b[i]);
    }
    g2.gamma = -1.f;
}

static void curve(FxU32 *v, float gamma)
{
    int i;

    for (i = 0; i < 256; i++)
        v[i] = (FxU32)(pow(i / 255.0, 1.0 / gamma) * 255.0 + 0.5);
}

void g2_win_gamma(float gamma)
{
    static FxU32 v[256];

    if (gamma == g2.gamma || !w.open)
        return;
    curve(v, gamma);
    g2_win_ramp(256, v, v, v);
    g2.gamma = gamma;
}

static float env_gamma(const char *name, float def)
{
    const char *s = dos_env(name);
    float v = s ? (float)atof(s) : 0;

    return v >= 0.1f && v <= 10.f ? v : def;
}

static void first_gamma(void)
{
    static const char *const name[3] = { "SST_RGAMMA", "SST_GGAMMA", "SST_BGAMMA" };
    static FxU32 v[3][256];
    float all = env_gamma("SST_GAMMA", 1.3f);
    int k;

    if (g2_cfg.gamma) {
        g2_win_gamma(g2_cfg.gamma < 10 ? 0.1f : (float)g2_cfg.gamma / 100.f);
        return;
    }
    for (k = 0; k < 3; k++)
        curve(v[k], env_gamma(name[k], all));
    g2_win_ramp(256, v[0], v[1], v[2]);
}

/* ---------------------------------------------------------------- klatki */

static void stretch(const struct g2_surf *s)
{
    g2_cb_stretch(&w.pres[w.pback], w.sw, w.sh, s, g2.w, g2.h, 1);
    w.pback = !w.pback;
}

void g2_win_show(void)
{
    first_gamma();
    if (w.scaled)
        stretch(&g2.cb[g2.front]);
    g2_sync();
    tgl_hw_set_start(w.scaled ? w.pres[!w.pback].off : g2.cb[g2.front].off);
    g2.t0 = GetTickCount();
}

/* Klatka do C:\TRIDTEST\GLSHOT.IMG, jak w Windows (tests/shots.py). */
static void shot(void)
{
    struct { DWORD frame; WORD w, h; } hd = { g2.frame, (WORD)(w.scaled ? w.sw : g2.w), (WORD)(w.scaled ? w.sh : g2.h) };
    const struct g2_surf *s = w.scaled ? &w.pres[!w.pback] : &g2.cb[g2.back];
    HANDLE f = CreateFileA(TGL_DIR "\\GLSHOT.IMG", GENERIC_WRITE, 0, NULL, shots ? OPEN_ALWAYS : CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    static WORD row[2048];
    DWORD n;
    int y;

    if (f == INVALID_HANDLE_VALUE)
        return;
    g2_sync();
    SetFilePointer(f, 0, NULL, FILE_END);
    WriteFile(f, &hd, sizeof hd, &n, NULL);
    for (y = 0; y < hd.h; y++) {
        CopyMemory(row, s->mem + (DWORD)y * s->pitch, (size_t)hd.w * 2);
        WriteFile(f, row, (DWORD)hd.w * 2, &n, NULL);
    }
    CloseHandle(f);
    shots++;
}

void g2_win_swap(int interval, int bufs)
{
    g2_cb_post();
    if (w.scaled)
        stretch(&g2.cb[g2.back]);
    if (g2_cfg.shot > 0 && shots < 12 && g2.frame % (DWORD)g2_cfg.shot == (DWORD)g2_cfg.shot - 1)
        shot();
    if (w.novsync != !(interval > 0)) {
        w.novsync = !(interval > 0);
        tgl_hw_novsync(w.novsync);
    }
    if (interval > 1 && w.last)
        while (tgl_tsc() - w.last < w.frame * (unsigned)(interval - 1))
            ;
    tgl_flip_bufs = w.scaled ? 2 : bufs;
    tgl_list_flip_after(w.scaled ? w.pres[!w.pback].off : g2.cb[g2.back].off);
    tgl_prof_frame();
    w.last = tgl_tsc();
}

DWORD g2_win_line(void)
{
    unsigned long long d = tgl_tsc() - w.last;

    return w.open && w.frame ? (DWORD)(d % w.frame * (DWORD)w.sh / w.frame) : 0;
}
