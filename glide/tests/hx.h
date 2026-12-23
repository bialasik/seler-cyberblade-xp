/* Warstwa programów testowych RetroGPU dla Win32 (te same nazwy co ich tests/shim/hx.h):
 * wpisy do pliku, obrazy PPM na dysk, bez emulatora. */
#ifndef HX_H
#define HX_H
#include <windows.h>
#include <stdint.h>

enum { HX_PASS = 0, HX_FAIL = 1, HX_INIT_FAILED = 2, HX_EXCEPTION = 3, HX_BAD_ARGS = 4 };

typedef struct {
    int frames, capture, bench, fail, hang, crash;
    const char *glide, *out;
    int noexit;
    int mix;                    /* --mix=N: co wyłączyć albo zagęścić w t40 */
} hx_args_t;
extern hx_args_t hx_args;

void hx_init(int argc, char **argv, const char *prog);
void hx_log(const char *fmt, ...);
void hx_test(const char *name, int pass, const char *fmt, ...);
void hx_stat(const char *fmt, ...);
void hx_done(int code);
int  hx_failures(void);
int  hx_save_ppm(const char *name, int w, int h, const uint8_t *rgb);
int  hx_snap_screen(const char *name);
#endif
