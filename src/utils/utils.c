#include "utils.h"
#include "serial.h"
#include "console.h"
#include "fat32.h"
#include "kheap.h"
#include "string.h"
#include "bmp.h"
#include "types.h"
#include "kernel.h"

extern uint32 timer_ticks;

void panic(char *msg){
    panic_splash();
    printf("\nbweh. rock is down! \nhalt is requested due to: %s\n", msg);
    kprint("\nbweh. rock is down! \nhalt is requested due to: %s\n", msg);
    asm volatile("hlt");
}

preloaded_t* preload_bmp(const char* filename) {
    char* bmp_data = fat_read_file((char*)filename);
    if (!bmp_data) return NULL;

    BMP_FILE_H* fh = (BMP_FILE_H*)bmp_data;
    if (fh->type != 0x4D42) {
        kfree(bmp_data);
        return NULL;
    }

    BMP_INFO_H* ih = (BMP_INFO_H*)(bmp_data + sizeof(BMP_FILE_H));
    if (ih->bpp != 24 || ih->width <= 0 || ih->height <= 0) {
        kfree(bmp_data);
        return NULL;
    }

    preloaded_t* preloaded = (preloaded_t*)kmalloc(sizeof(preloaded_t));
    if (!preloaded) {
        kfree(bmp_data);
        return NULL;
    }

    preloaded->width = ih->width;
    preloaded->height = ih->height;
    preloaded->row_padded = (preloaded->width * 3 + 3) & ~3;
    
    uint32 image_size = preloaded->row_padded * preloaded->height;
    preloaded->pixel_data = (char*)kmalloc(image_size);
    if (!preloaded->pixel_data) {
        kfree(preloaded);
        kfree(bmp_data);
        return NULL;
    }

    memcpy(preloaded->pixel_data, bmp_data + fh->offset, image_size);

    kfree(bmp_data);
    return preloaded;
}

void free_preloaded_bmp(preloaded_t* bmp) {
    if (bmp) {
        if (bmp->pixel_data) {
            kfree(bmp->pixel_data);
        }
        kfree(bmp);
    }
}

uint32 krand(void) {
    static uint32 rng_state = 0;
    if (rng_state == 0) rng_state = timer_ticks | 1;

    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

float randf(void) {
    return (float)krand() / 4294967296.0f;
}

uint32 randrange(uint32 min_val, uint32 max_val) {
    if (max_val <= min_val) return min_val;
    return min_val + (krand() % (max_val - min_val + 1));
}

void local_seed(local_rng_t *rng, uint32 seed) {
    if (!rng) return;
    rng->state = seed ? seed : 0x6D2B79F5u;
}
uint32 local_next(local_rng_t *rng) {
    if (!rng) return 0;
    rng->state ^= rng->state << 13;
    rng->state ^= rng->state >> 17;
    rng->state ^= rng->state << 5;
    return rng->state;
}
uint32 local_randrange(local_rng_t *rng, uint32 min_val, uint32 max_val) {
    if (max_val <= min_val) return min_val;

    uint32 range = max_val - min_val + 1;
    if (range == 0) return local_next(rng);

    uint32 threshold = (uint32)(-range) % range;
    uint32 value;
    do {
        value = local_next(rng);
    } while (value < threshold);

    return min_val + value % range;
}

int ss_in_range(double value) {
    return value >= SS_MIN_VALUE && value <= SS_MAX_VALUE;
}

int ss_parse_dec(const char *s, char **end, double *out) {
    unsigned long long whole = 0;
    unsigned long long limit;
    double value;
    int negative = 0, digits = 0, decimals = 0;
    int fraction_nonzero = 0;

    if (*s == '-' || *s == '+') {
        negative = (*s == '-');
        s++;
    }

    limit = negative ? (unsigned long long)LLONG_MAX + 1ULL : (unsigned long long)LLONG_MAX;

    while (*s >= '0' && *s <= '9') {
        unsigned int digit = *s++ - '0';
        if (whole > (limit - digit) / 10ULL) return 0;
        whole = whole * 10ULL + digit;
        digits++;
    }

    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') {
            if (decimals == 6) return 0;
            int digit = *s++ - '0';
            if (digit) fraction_nonzero = 1;
            decimals++;
            digits++;
        }
    }

    if (!digits) return 0;
    if (whole == limit && fraction_nonzero) return 0;

    value = (double)whole;
    if (decimals) {
        const char *decimal = s - decimals;
        double fraction = 0.1;
        while (decimal < s) {
            value += (*decimal++ - '0') * fraction;
            fraction *= 0.1;
        }
    }
    *out = negative ? -value : value;
    *end = (char *)s;
    return 1;
}

int ss_pow(double base, double exp, double *result) {
    long long signed_exp;
    unsigned long long magnitude;
    double value = 1.0;

    if (exp < SS_MIN_VALUE || exp >= SS_MAX_VALUE) return 0;

    signed_exp = (long long)exp;
    if ((double)signed_exp != exp) return 0;

    if (signed_exp < 0) {
        if (base == 0.0) return 0;
        base = 1.0 / base;
        magnitude = (unsigned long long)(-(signed_exp + 1)) + 1ULL;
    } else {
        magnitude = (unsigned long long)signed_exp;
    }

    while (magnitude) {
        if (magnitude & 1ULL) {
            value *= base;
            if (!ss_in_range(value)) return 0;
        }

        magnitude >>= 1;
        if (magnitude) {
            base *= base;
            if (!ss_in_range(base)) return 0;
        }
    }

    *result = value;
    return 1;
}