/*
 * GLBENCH, opcja B: poprawność rysowania na celach 32 bpp i 16 bpp (docs/42).
 *
 * Obraz czyta glReadPixels, a wartości oczekiwane liczy procesor, więc test nie potrzebuje
 * wzorca z innego przebiegu:
 *   clear    Clear koloru z alfą, cały bufor i nożyczki
 *   gradient cieniowanie od 0 do 255 w poziomie: największy błąd i liczba różnych wartości
 *   blend    wszystkie pary współczynników mieszania razy 64 pary kolorów (4608 pól 8x8); drugi
 *            raz z inną parą dla alfy (glBlendFuncSeparate), trzeci i czwarty z maską samego RGB
 *            i samej alfy
 *   mask     16 masek koloru, rysowanie i Clear
 *   depth    46 klatek po 320 pól: wszystkie funkcje testu na Z 0, 1/4, 1/2, 3/4 i 1 wobec Z
 *            wyczyszczonego (także z nożyczkami do 0,3, 1/2 i 1) i narysowanego, w miejscach,
 *            gdzie poprzednia klatka zostawiła inne Z; przesunięcie Z o jednostkę, linia
 *            z wzorkiem (swrast), odczyt Z, szablon po Clear z nim i bez niego (zslice)
 *   stencil  co zostaje w szablonie i w Z po Clear samego Z, samego szablonu i z maską
 *   overlay  światło i sprite na własnej powierzchni (EQUAL, LEQUAL) wobec rysowania bez testu Z
 * Przy celu bez alfy oczekiwana alfa celu to 255; tolerancja według liczby bitów kanału.
 */
static BYTE *b32_px;
static int b32_bits[4], b32_bad;

static const GLenum b32_src[9] = { GL_ZERO, GL_ONE, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
    GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA,
    GL_SRC_ALPHA_SATURATE };
static const GLenum b32_dst[8] = { GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
    GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA };
static const char *const b32_srcn[9] = { "0", "1", "DC", "1-DC", "SA", "1-SA", "DA", "1-DA",
    "SAT" };
static const char *const b32_dstn[8] = { "0", "1", "SC", "1-SC", "SA", "1-SA", "DA", "1-DA" };

static void b32_read(void)
{
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_UNSIGNED_BYTE, b32_px);
}

/* y od góry, jak w set_2d */
static const BYTE *b32_at(DWORD x, DWORD y)
{
    return b32_px + ((g_h - 1 - y) * g_w + x) * 4;
}

static void b32_quad(int x, int y, int w, int h, float z)
{
    glBegin(GL_QUADS);
    glVertex3f((float)x, (float)y, z);
    glVertex3f((float)(x + w), (float)y, z);
    glVertex3f((float)(x + w), (float)(y + h), z);
    glVertex3f((float)x, (float)(y + h), z);
    glEnd();
}

static int b32_abs(int v)
{
    return v < 0 ? -v : v;
}

/* Kwant kanału celu: 1 przy 8 bitach, 8 przy 5; kanał bez bitów (alfa) daje 0 = nie sprawdzać. */
static int b32_quant(int c)
{
    return b32_bits[c] ? 1 << (8 - b32_bits[c]) : 0;
}

static int b32_factor(GLenum f, int c, const BYTE *s, const BYTE *d)
{
    int m;

    switch (f) {
    case GL_ZERO:                return 0;
    case GL_ONE:                 return 255;
    case GL_SRC_COLOR:           return s[c];
    case GL_ONE_MINUS_SRC_COLOR: return 255 - s[c];
    case GL_DST_COLOR:           return d[c];
    case GL_ONE_MINUS_DST_COLOR: return 255 - d[c];
    case GL_SRC_ALPHA:           return s[3];
    case GL_ONE_MINUS_SRC_ALPHA: return 255 - s[3];
    case GL_DST_ALPHA:           return d[3];
    case GL_ONE_MINUS_DST_ALPHA: return 255 - d[3];
    default:                                /* GL_SRC_ALPHA_SATURATE */
        m = 255 - d[3];
        return c == 3 ? 255 : s[3] < m ? s[3] : m;
    }
}

static void b32_clear(void)
{
    static const BYTE cols[6][4] = { { 0, 0, 0, 0 }, { 255, 255, 255, 255 }, { 17, 130, 201, 77 },
        { 255, 1, 128, 0 }, { 3, 254, 90, 255 }, { 128, 64, 32, 200 } };
    int i, c, k;

    for (i = 0; i < 6; i++) {
        const BYTE *n = cols[(i + 1) % 6];
        static const WORD at[4][2] = { { 0, 0 }, { 639, 479 }, { 99, 150 }, { 100, 100 } };
        int worst = 0;
        glDisable(GL_SCISSOR_TEST);
        glClearColor(cols[i][0] / 255.0f, cols[i][1] / 255.0f, cols[i][2] / 255.0f,
                     cols[i][3] / 255.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_SCISSOR_TEST);
        glScissor(100, (GLint)g_h - 200, 100, 100);
        glClearColor(n[0] / 255.0f, n[1] / 255.0f, n[2] / 255.0f, n[3] / 255.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
        b32_read();
        for (k = 0; k < 4; k++) {
            const BYTE *p = b32_at(at[k][0], at[k][1]), *e = k == 3 ? n : cols[i];
            for (c = 0; c < 4; c++) {
                int q = b32_quant(c), ex = q || c < 3 ? e[c] : 255, d = b32_abs(p[c] - ex);
                if (d >= (q ? q : 1) && d > worst)
                    worst = d;
            }
        }
        if (worst) {
            b32_bad++;
            out("B clear %d: ROZNICA %d\r\n", i, worst);
        }
    }
    out("B clear: gotowe\r\n");
}

static void b32_gradient(void)
{
    int c, x, y;

    glClear(GL_COLOR_BUFFER_BIT);
    glShadeModel(GL_SMOOTH);
    glBegin(GL_QUADS);
    glColor4ub(0, 255, 0, 255);
    glVertex2f(0, 0);
    glColor4ub(255, 0, 255, 0);
    glVertex2f(512, 0);
    glVertex2f(512, 64);
    glColor4ub(0, 255, 0, 255);
    glVertex2f(0, 64);
    glEnd();
    b32_read();
    for (c = 0; c < 4; c++) {
        BYTE seen[256];
        int worst = 0, count = 0, q = b32_quant(c);
        if (!q)
            continue;
        ZeroMemory(seen, sizeof(seen));
        for (y = 2; y < 62; y += 7)
            for (x = 1; x < 511; x++) {
                int v = b32_at((DWORD)x, (DWORD)y)[c];
                int e = (2 * x + 1) * 255 / 1024;
                if (c & 1)
                    e = 255 - e;
                if (b32_abs(v - e) > worst)
                    worst = b32_abs(v - e);
                if (!seen[v])
                    seen[v] = 1, count++;
            }
        out("B gradient kanal %d: blad do %d, wartosci %d%s\r\n", c, worst, count,
            worst > q + 1 ? " ROZNICA" : "");
        if (worst > q + 1)
            b32_bad++;
    }
}

/* mode: 0 zwykłe, 1 osobne współczynniki alfy, 2 bez zapisu alfy, 3 tylko zapis alfy */
static void b32_blend(int mode)
{
    static const char *const names[4] = { "blend", "blend+A", "blend RGB", "blend A" };
    typedef void (APIENTRY *PFN_BFS)(GLenum, GLenum, GLenum, GLenum);
    PFN_BFS separate = (PFN_BFS)(void (*)(void))wglGetProcAddress("glBlendFuncSeparate");
    int before = b32_bad;
    BYTE sc[64][4], dc[64][4];
    int i, s, d, c, t, tol[4], combos = 0;
    int cols = (int)g_w / 8;

    for (i = 0; i < 64; i++)
        for (c = 0; c < 4; c++) {
            sc[i][c] = i < 8 ? (BYTE)((i & 1) ? 255 : 0) : (BYTE)rnd();
            dc[i][c] = i < 8 ? (BYTE)((i & 2) ? 255 : 0) : (BYTE)rnd();
            if (i < 8 && c == 3) {
                sc[i][c] = (BYTE)((i & 4) ? 255 : 128);
                dc[i][c] = (BYTE)((i & 4) ? 60 : 255);
            }
        }
    for (c = 0; c < 4; c++)
        tol[c] = b32_bits[c] == 8 ? 3 : 2 * b32_quant(c) + 2;
    if (mode == 1 && !separate) {
        out("B blend+A: brak glBlendFuncSeparate\r\n");
        return;
    }
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    for (t = 0; t < 9 * 8 * 64; t++) {
        glColor4ubv(dc[t % 64]);
        b32_quad(t % cols * 8, t / cols * 8, 8, 8, 0);
    }
    glEnable(GL_BLEND);
    glColorMask(mode != 3, mode != 3, mode != 3, mode != 2);
    for (t = 0; t < 9 * 8 * 64; t++) {
        if (t % 64 == 0 && mode == 1)
            separate(b32_src[t / 512], b32_dst[t / 64 % 8], b32_src[(t / 512 + 4) % 9],
                     b32_dst[(t / 64 + 3) % 8]);
        else if (t % 64 == 0)
            glBlendFunc(b32_src[t / 512], b32_dst[t / 64 % 8]);
        glColor4ubv(sc[t % 64]);
        b32_quad(t % cols * 8, t / cols * 8, 8, 8, 0);
    }
    glDisable(GL_BLEND);
    glColorMask(1, 1, 1, 1);
    b32_read();
    for (s = 0; s < 9; s++)
        for (d = 0; d < 8; d++) {
            int worst[4] = { 0, 0, 0, 0 }, wi = 0, bad = 0;
            for (i = 0; i < 64; i++) {
                const BYTE *p;
                BYTE dq[4];
                t = (s * 8 + d) * 64 + i;
                p = b32_at((DWORD)(t % cols * 8 + 4), (DWORD)(t / cols * 8 + 4));
                for (c = 0; c < 4; c++)
                    dq[c] = c == 3 && !b32_bits[3] ? 255 : dc[i][c];
                for (c = 0; c < 4; c++) {
                    int alt = mode == 1 && c == 3;
                    int e = (sc[i][c] * b32_factor(b32_src[alt ? (s + 4) % 9 : s], c, sc[i], dq)
                             + dq[c] * b32_factor(b32_dst[alt ? (d + 3) % 8 : d], c, sc[i], dq)
                             + 127) / 255;
                    int df;
                    if (!b32_bits[c])
                        continue;
                    if ((mode == 2 && c == 3) || (mode == 3 && c < 3))
                        e = dq[c];
                    if (e > 255)
                        e = 255;
                    df = b32_abs(p[c] - e);
                    if (df > worst[c])
                        worst[c] = df;
                    if (df > tol[c] && !bad)
                        bad = 1, wi = i;
                }
            }
            combos++;
            if (bad) {
                const BYTE *p;
                t = (s * 8 + d) * 64 + wi;
                p = b32_at((DWORD)(t % cols * 8 + 4), (DWORD)(t / cols * 8 + 4));
                b32_bad++;
                out("B %s %s, %s: ROZNICA %d %d %d %d", names[mode], b32_srcn[s], b32_dstn[d],
                    worst[0], worst[1], worst[2], worst[3]);
                out(" (S %02x%02x%02x%02x", sc[wi][0], sc[wi][1], sc[wi][2], sc[wi][3]);
                out(" D %02x%02x%02x%02x", dc[wi][0], dc[wi][1], dc[wi][2], dc[wi][3]);
                out(" jest %02x%02x%02x%02x)\r\n", p[0], p[1], p[2], p[3]);
            }
        }
    out("B %s: %d par wspolczynnikow, blednych %d\r\n", names[mode], combos, b32_bad - before);
}

static void b32_mask(void)
{
    static const BYTE a[4] = { 0x20, 0x60, 0xA0, 0xE0 }, b[4] = { 0xE0, 0xA0, 0x60, 0x20 };
    int m, k, c;

    glClearColor(a[0] / 255.0f, a[1] / 255.0f, a[2] / 255.0f, a[3] / 255.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glClearColor(b[0] / 255.0f, b[1] / 255.0f, b[2] / 255.0f, b[3] / 255.0f);
    glColor4ubv(b);
    for (m = 0; m < 16; m++) {
        glColorMask((GLboolean)(m & 1), (GLboolean)(m >> 1 & 1), (GLboolean)(m >> 2 & 1),
                    (GLboolean)(m >> 3 & 1));
        b32_quad(m * 32, 0, 32, 32, 0);
        glEnable(GL_SCISSOR_TEST);
        glScissor(m * 32, (GLint)g_h - 64, 32, 32);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
    }
    glColorMask(1, 1, 1, 1);
    b32_read();
    for (m = 0; m < 16; m++)
        for (k = 0; k < 2; k++) {
            const BYTE *p = b32_at((DWORD)(m * 32 + 16), (DWORD)(k * 32 + 16));
            for (c = 0; c < 4; c++)
                if (b32_bits[c] && b32_abs(p[c] - ((m >> c & 1) ? b[c] : a[c])) > b32_quant(c)) {
                    b32_bad++;
                    out("B mask %d %s kanal %d: ROZNICA, jest %02x\r\n", m, k ? "Clear" : "rys.", c,
                        p[c]);
                }
        }
    out("B mask: gotowe\r\n");
}

/* Z okna d (rzut z set_2d) */
static float b32_z(float d)
{
    return 1.0f - 2.0f * d;
}

static int b32_passes(int func, float z, float b)
{
    switch (func) {
    case 0:  return 0;
    case 1:  return z < b;
    case 2:  return z == b;
    case 3:  return z <= b;
    case 4:  return z > b;
    case 5:  return z != b;
    case 6:  return z >= b;
    default: return 1;
    }
}

#define ZT_SLOTS 480                /* 6 wierszy po 80 pól 8x8 */
static void b32_depth(int stencil)
{
    static const float zv[5] = { 0, 0.25f, 0.5f, 0.75f, 1 };
    /* 0-3 narysowane, 4 tylko pełny Clear do 1, 5-7 Clear z nożyczkami */
    static const float bv[8] = { 0, 0.25f, 0.5f, 1, 1, 0.3f, 0.5f, 1 };
    static GLfloat dp[640 * 50];
    int f, t, before = b32_bad, st = 0x35;

    glEnable(GL_DEPTH_TEST);
    glDepthMask(1);
    glClearColor(0, 0, 0, 0);
    glClearStencil(st);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT | (stencil ? GL_STENCIL_BUFFER_BIT : 0));
    for (f = 0; f < 46; f++) {
        GLbitfield mask = GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT;
        GLfloat line = 0;
        BYTE s = 0;

        if (stencil && f % 3 == 0) {
            mask |= GL_STENCIL_BUFFER_BIT;
            st = f % 5 == 0 ? 0x5A : 0x35;
            glClearStencil(st);
        }
        glClear(mask);
        for (t = 0; t < 320; t++) {
            int base = t / 40, func = t / 5 % 8, slot = (t + f * 37) % ZT_SLOTS;
            int x = slot % 80 * 8, y = slot / 80 * 8;
            float z = zv[t % 5];

            /* Co druga klatka bez testów, przy których ICD musi dorównać bufor do 1. */
            if ((f & 1) == 0 && z == 1 && (func == 1 || func == 2 || func == 5 || func == 6))
                continue;
            if (base < 4) {
                glDepthFunc(GL_ALWAYS);
                glColor4ub(255, 0, 0, 255);
                b32_quad(x, y, 8, 8, b32_z(bv[base]));
            } else if (base > 4) {
                glEnable(GL_SCISSOR_TEST);
                glScissor(x, (GLint)g_h - y - 8, 8, 8);
                glClearDepth(bv[base]);
                glClear(GL_DEPTH_BUFFER_BIT);
                glDisable(GL_SCISSOR_TEST);
            }
            glDepthFunc(GL_NEVER + (GLenum)func);
            glColor4ub(0, 255, 0, 255);
            b32_quad(x, y, 8, 8, b32_z(z));
        }
        glClearDepth(1.0);
        /* Przesunięcie Z: jednostka bliżej przechodzi LESS, jednostka dalej nie przechodzi LEQUAL. */
        glEnable(GL_POLYGON_OFFSET_FILL);
        for (t = 0; t < 2; t++) {
            glDepthFunc(GL_ALWAYS);
            glPolygonOffset(0, 0);
            glColor4ub(255, 0, 0, 255);
            b32_quad(t * 8, 56, 8, 8, b32_z(0.5f));
            glDepthFunc(t ? GL_LEQUAL : GL_LESS);
            glPolygonOffset(0, t ? 1.0f : -1.0f);
            glColor4ub(0, 255, 0, 255);
            b32_quad(t * 8, 56, 8, 8, b32_z(0.5f));
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        /* Linia z wzorkiem (swrast) przez pole narysowane na 1/4 i pole tylko wyczyszczone. */
        glDepthFunc(GL_ALWAYS);
        glColor4ub(255, 0, 0, 255);
        b32_quad(200, 80, 40, 9, b32_z(0.25f));
        glDepthFunc(GL_LESS);
        glEnable(GL_LINE_STIPPLE);
        glLineStipple(1, 0xFFFE);
        glColor4ub(0, 255, 0, 255);
        glBegin(GL_LINES);
        glVertex3f(200, 84.5f, b32_z(0.5f));
        glVertex3f(280, 84.5f, b32_z(0.5f));
        glEnd();
        glDisable(GL_LINE_STIPPLE);

        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, g_w, g_h, GL_RGBA, GL_UNSIGNED_BYTE, b32_px);
        glReadPixels(0, (GLint)g_h - 48, 640, 48, GL_DEPTH_COMPONENT, GL_FLOAT, dp);
        for (t = 0; t < 320; t++) {
            int base = t / 40, func = t / 5 % 8, slot = (t + f * 37) % ZT_SLOTS;
            int x = slot % 80 * 8 + 4, y = slot / 80 * 8 + 4, pass, dz;
            float z = zv[t % 5], d = dp[(47 - y) * 640 + x];
            const BYTE *p = b32_at((DWORD)x, (DWORD)y);

            if ((f & 1) == 0 && z == 1 && (func == 1 || func == 2 || func == 5 || func == 6))
                continue;
            pass = b32_passes(func, z, bv[base]);
            dz = (int)((d - (pass ? z : bv[base])) * 1000000.0f);
            if ((p[1] > 128) != pass || (p[0] > 128) != (!pass && base < 4) || dz > 40 || dz < -40) {
                if (b32_bad++ - before < 12)
                    out("B depth klatka %d: ROZNICA podklad %d, funkcja %d, Z %d/4: kolor %02x%02x%02x,"
                        " przejscie %d, Z*1e6 %d\r\n", f, base, func, (int)(z * 4), p[0], p[1], p[2],
                        pass, (int)(d * 1000000.0f));
            }
        }
        if (b32_at(4, 60)[1] < 128 || b32_at(12, 60)[1] > 128) {
            if (b32_bad++ - before < 12)
                out("B depth klatka %d: ROZNICA przesuniecie Z: %02x %02x\r\n", f, b32_at(4, 60)[1],
                    b32_at(12, 60)[1]);
        }
        glReadPixels(262, (GLint)g_h - 1 - 84, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &line);
        if (b32_at(220, 84)[1] > 128 || b32_at(262, 84)[1] < 128 || line < 0.4999f || line > 0.5001f) {
            if (b32_bad++ - before < 12)
                out("B depth klatka %d: ROZNICA linia swrast: %02x %02x, Z*1e6 %d\r\n", f,
                    b32_at(220, 84)[1], b32_at(262, 84)[1], (int)(line * 1000000.0f));
        }
        if (stencil) {
            glReadPixels(4 + f * 8, (GLint)g_h - 1 - 20, 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, &s);
            if (s != st && b32_bad++ - before < 12)
                out("B depth klatka %d: ROZNICA szablon %02x zamiast %02x\r\n", f, s, st);
        }
        SwapBuffers(g_dc);
    }
    glDepthFunc(GL_LESS);
    glDisable(GL_DEPTH_TEST);
    out("B depth: gotowe, blednych %d\r\n", b32_bad - before);
}

/* Szablon i Z w dwóch punktach: w polu 100..299 (in) i poza nim (ou). */
static void b32_zs(const char *name, int in, int ou, float z)
{
    static const int at[2][2] = { { 150, 150 }, { 500, 400 } };
    int k;

    for (k = 0; k < 2; k++) {
        BYTE s = 0;
        GLfloat d = 0;
        int e = k ? ou : in, dz;
        glReadPixels(at[k][0], (GLint)g_h - 1 - at[k][1], 1, 1, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE,
                     &s);
        glReadPixels(at[k][0], (GLint)g_h - 1 - at[k][1], 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &d);
        dz = (int)((d - z) * 100000.0f);
        if (s != e || dz > 2 || dz < -2) {
            b32_bad++;
            out("B stencil %s %s: ROZNICA szablon %02x zamiast %02x, Z*1e5 %d zamiast %d\r\n", name,
                k ? "poza" : "pole", s, e, (int)(d * 100000.0f), (int)(z * 100000.0f));
        }
    }
}

static void b32_box(void)
{
    b32_quad(100, 100, 200, 200, 0);
}

static void b32_stencil(void)
{
    glColorMask(1, 1, 1, 1);
    glDepthMask(1);
    glStencilMask(0xFF);
    glClearStencil(0x35);
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    b32_zs("oba", 0x35, 0x35, 1.0f);
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);
    b32_zs("samo Z", 0x35, 0x35, 0.5f);
    glEnable(GL_SCISSOR_TEST);
    glScissor(100, (GLint)g_h - 300, 200, 200);
    glClearStencil(0x0F);
    glClear(GL_STENCIL_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glClearDepth(0.25);
    glClear(GL_DEPTH_BUFFER_BIT);
    b32_zs("nozyczki, potem Z", 0x0F, 0x35, 0.25f);
    glClearStencil(0x35);
    glClear(GL_STENCIL_BUFFER_BIT);
    b32_zs("sam szablon", 0x35, 0x35, 0.25f);
    glStencilMask(0xF0);
    glClearStencil(0xAA);
    glClearDepth(0.75);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    b32_zs("maska F0", 0xA5, 0xA5, 0.75f);
    glStencilMask(0xFF);
    /* Rysowanie REPLACE w polu, Clear samego Z: pole musi zostać. */
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 0x77, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glDisable(GL_DEPTH_TEST);
    b32_box();
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT);
    b32_zs("REPLACE, potem Z", 0x77, 0xA5, 0.5f);
    /* Clear obu między rysowaniami bez zmiany stanu, potem samo Z. */
    glClearStencil(0x11);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    b32_box();
    glClearDepth(1.0);
    glClear(GL_DEPTH_BUFFER_BIT);
    b32_zs("bez zmiany stanu", 0x77, 0x11, 1.0f);
    /* Maska przy rysowaniu i Clear z maską na niejednolitym szablonie. */
    glStencilMask(0x0F);
    glClearStencil(0xC3);
    glClearDepth(0.5);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    b32_zs("maska 0F", 0x73, 0x13, 0.5f);
    glStencilMask(0xFF);
    glDisable(GL_STENCIL_TEST);
    glDepthMask(0);
    glClearStencil(0x44);
    glClearDepth(0.0);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    b32_zs("glDepthMask 0", 0x44, 0x44, 0.5f);
    glDepthMask(1);
    glClearStencil(0);
    glClearDepth(1.0);
    out("B stencil: gotowe\r\n");
}

/* Kwadrat o boku 0,9 wysokości okna z Z od 0,05 do 0,95 wzdłuż osi x (przy 480 wierszach 35 tys.
 * kroków 2^-24 na piksel), tekstura wokół punktu cx, cy o promieniu r (kwadrat ma zakres -1…1). */
static void b32_steep(float cx, float cy, float r)
{
    int i;

    glBegin(GL_TRIANGLE_STRIP);
    for (i = 0; i < 4; i++) {
        float x = i & 1 ? 1.0f : -1.0f, y = i & 2 ? 1.0f : -1.0f;
        glColor4ub(255, 200, 150, 255);
        glTexCoord2f(0.5f + (x - cx) / (2 * r), 0.5f + (y - cy) / (2 * r));
        glVertex3f(x * (float)g_h * 0.45f, y * (float)g_h * 0.45f, b32_z(0.5f + 0.45f * x));
    }
    glEnd();
}

/*
 * Druga warstwa na powierzchni, która już jest w buforze Z: światło jak w Quake 3 (EQUAL, sqclip)
 * i tekstura z przezroczystym brzegiem (EQUAL i LEQUAL, alphaclip). Innych powierzchni nie ma,
 * więc ten sam rysunek bez testu Z ma dać ten sam obraz. W Z16 uchodzi do 5% pikseli: obcinanie
 * geometrii (sqclip) i nożyczki (alphaclip) zmieniają Z o ułamek kroku, a na stromych powierzchniach
 * gubi to 1-3% (docs/42). Przy Z 24 bit nie może zginąć nic.
 */
static void b32_overlay(int zbits)
{
    /* Obrót wokół osi patrzenia, siatka podłogi (0: stromy kwadrat), środek x i z, promień. */
    static const float at[12][5] = {
        { 0, 1, 1, -5, 2 }, { 90, 2, -3, -4, 2.5f }, { 180, 1, 2, -7, 4 }, { 215, 2, 0, -3, 1.5f },
        { 270, 1, -2, -6, 3 }, { 30, 4, 4, -9, 5 },
        { 0, 0, 0, 0.5f, 0.4f }, { 50, 0, 0.3f, 0, 0.5f }, { 90, 0, 0, 0, 0.3f },
        { 160, 0, -0.4f, 0.3f, 0.5f }, { 200, 0, 0.2f, -0.6f, 0.3f }, { 305, 0, 0, 0.1f, 0.6f },
    };
    static const char *const names[3] = { "swiatlo EQUAL", "sprite EQUAL", "sprite LEQUAL" };
    GLuint light = dl_texture(), sprite = spr_tex(0);
    BYTE *keep = (BYTE *)VirtualAlloc(NULL, g_w * g_h * 4, MEM_COMMIT, PAGE_READWRITE);
    int i, k, z, lim = 8 + 2 * b32_quant(0);
    DWORD t;

    if (!keep)
        return;
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1.0);
    for (k = 0; k < 3; k++)
        for (i = 0; i < 12; i++) {
            const float *a = at[i];
            int lit = 0, bad = 0;

            for (z = 0; z < 2; z++) {
                if (a[1] != 0) {
                    set_3d();
                } else {
                    set_2d();
                    glTranslatef((float)g_w * 0.5f, (float)g_h * 0.5f, 0);
                }
                glDisable(GL_CULL_FACE);
                glRotatef(a[0], 0, 0, 1);
                glEnable(GL_DEPTH_TEST);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                glColorMask(0, 0, 0, 0);
                if (a[1] != 0)
                    dl_floor((int)a[1], 0, 0, 0, 1);
                else
                    b32_steep(a[2], a[3], a[4]);
                glColorMask(1, 1, 1, 1);
                glDepthMask(0);
                glDepthFunc(k < 2 ? GL_EQUAL : GL_LEQUAL);
                if (z)
                    glDisable(GL_DEPTH_TEST);
                glEnable(GL_TEXTURE_2D);
                glEnable(GL_BLEND);
                glBindTexture(GL_TEXTURE_2D, k ? sprite : light);
                glBlendFunc(k ? GL_SRC_ALPHA : GL_ONE, k ? GL_ONE_MINUS_SRC_ALPHA : GL_ONE);
                if (a[1] == 0)
                    b32_steep(k ? 0 : a[2], k ? 0 : a[3], k ? 1 : a[4]);
                else if (k)
                    dl_floor((int)a[1], 1, 0, -11, 10);
                else
                    dl_floor((int)a[1], 1, a[2], a[3], a[4]);
                glDisable(GL_BLEND);
                glDisable(GL_TEXTURE_2D);
                glDepthMask(1);
                b32_read();
                if (!z)
                    memcpy(keep, b32_px, g_w * g_h * 4);
                SwapBuffers(g_dc);
            }
            for (t = 0; t < g_w * g_h * 4; t += 4) {
                lit += b32_px[t] > lim;
                bad += b32_abs(b32_px[t] - keep[t]) > lim || b32_abs(b32_px[t + 1] - keep[t + 1]) > lim;
            }
            if (bad) {
                int err = zbits > 16 || bad * 20 > lit;
                b32_bad += err;
                out("B overlay %s, scena %d: %s", names[k], i, err ? "ROZNICA" : "pojedyncze piksele");
                out(" %d z %d\r\n", bad, lit);
            }
        }
    glDisable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDeleteTextures(1, &light);
    glDeleteTextures(1, &sprite);
    VirtualFree(keep, 0, MEM_RELEASE);
    out("B overlay: gotowe\r\n");
}

static int run_b32(void)
{
    static const GLenum bits[4] = { GL_RED_BITS, GL_GREEN_BITS, GL_BLUE_BITS, GL_ALPHA_BITS };
    GLint v;
    int i;

    b32_px = (BYTE *)VirtualAlloc(NULL, g_w * g_h * 4, MEM_COMMIT, PAGE_READWRITE);
    CHECK(60, b32_px);
    for (i = 0; i < 4; i++) {
        glGetIntegerv(bits[i], &v);
        b32_bits[i] = (int)v;
    }
    set_2d();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DITHER);
    b32_clear();
    b32_gradient();
    for (i = 0; i < 4; i++)
        b32_blend(i);
    b32_mask();
    glGetIntegerv(GL_STENCIL_BITS, &v);
    b32_depth(v != 0);
    if (v)
        b32_stencil();
    glGetIntegerv(GL_DEPTH_BITS, &v);
    b32_overlay((int)v);
    SwapBuffers(g_dc);
    out("B: kolor %d%d%d%d, bledow %d\r\n", b32_bits[0], b32_bits[1], b32_bits[2], b32_bits[3],
        b32_bad);
    CHECK(61, glGetError() == GL_NO_ERROR);
    CHECK(62, !b32_bad);
    return 0;
}

/*
 * Opcja E: co zmienia Z tego samego trójkąta (docs/42). Trójkąt zapisuje Z, potem rysowany jest
 * jeszcze raz z testem EQUAL: w innej kolejności wierzchołków albo w nożyczkach. Piksele, w których
 * test nie przechodzi, mają inne Z. Dla górnej i lewej krawędzi nożyczek wypisuje też, które
 * wiersze i kolumny za krawędzią się nie zgadzają (# cały, + częściowo, . zgodny).
 */
static int inv_x, inv_y, inv_w, inv_h;

static void inv_tri(const float v[3][3], const char *order)
{
    int i;

    glBegin(GL_TRIANGLES);
    for (i = 0; i < 3; i++) {
        const float *p = v[order[i] - '0'];
        glVertex3f(p[0], p[1], b32_z(p[2]));
    }
    glEnd();
}

/* Nożyczki l, t, r, b od góry; zwraca liczbę pikseli z innym Z, *all pikseli w nożyczkach. */
static int inv_draw(const float v[3][3], const char *order, int l, int t, int r, int b, int *all)
{
    int x, y, bad = 0;

    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDepthMask(1);
    glDepthFunc(GL_ALWAYS);
    glColor4ub(255, 0, 0, 255);
    inv_tri(v, "012");
    glDepthMask(0);
    glDepthFunc(GL_EQUAL);
    glColor4ub(0, 255, 0, 255);
    glEnable(GL_SCISSOR_TEST);
    glScissor(l, (GLint)g_h - b, r - l, b - t);
    inv_tri(v, order);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(inv_x, (GLint)g_h - inv_y - inv_h, inv_w, inv_h, GL_RGBA, GL_UNSIGNED_BYTE, b32_px);
    *all = 0;
    for (y = 0; y < inv_h; y++)
        for (x = 0; x < inv_w; x++) {
            const BYTE *p = b32_px + ((inv_h - 1 - y) * inv_w + x) * 4;
            if (x + inv_x < l || x + inv_x >= r || y + inv_y < t || y + inv_y >= b || p[0] + p[1] < 128)
                continue;
            ++*all;
            bad += p[0] > 128;
        }
    return bad;
}

/* Wiersz (rows) albo kolumna okna numer k od krawędzi nożyczek at. */
static char inv_line(int rows, int at, int k)
{
    int i, n = rows ? inv_w : inv_h, all = 0, bad = 0;

    for (i = 0; i < n; i++) {
        int x = rows ? i : at + k - inv_x, y = rows ? at + k - inv_y : i;
        const BYTE *p = b32_px + ((inv_h - 1 - y) * inv_w + x) * 4;
        all += p[0] + p[1] >= 128;
        bad += p[0] > 128;
    }
    return !all ? ' ' : !bad ? '.' : bad * 10 >= all * 9 ? '#' : '+';
}

/* Z całego trójkąta z górną krawędzią nożyczek w wierszu top (0: bez nożyczek), 24 bity. */
static void inv_depth(const float v[3][3], int top, GLuint *z)
{
    glClear(GL_DEPTH_BUFFER_BIT);
    glDepthFunc(GL_ALWAYS);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, (GLint)g_w, (GLint)g_h - top);
    inv_tri(v, "012");
    glDisable(GL_SCISSOR_TEST);
    glReadPixels(inv_x, (GLint)g_h - inv_y - inv_h, inv_w, inv_h, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, z);
}

static void inv_full(void)
{
    inv_x = inv_y = 0;
    inv_w = (int)g_w;
    inv_h = (int)g_h;
}

static int run_inv(void)
{
    static const float T[4][3][3] = {
        { { 20, 15, 0.1f }, { 630, 120, 0.9f }, { 200, 470, 0.35f } },
        { { 10.3f, 40.7f, 0.97113f }, { 611.6f, 61.2f, 0.93517f }, { 333.1f, 471.9f, 0.41234f } },
        { { 420.25f, 3.5f, 0.71f }, { 25.75f, 210.125f, 0.7133f }, { 600.5f, 468.75f, 0.7061f } },
        { { 5, 5, 0.25f }, { 635, 5, 0.5f }, { 5, 475, 0.75f } },
    };
    static const char *const order[6] = { "012", "120", "201", "021", "210", "102" };
    int k, i, j, n, all;

    b32_px = (BYTE *)VirtualAlloc(NULL, g_w * g_h * 4, MEM_COMMIT, PAGE_READWRITE);
    CHECK(60, b32_px);
    set_2d();
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DITHER);
    glEnable(GL_DEPTH_TEST);
    glClearColor(0, 0, 0, 0);
    glClearDepth(1.0);
    for (k = 0; k < 4; k++) {
        inv_full();
        for (i = 0; i < 6; i++) {
            n = inv_draw(T[k], order[i], 0, 0, (int)g_w, (int)g_h, &all);
            out("E %d kolejnosc %s: inne Z %d z %d\r\n", k, order[i], n, all);
        }
        for (i = 0; i < 6; i++) {
            static const char *const side[3] = { "lewa 150-155", "prawa 250-255", "dolna 300-305" };
            int sum = 0;
            if (i >= 3)
                break;
            for (j = 0; j < 6; j++)
                sum += inv_draw(T[k], "012", i == 0 ? 150 + j : 0, 0, i == 1 ? 250 + j : (int)g_w,
                                i == 2 ? 300 + j : (int)g_h, &all);
            out("E %d krawedz %s: inne Z %d, w ostatnim z %d\r\n", k, side[i], sum, all);
        }
        /* Górna krawędź: okno 64 kolumny, 100 wierszy. */
        inv_x = 190;
        inv_w = 64;
        inv_h = 140;
        for (i = 0; i < 24; i++) {
            char s[49];
            int at = 160 + i;
            inv_y = 160;
            n = inv_draw(T[k], "012", 0, at, (int)g_w, (int)g_h, &all);
            for (j = 0; j < 48; j++)
                s[j] = inv_line(1, at, j);
            s[48] = 0;
            out("E %d gora %d: %4d z %5d ", k, at, n, all);
            out("%s\r\n", s);
        }
        /* O ile kroków 2^-24 zmienia się Z przy obciętej górze. */
        {
            static GLuint z0[64 * 140], z1[64 * 140];
            int hist[5] = { 0, 0, 0, 0, 0 }, more = 0, p;
            inv_y = 200;
            inv_depth(T[k], 0, z0);
            for (i = 0; i < 24; i++) {
                inv_depth(T[k], 160 + i, z1);
                for (p = 0; p < inv_w * inv_h; p++) {
                    int d = (int)(z1[p] >> 8) - (int)(z0[p] >> 8);
                    if (d < -2 || d > 2)
                        more++;
                    else
                        hist[d + 2]++;
                }
            }
            out("E %d gora, zmiana Z w krokach: -2: %d, -1: %d, ", k, hist[0], hist[1]);
            out("0: %d, +1: %d, +2: %d, wiecej: %d\r\n", hist[2], hist[3], hist[4], more);
        }
        /* Lewa krawędź: okno 48+8 kolumn, 64 wiersze. */
        inv_x = 200;
        inv_w = 64;
        inv_y = 190;
        inv_h = 64;
        for (i = 0; i < 9; i++) {
            char s[49];
            n = inv_draw(T[k], "012", 200 + i, 0, (int)g_w, (int)g_h, &all);
            for (j = 0; j < 48; j++)
                s[j] = inv_line(0, 200 + i, j);
            s[48] = 0;
            out("E %d lewa %d: %4d z %5d ", k, 200 + i, n, all);
            out("%s\r\n", s);
        }
    }
    SwapBuffers(g_dc);
    glDepthFunc(GL_LESS);
    CHECK(61, glGetError() == GL_NO_ERROR);
    return 0;
}

/*
 * Opcja G: od czego zależy zmiana Z przy zawężonych nożyczkach (docs/42). 400 losowych trójkątów
 * o różnym nachyleniu Z. Wiersz „G”: x i y wierzchołków w 1/1024 piksela, Z jako bity float, potem dla
 * czterech położeń górnej krawędzi (0, 1, 7 i 40 wierszy nad oknem odczytu) najmniejsza i największa
 * zmiana w krokach 2^-24. Na końcu liczba pikseli zmienionych przez lewą, prawą i dolną krawędź.
 */
static void law_draw(const float v[3][3], int l, int t, int r, int b, GLuint *z)
{
    int i;

    glScissor(l, (GLint)g_h - b, r - l, b - t);
    glBegin(GL_TRIANGLES);
    for (i = 0; i < 3; i++)
        glVertex3f(v[i][0], v[i][1], b32_z(v[i][2]));
    glEnd();
    glReadPixels(inv_x, (GLint)g_h - inv_y - inv_h, inv_w, inv_h, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, z);
}

static int run_law(void)
{
    static const int up[4] = { 0, 1, 7, 40 };
    static GLuint z0[40 * 40], z1[40 * 40];
    int n, i, p, other = 0, wild = 0;

    set_2d();
    glDisable(GL_TEXTURE_2D);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glColor4ub(255, 255, 255, 255);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    inv_w = inv_h = 40;
    for (n = 0; n < 400;) {
        float v[3][3], cx = 0, cy = 0, ylo = 1e9f, area, span = 1.0f / (float)(1 << rnd() % 13), z;
        z = span / 2 + (1 - span) * (float)(rnd() % 4096) / 4096;
        for (i = 0; i < 3; i++) {
            v[i][0] = (float)(rnd() % (g_w * 16)) / 16;
            v[i][1] = (float)(rnd() % (g_h * 16)) / 16;
            v[i][2] = z + span * ((float)(rnd() % 4096) / 4096 - 0.5f);
            cx += v[i][0] / 3;
            cy += v[i][1] / 3;
            ylo = v[i][1] < ylo ? v[i][1] : ylo;
        }
        area = (v[1][0] - v[0][0]) * (v[2][1] - v[0][1]) - (v[2][0] - v[0][0]) * (v[1][1] - v[0][1]);
        inv_x = (int)cx - 20;
        inv_y = (int)cy - 20;
        if (b32_abs((int)area) < 40000 || inv_x < 0 || inv_y < 48 || inv_x + 40 > (int)g_w
            || inv_y + 40 > (int)g_h || (float)inv_y - ylo < 48)
            continue;
        n++;
        out("G");
        for (i = 0; i < 3; i++) {
            DWORD bits;
            memcpy(&bits, &v[i][2], 4);
            out(" %d %d %08lx", (int)(v[i][0] * 1024), (int)(v[i][1] * 1024), bits);
        }
        law_draw(v, 0, 0, (int)g_w, (int)g_h, z0);
        for (i = 0; i < 4; i++) {
            int lo = 0, hi = 0;
            law_draw(v, 0, inv_y - up[i], (int)g_w, (int)g_h, z1);
            for (p = 0; p < 40 * 40; p++) {
                int d = (int)(z1[p] >> 8) - (int)(z0[p] >> 8);
                lo = d < lo ? d : lo;
                hi = d > hi ? d : hi;
            }
            out(" %d %d", lo, hi);
        }
        out("\r\n");
        /* Pełny trójkąt, potem okno odczytu z innymi trzema krawędziami. */
        law_draw(v, 0, 0, (int)g_w, (int)g_h, z0);
        law_draw(v, inv_x + rnd() % 20, 0, inv_x + 21 + rnd() % 60, inv_y + 21 + rnd() % 60, z1);
        for (p = 0; p < 40 * 40; p++)
            other += z1[p] != z0[p];
        wild += z1[0] != z1[p - 1];
    }
    out("G: trojkatow %d (z nachylonym Z %d), lewa, prawa i dolna krawedz: zmienionych pikseli %d\r\n",
        n, wild, other);
    glDisable(GL_SCISSOR_TEST);
    glDepthFunc(GL_LESS);
    SwapBuffers(g_dc);
    CHECK(61, glGetError() == GL_NO_ERROR);
    return 0;
}
