# KEYINJ.VXD: dynamiczny VxD, przez który STEER.EXE naciska klawisze. Kod własny.
#
# keybd_event z trybu użytkownika nie dociera do gier czytających klawiaturę przez DirectInput, bo ten
# w Windows 98 słucha usług sterownika klawiatury VKD. DeviceIoControl, kod 1: wejście to kody klawiszy
# (scan code, zestaw 1, puszczenie z bitem 7, klawisze rozszerzone z przedrostkiem 0xE0), najwyżej 16
# bajtów. Trafiają do udokumentowanej usługi VKD_Force_Keys, więc widzi je i Windows, i DirectInput.
# Wynik: 0 albo 87 (złe wejście), 1 (bufor klawiatury pełny).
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
        .ascii  "KEYINJ  "              # DDB_Name
        .long   0x80000000              # DDB_Init_Order (nieokreślony)
        .long   ctrl - start            # DDB_Control_Proc (poprawka LE, 0x18)
        .long   0, 0, 0, 0, 0, 0, 0, 0  # API V86/PM, CS:IP, Reference_Data, tablice usług
        .ascii  "verP"                  # DDB_Prev
        .long   0x50                    # DDB_Size
        .ascii  "1vsR2vsR3vsR"          # DDB_Reserved1..3

# EAX = komunikat, ESI = DIOCPARAMETERS przy W32_DEVICEIOCONTROL (0x23)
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
        cmp     dword ptr [esi + 0x0C], 1       # dwIoControlCode; otwarcie i zamknięcie: sukces
        jne     done
        mov     eax, 87
        mov     ecx, [esi + 0x14]               # cbInBuffer
        lea     edx, [ecx - 1]
        cmp     edx, 16
        jae     done
        mov     esi, [esi + 0x10]               # lpvInBuffer
        test    esi, esi
        jz      done
        cld
        int     0x20                            # VxDcall VKD_Force_Keys
        .word   0x0007, 0x000D
        mov     eax, 0
        adc     eax, 0
done:   pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
