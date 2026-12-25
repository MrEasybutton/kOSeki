#ifndef IDT_H
#define IDT_H

#include "types.h"

#define NO_IDT_DESCRIPTORS 256

typedef struct {
    uint16 base_low;// lower 16-bits (0-15)
    uint16 segment_selector;
#if defined(__x86_64__)
    uint8 ist;
#else
    uint8 zero; //always be zero
#endif
    uint8 type;
    uint16 base_high; // upper 16 bits (16-31)
#if defined(__x86_64__)
    uint32 base_upper;
    uint32 reserved;
#endif
} __attribute__((packed)) IDT;

typedef struct {
    uint16 limit;
#if defined(__x86_64__)
    uint64 base_address;
#else
    uint32 base_address;
#endif
} __attribute__((packed)) IDT_PTR;

extern void load_idt(const IDT_PTR *idt_ptr);

void idt_set_entry(int index, uintptr_t base, uint16 seg_sel, uint8 flags);

void idt_init();

#endif
