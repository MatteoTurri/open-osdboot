/* The fixed alarm calls of libkernl (srcfile), linked where InitAlarm copies
   them: their .text and .data are the file, their .bss follows. Sony's patch
   ends at 0x80076c60, its .bss included: past it the kernel memory may be in use. */
SECTIONS {
    .text 0x80076000 : { *(.text) }
    .data ALIGN(128) : { *(.data) }
    .bss : { *(.bss) }
    /DISCARD/ : { *(*) }
}
ASSERT(ADDR(.bss) + SIZEOF(.bss) <= 0x80076c60, "the alarm patch is larger than Sony's")
