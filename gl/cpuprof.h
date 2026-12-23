/* W4.0: profil CPU ścieżki tablic (cpuprof=1, cpuprof.c). */
#ifndef CPUPROF_H
#define CPUPROF_H
struct __GLcontextRec;
void cpuprof_init(PROC *table, int n, PROC drawel);     /* podmiana glDrawElements w tablicy ICD */
PROC cpuprof_proc(const char *name, PROC p);            /* Lock/Unlock z DrvGetProcAddress */
void cpuprof_context(struct __GLcontextRec *ctx);           /* po _tnl_CreateContext */
void cpuprof_pipeline(struct __GLcontextRec *ctx);          /* przed każdym RunPipeline */
void cpuprof_pipe_time(unsigned long long t);
void cpuprof_log(void);

/* Liczniki części ICD (hwtri.c, hw.c), tylko przy cpuprof=1. */
enum { CPX_TRI, CPX_ROOM, CPX_START, CPX_BUF, CPX_REASONS, CPX_BLEND, CPX_TEX, CPX_REGS,
       CPX_VIEW, CPX_REST, CPX_TEXVAL, CPX_TEXSYNC, CPX_N };
extern unsigned long long cpx_t[CPX_N];
extern DWORD cpx_n[CPX_N];
#define CPX_BEGIN(v) unsigned long long v = __builtin_expect(tgl_cfg.cpuprof, 0) ? tgl_tsc() : 0
#define CPX_END(v, i) do { if (__builtin_expect(tgl_cfg.cpuprof, 0)) { cpx_t[i] += tgl_tsc() - (v); cpx_n[i]++; } } while (0)
#endif
