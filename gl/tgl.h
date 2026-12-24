/*
 * tridgl.dll: wspólne deklaracje warstwy ICD i kontekstu Mesy.
 *
 * Etap G0 (docs/07-opengl.md): rysowanie programowe Mesy (swrast) do pamięci,
 * wyświetlanie przez GDI. Tryb "null" pomija rasteryzację i Clear, żeby zmierzyć
 * koszt rdzenia (API, vbo, tnl, budowa wierzchołków) bez kosztu pikseli.
 */
#ifndef TGL_H
#define TGL_H

#include <windows.h>

#ifndef TGL_DIR
#define TGL_DIR "C:\\TRIDTEST"
#endif
#define TGL_INI TGL_DIR "\\TRIDGL.INI"
#define TGL_LOG TGL_DIR "\\TRIDGL.LOG"

/* Opis formatu pikseli widziany przez opengl32 i przez nasz kontekst. */
struct tgl_pf {
    int color;      /* bity koloru: 16 albo 32 */
    int alpha;      /* bity alfa w buforze koloru */
    int depth;      /* bity Z */
    int stencil;    /* bity szablonu */
    int db;         /* podwójne buforowanie */
    int offscreen; /* pbuffer RGBA8 w RAM */
};

void tgl_pb_init(HINSTANCE inst);
int tgl_pb_format(HWND w, struct tgl_pf *pf);
PROC tgl_wgl_proc(const char *name);
void tgl_drop_window(HWND w);

struct tgl_cfg {
    int log;        /* 1 = log wywołań Drv* do TGL_LOG */
    int earlyclear; /* pełny Clear do wolnego układu przed pierwszym trójkątem */
    int nokick;     /* diagnostyka: listy bez wysyłania do układu (koszt CPU, obraz czarny) */
    int coverage;   /* 1 = pole i oczekiwanie, 2 = narożniki UV, 3 = próbki Z16,
                     * 4 = trójkąty warte pasów pionowych (texstrip.h, docs/41) */
    int frametimes; /* 1 = czasy między SwapBuffers do logu po zakończeniu pomiaru */
    int null;       /* 1 = bez rasteryzacji, bez Clear i bez wyświetlania */
    int hw;         /* 1 = dostęp do układu przez HAL (G2: na razie tylko test przy otwarciu) */
    int vram;       /* 1 = bufory okien jako powierzchnie DirectDraw w pamięci karty (G3) */
    int tri;        /* 1 = trójkąty rysuje układ przez listy komend (G4) */
    int dither;     /* 1 = dithering w układzie, gdy GL_DITHER; domyślnie 0 (G5: szybciej z alphazero) */
    int listkb;     /* co ile KB sprawdzamy, czy uruchomić listę */
    int tex;        /* 1 = tekstury w pamięci karty i teksturowanie w układzie (G4b) */
    int tex32;      /* 1 = tekstury bez rozmiaru (GL_RGB, GL_RGBA) w 32 bitach, 0 = w 16 */
    int lclear;     /* 1 = Clear silnikiem 2D w liście ICD (G5), 0 = przez Blt HAL-a */
    int lpresent;   /* 1 = SwapBuffers w oknie: kopia na ekran w liście ICD (G5), 0 = Blt HAL-a */
    int vreuse;     /* 1 = trójkąt dzielący krawędź z poprzednim wysyła jeden nowy wierzchołek (G5) */
    int cmdreuse;   /* 1 = kontynuacja identycznej komendy w obrębie listy */
    int alphazero;  /* pomijanie całkowicie przezroczystych fragmentów przy mieszaniu */
    int alphaclip;  /* 1 = obcinanie dużych sprite’ów do otoczki niezerowej alfy, 2 = obrys jako
                     * nożyczki układu bez nowych wierzchołków (domyślnie, W2.1), 3 = pasy alfy */
    int alphacut;   /* z alphazero: pomijanie też fragmentów z alfa <= alphacut/255 (zmienia
                     * obraz, domyślnie 0) */
    int lazy;       /* lista rośnie, dopóki układ pracuje (G5) */
    int lodfix;     /* 1 = poprawka LOD do reguły OpenGL (układ zaniża lambda, docs/09) */
    int lazyfinish; /* glFlush, glFinish i kopia na ekran bez czekania na układ, ICD najwyżej
                     * klatkę przed układem, zaległą listę uruchamia wątek, gdy układ stanie
                     * (odstępstwo od specyfikacji glFinish, domyślnie 0) */
    int zalways;    /* próba: test Z ALWAYS bez zapisu zamiast wyłączonego testu */
    int zmargin;    /* zskip: zapas Z w jednostkach 1/65535 (domyślnie 8) */
    int cpuprof;    /* W4.0: profil CPU ścieżki tablic (cpuprof.c), tylko przy log=1 */
    int grid;       /* diagnostyka: próbki obrazu przy SwapBuffers do GRID.BIN (surf.c) */
    DWORD fullshot[16];     /* przy grid: numery klatek (jak w GRID.BIN) z pełnym zrzutem
                             * tylnego bufora do C:\TRIDTEST\Fnnnnn.RAW (piksele bufora, wiersze od góry) */
    int nfullshot;
    int delayus;    /* diagnostyka: aktywne czekanie przy każdym SwapBuffers (µs), do wyrównania
                     * szybkości przebiegów przy porównaniu obrazu */
    int zskip;      /* W2.3: 1 = liczniki dowodów przejścia testu Z (granice w RAM),
                     * 2 = cały trójkąt, 4 = pasy Z16, 3 i 5 dodatkowo kontrola VRAM */
    int frontsort;  /* grupy nieprzezroczyste z dwiema teksturami bliższe najpierw */
    int guard;      /* W4.1: trójkąty wychodzące za boki viewportu bez obcinania (pas ochronny,
                     * domyślnie 1, 0 wyłącza) */
    int guardlim;   /* granica pasa w pikselach: -guardlim … guardlim-1 */
    int sgis;       /* 1: GL_SGIS_multitexture w GL_EXTENSIONS (wrappery w icd.c są zawsze) */
    int texstage;   /* 1 (domyślnie): zmiana tekstury w użyciu kopią 2D w liście (hwtex.c), 0: czekanie */
    int agptex;     /* 1 (domyślnie): w 16 bpp tekstury w AGP po zapełnieniu pamięci karty (docs/09),
                     * w 32 bpp najpierw w AGP (docs/42); 2: diagnoza, zawsze najpierw AGP; 3:
                     * diagnoza, najpierw AGP dla tekstur z jednym poziomem (docs/38); 4: zawsze
                     * najpierw karta; 0: bez AGP */
    int bgdefer;    /* W3.1: tło Z=1 po pełnym Clear Z16 zbierane i wysyłane po zasłaniającym świecie
                     * (domyślnie 1, 0 wyłącza) */
    int flip;       /* 1 = SwapBuffers w pełnym ekranie przez zmianę początku obrazu (G5) */
    int flipbufs;   /* 2 = dwa bufory Flipu, 3 = potrójny bufor (docs/09) */
    int z16;        /* 1 = w 32 bpp tylko formaty z buforem Z 16 bit, bez szablonu (docs/42) */
    int zslice;     /* 2, 4, 8, 16: bufor Z24S8 dzielony na tyle plastrów, prawdziwe czyszczenie co
                     * tyle pełnych Clear Z do 1 (docs/42); 0 (domyślnie): wyłączone. Zmniejsza
                     * dokładność Z o 1-4 bity */
    int texstrip;   /* pasy pionowe dla tekstur w poprzek ekranu (texstrip.h, docs/41): 1 = tylko
                     * trójkąty z jedną teksturą, 2 = także z dwiema, 0 = wyłączone; domyślnie 1 */
    int sqclip;     /* 1 = obcinanie trójkątów do kwadratu tekstury z czarnym brzegiem przy
                     * mieszaniu, w którym czerń nic nie zmienia (światła dynamiczne, docs/09).
                     * 2 = dodatkowo obrys RGB dla dużych trójkątów bez mipmap */
    int sync2d;     /* 1 (domyślnie): trójkąty poza ekranem przed operacjami 2D w liście i po nich (docs/43,
                     * „Zawieszenia układu”): bez nich pojedynczy trójkąt po zmianie tekstury albo Clear
                     * potrafi się narysować ze stanem następnych, a układ czasem staje; do tego po kopii do
                     * tekstury jej rejestry jeszcze raz (tgl_tex_copies); 0: bez tego, do porównań */
};

extern struct tgl_cfg tgl_cfg;

void tgl_log(const char *fmt, ...);

/* icd.c */
int  tgl_pf_count(HDC hdc);
int  tgl_pf_get(HDC hdc, int index, struct tgl_pf *out);   /* index od 1 */
int  tgl_window_pf(HDC hdc);                               /* 0 = nieustawiony */

/* swctx.c: kontekst jest nieprzezroczysty dla icd.c */
struct tgl_ctx;
struct tgl_ctx *tgl_ctx_create(HDC hdc, const struct tgl_pf *pf);
void tgl_ctx_destroy(struct tgl_ctx *c);
int  tgl_ctx_make_current(struct tgl_ctx *c, HDC hdc);     /* c == NULL: odłącz */
int  tgl_ctx_share(struct tgl_ctx *from, struct tgl_ctx *to);
int  tgl_ctx_copy(struct tgl_ctx *src, struct tgl_ctx *dst, UINT mask);
int  tgl_swap(HDC hdc);
void tgl_forget_window(HWND hwnd);

/* surf.c: obiekt DirectDraw procesu (IDirectDraw7, DDSCL_NORMAL) z licznikiem odwołań;
 * pierwsze utworzenie w systemie wywołuje DriverInit HAL-a. tgl_dd_acquire zwiększa licznik
 * zawsze (także przy błędzie, wtedy zwraca 0), więc każde wywołanie wymaga tgl_dd_release. */
void  tgl_surf_init(void);                  /* DllMain */
int   tgl_dd_acquire(void);
void  tgl_dd_release(void);
void  tgl_surf_flip_off(void);              /* przed odłączeniem MMIO: powrót na pulpit */

/* hw.c: dostęp do układu przez blok TRIDICD naszego HAL-a (hal/tridicd.h) */
#define TGL_HW_OK       0
#define TGL_HW_NONE     (-1)    /* brak bloku albo HAL nie w trybie new */
#define TGL_HW_D3D      (-2)    /* silnik u kontekstu D3D oryginału */
#define TGL_HW_LOST     (-3)    /* Windows w tle albo pamięć VGA u DOS-a */
#define TGL_HW_TIMEOUT  (-4)    /* układ nie wrócił do bezczynności */
void  tgl_hw_init(void);                    /* DllMain */
int   tgl_hw_open(void);                    /* 1: układ dostępny */
void  tgl_hw_close(void);
int   tgl_hw_enter(void);                   /* TGL_HW_OK: Win16Mutex wzięty, silnik nasz */
void  tgl_hw_leave(void);
DWORD tgl_hw_rd(DWORD reg);
void  tgl_hw_wr(DWORD reg, DWORD v);
int   tgl_hw_fb(DWORD *base, DWORD *size);  /* adres liniowy i rozmiar pamięci karty */
unsigned long long tgl_cyc_ms(void);         /* cykle RDTSC na milisekundę (0: nieznane) */
DWORD tgl_hw_cmd2d_extra(void);             /* bity 16 i 17 słowa komendy 2D (z G+0x5E) */
/* Flip w pełnym ekranie (G5, surf.c). tgl_flip_wait: zapis 0x216C z listy uruchomiony, przed
 * następną listą tgl_list_idle czeka na 0x2120 bit 2 (zmiana przyjęta). */
extern volatile int tgl_flip_wait;
extern int tgl_flip_bufs;          /* buforów Flipu: 2 albo 3 (surf.c) */
extern int tgl_frame_cclear;
extern float tgl_frame_oparea;   /* pole trójkątów nieprzezroczystych w klatce (px) */
void tgl_list_flip_after(DWORD off);  /* Flip po klatce przez CPU (hw.c) */
void tgl_flip_watch(void);
int   tgl_hw_novsync(int on);               /* CR51 bit 2: 1 włącza (zapamiętuje stan), 0 przywraca */
int   tgl_hw_set_start(DWORD off);          /* początek obrazu przez MMIO i czekanie na przyjęcie */

/* hw.c: listy komend ICD w buforach AGP oryginału (G4, docs/07). Lista jest jedna na proces:
 * tgl_list.p to miejsce następnego słowa, tgl_list.end granica (z zapasem). Kto zaczyna
 * pisać do świeżej listy (tgl_list.fresh), wysyła najpierw pełny stan. */
struct tgl_list {
    DWORD *p, *end;             /* end: następne sprawdzenie (co listkb), cap: koniec odcinka */
    DWORD *cap;
    DWORD *base;
    int fresh;                  /* TGL_LIST_NEW: lista pusta od ostatniego uruchomienia, stan od nowa;
                                 * TGL_LIST_2D: przed następnym trójkątem trójkąt poza ekranem (sync2d) */
    DWORD serial;               /* rośnie z każdą nową listą (odcinkiem) */
    void *owner;                /* kontekst, którego stan jest w tej liście */
    int ok;                     /* bufory przydzielone */
    DWORD *p2d;                 /* koniec ostatniej operacji 2D w tej liście albo miejsce pierwszego trójkąta po
                                 * niej (gdy stan poszedł zaraz za nią); NULL: brak */
    int lone;                   /* między dwiema operacjami 2D był jeden trójkąt (do licznika) */
    DWORD tri_cmd;              /* trójkąt ostatniego wysłanego stanu: komenda, */
    int tri_vw, tri_w;          /* słów na wierzchołek i szerokość celu */
};
#define TGL_LIST_NEW    1
#define TGL_LIST_2D     2
extern struct tgl_list tgl_list;
/* Rośnie przy każdym potwierdzonym końcu pracy układu (tgl_list_idle): tekstura użyta przy
 * tej samej wartości może być jeszcze czytana przez układ. */
/* Epoki list: tgl_list_epoch to numer listy, która jest teraz zapisywana (rośnie przy każdym
 * uruchomieniu), tgl_done_epoch: wszystkie listy o numerze mniejszym układ już skończył.
 * Nie są zerowane przy zamknięciu list. */
extern DWORD tgl_list_epoch, tgl_done_epoch;
int   tgl_list_open(void);                  /* 1: są bufory list */
void  tgl_list_close(void);
void  tgl_list_after_clear(void);
int   tgl_list_flush(void);                 /* uruchamia zapisaną część; TGL_HW_* */
int   tgl_list_idle(DWORD ms);              /* czeka na koniec list, 2D i kolejki; 0 = bezczynny */
int   tgl_list_room(DWORD words);           /* miejsce na words słów, w razie potrzeby flush */
int   tgl_list_room_big(DWORD words);       /* to samo ponad próg listkb (do końca odcinka) */
int   tgl_list_kick_idle(void);
void  tgl_list_cut_flip(void);              /* w liście jest zapis 0x216C: koniec listy */             /* uruchamia zapisaną część tylko w bezczynny układ */
/* lazyfinish: po SwapBuffers lista przechodzi do wątku, który uruchomi ją, gdy układ stanie.
 * Każde wejście do kodu, który czyta albo pisze tgl_list, zabiera ją najpierw z powrotem. */
extern volatile LONG tgl_kq;                /* 0 lista u wątku gry, 1 u wątku uruchamiającego, 2 uruchamia */
void  tgl_list_take_slow(void);
static inline void tgl_list_take(void)
{
    if (tgl_kq)
        tgl_list_take_slow();
}
void  tgl_list_handoff(void);               /* koniec SwapBuffers */
void  tgl_list_sync(void);                  /* lista do układu i koniec jego pracy */
/* Pakiet zapisu jednego rejestru w liście (docs/03): 0x7F88_iiiF, iii = (reg - 0x2000) / 4. */
#define TGL_REG(r)  (0x7F88000Fu | (((DWORD)(r) - 0x2000u) / 4u) << 4)
/* Słowo celu albo źródła silnika 2D (0x2150, 0x2154): offset/16 w karcie, pitch/16 od bitu 22. */
#define TGL_SURF2D(off, pitch)  ((DWORD)(off) >> 4 | (DWORD)(pitch) >> 4 << 22)
/* Format piksela w słowie komendy 2D (0x2124 bity 8-15): 1 = 16 bpp, 2 = 32 bpp. Należy do
 * operacji, nie do trybu ekranu (tak liczą go HAL i ICD Tridenta 6077, docs/42). */
#define TGL_FMT2D(cpp)  ((DWORD)((cpp) >> 1) << 8)
/* Trójkąt za prawą krawędzią celu o szerokości w (obcina go okno nożyczek), najwyżej TGL_OFF_MAX słów. */
#define TGL_OFF_MAX 31
static inline DWORD *tgl_off_tri(DWORD *p, DWORD cmd, int vw, int w)
{
    int i, k;

    *p++ = cmd;
    for (i = 0; i < 3; i++) {
        *(float *)p++ = (float)w + (i == 1 ? 10.0f : 8.0f);
        *(float *)p++ = i == 2 ? 2.0f : 0.0f;
        *p++ = 0;
        *(float *)p++ = 1.0f;
        for (k = 4; k < vw; k++)
            *p++ = 0;
    }
    return p;
}
/* Miejsce na operacje 2D (words słów); przy sync2d przed nimi trójkąt poza ekranem. Po ich zapisaniu
 * wołający ustawia tgl_list.p2d na koniec. TGL_HW_OK: jest. */
int   tgl_list_room_2d(DWORD words);
/* Liczniki: operacje 2D prosto za trójkątem, pojedyncze trójkąty po operacjach 2D, za którymi zmienia się stan,
 * i podmiany treści tekstury, za którymi jej rejestry miały te same wartości co przedtem. */
extern DWORD tgl_n2d_after, tgl_n2d_alone, tgl_n2d_stale;
/* Rośnie z każdą kopią 2D do tekstury w liście (hwtex.c). Nowe teksele układ czyta na pewno dopiero po zapisie
 * rejestrów tekstury, także tymi samymi wartościami: ten zapis czyści jego pamięć podręczną (docs/07). */
extern DWORD tgl_tex_copies;
/* Kopia silnikiem 2D w liście (bez czekania), cpp = bajtów na piksel (2 albo 4); 1: zapisana. */
int   tgl_list_copy2d(DWORD dst, int dx, int dy, DWORD src, int sx, int sy, int w, int h, int cpp);

/* hang.c: układ, który stanął na liście (tylko ICD, Glide ma własny reset w glide/hang.c). */
extern int tgl_hang_on;                     /* opcja hangreset (domyślnie 1) */
extern volatile LONG tgl_hang_busy;         /* reset w toku: układ jeszcze nie jest wolny */
int   tgl_hang(void);                       /* po limicie czekania; 1: czekać od nowa (pracuje albo już po resecie) */
void  tgl_hang_watch(int on);               /* wątek pilnujący układu, od otwarcia list do ich zamknięcia */
void  tgl_hang_exit(void);                  /* koniec procesu: nie zostawia układu, który stoi */
/* hwtex.c: listy od numeru epoch mogły się nie wykonać. Tekstury z kopiami 2D w nich ładują się od nowa, a następny
 * Clear Z jest prawdziwy (tgl_lost_n w hwtri.c). Z dowolnego wątku. */
void  tgl_lists_lost(DWORD epoch);
extern DWORD tgl_lost_n;

/* hw.c: profil czasu (G5). Sumy cykli RDTSC i liczby wywołań w kategoriach; kategorie
 * mogą się zawierać (np. TP_FILL w TP_CLEAR, TP_KICKWAIT w TP_FLUSH). */
enum {
    TP_SWAP,        /* tgl_swap całe */
    TP_PRESENT,     /* Blt na ekran (przez HAL: czeka na listy ICD) */
    TP_PRESWAIT,    /* czekanie na koniec tego Blt (GetBltStatus) */
    TP_CLEAR,       /* drv_clear całe */
    TP_FILL,        /* wypełnienie przez Blt HAL-a (czeka na listy ICD) */
    TP_FLUSH,       /* tgl_list_flush całe */
    TP_KICKWAIT,    /* w nim: czekanie na koniec poprzedniej listy */
    TP_XFERWAIT,    /*   w tym: do końca pobierania poprzedniej listy (0x2370 bit 8) */
    TP_ENTER,       /* w nim: tgl_hw_enter (Win16Mutex, przejęcie od HAL-a) */
    TP_SEGWAIT,     /* czekanie na wolny odcinek listy */
    TP_SYNC,        /* pełna synchronizacja z układem poza flush (tekstury, swrast) */
    TP_UPDATE,      /* hwtri_update (przeliczenie stanu) */
    TP_TEXLOAD,     /* kopia poziomów tekstur do pamięci karty */
    TP_FINISH,      /* czekanie na bezczynność po opróżnieniu w glFinish */
    TP_GAP,         /* od końca SwapBuffers do pierwszego Clear albo trójkąta (front-end gry) */
    TP_FLIPWAIT,    /* czekanie na przyjęcie nowego początku obrazu (Flip) */
    TP_N
};
struct tgl_prof {
    unsigned long long t[TP_N];
    DWORD n[TP_N];
    DWORD frames;
    DWORD kick_idle, kick_busy;     /* przy uruchomieniu listy układ już bezczynny / jeszcze pracował */
    DWORD early;                    /* udane wysłania po pełnym Clear */
    DWORD extend;                   /* lazy: układ pracował, lista rośnie bez czekania */
    unsigned long long first, last; /* pierwszy i ostatni SwapBuffers */
    DWORD hist[6];                  /* klatki: <20, <30, <40, <60, <100, >=100 ms */
    unsigned long long hist_t[6];   /* czas w tych klatkach */
    unsigned long long max;         /* najdłuższa klatka */
    unsigned long long gap_t0;      /* koniec ostatniego SwapBuffers */
    unsigned long long gap_max;     /* 100 ms w cyklach */
    int gap_open;
    DWORD lf_throttle;              /* lazyfinish: kopia poprzedniej klatki jeszcze w liście */
    DWORD kq_hand, kq_kicks, kq_back, kq_polls, kq_spin;
};
extern struct tgl_prof tgl_prof;
static inline unsigned long long tgl_tsc(void)
{
    unsigned int lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return (unsigned long long)hi << 32 | lo;
}
#define TP_ADD(cat, t0) (tgl_prof.t[cat] += tgl_tsc() - (t0), tgl_prof.n[cat]++)
/* Pierwsza praca dla układu po SwapBuffers: koniec przerwy TP_GAP. */
static inline void tgl_prof_mark(void)
{
    if (tgl_prof.gap_open) {
        unsigned long long d = tgl_tsc() - tgl_prof.gap_t0;
        tgl_prof.gap_open = 0;
        if (d < tgl_prof.gap_max) {         /* bez wczytywania mapy (>= 100 ms) */
            tgl_prof.t[TP_GAP] += d;
            tgl_prof.n[TP_GAP]++;
        }
    }
}
void  tgl_prof_frame(void);                 /* przy każdym SwapBuffers */
void  tgl_prof_log(void);

#define FRAME_SAMPLES 2048
void hwtri_bg_flush(int close);  /* bgdefer: zebrane tło do listy; close: koniec odroczenia */
void hwtri_front_flush(void);   /* wypełnienie zarezerwowanego miejsca w AGP */
void hwtri_front_discard(void); /* listy odebrane: zebrane grupy przepadają */
void hwtri_zskip_frame(void);   /* zskip: koniec klatki (liczniki) */
void hwtri_zskip_log(void);
struct __GLcontextRec;
void hwtri_zskip_check(struct __GLcontextRec *ctx);   /* zskip=3: granice wobec bufora Z */
void coverage_tri(int group, DWORD tex, DWORD blend, DWORD width, DWORD height,
                  DWORD flags, float area, int zero);
void coverage_corners(float area, float fraction);
void coverage_strips(int two, float area, float ns, int extra);
void coverage_frame(DWORD cycles_ms);
void coverage_log(void);

#endif
