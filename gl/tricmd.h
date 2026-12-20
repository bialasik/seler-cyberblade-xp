/* Stan tylko w RAM. Odczytywanie poprzedniego słowa z AGP jest kosztowne.
 * Przed wywołaniem należy zarezerwować miejsce także na jawny nagłówek. */
#ifndef TGL_TRICMD_H
#define TGL_TRICMD_H

struct tri_run {
    DWORD *next;
    DWORD serial, cmd;
    DWORD full, single;
};

static inline DWORD *tri_begin(struct tri_run *run, DWORD *p, DWORD serial,
                               DWORD cmd, DWORD x, unsigned words)
{
    /* Pierwsze X bez nagłówka trafia na granicę poleceń. Wykluczamy
     * całe zakresy 7Fxxxxxx i FFxxxxxx, w tym NaN i nieskończoność. */
    if (run->next == p && run->serial == serial && run->cmd == cmd
        && (x & 0x7f000000u) != 0x7f000000u) {
        if (cmd & 0x8000)
            run->full++;
        else
            run->single++;
    } else {
        *p++ = cmd;
        run->serial = serial;
        run->cmd = cmd;
    }
    run->next = p + words;
    return p;
}

#endif
