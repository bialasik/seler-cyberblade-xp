/*
 * glide2x.dll: zapis klatki trace=N do C:\TRIDTEST\GLTRACE.BIN. glide/tests/voodoo.py rysuje ją na Macu
 * według wzorów Voodoo, więc widać, czy nasz obraz jest zły, czy gra tak wygląda.
 *
 * Plik (liczby jak w pamięci x86): nagłówek struct head, pamięć każdej TMU z początku klatki, potem
 * rekordy w kolejności wywołań, bajt rodzaju i dane:
 *   S  struct g2_state, 2 × struct g2_tmu         stan przed następnym trójkątem
 *   T  3 × GrVertex
 *   C  x0, y0, x1, y1, kolor?, 565, głębia?, wartość      (8 × DWORD)
 *   D  TMU, adres, n, n bajtów                    wczytanie do pamięci TMU
 *   P  TMU, numer (0 tablica, 1 i 2 NCC), 256 × ABGR
 *   L  gra pisała do bufora wprost (bez danych)
 */
#include "cb.h"

int g2_tracing;
static HANDLE f = INVALID_HANDLE_VALUE;
static BYTE buf[32768];
static DWORD len;

static void flush(void)
{
    DWORD n;

    if (len)
        WriteFile(f, buf, len, &n, NULL);
    len = 0;
}

static void out(const void *p, DWORD n)
{
    const BYTE *s = p;

    while (n) {
        DWORD k = sizeof buf - len < n ? sizeof buf - len : n;

        CopyMemory(buf + len, s, k);
        if ((len += k) == sizeof buf)
            flush();
        s += k;
        n -= k;
    }
}

static void kind(char c) { out(&c, 1); }

void g2_trace_state(void)
{
    kind('S');
    out(&g2.s, sizeof g2.s);
    out(g2.t, G2_TMUS * sizeof g2.t[0]);
}

void g2_trace_tri(const GrVertex *a, const GrVertex *b, const GrVertex *c)
{
    kind('T');
    out(a, sizeof *a);
    out(b, sizeof *b);
    out(c, sizeof *c);
}

void g2_trace_clear(int x0, int y0, int x1, int y1, int color, DWORD c565, int depth, DWORD zval)
{
    DWORD r[8] = { (DWORD)x0, (DWORD)y0, (DWORD)x1, (DWORD)y1, (DWORD)color, c565, (DWORD)depth, zval };

    kind('C');
    out(r, sizeof r);
}

void g2_trace_tex(int t, DWORD off, const void *src, DWORD n)
{
    DWORD r[3] = { (DWORD)t, off, n };

    kind('D');
    out(r, sizeof r);
    out(src, n);
}

void g2_trace_pal(int t, int which, const DWORD *c)
{
    DWORD r[2] = { (DWORD)t, (DWORD)which };

    kind('P');
    out(r, sizeof r);
    out(c, 1024);
}

void g2_trace_lfb(void) { kind('L'); }

void g2_trace_end(void)
{
    if (!g2_tracing)
        return;
    g2_tracing = 0;
    flush();
    CloseHandle(f);
    f = INVALID_HANDLE_VALUE;
    tgl_log("trace: klatka %d zapisana", g2_cfg.trace);
}

/* Początek klatki g2.frame. */
void g2_trace_frame(void)
{
    struct { char magic[4]; DWORD frame, w, h, cfmt, tmus, tmu_bytes, state, tmu, vertex; } head =
        { "G2T", g2.frame, (DWORD)g2.w, (DWORD)g2.h, (DWORD)g2.cfmt, (DWORD)g2_cfg.tmus, G2_TMU_BYTES,
          sizeof g2.s, sizeof g2.t[0], sizeof(GrVertex) };
    int t;

    g2_trace_end();
    if (g2.frame != (DWORD)g2_cfg.trace)
        return;
    f = CreateFileA(TGL_DIR "\\GLTRACE.BIN", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return;
    g2_tracing = 1;
    g2_sync();
    out(&head, sizeof head);
    for (t = 0; t < g2_cfg.tmus; t++)
        out(g2.tm[t].mem, G2_TMU_BYTES);
    g2_tex_trace_pals();
}
