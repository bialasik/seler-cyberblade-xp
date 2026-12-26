/* Wgrywanie tekstur przez DirectDraw Blt z pamięci systemowej bez zatrzymywania układu (opcja texblt, docs/46 etap 2).
 *
 * Oryginał przed taką kopią opróżnia cały potok. Tu kopiujemy sami, gdy celu nie używa żadna lista, która jeszcze czeka
 * (reguły z texup.h). Gdy używa, a gra zapisuje całą teksturę, nowa treść trafia w wolne miejsce, a tekstura dostaje nowy
 * adres: narysowane już listy czytają stare miejsce, następne nowe. Wolne miejsca to właściwa pamięć tekstury (dom), jeśli
 * akurat w niej nie mieszka, i pula w pamięci karty. DirectDraw o puli nie wie, więc zanim ktokolwiek poza układem dotknie
 * pamięci tekstury (Lock, inne Blt, klucz koloru, koniec kontekstu), tb_home odsyła ją do domu z aktualną treścią.
 *
 * Sama logika, bez Windows i bez układu: hal/tests/texuptest.c sprawdza ją na Macu. */
#ifndef TEXBLT_H
#define TEXBLT_H

#include "texup.h"

#ifndef TB_PAGE                     /* test zmniejsza, żeby miejsca często brakowało */
#define TB_PAGE  4096u
#define TB_PAGES 64u                /* pula: 256 KB */
#define TB_RES   32u                /* najwięcej tekstur naraz w puli */
#endif

typedef struct TBOPS {
    int (*next)(void *u);                   /* czeka na uruchomioną listę i uruchamia następną; poprawia running; 0: nie da się */
    int (*drain)(void *u);                  /* kończy wszystkie listy, także bieżącą; poprawia list i running; 0: nie udało się */
    void (*move)(void *u, uintptr_t entry, uint8_t *bits);  /* wpis tekstury dostaje nowy adres */
    int (*alive)(void *u, uintptr_t entry, void *key, uint8_t *home);   /* powierzchnia nadal ma pamięć home i ten wpis */
} TBOPS;

/* Tekstura, która mieszka w puli. */
typedef struct TBRES {
    uintptr_t entry;                /* 0: wolny rekord */
    void *key;                      /* powierzchnia DirectDraw */
    uint8_t *home;                  /* jej właściwa pamięć */
    uint32_t home_used;             /* ostatnia lista, która używa home */
    uint32_t page, npages;
    uint32_t bytes, pitch, rows;
    uint32_t stamp;                 /* lista, przy której ostatnio ją wgrano */
    int copy;                       /* kopia w RAM-ie zgodna z treścią w puli */
} TBRES;

/* Jedno wgranie. bits i pitch: właściwa pamięć celu; at: przesunięcie prostokąta od początku tekstury. */
typedef struct TBUP {
    uintptr_t entry;                /* wpis tekstury; 0: nie wolno jej przenosić */
    void *key;
    uint8_t *bits;
    uint32_t pitch, width, height;  /* cała tekstura; width w bajtach */
    uint32_t at, bytes, rows;
    const uint8_t *src;
    uint32_t sp;
} TBUP;

/* W miejscu, przeniesiona, w tym po czekaniu; odesłane do domu dla miejsca w puli i na żądanie; oddane oryginałowi. */
enum { TB_INPLACE, TB_MOVED, TB_WAITED, TB_EVICTED, TB_HOMED, TB_LEFT, TB_NCOUNT };

typedef struct TEXBLT {
    uint8_t *pool, *ram;            /* pula w pamięci karty i kopia jej treści w RAM-ie */
    uint32_t npages;                /* 0: bez puli */
    TBRES res[TB_RES];
    uint8_t owned[TB_PAGES];        /* 1: na stronie mieszka tekstura */
    uint32_t used[TB_PAGES];        /* ostatnia lista, która używa strony, na której już nikt nie mieszka */
    uint32_t nres;
    uint32_t forced, moved;         /* odesłania na żądanie i przeprowadzki od tb_reset */
    uint32_t n[TB_NCOUNT];
} TEXBLT;

/* Zapomina mieszkańców bez zmiany ich wpisów. list: do tej listy włącznie pula może być w użyciu. */
void tb_reset(TEXBLT *b, uint8_t *pool, uint8_t *ram, uint32_t npages, uint32_t list);
/* 1: wgrane; 0: zrobi to oryginał (tekstura jest wtedy w domu). Wcześniej tu_lists i t->running. */
int tb_upload(TEXBLT *b, TEXUP *t, const TUOPS *tu, const TBOPS *ops, void *u, const TBUP *q);
/* Do domu z aktualną treścią; key NULL: wszystkie. Wcześniej tu_lists i t->running. */
void tb_home(TEXBLT *b, TEXUP *t, const TUOPS *tu, const TBOPS *ops, void *u, void *key);
/* Powierzchnia znika albo straciła pamięć: jej miejsce w puli wraca bez kopiowania; key NULL: wszystkie. */
void tb_forget(TEXBLT *b, TEXUP *t, const TBOPS *ops, void *u, void *key);
/* Układ albo oryginał zmienił treść tekstury w puli (TEXBLT): kopia w RAM-ie nieaktualna. */
void tb_touch(TEXBLT *b, uintptr_t entry);

static inline TBRES *tb_find(TEXBLT *b, void *key)
{
    uint32_t i;

    for (i = 0; b->nres && i < TB_RES; i++)
        if (b->res[i].entry && b->res[i].key == key)
            return &b->res[i];
    return 0;
}

#endif
