#!/bin/bash
# update-image.sh IMAGE: put the freshly built HAL and drivers into an installed disk image made with tools/disk.py (never while an emulator uses it)
set -e; I=$1; [ -f "$I" ] || { echo "usage: update-image.sh IMAGE"; exit 1; }; cd "$(dirname "$I")"; I=$PWD/$(basename "$I"); cd - >/dev/null; cd "$(dirname "$0")/.."; export MTOOLS_SKIP_CHECK=1
off() { python3 -I -c "import struct,sys;f=open(sys.argv[1],'rb');f.seek(446+16*(int(sys.argv[2])-1)+8);print(struct.unpack('<I',f.read(4))[0]*512)" "$I" $1; }
C="$I@@$(off 2)"; A="$I@@$(off 3)"
for f in atapi.sys i8042prt.sys psidisp.sys ne2000.sys beep.sys; do mcopy -o -i "$C" nt/out/$f ::/WINNT/system32/drivers/$f; done
mcopy -o -i "$C" nt/out/psidisp.dll ::/WINNT/system32/psidisp.dll; mcopy -o -i "$C" nt/out/hal.dll ::/WINNT/system32/hal.dll; mcopy -o -i "$A" nt/out/hal.dll ::/os/winnt40/hal.dll
mcopy -o -i "$C" nt/out/pbpower.exe "::/WINNT/Profiles/All Users/Start Menu/Programs/Startup/PowerBook power.exe"
