#ifndef UTILS_H
#define UTILS_H
#include "types.h"
#include <limits.h>

#define SS_MAX_VALUE 9223372036854775808.0
#define SS_MIN_VALUE (-9223372036854775808.0)

typedef struct {
    char* pixel_data;
    int width;
    int height;
    int row_padded;
} preloaded_t;

typedef struct {
    uint32 state;
} local_rng_t;

void panic(char *message);

preloaded_t* preload_bmp(const char* filename);
void free_preloaded_bmp(preloaded_t* bmp);

uint32 krand(void);
float randf(void);
uint32 randrange(uint32 min_val, uint32 max_val);
void local_seed(local_rng_t *rng, uint32 seed);
uint32 local_next(local_rng_t *rng);
uint32 local_randrange(local_rng_t *rng, uint32 min_val, uint32 max_val);

int ss_in_range(double value);
int ss_parse_dec(const char *s, char **end, double *out);
int ss_pow(double base, double exp, double *result);

static inline uint16 htons(uint16 v) { return (uint16)((v << 8) | (v >> 8)); }
static inline uint16 ntohs(uint16 v) { return htons(v); }

static inline uint32 htonl(uint32 v) {
    return ((v << 24) & 0xFF000000) |
           ((v <<  8) & 0x00FF0000) |
           ((v >>  8) & 0x0000FF00) |
           ((v >> 24) & 0x000000FF);
}

static inline uint32 ntohl(uint32 v) { return htonl(v); }

static inline void cli() {
    __asm__ volatile("cli");
}

static inline void sti() {
    __asm__ volatile("sti");
}

#endif