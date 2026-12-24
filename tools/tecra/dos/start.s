# DAGENT.COM: wejście, przerwania i przejścia, których nie da się zapisać w C (opis w dagent.c).
# Model tiny: CS = DS = SS, wszystko w jednym segmencie 64 KB. C jest kompilowane z -m16, więc funkcje mają
# 32-bitowe adresy powrotu (calll/retl), a ESP musi mieć wyzerowaną górną połowę.
    .code16
    .section .text.start,"x"
    .globl start
start:
    cld
    movw    $main_stack, %sp
    movzwl  %sp, %esp
    movw    $end, %bx               # oddaj DOS-owi pamięć za programem
    addw    $15, %bx
    shrw    $4, %bx
    movb    $0x4A, %ah
    int     $0x21
    xorw    %ax, %ax
    movw    $bss_start, %di
    movw    $end, %cx
    subw    %di, %cx
    rep stosb
    calll   agent_main
    movb    $0x4C, %ah
    int     $0x21

# void dosint(int nr, struct regs *r): dowolne przerwanie programowe; r: ax bx cx dx si di ds es flags
    .globl dosint
dosint:
    pushal
    pushw   %ds
    pushw   %es
    movl    40(%esp), %eax
    movb    %al, 1f+1
    movl    44(%esp), %ebp
    movw    %bp, regs_at
    movw    0(%ebp), %ax
    movw    2(%ebp), %bx
    movw    4(%ebp), %cx
    movw    6(%ebp), %dx
    movw    8(%ebp), %si
    movw    10(%ebp), %di
    movw    14(%ebp), %es
    pushw   12(%ebp)
    popw    %ds
1:  int     $0x21
    pushfw
    pushw   %ds
    pushw   %cs
    popw    %ds
    pushw   %bp
    movw    regs_at, %bp
    movzwl  %bp, %ebp
    movw    %ax, 0(%ebp)
    movw    %bx, 2(%ebp)
    movw    %cx, 4(%ebp)
    movw    %dx, 6(%ebp)
    movw    %si, 8(%ebp)
    movw    %di, 10(%ebp)
    movw    %es, 14(%ebp)
    popw    %ax                     # bp
    popw    12(%ebp)
    popw    16(%ebp)
    popw    %es
    popw    %ds
    movzwl  %sp, %esp
    popal
    cld
    retl

# int dosexec(const char *program, void *param): INT 21h AX=4B00, wynik 0 albo błąd DOS-u
    .globl dosexec
dosexec:
    pushal
    movl    36(%esp), %edx
    movl    40(%esp), %ebx
    pushw   %ds
    pushw   %es
    movw    %sp, exec_sp
    movw    $0x4B00, %ax
    int     $0x21
    cli
    movw    %cs, %cx
    movw    %cx, %ds
    movw    %cx, %ss
    movw    exec_sp, %sp
    movzwl  %sp, %esp
    sti
    cld
    jc      1f
    xorw    %ax, %ax
1:  popw    %es
    popw    %ds
    movzwl  %ax, %eax
    movl    %eax, 28(%esp)          # EAX w pushal
    popal
    retl

# Przerwania. Procedura w C działa na własnym stosie, z wyłączonymi przerwaniami.
# isr_stack jest jeden, bo żadna z nich nie włącza przerwań przed powrotem.
    .macro  ENTER_C fn
    pushal
    pushw   %ds
    pushw   %es
    pushw   %fs
    pushw   %gs
    cld
    movw    %cs, %ax
    movw    %ax, %ds
    movw    %ax, %es
    movl    %esp, isr_esp
    movw    %ss, isr_ss
    movw    %ax, %ss
    movl    $isr_stack, %esp
    calll   \fn
    movw    isr_ss, %ss
    movl    isr_esp, %esp
    .endm
    .macro  LEAVE_C
    popw    %gs
    popw    %fs
    popw    %es
    popw    %ds
    popal
    .endm

    .globl  isr_nic, isr_timer, isr_rtc, isr_idle, isr_crit, isr_abort, isr_ret
isr_nic:                            # karta sieciowa; EOI robi C. Poprzedniej procedury nie wołamy, bo
    ENTER_C on_nic                  # zastępcza procedura BIOS-u maskuje linię
    testb   %al, %al
    LEAVE_C
    jnz     kill_here
    iretw

isr_timer:                          # IRQ 0: najpierw poprzednia procedura (z EOI), potem my
    pushfw
    lcallw  *%cs:old_timer
    cli
    ENTER_C on_timer
    testb   %al, %al
    LEAVE_C
    jnz     kill_here
    iretw

isr_rtc:                            # IRQ 8, raz na sekundę: działa, gdy gra zabrała zegar
    pushfw
    lcallw  *%cs:old_rtc
    cli
    ENTER_C on_timer
    testb   %al, %al
    LEAVE_C
    jnz     kill_here
    iretw

isr_idle:                           # INT 28h: DOS czeka na klawisz, wolno mu przerwać
    pushfw
    lcallw  *%cs:old_idle
    cli
    ENTER_C on_idle
    testb   %al, %al
    LEAVE_C
    jnz     kill_here
    iretw

kill_here:                          # koniec bieżącego programu DOS-u z kodem 7Fh
    sti
    movw    $0x4C7F, %ax
    int     $0x21

isr_crit:                           # INT 24h w czasie naszych operacji na plikach: błąd zamiast pytania
    movb    $3, %al
isr_ret:
    iretw
isr_abort:                          # INT 23h uruchomionego programu: Ctrl+C go kończy
    stc
    lretw

# void unreal(void): FS z limitem 4 GB i bazą 0 (tylko w trybie rzeczywistym, przerwania wyłączone)
    .globl  unreal
unreal:
    pushl   %eax
    sgdtl   gdt_old
    xorl    %eax, %eax
    movw    %cs, %ax
    shll    $4, %eax
    addl    $gdt, %eax
    movl    %eax, gdt_new+2
    lgdtl   gdt_new
    movl    %cr0, %eax
    orb     $1, %al
    movl    %eax, %cr0
    jmp     1f
1:  movw    $8, %ax
    movw    %ax, %fs
    movl    %cr0, %eax
    andb    $0xFE, %al
    movl    %eax, %cr0
    jmp     1f
1:  xorw    %ax, %ax
    movw    %ax, %fs
    lgdtl   gdt_old
    popl    %eax
    retl

    .data
    .balign 8
gdt:
    .quad   0
    .quad   0x00CF92000000FFFF      # dane, baza 0, limit 4 GB
gdt_new:
    .word   15
    .long   0
    .balign 4
gdt_old:
    .word   0
    .long   0
    .globl  old_nic, old_timer, old_rtc, old_idle, isr_ss, isr_esp
old_nic:    .long 0
old_timer:  .long 0
old_rtc:    .long 0
old_idle:   .long 0
isr_ss:     .long 0
isr_esp:    .long 0
regs_at:    .word 0
exec_sp:    .word 0

    .section .bss
    .balign 4
    .space  1536
isr_stack:
    .space  2048
main_stack:
    .space  4
