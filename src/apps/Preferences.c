#include "apps/Preferences.h"
#include "procsys.h"
#include "gui.h"
#include "pon.h"
#include "graphics.h"
#include "string.h"
#include "kheap.h"
#include "vesa.h"
#include "fonts.h"
#include "console.h"
#include "fat32.h"
#include "serial.h"
#include "kernel.h"
#include "pmm.h"
#include "ide.h"
#include "bmp.h"
#include "kronii.h"
#include "misc/config.h"
#include "biboo67/biboo67.h"

#define FONT FONT_KALNIA
#define WIN_BORDER 2
#define TITLEBAR_H 20
#define ITEM_HEIGHT 24
#define PADDING 8

#define COLOR_BG_DARK RGB(18, 4, 12)
#define COLOR_BG_MEDIUM RGB(24, 24, 28)
#define COLOR_BG_LIGHT RGB(32, 32, 38)
#define COLOR_BG_ELEVATED RGB(38, 38, 45)
#define COLOR_JEM RGB(215, 140, 245)
#define ACCENT_MAIN RGB(67, 64, 101)
#define ACCENT_SEC RGB(29, 29, 30)
#define COLOR_ACCENT_HOVER RGB(185, 180, 220)
#define TEXT_COL_1 RGB(240, 240, 245)
#define TEXT_COL_2 RGB(180, 180, 190)
#define COLOR_TEXT_MUTED RGB(120, 120, 130)
#define BORDER_COL RGB(50, 50, 58)
#define COLOR_SELECTION_BG RGB(50, 48, 62)

#define WLLP_THUMB_W 80
#define WLLP_THUMB_H 54
#define WLLP_CARD_W 136
#define WLLP_CARD_H 86
#define WLLP_THUMBS_F 2
#define MAX_CACHED_THUMBS 64

typedef enum {
    PAGE_ABOUT,
    PAGE_WALLPAPER,
    PAGE_SYSTECH,
    PAGE_SYSPREFS
} PrefsPage;

#define MAX_STACK 8

typedef struct {
    int hover_index;
    int selected_index;
    PON_Comp* root;
    PON_Comp* root_to_free;
    PON_Comp* disk_meter;
    uint64 disk_used_bytes, disk_total_bytes;

    BOOL scrollbar_dragging;
    int drag_y_start;
    int scroll_start_y;

    PrefsPage stack[MAX_STACK];
    int stack_depth;
} PrefsData;

typedef struct {
    Bitmap* thumbnail;
    char filename[MAX_FILENAME_LEN];
    char display_name[MAX_FILENAME_LEN];
    BOOL load_attempted;
} WallpaperThumb;

static int g_wllp_view_x = 0;
static int g_wllp_view_w = 0;
static int g_wllp_view_y = 0;
static int g_wllp_view_h = 0;
static int g_thumbs_loaded_fr = 0;

typedef struct {
    char filename[MAX_FILENAME_LEN];
    Bitmap* thumbnail;
    BOOL valid;
} ThumbCacheEntry;

static ThumbCacheEntry g_thumb_cache[MAX_CACHED_THUMBS];
static int g_thumb_cache_count = 0;

static Bitmap* thumb_cache_get(const char* filename) {
    for (int i = 0; i < g_thumb_cache_count; i++) {
        if (g_thumb_cache[i].valid && strcmp(g_thumb_cache[i].filename, filename) == 0) {
            return g_thumb_cache[i].thumbnail;
        }
    }
    return NULL;
}

static void thumb_cache_put(const char* filename, Bitmap* bmp) {
    if (!bmp) return;
    if (g_thumb_cache_count >= MAX_CACHED_THUMBS) return;
    strncpy(g_thumb_cache[g_thumb_cache_count].filename, filename, MAX_FILENAME_LEN - 1);
    g_thumb_cache[g_thumb_cache_count].filename[MAX_FILENAME_LEN - 1] = '\0';
    g_thumb_cache[g_thumb_cache_count].thumbnail = bmp;
    g_thumb_cache[g_thumb_cache_count].valid = TRUE;
    g_thumb_cache_count++;
}

static void proc_defer_free(PrefsData* app_data) {
    if (app_data->root_to_free) {
        PON_free(app_data->root_to_free);
        app_data->root_to_free = NULL;
    }
}

static void nav_to(int pid, PrefsPage page, BOOL push);
static void headerP(PON_Comp* comp, int ax, int ay);
static void on_toggle_perf_widget(PON_Comp* comp, int rel_x, int rel_y);
static void on_toggle_canon(PON_Comp* comp, int rel_x, int rel_y);

static void on_nav_sysprefs(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x; (void)rel_y; (void)comp;
    Window* win = get_active_win();
    if (win) nav_to(win->pid, PAGE_SYSPREFS, TRUE);
}

static void on_nav_wllp(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x; (void)rel_y; (void)comp;
    Window* win = get_active_win();
    if (win) nav_to(win->pid, PAGE_WALLPAPER, TRUE);
}

static void on_nav_systech(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x; (void)rel_y; (void)comp;
    Window* win = get_active_win();
    if (win) nav_to(win->pid, PAGE_SYSTECH, TRUE);
}

static void on_nav_back(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x; (void)rel_y; (void)comp;
    Window* win = get_active_win();
    if (win) {
        Process* p = get_process(win->pid);
        if (p) {
            PrefsData* app_data = (PrefsData*)p->data;
            if (app_data->stack_depth > 1) {
                app_data->stack_depth--; // pop curr
                PrefsPage prev = app_data->stack[app_data->stack_depth - 1];
                app_data->stack_depth--; // pop n repush
                nav_to(win->pid, prev, TRUE);
            }
        }
    }
}

static void san_name(char* dest, const char* src, int max_len) {
    if (!dest || !src) return;

    strncpy(dest, src, max_len - 1);
    dest[max_len - 1] = '\0';

    char* extension = strrchr(dest, '.');
    if (extension && extension != dest) *extension = '\0';

    const char* suffix = "-wllp";
    int name_len = strlen(dest);
    int suffix_len = strlen(suffix);
    if (name_len >= suffix_len && strcmp(dest + name_len - suffix_len, suffix) == 0) {
        dest[name_len - suffix_len] = '\0';
    }
}

static void destroy_wllp_thumb(PON_Comp* comp) {
    if (!comp || !comp->data) return;
    WallpaperThumb* thumb = (WallpaperThumb*)comp->data;
    kfree(thumb);
}

static Bitmap* generate_wllp_thumb(const char* filename) {
    if (!filename) return NULL;

    char path[MAX_FILENAME_LEN + 20] = "SYSTEM/wllp/";
    strcat(path, filename);

    const char* extension = strrchr(filename, '.');
    if (extension &&
        (strcmp(extension, ".WAH") == 0 || strcmp(extension, ".wah") == 0 ||
         strcmp(extension, ".PNG") == 0 || strcmp(extension, ".png") == 0)) {
        Bitmap* source = (strcmp(extension, ".WAH") == 0 || strcmp(extension, ".wah") == 0)
            ? load_wah(path) : load_png(path);
        if (!source) return NULL;

        Bitmap* thumbnail = (Bitmap*)kmalloc(sizeof(Bitmap));
        if (!thumbnail) {
            free_bmp(source);
            return NULL;
        }
        thumbnail->width = WLLP_THUMB_W;
        thumbnail->height = WLLP_THUMB_H;
        thumbnail->has_alpha = FALSE;
        thumbnail->data = (uint32*)kmalloc(WLLP_THUMB_W * WLLP_THUMB_H * sizeof(uint32));
        if (!thumbnail->data) {
            kfree(thumbnail);
            free_bmp(source);
            return NULL;
        }

        for (int y = 0; y < WLLP_THUMB_H; y++) {
            int sy = (y * source->height) / WLLP_THUMB_H;
            for (int x = 0; x < WLLP_THUMB_W; x++) {
                int sx = (x * source->width) / WLLP_THUMB_W;
                uint32 color = source->data[sy * source->width + sx];
                thumbnail->data[y * WLLP_THUMB_W + x] =
                    RGB((color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF);
            }
        }
        free_bmp(source);
        return thumbnail;
    }

    char* file_data = fat_read_file(path);
    if (!file_data) return NULL;

    BMP_FILE_H* file_header = (BMP_FILE_H*)file_data;
    BMP_INFO_H* info_header = (BMP_INFO_H*)(file_data + sizeof(BMP_FILE_H));
    if (file_header->type != 0x4D42 ||
        (info_header->bpp != 24 && info_header->bpp != 32) ||
        info_header->compression != 0 || info_header->width <= 0 || info_header->height == 0 ||
        info_header->width > 4096 || info_header->height > 4096 || info_header->height < -4096) {
        kfree(file_data);
        return NULL;
    }

    int source_width = info_header->width;
    int source_height = info_header->height < 0 ? -info_header->height : info_header->height;
    int bytes_per_pixel = info_header->bpp / 8;
    int source_row_size = (source_width * bytes_per_pixel + 3) & ~3;

    Bitmap* thumbnail = (Bitmap*)kmalloc(sizeof(Bitmap));
    if (!thumbnail) {
        kfree(file_data);
        return NULL;
    }

    thumbnail->width = WLLP_THUMB_W;
    thumbnail->height = WLLP_THUMB_H;
    thumbnail->has_alpha = FALSE;
    thumbnail->data = (uint32*)kmalloc(WLLP_THUMB_W * WLLP_THUMB_H * sizeof(uint32));
    if (!thumbnail->data) {
        kfree(thumbnail);
        kfree(file_data);
        return NULL;
    }

    for (int y = 0; y < WLLP_THUMB_H; y++) {
        int sy = (y * source_height) / WLLP_THUMB_H;
        int source_row = info_header->height > 0 ? source_height - 1 - sy : sy;
        char* row = file_data + file_header->offset + source_row * source_row_size;
        for (int x = 0; x < WLLP_THUMB_W; x++) {
            int sx = (x * source_width) / WLLP_THUMB_W;
            uint8 b = row[sx * bytes_per_pixel + 0];
            uint8 g = row[sx * bytes_per_pixel + 1];
            uint8 r = row[sx * bytes_per_pixel + 2];
            thumbnail->data[y * WLLP_THUMB_W + x] = RGB(r, g, b);
        }
    }

    kfree(file_data);
    return thumbnail;
}

static void rect_clip(int x, int y, int w, int h, uint32 color) {
    int right = g_wllp_view_x + g_wllp_view_w;
    int bottom = g_wllp_view_y + g_wllp_view_h;
    if (x < g_wllp_view_x) { w -= g_wllp_view_x - x; x = g_wllp_view_x; }
    if (y < g_wllp_view_y) { h -= g_wllp_view_y - y; y = g_wllp_view_y; }
    if (x + w > right) w = right - x;
    if (y + h > bottom) h = bottom - y;
    if (w > 0 && h > 0) rect(x, y, w, h, color);
}

static void wllp_char_clip(int ch, int x, int y, uint32 color) {
    const FontInfo* font = get_font_info(FONT);
    if (!font || x >= g_wllp_view_x + g_wllp_view_w ||
        y >= g_wllp_view_y + g_wllp_view_h) return;
    if (ch < 32 || ch > 126) ch = 32;

    for (int row = 0; row < font->height; row++) {
        int py = y + row;
        if (py < g_wllp_view_y) continue;
        if (py >= g_wllp_view_y + g_wllp_view_h) break;
        unsigned int bits = font->get_char(ch, row);
        for (int col = 0; col < font->width; col++) {
            int px = x + col;
            if (px < g_wllp_view_x) continue;
            if (px >= g_wllp_view_x + g_wllp_view_w) break;
            if (bits & (1u << (font->width - 1 - col))) {
                rect(px, py, 1, 1, color);
            }
        }
    }
}

static void wllp_text_clip(const char* str, int x, int y, uint32 color) {
    if (!str) return;
    const FontInfo* font = get_font_info(FONT);
    int advance = font ? font->width + 1 : 8;
    while (*str && x < g_wllp_view_x + g_wllp_view_w) {
        wllp_char_clip((unsigned char)*str, x, y, color);
        x += advance;
        str++;
    }
}

static void wllp_bmp_clip(Bitmap* bmp, int x, int y) {
    if (!bmp || !bmp->data) return;
    for (int row = 0; row < bmp->height; row++) {
        int py = y + row;
        if (py < g_wllp_view_y || py >= g_wllp_view_y + g_wllp_view_h) continue;
        for (int col = 0; col < bmp->width; col++) {
            int px = x + col;
            if (px < g_wllp_view_x) continue;
            if (px >= g_wllp_view_x + g_wllp_view_w) break;
            rect(px, py, 1, 1, bmp->data[row * bmp->width + col]);
        }
    }
}

static void wllp_card(PON_Comp* comp, int ax, int ay) {
    WallpaperThumb* thumb = (WallpaperThumb*)comp->data;
    if (!thumb) return;
    int thumb_x = ax + (comp->width - WLLP_THUMB_W) / 2;

    if (ay + comp->height <= g_wllp_view_y || ay >= g_wllp_view_y + g_wllp_view_h) {
        return;
    }

    if (!thumb->load_attempted) {
        Bitmap* cached = thumb_cache_get(thumb->filename);
        if (cached) {
            thumb->thumbnail = cached;
            thumb->load_attempted = TRUE;
        } else if (g_thumbs_loaded_fr >= WLLP_THUMBS_F) {
            is_dirty(TRUE);
            rect_clip(thumb_x, ay + 7, WLLP_THUMB_W, WLLP_THUMB_H, COLOR_BG_DARK);
            wllp_text_clip("loading...", thumb_x + 7, ay + 28, COLOR_TEXT_MUTED);
            wllp_text_clip(thumb->display_name, ax + 8, ay + WLLP_THUMB_H + 13, TEXT_COL_1);
            return;
        } else {
            thumb->load_attempted = TRUE;
            g_thumbs_loaded_fr++;
            thumb->thumbnail = generate_wllp_thumb(thumb->filename);
            thumb_cache_put(thumb->filename, thumb->thumbnail);
        }
    }

        uint32 color = comp->selected ? COLOR_SELECTION_BG : COLOR_BG_LIGHT;

        rect_clip(ax, ay, comp->width, comp->height, color);
        rect_clip(ax, ay, comp->width, 1, BORDER_COL);
        rect_clip(ax, ay + comp->height - 1, comp->width, 1, BORDER_COL);
        rect_clip(ax, ay, 1, comp->height, BORDER_COL);
        rect_clip(ax + comp->width - 1, ay, 1, comp->height, BORDER_COL);

    if (thumb && thumb->thumbnail) {
        rect_clip(thumb_x - 1, ay + 6, WLLP_THUMB_W + 2, WLLP_THUMB_H + 2, BORDER_COL);
        wllp_bmp_clip(thumb->thumbnail, thumb_x, ay + 7);
    } else {
        rect_clip(thumb_x, ay + 7, WLLP_THUMB_W, WLLP_THUMB_H, COLOR_BG_DARK);
        wllp_text_clip("no preview", thumb_x + 7, ay + 28, COLOR_TEXT_MUTED);
    }
        wllp_text_clip(thumb->display_name, ax + 8, ay + WLLP_THUMB_H + 13, TEXT_COL_1);
}


static void on_wllp_click(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x; (void)rel_y;
    char* filename = (char*)comp->appdata;
    if (filename) {
        set_wllp(filename);
        
        if (comp->parent) {
            for (int i = 0; i < comp->parent->child_count; i++) {
                comp->parent->children[i]->selected = FALSE;
            }
        }
        comp->selected = TRUE;
        
        is_dirty(TRUE);
    }
}

static PON_Comp* wllp_rect(int x, int y, int width, const char* filename) {
    PON_Comp* card = PON_summon(COMP_BUTTON, x, y, width, WLLP_CARD_H);
    if (!card) return NULL;

    WallpaperThumb* thumb = (WallpaperThumb*)kmalloc(sizeof(WallpaperThumb));
    if (!thumb) {
        kfree(card);
        return NULL;
    }

    strcpy(thumb->filename, filename);
    san_name(thumb->display_name, filename, sizeof(thumb->display_name));
    thumb->thumbnail = NULL;
    thumb->load_attempted = FALSE;
    card->data = thumb;
    card->destroy = destroy_wllp_thumb;
    card->draw = wllp_card;
    card->on_click = on_wllp_click;
    card->appdata = (void*)filename;

    return card;
}

static BOOL is_wllp_f(const char* filename) {
    if (!filename) return FALSE;
    const char* extension = strrchr(filename, '.');
    if (!extension) return FALSE;
    return strcmp(extension, ".BMP") == 0 || strcmp(extension, ".bmp") == 0 ||
           strcmp(extension, ".PNG") == 0 || strcmp(extension, ".png") == 0 ||
           strcmp(extension, ".WAH") == 0 || strcmp(extension, ".wah") == 0;
}

static void prefs_layout(PrefsData* data, Window* win) {
    PON_Comp* root = data->root;
    int width = win->width - 8 - 2 * WIN_BORDER;
    int height = win->height - 8 - TITLEBAR_H - 2 * WIN_BORDER;
    if (root->width == width && root->height == height) return;
    root->width = width;
    root->height = height;

    PrefsPage page = data->stack_depth ? data->stack[data->stack_depth - 1] : PAGE_ABOUT;
    int column = 0;
    int card_width = (width - 2 * PADDING - 6) / 2;
    if (card_width < WLLP_CARD_W) card_width = WLLP_CARD_W;
    for (int i = 0; i < root->child_count; i++) {
        PON_Comp* child = root->children[i];
        if (page == PAGE_WALLPAPER && child->draw == wllp_card) {
            child->width = card_width;
            child->x = PADDING + column * (card_width + 6);
            column = 1 - column;
        } else if (child->draw == headerP || (page == PAGE_ABOUT && child->type == COMP_BUTTON)) {
            child->width = width - 2 * PADDING;
            if (page != PAGE_ABOUT) {
                for (int j = 0; j < child->child_count; j++) {
                    PON_Comp* item = child->children[j];
                    if (item->on_click == on_nav_back) item->x = child->width - 40;
                    else if (item->type == COMP_TEXT) item->width = child->width - 55;
                }
            }
            if (page == PAGE_SYSTECH && data->disk_meter) {
                PON_Comp* meter = data->disk_meter;
                meter->width = width - 4 * PADDING;
                if (meter->child_count && data->disk_total_bytes) {
                    int fill = (int)((data->disk_used_bytes * (uint64)meter->width) / data->disk_total_bytes);
                    meter->children[0]->width = fill > meter->width ? meter->width : fill;
                }
            }
        } else if (page == PAGE_SYSPREFS &&
                   (child->on_click == on_toggle_perf_widget || child->on_click == on_toggle_canon)) {
            child->width = width - 4 * PADDING + 4;
        }
    }

    int max_scroll = PON_get_content_height(root) - height + PADDING;
    if (max_scroll < 0) max_scroll = 0;
    if (root->scroll_y > max_scroll) root->scroll_y = max_scroll;
}

static void render_prefs(Window* win) {
    if (!win) return;

    Process* p = get_process(win->pid);
    if (!p) return;

    PrefsData* app_data = (PrefsData*)p->data;
    if (!app_data || !app_data->root) return;
    prefs_layout(app_data, win);

    int content_x = win->x + WIN_BORDER;
    int content_y = win->y + TITLEBAR_H + WIN_BORDER;
    int content_w = win->width - (2 * WIN_BORDER);
    int content_h = win->height - TITLEBAR_H - 2 * WIN_BORDER;
    int viewport_x = content_x + app_data->root->x;
    int viewport_y = content_y + app_data->root->y;
    int viewport_w = app_data->root->width;
    int viewport_h = app_data->root->height;
    
    rect(content_x, content_y, content_w, content_h, COLOR_BG_DARK);
    g_wllp_view_x = viewport_x;
    g_wllp_view_w = viewport_w;
    g_wllp_view_y = viewport_y + 12;
    g_wllp_view_h = viewport_h - 24;
    if (g_wllp_view_h < 1) g_wllp_view_h = 1;
    g_thumbs_loaded_fr = 0;

    set_clip(viewport_x, viewport_y, viewport_w, viewport_h);
    PON_render(app_data->root, content_x, content_y);
    reset_clip();

    int content_total_h = PON_get_content_height(app_data->root);
    if (content_total_h > app_data->root->height) { // scrollbar
        int sb_w = 12;
        int sb_x = content_x + content_w - sb_w - 2;
        int sb_y = content_y + 2;
        int sb_h = content_h - 8;

        rect(sb_x, sb_y, sb_w, sb_h, COLOR_BG_MEDIUM);

        int thumb_h = (sb_h * app_data->root->height) / content_total_h;
        if (thumb_h < 20) thumb_h = 20;
        if (thumb_h > sb_h) thumb_h = sb_h;

        int max_scroll = content_total_h - app_data->root->height + PADDING;
        int thumb_y = sb_y + (app_data->root->scroll_y * (sb_h - thumb_h)) / max_scroll;

        rect(sb_x + 2, thumb_y + 2, sb_w - 4, thumb_h - 4, ACCENT_MAIN);
    }
}

static void pref_m_down(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    if (!p) return;
    PrefsData* app_data = (PrefsData*)p->data;
    if (!app_data || !app_data->root) return;

    int content_total_h = PON_get_content_height(app_data->root);
    if (content_total_h > app_data->root->height) {
        int content_w = win->width - (2 * WIN_BORDER);
        int sb_w = 12;
        int sb_x = content_w - sb_w - 2;

        if (x >= sb_x && x < sb_x + sb_w) {
            app_data->scrollbar_dragging = TRUE;
            app_data->drag_y_start = y;
            app_data->scroll_start_y = app_data->root->scroll_y;
            return;
        }
    }

    PON_Comp* current_root = app_data->root;
    if (handle_mouse(current_root, win->x + WIN_BORDER,
                     win->y + TITLEBAR_H + WIN_BORDER,
                     win->x + WIN_BORDER + x,
                     win->y + TITLEBAR_H + WIN_BORDER + y,
                     PON_MOUSE_DOWN)) {
        is_dirty(TRUE);
    }
    proc_defer_free(app_data);
}

static void m_up(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    if (!p) return;
    PrefsData* app_data = (PrefsData*)p->data;
    if (!app_data || !app_data->root) return;

    if (app_data->scrollbar_dragging) {
        app_data->scrollbar_dragging = FALSE;
        return;
    }

    PON_Comp* current_root = app_data->root;
    if (handle_mouse(current_root, win->x + WIN_BORDER,
                     win->y + TITLEBAR_H + WIN_BORDER,
                     win->x + WIN_BORDER + x,
                     win->y + TITLEBAR_H + WIN_BORDER + y,
                     PON_MOUSE_UP)) {
        is_dirty(TRUE);
    }
    proc_defer_free(app_data);
}

static void m_move(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    if (!p) return;
    PrefsData* app_data = (PrefsData*)p->data;
    if (!app_data || !app_data->root) return;

    if (app_data->scrollbar_dragging) {
        int dy = y - app_data->drag_y_start;
        int content_h = app_data->root->height;
        int content_total_h = PON_get_content_height(app_data->root);
        int sb_h = win->height - TITLEBAR_H - 2 * WIN_BORDER - 8;
        
        int thumb_h = (sb_h * content_h) / content_total_h;
        if (thumb_h < 20) thumb_h = 20;
        if (thumb_h > sb_h) thumb_h = sb_h;

        int max_scroll = content_total_h - content_h + PADDING;
        int travel = sb_h - thumb_h;
        int scroll_move = travel > 0 ? (dy * max_scroll) / travel : 0;
        app_data->root->scroll_y = app_data->scroll_start_y + scroll_move;

        if (max_scroll < 0) max_scroll = 0;
        if (app_data->root->scroll_y < 0) app_data->root->scroll_y = 0;
        if (app_data->root->scroll_y > max_scroll) app_data->root->scroll_y = max_scroll;

        is_dirty(TRUE);
        return;
    }

    PON_Comp* current_root = app_data->root;
    if (handle_mouse(current_root, win->x + WIN_BORDER,
                     win->y + TITLEBAR_H + WIN_BORDER,
                     win->x + WIN_BORDER + x,
                     win->y + TITLEBAR_H + WIN_BORDER + y,
                     PON_MOUSE_MOVE)) {
        is_dirty(TRUE);
    }
    proc_defer_free(app_data);
}

static void cleanup(Window* win) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (p) {
        if (p->wllp_images) {
            if (p->wllp_images->entries) {
                kfree(p->wllp_images->entries);
            }
            kfree(p->wllp_images);
            p->wllp_images = NULL;
        }
        PrefsData* app_data = (PrefsData*)p->data;
        if (app_data) {
            if (app_data->root) PON_free(app_data->root);
            if (app_data->root_to_free) PON_free(app_data->root_to_free);
            kfree(app_data);
            p->data = NULL;
        }
    }
}

static void headerP(PON_Comp* comp, int ax, int ay) {
    PON_Panel_d* data = (PON_Panel_d*)comp->data;
    rect(ax, ay, comp->width, comp->height, data->color);
}

static void on_scroll(Window* win, int delta) {
    Process* p = get_process(win->pid);
    if (!p) return;
    PrefsData* app_data = (PrefsData*)p->data;
    if (!app_data || !app_data->root) return;

    app_data->root->scroll_y += delta * 16;

    int content_h = PON_get_content_height(app_data->root);
    int visible_h = app_data->root->height;
    int max_scroll = content_h - visible_h + PADDING;
    if (max_scroll < 0) max_scroll = 0;

    if (app_data->root->scroll_y < 0) app_data->root->scroll_y = 0;
    if (app_data->root->scroll_y > max_scroll) app_data->root->scroll_y = max_scroll;

    is_dirty(TRUE);
}

static void key_scroll(Window* win, unsigned int key) {
    if (key == '`') on_scroll(win, -15);
    else if (key == '|') on_scroll(win, 15);
}

static uint32 s=0x12345678;

static uint32 r(void){
    s^=s<<13; s^=s>>17; s^=s<<5;
    return s;
}

const char *gacha(const char **a, int n) {
    int i, rare_idx[128], norm_idx[128];
    int rare_n = 0, norm_n = 0;

    for (i = 0; i < n && i < 128; i++) {
        if (a[i][0] == '*') rare_idx[rare_n++] = i;
        else norm_idx[norm_n++] = i;
    }

    if (rare_n && r() < 35130832u) return a[rare_idx[r() % rare_n]] + 1;
    if (norm_n) return a[norm_idx[r() % norm_n]];

    return n > 0 ? a[0] : "";
}

static void page_about(Window* win, PrefsData* app_data) {
    (void)win;
    int y_cursor = PADDING;

    const char* gacha_lines[] = {
        "magic num: 0x81800144",
        "ROCK IN!",
        ":D",
        "gacha_lines[] !!",
        "zero bloatware!",
        "well, here we are again!",
        "CODE 81800",
        "*lucky pebble~"
    };

    PON_Comp* about = PANEL(PADDING, y_cursor, app_data->root->width - (2 * PADDING), 90, COLOR_BG_LIGHT);
    if (about) {
        about->draw = headerP;
        PON_child(app_data->root, about);

        PON_Comp* t1 = TEXT(15, 10, "*kOSeki v3.67*", TEXT_COL_1);
        if (t1) PON_child(about, t1);
        PON_Comp* t2 = TEXT(15, 30, "The unofficial Biboo OS", TEXT_COL_2);
        if (t2) PON_child(about, t2);
        PON_Comp* t3 = TEXT(15, 50, "by easybuttondev", COLOR_TEXT_MUTED);
        if (t3) PON_child(about, t3);
        PON_Comp* t4 = TEXT(15, 70, gacha(gacha_lines, sizeof(gacha_lines)/sizeof(gacha_lines[0])), COLOR_ACCENT_HOVER);
        if (t4) PON_child(about, t4);
        y_cursor += 90 + PADDING;
    }

    struct {
        const char* text;
        event_cb_t action;
    } navstuffs[] = {
        { "SYSTEM >", on_nav_sysprefs },
        { "WALLPAPERS >", on_nav_wllp },
        { "SPECS >", on_nav_systech }
    };

    size_t nav_cnt = sizeof(navstuffs)/sizeof(navstuffs[0]);
    for (size_t i = 0; i < nav_cnt; i++) {
        PON_Comp* btn = BUTTON(
            PADDING,
            y_cursor,
            app_data->root->width - (2 * PADDING),
            ITEM_HEIGHT + 4,
            navstuffs[i].text,
            navstuffs[i].action
        );

        if (btn) {
            PON_child(app_data->root, btn);
            y_cursor += ITEM_HEIGHT + 4 + PADDING;
        }
    }
}

extern int g_mouse_sens;
extern int g_timezone_ofs;
extern BOOL g_draw_perf_widget;
static PON_Comp* g_sens_field = NULL;

static void save_prefs(void) {
    int failed = 0;
    if (config_save_int("mouse_sens", g_mouse_sens) != 0) failed = 1;
    if (config_save_int("timezone", g_timezone_ofs) != 0) failed = 1;
    if (config_save_int("idle_secs", idle_secs) != 0) failed = 1;
    if (failed) kprint("[preferences] failed to persist one or more system settings\n");
}

static void on_toggle_perf_widget(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x;
    (void)rel_y;

    PON_Button_d* button = (PON_Button_d*)comp->data;
    BOOL enabled = !g_draw_perf_widget;
    char* label = strdup(enabled ? "HIDE PERFORMANCE INFO" : "SHOW PERFORMANCE INFO");
    if (!label) {
        kprint("[preferences] failed to update performance widget toggle\n");
        return;
    }

    if (!button) {
        kfree(label);
        kprint("[preferences] performance widget toggle has no button data\n");
        return;
    }

    if (button->label) kfree(button->label);
    button->label = label;
    comp->selected = enabled;
    g_draw_perf_widget = enabled;

    if (config_save_int("draw_perf_widget", enabled) != 0)
        kprint("[preferences] failed to persist performance widget setting\n");
    is_dirty(TRUE);
}

static void on_toggle_canon(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x;
    (void)rel_y;

    PON_Button_d* button = (PON_Button_d*)comp->data;
    BOOL enabled = !win_sink_on();
    char* label = strdup(enabled ? "CANON BIBOO: ON" : "CANON BIBOO: OFF");
    if (!label) {
        kprint("[preferences] failed to update Biboo window-squish toggle\n");
        return;
    }

    if (!button) {
        kfree(label);
        kprint("[preferences] Biboo window-squish toggle has no button data\n");
        return;
    }

    if (button->label) kfree(button->label);
    button->label = label;
    comp->selected = enabled;
    set_win_sink(enabled);

    if (config_save_int("beebs_sink_win", enabled) != 0)
        kprint("[preferences] failed to persist Biboo window-squish setting\n");
    is_dirty(TRUE);
}

static int clamp_sens(int v) {
    if (v < 50) return 50;
    if (v > 150) return 150;
    return v;
}

static int satoi(const char* s) {
    int v = 0, neg = 0;
    if (!s) return 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

typedef struct {
    const char* label;
    int* value;
    int min_v, max_v, step;
} StepperRow;

static void column_stepper(PON_Comp* parent, int x, int* y_cursor, int row_h, int field_w, int gap, const StepperRow* rows, int count, Stepper* bindings) {
    int max_label_w = 0;
    for (int i = 0; i < count; i++) {
        int w = (int)strlen(rows[i].label) * 11;
        if (w > max_label_w) max_label_w = w;
    }

    int stepper_x = x + max_label_w + gap + 32;

    for (int i = 0; i < count; i++) {
        PON_Comp* label = TEXT(x, *y_cursor + 4, rows[i].label, TEXT_COL_2);
        if (label) PON_child(parent, label);

        STEPPER(parent, stepper_x, *y_cursor, row_h, field_w, rows[i].value, rows[i].min_v, rows[i].max_v, rows[i].step, &bindings[i]);
        bindings[i].on_change = save_prefs;

        *y_cursor += row_h + PADDING;
    }
}

static void page_sysprefs(Window* win, PrefsData* app_data) {
    int y_cursor = PADDING;

    PON_Comp* header = PANEL(PADDING, y_cursor, app_data->root->width - (2 * PADDING), 40, COLOR_BG_LIGHT);
    if (header) {
        header->draw = headerP;
        PON_child(app_data->root, header);

        PON_Comp* header_text = TEXT(15, 10, "*SYSTEM*", TEXT_COL_1);
        if (header_text) {
            header_text->width = header->width - 55;
            header_text->height = 16;
            PON_child(header, header_text);
        }

        PON_Comp* back_btn = BUTTON(header->width - 40, 8, 36, ITEM_HEIGHT, "<", on_nav_back);
        if (back_btn) PON_child(header, back_btn);

        y_cursor += 40 + PADDING;
    }

    int row_h = ITEM_HEIGHT;
    int field_w = 50;
    int gap = 6;

    //idk what else to add, so i will put a stepper group here first
    static Stepper prefs_bindings[3];
    static const StepperRow prefs_rows[] = {
        { "SPEED OF BAE", &g_mouse_sens, 50, 150, 25 },
        { "TIME ZONE", &g_timezone_ofs, -12, 12, 1 },
        { "SLEEP AFTER", &idle_secs, 0, 60, 1 },
    };

    column_stepper(app_data->root, PADDING * 2, &y_cursor, row_h, field_w, gap, prefs_rows, 3, prefs_bindings);

    PON_Comp* perf_widget = BUTTON(PADDING * 2, y_cursor, app_data->root->width - (4 * PADDING) + 4, row_h, 
                                   g_draw_perf_widget ? "HIDE PERFORMANCE INFO" : "SHOW PERFORMANCE INFO", 
                                   on_toggle_perf_widget
    );
    if (perf_widget) {
        perf_widget->selected = g_draw_perf_widget;
        PON_child(app_data->root, perf_widget);
        y_cursor += row_h + PADDING;
    }

    PON_Comp* biboo_squash = BUTTON(PADDING * 2, y_cursor, app_data->root->width - (4 * PADDING) + 4, row_h,
                                    win_sink_on() ? "CANON BIBOO: ON" : "CANON BIBOO: OFF", 
                                    on_toggle_canon
    );
    if (biboo_squash) {
        biboo_squash->selected = win_sink_on();
        PON_child(app_data->root, biboo_squash);
    }
}

extern char* g_wllp_path;

static void page_wllp(Window* win, PrefsData* app_data) {
    int y_cursor = PADDING;
    int column = 0;
    int card_gap = 6;
    int card_width = (app_data->root->width - (2 * PADDING) - card_gap) / 2;
    if (card_width < WLLP_CARD_W) card_width = WLLP_CARD_W;
    
    PON_Comp* header = PANEL(PADDING, y_cursor, app_data->root->width - (2 * PADDING), 40, COLOR_BG_LIGHT);
    if (header) {
        header->draw = headerP;
        PON_child(app_data->root, header);

        PON_Comp* header_text = TEXT(15, 10, "*WALLPAPERS*", TEXT_COL_1);
        if (header_text) {
            header_text->width = header->width - 55;
            header_text->height = 16;
            PON_child(header, header_text);
        }
        
        PON_Comp* back_btn = BUTTON(header->width - 40, 8, 36, ITEM_HEIGHT, "<", on_nav_back);
        if (back_btn) PON_child(header, back_btn);

        y_cursor += 40 + PADDING;
    }

    Process* p = get_process(win->pid);
    if (p && p->wllp_images) {
        for (uint32 i = 0; i < p->wllp_images->count; i++) {
            FAT_FileEntry* entry = &p->wllp_images->entries[i];
            if (is_wllp_f(entry->name)) {
                int card_x = PADDING + column * (card_width + card_gap);
                PON_Comp* card = wllp_rect(card_x, y_cursor, card_width, entry->name);
                if (card) {
                    if (g_wllp_path && strstr(g_wllp_path, entry->name)) {
                        card->selected = TRUE;
                    }
                    PON_child(app_data->root, card);
                    column++;
                    if (column >= 2) {
                        column = 0;
                        y_cursor += WLLP_CARD_H + 4;
                    }
                }
            }
        }
    }
    if (column != 0) y_cursor += WLLP_CARD_H + 4;
}

static void page_systech(Window* win, PrefsData* app_data) {
    int y_cursor = PADDING;
    
    PON_Comp* header = PANEL(PADDING, y_cursor, app_data->root->width - (2 * PADDING), 40, COLOR_BG_LIGHT);
    if (header) {
        header->draw = headerP;
        PON_child(app_data->root, header);

        PON_Comp* header_text = TEXT(15, 10, "*SPECS*", TEXT_COL_1);
        if (header_text) {
            header_text->width = header->width - 55;
            header_text->height = 16;
            PON_child(header, header_text);
        }
        
        PON_Comp* back_btn = BUTTON(header->width - 40, 8, 36, ITEM_HEIGHT, "<", on_nav_back);
        if (back_btn) PON_child(header, back_btn);

        y_cursor += 40 + PADDING;
    }

    uint32 total_blocks = pmm_get_max_blocks();
    uint32 used_blocks = pmm_get_used_blocks();
    uint32 total_mem_mb = total_blocks / 256;
    uint32 used_mem_mb = used_blocks / 256;
    uint32 free_mem_mb = total_mem_mb - used_mem_mb;

    char mem_str[64], mem_uf_str[64];
    sprintf(mem_str, "RAM: %u MB", total_mem_mb);
    sprintf(mem_uf_str, "(%u MB used | %u MB free)", used_mem_mb, free_mem_mb);
    
    PON_Comp* mem_text = TEXT(PADDING * 2, y_cursor, mem_str, TEXT_COL_1);
    if (mem_text) PON_child(app_data->root, mem_text);
    y_cursor += ITEM_HEIGHT;

    PON_Comp* mem_uf_text = TEXT(PADDING * 2, y_cursor, mem_uf_str, COLOR_ACCENT_HOVER);
    if (mem_uf_text) PON_child(app_data->root, mem_uf_text);
    y_cursor += ITEM_HEIGHT;

    y_cursor += PADDING - 4;

    PON_Comp* disk_header = TEXT(PADDING * 2, y_cursor, "*Storage Devices*", TEXT_COL_1);
    if (disk_header) PON_child(app_data->root, disk_header);
    y_cursor += ITEM_HEIGHT;

    for (int i = 0; i < MAXIMUM_IDE_DEVICES; i++) {
        if (g_ide_devices[i].reserved) {
            char disk_str[128];
            uint32 disk_size_mb = g_ide_devices[i].size / 2048; // sectors * 512 / 1024 / 1024
            sprintf(disk_str, " - %s (%u MB)", g_ide_devices[i].model, disk_size_mb);
            
            PON_Comp* disk_text = TEXT(PADDING * 2, y_cursor, disk_str, COLOR_JEM);
            if (disk_text) PON_child(app_data->root, disk_text);
            y_cursor += ITEM_HEIGHT;
        }
    }

    y_cursor += PADDING / 2;

    uint64 total_disk_bytes = (uint64)g_ide_devices[0].size * 512;
    uint64 free_disk_bytes = fat_get_free_space();
    uint64 used_disk_bytes = total_disk_bytes - free_disk_bytes;

    int meter_w = app_data->root->width - (4 * PADDING);
    int meter_h = 8;
    PON_Comp* meter_bg = PANEL(PADDING * 2, y_cursor, meter_w, meter_h, COLOR_BG_DARK);
    if (meter_bg) {
        PON_child(app_data->root, meter_bg);
        app_data->disk_meter = meter_bg;
        app_data->disk_used_bytes = used_disk_bytes;
        app_data->disk_total_bytes = total_disk_bytes;
        int fill_w = (int)((used_disk_bytes * (uint64)meter_w) / total_disk_bytes);
        if (fill_w > meter_w) fill_w = meter_w;

        PON_Comp* meter_fill = PANEL(0, 0, fill_w, meter_h, COLOR_JEM);
        if (meter_fill) PON_child(meter_bg, meter_fill);
        y_cursor += meter_h + PADDING;
    }

    char usage_str[64];
    uint32 used_mb = (uint32)(used_disk_bytes / (1024 * 1024));
    uint32 total_mb = (uint32)(total_disk_bytes / (1024 * 1024));
    sprintf(usage_str, "%u MB / %u MB", used_mb, total_mb);
    PON_Comp* usage_text = TEXT(meter_w - strlen(usage_str) * 9, y_cursor - 6, usage_str, COLOR_TEXT_MUTED);
    if (usage_text) PON_child(app_data->root, usage_text);
}

static void nav_to(int pid, PrefsPage page, BOOL push) {
    Process* p = get_process(pid);
    if (!p) return;
    PrefsData* app_data = (PrefsData*)p->data;
    if (!app_data) return;

    Window* win = get_win_by_pid(pid);
    if (!win) return;

    if (app_data->root) {
        if (app_data->root_to_free) {
            PON_free(app_data->root_to_free);
            app_data->root_to_free = NULL;
        }
        app_data->root_to_free = app_data->root;
        app_data->root = NULL;
    }

    if (push && app_data->stack_depth < MAX_STACK) {
        app_data->stack[app_data->stack_depth++] = page;
    }

    app_data->root = PANEL(4, 4, win->width - 8 - (2 * WIN_BORDER), win->height - 8 - TITLEBAR_H - 2 * WIN_BORDER, COLOR_BG_MEDIUM);
    app_data->disk_meter = NULL;
    
    switch(page) {
        case PAGE_ABOUT: page_about(win, app_data); break;
        case PAGE_WALLPAPER: page_wllp(win, app_data); break;
        case PAGE_SYSTECH: page_systech(win, app_data); break;
        case PAGE_SYSPREFS: page_sysprefs(win, app_data); break;
    }

    is_dirty(TRUE);
}

static void launch_prefs_page(PrefsPage initial_page) {
    Process* p = create_process("sysprefs");
    if (!p) return;

    PrefsData* app_data = (PrefsData*)kmalloc(sizeof(PrefsData));
    if (!app_data) {
        cleanup_process(p->pid);
        return;
    }
    memset(app_data, 0, sizeof(PrefsData));
    p->data = (char*)app_data;

    FAT_dirent* dir_entry = fat_find_file("/SYSTEM/wllp/");
    if (dir_entry) {
        uint32 cluster = (dir_entry->FirstClusterHigh << 16) | dir_entry->FirstClusterLow;
        p->wllp_images = fat_get_dir_ls(cluster);
        kfree(dir_entry);
    }

    Window* w = window(p->pid, "Preferences", -1, -1, 320, 250);
    if (!w) {
        cleanup(NULL);
        cleanup_process(p->pid);
        return;
    }

    //w->min_width = 320;
    //w->min_height = 240;
    w->content_renderer = render_prefs;
    w->on_click = NULL;
    w->on_mouse_down = pref_m_down;
    w->on_mouse_up = m_up;
    w->on_mouse_move = m_move;
    w->on_scroll = on_scroll;
    w->on_key_press = key_scroll;
    w->on_close = cleanup;

    if (initial_page != PAGE_ABOUT) {
        app_data->stack[0] = PAGE_ABOUT;
        app_data->stack_depth = 1;
    }
    nav_to(p->pid, initial_page, TRUE);

    is_dirty(TRUE);
}

void launch_prefs(char* page) {
    PrefsPage prefs_page = PAGE_ABOUT;
    if (page) {
        const char* valid_pages[] = {
            "PAGE_ABOUT",
            "PAGE_WALLPAPER",
            "PAGE_SYSTECH",
            "PAGE_SYSPREFS"
        };
        if (page) {
            for (int i = 0; i < sizeof(valid_pages)/sizeof(valid_pages[0]); i++) {
                if (strcmp(page, valid_pages[i]) == 0) {
                    prefs_page = (PrefsPage)i;
                    break;
                }
            }
        }
    }
    launch_prefs_page(prefs_page);
}

void preload_thumbnails() {
    FAT_dirent* dir_entry = fat_find_file("/SYSTEM/wllp/");
    if (!dir_entry) return;

    uint32 cluster = (dir_entry->FirstClusterHigh << 16) | dir_entry->FirstClusterLow;
    FAT_DirList* files = fat_get_dir_ls(cluster);
    kfree(dir_entry);
    if (!files) return;

    for (uint32 i = 0; i < files->count; i++) {
        if (g_thumb_cache_count >= MAX_CACHED_THUMBS) break;

        FAT_FileEntry* entry = &files->entries[i];
        if (!is_wllp_f(entry->name)) continue;
        if (thumb_cache_get(entry->name)) continue;

        Bitmap* thumbnail = generate_wllp_thumb(entry->name);
        thumb_cache_put(entry->name, thumbnail);
    }

    if (files->entries) kfree(files->entries);
    kfree(files);
}