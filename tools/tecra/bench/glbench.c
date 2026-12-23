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
 *   p   zamiast testów 1-9 testy wypełniania (niżej, P1-P27): po 8 warstw na całe okno
 *   o   z p: tylko testy wypełniania z jedną teksturą
 *   m   zamiast testów: wybór poziomu mipmapy (G5, docs/09). Tekstura 256x256, każdy poziom
 *       w innym jednolitym kolorze; prostokąty o znanym pomniejszeniu (też różnym w poziomie
 *       i w pionie) i płaszczyzna w perspektywie; odczyt koloru glReadPixels i numer poziomu
 *       razem z poziomem według reguły OpenGL (round(log2(rho)), rho = max skal)
 *   b   z m: przesunięcie LOD +3/32 (GL_EXT_texture_lod_bias) dla porównania progów
 *   y   z m: tekstura poziomów na jednostce 1 (MODULATE), na jednostce 0 biała tekstura
 *       z mipmapami 1×1, 2×2 i 8×8 (1, 2 i 4 gniazda przed jednostką 1; docs/38)
 *   w   zamiast testów: pbuffer RGBA8 i współdzielone tekstury (docs/11)
 *   l   zamiast testów: światło dynamiczne (sqclip, docs/09): podłoga z teksturą i 5 świateł
 *       16x16 GL_CLAMP z czarnym brzegiem, mieszanie DST_COLOR/ONE, ONE/ONE, SRC_ALPHA/ONE;
 *       zrzuty GLB210-212 i czas klatki z 25 światłami
 *   x   zamiast testów: funkcje przeniesione z swrast do układu (docs/07, „Funkcje z ICD
 *       Tridenta”), zrzuty GLB220-226: 220 nożyczki (trójkąty i Clear), 221 maska koloru
 *       (rysowanie i Clear), 222 linie i punkty (kierunki, szerokości, cieniowanie płaskie,
 *       współrzędne całkowite i środki pikseli), 223 glPolygonMode LINE/POINT, 224 mgła
 *       (liniowa, EXP, EXP2) i kolor zwierciadlany, 225 szablon (REPLACE, INCR, EQUAL, Clear
 *       z nożyczkami; wymaga formatu z szablonem, x włącza s), 226 Clear Z 24 bit i test Z,
 *       227 punkty wygładzone i z tłumieniem (EXT_point_parameters jak cząstki Quake 2),
 *       228 glTexSubImage2D między rysowaniami w klatce (mapy świateł Quake 2, docs/15 01);
 *       potem czas 20000 linii i 20000 punktów na klatkę. Porównanie: [gl] tri=0 (swrast)
 *   a   zamiast testów: bramka W2.0 (docs/27). 8 warstw tekstury RGBA z mieszaniem
 *       SRC_ALPHA, ONE_MINUS_SRC_ALPHA (jak P16) albo ONE, ONE. Z: test LEQUAL bez zapisu
 *       (przechodzi), test wyłączony, ALWAYS, LEQUAL z zapisem. Pole: nożyczki jako pas
 *       poziomy, pas pionowy, 4 pasy pionowe (nożyczki zmieniane między pasami), prostokąt
 *       na środku, oraz pas pionowy z samej geometrii (bez nożyczek) jako odniesienie;
 *       50, 25 i 10% okna. Testy 301-330, czas klatki z Clear i SwapBuffers
 *   q   zamiast testów: dokładność Z układu (zskip, docs/27). 400 losowych trójkątów (duże,
 *       strome, cienkie), każdy sam po Clear Z, test ALWAYS z zapisem; odczyt Z16 obrysu
 *       glReadPixels i porównanie z płaszczyzną w środkach pikseli: piksele zapisane poza
 *       trójkątem i odwrotnie (bez krawędzi), największy błąd w jednostkach Z16, rozkład
 *       błędów oraz regresja błąd = ox*dz/dx + oy*dz/dy + c (przesunięcie próbki w px)
 *   v   zamiast testów: duże sprite'y (W2.1, alphaclip=2): tekstura RGBA 64×64 z plamą alfy
 *       i przezroczystymi narożnikami, CLAMP_TO_EDGE, SRC_ALPHA/ONE_MINUS_SRC_ALPHA, na tle
 *       z teksturą, w perspektywie. Zrzuty GLB240 (bez mipmap), 241 (mipmapy, pochylone),
 *       242 (bez mipmap, pochylone), potem czas klatki z 60 sprite'ami
 *   n   zamiast testów: tło Z=1 (W3.1, bgdefer): Clear, niebo z glDepthRange(1,1) z dwiema
 *       teksturami, nieprzezroczysty świat z zapisem Z, drugie przejście EQUAL z mieszaniem,
 *       sprite'y z mieszaniem. Zrzuty GLB250 (niebo na początku), 251 (niebo w dwóch częściach,
 *       druga po świecie, mały skrawek nieba po sprite'ach), 252 (płaskie cieniowanie, test
 *       alfa w świecie, osobny Clear koloru po Clear Z), 253/254 (samo niebo w perspektywie
 *       z zapisem Z i bez), 255/256 (niebo przed i po ścianie z innymi teksturami), potem
 *       czas klatki 250
 *   d   zamiast testów: Z zdegenerowanych trójkątów (W3.1): 2000×mnożnik trójkątów o polu
 *       poniżej 0,5 px (dwa wierzchołki wspólne, prawie współliniowe, mikroskopijne) i cienkich
 *       (pole 0,5–4 px), Z wierzchołków 0,95–0,9999 z rozstępem do 1e-4 (co czwarty do 3e-3),
 *       każdy sam po Clear Z do 0, ALWAYS z zapisem; odczyt Z obrysu (16 albo, z D, 24 bity):
 *       piksele zapisane, największe przekroczenie Z wierzchołków w górę i w dół w jednostkach
 *       bufora, zapisy 0xFFFF
 *   e   zamiast testów: pas ochronny (W4.1, guard=1): kliny 50…2100 px za bokami ekranu,
 *       pokój w perspektywie, drugi przebieg EQUAL, mniejszy viewport; zrzuty GLB260-263,
 *       czas klatki pokoju z dwoma przebiegami
 *   t   zamiast testów: obrócone tekstury na całym ekranie (texstrip, docs/41), jedna tekstura
 *       256x256: 270/271 obrót 45 i 90 stopni, 272 cztery warstwy ONE/ONE, 273 osiem warstw
 *       SRC_ALPHA, 274 tunel w perspektywie z przechyłem i drugim przebiegiem EQUAL, 275 bez
 *       mipmap, filtr NEAREST, 276 warstwa DST_COLOR/ZERO; odczyt glReadPixels do GLR270-276,
 *       suma kontrolna Z i czas klatki każdego obrazu (niezależne od SwapBuffers)
 *   h   pełny ekran w 32 bpp (jak f, ze zmianą głębi pulpitu na czas testu; docs/42)
 *   H   1024x768 zamiast 640x480 (z f albo h)
 *   A   format z 8 bitami alfy; D  z buforem Z 24 bit
 *   B   zamiast testów: cel 32 bpp i 16 bpp sprawdzony liczbowo (glb32.inc, docs/42): Clear,
 *       gradient, wszystkie pary mieszania, maski, szablon po Clear Z; szablon wymaga s
 *   E   zamiast testów: co zmienia Z tego samego trójkąta, test EQUAL po zmianie kolejności
 *       wierzchołków i nożyczek (glb32.inc, docs/42); G  to samo liczbowo na 400 losowych
 *       trójkątach (o ile kroków 2^-24 zmienia Z górna krawędź nożyczek, czy zmieniają inne)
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
 * Testy wypełniania (opcja p), każdy 8 prostokątów na całe okno, Mpix/s z czasu klatki
 * (z Clear i SwapBuffers; koszt warstwy = różnica z P1 przez 8):
 *   P1 pusty     bez warstw          P2 kolor     sam kolor, bez Z
 *   P3 z         Z, każda warstwa bliżej (wszystkie przechodzą)
 *   P4 zodrz     Z, pierwsza najbliżej (reszta odrzucona)
 *   P5 near1     tekstura 256x256, GL_NEAREST, 1 teksel na piksel
 *   P6 lin1      jak wyżej, LINEAR_MIPMAP_NEAREST
 *   P7 lin4mip   pomniejszenie 4x, LINEAR_MIPMAP_NEAREST
 *   P8 lin4      pomniejszenie 4x, GL_LINEAR bez mipmap
 *   P9 tri1      1 teksel na piksel, LINEAR_MIPMAP_LINEAR
 *   P10 lm       tekstura i mapa światła 128x128 (dwie jednostki), bez Z
 *   P11 q3       jak lm z Z (wszystkie przechodzą)
 *   P12 add      tekstura z mieszaniem ONE, ONE, bez Z
 *   P13 q3add    tekstura, test Z bez zapisu (LEQUAL, bliżej), mieszanie ONE, ONE
 *   P14 addat    jak add, ale alfa fragmentu 0 i test alfa GREATER 0: wszystkie odrzucone
 *   P15 addz     jak q3add, ale test Z LESS: wszystkie odrzucone przez Z
 *   P16 alpha    tekstura RGBA z pasami alfa 0 i gradientem, SRC_ALPHA, ONE_MINUS_SRC_ALPHA
 *   P17 alphaadd jak alpha, SRC_ALPHA, ONE
 *   Rozkład kosztu drugiej jednostki (docs/38):
 *   P18 lmc      jak lm, ale stałe UV mapy światła (jeden teksel, bez ruchu w pamięci)
 *   P19 lmsw     jak lm z zamienionymi jednostkami: mapa światła REPLACE w 0, tekstura
 *                z mipmapami MODULATE w 1 (ten sam iloczyn, porównać obraz z lm przy r)
 *   P20 lmsame   ta sama tekstura i te same UV w obu jednostkach (wspólne teksele)
 *   P21 q3c      jak q3 (Z), stałe UV mapy światła
 *   P22 q3sw     jak q3 (Z), zamienione jednostki jak w lmsw
 *   P23 q31      jedna tekstura z Z (q3 bez mapy światła)
 *   P24 q3n      jak q3, NEAREST na mapie światła (jeden wiersz tekseli zamiast dwóch)
 *   P25 q3m10    jak q3, mapa powiększona 10x (UV 0..0,5)
 *   P26 q3m2     jak q3, mapa powiększona 2,5x (UV 0..2, powtarzanie)
 *   P27 q3l8     jak q3, mapa światła L8 (1 bajt na teksel)
 * Brakujące rozszerzenia: test zapisuje "brak" i idzie dalej.
 *
 * Kod wyjścia: 0 = OK, inaczej numer kroku z błędem. Bez CRT. Kod własny.
 */
#include "bench.h"
#include <GL/gl.h>
#include <GL/wglext.h>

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
static int g_full, g_generic, g_stencil, g_shots, g_short, g_readback, g_fill, g_mip, g_mipbias;
static int g_mipunit1;                /* opcja y: m na jednostce 1 */
static int g_dlight, g_feat, g_comb, g_gate, g_zacc, g_spr, g_sky, g_degen, g_guard, g_rot;
static int g_bpp, g_alpha, g_depth24, g_b32, g_inv;
static DWORD g_read_us;
static DWORD g_w = 640, g_h = 480;
static int g_step;
static GLuint g_tex, g_lm, g_rgba, g_lml8;
static PFN_LOCK p_lock;
static PFN_UNLOCK p_unlock;
static PFN_ACTIVE p_active, p_client_active;
typedef void (APIENTRY *PFN_MTC2F)(GLenum unit, GLfloat s, GLfloat t);
static PFN_MTC2F p_mtc;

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
    pfd.cDepthBits = g_depth24 ? 24 : 16;
    pfd.cAlphaBits = g_alpha ? 8 : 0;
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
        if (g_bpp) {
            dm.dmBitsPerPel = (DWORD)g_bpp;
            dm.dmFields |= DM_BITSPERPEL;
        }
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
        p_mtc = (PFN_MTC2F)(void (*)(void))wglGetProcAddress("glMultiTexCoord2fARB");
        out("jednostki tekstur: %ld\r\n", (long)units);
        if (units < 2 || !p_mtc)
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
/* mips = 0: tylko poziom 0 (mapa światła jak w Quake 3, docs/38). */
static void upload_mips(int size, int checker, int mips)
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
        if (size == 1 || !mips)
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
    upload_mips(TEXSZ, 1, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    glGenTextures(1, &g_lm);
    glBindTexture(GL_TEXTURE_2D, g_lm);
    upload_mips(LMSZ, 0, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if (g_fill) {
        static BYTE rgba[64 * 64 * 4];
        int x, y;
        for (y = 0; y < 64; y++)
            for (x = 0; x < 64; x++) {
                BYTE *p = &rgba[(y * 64 + x) * 4];
                p[0] = 4 * y;
                p[1] = 255 - 4 * x;
                p[2] = 127;
                p[3] = x < 32 ? 0 : (x - 32) * 255 / 31;
            }
        glGenTextures(1, &g_rgba);
        glBindTexture(GL_TEXTURE_2D, g_rgba);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        /* Mapa światła L8 (P27): ten sam rozmiar co g_lm, 1 bajt na teksel. */
        for (y = 0; y < LMSZ; y++)
            for (x = 0; x < LMSZ; x++)
                rgba[y * LMSZ + x] = (BYTE)(64 + x + (y >> 1));
        glGenTextures(1, &g_lml8);
        glBindTexture(GL_TEXTURE_2D, g_lml8);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, LMSZ, LMSZ, 0, GL_LUMINANCE,
                     GL_UNSIGNED_BYTE, rgba);
    }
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

/* ---------- wypełnianie ---------- */

#define LAYERS 8

typedef struct FILLCFG {
    int z;                          /* 0 bez Z, 1 przechodzą, 2 odrzucone, 3 test bez zapisu */
    int tex;                        /* 0 brak, 1 tekstura, 2 tekstura i mapa światła, 3 jak 2
                                     * ze stałymi UV mapy, 4 jak 2 z zamienionymi jednostkami,
                                     * 5 ta sama tekstura i UV w obu jednostkach, 6 jak 2
                                     * z NEAREST na mapie, 7 i 8 jak 2 z UV mapy 0..0,5
                                     * i 0..2, 9 jak 2 z mapą L8 */
    GLenum minf, magf;
    float scale;                    /* teksele na piksel */
    int blend;                      /* 1: ONE/ONE, 2: alfa, 3: alfa/ONE */
    int kill;                       /* 1: alfa 0 i test alfa, 2: test Z LESS (równe odrzucone) */
} FILLCFG;

static FILLCFG g_fc;
static int g_onetex;                /* opcja o: w p tylko testy z jedną teksturą */

static int f_fill(void)
{
    float sw = (float)g_w / TEXSZ * g_fc.scale, sh = (float)g_h / TEXSZ * g_fc.scale;
    /* Rogi czworokąta: UV tekstury bazowej (bs, bt) i mapy światła (ls, lt). */
    const float bs[4] = { 0, sw, sw, 0 }, bt[4] = { 0, 0, sh, sh };
    const float ls[4] = { 0, 1, 1, 0 }, lt[4] = { 0, 0, 1, 1 };
    int two = g_fc.tex >= 2, swap = g_fc.tex == 4;
    int lmap = two && g_fc.tex != 4 && g_fc.tex != 5;
    float lsc = g_fc.tex == 7 ? 0.5f : g_fc.tex == 8 ? 2.0f : 1.0f;
    GLint lf = g_fc.tex == 6 ? GL_NEAREST : GL_LINEAR;
    int i, k;

    if (two && !p_active)
        return 1;
    glDepthMask(g_fc.z == 3 ? GL_FALSE : GL_TRUE);
    glDepthFunc(g_fc.kill == 2 ? GL_LESS : GL_LEQUAL);
    if (g_fc.kill == 1) {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER, 0.0f);
    }
    if (g_fc.blend) {
        glEnable(GL_BLEND);
        glBlendFunc(g_fc.blend == 1 ? GL_ONE : GL_SRC_ALPHA,
                    g_fc.blend == 2 ? GL_ONE_MINUS_SRC_ALPHA : GL_ONE);
    }
    if (g_fc.tex) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, swap ? g_lm : g_fc.blend >= 2 ? g_rgba : g_tex);
        if (!swap) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, g_fc.minf);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, g_fc.magf);
        }
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, g_fc.kill == 1 ? GL_MODULATE : GL_REPLACE);
    }
    if (two) {
        p_active(GL_TEXTURE1_ARB);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, !lmap ? g_tex : g_fc.tex == 9 ? g_lml8 : g_lm);
        if (lmap) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, lf);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, lf);
        }
        if (swap) {
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, g_fc.minf);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, g_fc.magf);
        }
        glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        p_active(GL_TEXTURE0_ARB);
    }
    glBegin(GL_QUADS);
    for (i = 0; i < LAYERS; i++) {
        /* Wysyłamy -z, więc glOrtho(-1, 1) daje głębokość (1+z)/2.
         * 1: coraz bliżej, 2: przechodzi tylko pierwsza warstwa.
         * Bez zapisu Z porównujemy z 1 po Clear, także w próbie LESS. */
        float z = g_fc.kill == 2 ? 1.0f : g_fc.z == 3 ? 0.0f
                  : g_fc.z == 2 ? -0.8f + 0.1f * (float)i : 0.8f - 0.1f * (float)i;
        float c = 0.3f + 0.08f * (float)i;
        glColor4f(c, 1.0f - c, 0.5f, g_fc.kill == 1 ? 0.0f : 1.0f);
        for (k = 0; k < 4; k++) {
            switch (g_fc.tex) {
            case 0: case 1: break;
            case 3: p_mtc(GL_TEXTURE1_ARB, 0.5f, 0.5f); break;
            case 4: case 5: p_mtc(GL_TEXTURE1_ARB, bs[k], bt[k]); break;
            default: p_mtc(GL_TEXTURE1_ARB, ls[k] * lsc, lt[k] * lsc); break;
            }
            if (swap)
                glTexCoord2f(ls[k], lt[k]);
            else
                glTexCoord2f(bs[k], bt[k]);
            glVertex3f(k == 1 || k == 2 ? (float)g_w : 0, k >= 2 ? (float)g_h : 0, -z);
        }
    }
    glEnd();
    if (two) {
        p_active(GL_TEXTURE1_ARB);
        glDisable(GL_TEXTURE_2D);
        p_active(GL_TEXTURE0_ARB);
    }
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glDisable(GL_ALPHA_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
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

/* ---------- wybór poziomu mipmapy (opcja m) ---------- */

static const BYTE mip_rgb[9][3] = {
    { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 0 }, { 255, 0, 255 },
    { 0, 255, 255 }, { 255, 255, 255 }, { 128, 128, 128 }, { 255, 128, 0 },
};

static int mip_level_of(const BYTE *c)
{
    int i, best = -1;
    DWORD bd = 0xFFFFFFFFu;
    for (i = 0; i < 9; i++) {
        int dr = c[0] - mip_rgb[i][0], dg = c[1] - mip_rgb[i][1], db = c[2] - mip_rgb[i][2];
        DWORD d = (DWORD)(dr * dr + dg * dg + db * db);
        if (d < bd)
            bd = d, best = i;
    }
    return bd < 3000 ? best : -1;
}

/* Poziom według GL dla *_MIPMAP_NEAREST: round(lambda), połówki w dół; 1000*rho na wejściu. */
static int mip_expect(DWORD rho1000)
{
    int l = 0;
    /* lambda > l + 0.5  <=>  rho > 2^(l + 0.5) */
    static const DWORD th[8] = { 1414, 2828, 5657, 11314, 22627, 45255, 90510, 181019 };
    while (l < 8 && rho1000 > th[l])
        l++;
    return l;
}

static void mip_texture(void)
{
    int level = 0, size = TEXSZ, i;
    glGenTextures(1, &g_tex);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    for (; size >= 1; size /= 2, level++) {
        for (i = 0; i < size * size; i++) {
            g_texels[i * 3] = mip_rgb[level][0];
            g_texels[i * 3 + 1] = mip_rgb[level][1];
            g_texels[i * 3 + 2] = mip_rgb[level][2];
        }
        glTexImage2D(GL_TEXTURE_2D, level, GL_RGB, size, size, 0, GL_RGB, GL_UNSIGNED_BYTE, g_texels);
    }
}

/* Ta sama współrzędna dla obu jednostek (opcja y: poziomy na jednostce 1). */
static void mip_tc(float s, float t)
{
    glTexCoord2f(s, t);
    if (g_mipunit1)
        p_mtc(GL_TEXTURE1_ARB, s, t);
}

static void mip_quad(float x, float y, float w, float h)
{
    glBegin(GL_QUADS);
    mip_tc(0, 0); glVertex2f(x, y);
    mip_tc(1, 0); glVertex2f(x + w, y);
    mip_tc(1, 1); glVertex2f(x + w, y + h);
    mip_tc(0, 1); glVertex2f(x, y + h);
    glEnd();
}

/* ---------- l: światło dynamiczne (sqclip) ---------- */

/* Tekstura 16×16 jak światło dynamiczne: jasna plama, czarny brzeg, GL_CLAMP. */
static GLuint dl_texture(void)
{
    static BYTE d[16 * 16 * 3];
    GLuint t;
    int x, y;

    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            float dx = x - 7.5f, dy = y - 7.5f, r2 = dx * dx + dy * dy;
            int b = r2 < 1 ? 255 : (int)(3600.0f / r2);
            if (b > 255) b = 255;
            if (b < 70) b = 0;
            d[(y * 16 + x) * 3 + 0] = (BYTE)b;
            d[(y * 16 + x) * 3 + 1] = (BYTE)(b * 3 / 4);
            d[(y * 16 + x) * 3 + 2] = (BYTE)(b / 2);
        }
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, 16, 16, 0, GL_RGB, GL_UNSIGNED_BYTE, d);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    return t;
}

/* Podłoga 20×20 jednostek pod kamerą w siatce n×n; światło w (lx, lz) o promieniu r:
 * s, t = 0,5 + (x - lx, z - lz) / 2r, kolor wierzchołków z gradientem. */
static void dl_floor(int n, int light, float lx, float lz, float r)
{
    int i, j, k;

    for (i = 0; i < n; i++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (j = 0; j <= n; j++)
            for (k = 1; k >= 0; k--) {
                float x = -10 + 20.0f * j / n, z = -1 - 20.0f * (i + k) / n;
                if (light) {
                    glColor4ub((BYTE)(255 - 8 * j), (BYTE)(128 + 6 * (i + k)), 200, (BYTE)(255 - 10 * j));
                    glTexCoord2f(0.5f + (x - lx) / (2 * r), 0.5f + (z - lz) / (2 * r));
                } else {
                    glColor4ub(255, 255, 255, 255);
                    glTexCoord2f(x * 0.25f, z * 0.25f);
                }
                glVertex3f(x, -1.5f, z);
            }
        glEnd();
    }
}

static void dl_scene(GLuint lt, GLenum src, int lights)
{
    static const float L[][3] = {
        { 0, -4, 3 }, { -4, -2.5f, 1.5f }, { 5, -9, 4 }, { -2, -14, 6 }, { 3, -3, 1 },
    };
    int i;

    set_3d();
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    dl_floor(8, 0, 0, 0, 1);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_EQUAL);
    glEnable(GL_BLEND);
    glBlendFunc(src, GL_ONE);
    glBindTexture(GL_TEXTURE_2D, lt);
    for (i = 0; i < lights; i++)
        dl_floor(8, 1, L[i % 5][0], L[i % 5][1], L[i % 5][2]);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

static int run_dlight(void)
{
    static const GLenum src[3] = { GL_DST_COLOR, GL_ONE, GL_SRC_ALPHA };
    GLuint lt = dl_texture();
    int m, f;

    glClearColor(0, 0, 0, 1);
    for (m = 0; m < 3; m++) {
        unsigned long long t0;
        DWORD tu;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        dl_scene(lt, src[m], 5);
        glFinish();
        SwapBuffers(g_dc);
        pump();
        shot(210 + m);
        glFinish();
        t0 = now();
        for (f = 0; f < 30; f++) {
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            dl_scene(lt, src[m], 25);
            SwapBuffers(g_dc);
            pump();
        }
        glFinish();
        tu = us(now() - t0);
        out("dlight %d (src %04x): %lu us na klatke (25 swiatel)\r\n", m, src[m], tu / 30);
    }
    return 0;
}

/* ---------- funkcje z ICD Tridenta (opcja x) ---------- */

static void ft_quad(float x0, float y0, float x1, float y1, DWORD c0, DWORD c1)
{
    glBegin(GL_QUADS);
    glColor4ubv((const GLubyte *)&c0); glVertex2f(x0, y0);
    glColor4ubv((const GLubyte *)&c1); glVertex2f(x1, y0);
    glColor4ubv((const GLubyte *)&c1); glVertex2f(x1, y1);
    glColor4ubv((const GLubyte *)&c0); glVertex2f(x0, y1);
    glEnd();
}

static void ft_star(float cx, float cy, float r, int n, float off)
{
    int i;
    glBegin(GL_LINES);
    for (i = 0; i < n; i++) {
        /* kąty bez trygonometrii z CRT: punkty na obwodzie kwadratu */
        float t = (float)i / n * 8.0f, x, y;
        if (t < 2) { x = -1 + t; y = -1; }
        else if (t < 4) { x = 1; y = -1 + (t - 2); }
        else if (t < 6) { x = 1 - (t - 4); y = 1; }
        else { x = -1; y = 1 - (t - 6); }
        glColor3ub(255, (BYTE)(i * 255 / n), 0);
        glVertex2f(cx + off, cy + off);
        glColor3ub(0, 128, (BYTE)(255 - i * 255 / n));
        glVertex2f(cx + x * r + off, cy + y * r + off);
    }
    glEnd();
}

static void ft_frame(int num)
{
    glFinish();
    SwapBuffers(g_dc);
    pump();
    shot(num);
}

static void ft_scissor(void)
{
    int i;
    glClearColor(0.1f, 0.1f, 0.3f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(100, 80, 201, 151);
    for (i = 0; i < 8; i++) {
        glBegin(GL_TRIANGLES);
        glColor3ub((BYTE)(i * 32), 200, (BYTE)(255 - i * 32)); glVertex2f(0, i * 60.0f);
        glColor3ub(255, (BYTE)(i * 32), 0); glVertex2f(640, i * 60.0f + 30);
        glColor3ub(0, 0, 255); glVertex2f(0, i * 60.0f + 60);
        glEnd();
    }
    glScissor(400, 300, 117, 83);
    glClearColor(0.9f, 0.6f, 0.1f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glScissor(420, 100, 150, 120);              /* linie i punkty szersze niż 1 px */
    glLineWidth(5);
    ft_star(495, 220, 90, 24, 0);
    glLineWidth(1);
    glPointSize(9);
    glBegin(GL_POINTS);
    for (i = 0; i < 10; i++) {
        glColor3ub(255, 255, 255);
        glVertex2f(410.0f + i * 18, 210.0f + i * 2);
    }
    glEnd();
    glPointSize(1);
    glScissor(10, 10, 0, 50);                   /* puste: nic */
    ft_quad(0, 0, 640, 480, 0xFF0000FF, 0xFF00FF00);
    glDisable(GL_SCISSOR_TEST);
    ft_frame(220);
}

static void ft_mask(void)
{
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    ft_quad(0, 0, 640, 480, 0xFF204080, 0xFFC08040);
    glColorMask(GL_TRUE, GL_FALSE, GL_FALSE, GL_TRUE);
    ft_quad(20, 20, 200, 200, 0xFFFFFFFF, 0xFFFFFFFF);
    glColorMask(GL_FALSE, GL_TRUE, GL_TRUE, GL_TRUE);
    ft_quad(220, 20, 400, 200, 0xFFFFFFFF, 0xFF000000);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
    ft_quad(420, 20, 600, 200, 0xFFFFFFFF, 0xFFFFFFFF);
    glColorMask(GL_FALSE, GL_FALSE, GL_TRUE, GL_TRUE);
    glEnable(GL_SCISSOR_TEST);
    glScissor(40, 40, 260, 140);
    glClearColor(0.2f, 0.9f, 1.0f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    ft_frame(221);
}

static void ft_lines(void)
{
    int i;
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    ft_star(110, 110, 100, 48, 0);              /* całkowite: krawędzie pikseli */
    ft_star(330, 110, 100, 48, 0.5f);           /* środki pikseli */
    glShadeModel(GL_FLAT);
    glLineWidth(3);
    ft_star(540, 110, 90, 24, 0);
    glShadeModel(GL_SMOOTH);
    glLineWidth(1);
    glBegin(GL_LINE_LOOP);                      /* prostokąty jak w interfejsach 2D */
    glColor3ub(255, 255, 255);
    glVertex2f(20, 240); glVertex2f(300, 240); glVertex2f(300, 300); glVertex2f(20, 300);
    glEnd();
    glBegin(GL_LINE_LOOP);
    glColor3ub(255, 255, 0);
    glVertex2f(30.5f, 250.5f); glVertex2f(290.5f, 250.5f);
    glVertex2f(290.5f, 290.5f); glVertex2f(30.5f, 290.5f);
    glEnd();
    glBegin(GL_LINE_STRIP);
    for (i = 0; i <= 40; i++) {
        glColor3ub((BYTE)(i * 6), 255, (BYTE)(255 - i * 6));
        glVertex2f(20.0f + i * 7, 340.0f + (i & 1) * 25 + (i % 5) * 3);
    }
    glEnd();
    for (i = 1; i <= 8; i++) {
        int k;
        glPointSize((float)i);
        glBegin(GL_POINTS);
        for (k = 0; k < 6; k++) {
            glColor3ub((BYTE)(i * 30), (BYTE)(k * 40), 255);
            glVertex2f(340.0f + i * 32 + (k & 1) * 0.5f, 250.0f + k * 24 + (k & 2) * 0.25f);
        }
        glEnd();
    }
    glPointSize(1);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glLineWidth(2);
    glBegin(GL_LINES);                          /* teksturowane */
    for (i = 0; i < 20; i++) {
        glColor3ub(255, 255, 255);
        glTexCoord2f(0, i / 20.0f); glVertex2f(340, 420.0f + i * 2.5f);
        glTexCoord2f(1, i / 20.0f); glVertex2f(630, 400.0f + i * 3.5f);
    }
    glEnd();
    glLineWidth(1);
    glDisable(GL_TEXTURE_2D);
    ft_frame(222);
}

static void ft_polymode(void)
{
    int i;
    glClearColor(0.05f, 0.05f, 0.05f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glFrontFace(GL_CW);                         /* y w dół: zgodnie z ruchem wskazówek = przód */
    glPolygonMode(GL_FRONT, GL_LINE);
    glPolygonMode(GL_BACK, GL_POINT);
    glPointSize(3);
    glBegin(GL_TRIANGLE_STRIP);
    for (i = 0; i <= 10; i++) {
        glColor3ub(255, (BYTE)(i * 25), 0);
        glVertex2f(20.0f + i * 28, 40);
        glColor3ub(0, (BYTE)(i * 25), 255);
        glVertex2f(20.0f + i * 28, 120);
    }
    glEnd();
    glBegin(GL_QUADS);
    glColor3ub(255, 255, 255);
    glVertex2f(340, 40); glVertex2f(620, 40); glVertex2f(620, 200); glVertex2f(340, 200);
    glColor3ub(0, 255, 0);
    glVertex2f(360, 60); glVertex2f(360, 180); glVertex2f(600, 180); glVertex2f(600, 60);
    glEnd();
    glBegin(GL_POLYGON);                        /* pięciokąt: krawędzie wewnętrzne ukryte */
    glColor3ub(255, 0, 255);
    glVertex2f(160, 160); glVertex2f(280, 230); glVertex2f(240, 380);
    glVertex2f(80, 380); glVertex2f(40, 230);
    glEnd();
    glShadeModel(GL_FLAT);
    glBegin(GL_TRIANGLE_FAN);
    glColor3ub(255, 255, 0); glVertex2f(480, 340);
    for (i = 0; i <= 8; i++) {
        glColor3ub((BYTE)(i * 30), 128, (BYTE)(255 - i * 30));
        glVertex2f(480.0f + (i < 4 ? -120 + i * 60 : 120), 240.0f + (i < 4 ? 0 : (i - 4) * 50));
    }
    glEnd();
    glShadeModel(GL_SMOOTH);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glPointSize(1);
    ft_frame(223);
}

static void ft_fog(void)
{
    static const GLenum mode[3] = { GL_LINEAR, GL_EXP, GL_EXP2 };
    static const float fc[4] = { 0.6f, 0.7f, 0.8f, 1 };
    static const float lpos[4] = { 0.5f, 1, 1, 0 }, spec[4] = { 1, 1, 1, 1 };
    int m, i, k;

    glClearColor(0.6f, 0.7f, 0.8f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    set_3d();
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glEnable(GL_FOG);
    glFogfv(GL_FOG_COLOR, fc);
    glFogf(GL_FOG_START, 1);
    glFogf(GL_FOG_END, 30);
    glFogf(GL_FOG_DENSITY, 0.12f);
    for (m = 0; m < 3; m++) {                   /* trzy pasy podłogi, każdy w innym trybie */
        float x0 = -6 + m * 4;
        glFogi(GL_FOG_MODE, mode[m]);
        glBegin(GL_QUADS);
        for (k = 0; k < 15; k++) {
            float z0 = -1 - k * 2.0f, z1 = z0 - 2;
            glColor3ub(255, 255, 255);
            glTexCoord2f(0, (float)k); glVertex3f(x0, -1, z0);
            glTexCoord2f(2, (float)k); glVertex3f(x0 + 3.8f, -1, z0);
            glTexCoord2f(2, k + 1.0f); glVertex3f(x0 + 3.8f, -1, z1);
            glTexCoord2f(0, k + 1.0f); glVertex3f(x0, -1, z1);
        }
        glEnd();
    }
    /* kolor zwierciadlany (GL 1.2 SEPARATE_SPECULAR_COLOR) z mgłą liniową */
    glFogi(GL_FOG_MODE, GL_LINEAR);
    glEnable(GL_LIGHTING);
    glEnable(GL_LIGHT0);
    glLightfv(GL_LIGHT0, GL_POSITION, lpos);
    glLightfv(GL_LIGHT0, GL_SPECULAR, spec);
    glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, spec);
    glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, 16);
    glLightModeli(0x81F8 /* GL_LIGHT_MODEL_COLOR_CONTROL */, 0x81FA /* SEPARATE_SPECULAR */);
    for (k = 0; k < 12; k++) {
        glBegin(GL_TRIANGLE_STRIP);
        for (i = 0; i <= 12; i++) {
            float x = -3 + i * 0.5f, y = 0.2f + k * 0.15f, z = -3 - k * 0.6f;
            float nx = (i - 6) / 6.0f, ny = (k - 6) / 6.0f;
            glNormal3f(nx, ny, 1);
            glTexCoord2f(i / 6.0f, k / 6.0f);
            glVertex3f(x, y, z);
            glNormal3f(nx, (k - 5) / 6.0f, 1);
            glTexCoord2f(i / 6.0f, (k + 1) / 6.0f);
            glVertex3f(x, y + 0.15f, z - 0.6f);
        }
        glEnd();
    }
    glLightModeli(0x81F8, 0x81F9 /* SINGLE_COLOR */);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_DEPTH_TEST);
    set_2d();
    ft_frame(224);
}

static void ft_stencil(void)
{
    int i;
    glClearColor(0, 0, 0, 1);
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glBegin(GL_TRIANGLE_FAN);                   /* ośmiokąt: szablon = 1 */
    glVertex2f(160, 160);
    glVertex2f(60, 120); glVertex2f(120, 60); glVertex2f(200, 60); glVertex2f(260, 120);
    glVertex2f(260, 200); glVertex2f(200, 260); glVertex2f(120, 260); glVertex2f(60, 200);
    glVertex2f(60, 120);
    glEnd();
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilFunc(GL_EQUAL, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    ft_quad(0, 0, 320, 300, 0xFF2080FF, 0xFFFF8020);
    glStencilFunc(GL_ALWAYS, 0, 0xFF);          /* INCR: nakładające się prostokąty */
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    for (i = 0; i < 4; i++)
        ft_quad(340.0f + i * 50, 40.0f + i * 30, 500.0f + i * 30, 200.0f + i * 20,
                0xFF404040, 0xFF404040);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    for (i = 1; i <= 4; i++) {
        glStencilFunc(GL_EQUAL, i, 0xFF);
        ft_quad(330, 30, 640, 300, 0xFF000000 | (DWORD)(i * 60) | (DWORD)(255 - i * 60) << 8,
                0xFF000000 | (DWORD)(i * 60) << 16);
    }
    /* Clear szablonu z nożyczkami, potem NOTEQUAL 0 */
    glEnable(GL_SCISSOR_TEST);
    glScissor(380, 200, 120, 100);
    glClearStencil(3);
    glClear(GL_STENCIL_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glStencilFunc(GL_EQUAL, 3, 0xFF);
    ft_quad(330, 160, 640, 300, 0xFFFFFFFF, 0xFF00FFFF);
    glDisable(GL_STENCIL_TEST);
    ft_frame(225);
}

static void ft_depth(void)
{
    glClearColor(0, 0, 0, 1);
    glClearDepth(0.5);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glClearDepth(1.0);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    /* glOrtho(..., -1, 1): z okna = (1 - z) / 2 */
    glBegin(GL_QUADS);                          /* z = -0,2, okno 0,6: odrzucony */
    glColor3ub(255, 0, 0);
    glVertex3f(20, 20, -0.2f); glVertex3f(300, 20, -0.2f);
    glVertex3f(300, 460, -0.2f); glVertex3f(20, 460, -0.2f);
    glEnd();
    glBegin(GL_QUADS);                          /* okno 0,4: przechodzi */
    glColor3ub(0, 255, 0);
    glVertex3f(340, 20, 0.2f); glVertex3f(620, 20, 0.2f);
    glVertex3f(620, 460, 0.2f); glVertex3f(340, 460, 0.2f);
    glEnd();
    glBegin(GL_TRIANGLES);                      /* przechodzi częściowo: z od 0,3 do 0,7 */
    glColor3ub(255, 255, 0);
    glVertex3f(0, 240, 0.4f); glVertex3f(640, 200, -0.4f); glVertex3f(640, 280, -0.4f);
    glEnd();
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_DEPTH_TEST);
    ft_frame(226);
}

/* 227: punkty wygładzone i z tłumieniem. Górna połowa w rzucie 2D: wygładzone o stałym
 * rozmiarze 1..12 (z mieszaniem i bez), z ułamkowym położeniem. Dolna w perspektywie: cząstki
 * jak w Quake 2 (rozmiar 40, min 2, max 40, tłumienie 0,01 + 0,01 d^2, wygładzanie, mieszanie
 * SRC_ALPHA, bez zapisu Z, bez tekstury), w odległości 2..400, i ten sam zestaw bez wygładzania. */
#ifndef GL_POINT_SIZE_MIN_EXT
#define GL_POINT_SIZE_MIN_EXT       0x8126
#define GL_POINT_SIZE_MAX_EXT       0x8127
#define GL_DISTANCE_ATTENUATION_EXT 0x8129
#endif
static void ft_points(void)
{
    typedef void (APIENTRY *PFN_PPF)(GLenum, GLfloat);
    typedef void (APIENTRY *PFN_PPFV)(GLenum, const GLfloat *);
    PFN_PPF ppf = (PFN_PPF)(void (*)(void))wglGetProcAddress("glPointParameterfEXT");
    PFN_PPFV ppfv = (PFN_PPFV)(void (*)(void))wglGetProcAddress("glPointParameterfvEXT");
    static const GLfloat att[3] = { 0.01f, 0.0f, 0.01f }, one[3] = { 1, 0, 0 };
    int i, k, pass;

    glClearColor(0.15f, 0.15f, 0.2f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POINT_SMOOTH);
    for (pass = 0; pass < 2; pass++) {
        if (pass) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        for (i = 1; i <= 12; i++) {
            glPointSize((float)i);
            glBegin(GL_POINTS);
            for (k = 0; k < 4; k++) {
                glColor4ub(255, (BYTE)(i * 20), (BYTE)(k * 60), (BYTE)(255 - k * 50));
                glVertex2f(20.0f + i * 25 + pass * 320 + (k & 1) * 0.3f,
                           30.0f + k * 40 + (k & 2) * 0.2f);
            }
            glEnd();
        }
        glDisable(GL_BLEND);
    }
    if (ppf && ppfv) {
        glMatrixMode(GL_PROJECTION);
        glPushMatrix();
        glLoadIdentity();
        glFrustum(-1, 1, -0.75, 0.75, 1, 1000);
        glMatrixMode(GL_MODELVIEW);
        glPushMatrix();
        glLoadIdentity();
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        ppf(GL_POINT_SIZE_MIN_EXT, 2);
        ppf(GL_POINT_SIZE_MAX_EXT, 40);
        ppfv(GL_DISTANCE_ATTENUATION_EXT, att);
        glPointSize(40);
        for (pass = 0; pass < 2; pass++) {
            if (pass)
                glDisable(GL_POINT_SMOOTH);
            glBegin(GL_POINTS);
            for (i = 0; i < 40; i++) {
                float d = 2.0f + i * i * 0.25f;            /* 2..392 */
                glColor4ub((BYTE)(255 - i * 5), (BYTE)(i * 6), 64, (BYTE)(255 - i * 3));
                glVertex3f((-0.9f + i * 0.045f) * d, (pass ? -0.55f : -0.2f) * d, -d);
            }
            glEnd();
        }
        ppfv(GL_DISTANCE_ATTENUATION_EXT, one);
        ppf(GL_POINT_SIZE_MIN_EXT, 0);
        ppf(GL_POINT_SIZE_MAX_EXT, 64);
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glPopMatrix();
        glMatrixMode(GL_PROJECTION);
        glPopMatrix();
        glMatrixMode(GL_MODELVIEW);
    }
    glDisable(GL_POINT_SMOOTH);
    glPointSize(1);
    ft_frame(227);
}

/* 228: tekstura 64x64 zmieniana prostokątami 16x16 między rysowaniami w jednej klatce, jak
 * mapy świateł Quake 2 przy światłach dynamicznych. Czworokąt k pokazuje całą teksturę po
 * k + 1 zmianach (schodki); układ musi rysować go ze stanem tekstury z chwili rysowania.
 * Wiersze: RGB (565 w karcie), RGBA (4444), RGB na drugiej jednostce z teksturą bazową. */
static void ft_subimage(void)
{
    static GLubyte img[64 * 64 * 4], blk[16 * 16 * 4];
    GLuint tex[3];
    int row, k, i;

    glClearColor(0.1f, 0.1f, 0.1f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glGenTextures(3, tex);
    for (i = 0; i < 64 * 64; i++) {
        img[4 * i] = (GLubyte)(i & 63) * 4;
        img[4 * i + 1] = (GLubyte)(i >> 6) * 4;
        img[4 * i + 2] = 64;
        img[4 * i + 3] = 255;
    }
    for (row = 0; row < 3; row++) {
        glBindTexture(GL_TEXTURE_2D, tex[row]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, row == 1 ? GL_RGBA : GL_RGB, 64, 64, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, img);
    }
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    for (row = 0; row < 3; row++) {
        int multi = row == 2 && p_active && p_mtc;
        if (row == 2 && !multi)
            break;
        if (multi) {
            glBindTexture(GL_TEXTURE_2D, g_tex);            /* baza na jednostce 0 */
            p_active(GL_TEXTURE1_ARB);
            glEnable(GL_TEXTURE_2D);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        }
        glBindTexture(GL_TEXTURE_2D, tex[row]);
        for (k = 0; k < 8; k++) {
            float x = 10.0f + k * 78, y = 20.0f + row * 150;
            for (i = 0; i < 16 * 16; i++) {
                blk[4 * i] = (GLubyte)(k & 1 ? 255 : 40 + k * 25);
                blk[4 * i + 1] = (GLubyte)(k & 2 ? 230 : 30);
                blk[4 * i + 2] = (GLubyte)(k & 4 ? 255 : 20 + (i & 15) * 8);
                blk[4 * i + 3] = (GLubyte)(row == 1 ? 60 + k * 24 : 255);
            }
            /* Prostokąty po przekątnej i obok: suma zmian w kilku miejscach tekstury. */
            glTexSubImage2D(GL_TEXTURE_2D, 0, (k & 3) * 16, (k >> 1) * 8 + (k & 1) * 4, 16, 16,
                            GL_RGBA, GL_UNSIGNED_BYTE, blk);
            glTexSubImage2D(GL_TEXTURE_2D, 0, (k * 7) & 63, 60 - k * 4, 3, 4, GL_RGBA,
                            GL_UNSIGNED_BYTE, blk);
            glBegin(GL_QUADS);
            glColor3ub(255, 255, 255);
            if (multi) {
                glTexCoord2f(0, 0); p_mtc(GL_TEXTURE1_ARB, 0, 0); glVertex2f(x, y);
                glTexCoord2f(1, 0); p_mtc(GL_TEXTURE1_ARB, 1, 0); glVertex2f(x + 72, y);
                glTexCoord2f(1, 1); p_mtc(GL_TEXTURE1_ARB, 1, 1); glVertex2f(x + 72, y + 128);
                glTexCoord2f(0, 1); p_mtc(GL_TEXTURE1_ARB, 0, 1); glVertex2f(x, y + 128);
            } else {
                glTexCoord2f(0, 0); glVertex2f(x, y);
                glTexCoord2f(1, 0); glVertex2f(x + 72, y);
                glTexCoord2f(1, 1); glVertex2f(x + 72, y + 128);
                glTexCoord2f(0, 1); glVertex2f(x, y + 128);
            }
            glEnd();
        }
        if (multi) {
            glDisable(GL_TEXTURE_2D);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
            p_active(GL_TEXTURE0_ARB);
        }
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDeleteTextures(3, tex);
    ft_frame(228);
}

static int run_feat(void)
{
    LONGLONG t0;
    DWORD tu;
    int f, i;

    set_2d();
    ft_scissor();
    ft_mask();
    ft_lines();
    ft_polymode();
    ft_fog();
    if (g_stencil)
        ft_stencil();
    ft_depth();
    ft_points();
    ft_subimage();
    CHECK(20, glGetError() == GL_NO_ERROR);
    glFinish();
    t0 = now();
    for (f = 0; f < 10; f++) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glBegin(GL_LINES);
        for (i = 0; i < 20000; i++) {
            glColor3ub((BYTE)i, (BYTE)(i >> 3), 200);
            glVertex2f((float)(i % 600) + 20, (float)(i % 460));
            glVertex2f((float)(i % 600) + 20 + (i & 31), (float)(i % 460) + 10);
        }
        glEnd();
        SwapBuffers(g_dc);
        pump();
    }
    glFinish();
    tu = us(now() - t0);
    out("linie: %lu us na klatke (20000 linii), %lu ns na linie\r\n", tu / 10, tu / 200);
    t0 = now();
    for (f = 0; f < 10; f++) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glBegin(GL_POINTS);
        for (i = 0; i < 20000; i++) {
            glColor3ub((BYTE)i, 255, (BYTE)(i >> 3));
            glVertex2f((float)(i % 620) + 10, (float)((i * 7) % 460) + 10);
        }
        glEnd();
        SwapBuffers(g_dc);
        pump();
    }
    glFinish();
    tu = us(now() - t0);
    out("punkty: %lu us na klatke (20000 punktow), %lu ns na punkt\r\n", tu / 10, tu / 200);
    return 0;
}

/* ---------- GL_COMBINE, ramka tekstury, palety (opcja c) ---------- */

#define C_COMBINE           0x8570
#define C_COMBINE_RGB       0x8571
#define C_COMBINE_ALPHA     0x8572
#define C_RGB_SCALE         0x8573
#define C_ADD_SIGNED        0x8574
#define C_INTERPOLATE       0x8575
#define C_CONSTANT          0x8576
#define C_PRIMARY_COLOR     0x8577
#define C_PREVIOUS          0x8578
#define C_SOURCE0_RGB       0x8580
#define C_SOURCE0_ALPHA     0x8588
#define C_OPERAND0_RGB      0x8590
#define C_OPERAND0_ALPHA    0x8598
#define C_SUBTRACT          0x84E7
#define C_DOT3_RGB          0x86AE
#define C_CLAMP_TO_BORDER   0x812D
#define C_COLOR_INDEX8      0x80E5
#define C_SHARED_PALETTE    0x81FB
typedef void (APIENTRY *PFN_COLORTABLE)(GLenum, GLenum, GLsizei, GLenum, GLenum, const GLvoid *);
static GLuint g_ct, g_c2;

static void cb_tex(void)
{
    static BYTE a[64 * 64 * 4], b[32 * 32 * 3];
    int x, y;

    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            BYTE *p = &a[(y * 64 + x) * 4];
            p[0] = (BYTE)(x * 4); p[1] = (BYTE)(y * 4); p[2] = 128; p[3] = (BYTE)((x + y) * 2);
        }
    for (y = 0; y < 32; y++)
        for (x = 0; x < 32; x++) {
            BYTE *p = &b[(y * 32 + x) * 3];
            int on = ((x >> 3) ^ (y >> 3)) & 1;
            p[0] = on ? 240 : 30; p[1] = (BYTE)(y * 8); p[2] = on ? 60 : 200;
        }
    glGenTextures(1, &g_ct);
    glBindTexture(GL_TEXTURE_2D, g_ct);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, a);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glGenTextures(1, &g_c2);
    glBindTexture(GL_TEXTURE_2D, g_c2);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, 32, 32, 0, GL_RGB, GL_UNSIGNED_BYTE, b);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}

/* Czworokąt z teksturą (s, t od s0 do s1) i kolorem wierzchołków c0 (lewo), c1 (prawo). */
static void cb_quad(float x0, float y0, float x1, float y1, float s0, float s1, DWORD c0, DWORD c1)
{
    glBegin(GL_QUADS);
    glColor4ubv((const GLubyte *)&c0); glTexCoord2f(s0, s0); if (p_mtc) p_mtc(GL_TEXTURE1_ARB, s0, s0);
    glVertex2f(x0, y0);
    glColor4ubv((const GLubyte *)&c1); glTexCoord2f(s1, s0); if (p_mtc) p_mtc(GL_TEXTURE1_ARB, s1 * 2, s0 * 2);
    glVertex2f(x1, y0);
    glColor4ubv((const GLubyte *)&c1); glTexCoord2f(s1, s1); if (p_mtc) p_mtc(GL_TEXTURE1_ARB, s1 * 2, s1 * 2);
    glVertex2f(x1, y1);
    glColor4ubv((const GLubyte *)&c0); glTexCoord2f(s0, s1); if (p_mtc) p_mtc(GL_TEXTURE1_ARB, s0 * 2, s1 * 2);
    glVertex2f(x0, y1);
    glEnd();
}

static void cb_background(void)
{
    int i;
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
    glClearColor(0.2f, 0.2f, 0.2f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    for (i = 0; i < 16; i++)
        ft_quad(i * 40.0f, 0, i * 40.0f + 20, 480, 0xFF0000FFu ^ (DWORD)(i * 0x101010), 0xFFFF8000u);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

/* Jedna jednostka w trybie GL_COMBINE: tryb, źródła i operandy koloru (3) i alfy (2). */
static void cb_env(GLenum mrgb, const GLenum *srgb, const GLenum *orgb, int scale,
                   GLenum ma, const GLenum *sa, const GLenum *oa)
{
    int i;
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, C_COMBINE);
    glTexEnvi(GL_TEXTURE_ENV, C_COMBINE_RGB, mrgb);
    glTexEnvi(GL_TEXTURE_ENV, C_COMBINE_ALPHA, ma);
    glTexEnvf(GL_TEXTURE_ENV, C_RGB_SCALE, (float)scale);
    for (i = 0; i < 3; i++) {
        glTexEnvi(GL_TEXTURE_ENV, C_SOURCE0_RGB + i, srgb[i]);
        glTexEnvi(GL_TEXTURE_ENV, C_OPERAND0_RGB + i, orgb[i]);
        glTexEnvi(GL_TEXTURE_ENV, C_SOURCE0_ALPHA + i, sa[i]);
        glTexEnvi(GL_TEXTURE_ENV, C_OPERAND0_ALPHA + i, oa[i]);
    }
}

#define T_ GL_TEXTURE
#define P_ C_PRIMARY_COLOR
#define K_ C_CONSTANT
#define V_ C_PREVIOUS
#define SC GL_SRC_COLOR
#define SA GL_SRC_ALPHA
#define MC GL_ONE_MINUS_SRC_COLOR
#define MA GL_ONE_MINUS_SRC_ALPHA

static void cb_combine(void)
{
    static const struct cbcase {
        GLenum mrgb; GLenum srgb[3], orgb[3]; int scale;
        GLenum ma; GLenum sa[3], oa[3];
        GLenum m1; GLenum s1[3], o1[3];         /* jednostka 1 (m1 == 0: wyłączona) */
    } cs[] = {
        { GL_MODULATE, { T_, P_, K_ }, { SC, SC, SA }, 2, GL_REPLACE, { T_, P_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
        { C_ADD_SIGNED, { T_, P_, K_ }, { SC, SC, SA }, 1, GL_MODULATE, { T_, P_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
        { C_SUBTRACT, { T_, P_, K_ }, { SC, SC, SA }, 1, GL_REPLACE, { P_, P_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
        { C_INTERPOLATE, { T_, P_, K_ }, { SC, SC, SA }, 1, GL_REPLACE, { K_, P_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
        { C_INTERPOLATE, { T_, K_, P_ }, { SC, SC, MA }, 1, C_INTERPOLATE, { T_, P_, K_ }, { SA, SA, MA }, 0, {0}, {0} },
        { GL_REPLACE, { K_, P_, K_ }, { SC, SC, SA }, 1, GL_MODULATE, { T_, K_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
        { GL_MODULATE, { T_, P_, K_ }, { MC, SA, SA }, 1, GL_ADD, { T_, P_, K_ }, { MA, SA, SA }, 0, {0}, {0} },
        { C_ADD_SIGNED, { T_, K_, K_ }, { SC, SC, SA }, 2, GL_REPLACE, { T_, P_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
        { GL_MODULATE, { T_, P_, K_ }, { SC, SC, SA }, 1, GL_MODULATE, { T_, P_, K_ }, { SA, SA, SA },
          C_INTERPOLATE, { V_, T_, V_ }, { SC, SC, SA } },
        { GL_REPLACE, { P_, P_, K_ }, { SC, SC, SA }, 1, GL_REPLACE, { T_, P_, K_ }, { SA, SA, SA },
          GL_ADD, { V_, T_, K_ }, { SC, MC, SA } },
        { C_DOT3_RGB, { T_, P_, K_ }, { SC, SC, SA }, 1, GL_REPLACE, { T_, P_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
        { C_INTERPOLATE, { T_, P_, T_ }, { SC, SC, SC }, 1, GL_REPLACE, { T_, P_, K_ }, { SA, SA, SA }, 0, {0}, {0} },
    };
    static const GLfloat kc[4] = { 0.9f, 0.5f, 0.1f, 0.3f };
    int i;

    cb_background();
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_ct);
    glTexEnvfv(GL_TEXTURE_ENV, GL_TEXTURE_ENV_COLOR, kc);
    for (i = 0; i < (int)(sizeof cs / sizeof cs[0]); i++) {
        const struct cbcase *c = &cs[i];
        float x = 10.0f + (i % 4) * 157.0f, y = 10.0f + (i / 4) * 157.0f;
        if (p_active)
            p_active(GL_TEXTURE0_ARB);
        cb_env(c->mrgb, c->srgb, c->orgb, c->scale, c->ma, c->sa, c->oa);
        if (c->m1 && p_active) {
            p_active(GL_TEXTURE1_ARB);
            glEnable(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, g_c2);
            cb_env(c->m1, c->s1, c->o1, 1, GL_REPLACE, (const GLenum[]){ V_, V_, V_ },
                   (const GLenum[]){ SA, SA, SA });
        }
        cb_quad(x, y, x + 147, y + 147, 0, 1, 0xC00040FFu, 0x40FFC020u);
        if (c->m1 && p_active) {
            glDisable(GL_TEXTURE_2D);
            p_active(GL_TEXTURE0_ARB);
        }
    }
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    ft_frame(230);
}

static void cb_border(void)
{
    static const GLfloat bc[4] = { 1.0f, 0.2f, 0.2f, 0.8f }, bc2[4] = { 0.1f, 0.9f, 0.3f, 1.0f };
    cb_background();
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_ct);
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, bc);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, C_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, C_CLAMP_TO_BORDER);
    cb_quad(10, 10, 210, 210, -0.5f, 1.5f, 0xFFFFFFFFu, 0xFFFFFFFFu);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    cb_quad(220, 10, 420, 210, -0.5f, 1.5f, 0xFFFFFFFFu, 0xFF80FF80u);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    cb_quad(430, 10, 630, 210, -0.5f, 1.5f, 0xFFFFFFFFu, 0xFFFFFFFFu);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, C_CLAMP_TO_BORDER);
    glBindTexture(GL_TEXTURE_2D, g_c2);
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, bc);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, C_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, C_CLAMP_TO_BORDER);
    cb_quad(10, 230, 210, 430, -0.5f, 1.5f, 0xFFFFFFFFu, 0xFFFFFFFFu);
    if (p_active) {
        /* dwie jednostki z ramką tego samego koloru, potem różnych (swrast) */
        glBindTexture(GL_TEXTURE_2D, g_ct);
        p_active(GL_TEXTURE1_ARB);
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, g_c2);
        cb_quad(220, 230, 420, 430, -0.25f, 1.25f, 0xFFFFFFFFu, 0xFFFFFFFFu);
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, bc2);
        cb_quad(430, 230, 630, 430, -0.25f, 1.25f, 0xFFFFFFFFu, 0xFFFFFFFFu);
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, bc);
        glDisable(GL_TEXTURE_2D);
        p_active(GL_TEXTURE0_ARB);
    }
    glBindTexture(GL_TEXTURE_2D, g_ct);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, g_c2);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    ft_frame(231);
}

/* Paleta: n wpisów formatu fmt (składowe GLubyte), wartości z funkcji indeksu. */
static void cb_palette(PFN_COLORTABLE ct, GLenum target, GLenum fmt, int comps, int rev)
{
    static BYTE p[256 * 4];
    int i, k;
    for (i = 0; i < 256; i++) {
        int j = rev ? 255 - i : i;
        BYTE v[4];
        v[0] = (BYTE)j; v[1] = (BYTE)(255 - j); v[2] = (BYTE)((j * 5) & 255);
        v[3] = (BYTE)j;
        if (fmt == GL_RGBA && comps == 4 && rev == 2)
            v[3] = (j & 7) ? 255 : 0;                   /* alfa tylko 0 i 255: 1555 */
        for (k = 0; k < comps; k++)
            p[i * comps + k] = v[k];
    }
    ct(target, fmt, 256, fmt, GL_UNSIGNED_BYTE, p);
}

static void cb_paletted(void)
{
    PFN_COLORTABLE ct = (PFN_COLORTABLE)(void (*)(void))wglGetProcAddress("glColorTableEXT");
    static BYTE idx[64 * 64];
    GLuint tx[5];
    int x, y, i;

    if (!ct) {
        out("glColorTableEXT: brak\r\n");
        return;
    }
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++)
            idx[y * 64 + x] = (BYTE)((x * 4) ^ (y * 2));
    glGenTextures(5, tx);
    for (i = 0; i < 5; i++) {
        glBindTexture(GL_TEXTURE_2D, tx[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, C_COLOR_INDEX8, 64, 64, 0, GL_COLOR_INDEX, GL_UNSIGNED_BYTE, idx);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, i == 1 ? GL_NEAREST : GL_LINEAR);
    }
    glBindTexture(GL_TEXTURE_2D, tx[0]); cb_palette(ct, GL_TEXTURE_2D, GL_RGBA, 4, 2);
    glBindTexture(GL_TEXTURE_2D, tx[1]); cb_palette(ct, GL_TEXTURE_2D, GL_RGB, 3, 0);
    glBindTexture(GL_TEXTURE_2D, tx[2]); cb_palette(ct, GL_TEXTURE_2D, GL_LUMINANCE, 1, 0);
    glBindTexture(GL_TEXTURE_2D, tx[3]); cb_palette(ct, GL_TEXTURE_2D, GL_ALPHA, 1, 0);
    glBindTexture(GL_TEXTURE_2D, tx[4]); cb_palette(ct, GL_TEXTURE_2D, GL_RGBA, 4, 0);
    cb_palette(ct, C_SHARED_PALETTE, GL_RGBA, 4, 1);
    cb_background();
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, tx[0]);                /* alfa 0/255 i test alfa */
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    cb_quad(10, 10, 210, 210, 0, 1, 0xFFFFFFFFu, 0xFFFFFFFFu);
    glDisable(GL_ALPHA_TEST);
    glBindTexture(GL_TEXTURE_2D, tx[1]);                /* RGB */
    cb_quad(220, 10, 420, 210, 0, 2, 0xFFFFFFFFu, 0xFF8080FFu);
    glBindTexture(GL_TEXTURE_2D, tx[2]);                /* L */
    cb_quad(430, 10, 630, 210, 0, 1, 0xFF20C0FFu, 0xFFFFFFFFu);
    glBindTexture(GL_TEXTURE_2D, tx[3]);                /* A */
    cb_quad(10, 230, 210, 430, 0, 1, 0xFF00FFFFu, 0xFFFF00FFu);
    glBindTexture(GL_TEXTURE_2D, tx[4]);                /* RGBA z alfą 0-255 */
    cb_quad(220, 230, 420, 430, 0, 1, 0xFFFFFFFFu, 0xFFFFFFFFu);
    glEnable(C_SHARED_PALETTE);                         /* ta sama tekstura, paleta wspólna */
    cb_quad(430, 230, 630, 330, 0, 1, 0xFFFFFFFFu, 0xFFFFFFFFu);
    glDisable(C_SHARED_PALETTE);
    glBindTexture(GL_TEXTURE_2D, tx[1]);                /* zmiana palety po użyciu */
    cb_palette(ct, GL_TEXTURE_2D, GL_RGB, 3, 1);
    cb_quad(430, 340, 630, 470, 0, 2, 0xFFFFFFFFu, 0xFFFFFFFFu);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    ft_frame(232);
    glDeleteTextures(5, tx);
}

static int run_comb(void)
{
    set_2d();
    cb_tex();
    cb_combine();
    cb_border();
    cb_paletted();
    CHECK(21, glGetError() == GL_NO_ERROR);
    return 0;
}

static int run_mip(void)
{
    static const WORD sz[][2] = {
        { 256, 256 }, { 213, 213 }, { 186, 186 }, { 179, 179 }, { 176, 176 }, { 170, 170 },
        { 150, 150 }, { 128, 128 }, { 110, 110 }, { 102, 102 }, { 93, 93 }, { 88, 88 },
        { 85, 85 }, { 73, 73 }, { 64, 64 }, { 46, 46 }, { 32, 32 },
        { 256, 128 }, { 256, 64 }, { 128, 256 }, { 64, 256 }, { 256, 32 }, { 128, 32 },
        { 213, 64 }, { 176, 88 },
    };
    static const GLenum minf[2] = { GL_NEAREST_MIPMAP_NEAREST, GL_LINEAR_MIPMAP_NEAREST };
    static const GLenum magf[2] = { GL_NEAREST, GL_LINEAR };
    /* Opcja y: biała tekstura na jednostce 0 zajmuje 1, 2 albo 4 gniazda przed jednostką 1. */
    static const int wsz[3] = { 1, 2, 8 };
    BYTE c[3];
    GLuint white = 0;
    int f, i, pass, npass = g_mipunit1 ? 3 : 1;

    if (g_mipunit1 && (!p_active || !p_mtc)) {
        out("mip: brak GL_ARB_multitexture\r\n");
        return -1;
    }
    mip_texture();
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0, 0, 0, 1);
    for (pass = 0; pass < npass; pass++) {
        if (g_mipunit1) {
            int size, lev = 0;
            if (white)
                glDeleteTextures(1, &white);
            glGenTextures(1, &white);
            glBindTexture(GL_TEXTURE_2D, white);
            for (size = wsz[pass]; size >= 1; size /= 2, lev++) {
                for (i = 0; i < size * size * 3; i++)
                    g_texels[i] = 255;
                glTexImage2D(GL_TEXTURE_2D, lev, GL_RGB, size, size, 0, GL_RGB, GL_UNSIGNED_BYTE,
                             g_texels);
            }
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glEnable(GL_TEXTURE_2D);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
            p_active(GL_TEXTURE1_ARB);          /* dalej filtry i przesunięcie: jednostka 1 */
            glBindTexture(GL_TEXTURE_2D, g_tex);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
            out("mip: jednostka 1, na jednostce 0 biala %dx%d (%d poziomy)\r\n",
                wsz[pass], wsz[pass], lev);
        } else
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
        if (g_mipbias) {
            glTexEnvf(0x8500 /* GL_TEXTURE_FILTER_CONTROL_EXT */,
                      0x8501 /* GL_TEXTURE_LOD_BIAS_EXT */, 3.0f / 32);
            out("mip: przesuniecie LOD +3/32\r\n");
        }
        glEnable(GL_TEXTURE_2D);
        for (f = 0; f < 2; f++) {
            int bad = 0;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minf[f]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magf[f]);
            out("mip: filtr %s\r\n",
                f ? "LINEAR_MIPMAP_NEAREST/LINEAR" : "NEAREST_MIPMAP_NEAREST/NEAREST");
            set_2d();
            for (i = 0; i < (int)(sizeof sz / sizeof sz[0]); i++) {
                DWORD rx = 256000u / sz[i][0], ry = 256000u / sz[i][1], rho = rx > ry ? rx : ry;
                int got, want = mip_expect(rho);
                glClear(GL_COLOR_BUFFER_BIT);
                mip_quad(100, 100, sz[i][0], sz[i][1]);
                glFinish();
                glReadPixels(100 + sz[i][0] / 2, (GLint)g_h - 100 - sz[i][1] / 2, 1, 1, GL_RGB,
                             GL_UNSIGNED_BYTE, c);
                got = mip_level_of(c);
                if (got != want)
                    bad++;
                out("mip:   %3ux%-3u rho %lu.%03lu poziom %d, GL %d%s (kolor %u %u %u)\r\n",
                    sz[i][0], sz[i][1], rho / 1000, rho % 1000, got, want,
                    got != want ? " ROZNE" : "", c[0], c[1], c[2]);
                SwapBuffers(g_dc);
                pump();
            }
            out("mip:   rozne od GL: %d\r\n", bad);
            /* Płaszczyzna w perspektywie: poziom w kolumnie środkowej, wiersze zmiany poziomu. */
            {
                static BYTE col[480 * 3];
                int y, last = -2;
                glMatrixMode(GL_PROJECTION);
                glLoadIdentity();
                glFrustum(-1, 1, -0.75, 0.75, 1, 1000);
                glMatrixMode(GL_MODELVIEW);
                glLoadIdentity();
                glClear(GL_COLOR_BUFFER_BIT);
                glBegin(GL_QUADS);
                mip_tc(-20, 0);  glVertex3f(-40, -2, -1);
                mip_tc(20, 0);   glVertex3f(40, -2, -1);
                mip_tc(20, 200); glVertex3f(40, -2, -400);
                mip_tc(-20, 200); glVertex3f(-40, -2, -400);
                glEnd();
                glFinish();
                glReadPixels((GLint)g_w / 2, 0, 1, (GLsizei)g_h, GL_RGB, GL_UNSIGNED_BYTE, col);
                out("mip:   perspektywa, kolumna %lu, wiersze od dołu: ", g_w / 2);
                for (y = 0; y < (int)g_h; y++) {
                    int l = mip_level_of(&col[y * 3]);
                    if (l != last) {
                        out(" %d:%d", y, l);
                        last = l;
                    }
                }
                out("\r\n");
                if (g_shots)
                    shot(200 + f + (g_mipunit1 ? 2 + 2 * pass : 0));
                SwapBuffers(g_dc);
                pump();
            }
        }
        glDisable(GL_TEXTURE_2D);
        if (g_mipunit1) {
            p_active(GL_TEXTURE0_ARB);
            glDisable(GL_TEXTURE_2D);
        }
    }
    if (white)
        glDeleteTextures(1, &white);
    return 0;
}

/* ---------- a: bramka W2.0 (nożyczki i test Z przy mieszaniu) ---------- */

enum { GS_FULL, GS_HBAND, GS_VBAND, GS_STRIPS, GS_RECT, GS_VGEOM };

typedef struct GATECFG {
    const char *name;
    int zmode;                      /* 0 bez testu, 1 LEQUAL bez zapisu, 2 ALWAYS, 3 LEQUAL z zapisem */
    int blend;                      /* 1: ONE/ONE, 2: SRC_ALPHA/ONE_MINUS_SRC_ALPHA */
    int shape;                      /* GS_* */
    int pct;                        /* pole w procentach okna */
} GATECFG;

static GATECFG g_gc;

static void gate_quads(float x0, float y0, float x1, float y1)
{
    float u0 = x0 / TEXSZ, u1 = x1 / TEXSZ, v0 = y0 / TEXSZ, v1 = y1 / TEXSZ;
    int i;
    glBegin(GL_QUADS);
    for (i = 0; i < LAYERS; i++) {
        float z = g_gc.zmode == 3 ? 0.8f - 0.1f * (float)i : 0.0f;
        float c = 0.3f + 0.08f * (float)i;
        glColor4f(c, 1.0f - c, 0.5f, 1.0f);
        glTexCoord2f(u0, v0); glVertex3f(x0, y0, -z);
        glTexCoord2f(u1, v0); glVertex3f(x1, y0, -z);
        glTexCoord2f(u1, v1); glVertex3f(x1, y1, -z);
        glTexCoord2f(u0, v1); glVertex3f(x0, y1, -z);
    }
    glEnd();
}

/* Nożyczki w układzie okna z osią y w dół (jak glOrtho testu). */
static void gate_scissor(DWORD x, DWORD y, DWORD w, DWORD h)
{
    glScissor((GLint)x, (GLint)(g_h - y - h), (GLsizei)w, (GLsizei)h);
}

static int f_gate(void)
{
    static const int side[101] = { [100] = 100, [50] = 71, [25] = 50, [10] = 32 };
    float W = (float)g_w, H = (float)g_h;
    DWORD bw = g_w * (DWORD)g_gc.pct / 100, bh = g_h * (DWORD)g_gc.pct / 100;
    int k;

    if (g_gc.zmode) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(g_gc.zmode == 2 ? GL_ALWAYS : GL_LEQUAL);
        glDepthMask(g_gc.zmode == 3 ? GL_TRUE : GL_FALSE);
    } else
        glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(g_gc.blend == 1 ? GL_ONE : GL_SRC_ALPHA, g_gc.blend == 1 ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    switch (g_gc.shape) {
    case GS_FULL:
        gate_quads(0, 0, W, H);
        break;
    case GS_VGEOM:
        gate_quads((W - (float)bw) / 2, 0, (W + (float)bw) / 2, H);
        break;
    case GS_STRIPS:
        glEnable(GL_SCISSOR_TEST);
        for (k = 0; k < 4; k++) {
            gate_scissor(g_w / 4 * (DWORD)k + (g_w / 4 - bw / 4) / 2, 0, bw / 4, g_h);
            gate_quads(0, 0, W, H);
        }
        break;
    default:
        glEnable(GL_SCISSOR_TEST);
        if (g_gc.shape == GS_HBAND)
            gate_scissor(0, (g_h - bh) / 2, g_w, bh);
        else if (g_gc.shape == GS_VBAND)
            gate_scissor((g_w - bw) / 2, 0, bw, g_h);
        else {
            DWORD rw = g_w * (DWORD)side[g_gc.pct] / 100, rh = g_h * (DWORD)side[g_gc.pct] / 100;
            gate_scissor((g_w - rw) / 2, (g_h - rh) / 2, rw, rh);
        }
        gate_quads(0, 0, W, H);
        break;
    }
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    return 0;
}

/* ---------- v: duże sprite'y (alphaclip=2) ---------- */

static DWORD spr_seed;
static float spr_f(float lo, float hi)
{
    spr_seed = spr_seed * 1103515245u + 12345u;
    return lo + (hi - lo) * (float)((spr_seed >> 8) & 0xFFFF) / 65535.0f;
}

static GLuint spr_tex(int mip)
{
    static BYTE t[64 * 64 * 4], h[32 * 32 * 4];
    int x, y, size = 64, level = 0;
    GLuint tex;
    for (y = 0; y < 64; y++)
        for (x = 0; x < 64; x++) {
            BYTE *p = &t[(y * 64 + x) * 4];
            int dx = 2 * x - 63, dy = 2 * y - 63, r2 = dx * dx + dy * dy;
            int a = r2 >= 52 * 52 ? 0 : 255 - r2 * 255 / (52 * 52);
            p[0] = (BYTE)(128 + x * 2);
            p[1] = (BYTE)(255 - y * 3);
            p[2] = (BYTE)(64 + ((x ^ y) & 15) * 8);
            p[3] = (BYTE)a;
        }
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    for (;;) {
        glTexImage2D(GL_TEXTURE_2D, level, GL_RGBA, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, t);
        if (!mip || size == 1)
            break;
        for (y = 0; y < size / 2; y++)
            for (x = 0; x < size / 2; x++) {
                int c;
                for (c = 0; c < 4; c++)
                    h[(y * (size / 2) + x) * 4 + c] = (BYTE)((t[((2 * y) * size + 2 * x) * 4 + c]
                        + t[((2 * y) * size + 2 * x + 1) * 4 + c] + t[((2 * y + 1) * size + 2 * x) * 4 + c]
                        + t[((2 * y + 1) * size + 2 * x + 1) * 4 + c]) / 4);
            }
        size /= 2;
        level++;
        memcpy(t, h, (size_t)size * size * 4);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mip ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    return tex;
}

static void spr_scene(GLuint tex, int tilt, int n)
{
    int i;
    spr_seed = 777u + (DWORD)tilt;
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glColor4f(1, 1, 1, 1);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex3f(-20, -15, -20);
    glTexCoord2f(6, 0); glVertex3f(20, -15, -20);
    glTexCoord2f(6, 4); glVertex3f(20, 15, -20);
    glTexCoord2f(0, 4); glVertex3f(-20, 15, -20);
    glEnd();
    glBindTexture(GL_TEXTURE_2D, tex);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    for (i = 0; i < n; i++) {
        float x = spr_f(-8, 8), y = spr_f(-6, 6), z = spr_f(-18, -5), sz = spr_f(1.5f, 5);
        glPushMatrix();
        glTranslatef(x, y, z);
        glRotatef(spr_f(0, 360), 0, 0, 1);
        if (tilt)
            glRotatef(spr_f(-60, 60), spr_f(0, 1), spr_f(0, 1), 0);
        glColor4f(spr_f(0.5f, 1), spr_f(0.5f, 1), spr_f(0.5f, 1), spr_f(0.6f, 1));
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex3f(-sz, -sz, 0);
        glTexCoord2f(1, 0); glVertex3f(sz, -sz, 0);
        glTexCoord2f(1, 1); glVertex3f(sz, sz, 0);
        glTexCoord2f(0, 1); glVertex3f(-sz, sz, 0);
        glEnd();
        glPopMatrix();
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
}

static int run_sprites(DWORD mult)
{
    GLuint plain = spr_tex(0), mipped = spr_tex(1);
    unsigned long long t0;
    DWORD f, frames = 30 * mult, tu;

    glViewport(0, 0, g_w, g_h);
    glClearColor(0.1f, 0.1f, 0.2f, 1);
    set_3d();
    spr_scene(plain, 0, 40);
    ft_frame(240);
    spr_scene(mipped, 1, 40);
    ft_frame(241);
    spr_scene(plain, 1, 40);
    ft_frame(242);
    /* 243: jak 240 z nożyczkami aplikacji x 100..539, y 60..419 (okno GL), Clear bez nich */
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glScissor(100, 60, 440, 360);
    glEnable(GL_SCISSOR_TEST);
    {
        /* spr_scene czyści bufor: nożyczki obejmują też Clear, poza prostokątem zostaje tło */
        spr_scene(plain, 0, 40);
    }
    glDisable(GL_SCISSOR_TEST);
    ft_frame(243);
    glFinish();
    t0 = now();
    for (f = 0; f < frames; f++) {
        spr_scene(mipped, 1, 60);
        SwapBuffers(g_dc);
        pump();
    }
    glFinish();
    tu = us(now() - t0);
    out("sprites: %lu us na klatke (60 sprite'ow, mipmapy)\r\n", tu / frames);
    return glGetError() ? -1 : 0;
}


/* ---------- n: tło Z=1 (W3.1) ---------- */

static void sky_quad(float x0, float y0, float x1, float y1, float z, float rep)
{
    glBegin(GL_QUADS);
    if (p_mtc) {
        p_mtc(0x84C0, 0, 0); p_mtc(0x84C1, 0, 0); glVertex3f(x0, y0, z);
        p_mtc(0x84C0, rep, 0); p_mtc(0x84C1, 1, 0); glVertex3f(x1, y0, z);
        p_mtc(0x84C0, rep, rep); p_mtc(0x84C1, 1, 1); glVertex3f(x1, y1, z);
        p_mtc(0x84C0, 0, rep); p_mtc(0x84C1, 0, 1); glVertex3f(x0, y1, z);
    } else {
        glTexCoord2f(0, 0); glVertex3f(x0, y0, z);
        glTexCoord2f(rep, 0); glVertex3f(x1, y0, z);
        glTexCoord2f(rep, rep); glVertex3f(x1, y1, z);
        glTexCoord2f(0, rep); glVertex3f(x0, y1, z);
    }
    glEnd();
}

static void sky_units(int two)
{
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    if (p_active) {
        p_active(0x84C1);
        if (two) {
            glEnable(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, g_lm);
            glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
        } else
            glDisable(GL_TEXTURE_2D);
        p_active(0x84C0);
    }
}

/* Niebo: siatka 4×3 czworokątów na cały ekran albo jego część (rząd od y0 do y1). */
static void sky_part(int y0, int y1)
{
    int i, j;
    glDepthRange(1, 1);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    sky_units(1);
    glColor4f(0.8f, 0.9f, 1.0f, 1);
    for (j = y0; j < y1; j++)
        for (i = 0; i < 4; i++)
            sky_quad(i * g_w / 4.0f, j * g_h / 3.0f, (i + 1) * g_w / 4.0f, (j + 1) * g_h / 3.0f,
                     0.5f, 2);
    glDepthRange(0, 1);
}

/* Świat: nachodzące prostokąty na różnych głębokościach, część pochylona w Z. */
static void sky_world(int first, int n, int flat)
{
    int i;
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    sky_units(1);
    if (flat)
        glShadeModel(GL_FLAT);
    for (i = first; i < first + n; i++) {
        float x = (float)((i * 97) % (g_w - 200)), y = (float)((i * 61) % (g_h - 150));
        float z = -0.9f + 0.15f * (float)(i % 11);
        float w = 140.0f + (float)((i * 37) % 160), h = 90.0f + (float)((i * 23) % 120);
        glBegin(GL_QUADS);
        glColor3ub((BYTE)(80 + i * 13), (BYTE)(255 - i * 9), (BYTE)(120 + i * 5));
        if (p_mtc) { p_mtc(0x84C0, 0, 0); p_mtc(0x84C1, 0, 0); }
        glVertex3f(x, y, z);
        glColor3ub(255, (BYTE)(i * 20), 90);
        if (p_mtc) { p_mtc(0x84C0, 3, 0); p_mtc(0x84C1, 1, 0); }
        glVertex3f(x + w, y, z + 0.05f * (float)(i % 3));
        if (p_mtc) { p_mtc(0x84C0, 3, 2); p_mtc(0x84C1, 1, 1); }
        glVertex3f(x + w, y + h, z + 0.08f * (float)(i % 4));
        glColor3ub(40, 90, (BYTE)(200 - i * 3));
        if (p_mtc) { p_mtc(0x84C0, 0, 2); p_mtc(0x84C1, 0, 1); }
        glVertex3f(x, y + h, z);
        glEnd();
    }
    glShadeModel(GL_SMOOTH);
}

/* Drugie przejście na te same prostokąty: EQUAL bez zapisu, mieszanie DST_COLOR, ZERO. */
static void sky_equal(int first, int n)
{
    int i;
    glDepthFunc(GL_EQUAL);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_DST_COLOR, GL_ZERO);
    sky_units(0);
    glColor4f(1, 0.8f, 0.6f, 1);
    for (i = first; i < first + n; i++) {
        float x = (float)((i * 97) % (g_w - 200)), y = (float)((i * 61) % (g_h - 150));
        float z = -0.9f + 0.15f * (float)(i % 11);
        float w = 140.0f + (float)((i * 37) % 160), h = 90.0f + (float)((i * 23) % 120);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex3f(x, y, z);
        glTexCoord2f(1, 0); glVertex3f(x + w, y, z + 0.05f * (float)(i % 3));
        glTexCoord2f(1, 1); glVertex3f(x + w, y + h, z + 0.08f * (float)(i % 4));
        glTexCoord2f(0, 1); glVertex3f(x, y + h, z);
        glEnd();
    }
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

/* Sprite'y z mieszaniem, LEQUAL bez zapisu: kończą odroczenie tła. */
static void sky_sprites(void)
{
    int i;
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    sky_units(0);
    glBindTexture(GL_TEXTURE_2D, g_rgba);
    for (i = 0; i < 6; i++) {
        float x = 40.0f + (float)i * 95.0f, y = 60.0f + (float)((i * 71) % 300);
        glColor4f(1, 1, 1, 0.7f);
        glBegin(GL_QUADS);
        glTexCoord2f(0, 0); glVertex3f(x, y, -0.95f);
        glTexCoord2f(1, 0); glVertex3f(x + 120, y, -0.95f);
        glTexCoord2f(1, 1); glVertex3f(x + 120, y + 120, -0.95f);
        glTexCoord2f(0, 1); glVertex3f(x, y + 120, -0.95f);
        glEnd();
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

static void sky_scene(int variant)
{
    glClearColor(0.3f, 0.1f, 0.1f, 1);
    if (variant == 2) {
        glClear(GL_DEPTH_BUFFER_BIT);
        glClear(GL_COLOR_BUFFER_BIT);
    } else
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_ALPHA_TEST);
    if (variant == 1) {
        sky_part(0, 2);
        sky_world(0, 8, 0);
        sky_part(2, 3);
        sky_world(8, 8, 0);
        sky_equal(0, 16);
        sky_sprites();
        glDepthRange(1, 1);
        sky_units(1);
        glColor4f(1, 1, 1, 1);
        sky_quad(500, 20, 620, 140, 0.5f, 1);
        glDepthRange(0, 1);
    } else {
        sky_part(0, 3);
        if (variant == 2) {
            glEnable(GL_ALPHA_TEST);
            glAlphaFunc(GL_GREATER, 0.5f);
        }
        sky_world(0, 16, variant == 2);
        glDisable(GL_ALPHA_TEST);
        sky_equal(0, 16);
        sky_sprites();
    }
    if (p_active) {
        p_active(0x84C1);
        glDisable(GL_TEXTURE_2D);
        p_active(0x84C0);
    }
    glDisable(GL_TEXTURE_2D);
}

static int run_sky(DWORD mult)
{
    unsigned long long t0;
    DWORD f, frames = 30 * mult, tu;

    glViewport(0, 0, g_w, g_h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, g_w, g_h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    sky_scene(0);
    ft_frame(250);
    sky_scene(1);
    ft_frame(251);
    sky_scene(2);
    ft_frame(252);
    /* 253/254: samo niebo w perspektywie (pochylone ściany pudła), z zapisem Z i bez:
     * czy wyłączony zapis Z zmienia kolor (W3.1). */
    {
        int m;
        for (m = 0; m < 2; m++) {
            glClearColor(0.3f, 0.1f, 0.1f, 1);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            set_3d();
            glDisable(GL_CULL_FACE);
            glEnable(GL_DEPTH_TEST);
            glDepthRange(1, 1);
            glDepthFunc(GL_LEQUAL);
            glDepthMask(m ? GL_FALSE : GL_TRUE);
            glDisable(GL_BLEND);
            sky_units(1);
            glColor4f(0.8f, 0.9f, 1.0f, 1);
            glRotatef(23, 0, 1, 0);
            glRotatef(-17, 1, 0, 0);
            glBegin(GL_QUADS);      /* przód i lewa ściana pudła 20x20x20 */
            if (p_mtc) {
                p_mtc(0x84C0, 0, 0); p_mtc(0x84C1, 0, 0); glVertex3f(-10, -10, -10);
                p_mtc(0x84C0, 3, 0); p_mtc(0x84C1, 1, 0); glVertex3f(10, -10, -10);
                p_mtc(0x84C0, 3, 3); p_mtc(0x84C1, 1, 1); glVertex3f(10, 10, -10);
                p_mtc(0x84C0, 0, 3); p_mtc(0x84C1, 0, 1); glVertex3f(-10, 10, -10);
                p_mtc(0x84C0, 0, 0); p_mtc(0x84C1, 0, 0); glVertex3f(-10, -10, 10);
                p_mtc(0x84C0, 3, 0); p_mtc(0x84C1, 1, 0); glVertex3f(-10, -10, -10);
                p_mtc(0x84C0, 3, 3); p_mtc(0x84C1, 1, 1); glVertex3f(-10, 10, -10);
                p_mtc(0x84C0, 0, 3); p_mtc(0x84C1, 0, 1); glVertex3f(-10, 10, 10);
            }
            glEnd();
            glDepthRange(0, 1);
            glDepthMask(GL_TRUE);
            if (!m) {
                /* Z16 po niebie z zapisem: ile pikseli nie ma 0xFFFF (Clear) */
                static GLushort zl[640];
                DWORD below = 0, minz = 0xFFFF, y, x;
                glPixelStorei(GL_PACK_ALIGNMENT, 2);
                for (y = 0; y < g_h; y++) {
                    glReadPixels(0, (GLint)y, (GLsizei)g_w, 1, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, zl);
                    for (x = 0; x < g_w; x++)
                        if (zl[x] != 0xFFFF) {
                            below++;
                            if (zl[x] < minz) minz = zl[x];
                        }
                }
                out("sky: Z po niebie z zapisem: pikseli ponizej 0xFFFF %lu, najmniejsze %lu\r\n",
                    below, minz);
            }
            ft_frame(253 + m);
        }
        /* 255/256: niebo jak w 253 i ściana po lewej z innymi teksturami (mipmapy 64x64,
         * RGBA); 255 niebo najpierw, 256 ściana najpierw. Prawa część (samo niebo) powinna być
         * taka sama: czy układ zależy od poprzednich trójkątów (W3.1). */
        {
            GLuint wt = spr_tex(1);
            for (m = 0; m < 2; m++) {
                int pass;
                glClearColor(0.3f, 0.1f, 0.1f, 1);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                set_3d();
                glDisable(GL_CULL_FACE);
                glEnable(GL_DEPTH_TEST);
                glDepthFunc(GL_LEQUAL);
                glDepthMask(GL_TRUE);
                glDisable(GL_BLEND);
                for (pass = 0; pass < 2; pass++) {
                    if ((pass == 0) == (m == 0)) {
                        glPushMatrix();
                        glDepthRange(1, 1);
                        sky_units(1);
                        glColor4f(0.8f, 0.9f, 1.0f, 1);
                        glRotatef(23, 0, 1, 0);
                        glRotatef(-17, 1, 0, 0);
                        glBegin(GL_QUADS);
                        if (p_mtc) {
                            p_mtc(0x84C0, 0, 0); p_mtc(0x84C1, 0, 0); glVertex3f(-10, -10, -10);
                            p_mtc(0x84C0, 3, 0); p_mtc(0x84C1, 1, 0); glVertex3f(10, -10, -10);
                            p_mtc(0x84C0, 3, 3); p_mtc(0x84C1, 1, 1); glVertex3f(10, 10, -10);
                            p_mtc(0x84C0, 0, 3); p_mtc(0x84C1, 0, 1); glVertex3f(-10, 10, -10);
                            p_mtc(0x84C0, 0, 0); p_mtc(0x84C1, 0, 0); glVertex3f(-10, -10, 10);
                            p_mtc(0x84C0, 3, 0); p_mtc(0x84C1, 1, 0); glVertex3f(-10, -10, -10);
                            p_mtc(0x84C0, 3, 3); p_mtc(0x84C1, 1, 1); glVertex3f(-10, 10, -10);
                            p_mtc(0x84C0, 0, 3); p_mtc(0x84C1, 0, 1); glVertex3f(-10, 10, 10);
                        }
                        glEnd();
                        glDepthRange(0, 1);
                        glPopMatrix();
                    } else {
                        /* ściana: dwie jednostki z innymi teksturami, lewa połowa ekranu */
                        glEnable(GL_TEXTURE_2D);
                        glBindTexture(GL_TEXTURE_2D, wt);
                        if (p_active) {
                            p_active(0x84C1);
                            glEnable(GL_TEXTURE_2D);
                            glBindTexture(GL_TEXTURE_2D, g_rgba);
                            p_active(0x84C0);
                        }
                        glColor4f(1, 1, 1, 1);
                        glBegin(GL_QUADS);
                        if (p_mtc) {
                            p_mtc(0x84C0, 0, 0); p_mtc(0x84C1, 0, 0); glVertex3f(-1.2f, -0.6f, -1);
                            p_mtc(0x84C0, 8, 0); p_mtc(0x84C1, 2, 0); glVertex3f(-0.1f, -0.6f, -3);
                            p_mtc(0x84C0, 8, 8); p_mtc(0x84C1, 2, 2); glVertex3f(-0.1f, 0.6f, -3);
                            p_mtc(0x84C0, 0, 8); p_mtc(0x84C1, 0, 2); glVertex3f(-1.2f, 0.6f, -1);
                        }
                        glEnd();
                    }
                }
                ft_frame(255 + m);
            }
            glDeleteTextures(1, &wt);
        }
        glViewport(0, 0, g_w, g_h);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0, g_w, g_h, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
    }
    glFinish();
    t0 = now();
    for (f = 0; f < frames; f++) {
        sky_scene(0);
        glFinish();
        SwapBuffers(g_dc);
        pump();
    }
    tu = us(now() - t0);
    out("sky: %lu us na klatke (scena 250, glFinish co klatke)\r\n", tu / frames);
    return glGetError() ? -1 : 0;
}


/* ---------- q: dokładność Z układu ---------- */

static int g_zlog;

static DWORD zq_rnd(void)
{
    static DWORD x = 0x2545F491u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return x;
}
static float zq_f(float lo, float hi) { return lo + (hi - lo) * (float)(zq_rnd() & 0xFFFFFF) / 16777215.0f; }

/* ---------- e: pas ochronny (W4.1) ---------- */

/* Trójkąty wychodzące za boki ekranu, zawsze przez glDrawElements(GL_TRIANGLES) z tablic
 * (ścieżka, w której ICD z guard=1 pomija obcinanie Mesy).
 *   260  rzut prostokątny: kliny z jednym wierzchołkiem 50…2100 px za każdym bokiem
 *   261  pokój w perspektywie (ściany 6×6), dwie tekstury, Z LEQUAL z zapisem
 *   262  jak 261 i drugi przebieg EQUAL z mieszaniem ONE, ONE (wieloprzebiegowe Quake 3)
 *   263  jak 261 z viewportem mniejszym niż okno (pas niedozwolony, ICD obcina jak Mesa) */
typedef struct { GLfloat xyz[3]; GLfloat st[2]; GLfloat lm[2]; GLubyte c[4]; } VG;
#define GV_MAX 1200
static VG g_gv[GV_MAX];
static GLushort g_gi[GV_MAX * 2];
static int g_gnv, g_gni;

static void gv_add(float x, float y, float z, float s, float t, float u, float v, DWORD rgba)
{
    VG *p = &g_gv[g_gnv++];
    p->xyz[0] = x; p->xyz[1] = y; p->xyz[2] = z;
    p->st[0] = s; p->st[1] = t; p->lm[0] = u; p->lm[1] = v;
    p->c[0] = (GLubyte)(rgba >> 24); p->c[1] = (GLubyte)(rgba >> 16);
    p->c[2] = (GLubyte)(rgba >> 8); p->c[3] = (GLubyte)rgba;
}

static void gv_draw(int two)
{
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_COLOR_ARRAY);
    glVertexPointer(3, GL_FLOAT, sizeof(VG), g_gv[0].xyz);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(VG), g_gv[0].c);
    if (two && p_client_active) {
        p_client_active(0x84C1);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glTexCoordPointer(2, GL_FLOAT, sizeof(VG), g_gv[0].lm);
        p_client_active(0x84C0);
    }
    glEnableClientState(GL_TEXTURE_COORD_ARRAY);
    glTexCoordPointer(2, GL_FLOAT, sizeof(VG), g_gv[0].st);
    if (p_lock)
        p_lock(0, g_gnv);
    glDrawElements(GL_TRIANGLES, g_gni, GL_UNSIGNED_SHORT, g_gi);
    if (p_unlock)
        p_unlock();
    if (two && p_client_active) {
        p_client_active(0x84C1);
        glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        p_client_active(0x84C0);
    }
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_VERTEX_ARRAY);
}

/* Kliny: wierzchołek d px za bokiem, podstawa 40 px w głąb ekranu. */
static void guard_wedges(void)
{
    static const int d[7] = { 50, 300, 800, 1500, 1900, 2040, 2100 };
    float W = (float)g_w, H = (float)g_h;
    int side, k;
    g_gnv = g_gni = 0;
    for (side = 0; side < 4; side++)
        for (k = 0; k < 7; k++) {
            float a, b0, b1, ox, oy, bx0, by0, bx1, by1;
            DWORD col = 0xFF000000u >> (8 * (k % 3)) | 0x404040FFu;
            if (side < 2) {                     /* lewy, prawy: rzędy */
                a = 30 + k * (H - 60) / 7;
                b0 = a; b1 = a + 40;
                ox = side ? W + d[k] : -(float)d[k];
                oy = a + 20;
                bx0 = bx1 = side ? W * 0.62f : W * 0.38f;
                by0 = b0; by1 = b1;
            } else {                            /* góra, dół: kolumny */
                a = 30 + k * (W - 60) / 7;
                b0 = a; b1 = a + 40;
                oy = side == 3 ? H + d[k] : -(float)d[k];
                ox = a + 20;
                by0 = by1 = side == 3 ? H * 0.62f : H * 0.38f;
                bx0 = b0; bx1 = b1;
            }
            g_gi[g_gni++] = (GLushort)g_gnv;
            gv_add(ox, oy, 0, ox / 64, oy / 64, ox / 256, oy / 256, col);
            g_gi[g_gni++] = (GLushort)g_gnv;
            gv_add(bx0, by0, 0, bx0 / 64, by0 / 64, bx0 / 256, by0 / 256, 0xFFFFFFFFu);
            g_gi[g_gni++] = (GLushort)g_gnv;
            gv_add(bx1, by1, 0, bx1 / 64, by1 / 64, bx1 / 256, by1 / 256, 0x8080FFFFu);
        }
}

/* Pokój 40×20×40 ze ścianami 6×6 czworokątów; kamera w środku, obrót. */
static void guard_room(void)
{
    int f, i, j, n = 6;
    g_gnv = g_gni = 0;
    for (f = 0; f < 5; f++) {               /* podłoga, sufit, trzy ściany */
        int base = g_gnv;
        for (j = 0; j <= n; j++)
            for (i = 0; i <= n; i++) {
                float a = -1 + 2.0f * i / n, b = -1 + 2.0f * j / n, x, y, z;
                DWORD col = 0xFFFFFFFFu - (DWORD)((i * 29 + j * 13 + f * 50) & 0x7F) * 0x01010100u;
                switch (f) {
                case 0:  x = 20 * a; y = -10; z = 20 * b; break;
                case 1:  x = 20 * a; y = 10;  z = 20 * b; break;
                case 2:  x = 20 * a; y = 10 * b; z = -20; break;
                case 3:  x = -20; y = 10 * b; z = 20 * a; break;
                default: x = 20;  y = 10 * b; z = 20 * a; break;
                }
                gv_add(x, y, z, 4 * a, 4 * b, a * 0.5f + 0.5f, b * 0.5f + 0.5f, col);
            }
        for (j = 0; j < n; j++)
            for (i = 0; i < n; i++) {
                GLushort v = (GLushort)(base + j * (n + 1) + i);
                g_gi[g_gni++] = v; g_gi[g_gni++] = (GLushort)(v + 1); g_gi[g_gni++] = (GLushort)(v + n + 1);
                g_gi[g_gni++] = (GLushort)(v + 1); g_gi[g_gni++] = (GLushort)(v + n + 2); g_gi[g_gni++] = (GLushort)(v + n + 1);
            }
    }
}

static void guard_scene(int pass2, float yaw)
{
    glClearColor(0.2f, 0.1f, 0.3f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    set_3d();
    glDisable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_BLEND);
    sky_units(1);
    glRotatef(-12, 1, 0, 0);
    glRotatef(yaw, 0, 1, 0);
    glTranslatef(3, 2, 5);
    guard_room();
    gv_draw(1);
    if (pass2) {
        sky_units(0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glDepthMask(GL_FALSE);
        glDepthFunc(GL_EQUAL);
        glBindTexture(GL_TEXTURE_2D, g_lm);
        gv_draw(0);
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LEQUAL);
    }
    sky_units(0);
}

static int run_guard(DWORD mult)
{
    unsigned long long t0;
    DWORD f, frames = 60 * mult, tu;

    glViewport(0, 0, g_w, g_h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, g_w, g_h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glClearColor(0.1f, 0.1f, 0.2f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    sky_units(1);
    guard_wedges();
    gv_draw(1);
    sky_units(0);
    ft_frame(260);
    guard_scene(0, 31);
    ft_frame(261);
    guard_scene(1, 31);
    ft_frame(262);
    glViewport(40, 30, g_w - 80, g_h - 60);
    guard_scene(0, 31);
    glViewport(0, 0, g_w, g_h);
    ft_frame(263);
    t0 = now();
    for (f = 0; f < frames; f++) {
        guard_scene(1, 31 + (float)f);
        glFinish();
        SwapBuffers(g_dc);
        pump();
    }
    tu = us(now() - t0);
    out("guard: %lu us na klatke (pokoj z drugim przebiegiem, glFinish co klatke)\r\n", tu / frames);
    return 0;
}

/* ---------- t: obrócone tekstury na całym ekranie (texstrip, docs/41) ---------- */

static GLuint g_rt[2];                      /* 0: RGB z mipmapami, 1: RGBA z mipmapami */

/* Gładki szum z trzech siatek (64, 16 i 4 teksele), zawijany; bez szumu na poziomie teksela, więc
 * różnice obrazu są takie jak w grach, a nie jak na białym szumie. */
static int rot_noise(int x, int y, int ch)
{
    int o, sum = 0;
    for (o = 0; o < 3; o++) {
        int g = 64 >> (2 * o), n = 256 / g, cx = x / g, cy = y / g, fx = x % g, fy = y % g, k, v[4];
        for (k = 0; k < 4; k++) {
            DWORD h = (DWORD)(((cx + (k & 1)) % n) * 374761393 + ((cy + (k >> 1)) % n) * 668265263
                              + (o * 7 + ch) * 1274126177);
            h = (h ^ (h >> 13)) * 1274126177u;
            v[k] = (int)((h >> 16) & 255);
        }
        sum += ((v[0] * (g - fx) + v[1] * fx) * (g - fy) + (v[2] * (g - fx) + v[3] * fx) * fy) / (g * g)
               * (o == 0 ? 4 : o == 1 ? 2 : 2);
    }
    return sum >> 3;
}

static void rot_textures(void)
{
    static BYTE t[256 * 256 * 4];
    int k, x, y, c, n, l;
    glGenTextures(2, g_rt);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (k = 0; k < 2; k++) {
        for (y = 0; y < 256; y++)
            for (x = 0; x < 256; x++)
                for (c = 0; c < 4; c++)
                    t[(y * 256 + x) * 4 + c] = (BYTE)rot_noise(x, y, c + 4 * k);
        glBindTexture(GL_TEXTURE_2D, g_rt[k]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (n = 256, l = 0; ; n >>= 1, l++) {
            glTexImage2D(GL_TEXTURE_2D, l, k ? GL_RGBA : GL_RGB, n, n, 0, GL_RGBA, GL_UNSIGNED_BYTE, t);
            if (n == 1)
                break;
            for (y = 0; y < n / 2; y++)
                for (x = 0; x < n / 2; x++)
                    for (c = 0; c < 4; c++)
                        t[(y * (n / 2) + x) * 4 + c] = (BYTE)((t[(2*y * n + 2*x) * 4 + c] + t[(2*y * n + 2*x+1) * 4 + c]
                            + t[((2*y+1) * n + 2*x) * 4 + c] + t[((2*y+1) * n + 2*x+1) * 4 + c]) >> 2);
        }
    }
}

/* Cały ekran, tekstura obrócona o (c, s), sc tekseli na piksel, przesunięcie o. */
static void rot_quad(float c, float s, float sc, float o)
{
    int i;
    sc /= 256;
    glBegin(GL_QUADS);
    for (i = 0; i < 4; i++) {
        float x = i == 1 || i == 2 ? (float)g_w : 0, y = i >= 2 ? (float)g_h : 0;
        glTexCoord2f((x * c - y * s) * sc + o, (x * s + y * c) * sc + o);
        glVertex3f(x, y, 0);
    }
    glEnd();
}

static void rot_tunnel(void)
{
    static const float w[4][2] = { { -3, -3 }, { 3, -3 }, { 3, 3 }, { -3, 3 } };
    int i, z;
    glBegin(GL_QUADS);
    for (z = 0; z < 4; z++)
        for (i = 0; i < 4; i++) {
            const float *a = w[i], *b = w[(i + 1) & 3];
            float z0 = 1.0f - 6 * z, z1 = z0 - 6;
            glTexCoord2f(0, 2.0f * z);      glVertex3f(a[0], a[1], z0);
            glTexCoord2f(2, 2.0f * z);      glVertex3f(b[0], b[1], z0);
            glTexCoord2f(2, 2.0f * z + 2);  glVertex3f(b[0], b[1], z1);
            glTexCoord2f(0, 2.0f * z + 2);  glVertex3f(a[0], a[1], z1);
        }
    glEnd();
}

static void rot_scene(int m)
{
    static const float cs[8][2] = { { .866f, .5f }, { .5f, .866f }, { -.2588f, .9659f }, { -.5f, .866f },
                                    { .7071f, .7071f }, { 0, 1 }, { .9659f, .2588f }, { -.866f, .5f } };
    int i;
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    set_2d();
    glColor4f(1, 1, 1, 1);
    glEnable(GL_TEXTURE_2D);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glBindTexture(GL_TEXTURE_2D, g_rt[0]);
    glDisable(GL_DEPTH_TEST);
    switch (m) {
    case 0: rot_quad(.7071f, .7071f, 1, 0); break;
    case 1: rot_quad(0, 1, 1, 0); break;
    case 2:
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glColor4f(.25f, .25f, .25f, 1);
        for (i = 0; i < 4; i++)
            rot_quad(cs[i][0], cs[i][1], .8f + .1f * i, .13f * i);
        break;
    case 3:
        glBindTexture(GL_TEXTURE_2D, g_rt[1]);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        for (i = 0; i < 8; i++)
            rot_quad(cs[i][0], cs[i][1], .7f + .1f * i, .17f * i);
        break;
    case 4:
        set_3d();
        glDisable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glRotatef(35, 0, 0, 1);
        glRotatef(8, 0, 1, 0);
        rot_tunnel();
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glDepthFunc(GL_EQUAL);
        glDepthMask(GL_FALSE);
        glColor4f(.3f, .3f, .3f, 1);
        glBindTexture(GL_TEXTURE_2D, g_lm);
        rot_tunnel();
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LEQUAL);
        break;
    case 5:
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        rot_quad(.866f, .5f, 1, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        break;
    default:
        rot_quad(1, 0, .5f, 0);
        glEnable(GL_BLEND);
        glBlendFunc(GL_DST_COLOR, GL_ZERO);
        rot_quad(.5f, .866f, 1, .3f);
        break;
    }
    glDisable(GL_BLEND);
}

static int run_rot(DWORD mult)
{
    static GLushort z[640 * 480];
    DWORD m, f, i, frames = 30 * mult, h;
    unsigned long long t0;
    glViewport(0, 0, g_w, g_h);
    rot_textures();
    for (m = 0; m < 7; m++) {
        rot_scene((int)m);
        readback((int)(270 + m));
        glPixelStorei(GL_PACK_ALIGNMENT, 2);
        glReadPixels(0, 0, g_w, g_h, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, z);
        for (i = 0, h = 2166136261u; i < g_w * g_h; i++)
            h = (h ^ z[i]) * 16777619u;
        t0 = now();
        for (f = 0; f < frames; f++) {
            rot_scene((int)m);
            glFinish();
            SwapBuffers(g_dc);
            pump();
        }
        glFinish();
        out("rot %lu: %lu us na klatke, suma Z %08lx\r\n", 270 + m, us(now() - t0) / frames, h);
    }
    CHECK(90, glGetError() == GL_NO_ERROR);
    return 0;
}

/* ---------- d: Z zdegenerowanych trójkątów (W3.1) ---------- */

static int run_degen(DWORD mult)
{
    static const char *const kname[6] = { "wspolny wierzcholek", "prawie wspolliniowe",
                                          "mikroskopijne", "cienkie 0,5-4 px", "cienkie, rozstep do 0,5",
                                          "strome, pole 4-100 px, rozstep do 0,5" };
    static GLuint zb[64 * 64];
    DWORD tris[6] = {0}, pix[6] = {0}, ffff[6] = {0}, over8[6] = {0};
    double up[6] = {0}, down[6] = {0}, rel[6] = {0}, one;
    GLint bits = 16;
    int t;

    glViewport(0, 0, g_w, g_h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, g_w, 0, g_h, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_TRUE);
    glClearDepth(0.0);
    glGetIntegerv(GL_DEPTH_BITS, &bits);
    one = bits == 24 ? 16777215.0 : 65535.0;
    out("degen: bufor Z %d bit, jednostka 1/%lu\r\n", bits, (DWORD)one);
    for (t = 0; t < 2000 * (int)mult; t++) {
        double v[3][2], z[3], cc, zmin, zmax, base, span;
        int i, x, y, x0, y0, x1, y1, k = t % 6, w, h;
        float cx = zq_f(40, (float)g_w - 40), cy = zq_f(40, (float)g_h - 40);
        float len = zq_f(2, 40), dx = zq_f(-1, 1) * len, dy = zq_f(-1, 1) * len;
        double n2 = (double)dx * dx + (double)dy * dy;
        if (n2 < 1)
            continue;
        v[0][0] = cx; v[0][1] = cy;
        v[1][0] = cx + dx; v[1][1] = cy + dy;
        if (k == 0) {
            v[2][0] = v[1][0]; v[2][1] = v[1][1];
            if (t & 8) { v[1][0] = cx; v[1][1] = cy; v[2][0] = cx - dx; v[2][1] = cy - dy; }
        } else if (k == 1 || k >= 3) {
            double u = zq_f(-0.2f, 1.2f);
            double e = (k == 1 ? zq_f(-0.9f, 0.9f) : k == 5 ? zq_f(4.0f, 200.0f) * ((t & 16) ? 1 : -1)
                        : zq_f(-8.0f, 8.0f)) / n2;                                  /* cc = e * n2 */
            v[2][0] = cx + dx * u - dy * e;
            v[2][1] = cy + dy * u + dx * e;
        } else {
            for (i = 1; i < 3; i++) {
                v[i][0] = cx + zq_f(-0.7f, 0.7f);
                v[i][1] = cy + zq_f(-0.7f, 0.7f);
            }
        }
        cc = (v[0][0] - v[2][0]) * (v[1][1] - v[2][1]) - (v[0][1] - v[2][1]) * (v[1][0] - v[2][0]);
        if (cc < 0) cc = -cc;
        if (k < 3 ? cc >= 1.0 : k == 5 ? (cc < 4.0 || cc >= 100.0) : (cc < 1.0 || cc >= 8.0))
            continue;
        if (k >= 4) {
            span = 1e-4;
            for (i = zq_rnd() % 13; i > 0; i--)
                span *= 2;                  /* 1e-4 ... 0,41 */
            base = zq_f(0.5f, 0.9999f - (float)span);
        } else {
            base = zq_f(0.95f, 0.9999f);
            span = (t & 3) == 0 ? 3e-3 : 1e-4;
        }
        for (i = 0; i < 3; i++) {
            z[i] = base + zq_f(0, 1) * span;
            if (z[i] > 0.99995) z[i] = 0.99995;
        }
        zmin = z[0] < z[1] ? z[0] : z[1]; if (z[2] < zmin) zmin = z[2];
        zmax = z[0] > z[1] ? z[0] : z[1]; if (z[2] > zmax) zmax = z[2];
        tris[k]++;
        glClear(GL_DEPTH_BUFFER_BIT);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glBegin(GL_TRIANGLES);
        for (i = 0; i < 3; i++)
            glVertex3f((float)v[i][0], (float)v[i][1], (float)(1.0 - 2.0 * z[i]));
        glEnd();
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        x0 = (int)g_w; y0 = (int)g_h; x1 = 0; y1 = 0;
        for (i = 0; i < 3; i++) {
            if ((int)v[i][0] - 2 < x0) x0 = (int)v[i][0] - 2;
            if ((int)v[i][1] - 2 < y0) y0 = (int)v[i][1] - 2;
            if ((int)v[i][0] + 3 > x1) x1 = (int)v[i][0] + 3;
            if ((int)v[i][1] + 3 > y1) y1 = (int)v[i][1] + 3;
        }
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > (int)g_w) x1 = (int)g_w;
        if (y1 > (int)g_h) y1 = (int)g_h;
        w = x1 - x0; h = y1 - y0;
        if (w > 64) w = 64;
        if (h > 64) h = 64;
        glReadPixels(x0, y0, w, h, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, zb);
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++) {
                GLuint zz = zb[y * w + x] >> (32 - bits);
                double e;
                if (!zz)
                    continue;
                pix[k]++;
                if (zz == (GLuint)one)
                    ffff[k]++;
                e = (double)zz - zmax * one;
                if (e > up[k]) up[k] = e;
                if (e / ((zmax - zmin) * one + 1) > rel[k]) rel[k] = e / ((zmax - zmin) * one + 1);
                if (e > 8) over8[k]++;
                e = zmin * one - (double)zz;
                if (e > down[k]) down[k] = e;
                if ((zz == (GLuint)one || e > 8 || zz > zmax * one + 8) && g_zlog < 20) {
                    g_zlog++;
                    out("degen: t %d (%s, cc %d/1000) piksel %d,%d z %u, Z wierzcholkow %u..%u\r\n",
                        t, kname[k], (int)(cc * 1000), x0 + x, y0 + y, zz,
                        (unsigned)(zmin * one), (unsigned)(zmax * one));
                }
            }
    }
    for (t = 0; t < 6; t++)
        out("degen: %s: trojkatow %lu, pikseli %lu, ponad Z wierzcholkow najwyzej %d (ponad 8: %lu),"
            " ponizej najwyzej %d, zapisow 1,0 %lu, przekroczenie/(rozstep+1) najwyzej %d/1000\r\n",
            kname[t], tris[t], pix[t], (int)(up[t] + 0.999), over8[t], (int)(down[t] + 0.999), ffff[t],
            (int)(rel[t] * 1000));
    return glGetError() ? -1 : 0;
}

static int run_zacc(DWORD mult)
{
    static const double gb[7] = { 1024, 4096, 16384, 65536, 262144, 1048576, 1e30 };
    double gmax[7] = {0};
    DWORD gcnt[7] = {0};
    static GLushort zb[640 * 480];
    double sAA = 0, sAB = 0, sBB = 0, sA = 0, sB = 0, s1 = 0, sEA = 0, sEB = 0, sE = 0;
    DWORD hist[9] = {0}, inside = 0, extra = 0, missing = 0, worst_t = 0;
    double worst = 0;
    int t;

    glViewport(0, 0, g_w, g_h);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, g_w, 0, g_h, -1, 1);         /* y w górę jak okno GL: piksel (i, j), środek i+0.5 */
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_CULL_FACE);
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_TRUE);
    glClearDepth(1.0);
    glPixelStorei(GL_PACK_ALIGNMENT, 2);
    for (t = 0; t < 400 * (int)mult; t++) {
        double v[3][3], cc, A, B, G, ex, ey, ez, fx, fy, fz;
        int i, x, y, x0, y0, x1, y1, kind = t % 4;
        float size = kind == 0 ? 300.0f : kind == 1 ? 60.0f : kind == 2 ? 200.0f : 20.0f;
        float cx = zq_f(80, (float)g_w - 80), cy = zq_f(80, (float)g_h - 80);
        for (i = 0; i < 3; i++) {
            v[i][0] = cx + zq_f(-size, size);
            v[i][1] = cy + zq_f(-size, size);
            v[i][2] = kind == 2 ? zq_f(0.0f, 1.0f) : zq_f(0.3f, 0.7f);   /* 2: bardzo strome */
        }
        if (kind == 3 || t % 7 == 0) {      /* cienki */
            double u = zq_f(0, 1), e = zq_f(-2.0f, 2.0f);
            v[2][0] = v[0][0] + (v[1][0] - v[0][0]) * u + e;
            v[2][1] = v[0][1] + (v[1][1] - v[0][1]) * u - e;
        }
        for (i = 0; i < 3; i++) {
            if (v[i][0] < 1) v[i][0] = 1;
            if (v[i][0] > g_w - 2) v[i][0] = g_w - 2;
            if (v[i][1] < 1) v[i][1] = 1;
            if (v[i][1] > g_h - 2) v[i][1] = g_h - 2;
        }
        ex = v[0][0] - v[2][0]; ey = v[0][1] - v[2][1]; ez = v[0][2] - v[2][2];
        fx = v[1][0] - v[2][0]; fy = v[1][1] - v[2][1]; fz = v[1][2] - v[2][2];
        cc = ex * fy - ey * fx;
        if (cc > -4 && cc < 4)
            continue;
        A = (ez * fy - ey * fz) / cc * 65535.0;   /* jednostki Z16 na piksel */
        B = (ex * fz - ez * fx) / cc * 65535.0;
        G = (A < 0 ? -A : A) + (B < 0 ? -B : B);
        glClear(GL_DEPTH_BUFFER_BIT);
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glBegin(GL_TRIANGLES);
        for (i = 0; i < 3; i++)
            glVertex3f((float)v[i][0], (float)v[i][1], (float)(1.0 - 2.0 * v[i][2]));   /* głębokość v[i][2] */
        glEnd();
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        x0 = (int)g_w; y0 = (int)g_h; x1 = 0; y1 = 0;
        for (i = 0; i < 3; i++) {
            if ((int)v[i][0] - 1 < x0) x0 = (int)v[i][0] - 1;
            if ((int)v[i][1] - 1 < y0) y0 = (int)v[i][1] - 1;
            if ((int)v[i][0] + 2 > x1) x1 = (int)v[i][0] + 2;
            if ((int)v[i][1] + 2 > y1) y1 = (int)v[i][1] + 2;
        }
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 > (int)g_w) x1 = (int)g_w;
        if (y1 > (int)g_h) y1 = (int)g_h;
        glReadPixels(x0, y0, x1 - x0, y1 - y0, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT, zb);
        for (y = y0; y < y1; y++)
            for (x = x0; x < x1; x++) {
                double px = x + 0.5, py = y + 0.5;
                double u = ((px - v[2][0]) * fy - (py - v[2][1]) * fx) / cc;
                double w = ((py - v[2][1]) * ex - (px - v[2][0]) * ey) / cc;
                double r = 1 - u - w, ze, e;
                double edge = 0.02;         /* piksele przy krawędzi pomijamy w liczeniu pokrycia */
                GLushort z = zb[(y - y0) * (x1 - x0) + (x - x0)];
                int in = u >= 0 && w >= 0 && r >= 0, brd = u > -edge && w > -edge && r > -edge
                         && !(u > edge && w > edge && r > edge);
                if (z == 0xFFFF) {
                    if (in && !brd) missing++;
                    continue;
                }
                if (!in && !brd) {
                    extra++;
                    continue;
                }
                ze = (u * v[0][2] + w * v[1][2] + r * v[2][2]) * 65535.0;
                e = (double)z - ze;
                inside++;
                if ((e > 8 || e < -8) && g_zlog < 20) {
                    g_zlog++;
                    out("zacc: t %d (rodzaj %d, cc %d) piksel %d,%d z %u model %d u %d w %d r %d"
                        " (tysiaczne) dz/dx %d dz/dy %d\r\n", t, kind, (int)cc, x, y, z, (int)ze,
                        (int)(u * 1000), (int)(w * 1000), (int)(r * 1000), (int)A, (int)B);
                }
                if (e < 0 ? -e > worst : e > worst) {
                    worst = e < 0 ? -e : e;
                    worst_t = (DWORD)t;
                }
                {
                    double ae = e < 0 ? -e : e;
                    int gi = 0;
                    while (G >= gb[gi]) gi++;
                    gcnt[gi]++;
                    if (ae > gmax[gi]) gmax[gi] = ae;
                }
                {
                    double ae = e < 0 ? -e : e;
                    int b = ae < 0.5 ? 0 : ae < 1 ? 1 : ae < 2 ? 2 : ae < 4 ? 3 : ae < 8 ? 4
                            : ae < 16 ? 5 : ae < 32 ? 6 : ae < 64 ? 7 : 8;
                    hist[b]++;
                }
                sAA += A * A; sAB += A * B; sBB += B * B; sA += A; sB += B; s1 += 1;
                sEA += e * A; sEB += e * B; sE += e;
            }
    }
    out("zacc: pikseli %lu, zapisanych poza trojkatem %lu, brakujacych %lu, najwiekszy blad %d.%02d"
        " (trojkat %lu)\r\n", inside, extra, missing, (int)worst, (int)((worst - (int)worst) * 100),
        worst_t);
    out("zacc: |blad| <0.5 %lu, <1 %lu, <2 %lu, <4 %lu, <8 %lu, <16 %lu, <32 %lu, <64 %lu, wiecej %lu\r\n",
        hist[0], hist[1], hist[2], hist[3], hist[4], hist[5], hist[6], hist[7], hist[8]);
    for (t = 0; t < 7; t++)
        out("zacc: gradient < %lu Z16/px: pikseli %lu, najwiekszy blad %lu\r\n",
            t < 6 ? (DWORD)gb[t] : 0xFFFFFFFFu, gcnt[t], (DWORD)(gmax[t] + 0.999));
    {
        /* Normalne równania 3x3 dla e = ox*A + oy*B + c, rozwiązanie metodą Cramera. */
        double m[3][3] = { { sAA, sAB, sA }, { sAB, sBB, sB }, { sA, sB, s1 } }, rhs[3] = { sEA, sEB, sE };
        double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
                   - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                   + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
        double sol[3];
        int k;
        for (k = 0; k < 3 && det != 0; k++) {
            double q[3][3];
            int a, b;
            for (a = 0; a < 3; a++)
                for (b = 0; b < 3; b++)
                    q[a][b] = b == k ? rhs[a] : m[a][b];
            sol[k] = (q[0][0] * (q[1][1] * q[2][2] - q[1][2] * q[2][1])
                    - q[0][1] * (q[1][0] * q[2][2] - q[1][2] * q[2][0])
                    + q[0][2] * (q[1][0] * q[2][1] - q[1][1] * q[2][0])) / det;
        }
        if (det != 0)
            out("zacc: regresja ox %d/1000 px, oy %d/1000 px, c %d/1000 Z16\r\n",
                (int)(sol[0] * 1000), (int)(sol[1] * 1000), (int)(sol[2] * 1000));
    }
    glDepthFunc(GL_LEQUAL);
    return 0;
}

static int run_gate(DWORD mult)
{
    static const GATECFG cfgs[] = {
        { "pusty",   0, 0, -1, 0 },
        { "zleq",    1, 2, GS_FULL, 100 },
        { "zoff",    0, 2, GS_FULL, 100 },
        { "zalw",    2, 2, GS_FULL, 100 },
        { "zwrite",  3, 2, GS_FULL, 100 },
        { "addleq",  1, 1, GS_FULL, 100 },
        { "addoff",  0, 1, GS_FULL, 100 },
        { "hb50",    1, 2, GS_HBAND, 50 },
        { "hb25",    1, 2, GS_HBAND, 25 },
        { "hb10",    1, 2, GS_HBAND, 10 },
        { "vb50",    1, 2, GS_VBAND, 50 },
        { "vb25",    1, 2, GS_VBAND, 25 },
        { "vb10",    1, 2, GS_VBAND, 10 },
        { "st50",    1, 2, GS_STRIPS, 50 },
        { "st25",    1, 2, GS_STRIPS, 25 },
        { "st10",    1, 2, GS_STRIPS, 10 },
        { "rc50",    1, 2, GS_RECT, 50 },
        { "rc25",    1, 2, GS_RECT, 25 },
        { "rc10",    1, 2, GS_RECT, 10 },
        { "vg50",    1, 2, GS_VGEOM, 50 },
        { "vg25",    1, 2, GS_VGEOM, 25 },
        { "vg10",    1, 2, GS_VGEOM, 10 },
        { "vb25off", 0, 2, GS_VBAND, 25 },
        { "vg25off", 0, 2, GS_VGEOM, 25 },
    };
    int i;

    glViewport(0, 0, g_w, g_h);
    glClearColor(0.125f, 0.19f, 0.25f, 1.0f);
    glClearDepth(1.0);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho(0, g_w, g_h, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glDisable(GL_CULL_FACE);
    for (i = 0; i < (int)(sizeof cfgs / sizeof cfgs[0]); i++) {
        TEST t;
        g_gc = cfgs[i];
        t.name = cfgs[i].name;
        t.frame = cfgs[i].shape < 0 ? f_clear : f_gate;
        t.z = 1;
        t.per_frame = cfgs[i].shape < 0 ? g_w * g_h : LAYERS * (g_w * g_h / 100) * (DWORD)cfgs[i].pct;
        t.pixels = 1;
        if (run_test(301 + i, &t, g_short ? 3 : 30 * mult) < 0)
            return -1;
    }
    mark(0);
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
    static const struct { const char *name; FILLCFG c; int layers; } fills[] = {
        { "pusty",   { 0, 0, 0, 0, 0, 0, 0 }, 0 },
        { "kolor",   { 0, 0, 0, 0, 0, 0, 0 }, 1 },
        { "z",       { 1, 0, 0, 0, 0, 0, 0 }, 1 },
        { "zodrz",   { 2, 0, 0, 0, 0, 0, 0 }, 1 },
        { "near1",   { 0, 1, GL_NEAREST, GL_NEAREST, 1.0f, 0, 0 }, 1 },
        { "lin1",    { 0, 1, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "lin4mip", { 0, 1, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 4.0f, 0, 0 }, 1 },
        { "lin4",    { 0, 1, GL_LINEAR, GL_LINEAR, 4.0f, 0, 0 }, 1 },
        { "tri1",    { 0, 1, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "lm",      { 0, 2, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q3",      { 1, 2, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "add",     { 0, 1, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 1, 0 }, 1 },
        { "q3add",   { 3, 1, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 1, 0 }, 1 },
        { "addat",   { 0, 1, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 1, 1 }, 1 },
        { "addz",    { 3, 1, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 1, 2 }, 1 },
        { "alpha",   { 3, 1, GL_LINEAR, GL_LINEAR, 1.0f, 2, 0 }, 1 },
        { "alphaadd",{ 3, 1, GL_LINEAR, GL_LINEAR, 1.0f, 3, 0 }, 1 },
        { "lmc",     { 0, 3, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "lmsw",    { 0, 4, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "lmsame",  { 0, 5, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q3c",     { 1, 3, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q3sw",    { 1, 4, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q31",     { 1, 1, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q3n",     { 1, 6, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q3m10",   { 1, 7, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q3m2",    { 1, 8, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
        { "q3l8",    { 1, 9, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, 1.0f, 0, 0 }, 1 },
    };
    int i;

    glViewport(0, 0, g_w, g_h);
    if (g_fill) {
        glClearColor(0.125f, 0.19f, 0.25f, 1.0f);
        glClearDepth(1.0);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0, g_w, g_h, 0, -1, 1);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glDisable(GL_CULL_FACE);
        for (i = 0; i < (int)(sizeof fills / sizeof fills[0]); i++) {
            TEST t;
            t.name = fills[i].name;
            t.frame = fills[i].layers ? f_fill : f_clear;
            t.z = fills[i].c.z != 0;
            t.per_frame = fills[i].layers ? LAYERS * g_w * g_h : g_w * g_h;
            t.pixels = 1;
            g_fc = fills[i].c;
            if (g_onetex && fills[i].c.tex != 1)
                continue;
            if (run_test(100 + i + 1, &t, g_short ? 3 : 30 * mult) < 0)
                return -1;
        }
        mark(0);
        return 0;
    }
    glClearColor(0.125f, 0.19f, 0.25f, 1.0f);
    glClearDepth(1.0);
    set_2d();
    for (i = 0; i < (int)(sizeof tests / sizeof tests[0]); i++)
        if (run_test(i + 1, &tests[i], g_short ? 3 : 30 * mult) < 0)
            return -1;
    mark(0);
    return 0;
}

/* Tibia 7.72: tekstura większa niż pbuffer, odtworzenie i ponowna kopia.
 * Test kanałów, alfa, zmian po obu stronach kopii oraz współdzielenia. */
static void pb_draw(void)
{
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2i(0, 0);
    glTexCoord2f(1, 0); glVertex2i(8, 0);
    glTexCoord2f(1, 1); glVertex2i(8, 8);
    glTexCoord2f(0, 1); glVertex2i(0, 8);
    glEnd();
}

static int run_pb(void)
{
    const int attrs[] = { WGL_DRAW_TO_PBUFFER_ARB, TRUE, WGL_SUPPORT_OPENGL_ARB, TRUE,
        WGL_DOUBLE_BUFFER_ARB, FALSE, WGL_ACCELERATION_ARB, WGL_FULL_ACCELERATION_ARB,
        WGL_COLOR_BITS_ARB, 24, WGL_ALPHA_BITS_ARB, 8, 0 };
    HPBUFFERARB pb = NULL;
    HDC dc = NULL;
    HGLRC rc = NULL;
    int fmt, i, result = -1;
    UINT count = 0;
    GLuint tex;
    DWORD data[64], pixel, green = 0xff00ff00, red = 0xff0000ff, blue = 0xffff0000;
#define PROC_ARB(type, name) type name = (type)(void (*)(void))wglGetProcAddress("wgl" #name "ARB")
    PROC_ARB(PFNWGLCHOOSEPIXELFORMATARBPROC, ChoosePixelFormat);
    PROC_ARB(PFNWGLCREATEPBUFFERARBPROC, CreatePbuffer);
    PROC_ARB(PFNWGLGETPBUFFERDCARBPROC, GetPbufferDC);
    PROC_ARB(PFNWGLRELEASEPBUFFERDCARBPROC, ReleasePbufferDC);
    PROC_ARB(PFNWGLDESTROYPBUFFERARBPROC, DestroyPbuffer);
#undef PROC_ARB
#define PB_CHECK(n, cond) do { if (!(cond)) { g_step = n; goto done; } } while (0)
    PB_CHECK(71, ChoosePixelFormat && CreatePbuffer && GetPbufferDC && ReleasePbufferDC && DestroyPbuffer);
    PB_CHECK(72, ChoosePixelFormat(g_dc, attrs, NULL, 1, &fmt, &count) && count == 1);
    pb = CreatePbuffer(g_dc, fmt, 4, 4, NULL);
    PB_CHECK(73, pb && (dc = GetPbufferDC(pb)) && (rc = wglCreateContext(dc)));
    PB_CHECK(74, wglShareLists(g_rc, rc) && wglMakeCurrent(dc, rc));
    glViewport(0, 0, 8, 8);
    glOrtho(0, 8, 0, 8, -1, 1);
    glClearColor(0, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    for (i = 0; i < 64; i++)
        data[i] = red;
    data[0] = 0;
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 8, 8, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    pb_draw();
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 4, 4);
    pb_draw();
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    PB_CHECK(75, data[0] == blue && data[1] == red && data[63] == red);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &green);
    pb_draw();
    glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, &pixel);
    PB_CHECK(76, pixel == green);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 4, 4);
    glClear(GL_COLOR_BUFFER_BIT);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, 4, 4);
    PB_CHECK(77, glGetError() == GL_NO_ERROR && wglMakeCurrent(g_dc, g_rc));
    glBindTexture(GL_TEXTURE_2D, tex);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    PB_CHECK(78, glGetError() == GL_NO_ERROR);
    for (i = 0; i < 64; i++)
        PB_CHECK(79, data[i] == ((i % 8 < 4 && i / 8 < 4) ? blue : red));
    glDeleteTextures(1, &tex);
    out("pbuffer RGBA8 OK\r\n");
    result = 0;
done:
    wglMakeCurrent(g_dc, g_rc);
    if (rc) wglDeleteContext(rc);
    if (dc) ReleasePbufferDC(pb, dc);
    if (pb) DestroyPbuffer(pb);
    return result;
#undef PB_CHECK
}

#include "glb32.inc"

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *a, *path = "C:\\TRIDTEST\\GLBENCH.TXT";
    int pb = 0;
    DWORD mult = 1;
    int code = 0;

    if ((a = next_arg(&p)))
        path = a;
    if ((a = next_arg(&p)))
        for (; *a; a++) {
            if (*a == 'w')
                pb = 1;
            else if (*a == 'f')
                g_full = 1;
            else if (*a == 'o')
                g_onetex = 1;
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
            else if (*a == 'p')
                g_fill = 1;
            else if (*a == 'm')
                g_mip = 1;
            else if (*a == 'b')
                g_mipbias = 1;
            else if (*a == 'y')
                g_mipunit1 = 1;
            else if (*a == 'l')
                g_dlight = 1;
            else if (*a == 'x')
                g_feat = g_stencil = 1;
            else if (*a == 'c')
                g_comb = 1;
            else if (*a == 'a')
                g_gate = g_fill = 1;
            else if (*a == 'q')
                g_zacc = 1;
            else if (*a == 'v')
                g_spr = 1;
            else if (*a == 'n')
                g_sky = g_fill = 1;
            else if (*a == 'd')
                g_degen = 1;
            else if (*a == 'e')
                g_guard = 1;
            else if (*a == 't')
                g_rot = 1;
            else if (*a == 'h')
                g_full = 1, g_bpp = 32;
            else if (*a == 'H')
                g_w = 1024, g_h = 768;
            else if (*a == 'A')
                g_alpha = 1;
            else if (*a == 'D')
                g_depth24 = 1;
            else if (*a == 'B')
                g_b32 = 1;
            else if (*a == 'E')
                g_inv = 1;
            else if (*a == 'G')
                g_inv = 2;
            else if (*a >= '1' && *a <= '9')
                mult = (DWORD)(*a - '0');
        }
    if (bench_open(path) < 0)
        ExitProcess(255);
    out("GLBENCH, mnoznik %lu, QPF %lu, pierscien %s\r\n", mult, bench_qpf(),
        bench_ring() ? "tak" : "nie");
    build_geometry();
    if (init() < 0 || (pb ? run_pb() : g_b32 ? run_b32() : g_inv ? (g_inv > 1 ? run_law() : run_inv()) : g_mip ? run_mip() : make_textures() < 0 ? -1 : g_dlight ? run_dlight() : g_feat ? run_feat() : g_comb ? run_comb() : g_gate ? run_gate(mult) : g_zacc ? run_zacc(mult) : g_spr ? run_sprites(mult) : g_sky ? run_sky(mult) : g_degen ? run_degen(mult) : g_guard ? run_guard(mult) : g_rot ? run_rot(mult) : run_all(mult)) < 0) {
        out("BLAD w kroku %d, GetLastError %lu, glGetError %04x\r\n", g_step, GetLastError(),
            g_rc ? glGetError() : 0);
        code = g_step ? g_step : 1;
    }
    cleanup();
    out("koniec, kod %d\r\n", code);
    bench_close();
    ExitProcess((UINT)code);
}
