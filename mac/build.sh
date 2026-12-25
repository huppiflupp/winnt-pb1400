#!/bin/bash
# build.sh: build/NTStart.bin (MacBinary) from start.c, the two parts of the jump and the firmware (arcfw/build.sh first)
set -e; cd "$(dirname "$0")"; mkdir -p build
../tools/in-container.sh bash -c 'cd ../mac && powerpc-linux-gnu-as -mbig -mppc '"${MARK:+--defsym MARK=1}"' -o build/s.o jump.s && powerpc-linux-gnu-objcopy -O binary -j .text build/s.o build/s.bin'
R() { podman run --rm --security-opt label=disable -v $PWD:/src -w /src ghcr.io/autc04/retro68 sh -c "$1"; }
R 'B=/Retro68-build/toolchain/bin/m68k-apple-macos; $B-as -m68020 '"${MARK:+--defsym MARK=1}"' -o build/s68.o jump68.s && $B-objcopy -O binary -j .text build/s68.o build/s68.bin; $B-objdump -r build/s68.o | grep R_68K && exit 1; true'
python3 - <<'P'
import struct
a = open('build/s68.bin', 'rb').read(); p = open('build/s.bin', 'rb').read(); l = open('../arcfw/build/loader.bin', 'rb').read(); l += b'\0' * (-len(l) % 4)
e = open('../arcfw/build/pb1400arc.elf', 'rb').read()
o, _, _, n = struct.unpack('>4I', e[52 + 32 + 4:52 + 32 + 20])	# second segment: the byte-reversed firmware
f = e[o:o + n]; f += b'\0' * (-n % 4)
assert len(a) <= 0x400 and len(p) <= 0xb80 - 0x400 - 0x100 and a[16:20] == b'PBNT', (len(a), len(p))
b = bytearray((a.ljust(0x400, b'\0') + p).ljust(0x1000, b'\0') + l + f); b += b'\0' * (-len(b) % 4096)
struct.pack_into('>3I', b, 0x14, len(b) // 4096, len(l), len(f)); assert len(b) // 4096 <= 256
open('build/blob.bin', 'wb').write(b); print('blob', len(b), 'loader', len(l), 'firmware', len(f))
P
R 'B=/Retro68-build/toolchain; P=$B/bin/m68k-apple-macos; $P-gcc -Os -m68020 -mpcrel -ffreestanding -fno-toplevel-reorder -c start.c -o build/start.o && $P-ld.real -T link.ld -o build/start.elf build/start.o 2>/dev/null || $P-ld -T link.ld -o build/start.elf build/start.o
 $P-objcopy -O binary -j .text build/start.elf build/text.bin && $P-objdump -dr build/start.elf > build/start.dis && $P-nm build/start.elf | grep -i " u " ; ls $B/bin | grep -i "ld\|rez"
 (printf "\000\000\000\001"; cat build/text.bin) > build/code.bin && cd build && $B/bin/Rez -I $B/RIncludes ../start.r -o NTStart.bin --cc NTStart.APPL -t APPL -c PBNT'
ls -l build/NTStart.bin build/code.bin
