/*
 * GPUWD.EXE: strażnik układu podczas dowolnej gry (OpenGL przez nasz ICD). Gdy lista komend stanie, zapisuje
 * rejestry i resetuje silnik, więc gra i Windows idą dalej. Uruchamiać przed grą, w tle:
 *
 *   START /M C:\TRIDTEST\GPUWD.EXE plik_wyników sekundy [limit_ms]
 *   GPUWD.EXE check     kod 0, gdy strażnik działa (sprawdzić przed startem gry), inaczej 1
 *   GPUWD.EXE stop      kończy strażnika; 0: skończył i dopisał podsumowanie, 1: nie działał
 *
 * Bez „stop” kończy się sam po podanym czasie. Lista stoi, gdy przez limit (domyślnie 1000 ms, odczyty co 50 ms, po 20
 * prób) układ ani razu nie był bezczynny, adres i długość listy (0x2350, 0x234C) się nie zmieniły, a na koniec przez
 * 100 ms ciągłego odczytu nic się w nim nie dzieje (gpu_stuck w gpureset.h). Długa lista postojem nie jest.
 * Dłuższy limit jest na próby resetu w samym ICD (gl/hang.c): strażnik ma wtedy zadziałać dopiero, gdy tamten zawiedzie.
 * Przy D3D i gdy ekran ma DOS, nic nie robi. Bez CRT. Kod własny.
 */
#include "bench.h"
#include "gpureset.h"

#define EV_NAME "TridGpuWd"             /* istnieje, dopóki strażnik działa; ustawione: koniec */

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* „check” i „stop” dla działającego strażnika. */
static int control(int stop)
{
    HANDLE e = OpenEventA(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, EV_NAME);
    int i;

    if (!e)
        return 1;
    if (stop)
        SetEvent(e);
    CloseHandle(e);
    for (i = 0; stop && i < 100; i++) {
        Sleep(50);
        e = OpenEventA(SYNCHRONIZE, FALSE, EV_NAME);
        if (!e)
            return 0;
        CloseHandle(e);
    }
    return stop ? 2 : 0;
}

static DWORD num(const char *s)
{
    DWORD v = 0;

    for (; s && *s >= '0' && *s <= '9'; s++)
        v = v * 10 + (DWORD)(*s - '0');
    return v;
}

static int watch(void)
{
    static const WORD reg[9] = { 0x2120, 0x2370, 0x2800, 0x2350, 0x234C, 0x2138, 0x2140, 0x2124, 0x281C };
    char *a = bench_args();
    const char *file = next_arg(&a), *s = next_arg(&a), *l = next_arg(&a);
    DWORD secs = num(s), limit = l ? num(l) : 1000, t0, seen[2] = { 0, 0 }, r[9];
    int n = 0, hangs = 0, failed = 0, i;
    HANDLE end;

    if (file && !s && (same(file, "check") || same(file, "stop")))
        return control(file[0] == 's');
    if (!file || !secs || !limit)
        return 2;
    end = CreateEventA(NULL, TRUE, FALSE, EV_NAME);
    if (!end || GetLastError() == ERROR_ALREADY_EXISTS)
        return 5;
    if (bench_open(file) < 0)
        return 3;
    SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (t0 = GetTickCount(); GetTickCount() - t0 < secs * 1000 && failed < 3;) {
        int idle = 0;

        if (WaitForSingleObject(end, 50) == WAIT_OBJECT_0)
            break;
        if (!gpu && !gpu_open())
            continue;               /* nikt jeszcze nie użył DirectDraw */
        for (i = 0; i < 20 && !idle; i++)
            idle = gpu_idle();
        if (idle || gpu->d3d_contexts || gpu_lost() || gpu_rd(0x2350) != seen[0] || gpu_rd(0x234C) != seen[1]
            || gpu_rd(0x2800) == TRIDICD_ENG_OFF) {
            seen[0] = gpu_rd(0x2350);
            seen[1] = gpu_rd(0x234C);
            n = 0;
            continue;
        }
        if (++n < (int)(limit / 50))
            continue;
        n = 0;
        if (!gpu_stuck())
            continue;
        for (i = 0; i < 9; i++)
            r[i] = gpu_rd(reg[i]);
        gpu_reset();
        Sleep(2);
        i = gpu_reset();
        failed += !i;
        hangs++;
        out("%lu ms: stoi: 2120 %08lx 2370 %08lx 2800 %08lx, lista %08lx dlugosc %08lx, 2D cel %08lx rozmiar %08lx"
            " komenda %08lx, 281c %08lx; reset %s\r\n", GetTickCount() - t0, r[0], r[1], r[2], r[3], r[4], r[5],
            r[6], r[7], r[8], i ? "pomogl" : "BEZ SKUTKU");
    }
    if (!gpu)
        out("brak bloku HAL-a: nie bylo czego pilnowac (tryb new?)\r\n");
    out("koniec: %d zawieszen, resetow bez skutku %d, %lu s\r\n", hangs, failed, (GetTickCount() - t0) / 1000);
    bench_close();
    CloseHandle(end);
    return 0;
}

void WinMainCRTStartup(void)
{
    ExitProcess((UINT)watch());
}
