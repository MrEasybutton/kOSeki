#ifndef KHEAP_H
#define KHEAP_H

#include "types.h"

#define KHEAP_MAGIC 0xB1B00144

typedef struct KHEAP_BLOCK {
    struct {
        uint32 magic;
        uint32 size;
        uint32 is_free;
    } metadata;
    struct KHEAP_BLOCK *next;
    struct KHEAP_BLOCK *prev;
    void *data;
} __attribute__((aligned(16))) KHEAP_BLOCK;

extern void *g_kheap_start_addr;
extern void *g_kheap_end_addr;

int k_init(void *start_addr, void *end_addr);
uint32 kheap_get_allocated_bytes(void);

void *kbrk(int size);
void pallocs();

void *kmalloc(int size);
void *kcalloc(int n, int size);
void *krealloc(void *ptr, int size);

void kfree(void *addr);
void kvalid();

#endif
