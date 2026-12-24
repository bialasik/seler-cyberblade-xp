/*
 * Nowy trid9910.dll, etap 1: pośrednik (proxy) HAL-a DirectDraw/Direct3D.
 *
 * Ładuje oryginalny HAL zapisany pod nazwą tri9910o.dll i przekazuje mu DriverInit.
 * Tryb z C:\TRIDTEST\HAL.INI ([hal] mode=, ustawia go agent), czytany raz, przy
 * pierwszym DriverInit; zmiana wymaga restartu (HAL zostaje w DDHELP.EXE):
 *   orig     tylko przekazuje wywołania (domyślny);
 *   measure  po DriverInit opakowuje callbacki oryginału i mierzy je (measure.c);
 *   new      jak measure, ale wybrane callbacki obsługuje nasz kod (newhal.c, docs/06);
 *            sekcja [new] w HAL.INI włącza grupy podmian; gdy oryginał jest w innej
 *            wersji niż opisana, pośrednik pracuje jak measure.
 * Kod własny, bez kodu Tridenta.
 *
 * Interfejs (docs/03-win98-driver-analysis.md): DirectDraw dostaje od trid9910.drv
 * strukturę DD32BITDRIVERDATA z nazwą DLL, punktem wejścia "DriverInit" i kontekstem,
 * po czym woła DWORD WINAPI DriverInit(DWORD dwContext). dwContext to wskaźnik 16:16
 * na wspólną strukturę sterownika (G).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "measure.h"
#include "newhal.h"

#define ORIGINAL_HAL "tri9910o.dll"
#define LOG_FILE "C:\\TRIDHAL.LOG"
#define MODE_FILE "C:\\TRIDTEST\\HAL.INI"

typedef DWORD (WINAPI *DRIVERINIT)(DWORD);

static HMODULE original;
static DRIVERINIT original_init;
static DWORD mode;                          /* TRIDEV_MODE_*; 0 = jeszcze nie czytany */

static const char *const mode_names[] = { "?", "orig", "measure", "new" };

static int log_on;                          /* [hal] log= w HAL.INI, domyślnie 0 */

/*
 * Linia do debuggera (DebugView, WDEB386), a przy log=1 także do C:\TRIDHAL.LOG. DriverInit
 * powtarza się przy każdym programie z DirectDraw, więc bez log=1 nic nie trafia na dysk.
 * Wyjątek: log_error, raz na załadowanie sterownika.
 */
static void log_line(const char *fmt, DWORD a, DWORD b, DWORD c, DWORD d)
{
    char buf[256];
    DWORD n, written;
    HANDLE h;

    n = (DWORD)wsprintfA(buf, fmt, a, b, c, d);
    OutputDebugStringA(buf);
    if (!log_on)
        return;
    h = CreateFileA(LOG_FILE, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    SetFilePointer(h, 0, NULL, FILE_END);
    WriteFile(h, buf, n, &written, NULL);
    CloseHandle(h);
}

/* Błąd startu: zapisany zawsze, ale tylko pierwszy. */
static void log_error(const char *fmt, DWORD a, DWORD b)
{
    static int done;
    int keep = log_on;

    if (!done++)
        log_on = 1;
    log_line(fmt, a, b, 0, 0);
    log_on = keep;
}

static DWORD read_mode(void)
{
    char m[16];

    log_on = GetPrivateProfileIntA("hal", "log", 0, MODE_FILE) != 0;
    GetPrivateProfileStringA("hal", "mode", "orig", m, sizeof m, MODE_FILE);
    if (!lstrcmpiA(m, "measure"))
        return TRIDEV_MODE_MEASURE;
    if (!lstrcmpiA(m, "new"))
        return TRIDEV_MODE_NEW;
    return TRIDEV_MODE_ORIG;
}

DWORD WINAPI DriverInit(DWORD context)
{
    DWORD result;
    int patched = 0;
    TRIDEV_RING *ring;

    if (!mode)
        mode = read_mode();
    if (!original_init) {
        original = LoadLibraryA(ORIGINAL_HAL);
        if (original)
            original_init = (DRIVERINIT)GetProcAddress(original, "DriverInit");
    }
    if (!original_init) {
        log_error("trid9910 proxy: brak " ORIGINAL_HAL " (modul %08lx, blad %lu)\r\n",
                  (DWORD)original, GetLastError());
        return 0;
    }
    if (mode == TRIDEV_MODE_NEW)
        new_pre_init(original);
    result = original_init(context);
    if (result && mode == TRIDEV_MODE_NEW) {
        int e = new_init(original, hal_mapsl(context));
        if (e < 0) {
            log_error("trid9910 proxy: tryb new niedostepny (%ld), pracuje jako measure\r\n",
                      (DWORD)e, 0);
            mode = TRIDEV_MODE_MEASURE;
        }
    }
    if (result && mode != TRIDEV_MODE_ORIG)
        patched = measure_patch(original, context);
    ring = measure_ring();
    if (ring) {
        ring->hal_mode = mode;
        __atomic_add_fetch(&ring->hal_inits, 1, __ATOMIC_RELAXED);
    }
    measure_event(TRIDEV_T_DRIVERINIT, context, result, mode, (DWORD)patched);
    log_line("trid9910 proxy: DriverInit(%08lx) = %08lx, tryb %s, opakowane %d\r\n",
             context, result, (DWORD)mode_names[mode], (DWORD)patched);
    if (mode == TRIDEV_MODE_NEW) {
        DWORD v = 0;
        long s = new_agpwc_state(&v);
        if (s)
            log_line("trid9910 proxy: agpwc %ld, MTRR1 base %08lx\r\n", (DWORD)s, v, 0, 0);
    }
    return result;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}
