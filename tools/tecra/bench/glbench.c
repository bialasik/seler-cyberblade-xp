/*
 * GLBENCH.EXE: test OpenGL dla stanowiska na Tecrze (docs/07-opengl.md, bramka G0).
 *
 *   GLBENCH [plik_wyników] [opcje]
 *
 * Wyniki domyślnie w C:\TRIDTEST\GLBENCH.TXT. Opcje to jedno słowo z liter:
 *   f   pełny ekran 640x480 (ChangeDisplaySettings, głębia pulpitu); domyślnie okno 640x480
 *   g   format pikseli z programowej implementacji Microsoftu (PFD_GENERIC_FORMAT), do
 *       porównania z naszym ICD; domyślnie pierwszy format z ChoosePixelFormat
 *   s   format z szablonem 8 bitów (domyślnie bez szablonu)
 *   z   po każdym teście zrzut obszaru klienta okna z ekranu (GDI) do C:\TRIDTEST\GLBn.BMP
 *   k   krótko: 3 klatki na test (do testów poprawności na wolnych ścieżkach)
 *   r   po każdym teście odczyt tylnego bufora przez glReadPixels do C:\TRIDTEST\GLRn.BMP
 *       (przed SwapBuffers ostatniej klatki), z czasem odczytu w wynikach
 *   1-9 mnożnik liczby klatek (podstawa: 30 klatek na test)
 *
 * Każda klatka: glClear koloru i Z, scena, SwapBuffers; czas z QueryPerformanceCounter
 * do glFinish po ostatniej klatce. Przed testem znacznik TRIDEV_T_MARK z numerem testu.
 * Testy:
 *   1 clear    pusta klatka
 *   2 imm      2000 trójkątów 10x10 px w trybie natychmiastowym (glBegin/glColor/glVertex)
 *   3 arrays   to samo z tablic klienta, 20 x glDrawArrays po 100 trójkątów
 *   4 elts     czworokąty indeksowane, 20 x glDrawElements po 50 czworokątów
 *   5 tiny     jak arrays, trójkąty 2x2 px (koszt na trójkąt bez pikseli)
 *   6 culled   jak arrays, wszystkie trójkąty tyłem przy GL_CULL_FACE (sam rdzeń, bez pikseli)
 *   7 tex      jak arrays, tekstura 256x256 z mipmapami
 *   8 q3       scena jak w Quake 3: perspektywa, 20 powierzchni po 100 trójkątów, każda przez
 *              glLockArraysEXT + glDrawElements, tekstura z mipmapami razy mapa światła
 *              (ARB_multitexture), test Z
 *   9 q3pass   jak q3 bez multitekstury: dwa przejścia na powierzchnię w jednym LockArrays,
 *              drugie z mieszaniem DST_COLOR (ścieżka Quake 3 dla kart z jedną teksturą)
 * Brakujące rozszerzenia: test zapisuje "brak" i idzie dalej.
 *
 * Kod wyjścia: 0 = OK, inaczej numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <GL/gl.h>

#define NTRI   2000
#define BATCH  100
#define TEXSZ  256
#define LMSZ   128
#define NSURF  20
#define SCOLS  10                   /* komórki powierzchni q3: 10 x 5 = 100 trójkątów */
#define SROWS  5
#define SVERTS ((SCOLS + 1) * (SROWS + 1))
#define SIDX   (SCOLS * SROWS * 6)

#define GL_TEXTURE0_ARB 0x84C0
#define GL_TEXTURE1_ARB 0x84C1

typedef void (APIENTRY *PFN_LOCK)(GLint first, GLsizei count);
typedef void (APIENTRY *PFN_UNLOCK)(void);
typedef void (APIENTRY *PFN_ACTIVE)(GLenum unit);

typedef struct V2 {                 /* wierzchołek testów 2D */
    float x, y, z;
    DWORD color;                    /* R, G, B, A w kolejności bajtów */
    float u, v;
} V2;

typedef struct VQ {                 /* wierzchołek jak tess w Quake 3 */
    float xyz[4];
    float st[2];
    float lm[2];
    DWORD color;
} VQ;

static HWND g_hwnd;
static HDC g_dc;
static HGLRC g_rc;
static int g_full, g_generic, g_stencil, g_shots, g_short, g_readback;
static DWORD g_read_us;
static DWORD g_w = 640, g_h = 480;
static int g_step;
static GLuint g_tex, g_lm;
static PFN_LOCK p_lock;
static PFN_UNLOCK p_unlock;
static PFN_ACTIVE p_active, p_client_active;

static V2 g_tris[NTRI * 3], g_tiny[NTRI * 3], g_back[NTRI * 3];
static V2 g_qv[NTRI * 2];
static GLushort g_qi[BATCH / 2 * 6];
static VQ g_sv[NSURF][SVERTS];
static GLuint g_si[SIDX];
static BYTE g_texels[TEXSZ * TEXSZ * 3];

#define CHECK(n, x) do { g_step = (n); if (!(x)) return -1; } while (0)

static void pump(void)
{
    MSG m;
    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_SETCURSOR && g_full) {
        SetCursor(NULL);
        return TRUE;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

/* Wypisuje długi napis w kawałkach (out ma bufor ograniczonej długości). */
static void out_long(const char *label, const char *s)
{
    char buf[200];
    int n = 0;

    out("%s", label);
    if (!s) {
        out("(brak)\r\n");
        return;
    }
    while (*s) {
        buf[n++] = *s++;
        if (n == (int)sizeof(buf) - 1 || !*s) {
            buf[n] = 0;
            out("%s", buf);
            n = 0;
        }
    }
    out("\r\n");
}

static DWORD strlen_(const char *s)
{
    DWORD n = 0;
    while (s && s[n])
        n++;
    return n;
}

static int has_ext(const char *list, const char *name)
{
    DWORD n = strlen_(name);
    const char *p = list;

    while (p && *p) {
        DWORD i = 0;
        while (p[i] && p[i] != ' ')
            i++;
        if (i == n) {
            DWORD k = 0;
            while (k < n && p[k] == name[k])
                k++;
            if (k == n)
                return 1;
        }
        p += i;
        while (*p == ' ')
            p++;
    }
    return 0;
}

/* ---------- okno i kontekst ---------- */

static int choose_format(void)
{
    PIXELFORMATDESCRIPTOR pfd;
    int bpp = GetDeviceCaps(g_dc, BITSPIXEL), i, n, pf = 0;

    ZeroMemory(&pfd, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = (BYTE)bpp;
    pfd.cDepthBits = 16;
    pfd.cStencilBits = g_stencil ? 8 : 0;
    pfd.iLayerType = PFD_MAIN_PLANE;

    if (g_generic) {
        n = DescribePixelFormat(g_dc, 1, sizeof(pfd), &pfd);
        for (i = 1; i <= n; i++) {
            DescribePixelFormat(g_dc, i, sizeof(pfd), &pfd);
            if ((pfd.dwFlags & PFD_GENERIC_FORMAT) && (pfd.dwFlags & PFD_DOUBLEBUFFER) &&
                (pfd.dwFlags & PFD_SUPPORT_OPENGL) && (pfd.dwFlags & PFD_DRAW_TO_WINDOW) &&
                pfd.iPixelType == PFD_TYPE_RGBA && pfd.cColorBits == bpp &&
                pfd.cDepthBits >= 16 && (!g_stencil || pfd.cStencilBits >= 8)) {
                pf = i;
                break;
            }
        }
    } else {
        pf = ChoosePixelFormat(g_dc, &pfd);
    }
    if (!pf)
        return 0;
    n = DescribePixelFormat(g_dc, pf, sizeof(pfd), &pfd);
    out("format %d z %d: kolor %d (%d%d%d%d), Z %d, szablon %d, flagi %08lx%s%s\r\n",
        pf, n, pfd.cColorBits, pfd.cRedBits, pfd.cGreenBits, pfd.cBlueBits, pfd.cAlphaBits,
        pfd.cDepthBits, pfd.cStencilBits, pfd.dwFlags,
        (pfd.dwFlags & PFD_GENERIC_FORMAT) ? " GENERIC" : " ICD",
        (pfd.dwFlags & PFD_GENERIC_ACCELERATED) ? " ACCEL" : "");
    return SetPixelFormat(g_dc, pf, &pfd) ? pf : 0;
}

/* Czy sterownik ekranu zgłasza ICD (escape OPENGL_GETINFO 0x1101, tak pyta opengl32).
 * Raz (13.12.2026) opengl32 pominął ICD bez śladu w logu tridgl; to pokaże, czy winny
 * był .drv. Wynik: wersja, wersja sterownika i nazwa (ANSI w Win98). */
static void escape_info(void)
{
    int code = 0x1101, q, r, i;
    DWORD in = 0;
    union { DWORD d[3]; char c[300]; } info;
    char name[33];

    q = ExtEscape(g_dc, QUERYESCSUPPORT, sizeof(code), (LPCSTR)&code, 0, NULL);
    ZeroMemory(&info, sizeof(info));
    r = q > 0 ? ExtEscape(g_dc, 0x1101, sizeof(in), (LPCSTR)&in, sizeof(info), (LPSTR)&info) : 0;
    for (i = 0; i < 32 && info.c[8 + i] >= ' ' && info.c[8 + i] < 127; i++)
        name[i] = info.c[8 + i];
    name[i] = 0;
    out("escape 0x1101: QUERYESCSUPPORT %d, wynik %d, wersja %lu, sterownik %lu, nazwa %s\r\n",
        q, r, info.d[0], info.d[1], name);
}

static int init(void)
{
    WNDCLASSA wc;
    RECT r = { 0, 0, 0, 0 };
    DWORD style;
    const char *ext;

    if (g_full) {
        DEVMODEA dm;
        ZeroMemory(&dm, sizeof(dm));
        dm.dmSize = sizeof(dm);
        dm.dmPelsWidth = g_w;
        dm.dmPelsHeight = g_h;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        if (ChangeDisplaySettingsA(&dm, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL) {
            out("pelny ekran 640x480 niedostepny, okno\r\n");
            g_full = 0;
        }
    }

    ZeroMemory(&wc, sizeof(wc));
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    wc.lpszClassName = "GLBENCH";
    RegisterClassA(&wc);
    if (g_full) {
        style = WS_POPUP | WS_VISIBLE;
        r.right = g_w;
        r.bottom = g_h;
    } else {
        style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
        r.right = g_w;
        r.bottom = g_h;
        AdjustWindowRect(&r, style, FALSE);
    }
    g_hwnd = CreateWindowExA(g_full ? WS_EX_TOPMOST : 0, "GLBENCH", "GLBENCH", style,
                             0, 0, r.right - r.left, r.bottom - r.top,
                             NULL, NULL, wc.hInstance, NULL);
    CHECK(1, g_hwnd);
    SetForegroundWindow(g_hwnd);
    pump();
    g_dc = GetDC(g_hwnd);
    CHECK(2, g_dc);
    escape_info();
    CHECK(3, choose_format());
    g_rc = wglCreateContext(g_dc);
    CHECK(4, g_rc);
    CHECK(5, wglMakeCurrent(g_dc, g_rc));

    out_long("GL_VENDOR = ", (const char *)glGetString(GL_VENDOR));
    out_long("GL_RENDERER = ", (const char *)glGetString(GL_RENDERER));
    out_long("GL_VERSION = ", (const char *)glGetString(GL_VERSION));
    ext = (const char *)glGetString(GL_EXTENSIONS);
    out("GL_EXTENSIONS: %lu znakow\r\n", strlen_(ext));
    out_long("  ", ext);

    if (has_ext(ext, "GL_EXT_compiled_vertex_array")) {
        p_lock = (PFN_LOCK)(void (*)(void))wglGetProcAddress("glLockArraysEXT");
        p_unlock = (PFN_UNLOCK)(void (*)(void))wglGetProcAddress("glUnlockArraysEXT");
    }
    if (has_ext(ext, "GL_ARB_multitexture")) {
        GLint units = 0;
        glGetIntegerv(0x84E2 /* GL_MAX_TEXTURE_UNITS_ARB */, &units);
        p_active = (PFN_ACTIVE)(void (*)(void))wglGetProcAddress("glActiveTextureARB");
        p_client_active = (PFN_ACTIVE)(void (*)(void))wglGetProcAddress("glClientActiveTextureARB");
        out("jednostki tekstur: %ld\r\n", (long)units);
        if (units < 2)
            p_active = p_client_active = NULL;
    }
    out("glLockArraysEXT %s, glActiveTextureARB %s\r\n", p_lock && p_unlock ? "tak" : "brak",
        p_active && p_client_active ? "tak" : "brak");
    return 0;
}

static void cleanup(void)
{
    if (g_rc) {
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(g_rc);
    }
    if (g_dc)
        ReleaseDC(g_hwnd, g_dc);
    if (g_hwnd)
        DestroyWindow(g_hwnd);
    if (g_full)
        ChangeDisplaySettingsA(NULL, 0);
}

/* ---------- dane ---------- */

static DWORD rnd_state = 12345;

static DWORD rnd(void)
{
    rnd_state = rnd_state * 1103515245 + 12345;
    return rnd_state >> 8;
}

static void tri(V2 *v, float x, float y, float s, int back)
{
    DWORD c = 0xFF000000 | (rnd() & 0xFFFFFF);

    v[0].x = x;          v[0].y = y;
    v[1].x = x + s;      v[1].y = y;
    v[2].x = x;          v[2].y = y + s;
    if (back) {          /* odwrócona kolejność: przy GL_CULL_FACE odrzucony */
        V2 t = v[1];
        v[1] = v[2];
        v[2] = t;
    }
    v[0].z = v[1].z = v[2].z = 0.5f;
    v[0].color = v[1].color = v[2].color = c;
    v[0].u = 0; v[0].v = 0;
    v[1].u = 1; v[1].v = 0;
    v[2].u = 0; v[2].v = 1;
}

/* Siatka 2D ma oś y w dół (glOrtho 0..w, h..0), więc trójkąt (x,y),(x+s,y),(x,y+s)
 * jest na ekranie zgodny z ruchem wskazówek zegara; glFrontFace(GL_CW) czyni go przodem. */
static void build_geometry(void)
{
    int i, s, r, c, k;

    for (i = 0; i < NTRI; i++) {
        float x = (float)(rnd() % (g_w - 12)), y = (float)(rnd() % (g_h - 12));
        tri(&g_tris[i * 3], x, y, 10.0f, 0);
        tri(&g_tiny[i * 3], x, y, 2.0f, 0);
        tri(&g_back[i * 3], x, y, 10.0f, 1);
    }
    for (i = 0; i < NTRI / 2; i++) {
        float x = (float)(rnd() % (g_w - 12)), y = (float)(rnd() % (g_h - 12));
        V2 *q = &g_qv[i * 4];
        DWORD col = 0xFF000000 | (rnd() & 0xFFFFFF);
        for (k = 0; k < 4; k++) {
            q[k].x = x + ((k == 1 || k == 2) ? 10.0f : 0.0f);
            q[k].y = y + (k >= 2 ? 10.0f : 0.0f);
            q[k].z = 0.5f;
            q[k].color = col;
            q[k].u = (k == 1 || k == 2) ? 1.0f : 0.0f;
            q[k].v = k >= 2 ? 1.0f : 0.0f;
        }
    }
    for (i = 0; i < BATCH / 2; i++) {
        g_qi[i * 6 + 0] = (GLushort)(i * 4 + 0);
        g_qi[i * 6 + 1] = (GLushort)(i * 4 + 1);
        g_qi[i * 6 + 2] = (GLushort)(i * 4 + 2);
        g_qi[i * 6 + 3] = (GLushort)(i * 4 + 0);
        g_qi[i * 6 + 4] = (GLushort)(i * 4 + 2);
        g_qi[i * 6 + 5] = (GLushort)(i * 4 + 3);
    }

    /* q3: ściana 4 x 5 powierzchni na płaszczyźnie z = -2, widziana z (0,0,0)
     * przez perspektywę 90 stopni; każda powierzchnia 10 x 5 komórek. */
    for (s = 0; s < NSURF; s++) {
        float x0 = -2.0f + (float)(s % 4), y0 = -1.5f + 0.6f * (float)(s / 4);
        for (r = 0; r <= SROWS; r++)
            for (c = 0; c <= SCOLS; c++) {
                VQ *v = &g_sv[s][r * (SCOLS + 1) + c];
                v->xyz[0] = x0 + (float)c * 0.1f;
                v->xyz[1] = y0 + (float)r * 0.12f;
                v->xyz[2] = -2.0f;
                v->xyz[3] = 1.0f;
                v->st[0] = (float)c * 0.25f;
                v->st[1] = (float)r * 0.25f;
                v->lm[0] = (float)c / SCOLS;
                v->lm[1] = (float)r / SROWS;
                v->color = 0xFFFFFFFF;
            }
    }
    for (r = 0, k = 0; r < SROWS; r++)
        for (c = 0; c < SCOLS; c++) {
            GLuint a = r * (SCOLS + 1) + c, b = a + 1, d = a + SCOLS + 1, e = d + 1;
            g_si[k++] = a; g_si[k++] = b; g_si[k++] = e;
            g_si[k++] = a; g_si[k++] = e; g_si[k++] = d;
        }
}

/* Tekstura RGB z mipmapami liczonymi uśrednianiem 2x2. */
static void upload_mips(int size, int checker)
{
    int level = 0, x, y;

    for (y = 0; y < size; y++)
        for (x = 0; x < size; x++) {
            BYTE *p = &g_texels[(y * size + x) * 3];
            int on = checker ? (((x >> 4) ^ (y >> 4)) & 1) : 0;
            p[0] = (BYTE)(checker ? (on ? 230 : 40) : 64 + (x * 191) / size);
            p[1] = (BYTE)(checker ? (on ? 200 : 60) : 64 + (y * 191) / size);
            p[2] = (BYTE)(checker ? (on ? 120 : 160) : 200);
        }
    for (;;) {
        glTexImage2D(GL_TEXTURE_2D, level, GL_RGB, size, size, 0, GL_RGB, GL_UNSIGNED_BYTE,
                     g_texels);
        if (size == 1)
            break;
        for (y = 0; y < size / 2; y++)
            for (x = 0; x < size / 2; x++) {
                int ch;
                for (ch = 0; ch < 3; ch++) {
                    int s = g_texels[((2 * y) * size + 2 * x) * 3 + ch] +
                            g_texels[((2 * y) * size + 2 * x + 1) * 3 + ch] +
                            g_texels[((2 * y + 1) * size + 2 * x) * 3 + ch] +
                            g_texels[((2 * y + 1) * size + 2 * x + 1) * 3 + ch];
                    g_texels[(y * (size / 2) + x) * 3 + ch] = (BYTE)(s / 4);
                }
            }
        size /= 2;
        level++;
    }
}

static int make_textures(void)
{
    glGenTextures(1, &g_tex);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    upload_mips(TEXSZ, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glGenTextures(1, &g_lm);
    glBindTexture(GL_TEXTURE_2D, g_lm);
    upload_mips(LMSZ, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, 0);
    CHECK(10, glGetError() == GL_NO_ERROR);
    return 0;
}

/* ---------- sceny ---------- */

static void set_2d(void)
{
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, g_w, g_h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glFrontFace(GL_CW);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDepthFunc(GL_LEQUAL);
}

static void arrays_2d(const V2 *v)
{
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(V2), &v->x);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(V2), &v->color);
    glTexCoordPointer(2, GL_FLOAT, sizeof(V2), &v->u);
}

static void arrays_off(void)
{
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
}

static void draw_arrays(const V2 *v)
{
    int b;
    arrays_2d(v);
    for (b = 0; b < NTRI / BATCH; b++)
        glDrawArrays(GL_TRIANGLES, b * BATCH * 3, BATCH * 3);
    arrays_off();
}

static int f_clear(void) { return 0; }

static int f_imm(void)
{
    int i;
    glBegin(GL_TRIANGLES);
    for (i = 0; i < NTRI * 3; i++) {
        const BYTE *c = (const BYTE *)&g_tris[i].color;
        glColor4ub(c[0], c[1], c[2], c[3]);
        glVertex3f(g_tris[i].x, g_tris[i].y, g_tris[i].z);
    }
    glEnd();
    return 0;
}

static int f_arrays(void) { draw_arrays(g_tris); return 0; }
static int f_tiny(void) { draw_arrays(g_tiny); return 0; }

static int f_culled(void)
{
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    draw_arrays(g_back);
    glDisable(GL_CULL_FACE);
    return 0;
}

static int f_elts(void)
{
    int b;
    for (b = 0; b < NTRI / BATCH; b++) {
        arrays_2d(&g_qv[b * (BATCH / 2) * 4]);
        glDrawElements(GL_TRIANGLES, BATCH / 2 * 6, GL_UNSIGNED_SHORT, g_qi);
    }
    arrays_off();
    return 0;
}

static int f_tex(void)
{
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    draw_arrays(g_tris);
    glDisable(GL_TEXTURE_2D);
    return 0;
}

static void set_3d(void)
{
    /* glFrustum 90 stopni w poziomie, proporcje 4:3, jak w Quake 3. */
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-0.1, 0.1, -0.075, 0.075, 0.1, 100.0);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glFrontFace(GL_CCW);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDepthFunc(GL_LEQUAL);
}

static void q3_arrays(int s, int unit1)
{
    VQ *v = g_sv[s];

    glVertexPointer(3, GL_FLOAT, sizeof(VQ), v->xyz);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(VQ), &v->color);
    if (unit1) {
        p_client_active(GL_TEXTURE1_ARB);
        glTexCoordPointer(2, GL_FLOAT, sizeof(VQ), v->lm);
        p_client_active(GL_TEXTURE0_ARB);
    }
    glTexCoordPointer(2, GL_FLOAT, sizeof(VQ), v->st);
}

static int f_q3(void)
{
    int s;

    if (!p_active)
        return 1;
    set_3d();
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    p_client_active(GL_TEXTURE1_ARB);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    p_client_active(GL_TEXTURE0_ARB);
    p_active(GL_TEXTURE1_ARB);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_lm);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    p_active(GL_TEXTURE0_ARB);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);

    for (s = 0; s < NSURF; s++) {
        q3_arrays(s, 1);
        if (p_lock)
            p_lock(0, SVERTS);
        glDrawElements(GL_TRIANGLES, SIDX, GL_UNSIGNED_INT, g_si);
        if (p_unlock)
            p_unlock();
    }

    p_active(GL_TEXTURE1_ARB);
    glDisable(GL_TEXTURE_2D);
    p_client_active(GL_TEXTURE1_ARB);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    p_client_active(GL_TEXTURE0_ARB);
    p_active(GL_TEXTURE0_ARB);
    glDisable(GL_TEXTURE_2D);
    arrays_off();
    set_2d();
    return 0;
}

static int f_q3pass(void)
{
    int s;

    set_3d();
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    for (s = 0; s < NSURF; s++) {
        VQ *v = g_sv[s];
        q3_arrays(s, 0);
        if (p_lock)
            p_lock(0, SVERTS);
        glBindTexture(GL_TEXTURE_2D, g_tex);
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glDrawElements(GL_TRIANGLES, SIDX, GL_UNSIGNED_INT, g_si);
        glBindTexture(GL_TEXTURE_2D, g_lm);
        glTexCoordPointer(2, GL_FLOAT, sizeof(VQ), v->lm);
        glEnable(GL_BLEND);
        glBlendFunc(GL_DST_COLOR, GL_ZERO);
        glDepthMask(GL_FALSE);
        glDrawElements(GL_TRIANGLES, SIDX, GL_UNSIGNED_INT, g_si);
        if (p_unlock)
            p_unlock();
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
    arrays_off();
    set_2d();
    return 0;
}

/* ---------- przebieg ---------- */

typedef struct TEST {
    const char *name;
    int (*frame)(void);
    int z;
    DWORD per_frame;                /* trójkąty (albo piksele, gdy pixels) na klatkę */
    int pixels;
} TEST;

static void write_bmp(const char *path, const void *bits, DWORD size)
{
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    HANDLE f;
    DWORD n;

    ZeroMemory(&ih, sizeof ih);
    ih.biSize = sizeof ih;
    ih.biWidth = g_w;
    ih.biHeight = g_h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biCompression = BI_RGB;
    ZeroMemory(&fh, sizeof fh);
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + size;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        WriteFile(f, &fh, sizeof fh, &n, NULL);
        WriteFile(f, &ih, sizeof ih, &n, NULL);
        WriteFile(f, bits, size, &n, NULL);
        CloseHandle(f);
    }
}

/* Odczyt tylnego bufora (glReadPixels, wiersze od dołu jak w BMP) do GLRn.BMP. */
static void readback(int num)
{
    static BYTE buf[640 * 480 * 3];
    char path[40];
    LONGLONG t0;
    DWORD i;

    if (g_w * g_h * 3 > sizeof buf)
        return;
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    t0 = now();
    glReadPixels(0, 0, g_w, g_h, GL_RGB, GL_UNSIGNED_BYTE, buf);
    g_read_us = us(now() - t0);
    for (i = 0; i < g_w * g_h * 3; i += 3) {
        BYTE t = buf[i];
        buf[i] = buf[i + 2];
        buf[i + 2] = t;
    }
    wsprintfA(path, "C:\\TRIDTEST\\GLR%d.BMP", num);
    write_bmp(path, buf, g_w * g_h * 3);
}

/* Zrzut obszaru klienta okna z ekranu (to, co widać po SwapBuffers) do 24-bitowego BMP. */
static void shot(int num)
{
    char path[40];
    BITMAPFILEHEADER fh;
    BITMAPINFOHEADER ih;
    void *bits = NULL;
    HBITMAP bmp;
    HDC sdc, mdc;
    HANDLE f;
    DWORD n, size = ((g_w * 3 + 3) & ~3u) * g_h;

    ZeroMemory(&ih, sizeof ih);
    ih.biSize = sizeof ih;
    ih.biWidth = g_w;
    ih.biHeight = g_h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biCompression = BI_RGB;
    sdc = GetDC(g_hwnd);
    mdc = CreateCompatibleDC(sdc);
    bmp = CreateDIBSection(mdc, (BITMAPINFO *)&ih, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(mdc, bmp);
        BitBlt(mdc, 0, 0, g_w, g_h, sdc, 0, 0, SRCCOPY);
        GdiFlush();
        SelectObject(mdc, old);
        wsprintfA(path, "C:\\TRIDTEST\\GLB%d.BMP", num);
        ZeroMemory(&fh, sizeof fh);
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof fh + sizeof ih;
        fh.bfSize = fh.bfOffBits + size;
        f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f != INVALID_HANDLE_VALUE) {
            WriteFile(f, &fh, sizeof fh, &n, NULL);
            WriteFile(f, &ih, sizeof ih, &n, NULL);
            WriteFile(f, bits, size, &n, NULL);
            CloseHandle(f);
        }
    }
    if (bmp)
        DeleteObject(bmp);
    DeleteDC(mdc);
    ReleaseDC(g_hwnd, sdc);
}

static int run_test(int num, const TEST *t, DWORD frames)
{
    LONGLONG t0;
    DWORD f, tu, fps10, rate10;
    GLenum err;

    if (t->z)
        glEnable(GL_DEPTH_TEST);
    else
        glDisable(GL_DEPTH_TEST);
    /* rozgrzewka: pierwsza klatka ładuje tekstury i kompiluje stan */
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (t->frame() > 0) {
        out("%d %-8s brak potrzebnego rozszerzenia\r\n", num, t->name);
        return 0;
    }
    glFinish();
    mark((DWORD)num);
    t0 = now();
    for (f = 0; f < frames; f++) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        t->frame();
        if (g_readback && f == frames - 1)
            readback(num);              /* czas odczytu wchodzi do czasu testu */
        SwapBuffers(g_dc);
        pump();
    }
    glFinish();
    tu = us(now() - t0);
    if (!tu)
        tu = 1;
    if (g_shots)
        shot(num);
    err = glGetError();
    fps10 = (DWORD)((unsigned long long)frames * 10000000 / tu);
    rate10 = (DWORD)((unsigned long long)t->per_frame * frames * (t->pixels ? 10 : 10000) / tu);
    out("%d %-8s %5lu klatek %9lu us %7lu us/klatke %4lu.%01lu fps %6lu.%01lu %s%s",
        num, t->name, frames, tu, tu / frames, fps10 / 10, fps10 % 10, rate10 / 10, rate10 % 10,
        t->pixels ? "Mpix/s" : "tys. trojkatow/s", err ? " BLAD GL" : "");
    if (g_readback)
        out(", glReadPixels %lu us", g_read_us);
    out("\r\n");
    return 0;
}

static int run_all(DWORD mult)
{
    const TEST tests[] = {
        { "clear", f_clear, 1, g_w * g_h, 1 },
        { "imm", f_imm, 1, NTRI, 0 },
        { "arrays", f_arrays, 1, NTRI, 0 },
        { "elts", f_elts, 1, NTRI, 0 },
        { "tiny", f_tiny, 1, NTRI, 0 },
        { "culled", f_culled, 1, NTRI, 0 },
        { "tex", f_tex, 1, NTRI, 0 },
        { "q3", f_q3, 1, NSURF * SIDX / 3, 0 },
        { "q3pass", f_q3pass, 1, NSURF * SIDX / 3, 0 },
    };
    int i;

    glViewport(0, 0, g_w, g_h);
    glClearColor(0.125f, 0.19f, 0.25f, 1.0f);
    glClearDepth(1.0);
    set_2d();
    for (i = 0; i < (int)(sizeof tests / sizeof tests[0]); i++)
        if (run_test(i + 1, &tests[i], g_short ? 3 : 30 * mult) < 0)
            return -1;
    mark(0);
    return 0;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\GLBENCH.TXT";
    DWORD mult = 1;
    int code = 0;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        for (; *a; a++) {
            if (*a == 'f')
                g_full = 1;
            else if (*a == 'g')
                g_generic = 1;
            else if (*a == 's')
                g_stencil = 1;
            else if (*a == 'z')
                g_shots = 1;
            else if (*a == 'k')
                g_short = 1;
            else if (*a == 'r')
                g_readback = 1;
            else if (*a >= '1' && *a <= '9')
                mult = (DWORD)(*a - '0');
        }
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("GLBENCH, mnoznik %lu, QPF %lu, pierscien %s\r\n", mult, bench_qpf(),
        bench_ring() ? "tak" : "nie");
    build_geometry();
    if (init() < 0 || make_textures() < 0 || run_all(mult) < 0) {
        out("BLAD w kroku %d, GetLastError %lu, glGetError %04x\r\n", g_step, GetLastError(),
            g_rc ? glGetError() : 0);
        code = g_step ? g_step : 1;
    }
    cleanup();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
