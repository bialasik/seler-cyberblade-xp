# DAGENT.COM: program .COM dla trybu MS-DOS, C kompilowane z -m16 (opis w dagent.c).
CROSS ?= i686-w64-mingw32-
B := build
CFLAGS := -m16 -march=i586 -Os -std=gnu11 -Wall -Wextra -Wno-address-of-packed-member -ffreestanding -fno-builtin \
	-fno-leading-underscore -fno-pic -fno-stack-protector -fno-asynchronous-unwind-tables -fno-ident \
	-fno-strict-aliasing -mpreferred-stack-boundary=2 -mgeneral-regs-only

.PHONY: all clean
all: $(B)/DAGENT.COM $(B)/DMOUSE.COM $(B)/FSDOS.COM $(B)/DOSRUN.BAT $(B)/DOSBACK.BAT

$(B)/%.o: %.c Makefile
	@mkdir -p $(B)
	$(CROSS)gcc $(CFLAGS) -c -o $@ $<

$(B)/%.o: %.s Makefile
	@mkdir -p $(B)
	$(CROSS)as --32 -o $@ $<

$(B)/DAGENT.COM: $(B)/start.o $(B)/dagent.o com.ld
	$(CROSS)ld --image-base 0 -T com.ld -o $(B)/dagent.exe $(B)/start.o $(B)/dagent.o
	$(CROSS)objcopy -O binary -j .com $(B)/dagent.exe $@
	@$(CROSS)nm $(B)/dagent.exe | awk '$$3=="end"{print "DAGENT.COM: w pamięci do 0x" $$1}'

$(B)/DMOUSE.COM: $(B)/dmouse.o com.ld
	$(CROSS)ld --image-base 0 -T com.ld -o $(B)/dmouse.exe $<
	$(CROSS)objcopy -O binary -j .com $(B)/dmouse.exe $@

$(B)/FSDOS.COM: $(B)/fsdos.o com.ld
	$(CROSS)ld --image-base 0 -T com.ld -o $(B)/fsdos.exe $<
	$(CROSS)objcopy -O binary -j .com $(B)/fsdos.exe $@

$(B)/DOSRUN.BAT: dosrun.bat
$(B)/DOSBACK.BAT: dosback.bat
$(B)/%.BAT:
	@mkdir -p $(B)
	sed 's/$$/\r/' $< > $@

clean:
	rm -rf $(B)
