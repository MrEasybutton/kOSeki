MEMINFO     equ 1<<0
BOOTDEVICE  equ 1<<1
CMDLINE     equ 1<<2
MODULECOUNT equ 1<<3
SYMT        equ 48 ; bits 4,5
MEMMAP      equ 1<<6
DRIVE       equ 1<<7
CONFIGT     equ 1<<8
BOOTLDNAME  equ 1<<9
APMT        equ 1<<10
VIDEO       equ 1<<11
VIDEO_FRAMEBUF equ 1<<12
%ifdef ARCH_X86_64
FLAGS       equ MEMINFO | BOOTDEVICE | (1<<2)
%else
FLAGS       equ MEMINFO | BOOTDEVICE
%endif
PRISM_MAGIC   equ 0x1BADB002
CHECKSUM    equ -(PRISM_MAGIC + FLAGS)

BOOT_MAGIC equ 0x2BADB002

section .multiboot
    align 4
    dd PRISM_MAGIC
    dd FLAGS
    dd CHECKSUM
%ifdef ARCH_X86_64
    dd 0
    dd 0
    dd 0
    dd 0
    dd 0
    dd 0
    dd 1024
    dd 768
    dd 32
%endif

%ifdef ARCH_X86_64
section .data
align 4
boot_magic_saved: dd 0
boot_info_saved: dd 0

section .bss
align 16
stack_bottom: resb 1048576
stack_top:
align 4096
pml4: resb 4096
pdpt: resb 4096
page_directories: resb 16384

section .rodata
align 8
boot_gdt:
    dq 0x0000000000000000
    dq 0x00AF9A000000FFFF
    dq 0x00CF92000000FFFF
boot_gdt_ptr:
    dw boot_gdt_end - boot_gdt - 1
    dd boot_gdt
boot_gdt_end:

section .text
    global _start
    global PRISM_MAGIC
    global BOOT_MAGIC
    extern __kernel_bss_section_start
    extern __kernel_bss_section_end
    extern kmain

BITS 32
_start:
    cli
    mov [boot_magic_saved], eax
    mov [boot_info_saved], ebx
    mov esp, stack_top

    mov edi, __kernel_bss_section_start
    mov ecx, __kernel_bss_section_end
    sub ecx, edi
    xor eax, eax
    cld
    rep stosb

    mov eax, pdpt
    or eax, 3
    mov [pml4], eax
    mov dword [pml4 + 4], 0

    mov eax, page_directories
    or eax, 3
    mov [pdpt], eax
    mov dword [pdpt + 4], 0
    add eax, 4096
    mov [pdpt + 8], eax
    mov dword [pdpt + 12], 0
    add eax, 4096
    mov [pdpt + 16], eax
    mov dword [pdpt + 20], 0
    add eax, 4096
    mov [pdpt + 24], eax
    mov dword [pdpt + 28], 0

    mov edi, page_directories
    xor ecx, ecx
.map_low_4gb:
    mov eax, ecx
    shl eax, 21
    or eax, 0x83
    mov [edi + ecx * 8], eax
    mov dword [edi + ecx * 8 + 4], 0
    inc ecx
    cmp ecx, 2048
    jne .map_low_4gb

    mov eax, cr4
    or eax, (1 << 5) | (1 << 9) | (1 << 10)
    mov cr4, eax
    mov eax, pml4
    mov cr3, eax

    mov ecx, 0xC0000080
    rdmsr
    or eax, 1 << 8
    wrmsr

    lgdt [boot_gdt_ptr]
    mov eax, cr0
    and eax, ~(1 << 2)
    or eax, (1 << 31) | (1 << 1)
    mov cr0, eax
    jmp 0x08:long_mode_start

BITS 64
long_mode_start:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax

    mov rsp, stack_top
    and rsp, -16
    mov edi, [boot_magic_saved]
    mov esi, [boot_info_saved]
    call kmain
.halt:
    cli
    hlt
    jmp .halt
%else
section .data
    align 4096

section .initial_stack nobits alloc noexec write align=16
stack_bottom:
    resb 1048576
stack_top:

section .text
    global _start
    global PRISM_MAGIC
    global BOOT_MAGIC
    extern __kernel_bss_section_start
    extern __kernel_bss_section_end

; see linker.ld
_start:
    mov esp, stack_top
    
    mov edi, __kernel_bss_section_start
    mov ecx, __kernel_bss_section_end
    sub ecx, edi ; ecx = bss size
    xor eax, eax
    cld
    rep stosb ; pad
    
    extern kmain
    mov eax, BOOT_MAGIC
    push ebx
    push eax
    call kmain
loop:
    hlt
    jmp loop
%endif