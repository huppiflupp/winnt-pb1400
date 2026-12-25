#!/usr/bin/env python3
"""card.py IMAGE [SIZE_MB [HFS_MB]] : empty CF card image. Mac OS sees an ordinary HFS volume (it starts at sector 0, with no Apple
partition map); the free first sector also holds an MBR for the ARC firmware and NT:
partition 1 = 1 MB private area (firmware variables), 2 = NT (FAT16), 3 = ARC system partition, 4 (0xEE) covers the HFS volume."""
import os, struct, subprocess, sys
img, mb, hfs = sys.argv[1], int((sys.argv[2:3] or [470])[0]), int((sys.argv[3:4] or [8])[0])
assert not os.path.exists(img), img + ' exists'
S = 2048; ARC = 8	# sectors per MB; ARC partition in MB
p1 = (hfs * S, S, 0x41, 0)
p2 = ((hfs + 1) * S, (mb - hfs - 1 - ARC) * S, 0x06, 0)
p3 = ((mb - ARC) * S, ARC * S, 0x06, 0)
p4 = (1, hfs * S - 1, 0xEE, 0x7F)
def chs(s):
    c, h, n = s // (63 * 16), s // 63 % 16, s % 63 + 1
    return bytes((15, 255, 255)) if c > 1023 else bytes((h, n | c >> 2 & 0xC0, c & 255))
with open(img, 'wb') as f: f.truncate(hfs << 20)
subprocess.run(['hformat', '-l', 'WindowsNT', img], check=True, stdout=subprocess.DEVNULL)
with open(img, 'r+b') as f:
    b = bytearray(f.read(512)); assert not any(b), 'boot block in use'
    struct.pack_into('<I', b, 440, 0x14001401)
    for i, (a, n, t, act) in enumerate((p1, p2, p3, p4)):
        b[446 + 16 * i:462 + 16 * i] = bytes((act,)) + chs(a) + bytes((t,)) + chs(a + n - 1) + struct.pack('<II', a, n)
    b[510:] = b'\x55\xAA'
    f.seek(0); f.write(b); f.truncate(mb << 20)
    f.seek((p1[0] + 1281) * 512); f.write(b'SYSTEMPARTITION=multi(1)multi(0)disk(0)rdisk(0)partition(3)\0'.ljust(1024, b'\0'))
for (a, n, _, _), name, c in ((p2, 'WINNT', '16'), (p3, 'ARC', '2')):
    subprocess.run(['mkfs.vfat', '-F16', '-n', name, '--offset', str(a), '-h', str(a), '-g', '16/63', '-s', c, img, str(n // 2)], check=True, stdout=subprocess.DEVNULL)
print('NT partition at byte', p2[0] * 512, 'ARC partition at byte', p3[0] * 512)
