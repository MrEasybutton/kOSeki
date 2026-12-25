section .text
    global load_gdt
    global load_idt

%ifdef ARCH_X86_64
BITS 64
load_gdt:
    lgdt [rdi]

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    push qword 0x08
    lea rax, [rel flush_cs]
    push rax
    retfq

flush_cs:
    ret

load_idt:
    lidt [rdi]
    ret
%else
BITS 32
load_gdt:
    mov eax, [esp + 4]
    lgdt [eax]

    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax

    jmp 0x08:flush_cs

flush_cs:
    ret

load_idt:
    mov eax, [esp + 4]
    lidt [eax]
    ret
%endif