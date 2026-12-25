#!/bin/bash
# [SILENT=1] make-card.sh SOURCE CARD [SIZE_MB]: CF card image from an installed disk image: system partition, ARC partition, ARC variables, start program for Mac OS
set -e; Q=$(realpath "$1"); Z=$(realpath -m "$2"); cd "$(dirname "$0")/.."; export MTOOLS_SKIP_CHECK=1 MTOOLSRC=$(mktemp); trap 'rm -f $MTOOLSRC' EXIT
python3 tools/card.py "$Z" ${3:-470}
off() { python3 -I -c "import struct,sys;f=open(sys.argv[1],'rb');f.seek(446+16*(int(sys.argv[2])-1)+8);print(struct.unpack('<I',f.read(4))[0]*512)" "$1" $2; }
cat > $MTOOLSRC <<R
drive q: file="$Q" offset=$(off "$Q" 2)
drive r: file="$Q" offset=$(off "$Q" 3)
drive y: file="$Z" offset=$(off "$Z" 2)
drive z: file="$Z" offset=$(off "$Z" 3)
R
for p in "q y" "r z"; do set -- $p; mdir -b -a $1:/ | sed 's:/$::' | grep -iv "pagefile.sys" | while read -r f; do mcopy -s -p -m -o "$f" $2:/; done; done
dd if="$Q" of="$Z" bs=512 skip=$(($(off "$Q" 1)/512+1281)) seek=$(($(off "$Z" 1)/512+1281)) count=2 conv=notrunc status=none
[ -z "$SILENT" ] || mdel y:/WINNT/system32/drivers/beep.sys	# without the sound driver; NT then reports a failed driver after logon
if [ -f mac/build/NTStart.bin ]; then hmount "$Z" >/dev/null; hcopy -m mac/build/NTStart.bin ":Start Windows NT"; hls -l; humount; fi
