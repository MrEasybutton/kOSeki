ENTRY(_start)

SECTIONS
{
    __kernel_section_start = .;

    .text 0x100000 : ALIGN(4096) {
        __kernel_text_section_start = .;
        *(.multiboot)
        *(.text .text.*)
        . = ALIGN(4096);
        __kernel_rodata_section_start = .;
        *(.rodata .rodata.*)
        . = ALIGN(4096);
        __kernel_rodata_section_end = .;
        __kernel_text_section_end = .;
    }

    .data : ALIGN(4096) {
        __kernel_data_section_start = .;
        data = .; _data = .; __data = .;
        *(.data .data.*)
        . = ALIGN(4096);
        __kernel_data_section_end = .;
    }

    .bss : ALIGN(4096) {
        __kernel_bss_section_start = .;
        bss = .; _bss = .; __bss = .;
        *(.bss .bss.*)
        *(COMMON)
        *(.initial_stack*)
        . = ALIGN(4096);
        __kernel_bss_section_end = .;
    }

    /DISCARD/ : { *(.note.GNU-stack) }

    end = .; _end = .; __end = .;
    __kernel_section_end = .;
}