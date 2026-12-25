/* Wspólne dla stron zakładki (tridcfg.c, glidepg.c): opcje w plikach INI i budowanie okna w pamięci. */
#ifndef TRIDCFG_H
#define TRIDCFG_H

#define _WIN32_IE 0x0300                /* PROPSHEETPAGEA w wersji 1 (comctl32 z Win95/98) */
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>

#define TGL_INI   "C:\\TRIDTEST\\TRIDGL.INI"
#define HAL_INI   "C:\\TRIDTEST\\HAL.INI"
#define GLIDE_INI "C:\\TRIDTEST\\GLIDE.INI"

/* F_GL: TRIDGL.INI [gl], F_HAL: HAL.INI (po restarcie Windows), F_GAME: HAL.INI (od następnego
 * startu gry), F_REG: tConfig, F_GLIDE: GLIDE.INI [glide] */
enum { F_GL, F_HAL, F_GAME, F_REG, F_GLIDE };

struct opt {
    int file;
    const char *sec, *key;
    int on, off, def;                   /* wartości INI dla zaznaczonego i pustego pola; domyślna */
    const WCHAR *label, *help;
};

/* Wartość równa domyślnej jest usuwana z INI. *_write zwracają 1, gdy coś się zmieniło. */
int opt_read(const struct opt *o);
int opt_write(const struct opt *o, int checked);
int ini_write(const char *file, const char *sec, const char *key, int v, int def);
void set_text(HWND w, const WCHAR *s);

#define PAGE_W 252
#define PAGE_H 226
#define CLS_BUTTON 0x80
#define CLS_STATIC 0x82
#define CLS_COMBO  0x85
#define NO_ID      0xFFFF

/* Szablon strony w buf; potem kolejne pola. cls: CLS_*, a przy NULL w text klasa z nazwy. */
void tpl_begin(WORD *buf, const WCHAR *title);
void tpl_item(DWORD style, int x, int y, int cx, int cy, int id, int cls, const WCHAR *text);
void tpl_class(DWORD style, int x, int y, int cx, int cy, int id, const WCHAR *cls);

/* glidepg.c */
LPCDLGTEMPLATE glide_template(void);
INT_PTR CALLBACK glide_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp);

#endif
