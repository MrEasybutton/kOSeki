#include "apps/WAHtercolour.h"
#include "procsys.h"
#include "gui.h"
#include "pon.h"
#include "graphics.h"
#include "string.h"
#include "kheap.h"
#include "vesa.h"
#include "kmath.h"
#include "bmp.h"
#include "serial.h"
#include "keyboard.h"
#include "fat32.h"
#include "bae.h"
#include <stdint.h>

#define WIN_BORDER 2
#define TITLEBAR_H 20

#define WAH_CANVAS_X 15
#define WAH_CANVAS_Y 44
#define WAH_TOOL_H 26
#define WAH_CANVAS_WIDTH 512
#define WAH_CANVAS_HEIGHT 360
#define WAH_BOTTOM_Y (WAH_CANVAS_Y + WAH_CANVAS_HEIGHT + 14)

#define WAH_DIALOG_WIDTH 300
#define WAH_DIALOG_HEIGHT 160
#define WAH_DIALOG_SAVE_HEIGHT 184
#define WAH_PATH_LEN 512

#define WAH_PANEL_X 545
#define WAH_PANEL_WIDTH 252

#define WAH_WHEEL_CX 671
#define WAH_WHEEL_CY 92
#define WAH_WHEEL_OUTER_RADIUS 62
#define WAH_WHEEL_INNER_RADIUS 45

#define WAH_TRI_APEX_Y -44
#define WAH_TRI_BASE_Y 26
#define WAH_TRI_HALF_W 36

#define WAH_SLIDER_X 572
#define WAH_SLIDER_Y 300
#define WAH_SLIDER_WIDTH 200
#define WAH_SLIDER_HEIGHT 12

#define WAH_PALETTE_BOX_X 558
#define WAH_PALETTE_BOX_Y 361
#define WAH_PALETTE_BOX_WIDTH 212
#define WAH_PALETTE_BOX_HEIGHT 60

#define WAH_MAX_BRUSH_SIZE 24
#define WAH_MIN_BRUSH_SIZE 1
#define WAH_MAX_INTENSITY 100
#define WAH_MIN_INTENSITY 0

#define WAH_TEXT_MAX 16
#define WAH_TEXT_LEN 64
#define WAH_TEXT_MAX_SCALE 6
#define WAH_TEXT_PAD 2
#define WAH_TEXT_FONT FONT_KALNIA
#define WAH_GLYPH_W 11
#define WAH_GLYPH_H 16
#define WAH_PANEL_CONTENT_H 460

typedef enum {
    BRUSH_ROUND = 0,
    BRUSH_SQUARE = 1,
    BRUSH_SPLATTER = 2
} WAHBrushType;

#define WAH_BRUSH_CARD_PAD 12
#define WAH_BRUSH_BTN_Y 196
#define WAH_BRUSH_BTN_H 34
#define WAH_BRUSH_BTN_GAP 6

// most of the app palettes are a mix of arbitrary numbers that look nice, google colour picker and chatgpt'd stuff lmao
// update: ok this pisses me off I need to stop being lazy
// TODO: refactor col names

#define COLOR_WAH_BACKGROUND RGB(41, 30, 56)
#define COLOR_WAH_PANEL RGB(73, 61, 89)
#define COLOR_WAH_NEU_LIGHT RGB(100, 86, 118)
#define COLOR_WAH_NEU_DARK RGB(46, 37, 58)
#define COLOR_WAH_NEU_IN_LIGHT RGB(86, 72, 104)
#define COLOR_WAH_NEU_IN_DARK RGB(38, 29, 48)
#define COLOR_WAH_BORDER RGB(198, 127, 80)
#define COLOR_WAH_BORDER_LIGHT RGB(232, 172, 130)
#define COLOR_WAH_BORDER_DARK RGB(138, 84, 44)
#define COLOR_WAH_ACCENT RGB(198, 127, 80)
#define COLOR_WAH_ACCENT_FILL RGB(138, 84, 44)
#define COLOR_WAH_TEXT RGB(209, 186, 219)
#define COLOR_WAH_TEXT_DIM RGB(148, 126, 163)
#define COLOR_WAH_SLIDER_BG RGB(41, 30, 56)
#define COLOR_WAH_SLIDER_THUMB RGB(198, 127, 80)
#define COLOR_WAH_DIALOG_ACCENT1 RGB(53, 12, 77)
#define COLOR_WAH_DIALOG_ACCENT2 RGB(95, 69, 110)
#define COLOR_WAH_CANVAS_BG RGB(245, 242, 248)
#define COLOR_WAH_CANVAS_BORDER RGB(33, 24, 44)

typedef enum {
    DIALOG_MODE_NONE,
    DIALOG_MODE_SAVE,
    DIALOG_MODE_LOAD
} WAHDialogMode;

#define WAH_HISTORY_MAX 8

typedef struct {
    int x, y;
    int size;
    uint32 color;
    char str[WAH_TEXT_LEN];
} WAHText;

typedef struct {
    int x, y, w, h;
    int prev_img_w, prev_img_h;
    uint32* pixels;
    WAHText* texts;
    int text_count;
} WAHHistoryEntry;

typedef struct {
    uint32* canvas_pixels;
    int canvas_width, canvas_height;
    int img_w, img_h;
    int shadow_image_width, shadow_image_height;
    uint32 selected_color;
    int hue;
    int intensity;
    int brush_size;
    BOOL drawing;
    BOOL slider_dragging;
    BOOL triangle_dragging;
    BOOL indicator_dragging;
    BOOL wheel_dragging;
    int last_draw_x;
    int last_draw_y;
    int indicator_x;
    WAHBrushType brush_type;
    BOOL fill_mode;
    BOOL erase;
    BOOL mouse_held;
    int mouse_x;
    int mouse_y;
    BOOL pick_done;

    uint32* shadow_px;
    WAHHistoryEntry history[WAH_HISTORY_MAX];
    int history_count;
    int history_cursor;
    BOOL canvas_touched;

    WAHText texts[WAH_TEXT_MAX];
    int text_count;
    WAHText shadow_texts[WAH_TEXT_MAX];
    int shadow_text_count;
    int text_sel;
    BOOL text_mode;
    BOOL text_dragging;
    int text_drag_dx, text_drag_dy;
    int origin_x, origin_y;
    BOOL panel_hidden;
    int panel_restore_width;

    char current_filename[WAH_PATH_LEN];
    PON_Comp* root_comp;
    PON_Comp* sidebar;
    PON_Comp* canvas_frame;
    PON_Comp* canvas;
    PON_Comp* btn_undo;
    PON_Comp* btn_redo;
    PON_Comp* btn_save;
    PON_Comp* btn_load;
    PON_Comp* dialog_comp;
    PON_Comp* dialog_comp_to_free;
    BOOL dirty;

    WAHDialogMode dialog_mode;
    char dialog_input_buffer[WAH_PATH_LEN];
    int dialog_input_pos;
    BOOL copyto_wllp;
} WAHtercolourData;

static WAHtercolourData* app_data_global;
static uint32 scale_intensity(uint32 color, int intensity);

static void on_dialog_cancel(PON_Comp* comp, int rx, int ry);
static void on_save_confirm(PON_Comp* comp, int rx, int ry);
static void on_load_confirm(PON_Comp* comp, int rx, int ry);
static void on_save_click(PON_Comp* comp, int rx, int ry);
static void on_load_click(PON_Comp* comp, int rx, int ry);
static void on_clear_click(PON_Comp* comp, int rx, int ry);
static void clear_btn_draw_cb(PON_Comp* comp, int ax, int ay);
static void wahtercolour_dialog_draw_cb(PON_Comp* comp, int ax, int ay);
static void inp_submit(PON_Comp* comp, int rx, int ry);
static void wllp_toggle_draw(PON_Comp* comp, int ax, int ay);
static void on_wllp_toggle(PON_Comp* comp, int rx, int ry);
static void fill_toggle_draw_cb(PON_Comp* comp, int ax, int ay);
static void on_fill_toggle(PON_Comp* comp, int rx, int ry);
static void eraser_toggle_draw_cb(PON_Comp* comp, int ax, int ay);
static void on_eraser_toggle(PON_Comp* comp, int rx, int ry);

static void update_selected_color(WAHtercolourData* app_data);
static void text_done(WAHtercolourData* app_data);
static void text_toggle_draw_cb(PON_Comp* comp, int ax, int ay);
static void on_text_toggle(PON_Comp* comp, int rx, int ry);

static uint32 hue_to_rgb(int hue) {
    hue %= 360;
    if (hue < 0) hue += 360;

    int region = hue / 60;
    int remainder = (hue % 60) * 255 / 60;
    int r = 0, g = 0, b = 0;

    switch (region) {
        case 0: r = 255; g = remainder; b = 0; break;
        case 1: r = 255 - remainder; g = 255; b = 0; break;
        case 2: r = 0; g = 255; b = remainder; break;
        case 3: r = 0; g = 255 - remainder; b = 255; break;
        case 4: r = remainder; g = 0; b = 255; break;
        case 5: default: r = 255; g = 0; b = 255 - remainder; break;
    }

    return RGB(r, g, b);
}

static void fill_circle(int center_x, int center_y, int radius, uint32 color) {
    if (radius <= 0) return;

    int radius_sq = radius * radius;
    for (int dy = -radius; dy <= radius; dy++) {
        int row = center_y + dy;
        int dx_limit = (int)sqrt((float)(radius_sq - dy * dy));
        for (int dx = -dx_limit; dx <= dx_limit; dx++) {
            pixel(center_x + dx, row, color);
        }
    }
}

static inline void neu_border(int x, int y, int w, int h, uint32 tl_color, uint32 br_color) {
    rect(x + 3, y + 3, w - 4, 1, tl_color);
    rect(x + 3, y + 4, w - 4, 1, tl_color);

    rect(x + 3, y + 3, 1, h - 4, tl_color);
    rect(x + 4, y + 3, 1, h - 4, tl_color);

    rect(x + 3, y + h - 2, w - 4, 1, br_color);
    rect(x + 3, y + h - 1, w - 4, 1, br_color);

    rect(x + w - 2, y + 3, 1, h - 4, br_color);
    rect(x + w - 1, y + 3, 1, h - 4, br_color);
}

static void neu_raised(int x, int y, int w, int h) {
    rect(x + 2, y + h, w, 2, COLOR_WAH_NEU_DARK);
    rect(x + w, y + 2, 2, h, COLOR_WAH_NEU_DARK);

    rect(x, y, w, 2, COLOR_WAH_NEU_LIGHT);
    rect(x, y, 2, h, COLOR_WAH_NEU_LIGHT);

    rect(x + 2, y + 2, w - 2, h - 2, COLOR_WAH_PANEL);

    neu_border(x, y, w, h, COLOR_WAH_BORDER_LIGHT, COLOR_WAH_BORDER_DARK);
}

static void neu_inset(int x, int y, int w, int h, uint32 fill) {
    rect(x, y, w, 2, COLOR_WAH_NEU_IN_DARK);
    rect(x, y, 2, h, COLOR_WAH_NEU_IN_DARK);

    rect(x + 2, y + h, w, 2, COLOR_WAH_NEU_IN_LIGHT);
    rect(x + w, y + 2, 2, h, COLOR_WAH_NEU_IN_LIGHT);

    rect(x + 2, y + 2, w - 2, h - 2, fill);

    neu_border(x, y, w, h, COLOR_WAH_BORDER_DARK, COLOR_WAH_BORDER_LIGHT);
}

static BOOL texts_equal(const WAHText* a, int na, const WAHText* b, int nb) {
    if (na != nb) return FALSE;
    for (int i = 0; i < na; i++) {
        if (a[i].x != b[i].x || a[i].y != b[i].y || a[i].size != b[i].size || a[i].color != b[i].color) return FALSE;
        if (strcmp(a[i].str, b[i].str) != 0) return FALSE;
    }
    return TRUE;
}

static void history_entry_free(WAHHistoryEntry* e) {
    if (e->pixels) kfree(e->pixels);
    if (e->texts) kfree(e->texts);
    e->pixels = NULL;
    e->texts = NULL;
}

static void history_drop_all(WAHtercolourData* app_data) {
    for (int i = 0; i < app_data->history_count; i++) history_entry_free(&app_data->history[i]);
    app_data->history_count = app_data->history_cursor = 0;
}

static void history_free(WAHtercolourData* app_data) {
    history_drop_all(app_data);
    if (app_data->shadow_px) kfree(app_data->shadow_px);
    app_data->shadow_px = NULL;
}

static void history_init(WAHtercolourData* app_data) {
    app_data->history_count = app_data->history_cursor = 0;
    app_data->canvas_touched = FALSE;
    app_data->shadow_px = (uint32*)kmalloc(app_data->canvas_width * app_data->canvas_height * sizeof(uint32));
    if (!app_data->shadow_px) return;
    for (int i = 0; i < app_data->canvas_width * app_data->canvas_height; i++)
        app_data->shadow_px[i] = app_data->canvas_pixels[i];
    app_data->shadow_image_width = app_data->img_w;
    app_data->shadow_image_height = app_data->img_h;
}

static void history_commit(WAHtercolourData* app_data) {
    app_data->canvas_touched = FALSE;
    uint32* cv = app_data->canvas_pixels;
    uint32* sh = app_data->shadow_px;
    if (!cv || !sh) return;

    int minx = app_data->canvas_width, miny = app_data->canvas_height, maxx = -1, maxy = -1;
    for (int y = 0; y < app_data->canvas_height; y++) {
        int row = y * app_data->canvas_width;
        for (int x = 0; x < app_data->canvas_width; x++) {
            if (cv[row + x] == sh[row + x]) continue;
            if (x < minx) minx = x;
            if (x > maxx) maxx = x;
            if (y < miny) miny = y;
            maxy = y;
        }
    }
    BOOL px_changed = (maxx >= 0);
    BOOL tx_changed = !texts_equal(app_data->texts, app_data->text_count, app_data->shadow_texts, app_data->shadow_text_count);
    BOOL dimensions_changed = app_data->img_w != app_data->shadow_image_width ||
                              app_data->img_h != app_data->shadow_image_height;
    if (!px_changed && !tx_changed && !dimensions_changed) return;

    for (int i = app_data->history_cursor; i < app_data->history_count; i++) history_entry_free(&app_data->history[i]);
    app_data->history_count = app_data->history_cursor;

    BOOL failed = FALSE;
    int w = 0, h = 0;
    uint32* saved = NULL;
    if (px_changed) {
        w = maxx - minx + 1; h = maxy - miny + 1;
        saved = (uint32*)kmalloc(w * h * sizeof(uint32));
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                int idx = (miny + y) * app_data->canvas_width + minx + x;
                if (saved) saved[y * w + x] = sh[idx];
                sh[idx] = cv[idx];
            }
        }
        if (!saved) failed = TRUE;
    }

    int old_tx_count = app_data->shadow_text_count;
    WAHText* saved_tx = NULL;
    if (tx_changed) {
        saved_tx = (WAHText*)kmalloc(WAH_TEXT_MAX * sizeof(WAHText));
        for (int i = 0; i < WAH_TEXT_MAX; i++) {
            if (saved_tx) saved_tx[i] = app_data->shadow_texts[i];
            app_data->shadow_texts[i] = app_data->texts[i];
        }
        app_data->shadow_text_count = app_data->text_count;
        app_data->dirty = TRUE;
        if (!saved_tx) failed = TRUE;
    }

    if (failed) {
        if (saved) kfree(saved);
        if (saved_tx) kfree(saved_tx);
        history_drop_all(app_data);
        app_data->shadow_image_width = app_data->img_w;
        app_data->shadow_image_height = app_data->img_h;
        return;
    }

    if (app_data->history_count == WAH_HISTORY_MAX) {
        history_entry_free(&app_data->history[0]);
        for (int i = 0; i < WAH_HISTORY_MAX - 1; i++) app_data->history[i] = app_data->history[i + 1];
        app_data->history_count--;
    }
    WAHHistoryEntry* e = &app_data->history[app_data->history_count++];
    e->x = px_changed ? minx : 0; e->y = px_changed ? miny : 0; e->w = w; e->h = h;
    e->prev_img_w = app_data->shadow_image_width;
    e->prev_img_h = app_data->shadow_image_height;
    e->pixels = saved;
    e->texts = saved_tx;
    e->text_count = old_tx_count;
    app_data->shadow_image_width = app_data->img_w;
    app_data->shadow_image_height = app_data->img_h;
    app_data->history_cursor = app_data->history_count;
}

static void hist_swap(WAHtercolourData* app_data, WAHHistoryEntry* e) {
    if (e->pixels) {
        for (int y = 0; y < e->h; y++) {
            for (int x = 0; x < e->w; x++) {
                int idx = (e->y + y) * app_data->canvas_width + e->x + x;
                uint32 t = app_data->canvas_pixels[idx];
                app_data->canvas_pixels[idx] = e->pixels[y * e->w + x];
                e->pixels[y * e->w + x] = t;
                app_data->shadow_px[idx] = app_data->canvas_pixels[idx];
            }
        }
    }
    if (e->texts) {
        for (int i = 0; i < WAH_TEXT_MAX; i++) {
            WAHText t = app_data->texts[i];
            app_data->texts[i] = e->texts[i];
            e->texts[i] = t;
            app_data->shadow_texts[i] = app_data->texts[i];
        }
        int tc = app_data->text_count;
        app_data->text_count = e->text_count;
        e->text_count = tc;
        app_data->shadow_text_count = app_data->text_count;
    }
    int img_w = app_data->img_w;
    int img_h = app_data->img_h;
    app_data->img_w = e->prev_img_w;
    app_data->img_h = e->prev_img_h;
    e->prev_img_w = img_w;
    e->prev_img_h = img_h;
    app_data->shadow_image_width = app_data->img_w;
    app_data->shadow_image_height = app_data->img_h;
    app_data->text_sel = -1;
    app_data->text_dragging = FALSE;
    app_data->dirty = TRUE;
}

static BOOL undoable(WAHtercolourData* app_data) { //definitely not US, neither YOU nor ME
    return app_data && app_data->shadow_px && app_data->history_cursor > 0;
}
static BOOL redoable(WAHtercolourData* app_data) {
    return app_data && app_data->shadow_px && app_data->history_cursor < app_data->history_count;
}

static void undo(WAHtercolourData* app_data) {
    if (!app_data || app_data->drawing || app_data->text_dragging) return;
    if (app_data->text_sel >= 0) text_done(app_data);
    if (!undoable(app_data)) return;
    hist_swap(app_data, &app_data->history[--app_data->history_cursor]);
}

static void redo(WAHtercolourData* app_data) {
    if (!app_data || app_data->drawing || app_data->text_dragging) return;
    if (app_data->text_sel >= 0) text_done(app_data);
    if (!redoable(app_data)) return;
    hist_swap(app_data, &app_data->history[app_data->history_cursor++]);
}

static void clear_canvas(WAHtercolourData* app_data) {
    if (!app_data || !app_data->canvas_pixels) return;

    for (int i = 0; i < app_data->canvas_width * app_data->canvas_height; i++) {
        app_data->canvas_pixels[i] = COLOR_WAH_CANVAS_BG;
    }
    app_data->text_count = 0;
    app_data->text_sel = -1;
    app_data->text_dragging = FALSE;
    app_data->dirty = TRUE;
}

static BOOL valid_canvas_cap(WAHtercolourData* app_data, int width, int height) {
    if (!app_data || width <= 0 || height <= 0 || width > 2048 || height > 2048) return FALSE;
    int new_width = width > app_data->canvas_width ? width : app_data->canvas_width;
    int new_height = height > app_data->canvas_height ? height : app_data->canvas_height;
    if (new_width == app_data->canvas_width && new_height == app_data->canvas_height) return TRUE;

    uint32 count = (uint32)new_width * new_height;
    uint32* new_canvas = (uint32*)kmalloc(count * sizeof(uint32));
    if (!new_canvas) return FALSE;
    memset(new_canvas, 0, count * sizeof(uint32));

    uint32* new_shadow = NULL;
    if (app_data->shadow_px) {
        new_shadow = (uint32*)kmalloc(count * sizeof(uint32));
        if (!new_shadow) {
            kfree(new_canvas);
            return FALSE;
        }
        memset(new_shadow, 0, count * sizeof(uint32));
    }

    for (int y = 0; y < app_data->canvas_height; y++) {
        memcpy(new_canvas + y * new_width,
               app_data->canvas_pixels + y * app_data->canvas_width,
               app_data->canvas_width * sizeof(uint32));
        if (new_shadow) {
            memcpy(new_shadow + y * new_width,
                   app_data->shadow_px + y * app_data->canvas_width,
                   app_data->canvas_width * sizeof(uint32));
        }
    }

    kfree(app_data->canvas_pixels);
    app_data->canvas_pixels = new_canvas;
    if (new_shadow) {
        kfree(app_data->shadow_px);
        app_data->shadow_px = new_shadow;
    }
    app_data->canvas_width = new_width;
    app_data->canvas_height = new_height;
    return TRUE;
}

static BOOL bmpcpy_canvas(WAHtercolourData* app_data, Bitmap* src) {
    if (!app_data || !src || !src->data ||
        (uint64)src->width * src->height > 262144 ||
        !valid_canvas_cap(app_data, src->width, src->height)) return FALSE;

    memset(app_data->canvas_pixels, 0, app_data->canvas_width * app_data->canvas_height * sizeof(uint32));
    for (int y = 0; y < src->height; y++) {
        memcpy(app_data->canvas_pixels + y * app_data->canvas_width,
               src->data + y * src->width, src->width * sizeof(uint32));
    }
    app_data->img_w = src->width;
    app_data->img_h = src->height;
    return TRUE;
}

static uint32 checkerboard(uint32 color, int x, int y) {
    uint32 alpha = (color >> 24) & 0xFF;
    if (alpha == 255) return color;

    uint32 background = (((x >> 3) + (y >> 3)) & 1) ? RGB(220, 220, 220) : RGB(245, 245, 245);
    if (alpha == 0) return background;

    uint32 inv_alpha = 255 - alpha;
    uint32 r = (((color >> 16) & 0xFF) * alpha + ((background >> 16) & 0xFF) * inv_alpha) / 255;
    uint32 g = (((color >> 8) & 0xFF) * alpha + ((background >> 8) & 0xFF) * inv_alpha) / 255;
    uint32 b = ((color & 0xFF) * alpha + (background & 0xFF) * inv_alpha) / 255;
    return RGB(r, g, b);
}

static void render_canvas_px(WAHtercolourData* app_data, int origin_x, int origin_y, int width, int height) {
    if (!app_data || !app_data->canvas_pixels) return;

    int canvas_x = origin_x + WAH_CANVAS_X;
    int canvas_y = origin_y + WAH_CANVAS_Y;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int idx = y * app_data->canvas_width + x;
            pixel(canvas_x + x, canvas_y + y, checkerboard(app_data->canvas_pixels[idx], x, y));
        }
    }
}

static uint32 scale_intensity(uint32 color, int intensity) {
    if (intensity < 0) intensity = 0;
    if (intensity > 100) intensity = 100;

    uint8 red = (color >> 16) & 0xFF;
    uint8 green = (color >> 8) & 0xFF;
    uint8 blue = color & 0xFF;

    red = (red * intensity) / 100;
    green = (green * intensity) / 100;
    blue = (blue * intensity) / 100;

    return RGBA(red, green, blue, 255);
}

static void intensity_tri(int origin_x, int origin_y, WAHtercolourData* app_data) {
    int wheel_x = origin_x + WAH_WHEEL_CX;
    int wheel_y = origin_y + WAH_WHEEL_CY;

    int preview_radius = 45;
    fill_circle(wheel_x, wheel_y, preview_radius, app_data->selected_color);
    circle(wheel_x, wheel_y, preview_radius + 1, COLOR_WAH_BORDER);

    int x1 = wheel_x - WAH_TRI_HALF_W;
    int y1 = wheel_y + WAH_TRI_BASE_Y;
    int x2 = wheel_x;
    int y2 = wheel_y + WAH_TRI_APEX_Y;
    int x3 = wheel_x + WAH_TRI_HALF_W;
    int y3 = wheel_y + WAH_TRI_BASE_Y;

    uint32 c1 = RGB(255, 255, 255);
    uint32 c2 = RGB(0, 0, 0);
    uint32 c3 = hue_to_rgb(app_data->hue);

    int min_y = y2;
    int max_y = y1;
    for (int y = min_y; y <= max_y; y++) {
        for (int x = x1; x <= x3; x++) {
            int den = (y2 - y3) * (x1 - x3) + (x3 - x2) * (y1 - y3);
            if (den == 0) continue;
            int u_num = (y2 - y3) * (x - x3) + (x3 - x2) * (y - y3);
            int v_num = (y3 - y1) * (x - x3) + (x1 - x3) * (y - y3);
            float u = (float)u_num / den;
            float v = (float)v_num / den;
            float w = 1.0f - u - v;
            if (u >= 0 && v >= 0 && w >= 0) {
                uint8 r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
                uint8 r2 = (c2 >> 16) & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = c2 & 0xFF;
                uint8 r3 = (c3 >> 16) & 0xFF, g3 = (c3 >> 8) & 0xFF, b3 = c3 & 0xFF;
                uint8 r = (uint8)(u * r1 + v * r2 + w * r3);
                uint8 g = (uint8)(u * g1 + v * g2 + w * g3);
                uint8 b = (uint8)(u * b1 + v * b2 + w * b3);
                uint32 color = RGBA(r, g, b, 255);
                pixel(x, y, color);
            }
        }
    }
    
    for (int i = 0; i <= WAH_TRI_HALF_W; i++) {
        int x_left = x1 + i;
        int y_left = y1 - ((y1 - y2) * i) / WAH_TRI_HALF_W;
        pixel(x_left, y_left, COLOR_WAH_BORDER);
        int x_right = x3 - i;
        int y_right = y3 - ((y3 - y2) * i) / WAH_TRI_HALF_W;
        pixel(x_right, y_right, COLOR_WAH_BORDER);
    }
    for (int x = x1; x <= x3; x++) {
        pixel(x, y1, COLOR_WAH_BORDER);
    }

    int top_y = wheel_y + WAH_TRI_APEX_Y;
    int bottom_y = wheel_y + WAH_TRI_BASE_Y;
    int indicator_y = top_y + ((app_data->intensity - WAH_MIN_INTENSITY) * (bottom_y - top_y)) /
                      (WAH_MAX_INTENSITY - WAH_MIN_INTENSITY);
    int indicator_x = wheel_x + app_data->indicator_x;
    int indicator_half = 8;
    for (int dy = -indicator_half; dy <= indicator_half; dy++) {
        for (int dx = -indicator_half; dx <= indicator_half; dx++) {
            int px = indicator_x + dx;
            int py = indicator_y + dy;
            int dist_sq = dx * dx + dy * dy;
            if (dist_sq <= indicator_half * indicator_half) {
                int inner = indicator_half - 3;
                if (!(dist_sq <= inner * inner)) pixel(px, py, COLOR_WAH_SLIDER_THUMB);
            }
        }
    }
}

static void col_wheel(int origin_x, int origin_y) {
    int wheel_x = origin_x + WAH_WHEEL_CX;
    int wheel_y = origin_y + WAH_WHEEL_CY;

    for (int step = 0; step < 1440; step++) {
        float angle = (float)step * 0.25f;
        uint32 color = hue_to_rgb(step / 4);
        float c = cos_deg(angle), s = sin_deg(angle);
        for (int r2 = WAH_WHEEL_INNER_RADIUS * 2; r2 <= WAH_WHEEL_OUTER_RADIUS * 2; r2++) {
            float radius = (float)r2 * 0.5f;
            float fx = c * radius, fy = s * radius;
            int x = wheel_x + (int)(fx + (fx < 0 ? -0.5f : 0.5f));
            int y = wheel_y + (int)(fy + (fy < 0 ? -0.5f : 0.5f));
            pixel(x, y, color);
        }
    }

    circle(wheel_x, wheel_y, WAH_WHEEL_OUTER_RADIUS + 1, COLOR_WAH_BORDER);
    circle(wheel_x, wheel_y, WAH_WHEEL_INNER_RADIUS - 1, COLOR_WAH_BORDER);
}

static void wheel_thumb(int origin_x, int origin_y, WAHtercolourData* app_data) {
    int wheel_x = origin_x + WAH_WHEEL_CX;
    int wheel_y = origin_y + WAH_WHEEL_CY;

    int thumb_radius = (WAH_WHEEL_INNER_RADIUS + WAH_WHEEL_OUTER_RADIUS + 1) / 2;
    int tx = wheel_x + (int)(cos_deg((float)app_data->hue) * (float)thumb_radius);
    int ty = wheel_y + (int)(sin_deg((float)app_data->hue) * (float)thumb_radius);

    int inner = 4; int outer = 6;
    for (int dy = -outer; dy <= outer; dy++) {
        for (int dx = -outer; dx <= outer; dx++) {
            int d = dx * dx + dy * dy;
            if (d <= outer * outer && d >= inner * inner) pixel(tx + dx, ty + dy, COLOR_WAH_NEU_LIGHT);
        }
    }
    for (int dy = -outer-1; dy <= outer+1; dy++) {
        for (int dx = -outer-1; dx <= outer+1; dx++) {
            int d = dx * dx + dy * dy;
            int rim = outer+1;
            if (d <= rim * rim && d >= outer * outer) pixel(tx + dx, ty + dy, COLOR_WAH_BORDER);
        }
    }
}

static BOOL is_within_visible(WAHtercolourData* a, int x, int y) {
    return a->canvas && x >= a->canvas->x && x < a->canvas->x + a->canvas->width &&
           y >= WAH_CANVAS_Y && y < WAH_CANVAS_Y + a->canvas->height;
}

#define WAH_PICK_SQ 16
#define WAH_PICK_W 40
#define WAH_PICK_H 22
#define WAH_PICK_OFFSET 14

static BOOL wah_ctrl_held() {
    return (kb_is_key_pressed(SCAN_CODE_KEY_LEFT_CTRL));
}

static BOOL is_within_wheel(int x, int y) {
    int dx = x - WAH_WHEEL_CX;
    int dy = y - WAH_WHEEL_CY;
    int distance_sq = dx * dx + dy * dy;
    int outer_sq = WAH_WHEEL_OUTER_RADIUS * WAH_WHEEL_OUTER_RADIUS;
    int inner_sq = WAH_WHEEL_INNER_RADIUS * WAH_WHEEL_INNER_RADIUS;
    return distance_sq <= outer_sq && distance_sq >= inner_sq;
}

static BOOL is_within_tri(int x, int y) {
    int tx = x - WAH_WHEEL_CX;
    int ty = y - WAH_WHEEL_CY;

    int ax = 0, ay = WAH_TRI_APEX_Y;
    int bx = -WAH_TRI_HALF_W, by = WAH_TRI_BASE_Y;
    int cx = WAH_TRI_HALF_W, cy = WAH_TRI_BASE_Y;

    int d1 = (bx - ax) * (ty - ay) - (by - ay) * (tx - ax);
    int d2 = (cx - bx) * (ty - by) - (cy - by) * (tx - bx);
    int d3 = (ax - cx) * (ty - cy) - (ay - cy) * (tx - cx);

    BOOL has_neg = (d1 < 0) || (d2 < 0) || (d3 < 0);
    BOOL has_pos = (d1 > 0) || (d2 > 0) || (d3 > 0);
    return !(has_neg && has_pos);
}

static BOOL is_within_indicator(int x, int y) {
    if (!app_data_global) return FALSE;
    int top_y = WAH_WHEEL_CY + WAH_TRI_APEX_Y;
    int bottom_y = WAH_WHEEL_CY + WAH_TRI_BASE_Y;
    int indicator_y = top_y + ((app_data_global->intensity - WAH_MIN_INTENSITY) * (bottom_y - top_y)) / (WAH_MAX_INTENSITY - WAH_MIN_INTENSITY);
    int indicator_x = WAH_WHEEL_CX + app_data_global->indicator_x;
    int dx = x - indicator_x;
    int dy = y - indicator_y;
    return (dx * dx + dy * dy <= 100);
}

static int get_tri_intensity(int y) {
    int top_y = WAH_WHEEL_CY + WAH_TRI_APEX_Y;
    int bottom_y = WAH_WHEEL_CY + WAH_TRI_BASE_Y;
    if (y <= top_y) return WAH_MIN_INTENSITY;
    if (y >= bottom_y) return WAH_MAX_INTENSITY;

    int relative = y - top_y;
    int total = bottom_y - top_y;
    return WAH_MIN_INTENSITY + (relative * (WAH_MAX_INTENSITY - WAH_MIN_INTENSITY)) / total;
}

static int get_tri_maxhalf_w(int y) {
    int top_y = WAH_WHEEL_CY + WAH_TRI_APEX_Y;
    int bottom_y = WAH_WHEEL_CY + WAH_TRI_BASE_Y;
    int ty = y - top_y;
    int total = bottom_y - top_y;
    if (ty <= 0) return 0;
    if (ty >= total) return WAH_TRI_HALF_W;
    return (ty * WAH_TRI_HALF_W) / total;
}

static void update_selected_color(WAHtercolourData* app_data) {
    int x1 = WAH_WHEEL_CX - WAH_TRI_HALF_W, y1 = WAH_WHEEL_CY + WAH_TRI_BASE_Y;
    int x2 = WAH_WHEEL_CX, y2 = WAH_WHEEL_CY + WAH_TRI_APEX_Y;
    int x3 = WAH_WHEEL_CX + WAH_TRI_HALF_W, y3 = WAH_WHEEL_CY + WAH_TRI_BASE_Y;

    int top_y = WAH_WHEEL_CY + WAH_TRI_APEX_Y;
    int bottom_y = WAH_WHEEL_CY + WAH_TRI_BASE_Y;
    int ind_y = top_y + ((app_data->intensity - WAH_MIN_INTENSITY) * (bottom_y - top_y)) / (WAH_MAX_INTENSITY - WAH_MIN_INTENSITY);
    int ind_x = WAH_WHEEL_CX + app_data->indicator_x;

    int den = (y2 - y3) * (x1 - x3) + (x3 - x2) * (y1 - y3);
    if (den == 0) return;
    float u = (float)((y2 - y3) * (ind_x - x3) + (x3 - x2) * (ind_y - y3)) / den;
    float v = (float)((y3 - y1) * (ind_x - x3) + (x1 - x3) * (ind_y - y3)) / den;
    float w = 1.0f - u - v;
    if (u < 0.0f) u = 0.0f;
    if (v < 0.0f) v = 0.0f;
    if (w < 0.0f) w = 0.0f;

    uint32 hue_color = hue_to_rgb(app_data->hue);
    uint8 hr = (hue_color >> 16) & 0xFF, hg = (hue_color >> 8) & 0xFF, hb = hue_color & 0xFF;

    uint8 r = (uint8)(u * 255 + v * 0 + w * hr);
    uint8 g = (uint8)(u * 255 + v * 0 + w * hg);
    uint8 b = (uint8)(u * 255 + v * 0 + w * hb);

    app_data->selected_color = RGBA(r, g, b, 255);
}

static void update_from_tri_pos(WAHtercolourData* app_data, int x, int y) {
    app_data->intensity = get_tri_intensity(y);
    int half_w = get_tri_maxhalf_w(y);
    int offset_x = x - WAH_WHEEL_CX;
    if (offset_x < -half_w) offset_x = -half_w;
    if (offset_x > half_w) offset_x = half_w;
    app_data->indicator_x = offset_x;
    update_selected_color(app_data);
}

static void set_color_from_wheel(WAHtercolourData* app_data, int x, int y) {
    int dx = x - WAH_WHEEL_CX;
    int dy = y - WAH_WHEEL_CY;
    float angle = atan2((float)dy, (float)dx);
    int hue = (int)((angle * 180.0f / 3.14159265f) + 360.0f) % 360;
    app_data->hue = hue;
    update_selected_color(app_data);
}

static void sampcol(WAHtercolourData* app_data, int x, int y) {
    uint32 c = app_data->canvas_pixels[(y - WAH_CANVAS_Y) * app_data->canvas_width + (x - app_data->canvas->x)];
    int r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
    int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    int d = mx - mn;

    if (d > 0) { //grey retain hue
        int h = (mx == r) ? 60 * (g - b) / d : (mx == g) ? 120 + 60 * (b - r) / d : 240 + 60 * (r - g) / d;
        app_data->hue = ((h % 360) + 360) % 360;
    }

    int num = WAH_TRI_HALF_W * (mx - 2 * mn);
    int tri_x = WAH_WHEEL_CX + (num + (num >= 0 ? 127 : -127)) / 255;
    int tri_y = WAH_WHEEL_CY + WAH_TRI_APEX_Y + ((WAH_TRI_BASE_Y - WAH_TRI_APEX_Y) * mx + 127) / 255;
    update_from_tri_pos(app_data, tri_x, tri_y);

    app_data->selected_color = RGBA(r, g, b, 255);
    app_data->pick_done = TRUE;
}

static inline int clamp_int(int value, int min, int max) {
    if (value < min) return min;
    if (value > max) return max;
    return value;
}

static int get_slider_val(int x, int min_value, int max_value) {
    int relative = x - WAH_SLIDER_X;
    relative = clamp_int(relative, 0, WAH_SLIDER_WIDTH - 1);
    return min_value + (relative * (max_value - min_value)) / (WAH_SLIDER_WIDTH - 1);
}

static int slider_thumb_x(int value, int min_value, int max_value) {
    int relative = (value - min_value) * (WAH_SLIDER_WIDTH - 1) / (max_value - min_value);
    return WAH_SLIDER_X + relative;
}

static int text_scale(int size) {
    return 1 + (size - WAH_MIN_BRUSH_SIZE) * (WAH_TEXT_MAX_SCALE - 1) / (WAH_MAX_BRUSH_SIZE - WAH_MIN_BRUSH_SIZE);
}

static int text_w(const WAHText* t) {
    int n = (int)strlen(t->str);
    if (n < 1) n = 1;
    return n * WAH_GLYPH_W * text_scale(t->size);
}

static int text_h(const WAHText* t) { return WAH_GLYPH_H * text_scale(t->size); }

static int get_size_val(WAHtercolourData* a) {
    return (a->text_sel >= 0) ? a->texts[a->text_sel].size : a->brush_size;
}

static void set_size_val(WAHtercolourData* a, int v) {
    if (a->text_sel >= 0) {
        if (a->texts[a->text_sel].size != v) { a->texts[a->text_sel].size = v; a->canvas_touched = TRUE; }
    } else {
        a->brush_size = v;
    }
}

static int text_hit(WAHtercolourData* a, int x, int y) {
    int lx = x - a->canvas->x, ly = y - WAH_CANVAS_Y;
    for (int i = a->text_count - 1; i >= 0; i--) {
        const WAHText* t = &a->texts[i];
        if (lx >= t->x - WAH_TEXT_PAD && lx < t->x + text_w(t) + WAH_TEXT_PAD &&
            ly >= t->y - WAH_TEXT_PAD && ly < t->y + text_h(t) + WAH_TEXT_PAD) return i;
    }
    return -1;
}

static void text_remove(WAHtercolourData* a, int idx) {
    for (int i = idx; i < a->text_count - 1; i++) a->texts[i] = a->texts[i + 1];
    a->text_count--;
}

static void text_done(WAHtercolourData* a) {
    if (!a) return;
    a->text_dragging = FALSE;
    if (a->text_sel >= 0) {
        if (a->texts[a->text_sel].str[0] == '\0') text_remove(a, a->text_sel);
        a->text_sel = -1;
    }
    history_commit(a);
}

static void text_apply_color(WAHtercolourData* a) {
    if (a->text_sel < 0) return;
    a->texts[a->text_sel].color = a->selected_color;
    a->canvas_touched = TRUE;
}

static BOOL text_mouse_down(WAHtercolourData* a, int x, int y) {
    int hit = text_hit(a, x, y);
    if (hit != a->text_sel) {
        text_done(a);
        hit = text_hit(a, x, y);
    }
    if (hit >= 0) {
        a->text_sel = hit;
        a->text_dragging = TRUE;
        a->text_drag_dx = x - a->canvas->x - a->texts[hit].x;
        a->text_drag_dy = y - WAH_CANVAS_Y - a->texts[hit].y;
        return TRUE;
    }
    if (a->text_mode) {
        if (a->text_count < WAH_TEXT_MAX) {
            WAHText* t = &a->texts[a->text_count];
            t->x = x - a->canvas->x;
            t->y = y - WAH_CANVAS_Y;
            t->size = a->brush_size;
            t->color = a->selected_color;
            t->str[0] = '\0';
            a->text_sel = a->text_count++;
        }
        return TRUE;
    }
    return FALSE;
}

static void text_drag_to(WAHtercolourData* a, int x, int y) {
    if (!a->text_dragging || a->text_sel < 0) return;
    WAHText* t = &a->texts[a->text_sel];
    int nx = clamp_int(x - a->canvas->x - a->text_drag_dx, 8 - text_w(t), WAH_CANVAS_WIDTH - 8);
    int ny = clamp_int(y - WAH_CANVAS_Y - a->text_drag_dy, 8 - text_h(t), WAH_CANVAS_HEIGHT - 8);
    if (nx == t->x && ny == t->y) return;
    t->x = nx; t->y = ny;
    a->canvas_touched = TRUE;
}

static void text_outline(int ax, int ay, const WAHText* t, uint32 c) {
    int x = ax + t->x - WAH_TEXT_PAD, y = ay + t->y - WAH_TEXT_PAD;
    int w = text_w(t) + 2 * WAH_TEXT_PAD, h = text_h(t) + 2 * WAH_TEXT_PAD;
    rect(x, y, w, 1, c);
    rect(x, y + h - 1, w, 1, c);
    rect(x, y, 1, h, c);
    rect(x + w - 1, y, 1, h, c);
}

static void draw_texts(WAHtercolourData* a, int ax, int ay) {
    static unsigned blink = 0;
    blink++;

    set_clip(ax, ay, WAH_CANVAS_WIDTH, WAH_CANVAS_HEIGHT);
    for (int i = 0; i < a->text_count; i++) {
        const WAHText* t = &a->texts[i];
        if (t->str[0]) text_ex(t->str, ax + t->x, ay + t->y, t->color, WAH_TEXT_FONT, FALSE, text_scale(t->size));
    }

    int hover = -1;
    if (!a->dialog_comp && !a->drawing && !a->text_dragging && !wah_ctrl_held() && is_within_visible(a, a->mouse_x, a->mouse_y))
        hover = text_hit(a, a->mouse_x, a->mouse_y);
    if (hover >= 0 && hover != a->text_sel) text_outline(ax, ay, &a->texts[hover], COLOR_WAH_ACCENT);

    if (a->text_sel >= 0) {
        const WAHText* t = &a->texts[a->text_sel];
        text_outline(ax, ay, t, COLOR_WAH_BORDER_LIGHT);

        is_dirty(TRUE);
        if (((blink >> 5) & 1u) == 0) {
            int len = (int)strlen(t->str);
            rect(ax + t->x + len * WAH_GLYPH_W * text_scale(t->size), ay + t->y, 2, text_h(t), COLOR_WAH_CANVAS_BORDER);
        }
    }
    reset_clip();
}

static uint32* wah_flatten(WAHtercolourData* a, int* out_w, int* out_h) {
    int width = a->img_w;
    int height = a->img_h;
    BOOL any_text = FALSE;
    for (int i = 0; i < a->text_count; i++) {
        const WAHText* t = &a->texts[i];
        if (!t->str[0] || ((t->color >> 24) & 0xFF) == 0) continue;
        any_text = TRUE;
        int right = t->x + text_w(t);
        int bottom = t->y + text_h(t);
        if (right > width) width = right;
        if (bottom > height) height = bottom;
    }
    if (width > a->canvas_width) width = a->canvas_width;
    if (height > a->canvas_height) height = a->canvas_height;

    uint32* out = (uint32*)kmalloc(width * height * sizeof(uint32));
    if (!out) return NULL;
    for (int y = 0; y < height; y++) {
        memcpy(out + y * width, a->canvas_pixels + y * a->canvas_width, width * sizeof(uint32));
    }

    const FontInfo* font = any_text ? get_font_info(WAH_TEXT_FONT) : NULL;
    if (any_text && !font) {
        kfree(out);
        return NULL;
    }
    for (int i = 0; font && i < a->text_count; i++) {
        const WAHText* t = &a->texts[i];
        int scale = text_scale(t->size);
        uint8 alpha = (t->color >> 24) & 0xff;
        if (!alpha) continue;
        for (int c = 0; t->str[c]; c++) {
            unsigned char code = (unsigned char)t->str[c];
            if (code < 32 || code > 126) code = 32;
            int gx = t->x + c * (font->width + 1) * scale;
            for (int row = 0; row < font->height; row++) {
                unsigned int bits = font->get_char(code, row);
                for (int col = 0; col < font->width; col++) {
                    if (!(bits & (1u << (font->width - 1 - col)))) continue;
                    for (int dy = 0; dy < scale; dy++) {
                        int y = t->y + row * scale + dy;
                        if (y < 0 || y >= height) continue;
                        for (int dx = 0; dx < scale; dx++) {
                            int x = gx + col * scale + dx;
                            if (x < 0 || x >= width) continue;
                            int idx = y * width + x;
                            out[idx] = alpha == 255 ? t->color : blend_pixel(t->color, out[idx]);
                        }
                    }
                }
            }
        }
    }
    *out_w = width;
    *out_h = height;
    return out;
}

static void load_canvas(WAHtercolourData* app_data) {
    if (!app_data || !app_data->canvas_pixels || app_data->dialog_input_pos == 0) return;
    char norm[WAH_PATH_LEN];
    strcpy(norm, app_data->dialog_input_buffer);
    for (int i = 0; norm[i]; i++) {
        if (norm[i] >= 'a' && norm[i] <= 'z') norm[i] -= 32;
    }

    const char* ext = strrchr(norm, '.');
    const char* slash = strrchr(norm, '/');
    if (ext && slash && ext < slash) ext = NULL;
    BOOL meticulous = (ext != NULL);
    if (!ext) { strcat(norm, ".WAH"); ext = ".WAH"; }
    char path[WAH_PATH_LEN + 20] = "/";
    strcat(path, norm);
    Bitmap* loaded = NULL;
    if (!meticulous) {
        loaded = load_wah(path);
        if (!loaded) {
            char bmp_path[WAH_PATH_LEN + 20] = "/";
            strncat(bmp_path, norm, strlen(norm) - 4);
            strcat(bmp_path, ".BMP");
            loaded = load_bmp(bmp_path);
        }
    } else if (strcmp(ext, ".WAH") == 0 || strcmp(ext, ".RAW") == 0) loaded = load_wah(path);
    else if (strcmp(ext, ".BMP") == 0) loaded = load_bmp(path);
    else if (strcmp(ext, ".PNG") == 0) loaded = load_png(path);

    if (loaded) {
        if (bmpcpy_canvas(app_data, loaded)) {
            app_data->text_count = 0;
            app_data->text_sel = -1;
            app_data->text_dragging = FALSE;
            history_commit(app_data);
            strcpy(app_data->current_filename, norm);
            app_data->dirty = FALSE;
        } else {
            notif_handler("WAHtercolour", "image is too large to fit in the canvas!!");
        }
        free_bmp(loaded);
    }
}

static void save_canvas(WAHtercolourData* app_data) {
    if (!app_data || !app_data->canvas_pixels || app_data->dialog_input_pos == 0) return;
    char norm[WAH_PATH_LEN];
    strcpy(norm, app_data->dialog_input_buffer);
    for (int i = 0; norm[i]; i++) if (norm[i] >= 'a' && norm[i] <= 'z') norm[i] -= 32;

    const char* ext = strrchr(norm, '.');
    const char* slash = strrchr(norm, '/');
    if (ext && slash && ext < slash) ext = NULL;
    if (app_data->copyto_wllp) {
        if (!ext) strcat(norm, ".WAH");
        else strcpy((char*)ext, ".WAH");
        ext = strrchr(norm, '.');
    } else {
        if (!ext) { strcat(norm, ".WAH"); ext = ".WAH"; }
        else if (strcmp(ext, ".RAW") == 0) { strcpy((char*)ext, ".WAH"); ext = ".WAH"; }
    }
    
    char path[WAH_PATH_LEN + 20] = "/";
    if (app_data->copyto_wllp) strcpy(path, "/SYSTEM/wllp/");
    strcat(path, norm);
    int flat_width, flat_height;
    uint32* flat = wah_flatten(app_data, &flat_width, &flat_height);
    if (!flat) {
        notif_handler("WAHtercolour", "Could not prepare image for saving.");
        return;
    }
    if (strcmp(ext, ".BMP") != 0 &&
        ((uint64)flat_width * flat_height > 262144 || flat_width > 2048 || flat_height > 2048)) {
        kfree(flat);
        notif_handler("WAHtercolour", "Image exceeds WAH dimension/pixel limit.");
        return;
    }
    FAT_dirent* existing = fat_find_file(path);
    if (!existing) fat_create_file(path); else kfree(existing);

    Bitmap bmp; bmp.width = flat_width; bmp.height = flat_height; bmp.data = flat;
    int saved = (strcmp(ext, ".BMP") == 0) ? save_bmp(path, &bmp) : save_wah(path, &bmp);
    kfree(flat);
    if (saved == 0) {
        if (app_data->copyto_wllp) {
            strcpy(app_data->current_filename, "SYSTEM/wllp/");
            strcat(app_data->current_filename, norm);
        } else {
            strcpy(app_data->current_filename, norm);
        }
        app_data->copyto_wllp = FALSE;
        app_data->dirty = FALSE;
    }
}

static void wllp_toggle_draw(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* a = (WAHtercolourData*)comp->appdata;
    rect(ax, ay + 2, 14, 14, COLOR_WAH_CANVAS_BORDER);
    rect(ax + 2, ay + 4, 10, 10, a && a->copyto_wllp ? COLOR_WAH_SLIDER_THUMB : COLOR_WAH_CANVAS_BG);
    text("keep as wallpaper", ax + 20, ay, COLOR_WAH_TEXT_DIM, FONT_KALNIA, FALSE);
}

static void on_wllp_toggle(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* a = (WAHtercolourData*)comp->appdata;
    if (a) { a->copyto_wllp = !a->copyto_wllp; is_dirty(TRUE); }
}

static void fill_toggle_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    BOOL active = app_data && app_data->fill_mode;

    if (active) neu_inset(ax, ay, comp->width, comp->height, COLOR_WAH_SLIDER_BG);
    else neu_raised(ax, ay, comp->width, comp->height);

    uint32 text_col = active ? COLOR_WAH_ACCENT : COLOR_WAH_TEXT_DIM;
    text("FILL", ax + 10, ay + comp->height / 2 - 8, text_col, FONT_KALNIA, TRUE);
}

static void on_fill_toggle(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    if (app_data) { app_data->fill_mode = !app_data->fill_mode; if (app_data->fill_mode) { app_data->erase = FALSE; app_data->text_mode = FALSE; } }
}

static void erase_ic(int cx, int cy, uint32 col, uint32 gap) {
    for (int r = 0; r < 9; r++) {
        int shift = (8 - r) / 2;
        int x0 = cx - 7 + shift;
        rect(x0, cy - 5 + r, 14, 1, col);
        rect(x0 + 5, cy - 5 + r, 1, 1, gap);
    }
    rect(cx - 9, cy + 5, 19, 1, col);
}

static void eraser_toggle_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    BOOL active = app_data && app_data->erase;

    if (active) neu_inset(ax, ay, comp->width, comp->height, COLOR_WAH_SLIDER_BG);
    else neu_raised(ax, ay, comp->width, comp->height);

    uint32 col = active ? COLOR_WAH_ACCENT : COLOR_WAH_TEXT_DIM;
    erase_ic(ax + comp->width / 2 - 1, ay + comp->height / 2, col, active ? COLOR_WAH_SLIDER_BG : COLOR_WAH_PANEL);
}

static void on_eraser_toggle(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    if (app_data) { app_data->erase = !app_data->erase; if (app_data->erase) { app_data->fill_mode = FALSE; app_data->text_mode = FALSE; } }
}

static void text_toggle_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    BOOL active = app_data && app_data->text_mode;

    if (active) neu_inset(ax, ay, comp->width, comp->height, COLOR_WAH_SLIDER_BG);
    else neu_raised(ax, ay, comp->width, comp->height);

    uint32 col = active ? COLOR_WAH_ACCENT : COLOR_WAH_TEXT_DIM;
    text("T", ax + comp->width / 2 - 2, ay + comp->height / 2 - 8, col, FONT_KALNIA, TRUE);
}

static void on_text_toggle(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    if (!app_data) return;
    app_data->text_mode = !app_data->text_mode;
    if (app_data->text_mode) { app_data->fill_mode = FALSE; app_data->erase = FALSE; }
    else text_done(app_data);
}

static void action_btn_draw(PON_Comp* comp, int ax, int ay, const char* label, int text_x, BOOL enabled) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    BOOL active = enabled && comp->focused && app_data && app_data->mouse_held;
    if (active) neu_inset(ax, ay, comp->width, comp->height, COLOR_WAH_SLIDER_BG);
    else neu_raised(ax, ay, comp->width, comp->height);
    uint32 col = !enabled ? COLOR_WAH_NEU_LIGHT : active ? COLOR_WAH_ACCENT : COLOR_WAH_TEXT_DIM;
    text((char*)label, ax + text_x - (enabled ? 2 : 0), ay + comp->height / 2 - 8, col, FONT_KALNIA, enabled);
}

static void clear_btn_draw_cb(PON_Comp* comp, int ax, int ay) { action_btn_draw(comp, ax, ay, "CLEAR", 12, TRUE); }
static void undo_btn_draw_cb(PON_Comp* comp, int ax, int ay) { action_btn_draw(comp, ax, ay, "UNDO", 12, undoable((WAHtercolourData*)comp->appdata)); }
static void redo_btn_draw_cb(PON_Comp* comp, int ax, int ay) { action_btn_draw(comp, ax, ay, "REDO", 12, redoable((WAHtercolourData*)comp->appdata)); }

static void on_undo_click(PON_Comp* comp, int rx, int ry) { (void)rx; (void)ry; undo((WAHtercolourData*)comp->appdata); comp->focused = FALSE; }
static void on_redo_click(PON_Comp* comp, int rx, int ry) { (void)rx; (void)ry; redo((WAHtercolourData*)comp->appdata); comp->focused = FALSE; }

static void render_dialog(WAHtercolourData* app_data, char state) {
    if (!app_data || app_data->dialog_comp) return;
    text_done(app_data);

    char* title_text = (state == 'S') ? "SAVE IMAGE" : "OPEN IMAGE";
    int dh = (state == 'S') ? WAH_DIALOG_SAVE_HEIGHT : WAH_DIALOG_HEIGHT;
    PON_Comp* d = DIALOG(WAH_DIALOG_WIDTH, dh, title_text);
    d->draw = wahtercolour_dialog_draw_cb;
    d->x = (app_data->root_comp->width - WAH_DIALOG_WIDTH) / 2;
    d->y = (app_data->root_comp->height - dh) / 2;
    d->appdata = app_data;
    app_data->dialog_mode = (state == 'S') ? DIALOG_MODE_SAVE : DIALOG_MODE_LOAD;
    app_data->copyto_wllp = FALSE;

    PON_Comp* header = PANEL(0, 0, WAH_DIALOG_WIDTH, 36, COLOR_WAH_DIALOG_ACCENT2);
    PON_child(d, header);

    PON_Comp* title = TEXT(20, 10, title_text, COLOR_WAH_TEXT);
    PON_child(d, title);

    PON_Comp* back = PANEL(0, 36, WAH_DIALOG_WIDTH, dh - 36, COLOR_WAH_DIALOG_ACCENT1);
    PON_child(d, back);

    PON_Comp* lbl = TEXT(20, 48, "filename:", COLOR_WAH_TEXT_DIM);
    PON_child(d, lbl);

    PON_Comp* in = TEXTFIELD(20, 78, WAH_DIALOG_WIDTH - 40, 26, WAH_PATH_LEN - 20);
    in->on_submit = inp_submit;
    if (app_data->current_filename[0]) {
        PON_TextField_d* id = (PON_TextField_d*)in->data;
        strncpy(id->buffer, app_data->current_filename, WAH_PATH_LEN - 20);
        id->buffer[WAH_PATH_LEN - 20] = '\0';
        id->cursor_pos = strlen(id->buffer);
    }
    in->focused = TRUE;
    PON_child(d, in);

    PON_Comp* wt = (state == 'S') ? PON_summon(COMP_BUTTON, 20, 114, 200, 18) : NULL;
    if (wt) { wt->appdata = app_data; wt->draw = wllp_toggle_draw; wt->on_click = on_wllp_toggle; PON_child(d, wt); }

    PON_Comp* btn_c = BUTTON(20, dh - 38, 80, 26, "cancel", on_dialog_cancel);
    btn_c->appdata = app_data;
    PON_child(d, btn_c);

    char* confirm_text = (state == 'S') ? "SAVE" : "OPEN";
    PON_Comp* btn_s = BUTTON(WAH_DIALOG_WIDTH - 100, dh - 38, 80, 26, confirm_text, (state == 'S') ? on_save_confirm : on_load_confirm);
    btn_s->appdata = app_data;
    PON_child(d, btn_s);

    app_data->dialog_comp = d;
}

static void open_save_dialog(WAHtercolourData* app_data) { render_dialog(app_data, 'S'); }
static void open_load_dialog(WAHtercolourData* app_data) { render_dialog(app_data, 'O'); }

static void request_dialog_close(WAHtercolourData* app_data) {
    if (!app_data || !app_data->dialog_comp) return;
    if (app_data->dialog_comp_to_free) return;
    app_data->dialog_comp_to_free = app_data->dialog_comp;
    app_data->dialog_comp = NULL;
    app_data->dialog_mode = DIALOG_MODE_NONE;
}

static void whileproc_dialog_close(WAHtercolourData* app_data) {
    if (!app_data || !app_data->dialog_comp_to_free) return;
    PON_remove_child(app_data->root_comp, app_data->dialog_comp_to_free);
    PON_free(app_data->dialog_comp_to_free);
    app_data->dialog_comp_to_free = NULL;
}

static void wahtercolour_dialog_draw_cb(PON_Comp* comp, int ax, int ay) {
    PON_Dialog_d* data = (PON_Dialog_d*)comp->data;

    rect(ax + 3, ay + 3, comp->width, comp->height, RGB(8, 8, 10));
    rect(ax, ay, comp->width, comp->height, g_pon_theme.bg);
    rect(ax, ay, comp->width, 1, g_pon_theme.border);
    rect(ax, ay + comp->height - 1, comp->width, 1, g_pon_theme.border);
    rect(ax, ay, 1, comp->height, g_pon_theme.border);
    rect(ax + comp->width - 1, ay, 1, comp->height, g_pon_theme.border);

    rect(ax + 1, ay + 1, comp->width - 2, 35, COLOR_WAH_DIALOG_ACCENT2);
    rect(ax + 1, ay + 1, 4, 35, COLOR_WAH_DIALOG_ACCENT1);

    if (data && data->title) {
        text(data->title, ax + 15, ay + 12, g_pon_theme.text, FONT_KALNIA, FALSE);
    }
}

static void qsave_canvas(WAHtercolourData* app_data) {
    if (!app_data || !app_data->current_filename[0]) return;
    strcpy(app_data->dialog_input_buffer, app_data->current_filename);
    app_data->dialog_input_pos = strlen(app_data->current_filename);
    save_canvas(app_data);
}

static void draw_brush_icon(int cx, int cy, WAHBrushType type, uint32 color) {
    int r = 5;
    if (type == BRUSH_ROUND) {
        for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) if (dx*dx + dy*dy <= r*r) pixel(cx + dx, cy + dy, color);
    } else if (type == BRUSH_SQUARE) {
        rect(cx - r, cy - r, r*2+1, r*2+1, color);
    } else {
        int pts[][2] = {{0,-5},{4,-3},{-3,-2},{6,0},{-5,1},{2,3},{-1,5},{5,4},{-4,-5},{3,-1}};
        for (int i = 0; i < 10; i++) {
            int px = cx + pts[i][0], py = cy + pts[i][1];
            pixel(px, py, color); pixel(px+1, py, color); pixel(px, py+1, color);
        }
    }
}

static inline uint32 brush_color(WAHtercolourData* app_data) {
    return app_data->erase ? COLOR_WAH_CANVAS_BG : app_data->selected_color;
}

static void note_pixel_extent(WAHtercolourData* app_data, int x, int y) {
    if (x + 1 > app_data->img_w) app_data->img_w = x + 1;
    if (y + 1 > app_data->img_h) app_data->img_h = y + 1;
}

static void paint_pixel_at(WAHtercolourData* app_data, int px, int py) {
    if (px >= 0 && py >= 0 && px < WAH_CANVAS_WIDTH && py < WAH_CANVAS_HEIGHT) {
        app_data->canvas_pixels[py * app_data->canvas_width + px] = brush_color(app_data);
        note_pixel_extent(app_data, px, py);
    }
}

static void blend_pixel_at(WAHtercolourData* app_data, int px, int py, uint32 src_color, int alpha) {
    if (px < 0 || py < 0 || px >= WAH_CANVAS_WIDTH || py >= WAH_CANVAS_HEIGHT || alpha <= 0) return;
    if (alpha >= 255) {
        app_data->canvas_pixels[py * app_data->canvas_width + px] = src_color;
        note_pixel_extent(app_data, px, py);
        return;
    }
    uint32 dst = app_data->canvas_pixels[py * app_data->canvas_width + px];
    int sr = (src_color >> 16) & 0xFF, sg = (src_color >> 8) & 0xFF, sb = src_color & 0xFF;
    int dr = (dst >> 16) & 0xFF, dg = (dst >> 8) & 0xFF, db = dst & 0xFF;
    int inv = 255 - alpha;
    int or_ = (sr * alpha + dr * inv) >> 8, og = (sg * alpha + dg * inv) >> 8, ob = (sb * alpha + db * inv) >> 8;
    app_data->canvas_pixels[py * app_data->canvas_width + px] = RGBA(or_, og, ob, 255);
    note_pixel_extent(app_data, px, py);
}

static void flood_fill_at(WAHtercolourData* app_data, int start_x, int start_y) {
    if (!app_data || !app_data->canvas_pixels) return;
    if (start_x < 0 || start_y < 0 || start_x >= WAH_CANVAS_WIDTH || start_y >= WAH_CANVAS_HEIGHT) return;

    uint32 target_color = app_data->canvas_pixels[start_y * app_data->canvas_width + start_x];
    uint32 fill_color = app_data->selected_color;
    if (target_color == fill_color) return;

    int max_pixels = WAH_CANVAS_WIDTH * WAH_CANVAS_HEIGHT;
    int* stack_x = (int*)kmalloc(max_pixels * sizeof(int));
    int* stack_y = (int*)kmalloc(max_pixels * sizeof(int));
    if (!stack_x || !stack_y) {
        if (stack_x) kfree(stack_x);
        if (stack_y) kfree(stack_y);
        return;
    }

    int sp = 0;
    stack_x[sp] = start_x;
    stack_y[sp] = start_y;
    sp++;
    app_data->canvas_pixels[start_y * app_data->canvas_width + start_x] = fill_color;
    note_pixel_extent(app_data, start_x, start_y);

    while (sp > 0) {
        sp--;
        int cx = stack_x[sp];
        int cy = stack_y[sp];

        int nx[4] = { cx + 1, cx - 1, cx, cx };
        int ny[4] = { cy, cy, cy + 1, cy - 1 };

        for (int i = 0; i < 4; i++) {
            int px = nx[i], py = ny[i];
            if (px < 0 || py < 0 || px >= WAH_CANVAS_WIDTH || py >= WAH_CANVAS_HEIGHT) continue;
            int idx = py * app_data->canvas_width + px;
            if (app_data->canvas_pixels[idx] != target_color) continue;
            app_data->canvas_pixels[idx] = fill_color;
            note_pixel_extent(app_data, px, py);
            stack_x[sp] = px;
            stack_y[sp] = py;
            sp++;
        }
    }

    kfree(stack_x);
    kfree(stack_y);
    app_data->dirty = TRUE;
}

static void draw_brush_at(WAHtercolourData* app_data, int x, int y) {
    if (!app_data || !app_data->canvas_pixels) return;
    int local_x = x - app_data->canvas->x, local_y = y - WAH_CANVAS_Y;
    if (local_x < -app_data->brush_size || local_y < -app_data->brush_size ||
        local_x >= WAH_CANVAS_WIDTH + app_data->brush_size || local_y >= WAH_CANVAS_HEIGHT + app_data->brush_size) return;
    app_data->dirty = TRUE;
    int r = app_data->brush_size;
    if (app_data->brush_type == BRUSH_ROUND) {
        int r_sq = r * r;
        for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) if (dx*dx + dy*dy <= r_sq) paint_pixel_at(app_data, local_x + dx, local_y + dy);
    } else if (app_data->brush_type == BRUSH_SQUARE) {
        for (int dy = -r; dy <= r; dy++) for (int dx = -r; dx <= r; dx++) paint_pixel_at(app_data, local_x + dx, local_y + dy);
    } else {
        int outer = r + r / 2 + 2, outer_sq = outer * outer, inner_sq = r * r;
        uint32 bc = brush_color(app_data);
        int br = (bc >> 16) & 0xFF, bg = (bc >> 8) & 0xFF, bb = bc & 0xFF;
        for (int dy = -outer; dy <= outer; dy++) {
            for (int dx = -outer; dx <= outer; dx++) {
                int dist_sq = dx*dx + dy*dy; if (dist_sq > outer_sq) continue;
                int cpx = local_x + dx, cpy = local_y + dy;
                unsigned int h = (unsigned int)(cpx * 2311u ^ cpy * 1741u ^ (unsigned int)(cpx * cpy) * 149u);
                h ^= h >> 13; h *= 0x9e3779b9u; h ^= h >> 11;
                unsigned int density = (dist_sq <= inner_sq) ? 174u : 56u; if ((h & 0xFFu) >= density) continue;
                int drop_r = ((h >> 8) & 1u) ? 2 : 1, base_alpha = (dist_sq <= inner_sq) ? 96 : 48;
                int alpha = base_alpha + (int)((h >> 16) & 0x3Fu), tint = app_data->erase ? 0 : (int)((h >> 9) & 0xFu) - 8;
                uint32 drop_color = RGBA(clamp_int(br + tint, 0, 255), clamp_int(bg + ((tint * 3) >> 2), 0, 255), clamp_int(bb - tint, 0, 255), 255);
                for (int fy = -drop_r; fy <= drop_r; fy++) for (int fx = -drop_r; fx <= drop_r; fx++) if (fx*fx + fy*fy <= drop_r*drop_r) blend_pixel_at(app_data, cpx + fx, cpy + fy, drop_color, alpha);
            }
        }
    }
}

static void stroke_to(WAHtercolourData* app_data, int x, int y) {
    const int dx = x - app_data->last_draw_x, dy = y - app_data->last_draw_y;
    int steps = (fabs(dx) > fabs(dy)) ? fabs(dx) : fabs(dy);
    if (steps == 0) { draw_brush_at(app_data, x, y); return; }
    for (int i = 0; i <= steps; i++) draw_brush_at(app_data, app_data->last_draw_x + dx * i / steps, app_data->last_draw_y + dy * i / steps);
}

static void canvas_draw_cb(PON_Comp* comp, int ax, int ay);
static void canvas_frame_draw_cb(PON_Comp* comp, int ax, int ay) {
    neu_inset(ax, ay, comp->width, comp->height, COLOR_WAH_CANVAS_BG);
    if (comp->width < WAH_CANVAS_WIDTH + 7)
        rect(ax + comp->width - 1, ay, 1, comp->height, RGB(230, 45, 45));
    if (comp->height < WAH_CANVAS_HEIGHT + 7)
        rect(ax, ay + comp->height - 1, comp->width, 1, RGB(230, 45, 45));
}

static void canvas_mouse_down_cb(PON_Comp* comp, int rx, int ry);
static void canvas_mouse_up_cb(PON_Comp* comp, int rx, int ry);
static void picker_draw_cb(PON_Comp* comp, int ax, int ay);
static void picker_mouse_down_cb(PON_Comp* comp, int rx, int ry);
static void picker_mouse_up_cb(PON_Comp* comp, int rx, int ry);
static void slider_draw_cb(PON_Comp* comp, int ax, int ay);
static void slider_mouse_down_cb(PON_Comp* comp, int rx, int ry);
static void slider_mouse_up_cb(PON_Comp* comp, int rx, int ry);
static void preview_draw_cb(PON_Comp* comp, int ax, int ay);
static void on_brush_click(PON_Comp* comp, int rx, int ry);
static void brush_btn_draw_cb(PON_Comp* comp, int ax, int ay);

static void canvas_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    render_canvas_px(app_data, ax - WAH_CANVAS_X, ay - WAH_CANVAS_Y, comp->width, comp->height);
    draw_texts(app_data, ax, ay);
}

static void canvas_mouse_down_cb(PON_Comp* comp, int rx, int ry) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    app_data->canvas_touched = TRUE;

    if (app_data->fill_mode) {
        flood_fill_at(app_data, rx, ry);
        return;
    }

    app_data->drawing = TRUE;
    app_data->last_draw_x = rx + app_data->canvas->x;
    app_data->last_draw_y = ry + WAH_CANVAS_Y;
    draw_brush_at(app_data, app_data->last_draw_x, app_data->last_draw_y);
}

static void canvas_mouse_up_cb(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    app_data->drawing = FALSE;
}

static void picker_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    int origin_x = ax - (WAH_PANEL_X + 12);
    int origin_y = ay - 16;
    
    col_wheel(origin_x, origin_y);
    wheel_thumb(origin_x, origin_y, app_data);
    intensity_tri(origin_x, origin_y, app_data);
}

static void picker_mouse_down_cb(PON_Comp* comp, int rx, int ry) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    int lx = rx + WAH_PANEL_X + 12;
    int ly = ry + 16;
    
    if (is_within_wheel(lx, ly)) {
        app_data->wheel_dragging = TRUE;
        set_color_from_wheel(app_data, lx, ly);
    } else if (is_within_indicator(lx, ly)) {
        app_data->indicator_dragging = TRUE;
        update_from_tri_pos(app_data, lx, ly);
    } else if (is_within_tri(lx, ly)) {
        app_data->triangle_dragging = TRUE;
        update_from_tri_pos(app_data, lx, ly);
    }
    text_apply_color(app_data);
}

static void picker_mouse_up_cb(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    app_data->wheel_dragging = FALSE;
    app_data->indicator_dragging = FALSE;
    app_data->triangle_dragging = FALSE;
}

static void slider_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    
    neu_inset(ax - 2, ay - 4, WAH_SLIDER_WIDTH + 4, WAH_SLIDER_HEIGHT + 8, COLOR_WAH_SLIDER_BG);

    int thumb_x_local = slider_thumb_x(get_size_val(app_data), WAH_MIN_BRUSH_SIZE, WAH_MAX_BRUSH_SIZE);
    int fill_w = thumb_x_local - WAH_SLIDER_X;
    if (fill_w > 0)
        rect(ax, ay, fill_w, WAH_SLIDER_HEIGHT, COLOR_WAH_ACCENT_FILL);

    int tx = ax + fill_w - 7;
    int ty = ay - 6;
    neu_raised(tx, ty, 14, WAH_SLIDER_HEIGHT + 12);
    rect(tx + 5, ty + 4, 6, WAH_SLIDER_HEIGHT + 4, COLOR_WAH_ACCENT);
}

static void slider_mouse_down_cb(PON_Comp* comp, int rx, int ry) {
    (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    app_data->slider_dragging = TRUE;
    set_size_val(app_data, get_slider_val(rx + WAH_SLIDER_X, WAH_MIN_BRUSH_SIZE, WAH_MAX_BRUSH_SIZE));
}

static void slider_mouse_up_cb(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    app_data->slider_dragging = FALSE;
}

static void preview_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    neu_inset(ax, ay, comp->width, comp->height, app_data->selected_color);
}

static void on_brush_click(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    app_data->brush_type = (WAHBrushType)(uintptr_t)comp->data;
}

static void brush_btn_draw_cb(PON_Comp* comp, int ax, int ay) {
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    WAHBrushType type = (WAHBrushType)(uintptr_t)comp->data;
    BOOL selected = (app_data->brush_type == type);
    
    if (selected)
        neu_inset(ax, ay, comp->width, comp->height, COLOR_WAH_SLIDER_BG);
    else
        neu_raised(ax, ay, comp->width, comp->height);

    uint32 icon_col = selected ? COLOR_WAH_ACCENT : COLOR_WAH_TEXT_DIM;
    draw_brush_icon(ax + comp->width / 2, ay + comp->height / 2, type, icon_col);
}

static void on_clear_click(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    clear_canvas(app_data);
    history_commit(app_data);
    comp->focused = FALSE;
}

static void on_save_confirm(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    PON_Comp* dialog = comp->parent;
    PON_Comp* input = dialog->children[4];
    PON_TextField_d* in_data = (PON_TextField_d*)input->data;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    
    strcpy(app_data->dialog_input_buffer, in_data->buffer);
    app_data->dialog_input_pos = strlen(in_data->buffer);
    save_canvas(app_data);
    
    request_dialog_close(app_data);
}

static void on_load_confirm(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    PON_Comp* dialog = comp->parent;
    PON_Comp* input = dialog->children[4];
    PON_TextField_d* in_data = (PON_TextField_d*)input->data;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;

    strcpy(app_data->dialog_input_buffer, in_data->buffer);
    app_data->dialog_input_pos = strlen(in_data->buffer);
    load_canvas(app_data);

    request_dialog_close(app_data);
}

static void on_dialog_cancel(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    request_dialog_close(app_data);
}

static void on_save_click(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    open_save_dialog(app_data);
}

static void inp_submit(PON_Comp* comp, int rx, int ry) {
    (void)rx;
    (void)ry;
    PON_TextField_d* data = (PON_TextField_d*)comp->data;
    if (!data || !data->buffer) return;
    PON_Comp* dialog = comp->parent;
    if (!dialog || dialog->type != COMP_DIALOG) return;

    WAHtercolourData* app_data = (WAHtercolourData*)dialog->appdata;
    if (!app_data) return;

    strcpy(app_data->dialog_input_buffer, data->buffer);
    app_data->dialog_input_pos = strlen(data->buffer);

    if (app_data->dialog_mode == DIALOG_MODE_SAVE) {
        save_canvas(app_data);
    } else if (app_data->dialog_mode == DIALOG_MODE_LOAD) {
        load_canvas(app_data);
    }

    request_dialog_close(app_data);
}

static void on_load_click(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    WAHtercolourData* app_data = (WAHtercolourData*)comp->appdata;
    open_load_dialog(app_data);
}

static void draw_pick_preview(WAHtercolourData* app_data, int origin_x, int origin_y) {
    int mx = app_data->mouse_x, my = app_data->mouse_y;
    if (!wah_ctrl_held()) { app_data->pick_done = FALSE; return; }
    if (app_data->pick_done || !is_within_visible(app_data, mx, my)) return;

    uint32 under = app_data->canvas_pixels[(my - WAH_CANVAS_Y) * app_data->canvas_width + (mx - app_data->canvas->x)];
    int bx = mx + WAH_PICK_OFFSET, by = my + WAH_PICK_OFFSET;
    if (bx + WAH_PICK_W > app_data->canvas->x + app_data->canvas->width) bx = mx - WAH_PICK_OFFSET - WAH_PICK_W;
    if (by + WAH_PICK_H > WAH_CANVAS_Y + app_data->canvas->height) by = my - WAH_PICK_OFFSET - WAH_PICK_H;
    bx += origin_x; by += origin_y;

    rect(bx, by, WAH_PICK_W, WAH_PICK_H, COLOR_WAH_BORDER);
    rect(bx + 2, by + 3, WAH_PICK_SQ, WAH_PICK_SQ, app_data->selected_color);
    rect(bx + 20, by + 2, WAH_PICK_SQ + 2, WAH_PICK_SQ + 2, RGB(235, 190, 80));
    rect(bx + 21, by + 3, WAH_PICK_SQ, WAH_PICK_SQ, under);
}

static BOOL brush_preview_visible(WAHtercolourData* app_data, int x, int y) {
    if (app_data->dialog_comp || app_data->fill_mode || app_data->text_mode ||
        app_data->text_sel >= 0 || wah_ctrl_held() ||
        !is_within_visible(app_data, x, y))
        return FALSE;
    return app_data->drawing || text_hit(app_data, x, y) < 0;
}

static void draw_brush_preview_outline(int x, int y, int radius, uint32 color) {
    int left = x - radius;
    int top = y - radius;
    int size = radius * 2 + 1;
    rect(left, top, size, 1, color);
    rect(left, top + size - 1, size, 1, color);
    rect(left, top, 1, size, color);
    rect(left + size - 1, top, 1, size, color);
}

static void draw_brush_preview(WAHtercolourData* app_data, int origin_x, int origin_y) {
    int x = app_data->mouse_x;
    int y = app_data->mouse_y;
    if (!brush_preview_visible(app_data, x, y)) return;

    int radius = app_data->brush_size;
    if (app_data->brush_type == BRUSH_SPLATTER)
        radius += radius / 2 + 4;

    int screen_x = origin_x + x;
    int screen_y = origin_y + y;
    if (app_data->brush_type == BRUSH_SQUARE) {
        draw_brush_preview_outline(screen_x, screen_y, radius + 1, COLOR_WAH_CANVAS_BORDER);
        draw_brush_preview_outline(screen_x, screen_y, radius, RGB(255, 255, 255));
    } else {
        circle(screen_x, screen_y, radius + 1, COLOR_WAH_CANVAS_BORDER);
        circle(screen_x, screen_y, radius, RGB(255, 255, 255));
    }
}

static BOOL g_prev_z = FALSE, g_prev_y = FALSE;

static void poll_history_keys(WAHtercolourData* app_data) {
    BOOL ctrl = wah_ctrl_held();
    BOOL z = ctrl && kb_is_key_pressed(SCAN_CODE_KEY_Z);
    BOOL y = ctrl && kb_is_key_pressed(SCAN_CODE_KEY_Y);

    if (z && !g_prev_z) undo(app_data);
    if (y && !g_prev_y) redo(app_data);

    g_prev_z = z;
    g_prev_y = y;
}

static void wah_layout(WAHtercolourData* a, Window* win) {
    int width = win->width - 5;
    int height = win->height - 25;
    int panel_width = a->panel_hidden ? 0 : WAH_PANEL_WIDTH;
    int panel_x = width - panel_width + 2;
    int view_w = panel_x - WAH_CANVAS_X - 18;
    int view_h = height - 42 - WAH_CANVAS_Y - 14;
    if (view_w > WAH_CANVAS_WIDTH) view_w = WAH_CANVAS_WIDTH;
    if (view_h > WAH_CANVAS_HEIGHT) view_h = WAH_CANVAS_HEIGHT;
    if (view_w < 1) view_w = 1;
    if (view_h < 1) view_h = 1;
    int canvas_x = WAH_CANVAS_X + (panel_x - WAH_CANVAS_X - 18 - view_w) / 2;

    a->root_comp->width = width;
    a->root_comp->height = height;
    a->sidebar->x = panel_x;
    a->sidebar->height = height;
    a->sidebar->visible = !a->panel_hidden;
    int max_scroll = WAH_PANEL_CONTENT_H - height;
    if (max_scroll < 0) max_scroll = 0;
    if (a->sidebar->scroll_y > max_scroll) a->sidebar->scroll_y = max_scroll;
    a->canvas_frame->x = canvas_x - 5;
    a->canvas_frame->width = view_w + 7;
    a->canvas_frame->height = view_h + 7;
    a->canvas->x = canvas_x;
    a->canvas->width = view_w;
    a->canvas->height = view_h;
    a->btn_undo->y = a->btn_redo->y = a->btn_save->y = a->btn_load->y = height - 42;
    a->btn_undo->x = canvas_x - 2;
    a->btn_redo->x = canvas_x + 62;
    a->btn_save->x = canvas_x + view_w - 126;
    a->btn_load->x = canvas_x + view_w - 58;
    if (a->dialog_comp) {
        a->dialog_comp->x = (width - a->dialog_comp->width) / 2;
        a->dialog_comp->y = (height - a->dialog_comp->height) / 2;
    }
}


static void render_WAHtercolour(Window* win) {
    if (!win) return;

    Process* p = get_process(win->pid);
    if (!p || !p->data) return;

    WAHtercolourData* app_data = (WAHtercolourData*)p->data;
    int origin_x = win->x + WIN_BORDER;
    int origin_y = win->y + TITLEBAR_H + WIN_BORDER;
    app_data->origin_x = origin_x;
    app_data->origin_y = origin_y;
    wah_layout(app_data, win);

    if (!app_data->dialog_comp && win->active) poll_history_keys(app_data);
    PON_render(app_data->root_comp, origin_x, origin_y);
    if (!app_data->panel_hidden && app_data->sidebar->height < WAH_PANEL_CONTENT_H) {
        int h = app_data->sidebar->height;
        int thumb = h * h / WAH_PANEL_CONTENT_H;
        if (thumb < 12) thumb = 12;
        int y = app_data->sidebar->scroll_y * (h - thumb) / (WAH_PANEL_CONTENT_H - h);
        rect(origin_x + app_data->sidebar->x + WAH_PANEL_WIDTH - 6, origin_y + y, 4, thumb, COLOR_WAH_ACCENT);
    }
    if (!app_data->dialog_comp) {
        set_clip(origin_x + app_data->canvas->x, origin_y + WAH_CANVAS_Y, app_data->canvas->width, app_data->canvas->height);
        draw_pick_preview(app_data, origin_x, origin_y);
        draw_brush_preview(app_data, origin_x, origin_y);
        reset_clip();
    }

    if (app_data->current_filename[0] != '\0') {
        char status[WAH_PATH_LEN + 16] = "> ";
        strcat(status, app_data->current_filename);
        if (app_data->dirty) strcat(status, "*");
        set_clip(origin_x + app_data->canvas->x, origin_y, app_data->sidebar->x - app_data->canvas->x, WAH_CANVAS_Y);
        text(status, origin_x + app_data->canvas->x, origin_y + 12, COLOR_WAH_TEXT_DIM, FONT_KALNIA, TRUE);
        reset_clip();
    }

    if (app_data->dialog_comp) {
        PON_render(app_data->dialog_comp, origin_x, origin_y);
    }
}

static void m_down(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    WAHtercolourData* app_data = (WAHtercolourData*)p->data;
    app_data->mouse_held = TRUE;

    if (app_data->dialog_comp) {
        handle_mouse(app_data->dialog_comp, 0, 0, x, y, PON_MOUSE_DOWN);
        whileproc_dialog_close(app_data);
        return;
    }

    if (is_within_visible(app_data, x, y)) {
        app_data->mouse_x = x; app_data->mouse_y = y;
        if (wah_ctrl_held()) { sampcol(app_data, x, y); text_apply_color(app_data); }
        else if (!text_mouse_down(app_data, x, y)) canvas_mouse_down_cb(app_data->root_comp, x - app_data->canvas->x, y - WAH_CANVAS_Y);
        return;
    }

    handle_mouse(app_data->root_comp, 0, 0, x, y, PON_MOUSE_DOWN);
}

static void m_move(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    WAHtercolourData* app_data = (WAHtercolourData*)p->data;
    int old_mouse_x = app_data->mouse_x;
    int old_mouse_y = app_data->mouse_y;
    BOOL old_preview_visible = brush_preview_visible(app_data, old_mouse_x, old_mouse_y);
    app_data->mouse_x = x;
    app_data->mouse_y = y;

    if (app_data->dialog_comp) {
        handle_mouse(app_data->dialog_comp, 0, 0, x, y, PON_MOUSE_MOVE);
        whileproc_dialog_close(app_data);
        return;
    }

    handle_mouse(app_data->root_comp, 0, 0, x, y, PON_MOUSE_MOVE);

    if (app_data->wheel_dragging) {
        set_color_from_wheel(app_data, x - app_data->sidebar->x + WAH_PANEL_X, y + app_data->sidebar->scroll_y);
        text_apply_color(app_data);
    }
    if (app_data->indicator_dragging || app_data->triangle_dragging) {
        update_from_tri_pos(app_data, x - app_data->sidebar->x + WAH_PANEL_X, y + app_data->sidebar->scroll_y);
        text_apply_color(app_data);
    }
    if (app_data->slider_dragging) {
        set_size_val(app_data, get_slider_val(x - app_data->sidebar->x + WAH_PANEL_X, WAH_MIN_BRUSH_SIZE, WAH_MAX_BRUSH_SIZE));
    }
    text_drag_to(app_data, x, y);

    if (app_data->drawing) {
        if (is_within_visible(app_data, x, y)) {
            stroke_to(app_data, x, y);
            app_data->last_draw_x = x;
            app_data->last_draw_y = y;
        }
    }
    if ((old_mouse_x != x || old_mouse_y != y) &&
        (old_preview_visible || brush_preview_visible(app_data, x, y)))
        is_dirty(TRUE);
}

static void m_up(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    WAHtercolourData* app_data = (WAHtercolourData*)p->data;
    app_data->mouse_held = FALSE;

    if (app_data->dialog_comp) {
        handle_mouse(app_data->dialog_comp, 0, 0, x, y, PON_MOUSE_UP);
        whileproc_dialog_close(app_data);
        return;
    }

    handle_mouse(app_data->root_comp, 0, 0, x, y, PON_MOUSE_UP);

    app_data->drawing = FALSE;
    app_data->text_dragging = FALSE;
    if (app_data->canvas_touched) history_commit(app_data);
    app_data->slider_dragging = FALSE;
    app_data->triangle_dragging = FALSE;
    app_data->indicator_dragging = FALSE;
    app_data->wheel_dragging = FALSE;
}

static void on_scroll(Window* win, int delta) {
    Process* p = get_process(win->pid);
    if (!p || !p->data || !delta) return;
    WAHtercolourData* a = (WAHtercolourData*)p->data;
    extern int g_mouse_x_pos, g_mouse_y_pos;
    int x = g_mouse_x_pos - win->x - WIN_BORDER;
    int y = g_mouse_y_pos - win->y - TITLEBAR_H - WIN_BORDER;
    if (a->dialog_comp || a->panel_hidden || x < a->sidebar->x || x >= a->sidebar->x + WAH_PANEL_WIDTH ||
        y < 0 || y >= a->sidebar->height) return;
    int max_scroll = WAH_PANEL_CONTENT_H - a->sidebar->height;
    if (max_scroll < 0) max_scroll = 0;
    a->sidebar->scroll_y = clamp_int(a->sidebar->scroll_y + delta * 24, 0, max_scroll);
    is_dirty(TRUE);
}

static void on_key_inp(Window* win, unsigned int c) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    WAHtercolourData* app_data = (WAHtercolourData*)p->data;

    if (app_data->dialog_comp) {
        handle_key(app_data->dialog_comp, c);
        whileproc_dialog_close(app_data);
        return;
    }

    if (c == 2) { //b
        int screen_width = (int)vbe_get_width();
        int target_width;
        if (app_data->panel_hidden) {
            target_width = app_data->panel_restore_width;
            if (target_width < win->min_width) target_width = win->min_width;
            if (target_width > screen_width) target_width = screen_width;
            app_data->panel_hidden = FALSE;
        } else {
            app_data->panel_restore_width = win->width;
            target_width = win->width - WAH_PANEL_WIDTH;
            if (target_width < win->min_width) target_width = win->min_width;
            app_data->panel_hidden = TRUE;
        }

        if (target_width < win->min_width) target_width = win->min_width;
        if (win->x + target_width > screen_width) win->x = screen_width - target_width;
        if (win->x < 0) win->x = 0;
        win->width = target_width;
        win->frame_cache_dirty = TRUE;
        wah_layout(app_data, win);
        is_bg_dirty(TRUE);
        return;
    }

    if (c == 19) { //s
        if (app_data->current_filename[0]) {
            qsave_canvas(app_data);
        } else {
            open_save_dialog(app_data);
        }
        return;
    }

    if (c == 15) { //o
        open_load_dialog(app_data);
        return;
    }

    if (app_data->text_sel >= 0) {
        WAHText* t = &app_data->texts[app_data->text_sel];
        int len = (int)strlen(t->str);
        if (c == 8 || c == 127) {
            if (len > 0) { t->str[len - 1] = '\0'; app_data->dirty = TRUE; }
            else text_done(app_data);
        } else if (c == 10 || c == 13 || c == 27) {
            text_done(app_data);
        } else if (c >= 32 && c < 127 && len < WAH_TEXT_LEN - 1) {
            t->str[len] = (char)c;
            t->str[len + 1] = '\0';
            app_data->dirty = TRUE;
        }
    }
}

static void WAHtercolour_cleanup(Window* win) {
    if (!win) return;

    Process* p = get_process(win->pid);
    if (p && p->data) {
        WAHtercolourData* app_data = (WAHtercolourData*)p->data;
        if (app_data) {
            if (app_data->canvas_pixels) {
                kfree(app_data->canvas_pixels);
            }
            if (app_data->root_comp) {
                PON_free(app_data->root_comp);
            }
            history_free(app_data);
            kfree(app_data);
            p->data = NULL;
        }
    }
}

void launch_WAHtercolour(const char* filename) {
    Process* p = create_process("WAHtercolour");
    if (!p) return;

    WAHtercolourData* app_data = (WAHtercolourData*)kmalloc(sizeof(WAHtercolourData));
    if (!app_data) {
        cleanup_process(p->pid);
        return;
    }
    memset(app_data, 0, sizeof(*app_data));

    app_data->canvas_width = WAH_CANVAS_WIDTH;
    app_data->canvas_height = WAH_CANVAS_HEIGHT;
    app_data->img_w = WAH_CANVAS_WIDTH;
    app_data->img_h = WAH_CANVAS_HEIGHT;
    app_data->shadow_image_width = WAH_CANVAS_WIDTH;
    app_data->shadow_image_height = WAH_CANVAS_HEIGHT;
    app_data->canvas_pixels = (uint32*)kmalloc(app_data->canvas_width * app_data->canvas_height * sizeof(uint32));
    if (!app_data->canvas_pixels) {
        kfree(app_data);
        cleanup_process(p->pid);
        return;
    }

    for (int i = 0; i < app_data->canvas_width * app_data->canvas_height; i++) {
        app_data->canvas_pixels[i] = COLOR_WAH_CANVAS_BG;
    }

    app_data->hue = 280;
    app_data->intensity = 42;
    app_data->brush_size = 6;
    app_data->selected_color = scale_intensity(hue_to_rgb(app_data->hue), app_data->intensity);
    app_data->drawing = FALSE;

    app_data->slider_dragging = FALSE;
    app_data->triangle_dragging = FALSE;
    app_data->indicator_dragging = FALSE;
    app_data->wheel_dragging = FALSE;

    app_data->last_draw_x = 0;
    app_data->last_draw_y = 0;
    app_data->indicator_x = 0;
    app_data->brush_type = BRUSH_ROUND;
    app_data->fill_mode = FALSE;
    app_data->erase = FALSE;

    app_data->mouse_held = FALSE;
    app_data->mouse_x = -1;
    app_data->mouse_y = -1;
    app_data->pick_done = FALSE;

    memset(app_data->texts, 0, sizeof(app_data->texts));
    memset(app_data->shadow_texts, 0, sizeof(app_data->shadow_texts));
    app_data->text_count = 0;
    app_data->shadow_text_count = 0;
    app_data->text_sel = -1;
    app_data->text_mode = FALSE;
    app_data->text_dragging = FALSE;
    app_data->text_drag_dx = app_data->text_drag_dy = 0;

    app_data->origin_x = app_data->origin_y = 0;
    app_data->panel_hidden = FALSE;
    app_data->panel_restore_width = 0;
    app_data->dialog_comp = NULL;
    app_data->dialog_comp_to_free = NULL;
    app_data->dialog_mode = DIALOG_MODE_NONE;

    app_data->copyto_wllp = FALSE;
    app_data->dirty = FALSE;
    memset(app_data->current_filename, 0, sizeof(app_data->current_filename));

    if (filename) {
        Bitmap* loaded = NULL;
        const char* relative_filename = filename;
        while (*relative_filename == '/') relative_filename++;
        strncpy(app_data->current_filename, relative_filename, sizeof(app_data->current_filename) - 1);
        app_data->current_filename[sizeof(app_data->current_filename) - 1] = '\0';

        const char* ext = strrchr(filename, '.');
        if (ext) {
            if (strcmp(ext, ".WAH") == 0 || strcmp(ext, ".wah") == 0) {
                loaded = load_wah((char*)filename);
            } else if (strcmp(ext, ".BMP") == 0 || strcmp(ext, ".bmp") == 0) {
                loaded = load_bmp((char*)filename);
            } else if (strcmp(ext, ".PNG") == 0 || strcmp(ext, ".png") == 0) {
                loaded = load_png((char*)filename);
            }
        }
        if (loaded) {
            if (!bmpcpy_canvas(app_data, loaded)) {
                notif_handler("WAHtercolour", "the image is too large to load in the canvas!!");
            }
            free_bmp(loaded);
        }
    }

    history_init(app_data);

    PON_Comp* root = PANEL(0, 0, 795, 460, COLOR_WAH_BACKGROUND);
    root->appdata = app_data;
    app_data->root_comp = root;

    PON_Comp* sidebar = PANEL(WAH_PANEL_X, 0, WAH_PANEL_WIDTH, 460, COLOR_WAH_PANEL);
    PON_child(root, sidebar);
    app_data->sidebar = sidebar;

    PON_Comp* canvas_frame = PON_summon(COMP_GENERIC, WAH_CANVAS_X - 5, WAH_CANVAS_Y - 5, WAH_CANVAS_WIDTH + 7, WAH_CANVAS_HEIGHT + 7);
    canvas_frame->draw = canvas_frame_draw_cb;
    PON_child(root, canvas_frame);
    app_data->canvas_frame = canvas_frame;

    PON_Comp* canvas = PON_summon(COMP_GENERIC, WAH_CANVAS_X, WAH_CANVAS_Y, WAH_CANVAS_WIDTH, WAH_CANVAS_HEIGHT);
    canvas->draw = canvas_draw_cb;
    canvas->on_mouse_down = canvas_mouse_down_cb;
    canvas->on_mouse_up = canvas_mouse_up_cb;
    canvas->appdata = app_data;
    PON_child(root, canvas);
    app_data->canvas = canvas;

    PON_Comp* btn_clear = PON_summon(COMP_BUTTON, WAH_CANVAS_X + WAH_CANVAS_WIDTH + WAH_PANEL_WIDTH - 64 - WAH_PANEL_X, WAH_BOTTOM_Y + 2, 70, WAH_TOOL_H);
    btn_clear->appdata = app_data;
    btn_clear->draw = clear_btn_draw_cb;
    btn_clear->on_click = on_clear_click;
    PON_child(sidebar, btn_clear);

    PON_Comp* btn_undo = PON_summon(COMP_BUTTON, WAH_CANVAS_X - 2, WAH_BOTTOM_Y, 60, 28);
    btn_undo->appdata = app_data;
    btn_undo->draw = undo_btn_draw_cb;
    btn_undo->on_click = on_undo_click;
    PON_child(root, btn_undo);
    app_data->btn_undo = btn_undo;

    PON_Comp* btn_redo = PON_summon(COMP_BUTTON, WAH_CANVAS_X + 62, WAH_BOTTOM_Y, 60, 28);
    btn_redo->appdata = app_data;
    btn_redo->draw = redo_btn_draw_cb;
    btn_redo->on_click = on_redo_click;
    PON_child(root, btn_redo);
    app_data->btn_redo = btn_redo;

    PON_Comp* btn_save = BUTTON(WAH_CANVAS_X + WAH_CANVAS_WIDTH - 126, WAH_BOTTOM_Y, 60, 28, "SAVE", on_save_click);
    btn_save->appdata = app_data;
    PON_child(root, btn_save);
    app_data->btn_save = btn_save;

    PON_Comp* btn_load = BUTTON(WAH_CANVAS_X + WAH_CANVAS_WIDTH - 58, WAH_BOTTOM_Y, 60, 28, "LOAD", on_load_click);
    btn_load->appdata = app_data;
    PON_child(root, btn_load);
    app_data->btn_load = btn_load;

    PON_Comp* file_text = TEXT(WAH_CANVAS_X, WAH_CANVAS_Y + WAH_CANVAS_HEIGHT + 12, "", COLOR_WAH_TEXT_DIM);
    file_text->appdata = app_data;
    file_text->draw = NULL;
    PON_child(root, file_text);

    PON_Comp* wcard = PANEL(12, 16, WAH_PANEL_WIDTH - 24, WAH_WHEEL_CY + WAH_TRI_BASE_Y + 32, COLOR_WAH_PANEL);
    PON_child(sidebar, wcard);

    PON_Comp* picker = PON_summon(COMP_GENERIC, 0, 0, wcard->width, wcard->height);
    picker->draw = picker_draw_cb;
    picker->on_mouse_down = picker_mouse_down_cb;
    picker->on_mouse_up = picker_mouse_up_cb;
    picker->appdata = app_data;
    PON_child(wcard, picker);

    PON_Comp* btn_fill = PON_summon(COMP_BUTTON, wcard->width - 64, 5, 60, 26);
    btn_fill->appdata = app_data;
    btn_fill->draw = fill_toggle_draw_cb;
    btn_fill->on_click = on_fill_toggle;
    PON_child(wcard, btn_fill);

    PON_Comp* btn_eraser = PON_summon(COMP_BUTTON, 4, 5, 44, 26);
    btn_eraser->appdata = app_data;
    btn_eraser->draw = eraser_toggle_draw_cb;
    btn_eraser->on_click = on_eraser_toggle;
    PON_child(wcard, btn_eraser);


    PON_Comp* bcard = PANEL(WAH_BRUSH_CARD_PAD, wcard->y + wcard->height + 10, WAH_PANEL_WIDTH - 2 * WAH_BRUSH_CARD_PAD, WAH_BRUSH_BTN_H + 38, COLOR_WAH_PANEL);
    PON_child(sidebar, bcard);
    PON_child(bcard, TEXT(8, 8, "brush", COLOR_WAH_TEXT_DIM));

    PON_Comp* btn_text = PON_summon(COMP_BUTTON, bcard->width - 32, 5, 26, 26);
    btn_text->appdata = app_data;
    btn_text->draw = text_toggle_draw_cb;
    btn_text->on_click = on_text_toggle;
    PON_child(bcard, btn_text);

    int btn_inner_w = bcard->width - 2 * WAH_BRUSH_BTN_GAP;
    int btn_w = (btn_inner_w - 2 * WAH_BRUSH_BTN_GAP) / 3;
    for (int i = 0; i < 3; i++) {
        PON_Comp* bb = PON_summon(COMP_GENERIC, WAH_BRUSH_BTN_GAP + i * (btn_w + WAH_BRUSH_BTN_GAP), bcard->height - WAH_BRUSH_BTN_H - 6, btn_w, WAH_BRUSH_BTN_H);
        bb->draw = brush_btn_draw_cb;
        bb->on_click = on_brush_click;
        bb->data = (void*)(uintptr_t)i;
        bb->appdata = app_data;
        PON_child(bcard, bb);
    }

    PON_Comp* scard = PANEL(12, bcard->y + bcard->height + 10, WAH_PANEL_WIDTH - 24, 64, COLOR_WAH_PANEL);
    PON_child(sidebar, scard);
    PON_child(scard, TEXT(8, 8, "size", COLOR_WAH_TEXT_DIM));
    
    PON_Comp* slider = PON_summon(COMP_GENERIC, WAH_SLIDER_X - (WAH_PANEL_X + 12), WAH_SLIDER_Y - scard->y, WAH_SLIDER_WIDTH, WAH_SLIDER_HEIGHT);
    slider->draw = slider_draw_cb;
    slider->on_mouse_down = slider_mouse_down_cb;
    slider->on_mouse_up = slider_mouse_up_cb;
    slider->appdata = app_data;
    PON_child(scard, slider);

    PON_Comp* pcard = PANEL(12, scard->y + scard->height + 14, WAH_PANEL_WIDTH - 24, 80, COLOR_WAH_PANEL);
    PON_child(sidebar, pcard);
    PON_child(pcard, TEXT(10, 6, "PREVIEW", COLOR_WAH_TEXT));
    
    PON_Comp* preview = PON_summon(COMP_GENERIC, 8, 26, pcard->width - 16, pcard->height - 34);
    preview->draw = preview_draw_cb;
    preview->appdata = app_data;
    PON_child(pcard, preview);

    p->data = app_data;
    app_data_global = app_data;

    uint8 r = 140, g = 90, b = 200;
    get_icn_col("SYSTEM/wah-ic.bmp", &r, &g, &b);

    Window* w = window_r(p->pid, "WAHtercolour", -1, -1, 800, 485, r, g, b);
    if (!w) {
        kfree(app_data->canvas_pixels);
        history_free(app_data);
        PON_free(app_data->root_comp);
        kfree(app_data);
        cleanup_process(p->pid);
        return;
    }

    w->min_width = 560;
    w->min_height = 485;
    wah_layout(app_data, w);
    w->content_renderer = render_WAHtercolour;
    w->on_close = WAHtercolour_cleanup;
    w->on_mouse_down = m_down;
    w->on_mouse_up = m_up;
    w->on_mouse_move = m_move;
    w->on_scroll = on_scroll;
    w->on_key_press = on_key_inp;
}