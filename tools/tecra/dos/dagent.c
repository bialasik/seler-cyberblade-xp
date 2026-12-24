/*
 * DAGENT.COM: agent Tecry dla trybu MS-DOS (docs-pl/05, „Tryb MS-DOS: dos.py”). Odpowiednik TAGENT.EXE i
 * DESK.EXE z Windows. Uruchamia programy, a w czasie ich pracy zostaje w pamięci i dalej odpowiada w sieci:
 * czyta pamięć i porty (z nich dos.py składa obraz), naciska klawisze, zatrzymuje i kończy program, resetuje
 * komputer. Całą resztę robi Mac.
 *
 *   DAGENT.COM C:\TRIDTEST\DOS\DAGENT.CFG
 *   DAGENT.CFG: token (8 bajtów), adres IP Tecry (4 bajty), port UDP (2 bajty, młodszy pierwszy), port I/O karty
 *   sieciowej (2 bajty) i jej IRQ (1 bajt) na wypadek, gdy Windows zostawi kartę bez przydziału
 *
 * Sieć: Intel 8255x (w Tecrze PRO/100 VE, 8086:2449) programowany wprost przez porty, bez sterownika
 * pakietowego. ARP, ping i UDP. Ramki odbiera przerwanie karty, a zapasowo każdy tik zegara, więc gra nie musi
 * oddawać procesora. Rozszerzacze DOS-a odbijają nieużywane przez siebie przerwania do trybu rzeczywistego.
 *
 * Datagram z Maca: token (8), numer (WORD), operacja (BYTE), flaga (BYTE), dane.
 * Odpowiedź: "DA", numer (WORD), wynik (BYTE), operacja (BYTE), dane.
 * Mac powtarza pytanie bez odpowiedzi; to samo o numerze już obsłużonym dostaje zapamiętaną odpowiedź,
 * a nie wykonuje się drugi raz. Wyniki: 0 dobrze, 1 w toku, 2 zajęty, 3 zła operacja, 4 nie w tym trybie
 * procesora, 0x80 + błąd DOS-u.
 *
 * Bezpiecznik: gdy Mac milczy przez zadany czas, agent zamyka program i wraca do Windows. Restart tylko na wyraźną
 * prośbę (LIM_BOOT), bo menu rozruchu samo wybiera Windows XP. Program, który wyłączy przerwania i stanie, zatrzymuje
 * też agenta i zostaje przycisk zasilania. Licznika TCO z ICH2-M nie używać: po resecie z niego Tecra nie startuje
 * (docs-pl/05).
 * Agent startuje z AUTOEXEC.BAT tylko raz na znacznik, więc po resecie wstaje Windows.
 */
typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned int DWORD;
typedef unsigned long long QWORD;

struct regs { WORD ax, bx, cx, dx, si, di, ds, es, flags; };

extern void dosint(int nr, struct regs *r);
extern int dosexec(const char *program, void *param);
extern void unreal(void);
extern void isr_nic(void), isr_timer(void), isr_rtc(void), isr_idle(void);
extern void isr_crit(void), isr_abort(void), isr_ret(void);
extern DWORD old_nic, old_timer, old_rtc, old_idle, isr_ss, isr_esp;

#define VERSION 15
#define CF 1

/* ------------------------------------------------------------ podstawy */

static inline void outb(WORD p, BYTE v)  { __asm__ volatile("outb %0,%1" : : "a"(v), "Nd"(p)); }
static inline void outw(WORD p, WORD v)  { __asm__ volatile("outw %0,%1" : : "a"(v), "Nd"(p)); }
static inline void outl(WORD p, DWORD v) { __asm__ volatile("outl %0,%1" : : "a"(v), "Nd"(p)); }
static inline BYTE inb(WORD p)  { BYTE v;  __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline WORD inw(WORD p)  { WORD v;  __asm__ volatile("inw %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline DWORD inl(WORD p) { DWORD v; __asm__ volatile("inl %1,%0" : "=a"(v) : "Nd"(p)); return v; }
static inline void cli(void) { __asm__ volatile("cli" : : : "memory"); }
static inline void sti(void) { __asm__ volatile("sti" : : : "memory"); }
static inline QWORD tsc(void) { QWORD v; __asm__ volatile("rdtsc" : "=A"(v)); return v; }
static inline DWORD cr0(void) { DWORD v; __asm__ volatile("smsw %0" : "=r"(v)); return v; }
static inline WORD seg(void) { WORD v; __asm__ volatile("movw %%cs,%0" : "=r"(v)); return v; }

void *memcpy(void *d, const void *s, DWORD n)
{
    void *r = d;
    __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n) : : "memory");
    return r;
}

void *memset(void *d, int v, DWORD n)
{
    void *r = d;
    __asm__ volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(v) : "memory");
    return r;
}

static int same(const void *a, const void *b, DWORD n)
{
    const BYTE *x = a, *y = b;

    while (n--)
        if (*x++ != *y++)
            return 0;
    return 1;
}

static DWORD phys(const void *p) { return ((DWORD)seg() << 4) + (DWORD)p; }

/* Pamięć poniżej 1 MB spoza naszego segmentu. */
static BYTE peek8(DWORD a)
{
    BYTE v;
    __asm__ volatile("movw %w1,%%gs\n\tmovb %%gs:(%2),%0" : "=q"(v) : "r"(a >> 4), "r"(a & 15));
    return v;
}
static WORD peek16(DWORD a) { return peek8(a) | peek8(a + 1) << 8; }
static DWORD peek32(DWORD a) { return peek16(a) | (DWORD)peek16(a + 2) << 16; }
static void poke8(DWORD a, BYTE v)
{
    __asm__ volatile("movw %w1,%%gs\n\tmovb %0,%%gs:(%2)" : : "q"(v), "r"(a >> 4), "r"(a & 15) : "memory");
}
static void poke32(DWORD a, DWORD v)
{
    int i;
    for (i = 0; i < 4; i++)
        poke8(a + i, (BYTE)(v >> i * 8));
}

#define TICKS peek32(0x46C)
#define NOW ((DWORD)(tsc() >> 20))

static DWORD mhz = 100;                     /* TSC na mikrosekundę */

static void udelay(DWORD us)
{
    QWORD s = tsc(), n = (QWORD)us * mhz;
    while (tsc() - s < n)
        ;
}

static void print(const char *s)
{
    struct regs r;

    for (; *s; s++) {
        memset(&r, 0, sizeof r);
        r.ds = r.es = seg();
        r.ax = 0x0200;
        r.dx = (BYTE)*s;
        dosint(0x21, &r);
    }
}

static void hex(DWORD v, int n)
{
    char b[9];
    int i;

    for (i = 0; i < n; i++)
        b[i] = "0123456789ABCDEF"[v >> (n - 1 - i) * 4 & 15];
    b[n] = 0;
    print(b);
}

/* ----------------------------------------------------------------- PCI */

static DWORD pci_read(DWORD bdf, int reg)
{
    outl(0xCF8, 0x80000000u | bdf << 8 | (reg & 0xFC));
    return inl(0xCFC);
}

static void pci_write(DWORD bdf, int reg, DWORD v)
{
    outl(0xCF8, 0x80000000u | bdf << 8 | (reg & 0xFC));
    outl(0xCFC, v);
}

static DWORD pci_find(DWORD id)
{
    DWORD b;

    for (b = 0; b < 0x800; b++)             /* szyny 0–7 */
        if (pci_read(b, 0) == id)
            return b;
    return ~0u;
}

/* ------------------------------------------------------- karta sieciowa */

#define NRX 8
#define RXLEN 1520

struct rfd { WORD status, cmd; DWORD link, rbd; WORD count, size; BYTE d[RXLEN]; };
struct tcb { volatile WORD status; WORD cmd; DWORD link, tbd; WORD count; BYTE thr, n; BYTE d[1520]; };

static struct rfd rx[NRX] __attribute__((aligned(16)));
static struct tcb tx __attribute__((aligned(16)));
static struct { WORD io; BYTE irq, mac[6], ip[4], up; WORD port, stray; DWORD bdf, frames, sent, resets; int next; } nic;
static BYTE cfg[17];

#define SCB_STATUS 0
#define SCB_CMD 2
#define SCB_PTR 4
#define SCB_PORT 8
#define SCB_EEPROM 14

static WORD eeprom(int bits, int addr)
{
    WORD io = nic.io + SCB_EEPROM, v = 0;
    DWORD out = 6u << bits | (DWORD)addr;
    int i;

    outw(io, 2);
    udelay(4);
    for (i = bits + 2; i >= 0; i--) {
        WORD b = (WORD)(2 | (out >> i & 1) << 2);
        outw(io, b); udelay(4);
        outw(io, b | 1); udelay(4);
        outw(io, b); udelay(4);
    }
    for (i = 0; i < 16; i++) {
        outw(io, 3); udelay(4);
        v = (WORD)(v << 1 | (inw(io) >> 3 & 1));
        outw(io, 2); udelay(4);
    }
    outw(io, 0);
    udelay(4);
    return v;
}

/* Długość adresu EEPROM: karta zeruje DO, gdy dostanie ostatni bit adresu. */
static int eeprom_bits(void)
{
    WORD io = nic.io + SCB_EEPROM;
    int i, n = 0;

    outw(io, 2);
    udelay(4);
    for (i = 2; i >= 0; i--) {
        WORD b = (WORD)(2 | (6 >> i & 1) << 2);
        outw(io, b); udelay(4);
        outw(io, b | 1); udelay(4);
        outw(io, b); udelay(4);
    }
    for (n = 1; n < 9; n++) {
        outw(io, 2); udelay(4);
        outw(io, 3); udelay(4);
        if (!(inw(io) & 8))
            break;
        outw(io, 2); udelay(4);
    }
    outw(io, 0);
    udelay(4);
    return n == 9 ? 6 : n;
}

static int scb(BYTE cmd, DWORD ptr)
{
    int i;

    for (i = 0; inb(nic.io + SCB_CMD); i++) {
        if (i > 1000)
            return 0;
        udelay(5);
    }
    outl(nic.io + SCB_PTR, ptr);
    outb(nic.io + SCB_CMD, cmd);
    for (i = 0; inb(nic.io + SCB_CMD); i++) {
        if (i > 1000)
            return 0;
        udelay(5);
    }
    return 1;
}

/* Wykonuje blok komend tx i czeka na jego koniec. */
static int cu_run(WORD cmd)
{
    int i;

    tx.status = 0;
    tx.cmd = cmd | 0x8000;                  /* EL: ostatni w liście */
    tx.link = ~0u;
    if (!scb(0x10, phys(&tx)))
        return 0;
    for (i = 0; !(tx.status & 0x8000); i++) {
        if (i > 2000)
            return 0;
        udelay(10);
    }
    return 1;
}

static void rx_start(void)
{
    int i;

    for (i = 0; i < NRX; i++) {
        rx[i].status = 0;
        rx[i].cmd = i == NRX - 1 ? 0x8000 : 0;
        rx[i].link = phys(&rx[(i + 1) % NRX]);
        rx[i].rbd = ~0u;
        rx[i].count = 0;
        rx[i].size = RXLEN;
    }
    nic.next = 0;
    scb(0x01, phys(&rx[0]));
}

static const BYTE config[22] = {
    22, 8, 0, 0, 0, 0, 0x32, 3, 1, 0, 0x2E, 0, 0x60, 0, 0xF2, 0x48, 0, 0x40, 0xF2, 0x80, 0x3F, 5
};

static int nic_reset(void)
{
    outl(nic.io + SCB_PORT, 2);             /* zatrzymaj, potem pełny reset */
    udelay(20);
    outl(nic.io + SCB_PORT, 0);
    udelay(20);
    outb(nic.io + SCB_CMD + 1, 1);          /* na razie bez przerwań */
    if (!scb(0x60, 0) || !scb(0x06, 0))     /* bazy CU i RU: adresy fizyczne */
        return 0;
    memcpy(&tx.tbd, nic.mac, 6);
    if (!cu_run(1))
        return 0;
    memcpy(&tx.tbd, config, sizeof config);
    if (!cu_run(2))
        return 0;
    rx_start();
    nic.resets++;
    return 1;
}

static int nic_init(void)
{
    static const WORD ids[] = { 0x2449, 0x1229, 0x1209 };
    DWORD i, v;
    int bits;

    for (i = 0; i < sizeof ids / sizeof *ids; i++)
        if ((nic.bdf = pci_find((DWORD)ids[i] << 16 | 0x8086)) != ~0u)
            break;
    if (nic.bdf == ~0u)
        return 0;
    if ((pci_read(nic.bdf, 0xDC) & 0xFF) == 1 && (pci_read(nic.bdf, 0xE0) & 3)) {   /* uśpiona: obudź, zachowując przydziały */
        DWORD keep[16];
        for (i = 0; i < 16; i++)
            keep[i] = pci_read(nic.bdf, (int)i * 4);
        pci_write(nic.bdf, 0xE0, pci_read(nic.bdf, 0xE0) & ~3u);
        udelay(20000);
        for (i = 1; i < 16; i++)
            pci_write(nic.bdf, (int)i * 4, keep[i]);
    }
    if (!(pci_read(nic.bdf, 0x14) & 0xFFC0)) {              /* po wyjściu z Windows: przydział z BIOS-u */
        pci_write(nic.bdf, 0x14, cfg[14] | cfg[15] << 8);
        pci_write(nic.bdf, 0x3C, (pci_read(nic.bdf, 0x3C) & ~0xFFu) | cfg[16]);
    }
    pci_write(nic.bdf, 4, (pci_read(nic.bdf, 4) & 0xFFFF) | 5);
    nic.io = (WORD)(pci_read(nic.bdf, 0x14) & 0xFFC0);
    nic.irq = (BYTE)pci_read(nic.bdf, 0x3C);
    if (nic.irq < 3 || nic.irq > 15)
        nic.irq = cfg[16];
    if (!nic.io)
        return 0;
    outl(nic.io + SCB_PORT, 0);
    udelay(20);
    outb(nic.io + SCB_CMD + 1, 1);
    bits = eeprom_bits();
    for (i = 0; i < 3; i++) {
        v = eeprom(bits, (int)i);
        nic.mac[i * 2] = (BYTE)v;
        nic.mac[i * 2 + 1] = (BYTE)(v >> 8);
    }
    return nic_reset();
}

static void nic_send(const void *head, DWORD n, const void *data, DWORD m)
{
    int i;

    for (i = 0; tx.cmd && !(tx.status & 0x8000) && i < 2000; i++)
        udelay(5);
    memcpy(tx.d, head, n);
    memcpy(tx.d + n, data, m);
    if ((n += m) < 60) {
        memset(tx.d + n, 0, 60 - n);
        n = 60;
    }
    tx.status = 0;
    tx.cmd = 0x8004;
    tx.link = tx.tbd = ~0u;
    tx.count = (WORD)(n | 0x8000);
    tx.thr = 0xE0;
    tx.n = 0;
    scb(0x10, phys(&tx));
    nic.sent++;
}

/* ------------------------------------------------------- ARP, IP i UDP */

struct eth { BYTE dst[6], src[6]; WORD type; };
struct arp { WORD hw, proto; BYTE hl, pl; WORD op; BYTE sha[6], sip[4], tha[6], tip[4]; } __attribute__((packed));
struct ip { BYTE vl, tos; WORD len, id, frag; BYTE ttl, proto; WORD sum; BYTE src[4], dst[4]; };
struct udp { WORD src, dst, len, sum; };

#define HEAD (sizeof(struct eth) + sizeof(struct ip) + sizeof(struct udp))
#define MAXDATA 1400
#define SW(x) ((WORD)((WORD)(x) << 8 | (WORD)(x) >> 8))

struct ask { BYTE token[8]; WORD nr; BYTE op, flag; BYTE d[MAXDATA + 8]; };
struct answer { BYTE id[2]; WORD nr; BYTE result, op; BYTE d[MAXDATA]; };

static BYTE token[8];
static BYTE peer[HEAD];                     /* nagłówki ostatniego pytania: dokąd odpowiadać */
static struct answer ans;                   /* ostatnia odpowiedź, także do powtórzenia */
static DWORD ans_len;
static struct ask job;                      /* operacja dla pętli głównej */
static volatile BYTE job_state;             /* 0 brak, 1 czeka albo trwa */
static DWORD job_len;

static struct {
    BYTE running, kill, killed, freeze, boot;   /* running: 1 działa, 2 agent po nim sprząta */
    WORD code, runs;
    DWORD started, took;                    /* TSC / 2^20: zegar BIOS-u DOS nastawia od nowa */
    DWORD quiet, limit;                     /* sekundy ciszy w sieci: teraz i dopuszczalne (0: bez granicy); po nich */
                                            /* koniec programu i powrót do Windows, z LIM_BOOT w końcu restart */
    char name[64];
} st;
static QWORD last_seen;                     /* TSC ostatniego pytania */
static DWORD dos_flags;                     /* adres znacznika InDOS */

static WORD sum16(const void *p, DWORD n)
{
    const WORD *w = p;
    DWORD s = 0;

    for (; n > 1; n -= 2)
        s += *w++;
    if (n)
        s += *(const BYTE *)w;
    while (s >> 16)
        s = (s & 0xFFFF) + (s >> 16);
    return (WORD)~s;
}

/* Odpowiedź pod adres z nagłówków w peer. */
static void send_answer(void)
{
    BYTE h[HEAD];
    struct eth *e = (struct eth *)h, *pe = (struct eth *)peer;
    struct ip *i = (struct ip *)(e + 1), *pi = (struct ip *)(pe + 1);
    struct udp *u = (struct udp *)(i + 1), *pu = (struct udp *)(pi + 1);

    memcpy(e->dst, pe->src, 6);
    memcpy(e->src, nic.mac, 6);
    e->type = 0x0008;
    memset(i, 0, sizeof *i);
    i->vl = 0x45;
    i->len = SW(sizeof *i + sizeof *u + 6 + ans_len);
    i->id = SW(nic.sent);
    i->ttl = 64;
    i->proto = 17;
    memcpy(i->src, nic.ip, 4);
    memcpy(i->dst, pi->src, 4);
    i->sum = sum16(i, sizeof *i);
    u->src = pu->dst;
    u->dst = pu->src;
    u->len = SW(sizeof *u + 6 + ans_len);
    u->sum = 0;
    nic_send(h, HEAD, &ans, 6 + ans_len);
}

/* ------------------------------------------ operacje w czasie przerwania */

enum {
    OP_STATUS, OP_PEEK, OP_POKE, OP_IO, OP_KBC, OP_FREEZE, OP_THAW, OP_REBOOT, OP_KILL, OP_LIMIT,
    OP_FG = 32, OP_EXEC = OP_FG, OP_READ, OP_WRITE, OP_DIR, OP_DELETE, OP_MKDIR, OP_RMDIR, OP_QUIT, OP_MODE, OP_CLOSE, OP_INT
};

static DWORD get32(const BYTE *p) { return p[0] | p[1] << 8 | p[2] << 16 | (DWORD)p[3] << 24; }

/* Dowolny adres fizyczny; powyżej 1 MB przez FS z limitem 4 GB, więc tylko w trybie rzeczywistym. */
static int flat(DWORD at, BYTE *b, DWORD n, int size, int write)
{
    BYTE a20 = inb(0x92);
    DWORD i;

    if (cr0() & 1)
        return 4;
    if (at + n <= 0x100000)
        a20 |= 2;                           /* niepotrzebne */
    if (!(a20 & 2))
        outb(0x92, (BYTE)((a20 | 2) & ~1));
    unreal();
    for (i = 0; i + size <= n; i += size, at += size, b += size) {
        if (size == 4 && !write)
            __asm__ volatile("addr32 movl %%fs:(%1),%0" : "=r"(*(DWORD *)b) : "r"(at));
        else if (size == 4)
            __asm__ volatile("addr32 movl %0,%%fs:(%1)" : : "r"(*(DWORD *)b), "r"(at) : "memory");
        else if (size == 2 && !write)
            __asm__ volatile("addr32 movw %%fs:(%1),%w0" : "=r"(*(WORD *)b) : "r"(at));
        else if (size == 2)
            __asm__ volatile("addr32 movw %w0,%%fs:(%1)" : : "r"(*(WORD *)b), "r"(at) : "memory");
        else if (!write)
            __asm__ volatile("addr32 movb %%fs:(%1),%b0" : "=q"(*b) : "r"(at));
        else
            __asm__ volatile("addr32 movb %b0,%%fs:(%1)" : : "q"(*b), "r"(at) : "memory");
    }
    if (!(a20 & 2))
        outb(0x92, (BYTE)(a20 & ~1));
    return 0;
}

/* Program na portach: 0 in8, 1 out8, 2 in16, 3 out16, 4 in32, 5 out32 (port WORD, dla out wartość),
 * 6 zakres rejestrów (port indeksu, pierwszy, ile: odczyt z portu + 1), 7 czekaj WORD µs, 8 in8 WORD razy. */
static DWORD ports(const BYTE *p, const BYTE *e, BYTE *out)
{
    BYTE *o = out;

    while (p + 3 <= e && o - out < MAXDATA - 256) {
        BYTE k = *p;
        WORD io = p[1] | p[2] << 8;
        int i;

        p += 3;
        switch (k) {
        case 0: *o++ = inb(io); break;
        case 1: outb(io, *p++); break;
        case 2: *(WORD *)o = inw(io), o += 2; break;
        case 3: outw(io, *(WORD *)p), p += 2; break;
        case 4: *(DWORD *)o = inl(io), o += 4; break;
        case 5: outl(io, get32(p)), p += 4; break;
        case 6:
            for (i = 0; i < p[1]; i++) {
                outb(io, (BYTE)(p[0] + i));
                *o++ = inb(io + 1);
            }
            p += 2;
            break;
        case 7: udelay(io); break;
        case 8:
            for (i = p[0] | p[1] << 8; i > 0 && o - out < MAXDATA; i--)
                *o++ = inb(io);
            p += 2;
            break;
        default: return (DWORD)(o - out);
        }
    }
    return (DWORD)(o - out);
}

static int kbc_wait(BYTE mask, BYTE want, int us)
{
    for (; (inb(0x64) & mask) != want; us -= 2) {
        if (us <= 0)
            return 0;
        udelay(2);
    }
    return 1;
}

/* Klawiatura pod programem, który sam ustawia jej diody: 0xED, potwierdzenie 0xFA, stan diod, 0xFA.
 *
 * Prawdziwa klawiatura wtedy milczy, a nasz klawisz wchodzi w środek i kontroler Tecry porzuca rozkaz albo bierze go za
 * stan diod. Dlatego klawisz idzie dopiero po 8 ms bez zapisu do klawiatury (najdłuższa przerwa w środku rozkazu to
 * 2,5 ms). Zapis widać po bicie 3 stanu: gaśnie po zapisie do 60h, a nasz pusty rozkaz 0xFF do 64h znowu go ustawia.
 *
 * Taki rozkaz potrafi zginąć i bez nas, gdy program nie czeka na kontroler. Gry Blue Byte stoją potem na dobre, bo czekają
 * na 0xFA bez końca (Archimedean Dynasty między menu a misją). Program bez odpowiedzi dostaje więc 0xFA od nas. */
static struct { DWORD mark, lost; WORD given; BYTE seen, wait; } kb;

#define MS(n) (((n) * 1000 * mhz >> 20) + 1)

static void kb_mark(void)
{
    outb(0x64, 0xFF);
    kbc_wait(2, 0, 1000);
    kb.mark = NOW;
}

static int kb_put(BYTE cmd, BYTE v)
{
    outb(0x64, cmd);
    if (!kbc_wait(2, 0, 10000))
        return 2;
    outb(0x60, v);
    kbc_wait(3, 1, 3000);                   /* bajt gotowy do odbioru; wcześniejszy 0xFF by go skasował */
    kb_mark();
    return 0;
}

/* Wołane z przerwań, gdy działa program. 1: ktoś czeka na odpowiedź klawiatury. Samo tylko czyta, dopóki nie minie
 * 50 ms bez niej; prawdziwa przychodzi po 2,5 ms. */
static int kb_lost(void)
{
    BYTE s = inb(0x64), last;

    if (s & 3 || peek8(0x497) & 0x40)
        return kb.wait = 0;
    last = inb(0x60);
    if (last == 0xFA || (s & 8 && last != 0xFE))
        return kb.wait = 0;
    if (!kb.wait)
        kb.wait = 1, kb.lost = NOW;
    else if (NOW - kb.lost >= MS(50)) {
        kb_put(0xD2, 0xFA);
        kb.wait = 0;
        kb.given++;
    }
    return 1;
}

/* Bajt do bufora kontrolera, jak z prawdziwej klawiatury (0xD2) albo myszy (0xD3); 2: spróbować za chwilę. */
static int kbc(BYTE cmd, BYTE v)
{
    BYTE s = inb(0x64), last;

    if (s & 3 || peek8(0x497) & 0x40)
        return 2;                           /* poprzedni bajt jeszcze nieodebrany albo BIOS ustawia diody */
    if (kb_lost())
        return 2;
    last = inb(0x60);
    if (!(s & 8) || (!kb.seen && last == 0xFA)) {
        kb.seen = 1;
        kb_mark();
        return 2;
    }
    if (NOW - kb.mark < MS(8))
        return 2;
    kb.seen = 0;
    return kb_put(cmd, v);
}

/* Przerwanie zegara RTC raz na sekundę (koniec aktualizacji czasu). */
static void rtc(int on)
{
    outb(0x70, 0x0B);
    on = on ? inb(0x71) | 0x10 : inb(0x71) & ~0x10;
    outb(0x70, 0x0B);
    outb(0x71, (BYTE)on);
    outb(0x70, 0x0C);
    inb(0x71);
}

static void reboot(void)
{
    cli();
    rtc(0);
    outb(0xCF9, 2);
    udelay(100);
    outb(0xCF9, 6);
    udelay(100000);
    outb(0x64, 0xFE);
    udelay(200000);
    for (;;)
        __asm__ volatile("pushw $0\n\tpushl $0\n\tlidtl (%%esp)\n\tint3" : : : "memory");
}

static int status(BYTE *o)
{
    struct {
        WORD version; BYTE running, job, freeze, cpu;
        WORD code, runs; DWORD ticks, now, started, took, quiet, limit, frames, resets;
        WORD stray, ss, sp, cs, ip, seg, acks; BYTE indos, mode, irq, pic1, pic2, a20; WORD mhz; char name[64];
    } __attribute__((packed)) s;
    DWORD fr = ((DWORD)(WORD)isr_ss << 4) + (WORD)isr_esp + 40;    /* gs fs es ds i pushal na stosie */

    s.version = VERSION;
    s.running = st.running; s.job = job_state; s.freeze = st.freeze;
    s.cpu = (BYTE)(cr0() & 1);
    s.code = st.code; s.runs = st.runs; s.ticks = TICKS; s.now = NOW; s.started = st.started; s.took = st.took;
    s.quiet = st.quiet; s.limit = st.limit; s.frames = nic.frames; s.resets = nic.resets;
    s.stray = nic.stray;
    s.ss = (WORD)isr_ss; s.sp = (WORD)isr_esp; s.ip = peek16(fr); s.cs = peek16(fr + 2);
    s.seg = seg(); s.acks = kb.given;
    s.indos = peek8(dos_flags); s.mode = peek8(0x449); s.irq = nic.irq; s.pic1 = inb(0x21); s.pic2 = inb(0xA1);
    s.a20 = inb(0x92); s.mhz = (WORD)mhz;
    memcpy(s.name, st.name, sizeof s.name);
    memcpy(o, &s, sizeof s);
    return sizeof s;
}

/* Wynik operacji od razu; ans.d i ans_len wypełnione. */
static BYTE quick(struct ask *q, DWORD n)
{
    ans_len = 0;
    switch (q->op) {
    case OP_STATUS:
        ans_len = (DWORD)status(ans.d);
        return 0;
    case OP_PEEK: {                         /* adres DWORD, ile WORD, szerokość BYTE */
        DWORD at = get32(q->d), k = q->d[4] | q->d[5] << 8;
        BYTE r;
        if (n < 7 || k > MAXDATA)
            return 3;
        if ((r = (BYTE)flat(at, ans.d, k, q->d[6], 0)) == 0)
            ans_len = k;
        return r;
    }
    case OP_POKE:                           /* adres DWORD, szerokość BYTE, dane */
        return n < 5 ? 3 : (BYTE)flat(get32(q->d), q->d + 5, n - 5, q->d[4], 1);
    case OP_IO:
        ans_len = ports(q->d, q->d + n, ans.d);
        return 0;
    case OP_KBC:
        return n < 2 ? 3 : (BYTE)kbc(q->d[0], q->d[1]);
    case OP_FREEZE: st.freeze = 1; return 0;
    case OP_THAW:   st.freeze = 0; return 0;
    case OP_REBOOT: st.boot = 1; return 0;
    case OP_KILL:
        if (st.running != 1)
            return 3;
        st.kill = 1;
        return 0;
    case OP_LIMIT: st.limit = get32(q->d); return 0;
    }
    return 3;
}

/* Pytanie z sieci. */
static void question(BYTE *frame, struct ask *q, DWORD n)
{
    if (n < 12 || !same(q->token, token, 8))
        return;
    n -= 12;
    last_seen = tsc();
    memcpy(peer, frame, HEAD);
    if (q->nr == ans.nr && ans.id[0]) {     /* powtórzone: ta sama odpowiedź */
        send_answer();
        return;
    }
    if (job_state) {                        /* pętla główna wypełnia teraz ans.d */
        BYTE keep[6];
        DWORD len = ans_len;
        if (q->op == OP_REBOOT)
            st.boot = 1;
        memcpy(keep, &ans, 6);
        ans.id[0] = 'D', ans.id[1] = 'A';
        ans.nr = q->nr, ans.op = q->op, ans.result = q->nr == job.nr ? 1 : 2, ans_len = 0;
        send_answer();
        memcpy(&ans, keep, 6);
        ans_len = len;
        return;
    }
    if (q->op >= OP_FG && !st.running) {
        memcpy(&job, q, n + 12);
        job.d[n] = 0;
        job_len = n;
        job_state = 1;
        return;                             /* odpowie pętla główna */
    }
    ans.id[0] = 'D', ans.id[1] = 'A';
    ans.nr = q->nr;
    ans.op = q->op;
    if (q->op >= OP_FG)
        ans.result = 2, ans_len = 0;
    else
        ans.result = quick(q, n);
    send_answer();
}

static void frame_in(BYTE *f, DWORD n)
{
    struct eth *e = (struct eth *)f;

    nic.frames++;
    if (e->type == 0x0608 && n >= sizeof *e + sizeof(struct arp)) {
        struct arp *a = (struct arp *)(e + 1);
        if (a->op != 0x0100 || !same(a->tip, nic.ip, 4))
            return;
        memcpy(e->dst, e->src, 6);
        memcpy(e->src, nic.mac, 6);
        a->op = 0x0200;
        memcpy(a->tha, a->sha, 10);
        memcpy(a->sha, nic.mac, 6);
        memcpy(a->sip, nic.ip, 4);
        nic_send(f, sizeof *e + sizeof *a, "", 0);
    } else if (e->type == 0x0008 && n >= sizeof *e + sizeof(struct ip)) {
        struct ip *i = (struct ip *)(e + 1);
        DWORD len = SW(i->len);
        if (i->vl != 0x45 || !same(i->dst, nic.ip, 4) || (i->frag & 0xFF3F) || len + sizeof *e > n)
            return;
        if (i->proto == 1 && f[34] == 8) {  /* ping */
            memcpy(e->dst, e->src, 6);
            memcpy(e->src, nic.mac, 6);
            memcpy(i->dst, i->src, 4);
            memcpy(i->src, nic.ip, 4);
            f[34] = 0;
            *(WORD *)(f + 36) = 0;
            *(WORD *)(f + 36) = sum16(f + 34, len - 20);
            nic_send(f, 14 + len, "", 0);
        } else if (i->proto == 17) {
            struct udp *u = (struct udp *)(i + 1);
            DWORD ul = SW(u->len);
            if (u->dst == SW(nic.port) && ul >= 8 && ul + 20 <= len && ul - 8 <= MAXDATA + 12)
                question(f, (struct ask *)(u + 1), ul - 8);
        }
    }
}

/* Odebrane ramki. 1, gdy karta czegoś chciała. */
static int nic_poll(void)
{
    WORD s = inw(nic.io + SCB_STATUS);
    int busy = (s & 0xFF00) != 0, i;

    if (s == 0xFFFF)
        return 0;
    if (busy)
        outw(nic.io + SCB_STATUS, s & 0xFF00);
    for (i = 0; i < NRX * 2 && (rx[nic.next].status & 0x8000); i++) {
        struct rfd *r = &rx[nic.next], *prev = &rx[(nic.next + NRX - 1) % NRX];
        if (r->status & 0x2000)
            frame_in(r->d, r->count & 0x3FFF);
        r->status = 0;
        r->count = 0;
        r->cmd = 0x8000;                    /* nowy koniec listy */
        prev->cmd = 0;
        nic.next = (nic.next + 1) % NRX;
        busy = 1;
    }
    if ((inw(nic.io + SCB_STATUS) >> 2 & 15) != 4)  /* RU stanął: zabrakło miejsca */
        rx_start();
    return busy;
}

#define LIM_BOOT 0x80000000u

static int silent(DWORD more)
{
    DWORD lim = st.limit & ~LIM_BOOT;

    return lim && st.quiet > lim + more;
}

static int service(void)
{
    QWORD t0;
    int busy;

    if (!nic.up)
        return 0;
    busy = nic_poll();
    if (st.freeze) {                        /* program stoi, my dalej odpowiadamy, najwyżej 20 s */
        t0 = tsc();
        while (st.freeze && !st.boot && (DWORD)((tsc() - t0) >> 20) < 20 * mhz) {
            nic_poll();
        }
        st.freeze = 0;
    }
    if (st.boot)
        reboot();
    if (st.running == 1)
        kb_lost();
    return busy;
}

/* Program wolno zakończyć, gdy DOS nie jest w środku operacji. */
static int may_kill(void)
{
    if (!st.kill || st.running != 1 || (cr0() & 1) || peek8(dos_flags) || peek8(dos_flags - 1))
        return 0;
    st.kill = 0;
    return st.killed = 1;
}

int on_nic(void)
{
    if (service())
        nic.stray = 0;
    else if (++nic.stray > 5000) {          /* linię trzyma inne urządzenie: zostaje odpytywanie z zegara */
        if (nic.irq >= 8)
            outb(0xA1, inb(0xA1) | 1 << (nic.irq - 8));
        else
            outb(0x21, inb(0x21) | 1 << nic.irq);
    }
    if (nic.irq >= 8)
        outb(0xA0, 0x20);
    outb(0x20, 0x20);
    return may_kill();
}

int on_timer(void)
{
    service();
    st.quiet = (DWORD)((tsc() - last_seen) >> 20) / mhz;    /* 2^20 taktów / MHz: ok. 1,05 s */
    if (silent(0)) {
        st.kill = st.running == 1;
        if ((st.limit & LIM_BOOT) && silent(120))
            reboot();
    }
    return may_kill();
}

int on_idle(void)
{
    if (st.kill && st.running == 1 && peek8(dos_flags) <= 1) {
        st.kill = 0;
        return st.killed = 1;
    }
    return 0;
}

/* --------------------------------------------------- operacje na DOS-ie */

static struct regs R;

static int dos(WORD ax, WORD bx, WORD cx, const void *dx)
{
    memset(&R, 0, sizeof R);
    R.ax = ax; R.bx = bx; R.cx = cx; R.dx = (WORD)(DWORD)dx;
    R.ds = R.es = seg();
    dosint(0x21, &R);
    return R.flags & CF ? (int)(0x80 | (R.ax & 0x7F)) : 0;
}

/* Ostatnio używany plik zostaje otwarty, bo Mac czyta i pisze go kawałkami. */
static struct { char name[80]; WORD h; BYTE open, write; } fil;

static void file_close(void)
{
    if (fil.open)
        dos(0x3E00, fil.h, 0, 0);
    fil.open = 0;
}

static DWORD len(const char *s) { DWORD n = 0; while (s[n]) n++; return n; }

static int file_open(const char *name, int write, int create)
{
    int e;

    if (fil.open && !create && fil.write == write && same(fil.name, name, len(name) + 1))
        return 0;
    file_close();
    if (len(name) >= sizeof fil.name)
        return 0x83;
    e = create ? dos(0x3C00, 0, 0, name) : dos(write ? 0x3D01 : 0x3D00, 0, 0, name);
    if (e)
        return e;
    fil.h = R.ax;
    fil.open = 1;
    fil.write = (BYTE)write;
    memcpy(fil.name, name, len(name) + 1);
    return 0;
}

static int file_seek(DWORD at)
{
    return dos(0x4200, fil.h, (WORD)(at >> 16), (const void *)(DWORD)(WORD)at);
}

static BYTE dta[128];

/* katalog\wzorzec, pomiń WORD: wpisy po 22 bajty: atrybuty, czas, data, rozmiar, nazwa 8.3 */
static int dir(const char *pat, int skip)
{
    int e = dos(0x1A00, 0, 0, dta);

    for (e = dos(0x4E00, 0, 0x37, pat); !e && ans_len + 22 <= MAXDATA; e = dos(0x4F00, 0, 0, 0)) {
        if (skip-- > 0)
            continue;
        memcpy(ans.d + ans_len, dta + 0x15, 22);
        ans_len += 22;
    }
    return e == 0x92 || (e == 0 && ans_len) ? 0 : e;
}

static void vector(int n, DWORD v) { poke32((DWORD)n * 4, v); }
static DWORD here(void (*f)(void)) { return (DWORD)seg() << 16 | (WORD)(DWORD)f; }

static DWORD ivt[256];

static int vga(DWORD at, BYTE idx, int v)       /* v < 0: odczyt */
{
    BYTE b = (BYTE)v;

    flat(at, &idx, 1, 1, 1);
    flat(at + 1, &b, 1, 1, v >= 0);
    return b;
}

/* Ubity program mógł zostawić włączony silnik 3D i rejestry karty w pamięci (glide2x.ovl). BIOS karty i Windows
 * mają zastać kartę spokojną: koniec listy, początek obrazu z CRTC, rejestry z powrotem w portach. */
static void card_quiet(void)
{
    DWORD dev = pci_find(0x99101023), m, v = 0;
    int i;

    if (dev == ~0u)
        return;
    m = pci_read(dev, 0x14) & ~15u;
    flat(m + 0x216C, (BYTE *)&v, 4, 4, 0);
    if (v == ~0u)                               /* rejestry w pamięci wyłączone: nikt silnika nie ruszał */
        return;
    for (i = 0; i < 1000; i++) {                /* koniec listy, najwyżej 1 s */
        flat(m + 0x2370, (BYTE *)&v, 4, 4, 0);
        if (!(v & 0x100))
            break;
        udelay(1000);
    }
    v = 0;
    flat(m + 0x2368, (BYTE *)&v, 4, 4, 1);
    v = 0x04000000;
    flat(m + 0x216C, (BYTE *)&v, 4, 4, 1);
    vga(m + 0x3C4, 0x0B, -1);                   /* przez lustro w pamięci: porty mogą wtedy milczeć */
    vga(m + 0x3C4, 0x0E, 0x80);
    vga(m + 0x3C4, 0x11, 0x92);
    vga(m + 0x3C4, 0x99, vga(m + 0x3C4, 0x99, -1) & ~1);        /* tablica gammy */
    vga(m + 0x3D4, 0x3A, vga(m + 0x3D4, 0x3A, -1) & ~0x20);     /* praca układu na szynie, bez czekania na */
    vga(m + 0x3D4, 0x51, vga(m + 0x3D4, 0x51, -1) & ~4);        /* odświeżenie: jak po starcie z BIOS-u karty */
    vga(m + 0x3D4, 0x62, vga(m + 0x3D4, 0x62, -1) & ~0x40);
    vga(m + 0x3D4, 0x39, vga(m + 0x3D4, 0x39, -1) & ~1);
}

/* Diody klawiatury od nowa, BIOS-em: widzi inny stan niż zapisany i wysyła cały rozkaz. Po grach z klawiszami z sieci
 * świecił sam Caps Lock, choć był wyłączony, także potem w Windows. */
static void leds(void)
{
    BYTE was = peek8(0x497);
    DWORD t = TICKS;

    poke8(0x497, was ^ 7);
    do {
        memset(&R, 0, sizeof R);
        R.ax = 0x0100;
        dosint(0x16, &R);
        if (!((peek8(0x497) ^ peek8(0x417) >> 4) & 7) && !(peek8(0x497) & 0x40))
            return;
    } while (TICKS - t < 4);
    poke8(0x497, was);
}

/* dysk\katalog, program, argumenty: trzy napisy zakończone zerem */
static int exec(char *p)
{
    static BYTE tail[130], fcb[32];
    static struct { WORD env; WORD tail, tseg, f1, s1, f2, s2; } par;
    char *dirname = p, *prog = dirname + len(dirname) + 1, *args = prog + len(prog) + 1;
    BYTE pic1 = inb(0x21), pic2 = inb(0xA1), indos = peek8(dos_flags);
    DWORD n = len(args), i;
    int e;

    file_close();
    if (dirname[0] && dirname[1] == ':') {
        dos(0x0E00, 0, 0, (void *)(DWORD)((dirname[0] | 32) - 'a'));
        if (dirname[2] && (e = dos(0x3B00, 0, 0, dirname)) != 0)
            return e;
    }
    if (n > 126)
        n = 126;
    tail[0] = (BYTE)n;
    memcpy(tail + 1, args, n);
    tail[n + 1] = 13;
    par.env = 0;
    par.tail = (WORD)(DWORD)tail, par.f1 = (WORD)(DWORD)fcb, par.f2 = (WORD)(DWORD)fcb + 16;
    par.tseg = par.s1 = par.s2 = seg();
    n = len(prog);
    memset(st.name, 0, sizeof st.name);
    memcpy(st.name, n > 63 ? prog + n - 63 : prog, n > 63 ? 63 : n);
    for (i = 0; i < 256; i++)
        ivt[i] = peek32(i * 4);
    st.started = NOW;
    st.code = 0xFFFF;
    st.runs++;
    st.killed = 0;
    kb.given = 0;
    st.running = 1;
    /* odpowiedź „uruchomiony” przed programem, bo potem pętla główna nie działa */
    cli();
    ans.nr = job.nr, ans.op = job.op, ans.result = 0, ans_len = 0;
    ans.id[0] = 'D', ans.id[1] = 'A';
    job_state = 0;
    send_answer();
    sti();
    poke32(0x23 * 4, here(isr_abort));
    e = dosexec(prog, &par);
    cli();
    poke32(0x23 * 4, here(isr_ret));
    st.running = 2;
    st.kill = 0;
    if (st.killed) {                        /* przerwana operacja DOS-u już się nie skończy */
        poke8(dos_flags, indos);
        poke8(dos_flags - 1, 0);
    }
    st.took = NOW - st.started;
    if (e)
        st.code = (WORD)(0x8000 | e);
    sti();
    if (!e) {
        dos(0x4D00, 0, 0, 0);
        st.code = R.ax;                     /* AH: sposób, AL: kod */
        if (st.killed)
            st.code = 0x7F;
    }
    if (st.killed) {                           /* program nie sprzątał: przerwania, zegar, ekran */
        cli();
        for (i = 0; i < 256; i++)
            if (i != 0x1E && i != 0x1D && i != 0x1F)
                poke32(i * 4, ivt[i]);
        outb(0x43, 0x36);
        outb(0x40, 0);
        outb(0x40, 0);
        outb(0x20, 0x11), outb(0xA0, 0x11); /* rozszerzacz DOS-a mógł przenieść IRQ na inne wektory; */
        outb(0x21, 0x08), outb(0xA1, 0x70); /* kasuje to też przerwania, w których program nas zostawił */
        outb(0x21, 0x04), outb(0xA1, 0x02);
        outb(0x21, 0x01), outb(0xA1, 0x01);
        outb(0x21, pic1), outb(0xA1, pic2);
        outb(0x61, inb(0x61) & ~3);         /* głośniczek */
        rtc(1);
        sti();
        card_quiet();
        memset(&R, 0, sizeof R);
        R.ax = 3;
        dosint(0x10, &R);
    }
    leds();
    st.running = 0;
    return -1;                              /* odpowiedź już poszła */
}

static int foreground(void)
{
    char *s = (char *)job.d;
    int e;

    switch (job.op) {
    case OP_EXEC:
        return exec(s);
    case OP_READ: {                         /* miejsce DWORD, ile WORD, nazwa */
        DWORD at = get32(job.d), n = job.d[4] | job.d[5] << 8;
        if ((e = file_open(s + 6, 0, 0)) || (e = file_seek(at)))
            return e;
        if ((e = dos(0x3F00, fil.h, (WORD)(n > MAXDATA ? MAXDATA : n), ans.d)) == 0)
            ans_len = R.ax;
        return e;
    }
    case OP_WRITE: {                        /* miejsce DWORD, długość nazwy z zerem BYTE, nazwa, dane */
        DWORD at = get32(job.d), n = job.d[4];
        if ((e = file_open(s + 5, 1, at == 0)) || (e = file_seek(at)))
            return e;
        if ((e = dos(0x4000, fil.h, (WORD)(job_len - 5 - n), s + 5 + n)) == 0 && R.ax != (WORD)(job_len - 5 - n))
            return 0x80 | 39;               /* pełny dysk */
        return e;
    }
    case OP_DIR:
        return dir(s + 2, job.d[0] | job.d[1] << 8);
    case OP_DELETE: file_close(); return dos(0x4100, 0, 0, s);
    case OP_MKDIR:  return dos(0x3900, 0, 0, s);
    case OP_RMDIR:  return dos(0x3A00, 0, 0, s);
    case OP_MODE:
        memset(&R, 0, sizeof R);
        R.ax = job.d[0];
        dosint(0x10, &R);
        return 0;
    case OP_INT: {                          /* numer, bity 1: ES:DI, 2: DS:SI, 4: DS:DX na bufor; ax–es; bufor */
        BYTE *buf = ans.d + sizeof R;
        DWORD n = job_len < 18 ? 0 : job_len - 18;
        if (job_len < 18 || n > MAXDATA - sizeof R)
            return 3;
        memset(&R, 0, sizeof R);
        memcpy(&R, job.d + 2, 16);
        memcpy(buf, job.d + 18, n);
        if (job.d[1] & 1)
            R.es = seg(), R.di = (WORD)(DWORD)buf;
        if (job.d[1] & 2)
            R.ds = seg(), R.si = (WORD)(DWORD)buf;
        if (job.d[1] & 4)
            R.ds = seg(), R.dx = (WORD)(DWORD)buf;
        dosint(job.d[0], &R);
        memcpy(ans.d, &R, sizeof R);
        ans_len = sizeof R + n;
        return 0;
    }
    case OP_CLOSE:
    case OP_QUIT:
        file_close();
        return 0;
    }
    return 3;
}

/* ------------------------------------------------------- start i koniec */

static void hooks(int on)
{
    int v = nic.irq < 8 ? nic.irq + 8 : nic.irq + 0x68;
    static BYTE pic1, pic2;

    cli();
    if (on) {
        old_nic = peek32((DWORD)v * 4);
        old_timer = peek32(8 * 4);
        old_idle = peek32(0x28 * 4);
        vector(v, here(isr_nic));
        vector(8, here(isr_timer));
        vector(0x28, here(isr_idle));
        old_rtc = peek32(0x70 * 4);
        vector(0x70, here(isr_rtc));
        pic1 = inb(0x21), pic2 = inb(0xA1);
        outb(0xA1, pic2 & ~(1 | (nic.irq >= 8 ? 1 << (nic.irq - 8) : 0)));
        outb(0x21, pic1 & ~(4 | (nic.irq < 8 ? 1 << nic.irq : 0)));
        rtc(1);
        nic.up = 1;
        outb(nic.io + SCB_CMD + 1, 0);
    } else {
        nic.up = 0;
        rtc(0);
        outb(nic.io + SCB_CMD + 1, 1);
        outl(nic.io + SCB_PORT, 2);         /* karta cicha dla sterownika Windows */
        udelay(20);
        outl(nic.io + SCB_PORT, 0);
        udelay(20);
        outb(nic.io + SCB_CMD + 1, 1);
        outb(0x21, pic1), outb(0xA1, pic2);
        vector(v, old_nic);
        vector(8, old_timer);
        vector(0x28, old_idle);
        vector(0x70, old_rtc);
    }
    sti();
}

int agent_main(void)
{
    static char name[80];
    const char *cmd = (const char *)0x81;   /* PSP: długość wiersza polecenia i sam wiersz */
    DWORD i, t, n;
    QWORD a;
    int e = 0;

    __asm__("" : "+r"(cmd));
    n = (BYTE)cmd[-1];
    while (n && *cmd == ' ')
        cmd++, n--;
    for (i = 0; i < n && i < sizeof name - 1 && cmd[i] > ' '; i++)
        name[i] = cmd[i];
    memset(&R, 0, sizeof R);
    R.ax = 3;                               /* tekst; przy starcie znika też logo Windows */
    dosint(0x10, &R);
    memset(&R, 0, sizeof R);
    R.ax = 0x1600;                          /* w oknie Windows agent nie ma czego szukać */
    dosint(0x2F, &R);
    if ((R.ax & 0x7F) || (cr0() & 1)) {
        print("DAGENT: tylko czysty tryb MS-DOS\r\n");
        return 2;
    }
    if (!name[0] || file_open(name, 0, 0) || dos(0x3F00, fil.h, sizeof cfg, cfg) || R.ax < 14) {
        print("DAGENT: brak pliku konfiguracji\r\n");
        return 3;
    }
    file_close();
    memcpy(token, cfg, 8);
    memcpy(nic.ip, cfg + 8, 4);
    nic.port = cfg[12] | cfg[13] << 8;

    for (t = TICKS; TICKS == t; )           /* takt procesora z zegara BIOS-u: 4 tiki po 54925 µs */
        ;
    a = tsc();
    for (t = TICKS; TICKS - t < 4; )
        ;
    mhz = (DWORD)((tsc() - a) >> 4) / (4 * 54925 >> 4);
    memset(&R, 0, sizeof R);
    R.ax = 0x3400;
    dosint(0x21, &R);
    dos_flags = ((DWORD)R.es << 4) + R.bx;
    R.ax = 0x2524;
    R.dx = (WORD)(DWORD)isr_crit;
    R.ds = seg();
    dosint(0x21, &R);
    R.ax = 0x2523;
    R.dx = (WORD)(DWORD)isr_ret;
    R.ds = seg();
    dosint(0x21, &R);

    if (!nic_init()) {
        print("DAGENT: karta sieciowa nie odpowiada\r\n");
        return 4;
    }
    last_seen = tsc();
    st.limit = 600;
    st.code = 0xFFFF;
    hooks(1);
    print("DAGENT: ");
    for (i = 0; i < 6; i++)
        hex(nic.mac[i], 2);
    print(", czekam na Maca. Esc: dalej do Windows\r\n");
    for (;;) {
        if (job_state) {
            ans_len = 0;
            e = foreground();
            if (e >= 0) {
                cli();
                ans.id[0] = 'D', ans.id[1] = 'A';
                ans.nr = job.nr, ans.op = job.op, ans.result = (BYTE)e;
                if (e)
                    ans_len = 0;
                job_state = 0;
                send_answer();
                sti();
            }
            if (job.op == OP_QUIT)
                break;
            continue;
        }
        if (silent(0))
            break;
        memset(&R, 0, sizeof R);
        R.ax = 0x0100;                      /* klawisz przy Tecrze */
        dosint(0x16, &R);
        if (!(R.flags & 0x40)) {
            R.ax = 0;
            dosint(0x16, &R);
            if ((R.ax & 0xFF) == 27)
                break;
        }
        __asm__ volatile("sti; hlt");
    }
    udelay(20000);
    leds();
    hooks(0);
    print("DAGENT: koniec\r\n");
    return 0;
}
