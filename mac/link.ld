ENTRY(entry)
SECTIONS {
	. = 4;	/* behind the header of the CODE resource */
	.text : { *(.text.first) *(.text .text.*) *(.rodata .rodata.*) *(.data .data.*) }
	.bss : { *(.bss COMMON) }
	/DISCARD/ : { *(.comment) *(.eh_frame*) *(.note*) }
}
ASSERT(SIZEOF(.bss) == 0, "no global variables")
