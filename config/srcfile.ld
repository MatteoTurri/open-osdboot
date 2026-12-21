/* The fixed alarm calls of libkernl (srcfile), linked where InitAlarm copies
   them: their .text and .data are the file, their .bss follows. */
SECTIONS {
    .text 0x80076000 : { *(.text) }
    .data ALIGN(128) : { *(.data) }
    .bss : { *(.bss) }
    /DISCARD/ : { *(*) }
}
