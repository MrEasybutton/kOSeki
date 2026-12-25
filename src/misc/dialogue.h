#ifndef DIALOGUE_H
#define DIALOGUE_H

#include "graphics.h"
#include "bmp.h"

#define DIALOGUE_MAX_LEN 160
#define DIALOGUE_PICK_MAX 128
#define DIALOGUE_RARE_THRESHOLD 35132870u

typedef struct {
    uint32 bg;
    uint32 border_lo, border_hi;
    uint32 text;
    uint32 dropsh;
} chattheme; // i know this looks useless but its gonna be reused trust me

typedef struct {
    char text[DIALOGUE_MAX_LEN];
    uint32 start_ticks;
    uint32 ticks_per_char;
    Bitmap* spr;
    const char* spr_path;
    int spr_size;
    int font;
    int text_y_ofs;
    chattheme theme;
} Dialogue;

void dialogue_init(Dialogue* d, const char* portrait_path, int spr_size, const chattheme* theme);
void dialogue_set(Dialogue* d, const char* text);
void dialogue_skip(Dialogue* d);
BOOL dialogue_ended(const Dialogue* d);
BOOL dialogue_draw(Dialogue* d, int x, int y, int w, int h);

#endif