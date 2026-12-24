/*
 * glide2x.ovl: wejście modułu i przechwycenie końca programu.
 *
 * DOS/4GW woła wejście biblioteki raz, przy wczytaniu, bez znaczących argumentów. Tu tylko zerujemy .bss (loader
 * bierze pamięć taką, jaka jest) i zapamiętujemy DS, reszta czeka na pierwsze wywołanie gry (start.c). Program
 * testowy (hxd.c) też zaczyna od _ovl_clear.
 */
        .text
        .globl  _ovl_clear, _ovl_entry
_ovl_clear:
        cld
        movl    $__bss_start__, %edi
        movl    $__bss_end__, %ecx
        subl    %edi, %ecx
        xorl    %eax, %eax
        rep stosb
        movw    %ds, _ovl_ds
        ret

_ovl_entry:
        pushl   %edi
        pushl   %es
        pushl   %ds
        popl    %es
        call    _ovl_clear
        popl    %es
        popl    %edi
        movl    $1, %eax
        ret

/* INT 21h programu. Funkcja 4Ch (koniec) przy otwartym oknie Glide: najpierw oddajemy ekran i układ. */
        .globl  _ovl_int21
_ovl_int21:
        cmpb    $0x4C, %ah
        jne     1f
        pushal
        pushl   %ds
        pushl   %es
        movw    %cs:_ovl_ds, %ax
        movw    %ax, %ds
        movw    %ax, %es
        cld
        call    _g2_dos_exit
        popl    %es
        popl    %ds
        popal
1:      ljmp    *%cs:_ovl_old21

        .data
        .p2align 2
        .globl  _ovl_ds, _ovl_old21
_ovl_ds:    .long 0
_ovl_old21: .long 0, 0
