# TRIDMSR.VXD: dynamiczny VxD do odczytu MTRR, PAT i tablic stron oraz zmiany typu jednego MTRR (docs/33, D7). Kod własny.
#
# Ładowany przez CreateFile("\\.\C:\TRIDTEST\TRIDMSR.VXD"), zwalniany przy zamknięciu
# uchwytu (FILE_FLAG_DELETE_ON_CLOSE). DeviceIoControl, kod 1:
#   wejście: do 16 adresów liniowych (dwordy);
#   wyjście: 100 dwordów (400 B):
#     [0]      'MTRR'
#     [1]      CPUID 1 EDX (bit 5 MSR, bit 12 MTRR, bit 16 PAT)
#     [2..3]   MTRRcap 0xFE (lo, hi)
#     [4..5]   MTRRdefType 0x2FF
#     [6..37]  zmienne MTRR 0x200..0x20F: dla każdej pary base lo, base hi, mask lo, mask hi
#     [38..39] PAT 0x277 (gdy CPUID ma PAT)
#     [40..61] stałe MTRR 0x250, 0x258, 0x259, 0x268..0x26F (gdy MTRRcap bit 8)
#     [62..64] CR0, CR3, CR4
#     [65+2i], [66+2i]  PDE i PTE adresu i (PTE 0, gdy PDE nieobecny albo strona 4 MB)
# Tablice stron czyta przez _MapPhysToLinear (usługa VMM 0x1006C), tak jak vgartd.vxd przy
# przekładzie adresów.
#
# Kod 2: zmiana typu jednego zmiennego MTRR (próba z docs/33, D7).
#   wejście: 4 dwordy {numer MTRR, oczekiwany base lo (z typem), oczekiwany mask lo, nowy typ};
#   wyjście: 4 dwordy {base lo przed, base lo żądany, mask lo, base lo po zapisie}.
#   Odmawia (błąd 87), gdy numer >= VCNT, base lo albo mask lo różnią się od oczekiwanych albo
#   nowy typ nie jest UC (0) ani WC (1). Zapis według procedury z podręcznika Intela: CLI,
#   CR0.CD = 1 i NW = 0, WBINVD, przeładowanie CR3, MTRRdefType.E = 0, zapis, przywrócenie
#   MTRRdefType, WBINVD, CR3, CR0 i flag.
#
# Budowa: as -> objcopy -O binary -> tools/mkvxd.py (Makefile w tym katalogu).

        .intel_syntax noprefix
        .text
        .globl  start
start:
# VxD_Desc_Block (0x50 B)
        .long   0                       # DDB_Next
        .word   0x0400                  # DDB_SDK_Version
        .word   0                       # DDB_Req_Device_Number (dynamiczny)
        .byte   1, 0                    # wersja 1.0
        .word   0                       # DDB_Flags
        .ascii  "TRIDMSR "              # DDB_Name
        .long   0x80000000              # DDB_Init_Order (nieokreślony)
ctrl_ptr:
        .long   ctrl - start            # DDB_Control_Proc (poprawka LE)
        .long   0, 0, 0, 0, 0, 0, 0, 0  # API V86/PM, CS:IP, Reference_Data, tablice usług
        .ascii  "verP"                  # DDB_Prev
        .long   0x50                    # DDB_Size
        .ascii  "1vsR2vsR3vsR"          # DDB_Reserved1..3

# Procedura sterująca: EAX = komunikat, ESI = DIOCPARAMETERS przy W32_DEVICEIOCONTROL (0x23).
ctrl:
        cmp     eax, 0x23
        je      ioctl
        clc
        ret

ioctl:
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        xor     eax, eax
        cmp     dword ptr [esi + 0x0C], 2
        je      setmtrr
        cmp     dword ptr [esi + 0x0C], 1       # dwIoControlCode
        jne     done                            # DIOC_OPEN, DIOC_CLOSEHANDLE i inne: sukces
        mov     edi, [esi + 0x18]               # lpvOutBuffer
        test    edi, edi
        jz      bad
        cmp     dword ptr [esi + 0x1C], 400     # cbOutBuffer
        jb      bad

        push    edi
        xor     eax, eax
        mov     ecx, 100
        rep stosd
        pop     edi
        mov     dword ptr [edi], 0x5252544D     # 'MTRR'

        mov     eax, 1
        cpuid
        mov     [edi + 4], edx
        mov     ebp, edx
        test    ebp, 0x20                       # MSR
        jz      regs
        test    ebp, 0x1000                     # MTRR
        jz      pat

        mov     ecx, 0xFE
        rdmsr
        mov     [edi + 8], eax
        mov     [edi + 12], edx
        mov     ebx, eax
        and     ebx, 0xFF                       # VCNT
        cmp     ebx, 8
        jbe     1f
        mov     ebx, 8
1:      mov     ecx, 0x2FF
        rdmsr
        mov     [edi + 16], eax
        mov     [edi + 20], edx

        push    esi
        lea     esi, [edi + 24]
        mov     ecx, 0x200
vloop:  test    ebx, ebx
        jz      vdone
        push    ecx
        rdmsr
        mov     [esi], eax
        mov     [esi + 4], edx
        pop     ecx
        inc     ecx
        push    ecx
        rdmsr
        mov     [esi + 8], eax
        mov     [esi + 12], edx
        pop     ecx
        inc     ecx
        add     esi, 16
        dec     ebx
        jmp     vloop
vdone:  pop     esi

        test    dword ptr [edi + 8], 0x100      # MTRRcap FIX
        jz      pat
        push    esi
        lea     esi, [edi + 160]
        mov     ecx, 0x250
        call    rd1
        mov     ecx, 0x258
        call    rd1
        mov     ecx, 0x259
        call    rd1
        mov     ebx, 0x268
2:      mov     ecx, ebx
        call    rd1
        inc     ebx
        cmp     ebx, 0x270
        jb      2b
        pop     esi

pat:    test    ebp, 0x10000                    # PAT
        jz      regs
        mov     ecx, 0x277
        rdmsr
        mov     [edi + 152], eax
        mov     [edi + 156], edx

regs:   mov     eax, cr0
        mov     [edi + 248], eax
        mov     eax, cr3
        mov     [edi + 252], eax
        mov     eax, cr4
        mov     [edi + 256], eax

        # tablice stron dla adresów z bufora wejściowego
        mov     ebx, [esi + 0x14]               # cbInBuffer
        shr     ebx, 2
        cmp     ebx, 16
        jbe     3f
        mov     ebx, 16
3:      mov     esi, [esi + 0x10]               # lpvInBuffer
        test    esi, esi
        jz      ok
        lea     ebp, [edi + 260]
ploop:  test    ebx, ebx
        jz      ok
        mov     eax, [edi + 252]
        and     eax, 0xFFFFF000
        call    mapphys
        cmp     eax, -1
        je      pnext
        mov     edx, [esi]
        shr     edx, 22
        mov     eax, [eax + edx * 4]            # PDE
        mov     [ebp], eax
        test    eax, 1
        jz      pnext
        test    eax, 0x80                       # strona 4 MB
        jnz     pnext
        and     eax, 0xFFFFF000
        call    mapphys
        cmp     eax, -1
        je      pnext
        mov     edx, [esi]
        shr     edx, 12
        and     edx, 0x3FF
        mov     eax, [eax + edx * 4]            # PTE
        mov     [ebp + 4], eax
pnext:  add     esi, 4
        add     ebp, 8
        dec     ebx
        jmp     ploop

ok:     mov     esi, [esp + 8]                  # DIOCPARAMETERS (zapisany ESI)
        mov     ebx, [esi + 0x20]               # lpcbBytesReturned
        test    ebx, ebx
        jz      4f
        mov     dword ptr [ebx], 400
4:      xor     eax, eax
        jmp     done
bad:    mov     eax, 87                         # ERROR_INVALID_PARAMETER
done:   pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        clc
        ret

# Kod 2: ESI = DIOCPARAMETERS (zachowany do końca).
setmtrr:
        mov     ebx, [esi + 0x10]               # lpvInBuffer
        test    ebx, ebx
        jz      bad
        cmp     dword ptr [esi + 0x14], 16
        jb      bad
        mov     edi, [esi + 0x18]               # lpvOutBuffer
        test    edi, edi
        jz      bad
        cmp     dword ptr [esi + 0x1C], 16
        jb      bad
        push    ebx
        mov     eax, 1
        cpuid
        pop     ebx
        mov     eax, edx                        # MSR (bit 5) i MTRR (bit 12)
        and     eax, 0x1020
        cmp     eax, 0x1020
        jne     bad
        mov     ecx, 0xFE
        rdmsr
        and     eax, 0xFF                       # VCNT
        mov     ebp, [ebx]                      # numer MTRR
        cmp     ebp, eax
        jae     bad
        cmp     ebp, 8
        jae     bad
        cmp     dword ptr [ebx + 12], 1         # nowy typ: UC albo WC
        ja      bad
        lea     ecx, [ebp * 2 + 0x201]
        rdmsr
        cmp     eax, [ebx + 8]
        jne     bad
        mov     [edi + 8], eax
        lea     ecx, [ebp * 2 + 0x200]
        rdmsr
        cmp     eax, [ebx + 4]
        jne     bad
        mov     [edi], eax
        and     eax, 0xFFFFFF00
        or      eax, [ebx + 12]
        mov     [edi + 4], eax
        # ECX = MSR base, EDX:EAX = nowa wartość
        push    eax
        push    edx
        push    ecx
        pushfd
        cli
        mov     eax, cr0
        push    eax                             # stary CR0
        or      eax, 0x40000000                 # CD = 1
        and     eax, 0xDFFFFFFF                 # NW = 0
        mov     cr0, eax
        wbinvd
        mov     eax, cr3
        mov     cr3, eax
        mov     ecx, 0x2FF
        rdmsr
        push    eax                             # stary MTRRdefType lo
        push    edx                             # i hi
        and     eax, 0xFFFFF7FF                 # E = 0: MTRR wyłączone na czas zapisu
        wrmsr
        mov     ecx, [esp + 16]                 # MSR base
        mov     edx, [esp + 20]
        mov     eax, [esp + 24]
        wrmsr
        pop     edx
        pop     eax
        mov     ecx, 0x2FF
        wrmsr                                   # MTRRdefType jak przed zmianą
        wbinvd
        mov     eax, cr3
        mov     cr3, eax
        pop     eax
        mov     cr0, eax                        # CR0 jak przed zmianą
        popfd
        pop     ecx
        pop     edx
        pop     eax
        rdmsr
        mov     [edi + 12], eax
        mov     ebx, [esi + 0x20]               # lpcbBytesReturned
        test    ebx, ebx
        jz      5f
        mov     dword ptr [ebx], 16
5:      xor     eax, eax
        jmp     done

# rd1: ECX = MSR, zapis do [ESI], ESI += 8
rd1:    rdmsr
        mov     [esi], eax
        mov     [esi + 4], edx
        add     esi, 8
        ret

# mapphys: EAX = adres fizyczny strony -> EAX = adres liniowy albo -1.
# _MapPhysToLinear(PhysAddr, nBytes, flags), konwencja C; zachowuje EBX, ESI, EDI, EBP.
mapphys:
        push    ecx
        push    edx
        push    0
        push    4096
        push    eax
        int     0x20
        .long   0x0001006C
        add     esp, 12
        pop     edx
        pop     ecx
        ret
