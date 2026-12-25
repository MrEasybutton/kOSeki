#include "kheap.h"
#include "console.h"
#include "kernel.h"
#include "pmm.h"
#include "string.h"
#include "serial.h"
#include "utils.h"

#define INT_MAX ((int)((unsigned int)~0 >> 1))
#define MIN_SPLIT 64
#define PTR32(p) ((uint32)(uintptr_t)(p))

void *g_kheap_start_addr = (void*)0;
void *g_kheap_end_addr = (void*)0;
uint64 g_total_size = 0;
uint64 g_total_used_size = 0;
static uint32 g_heap_allocated_bytes = 0;

KHEAP_BLOCK *g_head = (KHEAP_BLOCK*)0;
KHEAP_BLOCK *g_tail = (KHEAP_BLOCK*)0;

uint32 kheap_get_allocated_bytes(void) {
    return g_heap_allocated_bytes;
}

#define KHEAP_ALIGN 16u
#define KHEAP_SL_BITS 2u
#define KHEAP_SL_COUNT (1u << KHEAP_SL_BITS)
#define KHEAP_SMALL_SHIFT 4u
#define KHEAP_SMALL_LIMIT 256u
#define KHEAP_SMALL_BINS (KHEAP_SMALL_LIMIT >> KHEAP_SMALL_SHIFT)
#define KHEAP_FL_MIN 8u
#define NUM_BINS (KHEAP_SMALL_BINS + (32u - KHEAP_FL_MIN) * KHEAP_SL_COUNT)
#define BIN_WORDS ((NUM_BINS + 31u) / 32u)

_Static_assert((1u << KHEAP_FL_MIN) == KHEAP_SMALL_LIMIT, "FL_MIN/SMALL_LIMIT mismatch");
_Static_assert((KHEAP_SMALL_LIMIT >> KHEAP_SMALL_SHIFT) == 16, "small bin count mismatch");

static KHEAP_BLOCK *g_free_bins[NUM_BINS];
static uint32 g_bin_mask[BIN_WORDS];

static inline uint32 kheap_fls(uint32 x) {
    uint32 r = 0;
    if (x >= (1u << 16)) { x >>= 16; r |= 16; }
    if (x >= (1u << 8)) { x >>= 8; r |= 8; }
    if (x >= (1u << 4)) { x >>= 4; r |= 4; }
    if (x >= (1u << 2)) { x >>= 2; r |= 2; }
    if (x >= (1u << 1)) { r |= 1; }

    return r;
}

static inline uint32 kheap_ctz(uint32 x) {
    uint32 r = 0;
    if (!(x & 0x0000FFFFu)) { x >>= 16; r += 16; }
    if (!(x & 0x000000FFu)) { x >>= 8; r += 8; }
    if (!(x & 0x0000000Fu)) { x >>= 4; r += 4; }
    if (!(x & 0x00000003u)) { x >>= 2; r += 2; }
    if (!(x & 0x00000001u)) { r += 1; }

    return r;
}

// floormap
static inline int size_to_bin(uint32 size) {
    if (size < KHEAP_SMALL_LIMIT) return (int)(size >> KHEAP_SMALL_SHIFT);
    uint32 fl = kheap_fls(size);
    uint32 sl = (size >> (fl - KHEAP_SL_BITS)) & (KHEAP_SL_COUNT - 1u);
    return (int)(KHEAP_SMALL_BINS + ((fl - KHEAP_FL_MIN) << KHEAP_SL_BITS) + sl);
}

static inline uint32 size_roundceil(uint32 size) {
    if (size < KHEAP_SMALL_LIMIT) return size;

    uint32 step = 1u << (kheap_fls(size) - KHEAP_SL_BITS);
    return (size + step - 1u) & ~(step - 1u);
}

static inline void bin_mask_set(int b) { g_bin_mask[b >> 5] |= (1u << (b & 31)); }
static inline void bin_mask_clear(int b) { g_bin_mask[b >> 5] &= ~(1u << (b & 31)); }

static inline int bin_find_from(int b) {
    uint32 w = (uint32)b >> 5;
    if (w >= BIN_WORDS) return -1;
    uint32 m = g_bin_mask[w] & (~0u << (b & 31));
    for (;;) {
        if (m) return (int)((w << 5) + kheap_ctz(m));
        if (++w >= BIN_WORDS) return -1;
        m = g_bin_mask[w];
    }
}

static inline KHEAP_BLOCK **free_next_ptr(KHEAP_BLOCK *b) { return (KHEAP_BLOCK **)b->data; }
static inline KHEAP_BLOCK **free_prev_ptr(KHEAP_BLOCK *b) { return (KHEAP_BLOCK **)((uint8*)b->data + sizeof(void*)); }

int k_init(void *start_addr, void *end_addr) {
    kprint("[KHEAP] build ts: %s %s\n", __DATE__, __TIME__);
    start_addr = (void *)(((uintptr_t)start_addr + 15u) & ~(uintptr_t)15u);
    end_addr = (void *)(((uintptr_t)end_addr) & ~(uintptr_t)15u);
    if (start_addr >= end_addr) {
        printf("failed to init kheap\n");
        return -1;
    }
    
    // if (g_head != NULL) kprint("[KHEAP] WARNING: g_head is 0x%x (not NULL) before init.\n", PTR32(g_head));
    if ((uint64)((uintptr_t)end_addr - (uintptr_t)start_addr) > 0xFFFFFFF0ull) {
        end_addr = (void *)((uintptr_t)start_addr + 0xFFFFFFF0ull);
    }
    g_kheap_start_addr = start_addr;
    g_kheap_end_addr = end_addr;
    g_total_size = (uint64)((uintptr_t)end_addr - (uintptr_t)start_addr);
    g_total_used_size = 0;
    g_heap_allocated_bytes = 0;

    g_head = NULL;
    g_tail = NULL;
    for (int i = 0; i < NUM_BINS; i++) g_free_bins[i] = NULL;
    for (int i = 0; i < (int)BIN_WORDS; i++) g_bin_mask[i] = 0;
    
    kprint("[KHEAP] Initializing heap from 0x%x to 0x%x (%d MB)\n", PTR32(start_addr), PTR32(end_addr), (uint32)(g_total_size / (1024 * 1024)));
    
    return 0;
}

void *kbrk(int size) {
    void *addr = NULL;
    if (size < 0) return NULL;
    
    if (g_total_used_size + (uint64)size > (uint64)g_total_size) {
        kprint("[KBRK] Out of memory > requested: %d, used: %d, total: %d\n", size, (uint32)g_total_used_size, (uint32)g_total_size);
        return NULL;
    }
    
    uint8 *heap = (uint8 *)g_kheap_start_addr;
    addr = heap + (size_t)g_total_used_size;

    g_total_used_size += size;
    return addr;
}

void pallocs() {
    KHEAP_BLOCK *temp = g_head;
    printf("block size: %d\n", (int)sizeof(KHEAP_BLOCK));
    while (temp != NULL) {
        printf("size:%d, free:%d, data: 0x%x, curr: 0x%x, next: 0x%x\n",
               temp->metadata.size, temp->metadata.is_free, PTR32(temp->data), PTR32(temp), PTR32(temp->next));
        temp = temp->next;
    }
}

BOOL is_block_free(KHEAP_BLOCK *block) {
    if (!block)
        return FALSE;
    return (block->metadata.is_free == TRUE);
}

static void pop_free_list(KHEAP_BLOCK *b) {
    int bin = size_to_bin(b->metadata.size);
    KHEAP_BLOCK *fp = *free_prev_ptr(b);
    KHEAP_BLOCK *fn = *free_next_ptr(b);
    if (fp) *free_next_ptr(fp) = fn; else g_free_bins[bin] = fn;
    if (fn) *free_prev_ptr(fn) = fp;
    if (!g_free_bins[bin]) bin_mask_clear(bin);
}

static void push_free_list(KHEAP_BLOCK *b) {
    int bin = size_to_bin(b->metadata.size);
    *free_prev_ptr(b) = NULL;
    *free_next_ptr(b) = g_free_bins[bin];
    if (g_free_bins[bin]) *free_prev_ptr(g_free_bins[bin]) = b;
    g_free_bins[bin] = b;
    bin_mask_set(bin);
}

static inline BOOL is_block_valid(KHEAP_BLOCK *block) {
    if (!block) return FALSE;
    
    if ((void*)block < g_kheap_start_addr || (void*)block >= g_kheap_end_addr) return FALSE;
    
    if (block->metadata.magic != KHEAP_MAGIC) return FALSE;
    
    void *expected_data = (void*)((uint8*)block + sizeof(KHEAP_BLOCK));
    if (block->data != expected_data) {
        return FALSE;
    }
    
    return TRUE;
}

#ifndef POISSON
#define POISSON 0xDEADC0DEu
#endif

// pad for 16 byte
_Static_assert((sizeof(KHEAP_BLOCK) % 16) == 0, "block size must | 16");
_Static_assert(16 >= 2 * sizeof(void*), "not enough for links");

static inline BOOL blocks_adjacent(KHEAP_BLOCK *a, KHEAP_BLOCK *b) {
    return ((uint8*)a + sizeof(KHEAP_BLOCK) + a->metadata.size) == (uint8*)b;
}

static void split_block(KHEAP_BLOCK *b, uint32 usize) {
    if (b->metadata.size < usize + (uint32)sizeof(KHEAP_BLOCK) + MIN_SPLIT) return;

    KHEAP_BLOCK *nb = (KHEAP_BLOCK *)((uint8 *)b->data + usize);
    nb->metadata.magic = KHEAP_MAGIC;
    nb->data = (void *)((uint8 *)nb + sizeof(KHEAP_BLOCK));
    nb->metadata.size = b->metadata.size - usize - (uint32)sizeof(KHEAP_BLOCK);
    nb->metadata.is_free = TRUE;
    nb->next = b->next;
    nb->prev = b;
    if (b->next) b->next->prev = nb;
    b->next = nb;
    b->metadata.size = usize;
    if (g_tail == b) g_tail = nb;

    KHEAP_BLOCK *n = nb->next;
    if (n && is_block_valid(n) && n->metadata.is_free && blocks_adjacent(nb, n)) {
        pop_free_list(n);
        nb->metadata.size += (uint32)sizeof(KHEAP_BLOCK) + n->metadata.size;
        nb->next = n->next;
        if (n->next) n->next->prev = nb;
        if (g_tail == n) g_tail = nb;
        n->metadata.magic = POISSON;
        n->data = NULL;
    }
    push_free_list(nb);
}

KHEAP_BLOCK *find_free_block(int isize) {
    if (isize <= 0) return NULL;
    uint32 size = (uint32)isize;

    int bin = bin_find_from(size_to_bin(size_roundceil(size)));
    if (bin >= 0) {
        KHEAP_BLOCK *t = g_free_bins[bin];
        if (is_block_valid(t) && t->metadata.is_free && t->metadata.size >= size) return t;
        kprint("[KHEAP] CRITICAL: corrupt free list head at 0x%x\n", PTR32(t));
        return NULL;
    }

    int start = size_to_bin(size);
    for (KHEAP_BLOCK *t = g_free_bins[start]; t != NULL; t = *free_next_ptr(t)) {
        if (!is_block_valid(t)) {
            kprint("[KHEAP] CRITICAL: corrupt free list at 0x%x\n", PTR32(t));
            break;
        }
        if (t->metadata.is_free && t->metadata.size >= size) return t;
    }
    return NULL;
}

void *kmalloc(int size) {
    cli();
    if (size <= 0) {
        sti();
        return NULL;
    }
    if (size > INT_MAX - 15) { sti(); return NULL; }

    size = (size + 15) & ~15;
    uint32 usize = (uint32)size;
    uint64 total_needed = sizeof(KHEAP_BLOCK) + (uint64)usize;
    if (total_needed > (uint64)INT_MAX) { sti(); return NULL; }

    if (g_head == NULL) {
        if (g_total_used_size + total_needed > g_total_size) {
            sti();
            return NULL;
        }

        g_head = (KHEAP_BLOCK *)kbrk((int)total_needed);
        if (!g_head) {
            sti();
            return NULL;
        }

        g_head->metadata.magic = KHEAP_MAGIC;
        g_head->metadata.size = usize;
        g_head->metadata.is_free = FALSE;
        g_head->next = NULL;
        g_head->prev = NULL;
        g_head->data = (void*)((uint8*)g_head + sizeof(KHEAP_BLOCK));
        g_tail = g_head;
        g_heap_allocated_bytes += g_head->metadata.size;

        sti();
        return g_head->data;
    }

    KHEAP_BLOCK *free_block = find_free_block(size);
    if (free_block != NULL) {
        pop_free_list(free_block);
        split_block(free_block, usize);
        free_block->metadata.is_free = FALSE;
        g_heap_allocated_bytes += free_block->metadata.size;
        sti();
        return free_block->data;
    }

    if (g_total_used_size + total_needed > g_total_size) {
        sti();
        return NULL;
    }

    KHEAP_BLOCK *temp = g_tail;
    KHEAP_BLOCK *new_block = (KHEAP_BLOCK *)kbrk((int)total_needed);
    if (!new_block) {
        sti();
        return NULL;
    }

    new_block->metadata.magic = KHEAP_MAGIC;
    new_block->metadata.size = usize;
    new_block->metadata.is_free = FALSE;
    new_block->next = NULL;
    new_block->prev = temp;
    new_block->data = (void*)((uint8*)new_block + sizeof(KHEAP_BLOCK));

    temp->next = new_block;
    g_tail = new_block;
    g_heap_allocated_bytes += new_block->metadata.size;

    sti();
    return new_block->data;
}

void *kcalloc(int n, int size) {
    if (n <= 0 || size <= 0) return NULL;
    if (size > INT_MAX / n) return NULL;
    int total = n * size;
    void *mem = kmalloc(total);
    if (mem) memset(mem, 0, (size_t)total);
    return mem;
}

void *krealloc(void *ptr, int size) {
    if (!ptr) return kmalloc(size);
    if (size <= 0) {
        kfree(ptr);
        return NULL;
    }
    if (size > INT_MAX - 15) return NULL;

    uint32 usize = ((uint32)size + 15u) & ~15u;
    KHEAP_BLOCK *block = (KHEAP_BLOCK *)((uint8 *)ptr - sizeof(KHEAP_BLOCK));

    cli();
    if (!is_block_valid(block) || block->data != ptr || block->metadata.is_free) {
        kprint("!CRITICAL! invalid/corrupted block at 0x%x\n", PTR32(ptr));
        sti();
        return NULL;
    }

    uint32 old_size = block->metadata.size;

    // shrink
    if (old_size >= usize) {
        split_block(block, usize);
        g_heap_allocated_bytes -= old_size - block->metadata.size;
        sti();
        return ptr;
    }

    // grow to next
    KHEAP_BLOCK *next = block->next;
    if (next && is_block_valid(next) && next->metadata.is_free && blocks_adjacent(block, next) &&
        (uint64)old_size + sizeof(KHEAP_BLOCK) + next->metadata.size >= usize) {

        pop_free_list(next);
        block->metadata.size += (uint32)sizeof(KHEAP_BLOCK) + next->metadata.size;
        block->next = next->next;
        if (next->next) next->next->prev = block;
        if (g_tail == next) g_tail = block;
        next->metadata.magic = POISSON;
        next->data = NULL;

        split_block(block, usize);
        g_heap_allocated_bytes += block->metadata.size - old_size;
        sti();
        return ptr;
    }

    if (block == g_tail &&
        (uint8 *)block->data + old_size == (uint8 *)g_kheap_start_addr + g_total_used_size) {
        uint32 extra = usize - old_size;
        if (g_total_used_size + extra <= g_total_size && kbrk((int)extra) != NULL) {
            block->metadata.size = usize;
            g_heap_allocated_bytes += extra;
            sti();
            return ptr;
        }
    }
    sti();

    void *new_ptr = kmalloc(size);
    if (!new_ptr) return NULL;
    memcpy(new_ptr, ptr, (size_t)old_size);
    kfree(ptr);
    return new_ptr;
}

void kfree(void *addr) {
    if (!addr) return;

    cli();

    KHEAP_BLOCK *blk = (KHEAP_BLOCK *)((uint8*)addr - sizeof(KHEAP_BLOCK));

    if (!is_block_valid(blk) || blk->data != addr) {
        kprint("[KFREE] !CRITICAL! Invalid or corrupted block at 0x%x\n", PTR32(addr));
        sti();
        return;
    }

    if (blk->metadata.is_free) {
        kprint("[KFREE] !CRITICAL! Double free at 0x%x\n", PTR32(addr));
        sti();
        return;
    }

    g_heap_allocated_bytes -= blk->metadata.size;
    blk->metadata.is_free = TRUE;

    KHEAP_BLOCK *next = blk->next;
    if (next && is_block_valid(next) && next->metadata.is_free && blocks_adjacent(blk, next)) {
        pop_free_list(next);
        blk->metadata.size += (uint32)sizeof(KHEAP_BLOCK) + next->metadata.size;
        blk->next = next->next;
        if (next->next) next->next->prev = blk;
        if (g_tail == next) g_tail = blk;

        next->metadata.magic = POISSON;
        next->data = NULL;
    }

    KHEAP_BLOCK *prev = blk->prev;
    if (prev && is_block_valid(prev) && prev->metadata.is_free && blocks_adjacent(prev, blk)) {
        pop_free_list(prev);
        prev->metadata.size += (uint32)sizeof(KHEAP_BLOCK) + blk->metadata.size;
        prev->next = blk->next;
        if (blk->next) blk->next->prev = prev;
        if (g_tail == blk) g_tail = prev;

        blk->metadata.magic = POISSON;
        blk->data = NULL;
        blk = prev; //list the merged
    }
    push_free_list(blk);

    sti();
}

void kvalid() {
    KHEAP_BLOCK *temp = g_head;
    int block_count = 0;
    int corrupted_blocks = 0;
    uint64 total_allocated = 0;
    uint64 total_free = 0;
    int free_blocks = 0;
    int allocated_blocks = 0;
    
    while (temp != NULL) {
        block_count++;
        
        if (block_count > 10000) {
            kprint("circular\n");
            return;
        }
        
        if (!is_block_valid(temp)) {
            corrupted_blocks++;
            kprint("[KHEAP] skipping corrupted block 0x%x\n", PTR32(temp));
            temp = temp->next;
            continue;
        }
        
        if (temp->metadata.is_free) {
            total_free += temp->metadata.size;
            free_blocks++;
        } else {
            total_allocated += temp->metadata.size;
            allocated_blocks++;
        }
        
        temp = temp->next;
    }
    
    kprint(">> kheap report >>\n");
    kprint("BLOCKS: %d (allocated: %d, free: %d, corrupted: %d)\n", block_count, allocated_blocks, free_blocks, corrupted_blocks);
    kprint("allocated %d bytes\n", (uint32)total_allocated);
    kprint("free mem of %d bytes\n", (uint32)total_free);
    kprint("committed %d bytes\n", (uint32)g_total_used_size);
    kprint("%d bytes total\n", (uint32)g_total_size);
    kprint("%d bytes is available\n", (uint32)(g_total_size - g_total_used_size));
    
    if (corrupted_blocks > 0) kprint("[KHEAP] %d corrupted\n", corrupted_blocks);
    if (free_blocks > 10) kprint("[KHEAP] heap is highly fragmented (%d free blocks)\n", free_blocks);
}