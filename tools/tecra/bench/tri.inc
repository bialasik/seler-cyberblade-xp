/* Szablon pętli z tri.h. Przed włączeniem: TRI_TYPE typ wyniku, TRI_FN nazwa funkcji, TRI_PUT(o, v) kopia jednego wierzchołka spod v do o
 * z przesunięciem o, a dla prób także TRI_AHEAD(idx),
 * TRI_FIRST(a, b, c) przed pierwszym zapisem i TRI_TURN (obrót wierzchołków, gdy pozwala wysłać tylko jeden). */
TRI_TYPE TRI_FN(uint32_t *out, const TRI *t, const uint16_t *idx, uint32_t n)
{
    const uint8_t *vb = t->vtx;
    const uint32_t stride = t->stride, cull = t->cull;
    /* Poprzedni trójkąt jako pary indeksów, które pozwalają wysłać jeden wierzchołek; ~0 w polach 16-bitowych nie wystarczy
     * za „brak”, bo 65535 to dobry indeks, więc jest osobna zmienna. */
    uint32_t p0 = 0, p1 = 0, p2 = 0, prev = 0;
    const uint16_t *end = idx + n * 3;

    for (; idx != end; idx += 3) {
        uint32_t a = idx[0], b = idx[1], c = idx[2], code = 0x8000u;
        const uint8_t *va, *vb1, *vc;

#ifdef TRI_AHEAD
        TRI_AHEAD(idx);
#endif
        if (prev) {
            if (a == p2 && b == p1)
                code = 0x7000u;
            else if (a == p0 && b == p2)
                code = 0x3800u;
            else if (a == p1 && c == p2)
                code = 0x4600u;
#ifdef TRI_TURN
            else {
                uint32_t k, s;
                for (k = 0; k < 2 && code == 0x8000u; k++) {
                    s = a, a = b, b = c, c = s;
                    code = a == p2 && b == p1 ? 0x7000u : a == p0 && b == p2 ? 0x3800u : a == p1 && c == p2 ? 0x4600u : code;
                }
                if (code == 0x8000u)
                    a = idx[0], b = idx[1], c = idx[2];
            }
#endif
        }
        va = vb + a * stride;
        vb1 = vb + b * stride;
        vc = vb + c * stride;
        if (cull != 1) {
            const float *f = (const float *)va, *g = (const float *)vb1, *h = (const float *)vc;
            double l = ((double)h[0] - f[0]) * ((double)g[1] - f[1]), r = ((double)g[0] - f[0]) * ((double)h[1] - f[1]);
            if ((cull == 3 && !(l + t->eps < r)) || (cull == 2 && !(r < l - t->eps))) {
                prev = 0;
                continue;
            }
        }
#ifdef TRI_FIRST
        TRI_FIRST(va, vb1, vc);
#endif
        *out++ = t->cmd | code;
        if (code == 0x8000u) {
            TRI_PUT(out, va);
            TRI_PUT(out, vb1);
            TRI_PUT(out, vc);
        } else if (code == 0x4600u) {
            TRI_PUT(out, vb1);
        } else {
            TRI_PUT(out, vc);
        }
        p0 = a, p1 = b, p2 = c, prev = 1;
    }
    return out;
}
#undef TRI_TYPE
#undef TRI_FN
#undef TRI_PUT
