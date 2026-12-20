/*
 * MTRRRD.EXE [plik_wyników] [wc|uc]
 *
 * Odczyt MTRR, PAT, CR0/CR3/CR4 i wpisów tablic stron przez TRIDMSR.VXD (tridmsr.s, tylko
 * odczyt). Diagnoza do docs/33, punkt D7: dlaczego sterta tekstur AGP DirectDraw jest
 * niebuforowana, a bufory list HAL-a w tej samej aperturze mają łączenie zapisów.
 *
 * VxD musi leżeć w C:\TRIDTEST\TRIDMSR.VXD; ładuje go CreateFile("\\.\C:\TRIDTEST\TRIDMSR.VXD"),
 * zamknięcie uchwytu go zwalnia. Adresy do sprawdzenia: framebuffer i MMIO (G+0x20, G+0x4C),
 * powierzchnia w pamięci karty, tekstura w AGP, bufory list oryginalnego HAL-a 6046, zwykła
 * pamięć programu. Dla każdego: PDE, PTE, bity PWT/PCD/PAT, adres fizyczny, typ z MTRR, wpis
 * PAT i typ wynikowy (zasady łączenia z podręcznika Intela, rozdział o typach pamięci).
 *
 * Tryby wc i uc (próba z docs/33, D7): przed odczytem zmiana typu MTRR1 F0000000-F1FFFFFF
 * (dolna połowa apertury AGP ze stertą tekstur DirectDraw) na WC albo z powrotem na UC, tylko gdy
 * MTRR1 ma dokładnie tę bazę, maskę FE000800 i typ wyjściowy (kod 2 w TRIDMSR.VXD). Zmiana zostaje
 * po zakończeniu programu, aż do trybu uc albo restartu.
 *
 * Wynik: C:\TRIDTEST\MTRRRD.TXT. Kod wyjścia: 0 = OK, 1 = VxD się nie załadował,
 * 2 = DeviceIoControl nie powiódł się, 3 = zmiana MTRR odrzucona. Kod własny.
 */
#include "bench.h"
#include <ddraw.h>
#include "tridev.h"

#define NADDR 16

static DWORD R[100];
static const char *tname(DWORD t)
{
    switch (t) {
    case 0: return "UC";
    case 1: return "WC";
    case 4: return "WT";
    case 5: return "WP";
    case 6: return "WB";
    case 7: return "UC-";
    default: return "??";
    }
}

/* Typ z MTRR dla adresu fizycznego (poniżej 4 GB, bez zakresów stałych dla > 1 MB). */
static DWORD mtrr_type(DWORD pa)
{
    DWORD vcnt = R[2] & 0xFF, i, t = R[4] & 0xFF, found = 0, res = 0;
    if (!(R[4] & 0x800))
        return 0;                               /* MTRR wyłączone: UC */
    if (vcnt > 8)
        vcnt = 8;
    for (i = 0; i < vcnt; i++) {
        DWORD *v = &R[6 + 4 * i];
        if (!(v[2] & 0x800))
            continue;
        if ((pa & v[2] & 0xFFFFF000) == (v[0] & v[2] & 0xFFFFF000)) {
            DWORD vt = v[0] & 0xFF;
            if (!found)
                res = vt;
            else if (vt == 0 || res == 0)
                res = 0;
            else if ((vt == 4 && res == 6) || (vt == 6 && res == 4))
                res = 4;
            else if (vt != res)
                res = 0;                        /* inne nakładanie: niezdefiniowane, liczymy UC */
            found = 1;
        }
    }
    return found ? res : t;
}

/* Typ wynikowy: MTRR + wpis PAT (Intel SDM, tabela łączenia typów PAT i MTRR). */
static const char *eff(DWORD mt, DWORD pt)
{
    if (pt == 0) return "UC";
    if (pt == 1) return "WC";
    if (pt == 7) return mt == 1 ? "WC" : "UC";  /* UC- */
    if (mt == 0) return "UC";
    if (mt == 1) return pt == 6 ? "WC" : "UC";
    if (pt == 6) return tname(mt);              /* MTRR WT, WP, WB */
    if (pt == 4) return "WT";
    if (pt == 5) return "WP";
    return "??";
}

static void show(const char *name, DWORD a, DWORD pde, DWORD pte)
{
    DWORD e, pa, idx, pt, mt;
    out("%-26s %08lx  PDE %08lx", name, a, pde);
    if (!(pde & 1)) {
        out("  (nieobecny)\r\n");
        return;
    }
    if (pde & 0x80) {
        e = pde;
        pa = (pde & 0xFFC00000) | (a & 0x3FFFFF);
        idx = ((pde >> 12) & 1) << 2 | ((pde >> 4) & 1) << 1 | ((pde >> 3) & 1);
    } else {
        out("  PTE %08lx", pte);
        if (!(pte & 1)) {
            out("  (nieobecna)\r\n");
            return;
        }
        e = pte;
        pa = (pte & 0xFFFFF000) | (a & 0xFFF);
        idx = ((pte >> 7) & 1) << 2 | ((pte >> 4) & 1) << 1 | ((pte >> 3) & 1);
    }
    pt = (R[1] & 0x10000) ? (((idx < 4 ? R[38] : R[39]) >> ((idx & 3) * 8)) & 7) : (idx & 3) == 0 ? 6 : (idx & 3) == 1 ? 4 : (idx & 3) == 2 ? 7 : 0;
    mt = mtrr_type(pa);
    out("  fiz %08lx%s PWT %lu PCD %lu PAT %lu -> PAT[%lu] %s, MTRR %s, wynik %s\r\n", pa,
        (pde & 0x80) ? " (4 MB)" : "", (e >> 3) & 1, (e >> 4) & 1, idx >> 2, idx, tname(pt),
        tname(mt), eff(mt, pt));
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\MTRRRD.TXT";
    const char *nm[NADDR];
    DWORD ad[NADDR], n = 0, i, ret = 0, code = 0;
    TRIDEV_RING *ring = bench_ring_ptr();
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAWSURFACE sl = NULL, st = NULL;
    DDSURFACEDESC d;
    HANDLE h;
    static DWORD stackvar;

    int set = -1;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        set = (a[0] == 'w') ? 1 : (a[0] == 'u') ? 0 : -1;
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("MTRRRD\r\n");

    if (ring) {
        nm[n] = "framebuffer G+0x20"; ad[n++] = ring->fb;
        nm[n] = "MMIO G+0x4C"; ad[n++] = ring->mmio;
    }
    if (DirectDrawCreate(NULL, &dd, NULL) == DD_OK) {
        IDirectDraw_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        d.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
        d.dwWidth = d.dwHeight = 256;
        if (IDirectDraw_CreateSurface(dd, &d, &sl, NULL) == DD_OK) {
            ZeroMemory(&d, sizeof d);
            d.dwSize = sizeof d;
            if (IDirectDrawSurface_Lock(sl, NULL, &d, DDLOCK_WAIT, NULL) == DD_OK) {
                nm[n] = "pow. w pamieci karty"; ad[n++] = (DWORD)d.lpSurface;
                IDirectDrawSurface_Unlock(sl, NULL);
            }
        }
        ZeroMemory(&d, sizeof d);
        d.dwSize = sizeof d;
        d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
        d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY | DDSCAPS_NONLOCALVIDMEM;
        d.dwWidth = d.dwHeight = 256;
        if (IDirectDraw_CreateSurface(dd, &d, &st, NULL) == DD_OK) {
            ZeroMemory(&d, sizeof d);
            d.dwSize = sizeof d;
            if (IDirectDrawSurface_Lock(st, NULL, &d, DDLOCK_WAIT, NULL) == DD_OK) {
                nm[n] = "tekstura w AGP"; ad[n++] = (DWORD)d.lpSurface;
                IDirectDrawSurface_Unlock(st, NULL);
            }
        }
    }
    {
        /* Bufory list oryginalnego HAL-a 6046 (opisy po 0x18 B: +0 adres AGP, +4 liniowy). */
        BYTE *b = (BYTE *)0xB00B0000u;
        if (!IsBadReadPtr(b, 0x40) && b[0] == 'M' && b[1] == 'Z') {
            IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(b + *(DWORD *)(b + 0x3C));
            if (!IsBadReadPtr(nt, sizeof *nt) && nt->FileHeader.TimeDateStamp == 0x3A778660u
                && !IsBadReadPtr(b + 0x5CAA0, 6 * 0x18)) {
                DWORD k, nb = *(DWORD *)(b + 0x5C884);
                for (k = 0; k < nb && k < 4 && n < NADDR - 1; k++) {
                    DWORD *e = (DWORD *)(b + 0x5CAA0 + k * 0x18);
                    out("bufor listy %lu: AGP %08lx, liniowy %08lx\r\n", k, e[0], e[1]);
                    nm[n] = "bufor listy HAL-a"; ad[n++] = e[1];
                }
            }
        }
    }
    nm[n] = "zwykla pamiec programu"; ad[n++] = (DWORD)&stackvar;

    h = CreateFileA("\\\\.\\C:\\TRIDTEST\\TRIDMSR.VXD", 0, 0, NULL, 0, FILE_FLAG_DELETE_ON_CLOSE,
                    NULL);
    if (h == INVALID_HANDLE_VALUE) {
        out("TRIDMSR.VXD nie zaladowany, blad %lu\r\n", GetLastError());
        code = 1;
        goto end;
    }
    if (set >= 0) {
        DWORD in[4], o[4] = { 0, 0, 0, 0 };
        in[0] = 1;
        in[1] = set ? 0xF0000000u : 0xF0000001u;   /* oczekiwany typ: UC przed wc, WC przed uc */
        in[2] = 0xFE000800u;
        in[3] = (DWORD)set;
        if (!DeviceIoControl(h, 2, in, sizeof in, o, sizeof o, &ret, NULL)) {
            out("zmiana MTRR1 na %s odrzucona, blad %lu\r\n", set ? "WC" : "UC", GetLastError());
            code = 3;
        } else
            out("MTRR1: base lo %08lx -> %08lx (zadane %08lx), mask lo %08lx\r\n", o[0], o[3], o[1],
                o[2]);
    }
    if (!DeviceIoControl(h, 1, ad, n * 4, R, sizeof R, &ret, NULL) || R[0] != 0x5252544Du) {
        out("DeviceIoControl: blad %lu, zwrocono %lu B\r\n", GetLastError(), ret);
        CloseHandle(h);
        code = 2;
        goto end;
    }
    CloseHandle(h);

    out("CPUID 1 EDX %08lx (MSR %lu, MTRR %lu, PAT %lu, PSE %lu)\r\n", R[1], (R[1] >> 5) & 1,
        (R[1] >> 12) & 1, (R[1] >> 16) & 1, (R[1] >> 3) & 1);
    out("MTRRcap %08lx: zmiennych %lu, stale %lu, WC %lu\r\n", R[2], R[2] & 0xFF, (R[2] >> 8) & 1,
        (R[2] >> 10) & 1);
    out("MTRRdefType %08lx: typ domyslny %s, stale wlaczone %lu, MTRR wlaczone %lu\r\n", R[4],
        tname(R[4] & 0xFF), (R[4] >> 10) & 1, (R[4] >> 11) & 1);
    for (i = 0; i < (R[2] & 0xFF) && i < 8; i++) {
        DWORD *v = &R[6 + 4 * i];
        DWORD size = ~(v[2] & 0xFFFFF000) + 1;
        out("MTRR%lu: base %01lx:%08lx mask %01lx:%08lx", i, v[1], v[0], v[3], v[2]);
        if (v[2] & 0x800)
            out("  %08lx-%08lx (%lu KB) %s\r\n", v[0] & 0xFFFFF000,
                (v[0] & 0xFFFFF000) + size - 1, size >> 10, tname(v[0] & 0xFF));
        else
            out("  wolny\r\n");
    }
    if (R[1] & 0x10000)
        out("PAT %08lx %08lx: 0 %s, 1 %s, 2 %s, 3 %s, 4 %s, 5 %s, 6 %s, 7 %s\r\n", R[39], R[38],
            tname(R[38] & 7), tname((R[38] >> 8) & 7), tname((R[38] >> 16) & 7),
            tname((R[38] >> 24) & 7), tname(R[39] & 7), tname((R[39] >> 8) & 7),
            tname((R[39] >> 16) & 7), tname((R[39] >> 24) & 7));
    if (R[2] & 0x100) {
        out("stale MTRR:");
        for (i = 0; i < 11; i++)
            out(" %08lx%08lx", R[41 + 2 * i], R[40 + 2 * i]);
        out("\r\n");
    }
    out("CR0 %08lx (CD %lu, NW %lu, WP %lu), CR3 %08lx, CR4 %08lx (PSE %lu, PGE %lu)\r\n", R[62],
        (R[62] >> 30) & 1, (R[62] >> 29) & 1, (R[62] >> 16) & 1, R[63], R[64], (R[64] >> 4) & 1,
        (R[64] >> 7) & 1);
    for (i = 0; i < n; i++)
        show(nm[i], ad[i], R[65 + 2 * i], R[66 + 2 * i]);
end:
    if (st)
        IDirectDrawSurface_Release(st);
    if (sl)
        IDirectDrawSurface_Release(sl);
    if (dd)
        IDirectDraw_Release(dd);
    out("koniec, kod %lu\r\n", code);
    bench_close();
    ExitProcess(code);
}
