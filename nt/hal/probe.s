// BOOLEAN HalpProbeByte(address): read, write 0xa0, read. Without an answer the machine check handler continues at HalpProbeFail.
#include "kxppc.h"
	LEAF_ENTRY(HalpProbeByte)
	sync
	lbz r.4, 0(r.3)
	sync
	isync
	li r.4, 0xa0
	stb r.4, 0(r.3)
	eieio
	sync
	lbz r.4, 0(r.3)
	sync
	isync
	li r.3, 1
	LEAF_EXIT(HalpProbeByte)
	LEAF_ENTRY(HalpProbeFail)
	li r.3, 0
	LEAF_EXIT(HalpProbeFail)
