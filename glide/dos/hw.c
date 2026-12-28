/*
 * glide2x.ovl: układ w trybie MS-DOS (zastępuje gl/hw.c, te same funkcje i ta sama umowa).
 *
 * Rozpoznanie na Tecrze (docs-pl/43, V7): układ wykonuje listy komend wprost ze zwykłej pamięci, bez apertury
 * AGP, ale czyta ją z pominięciem pamięci podręcznej procesora. Lista powstaje więc w zwykłym buforze, a do
 * bufora układu trafia zapisami movntps, które pamięć podręczną omijają. Bufor układu nie może w niej wcześniej
 * leżeć: po przydziale czyści ją jeden WBINVD i nikt potem tego bufora nie czyta. Potrzebny jest do tego
 * pierścień 0, a adres liniowy ma być fizyczny: tak uruchamia gry DOS/4GW bez EMM386. Procesor bez SSE
 * (Pentium II) kopiuje listę inaczej, patrz to_chip().
 *
 * Innych programów nie ma, więc bez blokad, właściciela silnika i wątku: klatkę kończy samo grBufferSwap. W oknie DOS
 * pod Windows układ też jest cały nasz, dopóki gra ma ekran (hw.win i vm.c).
 */
#include "dos.h"
#include "../../hal/tridicd.h"

#define LIST_NOP   0xFF800000u
#define LIST_SLACK 64u
#define SEG_WORDS  0x8000u                  /* 128 KB: tyle najwyżej w jednej liście */
#define SEGS       2
#define KEEP       15                       /* tyle wpisów ma init[] w dos_engine_on() */

struct tgl_list tgl_list;
DWORD tgl_list_epoch, tgl_done_epoch;
volatile LONG tgl_kq;
volatile int tgl_flip_wait;
int tgl_flip_bufs = 2;
struct tgl_prof tgl_prof;

static struct {
    int state;                              /* 0: nie sprawdzone, 1: jest, -1: brak */
    DWORD mm_phys, fb_phys, size;
    volatile BYTE *mmio;
    BYTE *fb;
    int on;
    unsigned long long cyc_ms;
    BYTE old[6], gamma, bus;                /* rejestry sprzed włączenia silnika */
    DWORD *list, *seg[SEGS];                /* lista w budowie i bufory, które czyta układ */
    int cur, cut;
    DWORD flip;                             /* początek obrazu po tej klatce, | 1 */
    int flip_acc;
    int late;                               /* ile razy z rzędu układ nie skończył na czas */
    DWORD kicks, waits;
    int sse;                                /* kopiować listę przez movntps */
    int win;                                /* okno DOS pod Windows (vm.c) */
    DWORD words, phys[SEGS];                /* wielkość bufora list i jego adres dla układu */
    BYTE *page[SEGS][SEG_WORDS / 1024];     /* pod Windows bufor leży w porozrzucanych stronach */
    DWORD keep[KEEP];                       /* rejestry sterownika Windows na czas gry */
    unsigned long long copy_cyc, copy_words;
} hw;

static TRIDICD icd;                         /* tego samego opisu układu używa ../hang.c */
static BYTE g_area[0x100];

BYTE *dos_mmio(void) { return (BYTE *)hw.mmio; }
#ifdef DOS_FAKE                                 /* GLIDE.INI: fakehang=N: co N-ta lista zatrzymuje atrapę układu */
static int fake_hang, fake_dead;                /* fakedead=1: reset z ../hang.c jej nie rusza */
DWORD tgl_hw_rd(DWORD reg)
{
    if (reg == TRIDICD_R_LIST && !fake_dead && hw.mmio[0x3D4] == 0x3A && hw.mmio[0x3D5] == 0x30) {
        hw.mmio[0x3D4] = 0;
        *(volatile DWORD *)(hw.mmio + reg) = 0;
    }
    return *(volatile DWORD *)(hw.mmio + reg);
}
#else
DWORD tgl_hw_rd(DWORD reg) { return *(volatile DWORD *)(hw.mmio + reg); }
#endif
void tgl_hw_wr(DWORD reg, DWORD v) { *(volatile DWORD *)(hw.mmio + reg) = v; }
unsigned long long tgl_cyc_ms(void) { return hw.cyc_ms; }
int tgl_hw_enter(void) { return hw.on ? TGL_HW_OK : TGL_HW_NONE; }
void tgl_hw_leave(void) {}
void tgl_hw_init(void) {}
DWORD tgl_hw_cmd2d_extra(void) { return 0x10000u; }

/* ------------------------------------------------------------- rozpoznanie */

static DWORD pci(int bus, int dev, int fn, int reg)
{
    if (hw.win)
        return vm_pci(bus, dev, fn, reg);
    dos_outd(0xCF8, 0x80000000u | (DWORD)bus << 16 | (DWORD)dev << 11 | (DWORD)fn << 8 | (DWORD)reg);
    return dos_ind(0xCFC);
}

static void pci_wr(int bus, int dev, int fn, int reg, DWORD v)
{
    dos_outd(0xCF8, 0x80000000u | (DWORD)bus << 16 | (DWORD)dev << 11 | (DWORD)fn << 8 | (DWORD)reg);
    dos_outd(0xCFC, v);
}

static DWORD cr0(void)
{
    DWORD v;
    __asm__ __volatile__("movl %%cr0, %0" : "=r"(v));
    return v;
}

/* Cykle procesora na milisekundę: zegar ACPI w mostku ICH2-M (3,579545 MHz, tylko odczyt), którego gra nie
 * przestawia; bez niego dwa takty zegara BIOS-u. */
static unsigned long long calibrate(void)
{
    DWORD pm = 0, a, n = 0;
    unsigned long long t0, t;

    if (pci(0, 31, 0, 0) == 0x244C8086u && (pci(0, 31, 0, 0x44) & 0x10))
        pm = (pci(0, 31, 0, 0x40) & 0xFF80u) + 8;
    if (pm) {
        a = dos_ind((WORD)pm);
        t0 = tgl_tsc();
        do {
            n = (dos_ind((WORD)pm) - a) & 0xFFFFFF;
            t = tgl_tsc() - t0;
        } while (n < 14318 && t < 40000000);
        if (n >= 14318)
            return t * 3579545u / 1000u / n;
    }
    {
        volatile DWORD *tick;

        __asm__("movl $0x46C, %0" : "=r"(tick));        /* licznik BIOS-u, 18,2 na sekundę */

        t0 = tgl_tsc();
        for (a = *tick; *tick == a && tgl_tsc() - t0 < 1000000000u;)
            ;
        t0 = tgl_tsc();
        for (a = *tick; *tick - a < 2 && (t = tgl_tsc() - t0) < 1000000000u;)
            ;
        return (tgl_tsc() - t0) / 110;
    }
}

static int find(void)
{
    int bus, dev;
    WORD cs;
    DWORD a, b, c, d;

    hw.win = dos_windows();
    if (hw.win && (!GetPrivateProfileIntA("glide", "windows", 1, G2_INI) || !vm_vds())) {
        tgl_log("dos: okno DOS w Windows: Glide wyłączone w GLIDE.INI albo brak VDS");
        return 0;
    }
    __asm__ __volatile__("movw %%cs, %0" : "=r"(cs));
    if (!hw.win && (cs & 3 || (cr0() & 0x80000000u))) {      /* EMM386 albo inny nadzorca pamięci */
        tgl_log("dos: CS %04x: program nie ma pierścienia 0 bez stronicowania (EMM386?)", cs);
        return 0;
    }
    __asm__ __volatile__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
    hw.sse = (d & 0x03000000u) == 0x03000000u   /* FXSR i SSE; GLIDE.INI: sse=0 udaje Pentium II */
          && GetPrivateProfileIntA("glide", "sse", 1, G2_INI);
    if (hw.win && !hw.sse) {                    /* WBINVD tylko w pierścieniu 0 */
        tgl_log("dos: procesor bez SSE, pod Windows Glide nie działa");
        return 0;
    }
#ifdef DOS_FAKE                                 /* próby w emulatorze: karta VGA z QEMU, rejestry w pamięci */
    for (dev = 0; dev < 32; dev++)
        if (pci(0, dev, 0, 0) == 0x11111234u) {
            hw.size = 16u << 20;
            hw.fb = dos_map(pci(0, dev, 0, 0x10) & ~15u, hw.size);
            hw.mmio = dos_alloc(0x10000);
            tgl_hw_wr(TRIDICD_R_ENGINE, 0x84AA8AFFu);
            tgl_hw_wr(TRIDICD_R_STATUS, 4);
            hw.cyc_ms = calibrate();
            fake_hang = GetPrivateProfileIntA("glide", "fakehang", 0, G2_INI);
            fake_dead = GetPrivateProfileIntA("glide", "fakedead", 0, G2_INI);
            tgl_log("dos: PRÓBA bez układu, procesor %lu MHz", (DWORD)hw.cyc_ms / 1000);
            return 1;
        }
#endif
    for (bus = 0; bus < 4; bus++)
        for (dev = 0; dev < 32; dev++) {
            if (pci(bus, dev, 0, 0) != 0x99101023u)
                continue;
            hw.fb_phys = pci(bus, dev, 0, 0x10) & ~15u;
            hw.mm_phys = pci(bus, dev, 0, 0x14) & ~15u;
            if (!hw.win)
                pci_wr(bus, dev, 0, 4, (pci(bus, dev, 0, 4) & 0xFFFF) | 7); /* pamięć, porty, bus master */
            hw.size = 16u << 20;
            hw.fb = dos_map(hw.fb_phys, hw.size);
            hw.mmio = dos_map(hw.mm_phys, 0x10000);
            hw.cyc_ms = calibrate();
            tgl_log("dos: karta na %d:%d, pamięć %08lx, rejestry %08lx, procesor %lu MHz%s", bus, dev, hw.fb_phys,
                    hw.mm_phys, (DWORD)hw.cyc_ms / 1000, hw.win ? ", okno DOS w Windows" : "");
            return hw.fb && hw.mmio && hw.cyc_ms;
        }
    tgl_log("dos: brak karty 1023:9910");
    return 0;
}

int dos_probe(void)
{
    g2_dos_start();
    if (!hw.state)
        hw.state = find() ? 1 : -1;
    return hw.state > 0;
}

/* --------------------------------------------------------- rejestry i silnik */

BYTE dos_vga_rd(WORD port, BYTE idx)
{
    hw.mmio[port] = idx;
    return hw.mmio[port + 1];
}

void dos_vga_wr(WORD port, BYTE idx, BYTE v)
{
    hw.mmio[port] = idx;
    hw.mmio[port + 1] = v;
}

int dos_vblank(void)
{
#ifdef DOS_FAKE
    return dos_inb(0x3DA) >> 3 & 1;
#else
    return hw.mmio[0x3DA] >> 3 & 1;
#endif
}

static const BYTE cr_used[6] = { 0x55, 0x36, 0x21, 0x3A, 0x2A, 0x62 };

/* Odwrotność początku dos_engine_on(): BIOS karty zna tylko porty VGA. */
static void mmio_off(void)
{
    int i;

    for (i = sizeof cr_used - 1; i >= 0; i--)
        dos_vga_wr(0x3D4, cr_used[i], hw.old[i]);
    dos_vga_wr(0x3C4, 0x99, hw.gamma);          /* bez tablicy gammy, inaczej 16 bpp z BIOS-u ma złe barwy */
    dos_vga_wr(0x3C4, 0x0E, 0x80);
    dos_vga_wr(0x3C4, 0x11, 0x92);
    dos_vga_wr(0x3D4, 0x39, dos_vga_rd(0x3D4, 0x39) & ~1);
}

/* MMIO i silnik po ustawieniu trybu przez BIOS. Wartości startowe jak przy wybudzaniu Windows (docs/03). */
static const struct { WORD r; DWORD v; } init[KEEP] = {
        { 0x2804, 0x19980824 }, { 0x2F70, 0x46455858 }, { 0x2F74, 0x41584998 },
        { 0x2F00, 0 }, { 0x2F04, 0x80000800 }, { 0x2F08, 0x00550200 },              /* bez kolejki zapisów */
        { 0x2F40, 1 }, { 0x2F44, 0x00830097 }, { 0x2F48, 0x0087009F }, { 0x2F4C, 0x00BF0003 }, { 0x2F50, 0xF00B6C1B },
        { 0x2368, 0 }, { 0x236C, 0x10000000 },
        { 0x2C1C, 0 }, { 0x2C20, 0 },                                               /* przesunięcie Z, patrz niżej */
    };

/* Pod Windows ekran przechodzi do okna DOS dopiero po zmianie trybu, a do tego czasu rejestry ma włączone sterownik
 * Windows. BIOS wyłącza je przy ustawianiu trybu, więc milczące rejestry znaczą, że karta jest nasza. */
static int vm_screen(void)
{
    unsigned long long t0 = tgl_tsc();
    DWORD v;

    while ((v = tgl_hw_rd(TRIDICD_R_ENGINE)) != 0xFFFFFFFFu)
        if (tgl_tsc() - t0 > hw.cyc_ms * 2000) {
            tgl_log("dos: Windows nie oddał ekranu, 2800 %08lx", v);
            return 0;
        }
    tgl_log("dos: ekran przejęty od Windows po %lu ms", (DWORD)((tgl_tsc() - t0) / hw.cyc_ms));
    return 1;
}

int dos_engine_on(void)
{
    /* Reset silnika 3D, ta sama kolejność co w ../hang.c. Po starcie komputera układ ma przypadkowy stan, którego nie
     * ustawia żaden znany rejestr: trójkąty o zmiennej głębi rysowały w trybie Z tylko krawędzie, dopóki układu nie
     * przestawił jakiś program 3D w Windows (docs/43). Przypadkowe są też 0x2C1C i 0x2C20, które układ dodaje do Z mimo
     * zgaszonego bitu 12 w 0x2C00. */
    static const BYTE reset[][2] = { { 0x3A, 0x34 }, { 0x3A, 0x30 }, { 0x36, 0x98 }, { 0x36, 0x98 }, { 0x3A, 0x34 }, { 0x3A, 0x30 } };
    unsigned long long t0;
    unsigned i;

    if (hw.on)
        return 1;
#ifdef DOS_FAKE
    hw.on = 1;
    return 1;
#endif
    if (hw.win && !vm_screen())
        return 0;
    dos_outb(0x3C4, 0x0B);                      /* odczyt SR0B: nowe znaczenie SR0D i SR0E */
    dos_inb(0x3C5);
    dos_outb(0x3C4, 0x0E); dos_outb(0x3C5, 0x80);
    dos_outb(0x3C4, 0x11); dos_outb(0x3C5, 0x92);
    dos_outb(0x3D4, 0x39); dos_outb(0x3D5, dos_inb(0x3D5) | 1);
    for (i = 0; i < sizeof cr_used; i++)
        hw.old[i] = dos_vga_rd(0x3D4, cr_used[i]);
    hw.gamma = dos_vga_rd(0x3C4, 0x99);
    dos_vga_wr(0x3D4, 0x55, (hw.old[0] & ~0x40) | 0x80);
    dos_vga_wr(0x3D4, 0x36, 0x80);              /* przedtem rejestry od 0x2100 czytają się jako same jedynki */
    for (t0 = tgl_tsc(); tgl_hw_rd(TRIDICD_R_ENGINE) == 0xFFFFFFFFu;)
        if (tgl_tsc() - t0 > hw.cyc_ms * 20) {
            tgl_log("dos: rejestry %08lx milczą", hw.mm_phys);
            mmio_off();
            return 0;
        }
    hw.bus = hw.mmio[0x2126];
    for (i = 0; i < KEEP; i++)
        hw.keep[i] = tgl_hw_rd(init[i].r);
    for (i = 0; i < sizeof reset / sizeof reset[0]; i++)
        dos_vga_wr(0x3D4, reset[i][0], reset[i][1]);
    dos_vga_wr(0x3D4, 0x36, 0x80);
    dos_vga_wr(0x3D4, 0x21, hw.old[2] | 0x20);
    dos_vga_wr(0x3D4, 0x3A, hw.old[3] | 0x30);
    dos_vga_wr(0x3D4, 0x2A, hw.old[4] | 0x40);
    dos_vga_wr(0x3D4, 0x62, hw.old[5] | 0x40);
    hw.mmio[0x2126] = 1;
    for (i = 0; i < KEEP; i++)
        tgl_hw_wr(init[i].r, init[i].v);
    hw.on = 1;
    return 1;
}

void dos_engine_off(void)
{
    if (!hw.on)
        return;
#ifdef DOS_FAKE
    hw.on = 0;
    return;
#endif
    tgl_hw_wr(0x2368, 0);
    if (hw.win) {
        int i;

        for (i = 0; i < KEEP; i++)
            if (init[i].r != 0x2368 && init[i].r != 0x2F00)
                tgl_hw_wr(init[i].r, hw.keep[i]);
    }
    tgl_hw_wr(0x216C, 0x04000000u);             /* początek obrazu znowu z CRTC */
    hw.mmio[0x2126] = hw.bus;
    mmio_off();
    hw.on = 0;
}

/* movntps wymaga zgody systemu (CR4.OSFXSR); w DOS-ie nikt poza nami jej nie daje. */
static void sse_on(void)
{
    if (!hw.sse)
        return;
    __asm__ __volatile__("movl %%cr4, %%eax; orl $0x200, %%eax; movl %%eax, %%cr4" : : : "eax");
}

int tgl_hw_open(void)
{
    return dos_probe() && hw.on;
}

void tgl_hw_close(void)
{
    if (!hw.on)
        return;
    tgl_list_close();
}

int tgl_hw_fb(DWORD *base, DWORD *size)
{
    *base = (DWORD)hw.fb;
    *size = hw.size;
    return hw.state > 0;
}

/* ../hang.c dostaje opis układu tą samą drogą co w Windows. */
LPVOID WINAPI d_MapViewOfFile(HANDLE h, DWORD acc, DWORD hi, DWORD lo, SIZE_T n)
{
    int i;

    (void)h; (void)acc; (void)hi; (void)lo; (void)n;
    icd.magic = TRIDICD_MAGIC;
    icd.version = TRIDICD_VERSION;
    icd.size = sizeof icd;
    icd.g_flat = (DWORD)g_area;
    *(DWORD *)(g_area + 0x62) = 0x04000000u;    /* rejestry VGA przez MMIO */
    icd.mmio = (DWORD)hw.mmio;
    icd.fb = (DWORD)hw.fb;
    icd.fb_size = hw.size;
    icd.list_n = hw.win ? 0 : SEGS;             /* w stronach z vm.c nie ma czego czytać po kolei */
    icd.list_size = SEG_WORDS * 4;
    for (i = 0; i < SEGS; i++)
        icd.list_lin[i] = icd.list_agp[i] = (DWORD)hw.seg[i];
    return &icd;
}

/* ------------------------------------------------------------------ czekanie */

static int hw_wait(DWORD reg, DWORD mask, DWORD want, DWORD ms)
{
    unsigned long long t0 = tgl_tsc(), lim = hw.cyc_ms * ms;

    while ((tgl_hw_rd(reg) & mask) != want)
        if (tgl_tsc() - t0 > lim)
            return -1;
    return 0;
}

static int engine_idle(void)
{
    return !(tgl_hw_rd(TRIDICD_R_LIST) & TRIDICD_LIST_BUSY)
        && !(tgl_hw_rd(TRIDICD_R_STATUS) & TRIDICD_ST_QUEUED)
        && (tgl_hw_rd(TRIDICD_R_ENGINE) & TRIDICD_ENG_IDLE) == TRIDICD_ENG_IDLE;
}

/* Trzy odczyty „bezczynny” z rzędu, jak w Windows. Gdy układ stoi mimo resetów (../hang.c), czekamy już tylko
 * chwilę: gra traci obraz, ale daje się normalnie zamknąć. */
static int list_idle(DWORD ms)
{
    unsigned long long t0 = tgl_tsc(), lim = hw.cyc_ms * (hw.late < 3 ? ms : 5);
    int ok = 0;

    if (!hw.on)
        return 0;
    while (ok < 3) {
        ok = engine_idle() ? ok + 1 : 0;
        /* przerwanie (agent sieciowy przy zrzucie ekranu) potrafi zabrać ponad sekundę, stąd drugi odczyt */
        if (!ok && tgl_tsc() - t0 > lim && !engine_idle()) {
            if (hw.late++ >= 3)
                return -1;
            tgl_log("hw: lista nie skończyła się w %lu ms: 2120 %08lx 2370 %08lx 2800 %08lx", ms,
                    tgl_hw_rd(TRIDICD_R_STATUS), tgl_hw_rd(TRIDICD_R_LIST), tgl_hw_rd(TRIDICD_R_ENGINE));
            return -1;
        }
    }
    hw.late = 0;
    tgl_done_epoch = tgl_list_epoch;
    if (tgl_flip_wait) {                        /* dwa bufory: rysujemy dopiero po zmianie obrazu */
        hw_wait(TRIDICD_R_STATUS, 4, 4, 50);
        tgl_flip_wait = 0;
    }
    return 0;
}

int tgl_list_idle(DWORD ms) { return list_idle(ms); }

/* ------------------------------------------------------------ listy komend */

static void begin(void)
{
    DWORD lim = (DWORD)tgl_cfg.listkb * 256u;

    tgl_list.base = tgl_list.p = hw.list;
    tgl_list.cap = tgl_list.base + hw.words - LIST_SLACK;
    tgl_list.end = tgl_list.base + (lim < hw.words - LIST_SLACK ? lim : hw.words - LIST_SLACK);
    tgl_list.fresh = 1;
    tgl_list.owner = NULL;
    tgl_list.serial++;
    hw.cut = 0;
}

/* Pod Windows: bufory układu ze stron przypiętych w pamięci. Zamiast WBINVD wypycha je z pamięci podręcznej osiem razy
 * większy, dwa razy zapisany obszar. */
static int vm_open(void)
{
    void *m;

    if (!hw.list && !(hw.list = dos_alloc(SEG_WORDS * 4)))
        return 0;
    hw.words = vm_lists(SEGS, SEG_WORDS / 1024, hw.page[0], hw.phys) * 1024;
    if (!hw.words)
        return 0;
    if ((m = dos_alloc(2u << 20)) == NULL) {
        vm_lists_free();
        return 0;
    }
    memset(m, 0, 2u << 20);
    dos_free(m);
    return 1;
}

int tgl_list_open(void)
{
    int i;

    if (tgl_list.ok)
        return 1;
    if (!hw.on)
        return 0;
    if (hw.win && !vm_open()) {
        tgl_log("dos: brak pamięci na listy");
        return 0;
    }
    if (!hw.list) {
        BYTE *m = dos_alloc((SEGS + 1) * SEG_WORDS * 4);

        if (!m) {
            tgl_log("dos: brak pamięci na listy");
            return 0;
        }
        hw.list = (DWORD *)m;
        for (i = 0; i < SEGS; i++)
            hw.phys[i] = (DWORD)(hw.seg[i] = (DWORD *)(m + (i + 1) * SEG_WORDS * 4));
        hw.words = SEG_WORDS;
    }
    if (!hw.win) {
        sse_on();
        __asm__ __volatile__("wbinvd" : : : "memory");
    }
    hw.cur = hw.flip_acc = hw.late = 0;
    hw.flip = 0;
    tgl_flip_wait = 0;
    hw.kicks = hw.waits = 0;
    hw.copy_cyc = hw.copy_words = 0;
    ZeroMemory(&tgl_prof, sizeof tgl_prof);
    tgl_list.ok = 1;
    begin();
    tgl_log("dos: listy pod %08lx i %08lx, po %lu KB", hw.phys[0], hw.phys[1], hw.words >> 8);
    return 1;
}

void tgl_list_close(void)
{
    if (!tgl_list.ok)
        return;
    tgl_list_sync();
    tgl_log("dos: uruchomień list %lu, z czekaniem na układ %lu", hw.kicks, hw.waits);
    if (hw.kicks)
        tgl_log("dos: kopiowanie list (%s): średnio %lu B w %lu ns", hw.sse ? "SSE" : "WBINVD",
                (DWORD)(hw.copy_words * 4 / hw.kicks), (DWORD)(hw.copy_cyc * 1000000u / hw.cyc_ms / hw.kicks));
    if (hw.win)
        vm_lists_free();
    ZeroMemory(&tgl_list, sizeof tgl_list);
}

/* Bufor układu omija pamięć podręczną: tylko pełne zapisy po 16 bajtów, nigdy odczyt. Bez SSE (Pentium II)
 * zwykła kopia, a potem WBINVD wypycha całą pamięć podręczną: na Tecrze 150 us zamiast 29 us na listę 18 KB.
 * Kopia przy CR0.CD = 1, która omija ją bez czyszczenia, trwała tam 470 us. */
static void to_chip(DWORD *d, const DWORD *s, DWORD words)
{
    DWORD n = words >> 2;

    if (!hw.sse) {
        __asm__ __volatile__("rep movsl\n\twbinvd" : "+D"(d), "+S"(s), "+c"(words) : : "memory");
        return;
    }
    __asm__ __volatile__("1: movaps (%1), %%xmm0\n\t"
                         "movntps %%xmm0, (%0)\n\t"
                         "addl $16, %1\n\t"
                         "addl $16, %0\n\t"
                         "decl %2\n\t"
                         "jnz 1b\n\t"
                         "sfence"
                         : "+r"(d), "+r"(s), "+r"(n) : : "memory", "cc");
}

static int flush(void)
{
    DWORD n = (DWORD)(tgl_list.p - tgl_list.base);
    unsigned long long t;

    if (!tgl_list.ok)
        return TGL_HW_NONE;
    if (!n) {
        if (hw.cut)
            begin();
        return TGL_HW_OK;
    }
    while (n & 3)
        tgl_list.base[n++] = LIST_NOP;
    t = tgl_tsc();
    if (hw.win) {
        DWORD k;

        for (k = 0; k < n; k += 1024)
            to_chip((DWORD *)hw.page[hw.cur][k / 1024], tgl_list.base + k, n - k < 1024 ? n - k : 1024);
    } else {
        to_chip(hw.seg[hw.cur], tgl_list.base, n);
    }
    hw.copy_cyc += tgl_tsc() - t;
    hw.copy_words += n;
    if (!engine_idle())
        hw.waits++;
    if (list_idle(1000)) {                      /* reset zrobił już g2_hang (przez tgl_log) */
        begin();
        return TGL_HW_TIMEOUT;
    }
    tgl_hw_wr(0x236C, 0x10000000u);
    tgl_hw_wr(0x234C, ((n * 4 >> 3) - 1) << 13);
    tgl_hw_wr(0x2350, hw.phys[hw.cur]);
    tgl_hw_wr(0x2354, 0);
    tgl_hw_wr(0x2368, 0xA0001u);
    hw.kicks++;
#ifdef DOS_FAKE
    if (fake_hang && hw.kicks % fake_hang == 0)
        tgl_hw_wr(TRIDICD_R_LIST, TRIDICD_LIST_BUSY);
#endif
    tgl_list_epoch++;
    hw.cur = (hw.cur + 1) % SEGS;
    begin();
    return TGL_HW_OK;
}

int tgl_list_flush(void) { return flush(); }

int tgl_list_room(DWORD words)
{
    if (tgl_list.p + words <= tgl_list.end)
        return TGL_HW_OK;
    if (tgl_list.ok && !hw.cut && tgl_list.end < tgl_list.cap && !engine_idle()) {
        DWORD step = (DWORD)tgl_cfg.listkb * 256u;

        tgl_list.end = (DWORD)(tgl_list.cap - tgl_list.end) > step ? tgl_list.end + step : tgl_list.cap;
        tgl_prof.extend++;
        if (tgl_list.p + words <= tgl_list.end)
            return TGL_HW_OK;
    }
    return flush();
}

int tgl_list_room_big(DWORD words)
{
    if (!tgl_list.ok || hw.cut || tgl_list.p + words > tgl_list.cap) {
        int r = flush();

        if (r != TGL_HW_OK)
            return r;
        if (!tgl_list.ok || tgl_list.p + words > tgl_list.cap)
            return TGL_HW_NONE;
    }
    if (tgl_list.p + words > tgl_list.end)
        tgl_list.end = tgl_list.p + words;
    return TGL_HW_OK;
}

void tgl_list_after_clear(void) { tgl_list_kick_idle(); }

int tgl_list_kick_idle(void)
{
    return tgl_list.ok && tgl_list.p != tgl_list.base && engine_idle() ? flush() : TGL_HW_OK;
}

void tgl_list_sync(void)
{
    if (tgl_list.ok) {
        flush();
        list_idle(1000);
    }
}

void tgl_list_take_slow(void) {}
void tgl_list_handoff(void) {}
void tgl_flip_watch(void) {}
void tgl_list_cut_flip(void) {}

/* Klatka narysowana: jej bufor na ekran. Nie ma wątku, który zrobiłby to później, a gra może po zamianie długo
 * nie wołać Glide (ekran menu), więc czekamy tu na układ. */
void tgl_list_flip_after(DWORD off)
{
    tgl_list_sync();
    if (tgl_flip_bufs >= 3 && hw.flip_acc)
        hw_wait(TRIDICD_R_STATUS, 4, 4, 50);    /* poprzednia zmiana przyjęta, zwykle dawno */
    tgl_hw_wr(0x216C, (off & 0x01FFFFFCu) | 0x06000000u);
    hw.flip_acc = 1;
    tgl_flip_wait = tgl_flip_bufs < 3;
}

#ifdef DOS_FAKE
static void fake_start(DWORD off)               /* początek obrazu przez rejestry VBE z QEMU */
{
    WORD v;

    __asm__ __volatile__("outw %0, %1" : : "a"((WORD)6), "Nd"((WORD)0x1CE));
    __asm__ __volatile__("inw %1, %0" : "=a"(v) : "Nd"((WORD)0x1CF));
    __asm__ __volatile__("outw %0, %1" : : "a"((WORD)9), "Nd"((WORD)0x1CE));
    __asm__ __volatile__("outw %0, %1" : : "a"((WORD)(off / (v * 2u))), "Nd"((WORD)0x1CF));
}
#else
#define fake_start(off) ((void)0)
#endif

int tgl_hw_set_start(DWORD off)
{
    if (!hw.on)
        return 0;
    fake_start(off);
    tgl_hw_wr(0x216C, (off & 0x01FFFFFCu) | 0x06000000u);
    tgl_flip_wait = 0;
    return hw_wait(TRIDICD_R_STATUS, 4, 4, 50) == 0;
}

/* CR51 bit 2: nowy początek obrazu od razu, nie w powrocie pionowym. */
int tgl_hw_novsync(int on)
{
    static int saved = -1;
    BYTE v;

    if (!hw.on)
        return 0;
    v = dos_vga_rd(0x3D4, 0x51);
    if (on) {
        if (saved < 0)
            saved = v;
        dos_vga_wr(0x3D4, 0x51, v | 4);
    } else if (saved >= 0) {
        dos_vga_wr(0x3D4, 0x51, (BYTE)saved);
        saved = -1;
    }
    return 1;
}

/* ------------------------------------------------------------------ pomiary */

void tgl_prof_frame(void)
{
    unsigned long long t = tgl_tsc();

    if (tgl_prof.frames++) {
        unsigned long long d = t - tgl_prof.last;

        if (d > tgl_prof.max)
            tgl_prof.max = d;
    } else {
        tgl_prof.first = t;
    }
    tgl_prof.last = t;
}

void tgl_prof_log(void)
{
    if (tgl_prof.frames > 1 && hw.cyc_ms)
        tgl_log("prof: klatek %lu, średnio %lu us, najdłuższa %lu ms", tgl_prof.frames,
                (DWORD)((tgl_prof.last - tgl_prof.first) / (tgl_prof.frames - 1) * 1000 / hw.cyc_ms),
                (DWORD)(tgl_prof.max / hw.cyc_ms));
}
