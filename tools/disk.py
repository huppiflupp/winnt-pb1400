#!/usr/bin/env python3
"""disk.py IMAGE SIZE_MB : empty hard disk in the ARC firmware's layout: 1 MB private area (firmware variables),
NT partition (FAT16, up to 2 GB), 32 MB ARC system partition (FAT16)"""
import os, struct, subprocess, sys
img, mb = sys.argv[1], int(sys.argv[2])
assert not os.path.exists(img), img + ' exists'
S = 2048  # sectors per MB
env = 64 + 1 + 128 + 128 + 512 + 512
p1 = (64, S - 64, 0x41, 0)
p3 = ((mb - 33) * S, 32 * S, 0x06, 0)
p2 = (S, p3[0] - S, 0x06, 0)
p4 = (1, 63, 0xEE, 0x7F)
def chs(s):
    c, h, n = s // (63 * 255), s // 63 % 255, s % 63 + 1
    return bytes((254, 255, 255)) if c > 1023 else bytes((h, n | c >> 2 & 0xC0, c & 255))
mbr = bytearray(512)
struct.pack_into('<I', mbr, 440, 0x14001400)
for i, (a, n, t, act) in enumerate((p1, p2, p3, p4)):
    mbr[446 + 16 * i:462 + 16 * i] = bytes((act,)) + chs(a) + bytes((t,)) + chs(a + n - 1) + struct.pack('<II', a, n)
mbr[510:] = b'\x55\xAA'
with open(img, 'wb') as f:
    f.truncate(mb << 20); f.write(mbr)
    f.seek(env * 512); f.write(b'SYSTEMPARTITION=multi(1)multi(0)disk(0)rdisk(0)partition(3)\0'.ljust(1024, b'\0'))
for (a, n, _, _), name in ((p2, 'WINNT'), (p3, 'ARC')):
    subprocess.run(['mkfs.vfat', '-F16', '-n', name, '--offset', str(a), '-h', str(a), '-g', '255/63', '-s', '64' if n > 32 * S else '4', img, str(n // 2)], check=True)
print('NT partition at sector', p2[0], 'system partition at', p3[0])
