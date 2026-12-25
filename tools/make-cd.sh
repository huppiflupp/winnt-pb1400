#!/bin/bash
# make-cd.sh NT.iso OUT.iso : YOUR Windows NT 4.0 CD + own HAL and drivers (nt/out). They carry the names of stock drivers, so Setup installs them unchanged.
set -e; I=$(realpath "${1:?usage: make-cd.sh NT.iso OUT.iso}"); O=$(realpath -m "${2:?}"); cd "$(dirname "$0")/.."; W=$PWD/tmp/cd; T=$PWD/tmp/cd-in; rm -rf "$W" "$T"; mkdir -p "$W" "$T"
[ ! -e "$O" ] || { echo "$O exists"; exit 1; }
xorriso -osirrox on -indev "$I" -extract /PPC/TXTSETUP.SIF $T/TXTSETUP.SIF -extract /PPC/OEMNADN2.IN_ $T/OEMNADN2.IN_ >/dev/null 2>&1; chmod u+w $T/*
cp nt/out/hal.dll $W/HAL1400.DLL; P=()
for f in atapi.sys i8042prt.sys psidisp.sys psidisp.dll ne2000.sys beep.sys; do n=${f^^}; cp nt/out/$f $W/$n; P+=(-rm /PPC/${n%?}_ /PPC/$n --); done
cp nt/out/pbpower.exe $W/PBPOWER.EXE
# Setup only finds a PCI bus and hides network cards whose INF does not name it
cabextract -q -p $T/OEMNADN2.IN_ | sed '0,/^ *ISA\r*$/s//    PCI\r\n    ISA\r/' > $W/OEMNADN2.INF; P+=(-rm /PPC/OEMNADN2.IN_ /PPC/OEMNADN2.INF --)
python3 -I tools/sif.py $T/TXTSETUP.SIF $W/TXTSETUP.SIF
xorriso -abort_on FATAL -return_with FATAL 0 -indev "$I" -outdev "$O" -compliance omit_version:no_force_dots:untranslated_name_len=31 "${P[@]}" -rm /PPC/TXTSETUP.SIF -- $(for f in $W/*; do echo -map $f /PPC/$(basename $f); done) -commit 2>&1 | grep -i "fatal\|written\|completed" | tail -3
ls -l "$O"
