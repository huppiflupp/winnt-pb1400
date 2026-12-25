# ARC firmware for the PowerBook 1400; build with ./build.sh (runs this in the container)
P = powerpc-linux-gnu-
CFLAGS = -mcpu=603e -m32 -mlittle -mhard-float -mno-sdata -mstrict-align -mno-multiple -fno-pic -fno-pie \
 -fno-stack-protector -fcommon -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -ffunction-sections \
 -fdata-sections -fno-asynchronous-unwind-tables -Ibaselibc/include -Ibaselibc/src/templates -w -O2 -g -DWITH_STDIO -DWITH_MALLOC \
 -DBASELIBC_INTERNAL -DPRINTF_LONG_SUPPORT -D__BIG_ENDIAN_SYSTEM__
SRC = $(wildcard source/*.S source/*.c) $(filter-out %/sscanf.c %/vsscanf.c,$(wildcard baselibc/src/*.c))
OBJ = $(patsubst %,build/%.o,$(SRC))
SYM = $$(awk '$$3=="$(1)"{print $$1}' build/fw.sym)

all: build/pb1400arc.elf

build/%.o: %
	@mkdir -p $(dir $@)
	@$(P)gcc $(CFLAGS) -MMD -c $< -o $@

build/fw.elf: $(OBJ) pb1400.ld
	$(P)ld -EL -m elf32lppc -n -gc-sections --build-id=none -Map build/fw.map -T pb1400.ld -o $@ $(OBJ)

build/pb1400arc.elf: build/fw.elf loader/start.S loader/mkelf.py
	$(P)objcopy -O binary -R .bss build/fw.elf build/fw.bin
	$(P)nm build/fw.elf > build/fw.sym
	$(P)gcc -mcpu=603e -m32 -mbig -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-Ttext=0x800000 -DMEMSIZE=0x03000000 \
	 -DBSS_START=$$((0x$(call SYM,__bss_start) - 0x80000000)) -DFW_ENTRY=$$((0x$(call SYM,_start) - 0x80000000)) \
	 -DBSS_WORDS=$$(((0x$(call SYM,_end) - 0x$(call SYM,__bss_start)) / 4)) loader/start.S -o build/loader.elf
	$(P)objcopy -O binary -j .text build/loader.elf build/loader.bin
	python3 loader/mkelf.py build/loader.bin build/fw.bin 0x$(call SYM,_end) $@

-include $(OBJ:.o=.d)
