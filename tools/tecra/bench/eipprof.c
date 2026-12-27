/*
 * EIPPROF.EXE: gdzie jest procesor w działającym programie (docs/46, etap 6). Kod własny.
 *
 *   EIPPROF plik_wyników NAZWA.EXE sekundy [plik_próbek]
 *
 * Podłącza się do programu jak debugger (tylko tak Windows 98 daje uchwyty cudzych wątków), co ok. 1 ms zatrzymuje na chwilę
 * jego pierwszy wątek i czyta EIP. Niczego w programie ani w układzie nie zmienia. Po pomiarze zapisuje wynik i czeka, aż program się skończy:
 * gdyby debugger wyszedł wcześniej, Windows zabiłby program. Program zamyka ten, kto go uruchomił.
 *
 * Wynik: moduły programu, liczba próbek, potem „adres liczba”. Adresy we wspólnym obszarze (0x80000000-0xBFFFFFFF: sterownik, DirectX, system) i poniżej
 * 16 MB (program) po 16 bajtów, pozostałe po 4 KB. Czyta to tools/tecra/nfs3/eipmap.py.
 *
 * plik_próbek: każda próbka osobno, 8 słów: µs od początku, EIP, ESP i pierwszych 5 słów ze stosu, które wyglądają na adresy kodu (0x400000-0x7FFFFFFF
 * albo 0xB0000000-0xBFFFFFFF, z najwyżej 96 słów). Z tego widać, kto czeka w KERNEL32 i co dzieje się w wolnych klatkach. Najwyżej 40 000 próbek.
 */
#include "bench.h"
#include <tlhelp32.h>
#include <mmsystem.h>

#define NHASH 16384u

#define NRAW 40000u

static DWORD (*g_raw)[8], g_nraw;
static HANDLE g_proc;
static LONGLONG g_t0;

/* Próbka z adresami ze stosu zatrzymanego wątku. */
static void raw(const CONTEXT *c)
{
    static DWORD st[96];
    DWORD *o, n = 0, i, got = 0;

    if (g_nraw >= NRAW)
        return;
    o = g_raw[g_nraw++];
    o[0] = us(now() - g_t0);
    o[1] = c->Eip;
    o[2] = c->Esp;
    if (!ReadProcessMemory(g_proc, (void *)c->Esp, st, sizeof st, &got))
        got = 0;
    for (i = 0; i < got / 4 && n < 5; i++)
        if ((st[i] >= 0x400000u && st[i] < 0x80000000u) || (st[i] >= 0xB0000000u && st[i] < 0xC0000000u))
            o[3 + n++] = st[i];
}

static void save_raw(const char *path)
{
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD w;

    if (f == INVALID_HANDLE_VALUE)
        return;
    WriteFile(f, g_raw, g_nraw * sizeof *g_raw, &w, NULL);
    CloseHandle(f);
}

static DWORD g_key[NHASH], g_cnt[NHASH], g_lost, g_n, g_failed;

static void count(DWORD eip)
{
    DWORD k = (eip >= 0x80000000u && eip < 0xC0000000u) || eip < 0x1000000u ? eip & ~15u : eip & ~0xFFFu, h = (k >> 4) * 2654435761u >> 18, i;

    if (!k)
        k = 1;
    for (i = 0; i < 64; i++, h = (h + 1) & (NHASH - 1)) {
        if (!g_key[h])
            g_key[h] = k;
        if (g_key[h] == k) {
            g_cnt[h]++;
            return;
        }
    }
    g_lost++;
}

static DWORD find(const char *name)
{
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32 pe;
    DWORD pid = 0;
    BOOL ok;

    if (s == INVALID_HANDLE_VALUE)
        return 0;
    pe.dwSize = sizeof pe;
    for (ok = Process32First(s, &pe); ok; ok = Process32Next(s, &pe)) {
        const char *b = pe.szExeFile, *q;
        for (q = b; *q; q++)
            if (*q == '\\')
                b = q + 1;
        if (!lstrcmpiA(b, name))
            pid = pe.th32ProcessID;
    }
    CloseHandle(s);
    return pid;
}

/* Moduły programu: podstawa, rozmiar, nazwa. */
static void modules(DWORD pid)
{
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pid);
    MODULEENTRY32 m;
    BOOL ok;

    if (s == INVALID_HANDLE_VALUE)
        return;
    m.dwSize = sizeof m;
    for (ok = Module32First(s, &m); ok; ok = Module32Next(s, &m))
        out("modul %08lx %08lx %s\r\n", (DWORD)m.modBaseAddr, m.modBaseSize, m.szModule);
    CloseHandle(s);
}

static void report(DWORD ms)
{
    DWORD i;

    out("probek %lu w %lu ms, nieudanych %lu, poza tablica %lu\r\n", g_n, ms, g_failed, g_lost);
    for (i = 0; i < NHASH; i++)
        if (g_cnt[i])
            out("%08lx %lu\r\n", g_key[i], g_cnt[i]);
    out("koniec\r\n");
    bench_close();
}

void WinMainCRTStartup(void)
{
    char *p = bench_args(), *res = next_arg(&p), *name = next_arg(&p), *secs = next_arg(&p), *rawp = next_arg(&p);
    DWORD limit = 0, pid, start = 0, reported = 0, first = 1;
    HANDLE thread = NULL;
    DEBUG_EVENT ev;

    for (; secs && *secs >= '0' && *secs <= '9'; secs++)
        limit = limit * 10 + (*secs - '0');
    if (!res || !name || !limit || limit > 120 || bench_open(res))
        ExitProcess(2);
    if (rawp && !(g_raw = VirtualAlloc(NULL, NRAW * sizeof *g_raw, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)))
        ExitProcess(4);
    pid = find(name);
    if (pid)
        modules(pid);
    if (!pid || !DebugActiveProcess(pid)) {
        out("nie ma programu albo nie da sie podlaczyc: %lu, blad %lu\r\nkoniec\r\n", pid, GetLastError());
        bench_close();
        ExitProcess(3);
    }
    timeBeginPeriod(1);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (;;) {
        if (WaitForDebugEvent(&ev, reported ? 1000 : 1)) {
            DWORD how = DBG_CONTINUE, end = 0;

            if (ev.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
                thread = ev.u.CreateProcessInfo.hThread;
                g_proc = ev.u.CreateProcessInfo.hProcess;
            } else if (ev.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
                /* Pierwszy punkt przerwania wstawia Windows przy podłączeniu; wszystko inne należy do programu. */
                if (first && ev.u.Exception.ExceptionRecord.ExceptionCode == EXCEPTION_BREAKPOINT) {
                    first = 0;
                    start = GetTickCount();
                    g_t0 = now();
                } else {
                    how = DBG_EXCEPTION_NOT_HANDLED;
                }
            } else if (ev.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
                end = 1;
            }
            ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, how);
            if (end) {
                if (!reported)
                    report(start ? GetTickCount() - start : 0);
                timeEndPeriod(1);
                ExitProcess(0);
            }
            continue;
        }
        if (thread && start && !reported) {
            static CONTEXT c;
            DWORD ok;

            c.ContextFlags = CONTEXT_CONTROL;
            if (SuspendThread(thread) == ~0u) {
                g_failed++;
            } else {
                ok = GetThreadContext(thread, &c);
                if (ok && g_raw)
                    raw(&c);
                ResumeThread(thread);
                if (ok)
                    g_n++, count(c.Eip);
                else
                    g_failed++;
            }
            if (GetTickCount() - start >= limit * 1000) {
                reported = 1;
                SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
                if (g_raw)
                    save_raw(rawp);
                report(GetTickCount() - start);
            }
        }
    }
}
