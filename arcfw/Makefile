
PREFIX = powerpc-linux-gnu-

CFLAGS = -mcpu=603e -m32 -mlittle -mhard-float -mno-eabi -mno-sdata -mstrict-align -mno-multiple -mno-string -fno-pic -fno-pie -fno-stack-protector -fcommon -fgnu89-inline -D__LITTLE_ENDIAN__=1
CFLAGS += -ffreestanding -ffunction-sections -fdata-sections
CFLAGS += -Ibaselibc/include -w -D__BIG_ENDIAN_SYSTEM__
CFLAGS += -Wall -Wextra -O2 -g
ASFLAGS =
LDFLAGS = -mcpu=603e -m32 -mlittle -static -no-pie -Wl,-m,elf32lppc -Wl,--build-id=none -n -nostartfiles -nodefaultlibs -Wl,-gc-sections

DEFINES =  -DWITH_STDIO -DBASELIBC_INTERNAL
LDFLAGS += -nostartfiles -nodefaultlibs -L./baselibc -L./gccle

LDSCRIPT = of.ld
TARGET = stage2.elf

FILES = $(wildcard source/*.S) $(wildcard source/*.c)
OBJSx = $(FILES:source/%.S=build/%.o)
OBJS = $(OBJSx:source/%.c=build/%.o)
LIBS = -lcbase

AR = $(PREFIX)ar
AS = $(PREFIX)as
CC = $(PREFIX)gcc
CXX = $(PREFIX)g++
LD = $(PREFIX)ld
OBJCOPY = $(PREFIX)objcopy
RANLIB = $(PREFIX)ranlib
STRIP = $(PREFIX)strip

ifeq ($(NOMAPFILE),)
LDFLAGS += -Wl,-Map,$(TARGET).map
endif

ifneq ($(LDSCRIPT),)
LDFLAGS += -Wl,-T$(LDSCRIPT)
endif

DEPDIR = .deps

all: $(TARGET)
	@[ -d $(DIR_BUILD) ] || mkdir $(DIR_BUILD)

$(TARGET): $(OBJS)
	@echo "  LINK      $@"
	@$(CC) $(LDFLAGS) $(OBJS) $(LIBS) -o $@
	@cp $(TARGET) $(TARGET:%.elf=%_unstripped.elf)
	@$(STRIP) $(TARGET)

ifneq ($(LDSCRIPT),)
$(TARGET): $(LDSCRIPT)
endif

build/%.o: source/%.c
	@echo "  COMPILE   $<"
	@mkdir -p $(DEPDIR)
	@mkdir -p build
	@$(CC) $(CFLAGS) $(DEFINES) -Wp,-MMD,$(DEPDIR)/$(*F).d,-MQ,"$@",-MP -c $< -o $@

build/%.o: source/%.s
	@echo "  ASSEMBLE  $<"
	@mkdir -p build
	@$(CC) $(CFLAGS) $(DEFINES) $(ASFLAGS) -c $< -o $@

build/%.o: source/%.S
	@echo "  ASSEMBLE  $<"
	@mkdir -p build
	@$(CC) $(CFLAGS) $(DEFINES) $(ASFLAGS) -c $< -o $@

clean:
	rm -rf $(DEPDIR)
	rm -f $(TARGET) $(TARGET:%.elf=%_unstripped.elf) $(TARGET).map $(OBJS)

-include $(DEPDIR)/*

.PHONY: clean
