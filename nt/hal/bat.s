// DBAT1/2 for the I/O area and the frame buffer: kernel only, uncached, guarded.
#include "kxppc.h"
	LEAF_ENTRY(HalpSetIoBats)
	LWI(r.4, 0x8C000006)	// 256 KB
	LWI(r.5, 0x50F0002A)
	LWI(r.6, 0x8800001E)	// 1 MB
	LWI(r.7, 0x6000002A)
	mfdbatu r.3, 1
	cmpw r.3, r.4
	bne set
	mfdbatu r.3, 2
	cmpw r.3, r.6
	beq done
set:
	li r.3, 0
	isync
	mtdbatu 1, r.3
	mtdbatu 2, r.3
	mtdbatu 3, r.3
	isync
	mtdbatl 1, r.5
	mtdbatl 2, r.7
	mtdbatu 1, r.4
	mtdbatu 2, r.6
	isync
done:
	LEAF_EXIT(HalpSetIoBats)
