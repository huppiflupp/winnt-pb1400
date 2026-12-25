#!/bin/bash
# build.sh TARGET... (hal pbide ...): compile nt/TARGET/*.c and *.s with peppc + PASM and link with the tools of entii-for-workcubes under Wine.
# nt/TARGET/target: NAME=file name, SRC=more source files, LINK=linker options, LIBS=import libraries from ../lib, CF=compiler options, KERN= (empty) for programs
set -e
R=$(cd "$(dirname "$0")/.." && pwd); E=$R/ext/entii-for-workcubes; export WINEPREFIX=$R/tmp/wine WINEDEBUG=-all DISPLAY= WAYLAND_DISPLAY= PATH=$R/ext/peppc-build/toolchain/bin:$PATH
W() { wine $E/msvc-ppc/bin/"$@" 2>/dev/null; }
Z() { echo "Z:${1//\//\\}"; }
for t in "$@"; do
 cd $R/nt/$t; O=$R/tmp/obj/$t; mkdir -p $O $R/nt/out; NAME= LINK= LIBS= CF= SRC= KERN=ntoskrnl; . ./target; objs=
 I="-I$R/nt/inc -I$E/nt4/sdk -I$E/nt4/crt -I$E/inc -I$E/nt4/ddk -I$E/nt4/hal"
 for f in *.c *.s $SRC; do [ -f $f ] || continue; b=$(basename $f); b=$O/${b%.*}; objs="$objs $(Z $b.obj)"
  [ $b.obj -nt $f ] && [ -z "$(find $R/nt/inc . -name '*.h' -newer $b.obj)" ] && [ $b.obj -nt target ] && continue
  if [ ${f##*.} = c ]; then
   powerpcle-pe-winnt-gcc $I -O2 -fno-align-functions -fno-align-labels -fno-align-jumps -fno-align-loops -fno-strict-aliasing -fno-shrink-wrap -fno-store-merging -fdisable-tree-bswap -mno-sched-prolog -fno-schedule-insns2 -fno-optimize-sibling-calls -mcpu=603 -mhard-float -w -D_WIN32_WINNT=0x0400 "-D__int64=long long" -D_M_PPC -D_PPC_ -D_WIN32 -D__unaligned= -D_DLL=1 -D__STDC__=0 -D_MSC_VER=0 -D__cdecl= -D__stdcall= -fno-builtin $CF -S $f -o $b.as 2> >(grep -v "disable pass" >&2)
   cpp -P -w $b.as | grep -v "^[[:space:]]*\.file" | python3 -I $R/tools/pdata.py > $b.asm
  else cpp -P -w -undef -D_PPC_ $I $f | sed 's:\. \.:..:g' > $b.asm; fi
  W pasm.exe -o $(Z $b.obj) $(Z $b.asm) | tr -d '\r' | grep -v "^Microsoft\|^Copyright\|^$\|dump statem" || true
  [ -f $b.obj ] || { echo "$f: no object file"; exit 1; }
 done
 [ -f rsrc.py ] && python3 -I rsrc.py $O/r.res && objs="$objs $(Z $O/r.res)"
 L=; for l in $KERN $LIBS; do L="$L $(Z $R/lib/$l.lib)"; done
 rm -f $R/nt/out/$NAME
 W link.exe -OUT:$(Z $R/nt/out/$NAME) $LINK $(for d in *.def; do [ -f $d ] && echo -DEF:$(Z $PWD/$d) -IMPLIB:$(Z $R/lib/${d%.def}.lib); done) -NODEFAULTLIB -MACHINE:PPC $objs $L | tr -d '\r' | grep -v "^Microsoft\|^Copyright\|^$\|dump statem" || true
 ls -l $R/nt/out/$NAME
done
