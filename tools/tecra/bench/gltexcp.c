/*
 * GLTEXCP.EXE: podmiany tekstur między trójkątami w OpenGL (docs/43, „Zawieszenia układu i ich
 * przyczyna”). Sprawdza zwykłymi wywołaniami OpenGL, czy ICD (kopie poziomów tekstury silnikiem 2D
 * w liście komend) wpada w dwa błędy układu znalezione przy Glide:
 *   A  pierwszy trójkąt po kilku operacjach 2D rysuje się ze stanem przeznaczonym dla następnych,
 *   B  operacja 2D prosto za trójkątem zatrzymuje układ, gdy procesor pisze do pamięci karty,
 * oraz trzeci, już samego ICD:
 *   C  po podmianie treści tekstury ustawionej przez cały czas trójkąt czyta stare teksele z pamięci
 *      podręcznej układu (nikt nie zapisał ponownie rejestrów tekstury).
 *
 *   GLTEXCP [plik_wyników] [opcja=wartość ...]      domyślnie C:\TRIDTEST\GLTEXCP.TXT
 *
 *   full=1    pełny ekran 640x480 (domyślnie okno 640x480); bpp=N: głębia kolorów pełnego ekranu, zb=24: Z 24 bit
 *             z szablonem (domyślnie 16 bit)
 *   img=N     próba A: N klatek po 1200 komórek dla każdej liczby kopii K. Komórka: tekstura, której
 *             układ jeszcze używa, dostaje nową treść na K poziomach (K kopii), jeden trójkąt z nią i od
 *             razu inna tekstura. Zły piksel trójkąta: „następna” (kolor tekstury ustawionej za nim),
 *             „stara” (treść sprzed kopii), „inna”. two=1: druga tekstura (i jej K poziomów) włączana
 *             przed tym trójkątem, two=2: druga jednostka włączana dopiero za nim. heavy=N: przed każdą
 *             grupą kopii prostokąt N×N pikseli (praca układu, na którą kopie czekają), after=N: trójkątów z
 *             nową treścią (domyślnie 1), kmin i kmax: zakres K (0-6)
 *   same=N    próba C: ta sama tekstura dostaje nową treść przed każdym trójkątem, jak mapa świateł w Quake 2, dla
 *             czterech wielkości trójkąta (po N x 1200) i trzech układów: jedna jednostka; druga jednostka przy stałej
 *             teksturze pierwszej; druga jednostka, gdy tekstura pierwszej zmienia się co trójkąt
 *   race=S    próba B przez S sekund: małe podmiany i małe trójkąty, tak gęsto, jak się da; co pack podmian
 *             ładowanie up KB do tekstur, których układ nie używa (procesor pisze wprost do pamięci karty);
 *             tsz=N: bok trójkąta w pikselach (domyślnie 12; duże zajmują układ, więc podmiana idzie przez listę)
 *   play=S    podmiany jak w grze przez S sekund: losowe prostokąty na poziomach tekstur w użyciu, losowe
 *             stany (mieszanie, test Z, jedna albo dwie jednostki), 1-24 trójkąty na podmianę, SwapBuffers
 *   pack=N    race: podmian w paczce (domyślnie 64); up=KB (domyślnie 32); tris=N trójkątów na podmianę (1)
 *   seed=N    początek ciągu losowego; maxh=N: koniec próby po N zawieszeniach (domyślnie 40)
 *   nowd=1    bez strażnika; wdms=N: po ilu ms postoju wkracza (domyślnie 600). Większe N zostawia układ osobnemu
 *             strażnikowi (GPUWD.EXE), a ten tutaj jest wtedy zapasowy
 *
 * Strażnik: osobny wątek. Gdy wątek rysujący stoi od wdms ms, a układ ani razu nie był w tym czasie bezczynny,
 * zapisuje rejestry i resetuje silnik (kolejność z docs/03, jak glide/hang.c), bez Win16Mutex, USER i GDI.
 * Próba idzie potem dalej, a na końcu zwykła scena jest porównywana z tą sprzed prób.
 *
 * Kod wyjścia: 0 = OK, inaczej numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <GL/gl.h>
#include "gpureset.h"

#define GL_TEXTURE0_ARB 0x84C0
#define GL_TEXTURE1_ARB 0x84C1
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_CLAMP_TO_EDGE 0x812F

#define W 640
#define H 480
#define CELL 16
#define NDYN 16                         /* tekstury podmieniane */
#define NBIG 24                         /* tekstury ładowane wprost (nieużywane w tej chwili) */
#define BIGSZ 128
#define DYNSZ 256
#define MAXLEV 6                        /* 256 … 8: wiersz poziomu ma wielokrotność 16 bajtów */
#define MIN(a, b) ((a) < (b) ? (a) : (b))

typedef void (APIENTRY *PFN_ACTIVE)(GLenum unit);
typedef void (APIENTRY *PFN_MTC2F)(GLenum unit, GLfloat s, GLfloat t);

static HWND g_hwnd;
static HDC g_dc;
static HGLRC g_rc;
static int g_full, g_bpp, g_zb = 16, g_two, g_heavy, g_after = 1, g_kmin, g_kmax = MAXLEV, g_tsz = 12;
static int g_wdms = 600;
static PFN_ACTIVE p_active;
static PFN_MTC2F p_mtc;
static GLuint g_dyn[NDYN], g_big[NBIG], g_mark[2];
static WORD g_noise[512 * 512];
static WORD g_line[W], g_ref[W * H], g_cur[W * H];

/* ---------- strażnik ---------- */

static struct {
    volatile LONG hb;                   /* rośnie przy każdym kroku wątku rysującego */
    volatile LONG hangs, failed;
    volatile LONG quit;
    HANDLE thr;
    int n;
    struct { DWORD r[8]; int ok; } rec[64];
    LONG phase;                         /* numer próby, do zapisu */
} wd;

static DWORD WINAPI wd_main(LPVOID arg)
{
    static const WORD reg[8] = { 0x2120, 0x2370, 0x2800, 0x2138, 0x2140, 0x2124, 0x2360, 0x281C };
    LONG hb = -1;
    int n = 0, i, k;

    (void)arg;
    while (!wd.quit) {
        int idle;

        Sleep(50);
        idle = 0;
        for (i = 0; i < 20 && !idle; i++)
            idle = gpu_idle();
        if (idle || gpu->d3d_contexts || wd.hb != hb || gpu_lost()) {
            hb = wd.hb;
            n = 0;
            continue;
        }
        if (++n < g_wdms / 50)
            continue;
        n = 0;
        k = wd.n < 64 ? wd.n++ : 63;
        for (i = 0; i < 8; i++)
            wd.rec[k].r[i] = gpu_rd(reg[i]);
        gpu_reset();
        Sleep(2);
        wd.rec[k].ok = gpu_reset();
        if (!wd.rec[k].ok)
            wd.failed++;
        wd.hangs++;
        if (wd.failed >= 3)
            return 1;
    }
    return 0;
}

static int wd_start(void)
{
    DWORD id;

    if (!gpu_open())
        return 0;
    wd.thr = CreateThread(NULL, 16384, wd_main, NULL, 0, &id);
    if (!wd.thr)
        return 0;
    SetThreadPriority(wd.thr, THREAD_PRIORITY_TIME_CRITICAL);
    return 1;
}

static void wd_log(int from)
{
    int i;

    for (i = from; i < wd.n && i < from + 6; i++)
        out("    stoi: 2120 %08lx 2370 %08lx 2800 %08lx, 2D cel %08lx rozmiar %08lx komenda %08lx,"
            " 2360 %08lx 281c %08lx; reset %s\r\n", wd.rec[i].r[0], wd.rec[i].r[1], wd.rec[i].r[2],
            wd.rec[i].r[3], wd.rec[i].r[4], wd.rec[i].r[5], wd.rec[i].r[6], wd.rec[i].r[7],
            wd.rec[i].ok ? "pomogl" : "BEZ SKUTKU");
}

/* ---------- okno i kontekst ---------- */

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_SETCURSOR && g_full) {
        SetCursor(NULL);
        return TRUE;
    }
    return DefWindowProcA(h, msg, wp, lp);
}

static int pump(void)
{
    MSG m;
    int stop = 0;

    while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE)
            stop = 1;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    return stop;
}

static int init(void)
{
    WNDCLASSA wc;
    PIXELFORMATDESCRIPTOR pfd;
    RECT r = { 0, 0, W, H };
    DWORD style = WS_POPUP | WS_VISIBLE;
    int pf;

    if (g_full) {
        DEVMODEA dm;

        ZeroMemory(&dm, sizeof dm);
        dm.dmSize = sizeof dm;
        dm.dmPelsWidth = W;
        dm.dmPelsHeight = H;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        if (g_bpp) {
            dm.dmBitsPerPel = (DWORD)g_bpp;
            dm.dmFields |= DM_BITSPERPEL;
        }
        if (ChangeDisplaySettingsA(&dm, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL)
            g_full = 0;
    }
    ZeroMemory(&wc, sizeof wc);
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = wndproc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    wc.lpszClassName = "GLTEXCP";
    RegisterClassA(&wc);
    if (!g_full) {
        style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
        AdjustWindowRect(&r, style, FALSE);
    }
    g_hwnd = CreateWindowExA(g_full ? WS_EX_TOPMOST : 0, "GLTEXCP", "GLTEXCP", style, 0, 0,
                             r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    if (!g_hwnd)
        return 1;
    SetForegroundWindow(g_hwnd);
    pump();
    g_dc = GetDC(g_hwnd);
    if (!g_dc)
        return 2;
    ZeroMemory(&pfd, sizeof pfd);
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = (BYTE)GetDeviceCaps(g_dc, BITSPIXEL);
    pfd.cDepthBits = (BYTE)g_zb;
    pfd.cStencilBits = g_zb > 16 ? 8 : 0;
    pf = ChoosePixelFormat(g_dc, &pfd);
    if (!pf || !SetPixelFormat(g_dc, pf, &pfd))
        return 3;
    g_rc = wglCreateContext(g_dc);
    if (!g_rc)
        return 4;
    if (!wglMakeCurrent(g_dc, g_rc))
        return 5;
    p_active = (PFN_ACTIVE)(void (*)(void))wglGetProcAddress("glActiveTextureARB");
    p_mtc = (PFN_MTC2F)(void (*)(void))wglGetProcAddress("glMultiTexCoord2fARB");
    DescribePixelFormat(g_dc, GetPixelFormat(g_dc), sizeof pfd, &pfd);
    out("%s, %d bpp, Z %d bit, szablon %d\r\n", (const char *)glGetString(GL_VENDOR), GetDeviceCaps(g_dc, BITSPIXEL),
        pfd.cDepthBits, pfd.cStencilBits);
    return p_active && p_mtc ? 0 : 6;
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

/* ---------- tekstury i rysowanie ---------- */

static DWORD rnd_s = 1;

static DWORD rnd(void)
{
    rnd_s = rnd_s * 1103515245u + 12345u;
    return rnd_s >> 8;
}

static void texparam(GLenum min)
{
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)min);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
}

static void fill565(WORD *p, int n, WORD c)
{
    while (n--)
        *p++ = c;
}

static void sub565(int lev, int x, int y, int w, int h, const WORD *p)
{
    glTexSubImage2D(GL_TEXTURE_2D, lev, x, y, w, h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, p);
}

static void textures(void)
{
    static WORD one[8 * 8];
    int i, l;

    for (i = 0; i < 512 * 512; i++)
        g_noise[i] = (WORD)(rnd() | 0x0841);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_PACK_ALIGNMENT, 2);
    glGenTextures(NDYN, g_dyn);
    glGenTextures(NBIG, g_big);
    glGenTextures(2, g_mark);
    for (i = 0; i < NDYN; i++) {
        glBindTexture(GL_TEXTURE_2D, g_dyn[i]);
        texparam(GL_NEAREST_MIPMAP_NEAREST);
        for (l = 0; DYNSZ >> l; l++)
            glTexImage2D(GL_TEXTURE_2D, l, GL_RGB5, DYNSZ >> l, DYNSZ >> l, 0, GL_RGB,
                         GL_UNSIGNED_SHORT_5_6_5, g_noise + i * 997);
    }
    for (i = 0; i < NBIG; i++) {
        glBindTexture(GL_TEXTURE_2D, g_big[i]);
        texparam(GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB5, BIGSZ, BIGSZ, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5,
                     g_noise + i * 499);
    }
    for (i = 0; i < 2; i++) {
        fill565(one, 64, i ? 0xFFFF : 0xF800);
        glBindTexture(GL_TEXTURE_2D, g_mark[i]);
        texparam(GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB5, 8, 8, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, one);
    }
}

static void base_state(void)
{
    p_active(GL_TEXTURE1_ARB);
    glDisable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    p_active(GL_TEXTURE0_ARB);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DITHER);
    glShadeModel(GL_SMOOTH);
    glViewport(0, 0, W, H);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, W, H, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glColor4f(1, 1, 1, 1);
}

static void quad(float x, float y, float w, float h, float u, float v)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(x, y);
    glTexCoord2f(u, 0); glVertex2f(x + w, y);
    glTexCoord2f(u, v); glVertex2f(x + w, y + h);
    glTexCoord2f(0, v); glVertex2f(x, y + h);
    glEnd();
}

/* Zwykła scena bez podmian, do porównania przed próbami i po nich. */
static void plain_scene(WORD *to)
{
    int i;

    base_state();
    glClearColor(0, 0, 0.5f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    for (i = 0; i < NBIG; i++) {
        glBindTexture(GL_TEXTURE_2D, g_big[i]);
        sub565(0, 0, 0, BIGSZ, BIGSZ, g_noise + i * 499);
        glBegin(GL_TRIANGLES);
        glTexCoord2f(0, 0); glVertex3f((float)(i % 6 * 100 + 10), (float)(i / 6 * 110 + 10), 0.5f);
        glTexCoord2f(1, 0); glVertex3f((float)(i % 6 * 100 + 138), (float)(i / 6 * 110 + 10), -0.5f);
        glTexCoord2f(0, 1); glVertex3f((float)(i % 6 * 100 + 10), (float)(i / 6 * 110 + 138), 0.1f);
        glEnd();
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    p_active(GL_TEXTURE1_ARB);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_big[3]);
    p_active(GL_TEXTURE0_ARB);
    glBindTexture(GL_TEXTURE_2D, g_big[1]);
    glBegin(GL_TRIANGLES);
    p_mtc(GL_TEXTURE1_ARB, 0, 0); glTexCoord2f(0, 0); glVertex3f(200, 40, 0);
    p_mtc(GL_TEXTURE1_ARB, 2, 0); glTexCoord2f(3, 0); glVertex3f(600, 90, 0.2f);
    p_mtc(GL_TEXTURE1_ARB, 0, 2); glTexCoord2f(0, 3); glVertex3f(260, 460, 0.4f);
    glEnd();
    glReadPixels(0, 0, W, H, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, to);
    base_state();
    SwapBuffers(g_dc);
    wd.hb++;
}

/* ---------- próba A ---------- */

/* Kolory tekstury próby: bez czerwieni i bez bieli (te mają tekstury „następne”). */
static WORD test_color(int n)
{
    return (WORD)((8 + n * 7 % 48) << 5 | (3 + n * 5 % 28));
}

static int img(int frames, DWORD bad_all[MAXLEV + 1])
{
    static WORD px[32 * 32];
    static WORD want[W / CELL * (H / CELL)], old[W / CELL * (H / CELL)];
    int k, f, l, c, cols = W / CELL, rows = H / CELL, n = cols * rows, seq = 0;

    out("proba A (img): %d klatek po %d komorek na kazde K, druga tekstura: %s, przed kopiami %dx%d px,"
        " trojkatow po kopiach %d\r\n", frames, n,
        g_two == 1 ? "wlaczana przed trojkatem" : g_two ? "wlaczana za trojkatem" : "brak", g_heavy, g_heavy, g_after);
    for (k = g_kmin; k <= g_kmax && k <= MAXLEV; k++) {
        DWORD bad[3] = { 0, 0, 0 }, cells = 0, marks = 0;
        LONG h0 = wd.hangs;
        int n0 = wd.n;

        for (f = 0; f < frames; f++) {
            WORD prev[2] = { 0, 0 };

            base_state();
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            /* Praca na kilka ms, żeby układ był zajęty i lista rosła bez uruchamiania. */
            glBindTexture(GL_TEXTURE_2D, g_big[0]);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ZERO, GL_ONE);
            for (l = 0; l < 6; l++)
                quad(0, 0, W, H, 5, 4);
            glDisable(GL_BLEND);
            for (c = 0; c < n; c++) {
                float x = (float)(c % cols * CELL), y = (float)(c / cols * CELL);
                int d = c & 1;

                wd.hb++;
                /* Tekstura w użyciu: poprzedni trójkąt z nią, w innym miejscu ekranu. */
                glBindTexture(GL_TEXTURE_2D, g_dyn[d]);
                if (c < 2) {
                    glBegin(GL_TRIANGLES);
                    glTexCoord2f(0, 0); glVertex2f(x, y);
                    glTexCoord2f(0, 0); glVertex2f(x + 2, y);
                    glTexCoord2f(0, 0); glVertex2f(x, y + 2);
                    glEnd();
                }
                if (g_heavy) {                  /* bez zmiany obrazu: mieszanie 0, 1 */
                    glEnable(GL_BLEND);
                    glBlendFunc(GL_ZERO, GL_ONE);
                    quad(0, 0, (float)g_heavy, (float)g_heavy, 0, 0);
                    glDisable(GL_BLEND);
                }
                seq++;
                want[c] = test_color(seq);
                old[c] = prev[d];
                prev[d] = k ? want[c] : 0;
                fill565(px, 16 * 16, want[c]);
                for (l = 0; l < k; l++)
                    sub565(l, 0, 0, MIN(16, DYNSZ >> l), MIN(16, DYNSZ >> l), px);
                if (g_two == 1) {               /* druga jednostka z własnymi kopiami, sam kolor jednostki 0 */
                    p_active(GL_TEXTURE1_ARB);
                    glEnable(GL_TEXTURE_2D);
                    glBindTexture(GL_TEXTURE_2D, g_dyn[2 + d]);
                    fill565(px, 16 * 16, 0xFFFF);
                    for (l = 0; l < k; l++)
                        sub565(l, 0, 0, MIN(16, DYNSZ >> l), MIN(16, DYNSZ >> l), px);
                    p_active(GL_TEXTURE0_ARB);
                }
                /* Jeden trójkąt z nową treścią (teksele 0..14 poziomu 0)… */
                glBegin(GL_TRIANGLES);
                for (l = 0; l < g_after; l++) {
                    if (g_two == 1)
                        p_mtc(GL_TEXTURE1_ARB, 0, 0);
                    glTexCoord2f(0, 0); glVertex2f(x, y);
                    if (g_two == 1)
                        p_mtc(GL_TEXTURE1_ARB, 14.f / DYNSZ, 0);
                    glTexCoord2f(14.f / DYNSZ, 0); glVertex2f(x + 14, y);
                    if (g_two == 1)
                        p_mtc(GL_TEXTURE1_ARB, 0, 14.f / DYNSZ);
                    glTexCoord2f(0, 14.f / DYNSZ); glVertex2f(x, y + 14);
                }
                glEnd();
                /* …i od razu inna tekstura (czerwona), przy two=2 z drugą jednostką. */
                if (g_two == 1) {
                    p_active(GL_TEXTURE1_ARB);
                    glDisable(GL_TEXTURE_2D);
                    p_active(GL_TEXTURE0_ARB);
                }
                glBindTexture(GL_TEXTURE_2D, g_mark[0]);
                if (g_two == 2) {
                    p_active(GL_TEXTURE1_ARB);
                    glEnable(GL_TEXTURE_2D);
                    glBindTexture(GL_TEXTURE_2D, g_mark[1]);
                    p_active(GL_TEXTURE0_ARB);
                }
                glBegin(GL_TRIANGLES);
                for (l = 0; l < 3; l++) {
                    float o = (float)l;
                    glTexCoord2f(0, 0); glVertex2f(x + 15 - o, y + 15 - o);
                    glTexCoord2f(0, 0); glVertex2f(x + 15 - o, y + 11 - o);
                    glTexCoord2f(0, 0); glVertex2f(x + 11 - o, y + 15 - o);
                }
                glEnd();
                if (g_two == 2) {
                    p_active(GL_TEXTURE1_ARB);
                    glDisable(GL_TEXTURE_2D);
                    p_active(GL_TEXTURE0_ARB);
                }
            }
            for (l = 0; l < rows; l++) {
                glReadPixels(0, H - 1 - (l * CELL + 3), W, 1, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, g_line);
                wd.hb++;
                for (c = 0; c < cols; c++) {
                    WORD got = g_line[c * CELL + 3];
                    int i = l * cols + c;

                    cells++;
                    if (!k)
                        continue;               /* bez kopii: tylko liczba komórek i zawieszeń */
                    if (got == want[i])
                        continue;
                    if (got == 0xF800 || got == 0xFFFF)
                        bad[0]++;
                    else if (got == old[i])
                        bad[1]++;
                    else
                        bad[2]++;
                }
                glReadPixels(0, H - 1 - (l * CELL + 13), W, 1, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, g_line);
                for (c = 0; c < cols; c++)
                    marks += g_line[c * CELL + 13] == 0xF800;
            }
            SwapBuffers(g_dc);
            if (pump())
                return -1;
        }
        bad_all[k] = bad[0] + bad[1] + bad[2];
        out("  K=%d: komorek %lu, zlych %lu (nastepna %lu, stara %lu, inna %lu), znaczniki dobre %lu,"
            " zawieszen %ld\r\n", k, cells, bad_all[k], bad[0], bad[1], bad[2], marks, (long)(wd.hangs - h0));
        wd_log(n0);
        if (wd.failed)
            return -1;
    }
    return 0;
}

/* ---------- próba C ---------- */

static int same(int times, DWORD *all)
{
    static const int cell[4] = { 16, 32, 80, 160 };
    static const char *const name[3] = { "jedna jednostka", "druga jednostka, pierwsza bez zmian",
                                         "druga jednostka, pierwsza zmieniana" };
    static WORD px[16 * 16], want[W / 16 * (H / 16)];
    static GLuint white[2];
    int v, z, f, c, l, k, seq = 0;

    out("proba C (same): tekstura zmieniana przed kazdym trojkatem, bez innych zmian stanu\r\n");
    fill565(px, 16 * 16, 0xFFFF);
    glGenTextures(2, white);
    for (l = 0; l < 2; l++) {
        glBindTexture(GL_TEXTURE_2D, white[l]);
        texparam(GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB5, 16, 16, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, px);
    }
    for (v = 0; v < 3; v++)
        for (z = 0; z < 4; z++) {
            int cs = cell[z], cols = W / cs, rows = H / cs, n = cols * rows, nf = (1200 * times + n - 1) / n;
            DWORD cells = 0, stale = 0, other = 0;
            LONG h0 = wd.hangs;
            int n0 = wd.n;

            for (f = 0; f < nf; f++) {
                base_state();
                glClearColor(0, 0, 0, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                glBindTexture(GL_TEXTURE_2D, g_big[0]);
                glEnable(GL_BLEND);
                glBlendFunc(GL_ZERO, GL_ONE);
                for (l = 0; l < 2; l++)
                    quad(0, 0, W, H, 5, 4);
                glDisable(GL_BLEND);
                if (v) {
                    glBindTexture(GL_TEXTURE_2D, white[0]);
                    p_active(GL_TEXTURE1_ARB);
                    glEnable(GL_TEXTURE_2D);
                }
                glBindTexture(GL_TEXTURE_2D, g_dyn[0]);
                for (c = 0; c < n; c++) {
                    float x = (float)(c % cols * cs), y = (float)(c / cols * cs), e = (float)(cs - 2);
                    const float t = 14.f / DYNSZ;

                    wd.hb++;
                    want[c] = test_color(++seq);
                    fill565(px, 16 * 16, want[c]);
                    if (v == 2) {
                        p_active(GL_TEXTURE0_ARB);
                        glBindTexture(GL_TEXTURE_2D, white[c & 1]);
                        p_active(GL_TEXTURE1_ARB);
                    }
                    sub565(0, 0, 0, 16, 16, px);
                    glBegin(GL_TRIANGLES);
                    p_mtc(GL_TEXTURE0_ARB, 0, 0); p_mtc(GL_TEXTURE1_ARB, 0, 0); glVertex2f(x, y);
                    p_mtc(GL_TEXTURE0_ARB, t, 0); p_mtc(GL_TEXTURE1_ARB, t, 0); glVertex2f(x + e, y);
                    p_mtc(GL_TEXTURE0_ARB, 0, t); p_mtc(GL_TEXTURE1_ARB, 0, t); glVertex2f(x, y + e);
                    glEnd();
                }
                for (l = 0; l < rows; l++) {
                    static BYTE st[W / 16];

                    for (k = 0; k < 2; k++) {
                        int o = k ? cs / 3 : 2;

                        glReadPixels(0, H - 1 - (l * cs + o), W, 1, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, g_line);
                        wd.hb++;
                        for (c = 0; c < cols; c++) {
                            WORD got = g_line[c * cs + o];
                            int i = l * cols + c;

                            if (!k)
                                st[c] = 0;
                            if (got != want[i])
                                st[c] |= i && got == want[i - 1] ? 1 : 2;
                        }
                    }
                    for (c = 0; c < cols; c++, cells++) {
                        stale += st[c] == 1;
                        other += st[c] > 1;
                    }
                }
                SwapBuffers(g_dc);
                if (pump())
                    return -1;
            }
            *all += stale + other;
            out("  %s, trojkaty %d px: %lu, z trescia sprzed zmiany %lu, inaczej zlych %lu, zawieszen %ld\r\n",
                name[v], cs - 2, cells, stale, other, (long)(wd.hangs - h0));
            wd_log(n0);
            if (wd.failed)
                return -1;
        }
    base_state();
    return 0;
}

/* ---------- próba B ---------- */

static void small_tri(float x, float y, float s)
{
    glVertex2f(x, y);
    glVertex2f(x + s, y);
    glVertex2f(x, y + s);
}

static int race(int sec, int pack, int upkb, int tris, int maxh)
{
    DWORD copies = 0, packs = 0, up = 0, t0 = GetTickCount(), next = 0, big = 0;
    LONG h0 = wd.hangs;
    int n0 = wd.n, i, k, stop = 0;

    out("proba B (race): %d s, paczka %d podmian, %d KB wprost do pamieci karty na paczke, %d trojkat(ow) o boku"
        " %d na podmiane\r\n", sec, pack, upkb, tris, g_tsz);
    base_state();
    while (!stop && GetTickCount() - t0 < (DWORD)sec * 1000 && wd.hangs - h0 < maxh && !wd.failed) {
        for (i = 0; i < pack; i++) {
            int d = (int)(rnd() % NDYN), w = 8 << (rnd() % 3), l = (int)(rnd() % 3);
            int x = (int)(rnd() % (DWORD)((DYNSZ >> l) - w)), y = (int)(rnd() % (DWORD)((DYNSZ >> l) - w));

            wd.hb++;
            glBindTexture(GL_TEXTURE_2D, g_dyn[d]);
            sub565(l, x & ~7, y, w, w / 2, g_noise + (rnd() & 0xFFFF));
            copies++;
            glBegin(GL_TRIANGLES);
            for (k = 0; k < tris; k++) {
                glTexCoord2f(0, 0);
                small_tri((float)(rnd() % (DWORD)(W - g_tsz)), (float)(rnd() % (DWORD)(H - g_tsz)), (float)g_tsz);
            }
            glEnd();
        }
        /* Tekstury spoza bieżących list: ładowanie idzie wprost do pamięci karty, gdy układ
         * wykonuje paczkę. Trójkąt poniżej wymusza sprawdzenie tekstury. */
        for (i = 0; i < upkb; i += BIGSZ * BIGSZ * 2 / 1024) {
            wd.hb++;
            glBindTexture(GL_TEXTURE_2D, g_big[big]);
            big = (big + 1) % NBIG;
            sub565(0, 0, 0, BIGSZ, BIGSZ, g_noise + (rnd() & 0xFFFF));
            up += BIGSZ * BIGSZ * 2 / 1024;
            glBegin(GL_TRIANGLES);
            glTexCoord2f(0, 0);
            small_tri((float)(rnd() % (W - 24)), (float)(rnd() % (H - 24)), 12);
            glEnd();
        }
        packs++;
        if (GetTickCount() - next > 250) {
            next = GetTickCount();
            SwapBuffers(g_dc);
            stop = pump();
        }
    }
    glFinish();
    t0 = GetTickCount() - t0;
    out("  podmian %lu, ladowan wprost %lu KB, paczek %lu, czas %lu ms, zawieszen %ld\r\n", copies, up, packs,
        t0, (long)(wd.hangs - h0));
    wd_log(n0);
    return stop || wd.failed ? -1 : 0;
}

/* ---------- jak w grze ---------- */

static int play(int sec, int maxh)
{
    DWORD copies = 0, frames = 0, tri = 0, t0 = GetTickCount();
    LONG h0 = wd.hangs;
    int n0 = wd.n, i, k, stop = 0;

    out("jak w grze (play): %d s\r\n", sec);
    while (!stop && GetTickCount() - t0 < (DWORD)sec * 1000 && wd.hangs - h0 < maxh && !wd.failed) {
        base_state();
        glClearColor(0, 0, (float)(rnd() & 63) / 255.f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        for (i = 0; i < 160; i++) {
            int d = (int)(rnd() % NDYN), two = (int)(rnd() & 1), tris = 1 + (int)(rnd() % 24);
            DWORD r = rnd();

            wd.hb++;
            p_active(GL_TEXTURE1_ARB);
            if (two) {
                glEnable(GL_TEXTURE_2D);
                glBindTexture(GL_TEXTURE_2D, g_dyn[(d + 1 + rnd() % (NDYN - 1)) % NDYN]);
                if (r & 1) {
                    int w = 8 << (rnd() % 4);
                    sub565(0, (int)(rnd() % (DWORD)(DYNSZ - w)), (int)(rnd() % (DWORD)(DYNSZ - w)), w, w,
                           g_noise + (rnd() & 0xFFFF));
                    copies++;
                }
            } else
                glDisable(GL_TEXTURE_2D);
            p_active(GL_TEXTURE0_ARB);
            glBindTexture(GL_TEXTURE_2D, g_dyn[d]);
            if (r & 6) {
                int l0 = (int)(rnd() % 3), l1 = r & 8 ? l0 + 1 + (int)(rnd() % 3) : l0 + 1, l;
                for (l = l0; l < l1; l++) {
                    int w = 8 << (rnd() % 3);
                    if (w > DYNSZ >> l)
                        w = DYNSZ >> l;
                    sub565(l, (int)(rnd() % (DWORD)((DYNSZ >> l) - w + 1)),
                           (int)(rnd() % (DWORD)((DYNSZ >> l) - w + 1)), w, w, g_noise + (rnd() & 0xFFFF));
                    copies++;
                }
            }
            if (r & 0x30) {
                glDisable(GL_BLEND);
            } else {
                glEnable(GL_BLEND);
                glBlendFunc(r & 0x40 ? GL_ONE : GL_DST_COLOR, r & 0x80 ? GL_ONE : GL_SRC_COLOR);
            }
            glDepthMask(r & 0x300 ? GL_TRUE : GL_FALSE);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, r & 0x400 ? GL_MODULATE : GL_REPLACE);
            glBegin(GL_TRIANGLES);
            for (k = 0; k < tris * 3; k++) {
                float s = tris & 7 ? 60.f : 300.f;
                float x = (float)(rnd() % (W - 40)), y = (float)(rnd() % (H - 40));

                if (k % 3)
                    x = x * s / W, y = y * s / H;
                glColor4ub((GLubyte)rnd(), (GLubyte)rnd(), (GLubyte)rnd(), 255);
                if (two)
                    p_mtc(GL_TEXTURE1_ARB, (float)(rnd() & 255) / 256.f, (float)(rnd() & 255) / 256.f);
                glTexCoord2f((float)(rnd() & 255) / 128.f, (float)(rnd() & 255) / 128.f);
                glVertex3f(x, y, (float)(rnd() & 1023) / 1024.f);
            }
            glEnd();
            tri += (DWORD)tris;
        }
        SwapBuffers(g_dc);
        frames++;
        stop = pump();
    }
    glFinish();
    t0 = GetTickCount() - t0;
    out("  klatek %lu, podmian %lu, trojkatow %lu, czas %lu ms, zawieszen %ld\r\n", frames, copies, tri, t0,
        (long)(wd.hangs - h0));
    wd_log(n0);
    return stop || wd.failed ? -1 : 0;
}

/* ---------- start ---------- */

static int num(const char *s)
{
    int v = 0;

    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return v;
}

static int opt(const char *a, const char *name, int *v)
{
    while (*name && *a == *name)
        a++, name++;
    if (*name || *a != '=')
        return 0;
    *v = num(a + 1);
    return 1;
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\GLTEXCP.TXT";
    int nimg = 0, nsame = 0, nrace = 0, nplay = 0, pack = 64, up = 32, tris = 1, seed = 1, maxh = 40, nowd = 0, code, r = 0, i;
    DWORD bad[MAXLEV + 1], diff = 0, nstale = 0;

    a = next_arg(&p);
    if (a)
        path = a;
    while ((a = next_arg(&p)))
        (void)(opt(a, "full", &g_full) || opt(a, "bpp", &g_bpp) || opt(a, "zb", &g_zb) || opt(a, "img", &nimg) || opt(a, "same", &nsame) || opt(a, "race", &nrace) || opt(a, "play", &nplay)
               || opt(a, "pack", &pack) || opt(a, "up", &up) || opt(a, "tris", &tris) || opt(a, "seed", &seed)
               || opt(a, "maxh", &maxh) || opt(a, "two", &g_two) || opt(a, "nowd", &nowd) || opt(a, "wdms", &g_wdms) || opt(a, "heavy", &g_heavy)
               || opt(a, "after", &g_after) || opt(a, "kmin", &g_kmin) || opt(a, "kmax", &g_kmax)
               || opt(a, "tsz", &g_tsz));
    if (g_tsz < 1 || g_tsz > 400)
        g_tsz = 12;
    if (bench_open(path))
        ExitProcess(100);
    rnd_s = (DWORD)seed;
    code = init();
    if (code) {
        out("krok %d nieudany\r\n", code);
        cleanup();
        bench_close();
        ExitProcess((UINT)code);
    }
    if (!nowd && !wd_start()) {
        out("brak bloku HAL-a, wiec bez straznika: koniec\r\n");
        cleanup();
        bench_close();
        ExitProcess(7);
    }
    textures();
    plain_scene(g_ref);
    plain_scene(g_ref);
    if (nimg)
        r = img(nimg, bad);
    if (nsame && !r)
        r = same(nsame, &nstale);
    if (nrace && !r)
        r = race(nrace, pack, up, tris, maxh);
    if (nplay && !r)
        r = play(nplay, maxh);
    if (!wd.failed) {
        plain_scene(g_cur);
        for (i = 0; i < W * H; i++)
            diff += g_cur[i] != g_ref[i];
        out("scena po probach: %lu pikseli innych niz przed nimi\r\n", diff);
    }
    out("razem zawieszen %ld, resetow bez skutku %ld, wynik %s\r\n", (long)wd.hangs, (long)wd.failed,
        r ? "PRZERWANE" : "koniec");
    cleanup();
    wd.quit = 1;
    if (wd.thr)
        WaitForSingleObject(wd.thr, 500);
    bench_close();
    ExitProcess(wd.failed ? 8 : 0);
}
