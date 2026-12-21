"""Ile świata Quake 3 ma stałą mapę światła w RGB565 (docs/38).

python3 -I tools/tecra/q3/lmconst.py work/tecra/q3demo/pak0.pk3 [przesunięcie]

Dla każdego trójkąta powierzchni z mapą światła sprawdza, czy wszystkie teksele, z których
filtr dwuliniowy z GL_CLAMP może czytać (plus margines 1 albo 0), mają ten sam kolor RGB565.
Jasność jak w R_ColorShiftLightingBytes gry (przesunięcie 2 przy "hardware w/ 0 overbright
bits", 1 dla porównania), RGB565 przez obcięcie jak PACK_COLOR_565 Mesy. Płaty: prostokąt
punktów kontrolnych. Pole w jednostkach świata (przybliżenie pokrycia ekranu).
Pakiet to dane niezaufane: tylko odczyt bajtów, bez rozpakowywania na dysk.
"""
import struct
import sys
import zipfile

LM = 128


def lumps(data):
    if data[:4] != b'IBSP':
        raise ValueError('nie IBSP')
    return [struct.unpack_from('<ii', data, 8 + 8 * i) for i in range(17)]


def shift_rgb(r, g, b, shift):
    r <<= shift
    g <<= shift
    b <<= shift
    if (r | g | b) > 255:
        m = max(r, g, b)
        r = r * 255 // m
        g = g * 255 // m
        b = b * 255 // m
    return r, g, b


def pack565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xF8) >> 3)


def load(data, shift):
    L = lumps(data)
    off, ln = L[1]
    shaders = [data[off + 72 * i:off + 72 * i + 64].split(b'\0')[0].decode('latin1')
               for i in range(ln // 72)]
    off, ln = L[10]
    verts = []
    for i in range(ln // 44):
        x, y, z, s, t, lu, lv = struct.unpack_from('<7f', data, off + 44 * i)
        verts.append((x, y, z, lu, lv))
    off, ln = L[11]
    idx = struct.unpack_from('<%di' % (ln // 4), data, off)
    off, ln = L[13]
    surfs = []
    for i in range(ln // 104):
        f = struct.unpack_from('<12i', data, off + 104 * i)
        pw, ph = struct.unpack_from('<2i', data, off + 104 * i + 96)
        surfs.append(dict(shader=f[0], type=f[2], fv=f[3], nv=f[4], fi=f[5], ni=f[6],
                          lm=f[7], pw=pw, ph=ph))
    off, ln = L[14]
    lms = []
    for k in range(ln // (LM * LM * 3)):
        base = off + k * LM * LM * 3
        page = []
        for j in range(LM * LM):
            r, g, b = data[base + 3 * j:base + 3 * j + 3]
            page.append(pack565(*shift_rgb(r, g, b, shift)))
        lms.append(page)
    return shaders, verts, idx, surfs, lms


def area3(a, b, c):
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    cx, cy, cz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    return 0.5 * (cx * cx + cy * cy + cz * cz) ** 0.5


def rect_const(page, us, vs, margin):
    """Wszystkie teksele, z których filtr dwuliniowy (GL_CLAMP) może czytać, plus margines."""
    def span(lo, hi):
        a = int((lo * LM - 0.5) // 1) - margin
        b = int((hi * LM - 0.5) // 1) + 1 + margin
        return max(a, 0), min(b, LM - 1)
    x0, x1 = span(min(us), max(us))
    y0, y1 = span(min(vs), max(vs))
    v = page[y0 * LM + x0]
    for y in range(y0, y1 + 1):
        row = page[y * LM + x0:y * LM + x1 + 1]
        if any(p != v for p in row):
            return None, (x1 - x0 + 1) * (y1 - y0 + 1)
    return v, (x1 - x0 + 1) * (y1 - y0 + 1)


def analyse(name, data, shift, margin):
    shaders, verts, idx, surfs, lms = load(data, shift)
    n = {1: 0, 2: 0, 3: 0, 4: 0}
    for s in surfs:
        n[s['type']] = n.get(s['type'], 0) + 1
    tri_all = tri_c = 0
    a_all = a_c = a_white = 0.0
    surf_all = surf_c = 0
    sa_all = sa_c = 0.0
    hist = {}
    for s in surfs:
        if s['lm'] < 0 or s['lm'] >= len(lms) or s['type'] not in (1, 2, 3):
            continue
        page = lms[s['lm']]
        vv = verts[s['fv']:s['fv'] + s['nv']]
        if s['type'] == 2:
            # Płat: UV wewnątrz otoczki punktów kontrolnych, liczymy cały prostokąt naraz.
            us = [v[3] for v in vv]
            vs = [v[4] for v in vv]
            col, _ = rect_const(page, us, vs, margin)
            # pole: suma trójkątów siatki kontrolnej (przybliżenie)
            area = 0.0
            pw, ph = s['pw'], s['ph']
            for r in range(ph - 1):
                for c in range(pw - 1):
                    p = [vv[r * pw + c], vv[r * pw + c + 1], vv[(r + 1) * pw + c], vv[(r + 1) * pw + c + 1]]
                    area += area3(p[0], p[1], p[2]) + area3(p[1], p[3], p[2])
            tri_all += 1
            a_all += area
            surf_all += 1
            sa_all += area
            if col is not None:
                tri_c += 1
                a_c += area
                surf_c += 1
                sa_c += area
                a_white += area if col == 0xFFFF else 0
            continue
        ii = idx[s['fi']:s['fi'] + s['ni']]
        all_const = True
        scol = None
        sarea = 0.0
        for k in range(0, len(ii) - 2, 3):
            a, b, c = vv[ii[k]], vv[ii[k + 1]], vv[ii[k + 2]]
            area = area3(a, b, c)
            col, tex = rect_const(page, (a[3], b[3], c[3]), (a[4], b[4], c[4]), margin)
            tri_all += 1
            a_all += area
            sarea += area
            if col is not None:
                tri_c += 1
                a_c += area
                if col == 0xFFFF:
                    a_white += area
                hist[col] = hist.get(col, 0) + area
                if scol is None:
                    scol = col
                elif scol != col:
                    all_const = False
            else:
                all_const = False
        surf_all += 1
        sa_all += sarea
        if all_const and scol is not None:
            surf_c += 1
            sa_c += sarea
    cols = sorted(len(set(p)) for p in lms)
    print('%s: shift %d, margines %d: powierzchni wg typu %s, map światła %d, kolorów 565 na'
          ' stronę %d / %d / %d (min / mediana / max)' %
          (name, shift, margin, n, len(lms), cols[0], cols[len(cols) // 2], cols[-1]))
    print('  trójkąty ze stałą mapą: %d z %d (%.1f%%), pole %.1f%% (białe %.2f%%)' %
          (tri_c, tri_all, 100.0 * tri_c / max(tri_all, 1), 100.0 * a_c / max(a_all, 1e-9),
           100.0 * a_white / max(a_all, 1e-9)))
    print('  całe powierzchnie jednego koloru: %d z %d, pole %.1f%%' %
          (surf_c, surf_all, 100.0 * sa_c / max(sa_all, 1e-9)))
    top = sorted(hist.items(), key=lambda kv: -kv[1])[:5]
    print('  najczęstsze stałe kolory (565, udział pola świata): ' +
          ', '.join('%04x %.1f%%' % (k, 100.0 * v / a_all) for k, v in top))


def main():
    pak = sys.argv[1]
    shifts = [int(sys.argv[2])] if len(sys.argv) > 2 else [1, 2]
    z = zipfile.ZipFile(pak)
    for info in z.infolist():
        if not info.filename.lower().endswith('.bsp'):
            continue
        data = z.read(info)
        for sh in shifts:
            for m in (1, 0):
                analyse(info.filename, data, sh, m)


if __name__ == '__main__':
    main()
