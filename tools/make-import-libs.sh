#!/bin/bash
# make-import-libs.sh NT.iso : import libraries lib/*.lib, made from the export tables of the PowerPC files on YOUR Windows NT 4.0 CD
set -e; I=$(realpath "${1:?usage: make-import-libs.sh NT.iso}"); cd "$(dirname "$0")/.."; T=$PWD/tmp/dll; mkdir -p lib $T; export WINEPREFIX=$PWD/tmp/wine WINEDEBUG=-all DISPLAY= WAYLAND_DISPLAY= PYTHONDONTWRITEBYTECODE=1
for f in NTOSKRNL.EXE SCSIPORT.SYS VIDEOPRT.SYS NDIS.SY_ WIN32K.SY_ KERNEL32.DL_ USER32.DL_ GDI32.DL_ ADVAPI32.DL_ SHELL32.DL_ WINMM.DL_ MSVCRT.DL_; do
 n=${f%.*}; n=${n,,}; chmod -Rf u+w $T; rm -f $T/$f; xorriso -osirrox on -indev "$I" -extract /PPC/$f $T/$f >/dev/null 2>&1; [ -s $T/$f ] || { echo "/PPC/$f not found"; exit 1; }
 chmod u+w $T/$f; case $f in *_) cabextract -q -p $T/$f > $T/$n.pe ;; *) cp $T/$f $T/$n.pe ;; esac
 python3 tools/pe.py def $T/$n.pe > lib/$n.def
 wine ext/entii-for-workcubes/msvc-ppc/bin/lib.exe -machine:ppc -def:lib/$n.def -out:lib/$n.lib 2>/dev/null | grep -i " error " && exit 1; [ -s lib/$n.lib ] && echo "lib/$n.lib"
done
