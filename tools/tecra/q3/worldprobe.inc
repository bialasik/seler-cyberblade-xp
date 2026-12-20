/* Tylko prywatna DLL (docs/35). Oba zestawy UV i rejestrów tekstur
 * nadal idą do listy, niezależnie od włączników próbkowania. */
static DWORD world_probe(struct hwtri *h, DWORD en)
{
    GLcontext *ctx = h->ctx;
    DWORD mode = h->world_mode;
    int i;
#ifdef TGL_WORLD_SCAN
    h->world_class = 0;
#endif
    if (h->units != 2 || (en & (EN_BLEND | EN_ATEST | EN_ZTEST | EN_ZWRITE))
                         != (EN_ZTEST | EN_ZWRITE)
        || ctx->Stencil._Enabled || ctx->Polygon.OffsetFill || ctx->Depth.Func != GL_LEQUAL)
        return en;
    h->world_states++;
    for (i = 0; i < h->ntb; i++) {
        DWORD reg = h->tb[i][0], *value = &h->tb[i][1];
        if (reg == 0x2D14) {
#ifdef TGL_WORLD_SCAN
            h->world_class = (*value >> 16) == C_MOD ? 2 : 1;
#endif
            h->world_mod += (*value >> 16) == C_MOD;
            /* Poprzedni kolor zamiast modulacji, obie jednostki włączone. */
            if (mode == 5)
                *value = (C_SEL1 << 16) | 0x8000u | (*value & 0xffu);
        }
        if (reg == 0x2D30 || reg == 0x2D34) {
            int u = reg == 0x2D34;
            h->world_mip[u] += !!(*value & 0x03000000u);
            if (mode == (u ? 3 : 4))
                *value &= ~0x92400u;    /* najbliższa próbka, ten sam wybór mipmapy */
            if (mode == 6 && !u && (*value & 0x03000000u))
                *value = (*value & ~0x3ffu) | ((*value + 32u) & 0x3ffu);
        }
    }
    if (mode == 1) return en & ~EN_TEX1;
    if (mode == 2) return en & ~(EN_TEX0 | EN_TEX1);
    return en;
}

#ifdef TGL_WORLD_SCAN
/* Osobny przebieg bez pomiaru czasu. Prostokąt UV powiększony o teksel
 * z każdej strony, bez zakładania konkretnej reguły zawijania na brzegu.
 * Statystyka kandydatów, nigdy podstawa pominięcia jednostki w sterowniku. */
static int world_white(struct hwtri *h, const GLfloat *a, const GLfloat *b, const GLfloat *c)
{
    struct gl_texture_object *obj = h->tobj[1];
    struct gl_texture_image *img = obj->Image[0][obj->BaseLevel];
    const GLushort *src;
    int x, y, d, edge = 0, lo[2], hi[2];
    if (!img || !img->Data || img->Width != 128 || img->Height != 128
        || img->RowStride < 128 || (obj->MinFilter != GL_LINEAR && obj->MinFilter != GL_NEAREST)
        || (img->TexFormat != MESA_FORMAT_RGB565 && img->TexFormat != MESA_FORMAT_ARGB4444
            && img->TexFormat != MESA_FORMAT_ARGB1555))
        return 2;
    src = img->Data;
    for (d = 0; d < 2; d++) {
        int k = h->tex0 + 2 + d;
        float l = a[k] < b[k] ? a[k] : b[k];
        float r = a[k] > b[k] ? a[k] : b[k];
        if (c[k] < l) l = c[k];
        if (c[k] > r) r = c[k];
        /* Przy brzegu niebiały teksel w części wspólnej już wystarczy
         * do odrzucenia prostokąta. Pozostałe pozostają nierozstrzygnięte. */
        if (!(l >= 0 && r <= 1))
            return 3;
        lo[d] = (int)(128*l) - 1;
        hi[d] = (int)(128*r) + 1;
        if (lo[d] < 0) { lo[d] = 0; edge = 1; }
        if (hi[d] > 127) { hi[d] = 127; edge = 1; }
    }
    for (y = lo[1]; y <= hi[1]; y++)
        for (x = lo[0]; x <= hi[0]; x++)
            if (src[y*img->RowStride+x] != 0xffff)
                return 0;
    return edge ? 3 : 4;
}

static void world_scan(struct hwtri *h, const GLfloat *a, const GLfloat *b, const GLfloat *c,
                       float area)
{
    int k = h->world_class == 1 ? 1 : world_white(h, a, b, c);
    h->world_area[k] += area;
    h->world_tri[k]++;
}

static void world_report(struct hwtri *h)
{
    static const char *names[] = {"nonwhite", "otherOp", "otherTex", "edge", "white"};
    int i;
    for (i = 0; i < 5; i++)
        tgl_log("worldscan %s tris=%lu kpx=%lu", names[i], h->world_tri[i],
                (DWORD)(h->world_area[i] / 1000));
}
#endif
