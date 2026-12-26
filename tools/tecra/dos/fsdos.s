# FSDOS.COM: zajmuje ekran na podaną liczbę sekund (domyślnie 8) i kończy. Do prób przejścia na pełnoekranowy DOS
# w trakcie Direct3D (tools/tecra/dosswitch.py, skrót z pełnym ekranem).
#   FSDOS 8     tryb tekstowy
#   FSDOS 8g    tryb 13h, przez cały czas pisze po pamięci VGA
    .code16
    .text
    .globl  start
start:
    cld
    movw    $0x81, %si
    xorw    %cx, %cx                    # sekundy
    xorw    %bp, %bp                    # 1: grafika
1:  lodsb
    cmpb    $13, %al
    je      3f
    cmpb    $'g', %al
    jne     2f
    incw    %bp
2:  subb    $'0', %al
    cmpb    $9, %al
    ja      1b
    cbtw
    imulw   $10, %cx, %cx
    addw    %ax, %cx
    jmp     1b
3:  testw   %cx, %cx
    jnz     4f
    movw    $8, %cx
4:  imulw   $18, %cx, %cx               # tyknięcia zegara, 18,2 na sekundę
    movw    $0x0003, %ax
    testw   %bp, %bp
    jz      5f
    movb    $0x13, %al
5:  int     $0x10
    movw    $text, %dx
    movb    $9, %ah
    int     $0x21
    movw    $0x40, %ax
    movw    %ax, %fs
    movw    $0xA000, %ax
    movw    %ax, %es
    movw    %fs:0x6C, %bx
6:  testw   %bp, %bp
    jz      7f
    movw    %fs:0x6C, %ax               # kolor zmienia się z czasem
    movw    $0x1900, %di                # pod napisem
    pushw   %cx
    movw    $0x7000, %cx
    rep stosw
    popw    %cx
7:  movw    $0x1680, %ax                # oddaj czas innym maszynom wirtualnym
    int     $0x2F
    movw    %fs:0x6C, %ax
    subw    %bx, %ax
    cmpw    %cx, %ax
    jb      6b
    movw    $0x0003, %ax
    int     $0x10
    movw    $0x4C00, %ax
    int     $0x21
text:
    .ascii  "Proba pelnoekranowego DOS-u.\r\nTen ekran sam zniknie po kilku sekundach.\r\n$"
