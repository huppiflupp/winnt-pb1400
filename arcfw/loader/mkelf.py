#!/usr/bin/env python3
"""mkelf.py LOADER.bin FIRMWARE.bin BSSEND OUT.elf : ELF32-BE, loader at 0x800000, byte-reversed firmware at 0x900000"""
import struct
import sys

ld = open(sys.argv[1], 'rb').read()
fw = open(sys.argv[2], 'rb').read()
end = int(sys.argv[3], 0) & 0x7fffffff
fw += b'\0' * (-len(fw) % 8)
fw = b''.join(fw[i:i + 8][::-1] for i in range(0, len(fw), 8))
segs = [(0x800000, ld, len(ld)), (0x900000, fw, max(end - 0x900000, len(fw)))]
ph = body = b''
for a, d, m in segs:
    ph += struct.pack('>8I', 1, 0x100 + len(body), a, a, len(d), m, 7, 4)
    body += d + b'\0' * (-len(d) % 16)
eh = b'\x7fELF\x01\x02\x01' + b'\0' * 9 + struct.pack('>HHIIIIIHHHHHH', 2, 20, 1, 0x800000, 52, 0, 0, 52, 32, len(segs), 40, 0, 0)
open(sys.argv[4], 'wb').write((eh + ph).ljust(0x100, b'\0') + body)
