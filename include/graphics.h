#ifndef GRAPHICS_H
#define GRAPHICS_H
#include "types.h"
#include <stdbool.h>
#include "fonts.h"

void rect(int x, int y, int width, int height, uint32 col);
void rect_border(int x, int y, int w, int h, uint32 col);
void rect_grad(int x, int y, int width, int height, uint32 start_color, uint32 end_color);
int rrect_inset(int row, int width, int height, int radius);
void rrect_fill(int x, int y, int width, int height, int radius, uint32 col);
void rrect_grad(int x, int y, int width, int height, int radius, uint32 start_color, uint32 end_color);
void rrect_fill_border(int x, int y, int width, int height, int radius, int border_width, uint32 fill_color, uint32 border_color);
void circle(int center_x, int center_y, int radius, uint32 col);
void circle_f(int center_x, int center_y, int radius, uint32 col);

void text(const char* str, int x, int y, uint32 colour, font_t font_type, bool bold);
void text_ex(const char* str, int x, int y, uint32 colour, font_t font_type, bool bold, int scale);
void text_clip(const char* str, int x, int y, uint32 colour, font_t font_type);
void line(int x1, int y1, int x2, int y2, uint32 col);
void hline(int x, int y, int w, uint32 c);
void vline(int x, int y, int h, uint32 c);

void bevel_raised(int x, int y, int w, int h, uint32 hi, uint32 sha);
void bevel_inset(int x, int y, int w, int h, uint32 hi, uint32 sha);

void set_clip(int x, int y, int w, int h);
void reset_clip();
BOOL clipper_contains(int x, int y);
BOOL clipper_intersects(int x, int y, int w, int h);

#endif
