/*
 * Nowy trid9910.dll, etap 1: pośrednik (proxy) HAL-a DirectDraw/Direct3D.
 *
 * Ładuje oryginalny HAL zapisany pod nazwą tri9910o.dll i przekazuje mu DriverInit.
 * Sprawdza łańcuch budowania na Windows 98 i jest punktem zaczepienia dla pomiarów
 * (opakowywanie callbacków przyjdzie później). Kod własny, bez kodu Tridenta.
 *
 * Interfejs (docs/03-analiza-sterownika-win98.md): DirectDraw dostaje od trid9910.drv
 * strukturę DD32BITDRIVERDATA z nazwą DLL, punktem wejścia "DriverInit" i kontekstem,
 * po czym woła DWORD WINAPI DriverInit(DWORD dwContext). dwContext to wskaźnik 16:16
 * na wspólną strukturę sterownika (G).
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define ORIGINAL_HAL "tri9910o.dll"
#define LOG_FILE "C:\\TRIDHAL.LOG"

typedef DWORD (WINAPI *DRIVERINIT)(DWORD);

static HMODULE original;
static DRIVERINIT original_init;

/* Dopisuje linię do C:\TRIDHAL.LOG i do debuggera (DebugView, WDEB386). */
static void log_line(const char *fmt, DWORD a, DWORD b)
{
    char buf[256];
    DWORD n, written;
    HANDLE h;

    n = (DWORD)wsprintfA(buf, fmt, a, b);
    OutputDebugStringA(buf);
    h = CreateFileA(LOG_FILE, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    SetFilePointer(h, 0, NULL, FILE_END);
    WriteFile(h, buf, n, &written, NULL);
    CloseHandle(h);
}

DWORD WINAPI DriverInit(DWORD context)
{
    DWORD result;

    if (!original_init) {
        original = LoadLibraryA(ORIGINAL_HAL);
        if (original)
            original_init = (DRIVERINIT)GetProcAddress(original, "DriverInit");
    }
    if (!original_init) {
        log_line("trid9910 proxy: brak " ORIGINAL_HAL " (modul %08lx, blad %lu)\r\n",
                 (DWORD)original, GetLastError());
        return 0;
    }
    result = original_init(context);
    log_line("trid9910 proxy: DriverInit(%08lx) = %08lx\r\n", context, result);
    return result;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}
