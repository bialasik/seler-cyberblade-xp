/* Osobna seria w D3DBENCH, tylko dla Tecry 8200 z pośrednikiem i HAL 6046.
 * Stan oryginału tylko odczytujemy. Rejestr przywracamy przed pierwszą klatką. */
#include "tridcap.h"
#include "tridev.h"
#define VB_BASE 0xb00b0000u
#define VB_READ(offset) (*(volatile DWORD *)(VB_BASE + (offset)))
#define VB_KEY "System\\CurrentControlSet\\Services\\Class\\Display\\0001\\tConfig"
#define VB_VALUE "VertexBufEnable"
#define VB_LIMIT (256u << 10)

static int vb_flag(void)
{
    BYTE *p = (BYTE *)VB_READ(0x5cb88);
    if (!p || IsBadReadPtr(p, 0x544))
        return -1;
    return !!(p[0x543] & 8);
}

static int vb_known(void)
{
    IMAGE_DOS_HEADER *d = (IMAGE_DOS_HEADER *)VB_BASE;
    IMAGE_NT_HEADERS *nt;
    if (!bench_ring() || IsBadReadPtr(d, 4096) || d->e_magic != IMAGE_DOS_SIGNATURE ||
        (DWORD)d->e_lfanew > 4096-sizeof *nt)
        return 0;
    nt = (IMAGE_NT_HEADERS *)(VB_BASE + d->e_lfanew);
    return nt->Signature == IMAGE_NT_SIGNATURE && nt->FileHeader.TimeDateStamp == 0x3a778660 &&
           nt->OptionalHeader.SizeOfImage == 0x69000;
}

/* Sam odczyt jednej wartości. Działa też po restarcie, przed DirectDraw. */
static int vb_check(void)
{
    HKEY key;
    BYTE value[16] = {0};
    DWORD type = 0, size = sizeof value;
    LONG rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE,VB_KEY,0,KEY_QUERY_VALUE,&key);
    if (rc != ERROR_SUCCESS)
        return 2;
    rc = RegQueryValueExA(key,VB_VALUE,NULL,&type,value,&size);
    RegCloseKey(key);
    out("HKLM\\%s\\%s rc=%ld type=%lu size=%lu first=%02x\r\n",
        VB_KEY,VB_VALUE,rc,type,size,(unsigned)value[0]);
    return rc == ERROR_FILE_NOT_FOUND ? 0 : rc == ERROR_SUCCESS && type == REG_SZ &&
           (size == 1 || (size == 2 && !value[1])) && value[0] == '0' ? 0 : 3;
}

/* Migawki wyłącznie czytelnych pól znanych z MMIOSCAN. Bez I/O pod blokadą. */
static int vb_state(const char *stage)
{
    static const DWORD regs[] = {
        0x234c,0x2350,0x2354,0x2368,0x236c,0x2370,0x2800,0x2818,0x281c,
        0x2a00,0x2a04,0x2a08,0x2a0c,0x2a10,0x2a1c,0x2a20,0x2a24,
        0x2c00,0x2c04,0x2f04,0x2f08,0x2f40,0x2f44,0x2f48,0x2f4c,0x2f50
    };
    TRIDEV_RING *ring = bench_ring_ptr();
    DWORD v[sizeof regs/sizeof *regs], flags, lists, fetch;
    DDSURFACEDESC2 d;
    BYTE *p = (BYTE *)VB_READ(0x5cb88);
    if (!ring || (ring->hal_mode != TRIDEV_MODE_NEW && ring->hal_mode != TRIDEV_MODE_MEASURE)
        || !ring->g_flat || !ring->mmio || !p || IsBadReadPtr(p,0x544))
        return -1;
    ZeroMemory(&d,sizeof d);
    d.dwSize = sizeof d;
    CHECK(2130, IDirectDrawSurface7_Lock(g_back,NULL,&d,DDLOCK_WAIT | DDLOCK_READONLY,NULL));
    flags = *(volatile DWORD *)(ring->g_flat+0x56);
    lists = VB_READ(0x5d0f4);
    fetch = VB_READ(0x5d134);
    for (unsigned i=0; i<sizeof regs/sizeof *regs; i++)
        v[i] = *(volatile DWORD *)(ring->mmio+regs[i]);
    CHECK(2131, IDirectDrawSurface7_Unlock(g_back,NULL));
    out("state %s active=%d flags=%08lx lists=%lu fetch=%lu GART=%08lx/%08lx pool=%08lx/%08lx\r\n",
        stage,vb_flag(),flags,lists,fetch,VB_READ(0x5c930),VB_READ(0x5c92c),
        VB_READ(0x5c8c0),VB_READ(0x5c8c4));
    out("mode=%lu P543=%02x DD0=%08lx/%08lx DD1=%08lx/%08lx\r\n",
        (DWORD)ring->hal_mode,(unsigned)p[0x543],
        *(DWORD *)(p+0xfc),*(DWORD *)(p+0x1e0),
        *(DWORD *)(p+0x1cc+0xfc),*(DWORD *)(p+0x1cc+0x1e0));
    for (unsigned i=0; i<sizeof regs/sizeof *regs; i++)
        out(" %04lx=%08lx",regs[i],v[i]);
    out("\r\n");
    return 0;
}

/* Migawka jednego przebiegu, od Clear do synchronizacji po Flip. */
static DWORD vb_data[VB_LIMIT/4];
static TRIDCAP_HDR vb_header;
static int vb_capture(HANDLE file, DWORD test, DWORD buf, DWORD start)
{
    DWORD endbuf = VB_READ(0x5c88c), end = VB_READ(0x5c910), ptr = start;
    DWORD size = VB_READ(0x5c880), count = VB_READ(0x5c884), total = 0, bytes;
    TRIDCAP_REC rec = {0};
    if (!count || count > 8 || size > (4u<<20))
        return -1;
    /* 6046 potrafi zachować piąty opis w łańcuchu przy liczniku 4. */
    for (DWORD k = 0; k < 5; k++) {
        DWORD base, stop, len;
        if (buf < VB_BASE+0x5caa0 || buf >= VB_BASE+0x5caa0+5*24 ||
            (buf-VB_BASE-0x5caa0)%24)
            return -1;
        base = *(DWORD *)(buf+4);
        stop = buf == endbuf ? end : *(DWORD *)(buf+8);
        if (!ptr)
            ptr = base;
        len = stop-ptr;
        out("  %08lx base=%08lx from=%08lx stop=%08lx next=%08lx\r\n",
            buf,base,ptr,stop,*(DWORD *)(buf+20));
        if (ptr < base || stop-base > size || len > VB_LIMIT-total || (len&3) ||
            (len && IsBadReadPtr((void *)ptr,len)))
            return -1;
        CopyMemory(vb_data+total/4, (void *)ptr, len);
        total += len;
        if (buf == endbuf)
            break;
        buf = *(DWORD *)(buf+20);
        ptr = 0;
    }
    if (buf != endbuf || !total)
        return -1;
    rec.tag = TRIDCAP_RTAG;
    rec.mark = test;
    rec.nwords = total/4;
    rec.p0 = start;
    rec.p1 = end;
    if (!WriteFile(file,&rec,sizeof rec,&bytes,NULL) || bytes != sizeof rec ||
        !WriteFile(file,vb_data,total,&bytes,NULL) || bytes != total)
        return -1;
    vb_header.used += sizeof rec+total;
    vb_header.records++;
    out(" capture=%lu B\r\n",total);
    return 0;
}

static LPDIRECT3DVERTEXBUFFER7 vb_pool[3];
static LONGLONG vb_time[6];
static int vb_small;
static LONGLONG vb_readback;
static DWORD vb_pixels, vb_corner;
static WORD vb_image[640*480];

static int vb_upload(LPDIRECT3DVERTEXBUFFER7 vb, int indexed)
{
    void *ptr;
    CHECK(2101, IDirect3DVertexBuffer7_Lock(vb, DDLOCK_WAIT | DDLOCK_WRITEONLY |
                                           DDLOCK_DISCARDCONTENTS, &ptr, NULL));
    CopyMemory(ptr, indexed ? g_qv : g_tris, indexed ? sizeof g_qv : sizeof g_tris);
    CHECK(2102, IDirect3DVertexBuffer7_Unlock(vb));
    if (vb_trace)
        out("VB lock=%08lx indexed=%d\r\n",(DWORD)ptr,indexed);
    return 0;
}

enum { VB_DYNAMIC, VB_STATIC, VB_ROTATE, VB_INDEX, VB_INDEX_DYNAMIC, VB_CPU, VB_CPU_INDEX };
static int vb_frame(int kind, DWORD f, DWORD *hash)
{
    LPDIRECT3DVERTEXBUFFER7 vb = vb_pool[kind == VB_ROTATE ? f%3 : 0];
    LONGLONG t = now(), t1;
    CHECK(2110, IDirect3DDevice7_Clear(g_dev,0,NULL,D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
                                      0xff203040,1.0f,0));
    CHECK(2111, IDirect3DDevice7_BeginScene(g_dev));
    t1 = now();
    vb_time[0] += t1-t;
    if (kind == VB_DYNAMIC || kind == VB_ROTATE || kind == VB_INDEX_DYNAMIC)
        if (vb_upload(vb,kind == VB_INDEX_DYNAMIC) < 0)
            return -1;
    t = now();
    vb_time[1] += t-t1;
    if (vb_small) {
        /* Ten sam podzbiór co w pierwszej partii vb0/vb1. Małe DrawPrimitive
         * runtime może kopiować do własnego bufora zamiast przekazać adres RAM. */
        for (DWORD i=0; i<4; i++) {
            if (kind == VB_CPU) {
                CHECK(2140, IDirect3DDevice7_DrawPrimitive(g_dev,D3DPT_TRIANGLELIST,
                      FVF_TLV,g_tris+i*6,6,D3DDP_WAIT));
            } else if (kind == VB_CPU_INDEX) {
                CHECK(2141, IDirect3DDevice7_DrawIndexedPrimitive(g_dev,D3DPT_TRIANGLELIST,
                      FVF_TLV,g_qv+i*4,4,g_qi,6,D3DDP_WAIT));
            } else if (kind == VB_INDEX || kind == VB_INDEX_DYNAMIC) {
                CHECK(2142, IDirect3DDevice7_DrawIndexedPrimitiveVB(g_dev,D3DPT_TRIANGLELIST,
                      vb,i*4,4,g_qi,6,D3DDP_WAIT));
            } else {
                CHECK(2143, IDirect3DDevice7_DrawPrimitiveVB(g_dev,D3DPT_TRIANGLELIST,
                      vb,i*6,6,D3DDP_WAIT));
            }
        }
    } else if (kind == VB_CPU || kind == VB_CPU_INDEX) {
        if ((kind == VB_CPU ? f_tris(f) : f_itris(f)) < 0)
            return -1;
    } else {
        for (DWORD b = 0; b < NTRI/BATCH; b++) {
            if (kind == VB_INDEX || kind == VB_INDEX_DYNAMIC) {
                CHECK(2112, IDirect3DDevice7_DrawIndexedPrimitiveVB(g_dev,D3DPT_TRIANGLELIST,
                      vb,b*BATCH*2,BATCH*2,g_qi,BATCH*3,D3DDP_WAIT));
            } else {
                CHECK(2113, IDirect3DDevice7_DrawPrimitiveVB(g_dev,D3DPT_TRIANGLELIST,
                      vb,b*BATCH*3,BATCH*3,D3DDP_WAIT));
            }
        }
    }
    t1 = now();
    vb_time[2] += t1-t;
    CHECK(2114, IDirect3DDevice7_EndScene(g_dev));
    t = now();
    vb_time[3] += t-t1;
    if (hash) {
        DDSURFACEDESC2 d;
        DWORD h = 2166136261u;
        ZeroMemory(&d,sizeof d);
        d.dwSize = sizeof d;
        CHECK(2115, IDirectDrawSurface7_Lock(g_back,NULL,&d,DDLOCK_WAIT | DDLOCK_READONLY,NULL));
        t1 = now();
        vb_corner = *(volatile WORD *)d.lpSurface;
        vb_pixels = 0;
        for (DWORD y=0; y<g_h; y++) {
            WORD *p = (WORD *)((BYTE *)d.lpSurface+y*d.lPitch);
            for (DWORD x=0; x<g_w; x++) {
                WORD c = p[x];
                h = (h ^ c)*16777619u;
                vb_pixels += c != vb_corner;
                if (vb_small)
                    vb_image[y*g_w+x] = c;
            }
        }
        vb_readback = now()-t1;
        CHECK(2116, IDirectDrawSurface7_Unlock(g_back,NULL));
        *hash = h;
    }
    CHECK(2117, present());
    pump();
    vb_time[4] += now()-t;
    return 0;
}

/* Trójkąty zaczynają się w (1,1), ale przy błędzie GPU także piksel (0,0)
 * może być zmieniony. Rozstrzyga porównanie całych klatek. */
static WORD vb_ref[640*480];
static DWORD vb_diff(void)
{
    DWORD n = 0;
    for (unsigned i=0; i<640*480; i++)
        n += vb_image[i] != vb_ref[i];
    return n;
}

static int vb_run(HANDLE file)
{
    static const char *names[] = {"dynamic","static","rotate","indexed","idx-dyn","cpu","cpu-idx"};
    static const int order[] = {VB_CPU,VB_CPU_INDEX,VB_DYNAMIC,VB_STATIC,VB_ROTATE,VB_INDEX,VB_INDEX_DYNAMIC};
    DWORD ref[2] = {0}, frames = file ? 0 : 60;
    D3DVERTEXBUFFERDESC desc;
    vb_pool[0] = g_vb;
    ZeroMemory(&desc,sizeof desc);
    desc.dwSize = sizeof desc;
    CHECK(2120, IDirect3DVertexBuffer7_GetVertexBufferDesc(g_vb,&desc));
    out("VB caps=%08lx vertices=%lu FVF=%08lx\r\n",desc.dwCaps,desc.dwNumVertices,desc.dwFVF);
    for (int i=1; i<3; i++)
        CHECK(2121, IDirect3D7_CreateVertexBuffer(g_d3d,&desc,&vb_pool[i],0));
    if (set_tex(NULL) < 0)
        return -1;
    CHECK(2122, IDirect3DDevice7_SetRenderState(g_dev,D3DRENDERSTATE_ZENABLE,D3DZB_TRUE));
    CHECK(2123, IDirect3DDevice7_SetRenderState(g_dev,D3DRENDERSTATE_ZWRITEENABLE,TRUE));
    for (unsigned k=0; k<sizeof order/sizeof *order; k++) {
        int kind = order[k], idx = kind == VB_CPU_INDEX || kind == VB_INDEX || kind == VB_INDEX_DYNAMIC;
        DWORD hash, first = 0, buf = 0, ptr = 0, elapsed;
        LONGLONG start, last;
        mark(30+kind);
        if ((kind == VB_STATIC || kind == VB_INDEX) && vb_upload(g_vb,idx)<0)
            return -1;
        if (file) {
            buf = VB_READ(0x5c88c);
            ptr = VB_READ(0x5c910);
        }
        start = now();
        vb_readback = 0;
        if (vb_frame(kind,0,vb_small ? &first : NULL)<0)
            return -1;
        CHECK(2124, sync());
        elapsed = us(now()-start-vb_readback);
        if (vb_small) {
            out("first %lu hash=%08lx corner=%04lx unlike_corner=%lu draw+sync=%lu us readback=%lu us\r\n",
                40u+kind,first,vb_corner,vb_pixels,elapsed,us(vb_readback));
            CopyMemory(vb_ref,vb_image,sizeof vb_ref);
        }
        if (file && elapsed>200000) {
            out("slow first frame, stop\r\n");
            vb_capture(file,40+kind,buf,ptr);
            return -1;
        }
        if (file && (vb_capture(file,40+kind,buf,ptr)<0 || vb_state(names[kind])<0))
            return -1;
        buf = VB_READ(0x5c88c);
        ptr = VB_READ(0x5c910);
        start = now();
        if (vb_frame(kind,1,&hash)<0)
            return -1;
        CHECK(2125, sync());
        /* Odczyt 307200 słów z VRAM na CPU może sam przekroczyć 200 ms.
         * Mierz Lock i synchronizację, pomiń pętlę odczytu i zapis TCAP. */
        elapsed = us(now()-start-vb_readback);
        if (file)
            out("draw+sync=%lu us readback=%lu us\r\n",elapsed,us(vb_readback));
        if (kind == VB_CPU || kind == VB_CPU_INDEX)
            ref[idx] = hash;
        out("%lu %s hash=%08lx match=%d\r\n",30u+kind,names[kind],hash,hash == ref[idx]);
        if (file && vb_capture(file,30+kind,buf,ptr)<0) {
            out("capture failed buf=%08lx ptr=%08lx end=%08lx/%08lx\r\n",
                buf,ptr,VB_READ(0x5c88c),VB_READ(0x5c910));
            return -1;
        }
        if (vb_small) {
            DWORD diff = vb_diff();
            out("second %lu corner=%04lx unlike_corner=%lu diff=%lu\r\n",30u+kind,vb_corner,vb_pixels,diff);
            if (diff)
                return -1;
        }
        if (file && elapsed>200000) {
            out("slow second frame, stop\r\n");
            return -1;
        }
        if (hash != ref[idx])
            return -1;
        if (file)
            continue;
        ZeroMemory(vb_time,sizeof vb_time);
        start = now();
        for (DWORD f=0; f<frames; f++)
            if (vb_frame(kind,f,NULL)<0)
                return -1;
        last = now();
        CHECK(2126, sync());
        vb_time[5] = now()-last;
        out(" us/frame=%lu clear+begin=%lu upload=%lu draw=%lu end=%lu flip=%lu drain=%lu\r\n",
            us(now()-start)/frames,us(vb_time[0])/frames,us(vb_time[1])/frames,us(vb_time[2])/frames,
            us(vb_time[3])/frames,us(vb_time[4])/frames,us(vb_time[5])/frames);
    }
    mark(0);
    return 0;
}

static int vb_suite(int enable, const char *path)
{
    HKEY key;
    BYTE old[16];
    DWORD type, n = sizeof old, bytes;
    LONG rc;
    HANDLE file = NULL;
    int status = 1, ready;
    if (!vb_known() || RegOpenKeyExA(HKEY_LOCAL_MACHINE,VB_KEY,0,
          KEY_QUERY_VALUE | (enable ? KEY_SET_VALUE : 0),&key) != ERROR_SUCCESS) {
        out("unknown HAL or missing tConfig\r\n");
        return 2;
    }
    rc = RegQueryValueExA(key,VB_VALUE,NULL,&type,old,&n);
    out("registry rc=%ld size=%lu pre=%d request=%d\r\n",rc,n,vb_flag(),enable);
    if (rc != ERROR_FILE_NOT_FOUND &&
        (rc || type != REG_SZ || !n || n>2 || old[0]!='0' || (n==2 && old[1]))) {
        RegCloseKey(key);
        return 3;
    }
    if (enable && RegSetValueExA(key,VB_VALUE,0,REG_SZ,(const BYTE *)"1",2)) {
        RegCloseKey(key);
        return 4;
    }
    out("small=%d\r\n",vb_small);
    vb_trace = path != NULL;
    ready = init();
    if (enable) {
        LONG restored = rc == ERROR_FILE_NOT_FOUND ? RegDeleteValueA(key,VB_VALUE)
                        : RegSetValueExA(key,VB_VALUE,0,type,old,n);
        out("registry restore=%ld\r\n",restored);
        if (restored)
            ready = -1;
    }
    RegCloseKey(key);
    if (vb_check() || ready<0 || g_windowed)
        goto done;
    out("active=%d ring=%lu x %lu KB\r\n",vb_flag(),VB_READ(0x5c884),VB_READ(0x5c880)/1024);
    if (vb_flag()!=enable || (vb_trace && vb_state("before-draw")<0))
        goto done;
    if (path) {
        file = CreateFileA(path,GENERIC_WRITE,0,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
        if (file == INVALID_HANDLE_VALUE) {
            file = NULL;
            goto done;
        }
        vb_header.magic = TRIDCAP_MAGIC;
        vb_header.version = TRIDCAP_VERSION;
        vb_header.base = VB_BASE;
        vb_header.budget = VB_LIMIT;
        if (!WriteFile(file,&vb_header,sizeof vb_header,&bytes,NULL) || bytes != sizeof vb_header)
            goto done;
    }
    status = vb_run(file)<0;
done:
    if (file) {
        vb_header.size = sizeof vb_header + vb_header.used;
        if (SetFilePointer(file,0,NULL,FILE_BEGIN) != 0 ||
            !WriteFile(file,&vb_header,sizeof vb_header,&bytes,NULL) || bytes != sizeof vb_header)
            status = 1;
        CloseHandle(file);
    }
    for (int i=1; i<3; i++)
        if (vb_pool[i])
            IDirect3DVertexBuffer7_Release(vb_pool[i]);
    cleanup();
    out("status=%d step=%d hr=%08lx post=%d\r\n",status,g_step,(DWORD)g_hr,vb_flag());
    return status;
}
