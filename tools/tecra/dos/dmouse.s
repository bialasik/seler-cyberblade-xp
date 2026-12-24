# DMOUSE.COM: mysz dla gier DOS-owych sterowana z Maca (docs-pl/05). Zostaje w pamięci jako sterownik INT 33h.
# dos.py (krok mouse=) wpisuje nowe położenie i przyciski do skrzynki za podpisem, a najbliższy tik zegara je
# przyjmuje i woła procedurę gry, jeśli gra ją ustawiła. Prawdziwej myszy nie obsługuje.
#   DMOUSE.COM      zostań w pamięci (drugi raz: nic nie rób)
#   DMOUSE.COM U    przywróć przerwania i zwolnij pamięć; robi to dos.py przed powrotem do Windows
    .code16
    .text
    .globl  start
start:
    jmp     install
    .org    4
sig:    .ascii  "DMOUSE1\0"             # CS:0104; układ stąd do „calls” zna dos.py
flag:   .word   0                       # +8   1: w skrzynce są nowe wartości
new:    .word   0, 0, 0, 0, 0           # +10  x, y, przyciski, przesunięcie w poziomie i pionie
pos:    .word   320, 100, 0             # +20  x, y, przyciski
range:  .word   0, 639, 0, 199          # +26  zakres x, zakres y
moved:  .word   0, 0                    # +34  przesunięcie od ostatniego pytania
events: .word   0                       # +38  zdarzenia, przy których gra chce wywołania
proc:   .word   0, 0                    # +40  procedura gry
clicks: .fill   12, 2, 0                # +44  naciśnięcia lewego i prawego, potem zwolnienia: ile, x, y
calls:  .fill   64, 1, 0                # +68  ile razy gra wołała funkcje 0-3Fh
old8:   .word   0, 0
old33:  .word   0, 0

mouse:
    pushw   %ds
    pushw   %cs
    popw    %ds
    cld
    cmpw    $64, %ax
    jae     1f
    pushw   %bx
    movw    %ax, %bx
    cmpb    $255, calls(%bx)            # licznik zatrzymuje się na 255
    adcb    $0, calls(%bx)
    popw    %bx
1:  testw   %ax, %ax
    jz      reset
    cmpw    $0x21, %ax
    je      reset
    cmpw    $3, %ax
    je      where
    cmpw    $4, %ax
    je      place
    cmpw    $5, %ax
    je      count
    cmpw    $6, %ax
    je      count
    cmpw    $7, %ax
    je      rangex
    cmpw    $8, %ax
    je      rangey
    cmpw    $0xB, %ax
    je      motion
    cmpw    $0xC, %ax
    je      handler
    cmpw    $0x14, %ax
    je      swap
    cmpw    $0x15, %ax
    je      size
    cmpw    $0x1B, %ax
    je      speed
    cmpw    $0x24, %ax
    je      version
done:
    popw    %ds
    iretw

reset:
    pushw   %di
    pushw   %es
    pushw   %ds
    popw    %es
    movw    $320, pos
    movw    $100, pos+2
    movw    $0, pos+4
    movw    $0, range
    movw    $639, range+2
    movw    $0, range+4
    movw    $199, range+6
    movw    $moved, %di                 # moved, events, proc, clicks
    pushw   %cx
    movw    $17, %cx
    xorw    %ax, %ax
    rep stosw
    popw    %cx
    popw    %es
    popw    %di
    movw    $0xFFFF, %ax
    movw    $2, %bx
    jmp     done
where:
    movw    pos+4, %bx
    movw    pos, %cx
    movw    pos+2, %dx
    jmp     done
place:
    movw    %cx, pos
    movw    %dx, pos+2
    jmp     done
count:
    pushw   %si
    andw    $1, %bx                     # lewy albo prawy
    imulw   $6, %bx, %si
    cmpw    $6, %ax
    jne     1f
    addw    $12, %si
1:  movw    pos+4, %ax
    movw    clicks+2(%si), %cx
    movw    clicks+4(%si), %dx
    xorw    %bx, %bx
    xchgw   clicks(%si), %bx
    popw    %si
    jmp     done
rangex:
    movw    %cx, range
    movw    %dx, range+2
    jmp     done
rangey:
    movw    %cx, range+4
    movw    %dx, range+6
    jmp     done
motion:
    xorw    %cx, %cx
    xchgw   moved, %cx
    xorw    %dx, %dx
    xchgw   moved+2, %dx
    jmp     done
handler:
    movw    %cx, events
    movw    %dx, proc
    movw    %es, proc+2
    jmp     done
swap:
    xchgw   events, %cx
    xchgw   proc, %dx
    pushw   %ax
    movw    %es, %ax
    xchgw   proc+2, %ax
    movw    %ax, %es
    popw    %ax
    jmp     done
size:
    movw    $64, %bx
    jmp     done
speed:
    movw    $50, %bx
    movw    $50, %cx
    movw    $50, %dx
    jmp     done
version:
    movw    $0x0626, %bx                # wersja 6.26, mysz PS/2, IRQ 12
    movw    $0x040C, %cx
    jmp     done

tick:                                   # IRQ 0: najpierw poprzednia procedura (z EOI), potem skrzynka
    pushfw
    lcallw  *%cs:old8
    cmpw    $0, %cs:flag
    je      1f
    pushaw
    pushw   %ds
    pushw   %es
    pushw   %cs
    popw    %ds
    call    accept
    popw    %es
    popw    %ds
    popaw
1:  iretw

accept:
    movw    $0, flag
    xorw    %bp, %bp                    # co się stało: bity jak w funkcji 0Ch
    movw    new+6, %si
    movw    new+8, %di
    addw    %si, moved
    addw    %di, moved+2
    movw    new, %cx
    movw    $range, %bx
    call    clamp
    movw    %cx, %ax
    movw    new+2, %cx
    movw    $range+4, %bx
    call    clamp
    movw    %cx, %dx
    movw    %ax, %cx
    movw    %cx, %ax
    xorw    pos, %ax
    movw    %dx, %bx
    xorw    pos+2, %bx
    orw     %bx, %ax
    orw     %si, %ax
    orw     %di, %ax
    jz      1f
    incw    %bp
1:  movw    %cx, pos
    movw    %dx, pos+2
    movw    new+4, %bx
    movw    pos+4, %ax
    movw    %bx, pos+4
    xorw    %bx, %ax                    # przyciski, które się zmieniły
    pushw   %si
    testb   $1, %al
    jz      3f
    movw    $clicks, %si
    movw    $2, %cx
    testb   $1, %bl
    jnz     2f
    addw    $12, %si
    shlw    $1, %cx
2:  call    click
3:  testb   $2, %al
    jz      5f
    movw    $clicks+6, %si
    movw    $8, %cx
    testb   $2, %bl
    jnz     4f
    addw    $12, %si
    shlw    $1, %cx
4:  call    click
5:  popw    %si
    testw   %bp, events
    jz      6f
    movw    %bp, %ax
    movw    pos, %cx
    lcallw  *proc
6:  ret

click:                                  # SI: licznik, CX: bit zdarzenia
    orw     %cx, %bp
    incw    (%si)
    movw    pos, %cx
    movw    %cx, 2(%si)
    movw    %dx, 4(%si)
    ret

clamp:                                  # CX w zakres spod BX
    cmpw    (%bx), %cx
    jge     1f
    movw    (%bx), %cx
1:  cmpw    2(%bx), %cx
    jle     2f
    movw    2(%bx), %cx
2:  ret

install:                                # stąd pamięć nie zostaje
    movb    0x82, %al                   # DL: litera z wiersza poleceń, jeśli jest
    andb    $0xDF, %al
    cmpb    $2, 0x80
    jae     1f
    movb    $0, %al
1:  movb    %al, %dl
    movw    $0x3533, %ax
    int     $0x21                       # ES:BX = obecny INT 33h
    movw    $sig, %si
    movw    %si, %di
    movw    $8, %cx
    cld
    repe cmpsb
    je      2f
    cmpb    $'U, %dl
    je      1f                          # nie ma czego zdejmować
    movw    %bx, old33
    movw    %es, old33+2
    movw    $0x3508, %ax
    int     $0x21
    movw    %bx, old8
    movw    %es, old8+2
    movw    $tick, %dx
    movw    $0x2508, %ax
    int     $0x21
    movw    $mouse, %dx
    movw    $0x2533, %ax
    int     $0x21
    movw    0x2C, %es                   # środowisko niepotrzebne
    movb    $0x49, %ah
    int     $0x21
    movw    $install+15, %dx
    shrw    $4, %dx
    movw    $0x3100, %ax
    int     $0x21
1:  movw    $0x4C00, %ax
    int     $0x21
2:  cmpb    $'U, %dl                    # już jest: ES to jego segment
    jne     1b
    pushw   %es
    movw    $0x3508, %ax
    int     $0x21
    movw    %es, %cx
    popw    %es
    movw    %es, %ax
    cmpw    %ax, %cx                    # ktoś przejął zegar po nim: zostaje
    jne     3f
    cmpw    $tick, %bx
    jne     3f
    ldsw    %es:old8, %dx
    movw    $0x2508, %ax
    int     $0x21
    ldsw    %es:old33, %dx
    movw    $0x2533, %ax
    int     $0x21
    movb    $0x49, %ah
    int     $0x21
    jmp     1b
3:  movw    $0x4C01, %ax
    int     $0x21
