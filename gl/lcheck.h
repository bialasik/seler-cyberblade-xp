/*
 * Kontrola gotowej listy komend przed wysłaniem (tylko wersja próbna: make LISTCHECK=1, dołącza hw.c).
 *
 * Układ zatrzymuje się albo rysuje źle, gdy operacje 2D i trójkąty w jednej liście mają złą kolejność (docs/07,
 * „Podmiany tekstur w trakcie klatki: sync2d”). Ta kontrola czyta każdą listę i liczy złamania trzech zasad:
 *   A  po operacji 2D idą co najmniej dwa trójkąty, zanim zmieni się jakikolwiek rejestr 3D albo format wierzchołka;
 *      osobno liczone te, w których zmiana włącza drugą jednostkę tekstur (to one zatrzymują układ);
 *   B  prosto za trójkątem widocznym na ekranie nie ma operacji 2D;
 *   C  po kopii 2D do tekstury, której adres jest w rejestrach, trójkąt z teksturą ma przed sobą ich ponowny zapis.
 *      Kopie obrazu (na ekran, między buforami) idą tą samą drogą, ale tekstur nie zmieniają; są liczone osobno.
 * Na granicy list nic nie grozi: następna rusza dopiero, gdy układ jest bezczynny (list_flush).
 *
 * Kod własny.
 */
static struct { DWORD lists, words, tris, ops, groups, a, a_hang, b, c, other, unknown, shown; } lc;

static void lcheck_bad(const char *what, DWORD at, DWORD n, DWORD w)
{
    if (lc.shown++ < 12)
        tgl_log("listcheck: %s: lista %lu, słowo %lu z %lu (%08lx)", what, tgl_list_epoch, at, n, w);
}

static void lcheck(const volatile DWORD *p, DWORD n)
{
    enum { START, STATE, TRI, TRI_OFF, OP2D } last = START;
    DWORD i = 0, right = 0;                 /* prawa krawędź nożyczek (0x2C84) */
    int vw = 0, tex = 0, unit1 = 0;
    int after = -1;                         /* trójkąty od ostatniej operacji 2D; -1: zmiana stanu już bezpieczna */
    int early = 0;                          /* zmiana stanu złamała zasadę A, następnego trójkąta jeszcze nie było */
    DWORD slot[12], to = 0;                 /* adresy poziomów tekstur (0x2D50 + 4n) i cel kopii (0x2150) */
    int stale = 0;                          /* 1: kopia zmieniła teksturę z rejestrów, 2: inną pamięć; od ich zapisu */
    int k;

    for (k = 0; k < 12; k++)
        slot[k] = ~0u;

    lc.lists++;
    lc.words += n;
    while (i < n) {
        DWORD at = i, w = p[i++];

        if (w == LIST_NOP)
            continue;
        if (w >> 16 == 0x7F88) {
            DWORD reg = 0x2000 + ((w >> 4 & 0xFFF) << 2), v = p[i++];

            if (reg >= 0x2120 && reg < 0x2160) {
                if (last != OP2D)
                    lc.groups++;
                if (last == TRI) {
                    lc.b++;
                    lcheck_bad("B, operacja 2D prosto za trójkątem", at, n, w);
                }
                if (reg == 0x2124) {
                    lc.ops++;
                    after = 0;
                    if (v >> 24 == 0xCC) {
                        for (k = 0; k < 12 && slot[k] >> 4 != (to & 0x3FFFFFu); k++)
                            ;
                        stale |= k < 12 ? 1 : 2;
                    }
                } else if (reg == 0x2150) {
                    to = v;
                }
                last = OP2D;
                continue;
            }
            if (after == 1) {
                lc.a++;
                early = 1;
                lcheck_bad("A, zmiana stanu za pojedynczym trójkątem po 2D", at, n, w);
            }
            if (after > 0)
                after = -1;
            if (reg == 0x2C84)
                right = v & 0xFFFF;
            if (reg == 0x2D00) {
                if (early && v & 0x80 && !unit1)
                    lc.a_hang++;
                unit1 = (v & 0x80) != 0;
            }
            if (reg >= 0x2D50 && reg < 0x2D80) {
                slot[(reg - 0x2D50) >> 2] = v;
                stale = 0;
            }
            last = STATE;
        } else if (w >> 23 == 0x1FF && !(w & 1)) {          /* format wierzchołka */
            DWORD f = w >> 8 & 0xFF;

            if (after == 1) {
                lc.a++;
                lcheck_bad("A, zmiana formatu za pojedynczym trójkątem po 2D", at, n, w);
            }
            if (after > 0)
                after = -1;
            tex = (f & 0x0F) != 0;
            for (vw = 2; f; f &= f - 1)
                vw++;
            last = STATE;
        } else if (w >> 23 == 0x1FF && vw) {                /* trójkąt: trzy nowe wierzchołki albo jeden */
            int nv = w & 0x8000 ? 3 : 1, off = nv == 3;

            for (k = 0; k < nv; k++, i += vw) {
                DWORD bits = p[i];
                float x;

                memcpy(&x, &bits, sizeof x);
                off &= x >= (float)right;
            }
            if (stale && tex && !off) {
                if (stale & 1) {
                    lc.c++;
                    lcheck_bad("C, trójkąt ze zmienioną teksturą bez zapisu jej rejestrów", at, n, w);
                } else {
                    lc.other++;
                }
                stale = 0;
            }
            lc.tris++;
            early = 0;
            if (after >= 0)
                after++;
            last = off ? TRI_OFF : TRI;
        } else {
            lc.unknown++;
            lcheck_bad("nieznane słowo, koniec sprawdzania listy", at, n, w);
            return;
        }
    }
}

static void lcheck_report(void)
{
    if (lc.lists)
        tgl_log("listcheck: list %lu, słów %lu, trójkątów %lu, grup 2D %lu (operacji %lu); złamane zasady: A %lu (w tym"
                " druga jednostka %lu), B %lu, C %lu, nieznane %lu; po kopiach obrazu %lu", lc.lists, lc.words, lc.tris, lc.groups, lc.ops,
                lc.a, lc.a_hang, lc.b, lc.c, lc.unknown, lc.other);
    ZeroMemory(&lc, sizeof lc);
}
