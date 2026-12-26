/* Sprawdza na Macu próbną pętlę trójkątów tools/tecra/bench/tri.c (docs/46, p. 3i).
 *   cc -std=gnu99 -O1 -g -fsanitize=address,undefined -Itools/tecra/bench -o tritest tools/tecra/tests/tritest.c tools/tecra/bench/tri.c
 *   tritest [pierwsze ziarno] [ile]     losowe listy: dekoder według docs/08 odtwarza trójkąty i porównuje je z oczekiwanymi
 *   tritest -f PLIK.TRI                 rysowania z gry (tools/tecra/nfs3/mktri.py): lista ma być ta sama słowo w słowo */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tri.h"

static uint32_t g_x;
static uint32_t rnd(uint32_t n)
{
    g_x ^= g_x << 13, g_x ^= g_x >> 17, g_x ^= g_x << 5;
    return g_x % n;
}

#define NV 40u
#define NT 200u
#define GUARD 0xDEADBEEFu

static int fail(uint32_t seed, const char *what, uint32_t i)
{
    printf("BŁĄD: ziarno %u, trójkąt %u: %s\n", seed, i, what);
    return 1;
}

/* Wierzchołek, jaki ma dostać układ: wprost z opisu formatu, bez korzystania z tri_setup. */
static uint32_t expect(uint32_t *o, const uint8_t *v, const TRIFMT *f)
{
    uint32_t k = 0;
#define LOAD(off) (*(const uint32_t *)(v + (off)))
    o[k++] = LOAD(0);
    o[k++] = LOAD(4);
    if (f->fmt & 0x8000) o[k++] = LOAD(8);
    if (f->fmt & 0x4000) o[k++] = f->rhw < 0 ? 0x3F800000u : LOAD(f->rhw);
    if (f->fmt & 0x2000) o[k++] = f->diff < 0 ? 0xFFFFFFFFu : LOAD(f->diff);
    if (f->fmt & 0x1000) o[k++] = f->spec < 0 ? 0xFF000000u : LOAD(f->spec);
    if (f->fmt & 0x0C00) o[k++] = LOAD(f->uv0), o[k++] = LOAD(f->uv0 + 4);
    if (f->fmt & 0x0300) o[k++] = LOAD(f->uv1), o[k++] = LOAD(f->uv1 + 4);
    return k;
}

static int one(uint32_t seed, uint64_t *tris, uint64_t *shared)
{
    static uint32_t vtx[NV * 16], out[NT * TRI_MAX + 1];
    uint16_t idx[NT * 3];
    uint32_t slot[3][TRI_WORDS], e[3][TRI_WORDS], i, j, k, n, nv, stride, words, *end, *p;
    int have = 0;
    TRIFMT f;
    TRI t;

    g_x = seed * 2654435761u | 1;
    for (i = 0; i < 8; i++)
        rnd(2);
    memset(&f, 0, sizeof f);
    f.fmt = 0x434020u | (rnd(4) ? TRI_Z : 0) | (rnd(4) ? TRI_DIFF : 0) | (rnd(2) ? TRI_SPEC : 0) | (rnd(4) ? TRI_UV0 : 0);
    if ((f.fmt & TRI_UV0) && !rnd(3))
        f.fmt |= TRI_UV1;
    f.cmd = 0x680081u | (f.fmt & TRI_UV1 ? 0x10 : 0);
    k = 16;
    f.rhw = rnd(5) ? 12 : TRI_NONE;
    f.diff = rnd(5) ? (int)k : TRI_NONE, k += f.diff >= 0 ? 4 : 0;
    f.spec = rnd(5) ? (int)k : TRI_NONE, k += f.spec >= 0 ? 4 : 0;
    f.uv0 = k + 8 * rnd(2);
    f.uv1 = k + 8 * rnd(2);
    stride = k + 16 + 4 * rnd(3);
    if (stride > 64)
        stride = 64;
    nv = 3 + rnd(NV - 2);
    for (i = 0; i < NV * 16; i++)
        vtx[i] = rnd(~0u);
    for (i = 0; i < nv; i++)
        for (j = 0; j < 2; j++)
            ((float *)((uint8_t *)vtx + i * stride))[j] = (float)rnd(32) - 4 + (float)rnd(4) / 4;
    n = rnd(NT + 1);
    for (i = 0; i < n; i++) {
        uint16_t *q = idx + i * 3;
        for (j = 0; j < 3; j++)
            q[j] = rnd(nv);
        /* Krawędź wspólna z poprzednim, w każdym możliwym ustawieniu. */
        if (i && rnd(3)) {
            uint32_t a = rnd(3), b = (a + 1 + rnd(2)) % 3, c = rnd(3), d = (c + 1 + rnd(2)) % 3;
            q[c] = q[(int)a - 3];
            q[d] = q[(int)b - 3];
        }
    }
    t.vtx = (uint8_t *)vtx;
    t.stride = stride;
    t.cull = 1 + rnd(3);
    t.eps = rnd(2) ? 0.f : 3.f;
    if (!tri_setup(&t, &f))
        return fail(seed, "format odrzucony", 0);
    out[n * TRI_MAX] = GUARD;
    end = tri_list(out, &t, idx, n);
    if (out[n * TRI_MAX] != GUARD || end > out + n * TRI_MAX)
        return fail(seed, "wyjście za bufor", n);
    p = out;
    words = expect(e[0], (uint8_t *)vtx, &f);
    if (words != t.words)
        return fail(seed, "długość wierzchołka", 0);
    for (i = 0; i < n; i++) {
        const uint16_t *q = idx + i * 3;
        const float *a = (float *)((uint8_t *)vtx + q[0] * stride), *b = (float *)((uint8_t *)vtx + q[1] * stride),
                    *c = (float *)((uint8_t *)vtx + q[2] * stride);
        double area = ((double)b[0] - a[0]) * ((double)c[1] - a[1]) - ((double)c[0] - a[0]) * ((double)b[1] - a[1]);
        uint32_t h, news;

        if ((t.cull == 3 && !(area > t.eps)) || (t.cull == 2 && !(-area > t.eps))) {
            have = 0;
            continue;
        }
        for (j = 0; j < 3; j++)
            expect(e[j], (uint8_t *)vtx + q[j] * stride, &f);
        if (p >= end)
            return fail(seed, "za krótka lista", i);
        h = *p++;
        if ((h & ~0xFE00u) != (0xFF800000u | f.cmd))
            return fail(seed, "słowo komendy", i);
        news = h & 0xFE00u;
        if (news != 0x8000u && !have)
            return fail(seed, "jeden wierzchołek po przerwie", i);
        if (news == 0x8000u) {
            for (j = 0; j < 3; j++, p += words)
                memcpy(slot[j], p, words * 4);
        } else if (news == 0x7000u) {
            memcpy(slot[0], slot[2], sizeof slot[0]);
            memcpy(slot[2], p, words * 4), p += words;
        } else if (news == 0x3800u) {
            memcpy(slot[1], slot[2], sizeof slot[1]);
            memcpy(slot[2], p, words * 4), p += words;
        } else if (news == 0x4600u) {
            memcpy(slot[0], slot[1], sizeof slot[0]);
            memcpy(slot[1], p, words * 4), p += words;
        } else {
            return fail(seed, "nieznane bity gniazd", i);
        }
        for (j = 0; j < 3; j++)
            if (memcmp(slot[j], e[j], words * 4))
                return fail(seed, "inny wierzchołek w gnieździe", i);
        *shared += news != 0x8000u;
        ++*tris;
        have = 1;
    }
    if (p != end)
        return fail(seed, "słowa na końcu", n);
    return 0;
}

static int file(const char *path)
{
    FILE *fp = fopen(path, "rb");
    uint32_t h[8], *buf, size, o, d, bad = 0, tris = 0, words = 0;

    if (!fp)
        return printf("nie ma %s\n", path), 1;
    fseek(fp, 0, SEEK_END), size = ftell(fp), rewind(fp);
    buf = malloc(size);
    if (fread(buf, 1, size, fp) != size || buf[0] != 0x31495254u)
        return printf("zły plik\n"), 1;
    fclose(fp);
    for (o = 2, d = 0; d < buf[1]; d++) {
        uint32_t *v, *e, *out, *end;
        uint16_t *idx;
        TRIFMT f;
        TRI t;
        memcpy(h, buf + o, sizeof h);           /* fmt, cmd, stride, nvtx, ntri, nwords, fvf, 0 */
        v = buf + o + 8, idx = (uint16_t *)(v + h[3] * h[2] / 4), e = v + h[3] * h[2] / 4 + (h[4] * 3 + 1) / 2;
        f = (TRIFMT){ h[0], h[1], 12, 16, 20, 24, 32 };
        t = (TRI){ .vtx = (uint8_t *)v, .stride = h[2], .cull = 1 };
        if (!tri_setup(&t, &f))
            return printf("rysowanie %u: format %x odrzucony\n", d, h[0]), 1;
        out = malloc(h[4] * TRI_MAX * 4 + 4);
        end = tri_list(out, &t, idx, h[4]);
        bad += end - out != (long)h[5] || memcmp(out, e, h[5] * 4);
        tris += h[4], words += h[5];
        free(out);
        o = (uint32_t)(e + h[5] - buf);
    }
    printf("%s: rysowań %u, trójkątów %u, słów %u, innych list %u: %s\n", path, d, tris, words, bad, bad ? "BŁĄD" : "OK");
    return bad != 0;
}

int main(int c, char **v)
{
    uint32_t a = c > 1 ? strtoul(v[1], 0, 0) : 1, n = c > 2 ? strtoul(v[2], 0, 0) : 20000, s;
    uint64_t tris = 0, shared = 0;

    if (c > 2 && !strcmp(v[1], "-f")) {
        int r = 0, i;
        for (i = 2; i < c; i++)
            r |= file(v[i]);
        return r;
    }
    for (s = a; s < a + n; s++)
        if (one(s, &tris, &shared))
            return 1;
    printf("tri: %u list, %llu trójkątów, z jednym nowym wierzchołkiem %llu: OK\n", n, (unsigned long long)tris,
           (unsigned long long)shared);
    return shared < tris / 10;
}
