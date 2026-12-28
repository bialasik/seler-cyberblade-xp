/* Tryb new pośrednika (newhal.c): nasze implementacje callbacków silnika, docs/06-new-hal-mode.md. */
#ifndef NEWHAL_H
#define NEWHAL_H

#include <windows.h>

typedef DWORD (WINAPI *CB1)(void *);

/* Nasza implementacja callbacku; orig to funkcja oryginału (do oddania wywołania). */
typedef DWORD (*IMPL)(void *data, CB1 orig);

/* Po oryginalnym DriverInit, przed opakowaniem callbacków. g: G jako adres płaski.
 * 0: tryb new aktywny; < 0: niedostępny (inna wersja oryginału, brak MMIO), pracuj jak measure. */
int new_init(HMODULE original, BYTE *g);

/* Przed każdym DriverInit oryginału. Przy pierwszym podpina zachowanie przydziału AGP list
 * (IOCTL 0x8002), przy kolejnych zamyka listy ICD i gasi bit 18 G+0x56, żeby oryginał
 * ustawił swój pierścień od nowa (docs/07, G4: „Bufory list”). */
void new_pre_init(HMODULE original);

/* Nasza implementacja dla callbacku TRIDEV_ID albo NULL (oryginał). */
IMPL new_impl_for(DWORD id);

/* Przed callbackiem oryginału bez naszej implementacji: czeka na koniec naszej operacji
 * na układzie (docs/06, „Jeden właściciel silnika”). Poza trybem new nic nie robi. */
void new_before_orig(void);

/* Na wejściu każdego callbacku (oryginału i naszego): jeśli układ ma niedokończone listy
 * ICD OpenGL, czeka na ich koniec (hal/tridicd.h). Poza trybem new nic nie robi. */
void new_yield_icd(void);

/* 1: oryginał to analizowana wersja 6.50.6046 (adresy jego danych są znane). */
int new_original_known(HMODULE original);

/* Stan opcji agpwc po ostatnim DriverInit (docs/33, D7): 0 wyłączona, 1 MTRR1 przełączony na WC,
 * 2 MTRR1 już WC, 3 przywrócony UC; -1 TRIDMSR.VXD się nie załadował (val = błąd), -2 odczyt
 * nieudany, -3 inny układ MTRR1 (val = base lo), -4 zapis odrzucony. val: base lo MTRR1. */
long new_agpwc_state(DWORD *val);
/* Opcja z16 ([new] z16=1, docs/44): po każdym DriverInit zostawia w opisie urządzenia D3D (gd,
 * D3DHAL_GLOBALDRIVERDATA oryginału) tylko 16-bitowy bufor Z. Dotyczy gier DirectX 5 i starszych,
 * które biorą głębokość z tego pola; lista ZPixelFormats dla nowszych zostaje bez zmian. Po
 * wyłączeniu wartość przywraca sam oryginał, bo przy każdym DriverInit wypełnia opis od nowa.
 * Poza trybem new i przy innym układzie opisu nic nie robi. */
void new_z16(void *gd);
/* Włączone grupy podmian (NEW_*), do pamięci współdzielonej. */
DWORD new_groups(void);

/* Grupy podmian, przełączniki w C:\TRIDTEST\HAL.INI, sekcja [new]. */
#define NEW_BLT    0x01u        /* blt=    Blt */
#define NEW_LOCK   0x02u        /* lock=   Lock, Unlock */
#define NEW_FLIP   0x04u        /* flip=   Flip */
#define NEW_STATUS 0x08u        /* status= GetBltStatus, GetFlipStatus */
#define NEW_QUEUE  0x10u        /* queue=  kolejka zapisów w pamięci karty dla Blt */
#define NEW_E1     0x20u        /* e1=     eksperyment E1: kontekst D3D w oknie bez opróżniania
                                   (docs/06); domyślnie wyłączona */
#define NEW_NOVSYNC 0x40u       /* novsync= każdy Flip bez czekania na odświeżenie (dodaje
                                   DDFLIP_NOVSYNC, także gdy Flip robi oryginał przy D3D);
                                   wymaga flip=1, domyślnie wyłączona */
#define NEW_FORCEVSYNC 0x80u    /* forcevsync= diagnoza: każdy Flip z vsync (zdejmuje
                                   DDFLIP_NOVSYNC); novsync ma pierwszeństwo, domyślnie wyłączona */
#define NEW_SCALE3D 0x100u      /* scale3d= skalowanie Blt bez klucza silnikiem 3D (jeden
                                   teksturowany trójkąt, docs/11); wymaga blt=1, domyślnie
                                   wyłączone; czytane w q_params jak qmax */
#define NEW_Z16    0x200u       /* z16= opis urządzenia D3D zgłasza tylko 16-bitowy Z (new_z16),
                                   domyślnie wyłączone; czytane przy każdym DriverInit */
#define NEW_Z16_ON 0x400u       /* nie z HAL.INI: new_z16 zmieniło opis po ostatnim DriverInit */
#define NEW_OPAQUE 0x800u       /* opaque= Direct3D bez mieszania tam, gdzie nic nie zmienia (dp2.h,
                                   docs/44, krok 3), domyślnie włączone, a gdy się nie opłaca, samo
                                   usypia (dp2_gate_call); czytane przy pierwszym kontekście D3D jak maxq */
#define NEW_GUARD  0x1000u      /* guard= przycina trójkąty XYZRHW wychodzące poza zakres układu, na których
                                   układ staje na 5 s (dp2.h, docs/45); domyślnie włączone, czytane jak opaque */
#define NEW_TEXUP  0x2000u      /* texup= tekstury dogrywane przez TEXBLT bez zamykania listy (texup.h, docs/45 p. 4):
                                   1 czeka na rysowaną listę, 2 (domyślnie) kopiuje też w trakcie rysowania,
                                   0 wyłącza; czytane jak opaque */
#define NEW_KICK   0x4000u      /* kick= układ rusza w trakcie klatki, gdy jest wolny (kick.h, docs/46 etap 1); wymaga lock=1,
                                   domyślnie włączone, a w grze, która nie czeka na układ, śpi; czytane jak opaque. Do pomiarów: kickus= µs między startami (500),
                                   kickb= najmniejsza lista w bajtach (256) */
#define NEW_TEXBLT 0x8000u      /* texblt= tekstury wgrywane przez Blt z pamięci systemowej bez zatrzymywania układu (texblt.h,
                                   docs/46 etap 2); wymaga texup, blt=1 i lock=1; czytane jak opaque */
#define NEW_ALPHAZERO 0x10000u  /* alphazero= Direct3D z testem alfa > 0 przy mieszaniu, gdy gra sama testu nie używa (dp2.h, docs/46
                                   etap 3), domyślnie włączone; śpi i jest czytane razem z opaque.
                                   Do prób: gate=0 wyłącza usypianie opaque, alphazero i texopaque */
#define NEW_BLENDFIX 0x40000u   /* blendfix= Direct3D: mieszanie ONE z INVSRCCOLOR bez ciemnego prostokąta wokół obrazka (dp2.h, docs/47),
                                 * domyślnie włączone */
#define NEW_EDGEFIX 0x80000u    /* edgefix= Direct3D: bez szpary 1 piksela przy lewej i górnej krawędzi ekranu (dp2_edge, docs/47),
                                 * domyślnie włączone */
#define NEW_NOPAGELOCK 0x100000u /* nopagelock= DirectDraw nie blokuje stron pamięci systemowej przy każdym Blt (no_page_lock, docs/47 p. 3),
                                 * domyślnie włączone; czytane przy każdym DriverInit */
#define NEW_DROPEMPTY 0x200000u /* dropempty= Direct3D bez trójkątów, które nie zakrywają żadnego piksela (empty.h, docs/48), domyślnie
                                   włączone; śpi, gdy procesor nie czeka na układ albo pustych jest mało, osobno od opaque (gate=0: nigdy);
                                   czytane jak opaque */
#define NEW_TEXOPAQUE 0x20000u  /* texopaque= Direct3D bez mieszania dla tekstur bez przezroczystych tekseli (texalpha.h, docs/46 etap 4),
                                   domyślnie wyłączone: obraz zmienia się o najwyżej jeden stopień koloru. Wymaga texup, blt=1
                                   i lock=1; śpi razem z opaque; czytane przy pierwszym DriverInit i jak opaque */
/* [new] maxq=N: ile list naraz może mieć układ po Flipie przy D3D, razem z tą, którą rysuje
 * (docs/44, krok 2); domyślnie 2, 0: jak oryginał. Czytane przy pierwszym kontekście D3D. Tak samo po Blt klatki na ekran
 * (kick_present, docs/46 etap 5), tylko że tam liczą się klatki, a nie listy. */

#endif
