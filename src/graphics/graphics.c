#include "console.h"
#include "graphics.h"
#include "kmath.h"
#include "vesa.h"
#include "../../include/fonts.h"

extern uint32 *g_back_buffer;
extern uint32 g_width;
extern uint32 g_height;

static int g_clip_x = 0;
static int g_clip_y = 0;
static int g_clip_w = 4096;
static int g_clip_h = 4096;
#define CLIP_STACK_MAX 16
static int g_clip_stack_x[CLIP_STACK_MAX];
static int g_clip_stack_y[CLIP_STACK_MAX];
static int g_clip_stack_w[CLIP_STACK_MAX];
static int g_clip_stack_h[CLIP_STACK_MAX];
static int g_clip_stack_depth = 0;

void set_clip(int x, int y, int w, int h) {
    if (g_clip_stack_depth < CLIP_STACK_MAX) {
        g_clip_stack_x[g_clip_stack_depth] = g_clip_x;
        g_clip_stack_y[g_clip_stack_depth] = g_clip_y;
        g_clip_stack_w[g_clip_stack_depth] = g_clip_w;
        g_clip_stack_h[g_clip_stack_depth] = g_clip_h;
        g_clip_stack_depth++;
    }

    int right = x + w;
    int bottom = y + h;
    int current_right = g_clip_x + g_clip_w;
    int current_bottom = g_clip_y + g_clip_h;

    if (x < g_clip_x) x = g_clip_x;
    if (y < g_clip_y) y = g_clip_y;
    if (right > current_right) right = current_right;
    if (bottom > current_bottom) bottom = current_bottom;

    g_clip_x = x;
    g_clip_y = y;
    g_clip_w = right - x;
    g_clip_h = bottom - y;
}

void reset_clip() {
    if (g_clip_stack_depth > 0) {
        g_clip_stack_depth--;
        g_clip_x = g_clip_stack_x[g_clip_stack_depth];
        g_clip_y = g_clip_stack_y[g_clip_stack_depth];
        g_clip_w = g_clip_stack_w[g_clip_stack_depth];
        g_clip_h = g_clip_stack_h[g_clip_stack_depth];
    } else {
        g_clip_x = 0;
        g_clip_y = 0;
        g_clip_w = 4096;
        g_clip_h = 4096;
    }
}

// pebblesonaa reference??
BOOL clipper_intersects(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return FALSE;

    int right = x + w;
    int bottom = y + h;
    int clip_right = g_clip_x + g_clip_w;
    int clip_bottom = g_clip_y + g_clip_h;

    return x < clip_right && right > g_clip_x &&
           y < clip_bottom && bottom > g_clip_y &&
           x < (int)g_width && right > 0 &&
           y < (int)g_height && bottom > 0;
}

BOOL clipper_contains(int x, int y) {
    if (g_clip_stack_depth == 0) return TRUE;
    return x >= g_clip_x && x < g_clip_x + g_clip_w &&
           y >= g_clip_y && y < g_clip_y + g_clip_h;
}

#define FF_PUTPIXEL(x, y, col) g_back_buffer[(y) * g_width + (x)] = (col)
#define FF_GETPIXEL(x, y) g_back_buffer[(y) * g_width + (x)]

void rect(int x, int y, int width, int height, uint32 col) {
    if (width <= 0 || height <= 0) return;

    uint32 screen_width = vbe_get_width();
    uint32 screen_height = vbe_get_height();

    int start_x = (x < 0) ? 0 : x;
    int start_y = (y < 0) ? 0 : y;
    int end_x = (x + width > (int)screen_width) ? (int)screen_width : x + width;
    int end_y = (y + height > (int)screen_height) ? (int)screen_height : y + height;

    if (start_x < g_clip_x) start_x = g_clip_x;
    if (start_y < g_clip_y) start_y = g_clip_y;
    if (end_x > g_clip_x + g_clip_w) end_x = g_clip_x + g_clip_w;
    if (end_y > g_clip_y + g_clip_h) end_y = g_clip_y + g_clip_h;

    
    if (start_x >= (int)screen_width || 
        start_y >= (int)screen_height ||
        end_x <= 0 || end_y <= 0 || start_x >= end_x || start_y >= end_y) {
        return;
    }

    int line_width = end_x - start_x;

    uint8 alpha = (col >> 24) & 0xFF;
    if (alpha == 0) return;
    if (alpha == 255) {
        for (int draw_y = start_y; draw_y < end_y; draw_y++) {
            uint32* scanline = &g_back_buffer[draw_y * screen_width + start_x];

            if (start_x >= 0 && end_x <= (int)screen_width) {
                for (int i = 0; i < line_width; i++) {
                    scanline[i] = col;
                }
            } else {
                for (int draw_x = start_x; draw_x < end_x; draw_x++) {
                    if (draw_x >= 0 && draw_x < (int)screen_width) {
                        FF_PUTPIXEL(draw_x, draw_y, col);
                    }
                }
            }
        }
    } else {
        int blend_end_x = end_x;
        int blend_end_y = end_y;
        if (blend_end_x > (int)g_width) blend_end_x = (int)g_width;
        if (blend_end_y > (int)g_height) blend_end_y = (int)g_height;
        if (start_x >= blend_end_x || start_y >= blend_end_y) return;

        uint32 fg_red = (col >> 16) & 0xFF;
        uint32 fg_green = (col >> 8) & 0xFF;
        uint32 fg_blue = col & 0xFF;
        uint32 inverse_alpha = 255 - alpha;

        for (int draw_y = start_y; draw_y < blend_end_y; draw_y++) {
            uint32* scanline = &g_back_buffer[draw_y * g_width + start_x];
            for (int i = 0; i < blend_end_x - start_x; i++) {
                uint32 bg = scanline[i];
                uint32 red = (fg_red * alpha + ((bg >> 16) & 0xFF) * inverse_alpha) / 255;
                uint32 green = (fg_green * alpha + ((bg >> 8) & 0xFF) * inverse_alpha) / 255;
                uint32 blue = (fg_blue * alpha + (bg & 0xFF) * inverse_alpha) / 255;
                scanline[i] = RGBA(red, green, blue, 255);
            }
        }
    }
}

void rect_border(int x, int y, int w, int h, uint32 col) {
    rect(x, y, w, 1, col);
    rect(x, y + h - 1, w, 1, col);
    rect(x, y, 1, h, col);
    rect(x + w - 1, y, 1, h, col);
}

void rect_grad(int x, int y, int width, int height, uint32 start_col, uint32 end_color) {
    if (width <= 0 || height <= 0) return;

    uint32 screen_width = vbe_get_width();
    uint32 screen_height = vbe_get_height();
    
    int start_x = (x < 0) ? 0 : x;
    int start_y = (y < 0) ? 0 : y;
    int end_x = (x + width > (int)screen_width) ? (int)screen_width : x + width;
    int end_y = (y + height > (int)screen_height) ? (int)screen_height : y + height;

    if (start_x < g_clip_x) start_x = g_clip_x;
    if (start_y < g_clip_y) start_y = g_clip_y;
    if (end_x > g_clip_x + g_clip_w) end_x = g_clip_x + g_clip_w;
    if (end_y > g_clip_y + g_clip_h) end_y = g_clip_y + g_clip_h;

    
    if (start_x >= (int)screen_width || 
        start_y >= (int)screen_height ||
        end_x <= 0 || end_y <= 0 || start_x >= end_x || start_y >= end_y) {
        return;
    }
    
    int line_width = end_x - start_x;
    
    if (start_col == end_color) {
        rect(x, y, width, height, start_col);
        return;
    }
    
    uint8 start_r = (start_col >> 16) & 0xFF;
    uint8 start_g = (start_col >> 8) & 0xFF;
    uint8 start_b = start_col & 0xFF;
    uint8 start_a = (start_col >> 24) & 0xFF;

    uint8 end_r = (end_color >> 16) & 0xFF;
    uint8 end_g = (end_color >> 8) & 0xFF;
    uint8 end_b = end_color & 0xFF;
    uint8 end_a = (end_color >> 24) & 0xFF;

    if (height <= 1) {
        rect(x, y, width, height, start_col);
        return;
    }
    
    float r_step = (float)(end_r - start_r) / (height - 1);
    float g_step = (float)(end_g - start_g) / (height - 1);
    float b_step = (float)(end_b - start_b) / (height - 1);
    float a_step = (float)(end_a - start_a) / (height - 1);

    
    for (int draw_y = start_y; draw_y < end_y; draw_y++) {
        
        int rel_y = draw_y - y;
        if (rel_y < 0) rel_y = 0;
        if (rel_y >= height) rel_y = height - 1;

        uint8 r = start_r + (int)(r_step * rel_y);
        uint8 g = start_g + (int)(g_step * rel_y);
        uint8 b = start_b + (int)(b_step * rel_y);
        uint8 a = start_a + (int)(a_step * rel_y);

        uint32 col = (a << 24) | (r << 16) | (g << 8) | b;
        
        uint32* scanline = &g_back_buffer[draw_y * screen_width + start_x];

        if (a == 255) {
            
            if (start_x >= 0 && end_x <= (int)screen_width) {
                for (int i = 0; i < line_width; i++) {
                    scanline[i] = col;
                }
            } else {
                for (int draw_x = start_x; draw_x < end_x; draw_x++) {
                    if (draw_x >= 0 && draw_x < (int)screen_width) {
                        FF_PUTPIXEL(draw_x, draw_y, col);
                    }
                }
            }
        }
        else if (a > 0) {
            for (int draw_x = start_x; draw_x < end_x; draw_x++) {
                pixel(draw_x, draw_y, col);
            }
        }
        
    }
}

static int rrect_rad(int width, int height, int rad) {
    if (rad < 0) return 0;
    int max_rad = (width < height ? width : height) / 2;
    return rad < max_rad ? rad : max_rad;
}

int rrect_inset(int row, int width, int height, int rad) {
    if (width <= 0 || height <= 0 || row < 0 || row >= height || rad <= 0) return 0;
    rad = rrect_rad(width, height, rad);
    if (rad <= 0) return 0;

    int dist = row < rad ? rad - row :
                  (row >= height - rad ? row - (height - rad - 1) : 0);
    int dx = rad;
    while (dx > 0 && dx * dx + dist * dist > rad * rad) dx--;
    return rad - dx;
}

static uint32 rrect_lerp_col(uint32 start, uint32 end, int pos, int div) {
    int red = (start >> 16) & 0xFF;
    int green = (start >> 8) & 0xFF;
    int blue = start & 0xFF;
    int alpha = (start >> 24) & 0xFF;
    red += (((int)((end >> 16) & 0xFF) - red) * pos) / div;
    green += (((int)((end >> 8) & 0xFF) - green) * pos) / div;
    blue += (((int)(end & 0xFF) - blue) * pos) / div;
    alpha += (((int)((end >> 24) & 0xFF) - alpha) * pos) / div;
    return RGBA(red, green, blue, alpha);
}

void rrect_fill(int x, int y, int width, int height, int rad, uint32 col) {
    if (width <= 0 || height <= 0) return;
    rad = rrect_rad(width, height, rad);

    for (int row = 0; row < height; row++) {
        if (row == rad && height > 2 * rad) {
            rect(x, y + row, width, height - 2 * rad, col);
            row = height - rad - 1;
            continue;
        }
        int inset = rrect_inset(row, width, height, rad);
        rect(x + inset, y + row, width - 2 * inset, 1, col);
    }
}

void rrect_grad(int x, int y, int width, int height, int rad, uint32 start_col, uint32 end_color) {
    if (width <= 0 || height <= 0) return;
    rad = rrect_rad(width, height, rad);
    int div = height > 1 ? height - 1 : 1;

    for (int row = 0; row < height; row++) {
        int inset = rrect_inset(row, width, height, rad);
        uint32 col = rrect_lerp_col(start_col, end_color, row, div);
        rect(x + inset, y + row, width - 2 * inset, 1, col);
    }
}

void rrect_fill_border(int x, int y, int width, int height, int rad, int border_w, uint32 fill_col, uint32 border_col) {
    if (width <= 0 || height <= 0) return;
    if (border_w <= 0) {
        rrect_fill(x, y, width, height, rad, fill_col);
        return;
    }

    int outer_radius = rrect_rad(width, height, rad);
    rrect_fill(x, y, width, height, outer_radius, border_col);

    int inner_width = width - 2 * border_w;
    int inner_height = height - 2 * border_w;
    if (inner_width <= 0 || inner_height <= 0) return;
    int inner_radius = outer_radius - border_w;
    if (inner_radius < 0) inner_radius = 0;
    rrect_fill(x + border_w, y + border_w, inner_width, inner_height, inner_radius, fill_col);
}

static inline void plot_px(int x, int y, int width, int height, uint32 col) {
    if ((unsigned)x < (unsigned)width && (unsigned)y < (unsigned)height) {
        pixel(x, y, col);
    }
}

void circle(int center_x, int center_y, int rad, uint32 col) {
    if (rad <= 0) return;
    
    int screen_width = vbe_get_width();
    int screen_height = vbe_get_height();
    
    if (center_x + rad < 0 || center_x - rad >= screen_width ||
        center_y + rad < 0 || center_y - rad >= screen_height) {
        return;
    }
    
    int x = rad;
    int y = 0;
    int err = 0;

    while (x >= y) {
        plot_px(center_x + x, center_y + y, screen_width, screen_height, col);
        plot_px(center_x + y, center_y + x, screen_width, screen_height, col);
        plot_px(center_x - y, center_y + x, screen_width, screen_height, col);
        plot_px(center_x - x, center_y + y, screen_width, screen_height, col);
        plot_px(center_x - x, center_y - y, screen_width, screen_height, col);
        plot_px(center_x - y, center_y - x, screen_width, screen_height, col);
        plot_px(center_x + y, center_y - x, screen_width, screen_height, col);
        plot_px(center_x + x, center_y - y, screen_width, screen_height, col);

        if (err <= 0) {
            y += 1;
            err += 2 * y + 1;
        } else {
            x -= 1;
            err -= 2 * x + 1;
        }
    }
}

void circle_f(int center_x, int center_y, int rad, uint32 col) {
    int radius_squared = rad * rad;

    for (int dy = -rad; dy <= rad; dy++) {
        int dx = (int)sqrt(radius_squared - dy * dy);
        rect(center_x - dx, center_y + dy, dx * 2 + 1, 1, col);
    }
}

// from here onwards is essentially all my secondary stuff

void text_ex(const char* str, int x, int y, uint32 colour, font_t font_type, bool bold, int scale) {
    if (!str) return;
    if (scale <= 0) scale = 1;

    const FontInfo* font_info = get_font_info(font_type);
    if (!font_info) return;

    const int sw = (int)g_width;
    const int sh = (int)g_height;
    const int clip_right = g_clip_x + g_clip_w;
    const int clip_bottom = g_clip_y + g_clip_h;
    const int font_w = font_info->width;
    const int font_h = font_info->height;

    if (y >= sh || y + font_h * scale <= 0) return;

    const uint8 alpha = (colour >> 24) & 0xFF;
    if (alpha == 0) return;
    const bool opaque = (alpha == 255);

    const int px_span = scale + (bold ? 1 : 0);
    const int char_step = (font_w + 1) * scale + (bold ? 1 : 0);

    int cx = x;
    for (int ci = 0; str[ci] != '\0' && ci < 1024; ci++, cx += char_step) {
        if (cx >= sw) break;
        if (cx + font_w * scale <= 0) continue;

        int code = (unsigned char)str[ci];
        if (code < 32 || code > 126) code = 32;

        if (scale == 1 && !bold) {
            // row major
            for (int row = 0; row < font_h; row++) {
                int py = y + row;
                if (py < 0 || py >= sh || py < g_clip_y || py >= clip_bottom) continue;

                uint32 *row_ptr = g_back_buffer + py * sw;
                int current_cx = x;
                for (int ci = 0; str[ci] != '\0' && ci < 1024; ci++, current_cx += char_step) {
                    if (current_cx >= sw || current_cx >= clip_right) break;
                    if (current_cx + font_w <= 0) continue;

                    int code = (unsigned char)str[ci];
                    if (code < 32 || code > 126) code = 32;

                    unsigned int bits = font_info->get_char(code, row);
                    if (!bits) continue;

                    for (int col = 0; col < font_w; col++) {
                        if ((bits >> (font_w - 1 - col)) & 1) {
                            int px = current_cx + col;
                            if (px >= 0 && px < sw && px >= g_clip_x && px < clip_right) {
                                if (opaque) row_ptr[px] = colour;
                                else row_ptr[px] = blend_pixel(colour, row_ptr[px]);
                            }
                        }
                    }
                }
            }
        } else {
            for (int row = 0; row < font_h; row++) {
                int py = y + row * scale;
                if (py + scale <= 0 || py >= sh || py + scale <= g_clip_y || py >= clip_bottom) continue;

                int y0 = py < 0 ? 0 : py;
                int y1 = py + scale > sh ? sh : py + scale;
                if (y0 < g_clip_y) y0 = g_clip_y;
                if (y1 > clip_bottom) y1 = clip_bottom;

                unsigned int bits = font_info->get_char(code, row);
                if (!bits) continue;

                for (int col = 0; col < font_w; col++) {
                    if ((bits >> (font_w - 1 - col)) & 1) {
                        int px = cx + col * scale;
                        if (px + px_span <= 0 || px >= sw || px + px_span <= g_clip_x || px >= clip_right) continue;

                        int x0 = px < 0 ? 0 : px;
                        int x1 = px + px_span > sw ? sw : px + px_span;
                        if (x0 < g_clip_x) x0 = g_clip_x;
                        if (x1 > clip_right) x1 = clip_right;

                        for (int sy = y0; sy < y1; sy++) {
                            uint32 *row_ptr = g_back_buffer + sy * sw;
                            if (opaque) {
                                for (int sx = x0; sx < x1; sx++) row_ptr[sx] = colour;
                            } else {
                                for (int sx = x0; sx < x1; sx++)
                                    row_ptr[sx] = blend_pixel(colour, row_ptr[sx]);
                            }
                        }
                    }
                }
            }
        }
    }
}

void text(const char* str, int x, int y, uint32 colour, font_t font_type, bool bold) {
    text_ex(str, x, y, colour, font_type, bold, 1);
}

void text_clip(const char* str, int x, int y, uint32 colour, font_t font_type) {
    if (!str) return;

    const FontInfo* font_info = get_font_info(font_type);
    if (!font_info) return;

    const int sw = (int)g_width;
    const int sh = (int)g_height;
    
    const uint8 alpha = (colour >> 24) & 0xFF;
    if (alpha == 0) return;
    const bool opaque = (alpha == 255);

    const int font_w = font_info->width;
    const int font_h = font_info->height;

    if (y >= sh || y + font_h <= 0) return;

    int cx = x;

    for (int ci = 0; str[ci] != '\0' && ci < 1024; ci++, cx += font_w) {
        if (cx >= sw) break;
        if (cx + font_w <= 0) continue;

        int code = (unsigned char)str[ci];
        if (code < 32 || code > 126) code = 32;

        for (int row = 0; row < font_h; row++) {
            int py = y + row;
            if (py < 0 || py >= sh) continue;

            unsigned int bits = font_info->get_char(code, row);
            if (!bits) continue;

            uint32 *row_ptr = g_back_buffer + py * sw;

            for (int col = 0; col < font_w; col++) {
                if ((bits >> (font_w - 1 - col)) & 1) {
                    int px = cx + col;
                    if (px >= 0 && px < sw) {
                        if (opaque) row_ptr[px] = colour;
                        else row_ptr[px] = blend_pixel(colour, row_ptr[px]);
                    }
                }
            }
        }
    }
}

void line(int x1, int y1, int x2, int y2, uint32 col) {
    int dx = (x2 > x1) ? x2 - x1 : x1 - x2;
    int dy = (y2 > y1) ? y2 - y1 : y1 - y2;

    int sx = (x1 < x2) ? 1 : -1;
    int sy = (y1 < y2) ? 1 : -1;

    int err = dx - dy;

    while (1) {
        pixel(x1, y1, col);

        if (x1 == x2 && y1 == y2) break;
        int e2 = 2 * err;
        if (e2 > -dy) {
            err -= dy;
            x1 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y1 += sy;
        }
    }
}

void hline(int x, int y, int w, uint32 c) { rect(x, y, w, 1, c); }
void vline(int x, int y, int h, uint32 c) { rect(x, y, 1, h, c); }

// from here is the bougie ass stuff

void bevel_raised(int x, int y, int w, int h, uint32 hi, uint32 sha) {
    hline(x, y, w, hi);
    hline(x, y + 1, w - 1, hi);
    vline(x, y, h, hi);
    vline(x + 1, y + 1, h - 2, hi);
    
    hline(x + 1, y + h - 2, w - 1, sha);
    hline(x, y + h - 1, w, sha);
    vline(x + w - 2, y + 1, h - 1, sha);
    vline(x + w - 1, y, h, sha);
}

void bevel_inset(int x, int y, int w, int h, uint32 hi, uint32 sha) { bevel_raised(x, y, w, h, sha, hi); }