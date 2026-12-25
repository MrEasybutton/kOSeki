#include "idt.h"
#include "isr.h"
#include "8259_pic.h"

IDT g_idt[NO_IDT_DESCRIPTORS];
IDT_PTR g_idt_ptr;

void idt_set_entry(int index, uintptr_t base, uint16 seg_sel, uint8 flags) {
    IDT *this = &g_idt[index];

    this->base_low = base & 0xFFFF;
    this->segment_selector = seg_sel;
#if defined(__x86_64__)
    this->ist = 0;
#else
    this->zero = 0;
#endif
    this->type = flags | 0x60;
    this->base_high = (base >> 16) & 0xFFFF;
#if defined(__x86_64__)
    this->base_upper = (uint32)(base >> 32);
    this->reserved = 0;
#endif
}

void idt_init() {
    g_idt_ptr.base_address = (uintptr_t)g_idt;
    g_idt_ptr.limit = sizeof(g_idt) - 1;
    pic8259_init();
    idt_set_entry(0, (uintptr_t)exception_0, 0x08, 0x8E);
    idt_set_entry(1, (uintptr_t)exception_1, 0x08, 0x8E);
    idt_set_entry(2, (uintptr_t)exception_2, 0x08, 0x8E);
    idt_set_entry(3, (uintptr_t)exception_3, 0x08, 0x8E);
    idt_set_entry(4, (uintptr_t)exception_4, 0x08, 0x8E);
    idt_set_entry(5, (uintptr_t)exception_5, 0x08, 0x8E);
    idt_set_entry(6, (uintptr_t)exception_6, 0x08, 0x8E);
    idt_set_entry(7, (uintptr_t)exception_7, 0x08, 0x8E);
    idt_set_entry(8, (uintptr_t)exception_8, 0x08, 0x8E);
    idt_set_entry(9, (uintptr_t)exception_9, 0x08, 0x8E);
    idt_set_entry(10, (uintptr_t)exception_10, 0x08, 0x8E);
    idt_set_entry(11, (uintptr_t)exception_11, 0x08, 0x8E);
    idt_set_entry(12, (uintptr_t)exception_12, 0x08, 0x8E);
    idt_set_entry(13, (uintptr_t)exception_13, 0x08, 0x8E);
    idt_set_entry(14, (uintptr_t)exception_14, 0x08, 0x8E);
    idt_set_entry(15, (uintptr_t)exception_15, 0x08, 0x8E);
    idt_set_entry(16, (uintptr_t)exception_16, 0x08, 0x8E);
    idt_set_entry(17, (uintptr_t)exception_17, 0x08, 0x8E);
    idt_set_entry(18, (uintptr_t)exception_18, 0x08, 0x8E);
    idt_set_entry(19, (uintptr_t)exception_19, 0x08, 0x8E);
    idt_set_entry(20, (uintptr_t)exception_20, 0x08, 0x8E);
    idt_set_entry(21, (uintptr_t)exception_21, 0x08, 0x8E);
    idt_set_entry(22, (uintptr_t)exception_22, 0x08, 0x8E);
    idt_set_entry(23, (uintptr_t)exception_23, 0x08, 0x8E);
    idt_set_entry(24, (uintptr_t)exception_24, 0x08, 0x8E);
    idt_set_entry(25, (uintptr_t)exception_25, 0x08, 0x8E);
    idt_set_entry(26, (uintptr_t)exception_26, 0x08, 0x8E);
    idt_set_entry(27, (uintptr_t)exception_27, 0x08, 0x8E);
    idt_set_entry(28, (uintptr_t)exception_28, 0x08, 0x8E);
    idt_set_entry(29, (uintptr_t)exception_29, 0x08, 0x8E);
    idt_set_entry(30, (uintptr_t)exception_30, 0x08, 0x8E);
    idt_set_entry(31, (uintptr_t)exception_31, 0x08, 0x8E);
    idt_set_entry(32, (uintptr_t)irq_0, 0x08, 0x8E);
    idt_set_entry(33, (uintptr_t)irq_1, 0x08, 0x8E);
    idt_set_entry(34, (uintptr_t)irq_2, 0x08, 0x8E);
    idt_set_entry(35, (uintptr_t)irq_3, 0x08, 0x8E);
    idt_set_entry(36, (uintptr_t)irq_4, 0x08, 0x8E);
    idt_set_entry(37, (uintptr_t)irq_5, 0x08, 0x8E);
    idt_set_entry(38, (uintptr_t)irq_6, 0x08, 0x8E);
    idt_set_entry(39, (uintptr_t)irq_7, 0x08, 0x8E);
    idt_set_entry(40, (uintptr_t)irq_8, 0x08, 0x8E);
    idt_set_entry(41, (uintptr_t)irq_9, 0x08, 0x8E);
    idt_set_entry(42, (uintptr_t)irq_10, 0x08, 0x8E);
    idt_set_entry(43, (uintptr_t)irq_11, 0x08, 0x8E);
    idt_set_entry(44, (uintptr_t)irq_12, 0x08, 0x8E);
    idt_set_entry(45, (uintptr_t)irq_13, 0x08, 0x8E);
    idt_set_entry(46, (uintptr_t)irq_14, 0x08, 0x8E);
    idt_set_entry(47, (uintptr_t)irq_15, 0x08, 0x8E);

    load_idt(&g_idt_ptr);
}