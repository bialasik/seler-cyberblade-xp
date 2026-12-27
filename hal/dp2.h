/* Poprawki strumienia poleceń DrawPrimitives2: bez zbędnego mieszania (opcje opaque, docs/44, krok 3, alphazero i texopaque,
 * docs/46, etapy 3 i 4), bez trójkątów, na których staje układ (opcja guard, docs/45), i bez szpary przy lewej i górnej krawędzi
 * ekranu (opcja edgefix, docs/47).
 * Sam parser, bez Windows i bez dostępu do układu: hal/tests/ sprawdza go na Macu. */
#ifndef DP2_H
#define DP2_H

#include <stdint.h>

/* Stan kontekstu przed pierwszym poleceniem strumienia, taki, jaki naprawdę ma oryginał. */
typedef struct DP2STATE {
    int tex;                        /* stopień 0 ma teksturę */
    uint32_t tss_tex, rs_tex;       /* zapamiętane uchwyty: D3DTSS_TEXTUREMAP, D3DRENDERSTATE_TEXTUREHANDLE */
    uint32_t colorop;               /* D3DTSS_COLOROP stopnia 0 (1 = wyłączony) */
    uint32_t mapblend;              /* D3DRENDERSTATE_TEXTUREMAPBLEND */
    uint32_t blend, dither;         /* ALPHABLENDENABLE, DITHERENABLE */
    uint32_t src, dst;              /* SRCBLEND, DESTBLEND */
    uint32_t edge;                  /* EDGEANTIALIAS */
    uint32_t zwrite, stencil;       /* ZWRITEENABLE, STENCILENABLE */
    uint32_t atest, aref, afunc;    /* ALPHATESTENABLE, ALPHAREF, ALPHAFUNC */
    /* Dla DP2_TEX: */
    uint32_t handle;                /* uchwyt tekstury ustawionej na stopniu 0 albo 0 */
    uint32_t alphaop, aarg1, aarg2; /* D3DTSS_ALPHAOP, ALPHAARG1, ALPHAARG2 stopnia 0 */
    uint32_t next;                  /* D3DTSS_COLOROP stopnia 1 */
    uint32_t border;                /* 0: na pewno żadne adresowanie BORDER */
    uint32_t mixed;                 /* na początku 0; 1: argumenty alfy są nieznane */
    uint32_t known;                 /* na początku 0; 1 i 2: wynik DP2IN.full dla handle (nie, tak) */
} DP2STATE;

typedef struct DP2IN {
    const uint8_t *cmd;             /* polecenia */
    uint32_t len;                   /* ich długość w bajtach */
    const uint8_t *vtx;             /* wierzchołki przekształcone (XYZRHW); dla DP2_OPAQUE DIFFUSE pod +0x10 */
    uint32_t nvtx, stride;
    int (*full)(void *u, uint32_t handle);  /* tylko DP2_TEX: 1, gdy tekstura nie ma tekseli z alfą mniejszą od pełnej */
    void *u;
} DP2IN;

/* Polecenia: stała długość, bajty na element, rodzaj, wierzchołki na element. Tablica zamiast switch, bo każde polecenie przechodzi tędy kilka razy. */
#define DP2_NOPS  44u
#define DP2_DRAW  1u                /* rysuje */
#define DP2_ODD   2u                /* długość liczy dp2_op_odd */
#define DP2_STATE 4u                /* zmienia teksturę, cel albo listę: obchodzi texup.c */
#define DP2_TRI   16u               /* z tego trójkąty */
#define DP2_COPY  8u                /* TEXBLT i SETRENDERTARGET: obchodzą texup.c nawet, gdy tekstur nie śledzi */
typedef struct DP2OP { uint8_t base, mul, flags, verts; } DP2OP;
extern const DP2OP k_dp2op[DP2_NOPS];
uint32_t dp2_op_odd(const uint8_t *p, uint32_t left, uint32_t stride);

static inline uint32_t dp2_flags(uint8_t op)
{
    return op < DP2_NOPS ? k_dp2op[op].flags : 0;
}

/* Długość polecenia, tak jak przesuwa się po strumieniu oryginał; 0: nieznane. left (bajty do końca) >= 4. */
static inline uint32_t dp2_op_size(const uint8_t *p, uint32_t left, uint32_t stride)
{
    const DP2OP *o = &k_dp2op[p[0] < DP2_NOPS ? p[0] : 0];

    if (__builtin_expect(o->flags & DP2_ODD, 0))
        return dp2_op_odd(p, left, stride);
    return o->base + (p[2] | (uint32_t)p[3] << 8) * o->mul;
}

/* Jeden przegląd strumienia, wspólny dla dp2_scan i texup.c: ile tu wierzchołków i gdzie są polecenia DP2_STATE. */
#ifndef DP2_MAXSTATE
#define DP2_MAXSTATE 1024u
#endif
#define DP2_DREW 0x80000000u        /* przed tym poleceniem coś już było rysowane */
typedef struct DP2WALK {
    uint32_t flags;                 /* suma rodzajów (DP2_DRAW...), ~0 gdy nie da się przejść */
    uint32_t refs;                  /* wierzchołki poleceń rysowania w przybliżeniu; 0 tylko, gdy nic nie rysują */
    uint32_t nstate;                /* ile poleceń DP2_STATE, także ponad DP2_MAXSTATE */
    uint32_t state[DP2_MAXSTATE + 1];   /* ich przesunięcia | DP2_DREW */
} DP2WALK;
/* 0, gdy polecenie jest nieznane albo wychodzi poza strumień. */
int dp2_walk(const uint8_t *cmd, uint32_t len, uint32_t stride, DP2WALK *w);

#define DP2_PXTRIS 8u               /* z tylu trójkątów polecenia szacowane jest jego pole */
#define DP2_PXMAX  (1u << 24)       /* i tyle najwyżej wynosi */
#define DP2_MAXINS 512u             /* najwięcej wstawek w jednym wywołaniu */
#define DP2_MAXSAVE 64u             /* w tym dla DP2_OPAQUE, DP2_ZERO i DP2_TEX: gęstsze zmiany stanu kosztowałyby więcej, niż oszczędzają */
#define DP2_INSMAX 44u              /* najdłuższa wstawka w bajtach: jedno RENDERSTATE z pięcioma stanami */

typedef struct DP2OUT {
    uint8_t *cmd;                   /* początek nowego strumienia w buforze */
    uint32_t len;
    uint32_t nins, ins[DP2_MAXINS]; /* wstawki: przesunięcia w nowym strumieniu */
    uint32_t ilen[DP2_MAXINS];      /* i ich długości */
    uint32_t prims;                 /* polecenia rysowania bez mieszania */
    uint32_t tprims;                /* w tym z teksturą */
    uint32_t tris;                  /* ich trójkąty */
    uint32_t px;                    /* dp2_blend: ich pole na ekranie w pikselach, w przybliżeniu */
    uint32_t zprims, zpx;           /* polecenia z dołożonym testem alfa i ich pole */
    uint32_t sprims;                /* polecenia z zamienioną parą współczynników */
    DP2WALK w;                      /* dp2_scan: przegląd strumienia wejściowego */
} DP2OUT;

#define DP2_SAME    0               /* nie ma czego zmieniać: wysłać oryginał */
#define DP2_CHANGED 1               /* nowy strumień w out */
#define DP2_UNKNOWN (-1)            /* nieznane albo niespójne polecenie: wysłać oryginał */
#define DP2_FULL    (-2)            /* nie mieści się: wysłać oryginał */

/* Kopiuje strumień do buf i dokłada zmiany stanu tam, gdzie oszczędzają pracę układu bez zmiany obrazu. Na końcu stan jest
 * zawsze taki, jak ustawiła gra. what: */
#define DP2_OPAQUE 1u               /* trójkąty bez tekstury z alfą 255: bez mieszania i ditheringu */
#define DP2_ZERO   2u               /* mieszanie z teksturą: test alfa > 0, czyli bez pikseli, które nic nie zmieniają */
#define DP2_TEX    4u               /* to samo co DP2_OPAQUE dla nieprzezroczystych tekstur. Obraz zmienia się o najwyżej jeden stopień
                                     * koloru: filtr układu zaniża alfę 255 do 253 (docs/08), więc z mieszaniem przebija trochę tła */
#define DP2_SCREEN 8u               /* ONE z INVSRCCOLOR jako INVDESTCOLOR z ONE: ten sam rachunek, ale czarne źródło naprawdę nie
                                     * zmienia tła (docs/47). Wierzchołków nie czyta */
int dp2_blend(const DP2IN *in, const DP2STATE *start, uint32_t what, uint8_t *buf, uint32_t cap, DP2OUT *out);

/* Czy w strumieniu cmd (w: jego przegląd) mogło być rysowanie z parą dla DP2_SCREEN, gdy zaczyna się od src i dst. Nie: nie ma
 * po co wołać dp2_blend z DP2_SCREEN. */
int dp2_screen(const uint8_t *cmd, const DP2WALK *w, uint32_t src, uint32_t dst);

/* Samoczynne wyłączanie opcji opaque, alphazero i texopaque. Sprawdzanie kosztuje procesor przy każdym wywołaniu, a zysk ma tylko układ i
 * tylko na niektórych pikselach. Bramka porównuje jedno z drugim w oknie kilku klatek i pilnuje, żeby układ w ogóle był
 * hamulcem: gdy w większości klatek skończył poprzednią, zanim procesor zbudował następną, zysku nie ma. Gdy się nie opłaca,
 * usypia sprawdzanie i po kilku sekundach próbuje przez jedno okno znowu. Okno liczy klatki (Flip albo Blt na ekran); w grze
 * bez nich kończy je liczba wywołań, na tyle duża, że obejmuje całe klatki. Obraz jest w obu stanach ten sam, więc
 * przełączenia nie widać. */
#define DP2_GATE_PX    512u         /* tyle pikseli musi wypaść na wywołanie: ok. 1,2 µs procesora i ok. 3 ns układu na piksel */
#define DP2_GATE_ZERO  8u           /* tyle pikseli z testem alfa liczy się za jeden bez mieszania: oszczędzają średnio ok. 0,6 ns,
                                     * bo zyskują tylko przezroczyste (klatki 3DMarka, docs/46) */
#define DP2_GATE_ON    8u           /* okno: Flipy */
#define DP2_GATE_OFF   128u         /* przerwa: Flipy */
#define DP2_GATE_CALLS 16384u       /* okno: wywołania, gdy Flipów nie ma; przerwa 16 razy dłuższa, jak przy Flipach */
typedef struct DP2GATE {
    uint32_t calls, flips, px;      /* w tym oknie albo przerwie */
    uint32_t busy;                  /* klatki, przy których końcu układ jeszcze pracował */
    uint32_t asleep;
    uint32_t naps;                  /* ile było przerw (do pomiarów) */
} DP2GATE;
int dp2_gate_call(DP2GATE *g);      /* przed wywołaniem: 1, gdy sprawdzać */
void dp2_gate_px(DP2GATE *g, uint32_t px, uint32_t zpx);     /* tyle pikseli poszło bez mieszania i z testem alfa */
void dp2_gate_flip(DP2GATE *g, int busy);   /* koniec klatki; busy: układ miał jeszcze co robić, zanim ją dostał */

/* Przegląd rysowanych wierzchołków, wspólny dla dp2_guard i dp2_edge: kilka instrukcji na wierzchołek. Zwraca sumę DP2_OFF i
 * DP2_EDGE albo DP2_UNKNOWN; w: przegląd strumienia. */
#define DP2_OFF    1                /* coś wychodzi poza zakres: potrzebne dp2_guard */
#define DP2_EDGE   2                /* coś może leżeć tuż za krawędzią ekranu: potrzebne dp2_edge */
int dp2_scan(const DP2IN *in, DP2WALK *w);

/* Po dp2_scan z DP2_EDGE, przed dp2_guard: x i y trójkątów większe od 0 o mniej niż 1/512 piksela stają się zerem (docs/47). Pisze w
 * in->vtx i w wierzchołkach leżących w strumieniu. Zwraca liczbę zmienionych wierzchołków. */
uint32_t dp2_edge(const DP2IN *in);

/* Po dp2_scan z DP2_OFF (out->w: jego przegląd): przycina do zakresu -2048..2047 trójkąty i odcinki, które z niego wychodzą; reszta
 * strumienia bez zmian. Wierzchołek: x, y, z, rhw, cols słów koloru, współrzędne tekstur. flat: cieniowanie płaskie na wejściu.
 * out->tris: ile trójkątów i odcinków przycięto. */
int dp2_guard(const DP2IN *in, uint32_t cols, int flat, uint8_t *buf, uint32_t cap, DP2OUT *out);

/* Przesunięcie w nowym strumieniu -> w oryginalnym (dla dwErrorOffset). */
uint32_t dp2_src_offset(const DP2OUT *out, uint32_t off);

#endif
