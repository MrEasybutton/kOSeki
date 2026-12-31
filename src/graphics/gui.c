#include "gui.h"
#include "vesa.h"
#include "bmp.h"
#include "kheap.h"
#include "string.h"
#include "graphics.h"
#include "fat32.h"
#include "console.h"
#include "bae.h"
#include "cmos.h"
#include "kernel.h"
#include "kronii.h"
#include "utils.h"
#include "serial.h"
#include "procsys.h"
#include "keyboard.h"
#include "pon.h"
#include "apps/Preferences.h"
#include "apps/CLStudio.h"
#include "apps/GSH.h"
#include "apps/WAHtercolour.h"
#include "kmath.h"
#include "apps/CLStudio.c"
#include "biboo67/biboo67.h"
#include "misc/yeet.h"
#include "misc/guide.h"
#include "misc/config.h"
#include "registry.h"

#define MAX_BUTTONS 20

#define MAX_PANES (MAX_DIVIDERS + 1)
#define SPLIT_MIN_THICC 40
#define SPLIT_HIT_TOL 4
#define SPLIT_FREQ 67
#define SPLIT_AMP 67
#define RESIZE_M 8
#define RESIZE_LEFT 1
#define RESIZE_RIGHT 2
#define RESIZE_TOP 4
#define RESIZE_BOTTOM 8
#define CLAMP(v, min, max) ((v) < (min) ? (min) : ((v) > (max) ? (max) : (v)))

#define BRAIN_TICKS 67
#define g_refresh_hz (g_timer_hz ? g_timer_hz : BRAIN_TICKS)

extern char* fat_read_file(char* fpath);
extern char* g_wllp_data;
extern int g_wllp_width;
extern int g_wllp_height;
extern int g_wallpaper_row_padded; 
extern int CLOCK_X, CLOCK_Y;
extern uint32 *g_back_buffer;
extern uint32_t timer_ticks;
extern uint32 g_timer_hz;

static uint32 g_render_fps = 0;
static uint32 g_rendered_frames = 0;
static uint32 g_render_fps_start_tick = 0;
static BOOL g_render_fps_started = FALSE;

BOOL g_draw_perf_widget = TRUE;

static void record_render_frame(void) {
    uint32 now = timer_ticks;
    uint32 hz = g_refresh_hz;

    if (!g_render_fps_started) {
        g_render_fps_start_tick = now;
        g_render_fps_started = TRUE;
    }

    g_rendered_frames++;
    uint32 elapsed = now - g_render_fps_start_tick;
    if (elapsed >= hz) {
        g_render_fps = (g_rendered_frames * hz) / elapsed;
        g_rendered_frames = 0;
        g_render_fps_start_tick = now;
    }
}

static void draw_perf_widget(void) {
    if (!g_draw_perf_widget) return;

    uint32 heap_used_kb = kheap_get_allocated_bytes() / 1024;
    uint32 heap_total_kb = ((uint32)g_kheap_end_addr - (uint32)g_kheap_start_addr) / 1024;
    double heap_perc = 0.0;
    if (heap_total_kb > 0) heap_perc = (double)heap_used_kb / heap_total_kb * 100.0;

    char stats[64];
    snprintf(stats, sizeof(stats), "CPU %u%% MEM %.1f%% FPS %u", cpu_usage(), heap_perc, g_render_fps);
    rect(0, 37, strlen(stats) * 11 + 16, 28, RGBA(0, 0, 0, 180));
    text(stats, 8, 42, RGB(255, 255, 255), FONT_KALNIA, FALSE);
}

BOOL g_force_render = FALSE;
extern BOOL g_yeet_visible;
extern void yeet_close(void);

static icon_button_t* button_list[MAX_BUTTONS];
static int button_count = 0;

static Window* window_list[MAX_WINDOWS];
static int wincount = 0;
static int next_window_id = 0;
static BOOL g_window_switcher_active = FALSE;
static int g_switch_window_ids[MAX_WINDOWS];
static int g_switch_window_count = 0;
static int g_switch_window_index = -1;

static gsh_loc_hit_t g_loc_hitray = NULL;
static gsh_loc_fun_t g_loc_fun = NULL;
static gsh_loc_highlight_t g_loc_highlight = NULL;
static gsh_cancel_t g_loc_cancel = NULL;
static void *g_loc_select = NULL, *g_gsh_ctx = NULL;
static BOOL g_loc_is_clicked = FALSE, g_loc_is_r_clicked = FALSE, g_loc_block_right = FALSE;
static int g_loc_click_idx, g_loc_hover_idx = -1;
static gsh_draw_t g_gsh_draw = NULL;
static gsh_mouse_t g_gsh_mouse = NULL;

static BOOL g_win_mdown = FALSE;
static BOOL g_beebs_mdown = FALSE;

static BOOL g_badges_init = FALSE;
static BOOL g_ita_is_edit = FALSE, g_ita_edit_mdown = FALSE;
static int g_badge_x[12], g_badge_y[12], g_badge_drag = -1, g_drag_ofs_x = 0, g_drag_ofs_y = 0;
static PON_Comp *g_ita_panel = NULL, *g_ita_path_fields[4] = { NULL, NULL, NULL, NULL }, *g_ita_confstat = NULL;
static void ita_handle_edits(void), ita_init_edit(void), ita_load_spr(void), ita_free_spr(void);

void gui_gsh_init(gsh_draw_t d, gsh_mouse_t m, void* c) {
    g_gsh_draw = d; g_gsh_mouse = m; g_gsh_ctx = c;
    is_bg_dirty(TRUE);
}

void gui_gsh_clear(void* c) {
    if (g_gsh_ctx != c) return;
    g_gsh_draw = NULL; g_gsh_mouse = NULL; g_gsh_ctx = NULL;
    is_bg_dirty(TRUE);
}

uint8 g_curr_r = 140, g_curr_g = 90, g_curr_b = 200;

static preloaded_t* g_close_icon = NULL;
static preloaded_t* g_expand_icon = NULL;
static int g_icon_preload_idx = 0;
static PON_Comp* desktop_menu = NULL;
static BOOL req_close_menu = FALSE;
static BOOL menu_mouse_down = FALSE;

static void draw_icon_label(icon_button_t* btn);

static void launch_prefs_dt(char* page) { //dogshit workaround
    uint8 prev_r = g_curr_r;
    uint8 prev_g = g_curr_g;
    uint8 prev_b = g_curr_b;
    uint8 prefs_r = 195, prefs_g = 180, prefs_b = 225;
    preloaded_t* prefs_icon = preload_bmp("SYSTEM/prf-ic.bmp");

    if (prefs_icon) {
        sample_icn(prefs_icon->pixel_data, prefs_icon->width, prefs_icon->height, 
                   prefs_icon->row_padded,
                   &prefs_r, &prefs_g, &prefs_b);
        free_preloaded_bmp(prefs_icon);
    }

    g_curr_r = prefs_r;
    g_curr_g = prefs_g;
    g_curr_b = prefs_b;
    launch_prefs(page);
    g_curr_r = prev_r;
    g_curr_g = prev_g;
    g_curr_b = prev_b;
}

static void desktop_req_wllp(PON_Comp* comp, int rel_x, int rel_y) {
    (void)comp; (void)rel_x; (void)rel_y;
    launch_prefs_dt("PAGE_WALLPAPER");
    req_close_menu = TRUE;
}

static void desktop_req_about(PON_Comp* comp, int rel_x, int rel_y) {
    (void)comp; (void)rel_x; (void)rel_y;
    launch_prefs_dt("PAGE_ABOUT");
    req_close_menu = TRUE;
}

static void close_desktop_menu(void) {
    menu_mouse_down = FALSE;
    req_close_menu = FALSE;
    if (desktop_menu) {
        PON_free(desktop_menu);
        desktop_menu = NULL;
        is_dirty(TRUE);
    }
}

void sample_icn(const char* pixel_data, int width, int height, int row_padded, uint8* out_r, uint8* out_g, uint8* out_b) {
    *out_r = 195; *out_g = 180; *out_b = 225;
    if (!pixel_data || width <= 0 || height <= 0 || row_padded <= 0) return;

    int sx = ((width / 5) ? (width / 5) : 1) * 3;
    int sy = (height / 5) ? (height / 5) : 1;
    uint32 r_sum = 0, g_sum = 0, b_sum = 0;
    int samples = 0;

    for (int y = 0; y < height; y += sy) {
        const char* row = pixel_data + (height - 1 - y) * row_padded;
        for (int x = 0; x < width * 3; x += sx) {
            uint8 pb = row[x], pg = row[x + 1], pr = row[x + 2];
            int lo = pr < pg ? pr : pg;
            lo = lo < pb ? lo : pb;
            int hi = pr > pg ? pr : pg;
            hi = hi > pb ? hi : pb;
            if (hi - lo < 20) continue;
            r_sum += pr; g_sum += pg; b_sum += pb;
            samples++;
        }
    }

    if (samples) {
        *out_r = r_sum / samples;
        *out_g = g_sum / samples;
        *out_b = b_sum / samples;
    }
}

#define HELP_BTN_GAP 6

static BOOL help_btn_rect(const Window* win, int* x, int* y, int* s) {
    const FontInfo* f = get_font_info(FONT_KALNIA);
    if (!f) return FALSE;

    const char* title = win->title ? win->title : "Untitled";
    int title_x = win->x + WIN_BORDER + 5;
    int title_w = (int)strlen(title) * (f->width + 1);

    *s = TITLEBAR_H - 4;
    *x = title_x + title_w + HELP_BTN_GAP;
    *y = win->y + WIN_BORDER + 2;

    int buttons_x = win->x + win->width - TITLEBAR_H - WIN_BORDER + 2;
    if (win->min_width > 0 && win->min_height > 0) buttons_x -= TITLEBAR_H;
    return *x + *s + 6 <= buttons_x;
}
#define ICON_STORE_SIZE 64

static void load_icon_data(icon_button_t* btn) {
    if (!btn || !btn->icon_path || btn->icon_pixel_data) return;

    char *bmp_data = fat_read_file(btn->icon_path);
    if (!bmp_data) {
        kprint("[GUI] icon read failed: %s\n", btn->icon_path);
        return;
    }

    BMP_FILE_H *fh = (BMP_FILE_H *)bmp_data;
    BMP_INFO_H *ih = (BMP_INFO_H *)(bmp_data + sizeof(*fh));

    if (fh->type != 0x4D42 || (ih->bpp != 24 && ih->bpp != 32) ||
        ih->width <= 0 || ih->height <= 0) {
        kprint("[GUI] icon rejected: %s (bpp=%d w=%d h=%d)\n",
               btn->icon_path, (int)ih->bpp, (int)ih->width, (int)ih->height);
        kfree(bmp_data);
        return;
    }

    int sw = ih->width, sh = ih->height;
    int bytes = ih->bpp / 8;
    int src_stride = (sw * bytes + 3) & ~3;
    const uint8* src = (const uint8*)bmp_data + fh->offset;

    int dw = sw < ICON_STORE_SIZE ? sw : ICON_STORE_SIZE;
    int dh = sh < ICON_STORE_SIZE ? sh : ICON_STORE_SIZE;
    int dst_stride = (dw * 3 + 3) & ~3;

    char* dst = (char*)kmalloc(dst_stride * dh);
    if (!dst) {
        kprint("[GUI] icon alloc failed: %s\n", btn->icon_path);
        kfree(bmp_data);
        return;
    }

    for (int dy = 0; dy < dh; dy++) {
        int y0 = dy * sh / dh, y1 = (dy + 1) * sh / dh;
        if (y1 <= y0) y1 = y0 + 1;
        for (int dx = 0; dx < dw; dx++) {
            int x0 = dx * sw / dw, x1 = (dx + 1) * sw / dw;
            if (x1 <= x0) x1 = x0 + 1;

            uint32 b = 0, g = 0, r = 0;
            for (int y = y0; y < y1; y++) {
                const uint8* p = src + y * src_stride + x0 * bytes;
                for (int x = x0; x < x1; x++, p += bytes) {
                    b += p[0]; g += p[1]; r += p[2];
                }
            }
            uint32 n = (uint32)((x1 - x0) * (y1 - y0));
            uint8* d = (uint8*)dst + dy * dst_stride + dx * 3;
            d[0] = (uint8)(b / n);
            d[1] = (uint8)(g / n);
            d[2] = (uint8)(r / n);
        }
    }

    btn->icon_width = dw;
    btn->icon_height = dh;
    btn->icon_row_padded = dst_stride;
    btn->icon_pixel_data = dst;

    sample_icn(btn->icon_pixel_data, dw, dh, dst_stride, &btn->avg_r, &btn->avg_g, &btn->avg_b);

    kfree(bmp_data);
}

static Window* g_dragging_win = NULL;
static Window* g_resizing_win = NULL;
static int g_resize_ofs_x, g_resize_ofs_y;
static int g_resize_edges;
static Window* g_mcapture_win = NULL;
static Window* g_last_mdown_win = NULL;
static int g_last_mdown_x = -1;
static int g_last_mdown_y = -1;
static BOOL g_mdown_titlebar = FALSE;

void button_v(int x, int y, int width, int height, BUTTON_STATE state, uint8 r, uint8 g, uint8 b);
void button(int x, int y, int width, int height, BUTTON_STATE state);
static void notif();
static BOOL notif_active(void);
static void win_eye(void);

BOOL g_screen_dirty = TRUE;
BOOL g_bg_dirty = TRUE;
static BOOL g_full_redraw_requested = TRUE;
static BOOL g_sprite_dirty = FALSE;

BOOL _kb_combo(BOOL* was_pressed, uint8 key1, uint8 key2) {
    BOOL pressed = (kb_is_key_pressed(SCAN_CODE_KEY_ALT) && kb_is_key_pressed(key1) && kb_is_key_pressed(key2));

    if (pressed && !*was_pressed) {
        *was_pressed = TRUE;
        return TRUE;
    }
    if (!pressed) *was_pressed = FALSE;
    return FALSE;
}

static BOOL _kb_split(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_6, SCAN_CODE_KEY_7);
}

static void _toggle_split(void) {
    Window* win = get_active_win();
    if (!win) return;

    if (win->split_panes_is_active) {
        win->split_panes_is_active = FALSE;
    } else {
        win->split_panes_is_active = TRUE;
        if (win->split_count <= 0 && win->split_pos <= 0) {
            int content_w = win->width - (2 * WIN_BORDER);
            if (content_w < SPLIT_MIN_THICC * 2) content_w = SPLIT_MIN_THICC * 2;
            win->split_pos = content_w / 2;
        }
    }

    win->split_dragging = FALSE;
    win->dragging_div_idx = -1;
    win->split_anim_active = FALSE;
    win->split_is_active = FALSE;
    is_dirty(TRUE);
}

static BOOL _kb_pixelate(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_8, SCAN_CODE_KEY_8);
}

static BOOL _kb_guide(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_G, SCAN_CODE_KEY_G);
}

static BOOL _kb_winclose(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_X, SCAN_CODE_KEY_X);
}

static int _kb_wineye(void) {
    static BOOL was_pressed = FALSE;
    BOOL shift_down = kb_is_key_pressed(SCAN_CODE_KEY_LEFT_SHIFT) ||
                      kb_is_key_pressed(SCAN_CODE_KEY_RIGHT_SHIFT);

    if (!kb_is_key_pressed(SCAN_CODE_KEY_ALT) || !kb_is_key_pressed(SCAN_CODE_KEY_TAB)) {
        was_pressed = FALSE;
        return 0;
    }
    if (was_pressed) return 0;
    was_pressed = TRUE;
    return shift_down ? 1 : -1;
}

static BOOL _kb_maximise(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_C, SCAN_CODE_KEY_C);
}

static BOOL _kb_ita(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_Z, SCAN_CODE_KEY_Z);
}

void gui_start_ita(void) {
    g_ita_is_edit = FALSE;
    ita_set_edit(FALSE);
    ita_start();
}

static void _toggle_pixelate(void) {
    Window* win = get_active_win();
    if (!win) return;

    win->pixelate_is_active = !win->pixelate_is_active;
    if (win->pixelate_is_active && win->pixelate_block_size <= 0) {
        win->pixelate_block_size = 4;
    }
    is_dirty(TRUE);
}

static void _apply_pixelate(int content_x, int content_y, int content_w, int content_h, int block_size, int screen_w, int screen_h) {
    if (block_size < 1) block_size = 1;

    for (int by = 0; by < content_h; by += block_size) {
        for (int bx = 0; bx < content_w; bx += block_size) {
            int bw = (bx + block_size <= content_w) ? block_size : content_w - bx;
            int bh = (by + block_size <= content_h) ? block_size : content_h - by;
            
            uint32 r_sum = 0, g_sum = 0, b_sum = 0, n = 0;
            for (int y = 0; y < bh; y++) {
                int sy = content_y + by + y;
                if (sy < 0 || sy >= screen_h) continue;
                for (int x = 0; x < bw; x++) {
                    int sx = content_x + bx + x;
                    if (sx < 0 || sx >= screen_w) continue;
                    uint32 px = g_back_buffer[sy * screen_w + sx];
                    r_sum += (px >> 16) & 0xFF;
                    g_sum += (px >> 8) & 0xFF;
                    b_sum += px & 0xFF;
                    n++;
                }
            }
            if (n == 0) continue;
            uint32 avg = RGB(r_sum / n, g_sum / n, b_sum / n);
            for (int y = 0; y < bh; y++) {
                int sy = content_y + by + y;
                if (sy < 0 || sy >= screen_h) continue;
                for (int x = 0; x < bw; x++) {
                    int sx = content_x + bx + x;
                    if (sx < 0 || sx >= screen_w) continue;
                    g_back_buffer[sy * screen_w + sx] = avg;
                }
            }
        }
    }
}

void g_init() {
    g_close_icon = preload_bmp("SYSTEM/exit-ic.bmp");
    g_expand_icon = preload_bmp("SYSTEM/expd-ic.bmp");
    for (int i = 0; i < MAX_BUTTONS; i++) button_list[i] = NULL;
}

void is_dirty(BOOL dirty) {
    g_screen_dirty = dirty;
    if (dirty) {
        g_full_redraw_requested = TRUE;
        g_sprite_dirty = FALSE;
    }
}

void is_bg_dirty(BOOL dirty) {
    g_bg_dirty = dirty;
    if (dirty) {
        g_screen_dirty = TRUE;
        g_full_redraw_requested = TRUE;
        g_sprite_dirty = FALSE;
    }
}

void gui_sprite_dirty(void) {
    g_screen_dirty = TRUE;
    g_sprite_dirty = TRUE;
}

static void draw_icon_glyph(const icon_button_t* btn) {
    int size = (btn->width < btn->height ? btn->width : btn->height) - 2;
    predraw_bmp_icn(btn->icon_pixel_data, btn->icon_width, btn->icon_height,
                    btn->icon_row_padded,
                    btn->x + (btn->width - size) / 2,
                    btn->y + (btn->height - size) / 2, size, size);
}

void gsh_start_loc(gsh_loc_hit_t hit_test, gsh_loc_fun_t action, gsh_loc_highlight_t highlight, gsh_cancel_t cancel, void* context) {
    extern MOUSE_STATUS g_status;
    if (!hit_test || !action || !highlight || !cancel) {
        kprint("[GUI] location callbacks are not complete, halting picks...\n");
        return;
    }
    g_loc_hitray = hit_test;
    g_loc_fun = action;
    g_loc_highlight = highlight;
    g_loc_cancel = cancel;
    g_loc_select = context;
    g_loc_is_clicked = g_status.left_button;
    g_loc_is_r_clicked = g_status.right_button || g_r_clicked;
    g_loc_click_idx = -1;
    g_loc_hover_idx = -1;
    bae_get_some_help(TRUE);
    is_dirty(TRUE);
}

void cancel_picker(void) {
    BOOL was_active = g_loc_hitray != NULL;
    BOOL clear_highlight = g_loc_hover_idx != -1;
    g_loc_hitray = NULL;
    g_loc_fun = NULL;
    g_loc_highlight = NULL;
    g_loc_cancel = NULL;
    g_loc_select = NULL;
    g_loc_is_clicked = FALSE;
    g_loc_is_r_clicked = FALSE;
    g_loc_click_idx = -1;
    g_loc_hover_idx = -1;
    if (was_active) {
        g_win_mdown = FALSE;
        g_resizing_win = NULL;
        g_mcapture_win = NULL;
        g_last_mdown_win = NULL;
    }
    bae_get_some_help(FALSE);
    if (clear_highlight) is_bg_dirty(TRUE);
    else if (was_active) is_dirty(TRUE);
}

static int _split_gcd(int a, int b) {
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b) { int t = b; b = a % b; a = t; }
    return (a == 0) ? 1 : a;
}

// approx sin(deg)*1000
static int _sinx1000(int deg) {
    deg %= 360;
    if (deg < 0) deg += 360;

    int sign = 1;
    if (deg > 180) { deg -= 180; sign = -1; }

    long num = 4L * deg * (180 - deg);
    long den = 40500L - (long)deg * (180 - deg);
    if (den <= 0) den = 1;

    return (int)(sign * (num * 1000) / den);
}

// 0,0 for unset
static void _get_split_normal(Window* win, int* out_nx, int* out_ny) {
    int ddx = win->split_dir_x;
    int ddy = win->split_dir_y;
    if (ddx == 0 && ddy == 0) { ddx = 0; ddy = 1; }

    int g = _split_gcd(ddx, ddy);
    ddx /= g; ddy /= g;

    int nx = -ddy, ny = ddx;
    if (nx < 0 || (nx == 0 && ny < 0)) { nx = -nx; ny = -ny; }

    *out_nx = nx; *out_ny = ny;
}

static int _split_project(int nx, int ny, int x, int y) {
    return nx * x + ny * y;
}

static void _get_split_bounds(int content_w, int content_h, int nx, int ny, int* out_min, int* out_max) {
    int corners[4] = {
        _split_project(nx, ny, 0, 0),
        _split_project(nx, ny, content_w, 0),
        _split_project(nx, ny, 0, content_h),
        _split_project(nx, ny, content_w, content_h)
    };
    int min_s = corners[0], max_s = corners[0];
    for (int i = 1; i < 4; i++) {
        if (corners[i] < min_s) min_s = corners[i];
        if (corners[i] > max_s) max_s = corners[i];
    }
    *out_min = min_s; *out_max = max_s;
}

static int _get_split_ofs(Window* win, int content_w, int content_h, int nx, int ny, int* out_offsets) {
    if (win->split_count <= 0) {
        int split = win->split_pos;
        if (split < SPLIT_MIN_THICC) split = SPLIT_MIN_THICC;
        if (split > content_w - SPLIT_MIN_THICC) split = content_w - SPLIT_MIN_THICC;
        out_offsets[0] = split;
        return 1;
    }

    int k = win->split_count;
    if (k > MAX_DIVIDERS) k = MAX_DIVIDERS;

    for (int i = 0; i < k; i++) out_offsets[i] = win->split_ofs[i];

    for (int i = 1; i < k; i++) { //sort
        int v = out_offsets[i];
        int j = i - 1;
        while (j >= 0 && out_offsets[j] > v) {
            out_offsets[j + 1] = out_offsets[j];
            j--;
        }
        out_offsets[j + 1] = v;
    }

    int min_s, max_s;
    _get_split_bounds(content_w, content_h, nx, ny, &min_s, &max_s);
    int lo = min_s + SPLIT_MIN_THICC;
    int hi = max_s - SPLIT_MIN_THICC;
    if (hi < lo) hi = lo;

    for (int i = 0; i < k; i++) {
        int floor_v = (i == 0) ? lo : out_offsets[i - 1] + SPLIT_MIN_THICC;
        if (out_offsets[i] < floor_v) out_offsets[i] = floor_v;
    }
    for (int i = k - 1; i >= 0; i--) {
        int ceil_v = (i == k - 1) ? hi : out_offsets[i + 1] - SPLIT_MIN_THICC;
        if (out_offsets[i] > ceil_v) out_offsets[i] = ceil_v;
    }

    return k;
}

static BOOL _get_pane_for_point(Window* win, int mouse_x, int mouse_y, int* pane_index, int* rel_x, int* rel_y, BOOL* on_divider) {
    if (!win || !pane_index || !rel_x || !rel_y || !on_divider) return FALSE;

    if (!win->split_panes_is_active) return FALSE;

    int content_x = win->x + WIN_BORDER;
    int content_y = win->y + TITLEBAR_H + WIN_BORDER;
    int content_w = win->width - (2 * WIN_BORDER);
    int content_h = win->height - TITLEBAR_H - WIN_BORDER;

    if (mouse_x < content_x || mouse_x >= content_x + content_w ||
        mouse_y < content_y || mouse_y >= content_y + content_h) {
        return FALSE;
    }

    int nx, ny;
    _get_split_normal(win, &nx, &ny);

    int offsets[MAX_DIVIDERS];
    int k = _get_split_ofs(win, content_w, content_h, nx, ny, offsets);

    int px = mouse_x - content_x;
    int py = mouse_y - content_y;
    int s = _split_project(nx, ny, px, py);

    *rel_x = px;
    *rel_y = py;

    for (int i = 0; i < k; i++) {
        int d = s - offsets[i];
        if (d < 0) d = -d;
        if (d <= SPLIT_HIT_TOL) {
            *on_divider = TRUE;
            *pane_index = i;
            return TRUE;
        }
    }

    *on_divider = FALSE;
    int pane = 0;
    for (int i = 0; i < k; i++) {
        if (s >= offsets[i]) pane++;
    }
    *pane_index = pane;
    return TRUE;
}

static BOOL _draw_winframe(Window* win) {
    if (!win) {
        printf("err: null window in _gui_draw_window_frame\n");
        return FALSE;
    }

    if (win->width <= 0 || win->height <= 0) return FALSE;

    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();

    if (win->x >= screen_w || win->y >= screen_h ||
        win->x + win->width <= 0 || win->y + win->height <= 0) {
        return FALSE;
    }

    int safe_w = (win->width < TITLEBAR_H + 10) ? TITLEBAR_H + 10 : win->width;
    int safe_h = (win->height < TITLEBAR_H + 10) ? TITLEBAR_H + 10 : win->height;

    BOOL can_use_cache = FALSE;

    // as long as seiso and size fits
    if (win->frame_cache && !win->frame_cache_dirty &&
        win->width == win->last_w && win->height == win->last_h) {
        can_use_cache = TRUE;
    }

    if (can_use_cache) {
        int cache_width = safe_w;
        int cache_height = safe_h;

        if (win->x >= 0 && win->y >= 0 && win->x + cache_width <= screen_w && win->y + cache_height <= screen_h) {
            for (int y = 0; y < cache_height; y++) {
                uint32 *src = &win->frame_cache[y * cache_width];
                uint32 *dst = &g_back_buffer[(win->y + y) * screen_w + win->x];
                memcpy(dst, src, cache_width * sizeof(uint32));
            }
            return TRUE;
        }

        for (int y = 0; y < cache_height; y++) {
            int screen_y = win->y + y;
            if (screen_y >= 0 && screen_y < screen_h) {
                uint32 *src_row = &win->frame_cache[y * cache_width];
                uint32 *dst_row = &g_back_buffer[screen_y * screen_w + win->x];

                int visible_width = cache_width;
                if (win->x < 0) {
                    src_row -= win->x;
                    dst_row -= win->x;
                    visible_width += win->x;
                }
                if (win->x + visible_width > screen_w) {
                    visible_width = screen_w - win->x;
                }
                
                if (visible_width > 0) {
                    if (win->x >= 0 && win->x + cache_width <= screen_w) {
                        memcpy(dst_row, src_row, visible_width * sizeof(uint32));
                    }
                    else {
                        for (int x = 0; x < visible_width; x++) {
                            int screen_x = win->x + x;
                            if (screen_x >= 0 && screen_x < screen_w) {
                                g_back_buffer[screen_y * screen_w + screen_x] = src_row[x];
                            }
                        }
                    }
                }
            }
        }
        return TRUE;
    }

    // rebuild cache
    if (!win->frame_cache ||
        win->width != win->last_w || win->height != win->last_h) {

        if (win->frame_cache) {
            kfree(win->frame_cache);
            win->frame_cache = NULL;
        }
        
        if (win->width != win->last_w || win->height != win->last_h) {
            is_bg_dirty(TRUE);
        }

        win->frame_cache = (uint32*)kmalloc(safe_w * safe_h * sizeof(uint32));
        if (!win->frame_cache) {
            kprint("W: Frame cache alloc failed for window %d\n", win->id);
        }
    }

    const char* title = (win->title != NULL) ? win->title : "Untitled";

    rect(win->x, win->y, safe_w, safe_h, RGB(230, 200, 250));
    rect(win->x + 1, win->y + 1, safe_w - 2, safe_h - 2, RGB(140, 100, 180));

    int title_y = win->y + WIN_BORDER;
    int title_w = safe_w - (2 * WIN_BORDER);
    int title_mid = TITLEBAR_H / 2;
    rect_grad(win->x + WIN_BORDER, title_y,
              title_w, TITLEBAR_H,
              RGB(win->avg_r, win->avg_g, win->avg_b),
              RGB(win->avg_r * 7 / 10, win->avg_g * 7 / 10, win->avg_b * 7 / 10));
    rect_grad(win->x + WIN_BORDER, title_y + title_mid,
              title_w, TITLEBAR_H - title_mid,
              RGB(win->avg_r * 3 / 4, win->avg_g * 3 / 4, win->avg_b * 3 / 4),
              RGB(win->avg_r * 13 / 20, win->avg_g * 13 / 20, win->avg_b * 13 / 20));
    rect_grad(win->x + WIN_BORDER, title_y,
              title_w, title_mid,
              RGBA(255, 255, 255, 48), RGBA(255, 255, 255, 8));

    int highlight_width = title_w;
    if (highlight_width > 0) {
        for (int i = 0; i < 2; i++) {
            uint32 highlight = RGBA(255, 255, 255, 50 - (i * 20));

            int y_pos = title_y + i;
            if (y_pos >= 0 && y_pos < screen_h) {
                for (int x = 0; x < highlight_width; x++) {
                    int x_pos = win->x + WIN_BORDER + x;
                    if (x_pos >= 0 && x_pos < screen_w) {
                        pixel(x_pos, y_pos, highlight);
                    }
                }
            }
        }
    }

    text(title, win->x + WIN_BORDER + 6, win->y + WIN_BORDER + 2,
         RGBA(0, 0, 0, 120), FONT_KALNIA, FALSE);
    text(title, win->x + WIN_BORDER + 5, win->y + WIN_BORDER + 1,
         RGB(255, 255, 255), FONT_KALNIA, FALSE);

    rect(win->x + WIN_BORDER, win->y + TITLEBAR_H + WIN_BORDER,
         safe_w - (2 * WIN_BORDER),
         safe_h - TITLEBAR_H - (2 * WIN_BORDER),
         RGB(230, 220, 250));

    if (safe_w >= TITLEBAR_H + WIN_BORDER + 10) {
        int close_x = win->x + safe_w - TITLEBAR_H - WIN_BORDER + 2;
        int close_y = win->y + WIN_BORDER + 2;
        int btn_size = TITLEBAR_H - 4;

        if (g_close_icon && g_close_icon->pixel_data &&
            g_close_icon->width > 0 && g_close_icon->height > 0 && btn_size > 0) {

            if (close_x + btn_size > 0 && close_x < screen_w &&
                close_y + btn_size > 0 && close_y < screen_h) {

                predraw_bmp_fit(g_close_icon->pixel_data, g_close_icon->width,
                                      g_close_icon->height, g_close_icon->row_padded,
                                      close_x, close_y, btn_size, btn_size);
            }
        }
        if (win->min_width > 0 && win->min_height > 0) {
            int expand_x = close_x - TITLEBAR_H;
            if (g_expand_icon && g_expand_icon->pixel_data &&
                g_expand_icon->width > 0 && g_expand_icon->height > 0) {
                predraw_bmp_fit(g_expand_icon->pixel_data, g_expand_icon->width,
                                g_expand_icon->height, g_expand_icon->row_padded,
                                expand_x, close_y, btn_size, btn_size);
            } else {
                rect(expand_x + 2, close_y + 2, btn_size - 4, 1, RGB(255, 255, 255));
                rect(expand_x + 2, close_y + btn_size - 3, btn_size - 4, 1, RGB(255, 255, 255));
                rect(expand_x + 2, close_y + 2, 1, btn_size - 4, RGB(255, 255, 255));
                rect(expand_x + btn_size - 3, close_y + 2, 1, btn_size - 4, RGB(255, 255, 255));
            }
        }
    }

    int hx, hy, hs;
    if (help_btn_rect(win, &hx, &hy, &hs)) {
        rect(hx, hy, hs, hs, RGBA(255, 255, 255, 60));
        rect(hx + 1, hy + 1, hs - 2, hs - 2, RGBA(60, 30, 120, 40));
        text("i", hx + hs / 2 - 3, hy, RGB(255, 255, 255), FONT_KALNIA, TRUE);
    }

    if (win->frame_cache) {
        for (int y = 0; y < safe_h; y++) {
            int screen_y = win->y + y;
            if (screen_y >= 0 && screen_y < screen_h) {
                for (int x = 0; x < safe_w; x++) {
                    int screen_x = win->x + x;
                    if (screen_x >= 0 && screen_x < screen_w) {
                        uint32 pixel = g_back_buffer[screen_y * screen_w + screen_x];
                        win->frame_cache[y * safe_w + x] = pixel;
                    }
                }
            }
        }
        win->frame_cache_dirty = FALSE;
        win->last_w = win->width;
        win->last_h = win->height;
    }

    return TRUE;
}

void focus_win(Window* win) {
    if (!win) return;

    if (!isvalidwin(win->pid, win)) {
        kprint("W: Cannot bring invalid window to front\n");
        return;
    }
    if (desktop_menu) req_close_menu = TRUE;

    int i, j;
    Window* temp = NULL;

    for (i = 0; i < wincount; i++) {
        if (window_list[i] && window_list[i]->id == win->id) {
            temp = window_list[i];
            for (j = i; j < wincount - 1; j++) {
                window_list[j] = window_list[j+1];
            }
            wincount--;
            break;
        }
    }

    if (temp) {
        window_list[wincount++] = temp;
    }

    for (i = 0; i < wincount; i++) {
        if (window_list[i]) {
            BOOL was_active = window_list[i]->active;
            window_list[i]->active = (window_list[i]->id == win->id);

            if (was_active != window_list[i]->active) {
                window_list[i]->frame_cache_dirty = TRUE;
            }
        }
    }

    is_bg_dirty(TRUE);
}

static Window* win_switch(int id) {
    for (int i = 0; i < wincount; i++)
        if (window_list[i] && window_list[i]->id == id)
            return window_list[i];
    return NULL;
}

static void win_cycle(int direction) {
    if (!g_window_switcher_active) {
        if (wincount < 2) return;

        g_switch_window_count = wincount;
        g_switch_window_index = g_switch_window_count - 1;
        for (int i = 0; i < wincount; i++) {
            g_switch_window_ids[i] = window_list[i]->id;
            if (window_list[i]->active) g_switch_window_index = i;
        }
        g_window_switcher_active = TRUE;
    }

    for (int attempt = 0; attempt < g_switch_window_count; attempt++) {
        g_switch_window_index =
            (g_switch_window_index + direction + g_switch_window_count) %
            g_switch_window_count;
        Window* target = win_switch(g_switch_window_ids[g_switch_window_index]);
        if (target) {
            focus_win(target);
            return;
        }
    }

    g_window_switcher_active = FALSE;
    g_switch_window_count = 0;
    g_switch_window_index = -1;
    is_bg_dirty(TRUE);
}

static void close_wineye(void) {
    if (!g_window_switcher_active) return;
    g_window_switcher_active = FALSE;
    g_switch_window_count = 0;
    g_switch_window_index = -1;
    is_bg_dirty(TRUE);
}

static int g_cascade_x = 50;
static int g_cascade_y = 50;

Window* window_r(int pid, const char* title, int x, int y, int width, int height, uint8 r, uint8 g, uint8 b) {
    if (!isvalidproc(pid)) {
        kprint("ERR: Cannot create window for invalid process PID %d\n", pid);
        return NULL;
    }
    
    if (wincount >= MAX_WINDOWS) {
        kprint("ERROR: Max windows reached!\n");
        return NULL;
    }
    
    if (width <= 0 || height <= 0) {
        kprint("ERROR: Invalid window dimensions!\n");
        return NULL;
    }

    BOOL do_cascade = (x == -1 || y == -1);
    
    if (!do_cascade) {
        for (int i = 0; i < wincount; i++) {
            if (window_list[i] && window_list[i]->x == x && window_list[i]->y == y) {
                do_cascade = TRUE;
                break;
            }
        }
    }

    int screen_w = (int)vbe_get_width();
    int screen_h = (int)vbe_get_height();

    if (do_cascade) {
        if (x == -1 || y == -1) {
            x = g_cascade_x;
            y = g_cascade_y;
        } else {
            x += 20;
            y += 20;
        }
        
        g_cascade_x += 25;
        g_cascade_y += 25;
        
        //wrap
        if (g_cascade_x > screen_w / 2) g_cascade_x = 50;
        if (g_cascade_y > screen_h / 2) g_cascade_y = 50;
    }
    
    if (width < 50) width = 50;
    if (height < 50) height = 50;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    int max_x = screen_w - width;
    int max_y = screen_h - height;
    if (max_x < 0) max_x = 0;
    if (max_y < 0) max_y = 0;
    if (x > max_x) x = max_x;
    if (y > max_y) y = max_y;

    Window* new_win = (Window*)kmalloc(sizeof(Window));
    if (!new_win) {
        printf("ERROR: Failed to allocate memory for new window!\n");
        return NULL;
    }
    
    memset(new_win, 0, sizeof(Window));
    
    new_win->id = next_window_id++;
    new_win->pid = pid;
    new_win->x = x;
    new_win->y = y;
    new_win->width = width;
    new_win->height = height;
    new_win->default_width = width;
    new_win->default_height = height;
    new_win->avg_r = r;
    new_win->avg_g = g;
    new_win->avg_b = b;

    new_win->frame_cache = NULL;
    new_win->frame_cache_dirty = TRUE;
    new_win->last_x = x;
    new_win->last_y = y;
    new_win->last_w = width;
    new_win->last_h = height;

    if (title) {
        new_win->title = (char*)kmalloc(strlen(title) + 1);
        if (new_win->title) {
            strcpy(new_win->title, title);
        } else {
            kprint("ERROR: failed to allocate memory for window title\n");
            kfree(new_win);
            return NULL;
        }
    } else {
        new_win->title = (char*)kmalloc(strlen("Untitled") + 1);
        if (new_win->title) {
            strcpy(new_win->title, "Untitled");
        } else {
            kprint("ERROR: failed to allocate memory for window title\n");
            kfree(new_win);
            return NULL;
        }
    }
    
    new_win->active = TRUE;
    new_win->content_renderer = NULL;

    window_list[wincount++] = new_win;
    register_for_process(pid, new_win);
    if (desktop_menu) req_close_menu = TRUE;
    
    printf("[PROCSYS] created window: %s (ID: %d, PID: %d)\n", new_win->title, new_win->id, new_win->pid);
    kprint("[PROCSYS] created window: %s (ID: %d, PID: %d)\n", new_win->title, new_win->id, new_win->pid);

    is_bg_dirty(TRUE);
    
    return new_win;
}

Window* window(int pid, const char* title, int x, int y, int width, int height) {
    return window_r(pid, title, x, y, width, height, g_curr_r, g_curr_g, g_curr_b);
}

static BOOL is_window_occluded(Window* win, int win_index) {
    for (int i = win_index + 1; i < wincount; i++) {
        Window* above = window_list[i];
        if (!above) continue;
        
        if (above->x <= win->x && 
            above->y <= win->y &&
            above->x + above->width >= win->x + win->width &&
            above->y + above->height >= win->y + win->height) {
            return TRUE;
        }
    }
    return FALSE;
}

static void _comp_split_content(Window* win, int content_x, int content_y, int content_w, int content_h,
                                            int nx, int ny, const int* offsets, int k, const int* pane_offset, int pane_count,
                                            int screen_w, int screen_h) {
    if (!win || !win->content_renderer) return;
    if (content_w <= 0 || content_h <= 0) return;

    uint32* before_buf = (uint32*)kmalloc(content_w * content_h * sizeof(uint32));
    if (!before_buf) {
        win->content_renderer(win);
        return;
    }

    for (int y = 0; y < content_h; y++) {
        int sy = content_y + y;
        if (sy < 0 || sy >= screen_h) continue;
        int sx0 = content_x;
        int copy_w = content_w;
        if (sx0 < 0) { copy_w += sx0; sx0 = 0; }
        if (sx0 + copy_w > screen_w) copy_w = screen_w - sx0;
        if (copy_w > 0) {
            memcpy(&before_buf[y * content_w + (sx0 - content_x)], &g_back_buffer[sy * screen_w + sx0], copy_w * sizeof(uint32));
        }
    }

    win->content_renderer(win);

    uint32* after_buf = (uint32*)kmalloc(content_w * content_h * sizeof(uint32));
    if (!after_buf) {
        for (int y = 0; y < content_h; y++) {
            int sy = content_y + y;
            if (sy < 0 || sy >= screen_h) continue;
            int sx0 = content_x;
            int copy_w = content_w;
            if (sx0 < 0) { copy_w += sx0; sx0 = 0; }
            if (sx0 + copy_w > screen_w) copy_w = screen_w - sx0;
            if (copy_w > 0) {
                memcpy(&g_back_buffer[sy * screen_w + sx0], &before_buf[y * content_w + (sx0 - content_x)], copy_w * sizeof(uint32));
            }
        }
        kfree(before_buf);
        return;
    }

    for (int y = 0; y < content_h; y++) {
        int sy = content_y + y;
        if (sy < 0 || sy >= screen_h) continue;
        int sx0 = content_x;
        int copy_w = content_w;
        if (sx0 < 0) { copy_w += sx0; sx0 = 0; }
        if (sx0 + copy_w > screen_w) copy_w = screen_w - sx0;
        if (copy_w > 0) {
            memcpy(&after_buf[y * content_w + (sx0 - content_x)], &g_back_buffer[sy * screen_w + sx0], copy_w * sizeof(uint32));
        }
    }

    for (int y = 0; y < content_h; y++) {
        int sy = content_y + y;
        if (sy < 0 || sy >= screen_h) continue;

        int crossing_px[MAX_DIVIDERS];
        int num_crossing = 0;
        int base_pane = 0;

        for (int i = 0; i < k; i++) {
            if (nx != 0) {
                int numer = offsets[i] - ny * y;
                int px_i = numer / nx;
                if ((numer % nx != 0) && ((numer < 0) != (nx < 0))) px_i--; //floordiv

                if (px_i < 0) { base_pane++; continue; }
                if (px_i >= content_w) continue;
                crossing_px[num_crossing++] = px_i;
            } else {
                if (ny * y >= offsets[i]) base_pane++;
            }
        }

        int x_start = 0;
        int pane = base_pane;
        for (int seg = 0; seg <= num_crossing; seg++) {
            int x_end = (seg < num_crossing) ? crossing_px[seg] : content_w;
            if (x_end > x_start) {
                int p = pane;
                if (p >= pane_count) p = pane_count - 1;
                int offset = pane_offset[p];
                int src_y = y - offset;

                int sx0 = x_start;
                int w_seg = x_end - x_start;
                int screen_x0 = content_x + sx0;
                if (screen_x0 < 0) { w_seg += screen_x0; sx0 -= screen_x0; screen_x0 = 0; }
                if (screen_x0 + w_seg > screen_w) w_seg = screen_w - screen_x0;

                if (w_seg > 0) {
                    const uint32* src = (src_y >= 0 && src_y < content_h)
                        ? &after_buf[src_y * content_w + sx0]
                        : &before_buf[y * content_w + sx0];
                    memcpy(&g_back_buffer[sy * screen_w + screen_x0], src, w_seg * sizeof(uint32));
                }
            }
            x_start = x_end;
            pane++;
        }

        //divider thing
        for (int i = 0; i < num_crossing; i++) {
            int sx = content_x + crossing_px[i];
            if (sx >= 0 && sx < screen_w) g_back_buffer[sy * screen_w + sx] = RGB(110, 90, 150);
            if (sx + 1 >= 0 && sx + 1 < screen_w) g_back_buffer[sy * screen_w + sx + 1] = RGB(220, 180, 255);
        }
    }

    kfree(before_buf);
    kfree(after_buf);

    if (nx == 0 && ny != 0) {
        for (int i = 0; i < k; i++) {
            int y0 = offsets[i] / ny;
            if ((offsets[i] % ny != 0) && (offsets[i] < 0)) y0--;
            rect(content_x, content_y + y0, content_w, 1, RGB(110, 90, 150));
            rect(content_x, content_y + y0 + 1, content_w, 1, RGB(220, 180, 255));
        }
    }
}

void draw_all_win() {
    valid_refs();
    
    int err_cnt = 0; //for avoiding spam
    
    if (wincount < 0 || wincount > MAX_WINDOWS) {
        kprint("!CRITICAL!: wincount is corrupted (%d). Resetting.\n", wincount);
        wincount = 0;
        for (int i = 0; i < MAX_WINDOWS; i++) {
            window_list[i] = NULL;
        }
        return;
    }

    for (int i = wincount - 1; i >= 0; i--) {
        Window* win = window_list[i];
        if (win && win->close_requested) {
            kprint("[GUI] F-closed window %d\n", win->id);
            close_win(win->id);
        }
    }
    
    for (int i = 0; i < wincount; i++) {
        Window* win = window_list[i];
        
        if (!win) continue;

        if (is_window_occluded(win, i)) continue;
        
        if (!isvalidwin(win->pid, win)) {
            kprint("WARNING: Window at index %d has invalid process reference\n", i);
            continue;
        }
        
        if (win->width <= 0 || win->height <= 0) {
            kprint("WARNING: Window %d has invalid dimensions (%d,%d)\n", 
                   win->id, win->width, win->height);
            continue;
        }
        
        int screen_w = vbe_get_width();
        int screen_h = vbe_get_height();
        
        if (win->x >= screen_w || win->y >= screen_h || 
            win->x + win->width <= 0 || win->y + win->height <= 0) {
            continue;
        }
        
        BOOL render_error = FALSE;
        
        _draw_winframe(win);

        int content_x = win->x + WIN_BORDER;
        int content_y = win->y + TITLEBAR_H + WIN_BORDER;
        int content_w = win->width - (2 * WIN_BORDER);
        int content_h = win->height - TITLEBAR_H - WIN_BORDER;
        
        if (win->split_panes_is_active) {
            int nx, ny;
            _get_split_normal(win, &nx, &ny);
            int offsets[MAX_DIVIDERS];
            int k = _get_split_ofs(win, content_w, content_h, nx, ny, offsets);
            int pane_count = k + 1;

            if (!win->split_anim_active) win->split_anim_ticks = timer_ticks;
            win->split_anim_active = TRUE;
            win->split_is_active = TRUE;

            uint32_t elapsed = timer_ticks - win->split_anim_ticks;
            int phase_deg = (int)((elapsed * 360) / SPLIT_FREQ) % 360;
            int bob = (SPLIT_AMP * _sinx1000(phase_deg)) / 1000;

            is_dirty(TRUE); //endless

            int pane_offset[MAX_PANES];
            for (int p = 0; p < pane_count; p++) {
                pane_offset[p] = (p % 2 == 0) ? bob : -bob;
            }

            _comp_split_content(win, content_x, content_y, content_w, content_h,
                                          nx, ny, offsets, k, pane_offset, pane_count,
                                          screen_w, screen_h);
        } else {
            win->split_anim_active = FALSE;
            win->split_is_active = FALSE;

            if (win->content_renderer) {
                win->content_renderer(win);
            }
        }

        if (win->pixelate_is_active) {
            _apply_pixelate(content_x, content_y, content_w, content_h, win->pixelate_block_size, screen_w, screen_h);
        }

        if (win->guide_open) guide_draw(win);
        
        if (render_error && err_cnt < 5) {
            kprint("WARNING: Error rendering content for window %d\n", win->id);
            err_cnt++;
            
            if (err_cnt == 5) {
                kprint("(...)\n");
            }
        }
    }

    if (desktop_menu) {
        PON_render(desktop_menu, 0, 0);
    }

    render_yeet();
}

static Window* get_win_m_pos(int mouse_x, int mouse_y) {
    for (int i = wincount - 1; i >= 0; i--) {
        Window* win = window_list[i];
        if (win && mouse_x >= win->x && mouse_x < win->x + win->width &&
            mouse_y >= win->y && mouse_y < win->y + win->height)
            return win;
    }
    return NULL;
}

static BOOL desktop_icon_blocked(int mouse_x, int mouse_y, BOOL mouse_down, BOOL mouse_pressed) {
    static BOOL press_on_window = FALSE;
    BOOL covered = get_win_m_pos(mouse_x, mouse_y) != NULL;
    if (mouse_pressed) press_on_window = covered;
    covered = covered || press_on_window;
    if (!mouse_down) press_on_window = FALSE;
    return covered;
}

static int resize_edges_at(Window* win, int x, int y) {
    if (win->min_width <= 0 || win->min_height <= 0 ||
        x < win->x - RESIZE_M || x >= win->x + win->width + RESIZE_M ||
        y < win->y - RESIZE_M || y >= win->y + win->height + RESIZE_M)
        return 0;

    int edges = 0;
    if (x < win->x + RESIZE_M) edges |= RESIZE_LEFT;
    else if (x >= win->x + win->width - RESIZE_M) edges |= RESIZE_RIGHT;
    if (y >= win->y + win->height - RESIZE_M) edges |= RESIZE_BOTTOM;
    else if (edges && y < win->y + RESIZE_M) edges |= RESIZE_TOP;
    if (y < win->y && !(edges & RESIZE_TOP)) return 0;
    return edges;
}

static RESIZE_TYPE set_bae_ori(int edges) {
    BOOL horz = (edges & (RESIZE_LEFT | RESIZE_RIGHT)) != 0;
    BOOL vert = (edges & (RESIZE_TOP | RESIZE_BOTTOM)) != 0;
    if (horz && vert) return RESIZE_DIAG;
    if (horz) return RESIZE_HORZ;
    if (vert) return RESIZE_VERT;
    return NONE;
}

static BOOL desktop_icon_at(int x, int y) {
    for (int i = 0; i < button_count; i++) {
        icon_button_t* btn = button_list[i];
        int height = btn->height;
        if (btn->label) {
            const FontInfo* font = get_font_info(FONT_DEFAULT);
            if (font) height += font->height + 3;
        }
        if (x >= btn->x && x <= btn->x + btn->width &&
            y >= btn->y && y < btn->y + height) return TRUE;
    }
    return FALSE;
}

static BOOL close_button_hit_at(Window* win, int x, int y) {
    int x1 = win->x + win->width - TITLEBAR_H - WIN_BORDER;
    int y1 = win->y + WIN_BORDER + 2;
    int x2 = x1 + TITLEBAR_H - 4;
    int y2 = y1 + TITLEBAR_H - 4;
    return x >= x1 - 5 && x <= x2 + 5 &&
           y >= y1 - 5 && y <= y2 + 5;
}

static Window* resize_win_at(int x, int y, int* edges) {
    extern int m_width, m_height;
    int resize_x = x + m_width / 2;
    int resize_y = y + m_height / 2;

    for (int i = wincount - 1; i >= 0; i--) {
        Window* win = window_list[i];
        if (!win) continue;
        BOOL inside = resize_x >= win->x && resize_x < win->x + win->width &&
                      resize_y >= win->y && resize_y < win->y + win->height;
        BOOL over_close_button = x >= win->x && x < win->x + win->width &&
            y >= win->y && y < win->y + TITLEBAR_H + WIN_BORDER &&
            close_button_hit_at(win, x, y);
        if (over_close_button) {
            *edges = 0;
            return NULL;
        }

        if (win->on_mouse_interact &&
            x >= win->x + WIN_BORDER && x < win->x + win->width - WIN_BORDER &&
            y >= win->y + TITLEBAR_H + WIN_BORDER && y < win->y + win->height - WIN_BORDER &&
            win->on_mouse_interact(win,
                x - (win->x + WIN_BORDER),
                y - (win->y + TITLEBAR_H + WIN_BORDER))) {
            *edges = 0;
            return NULL;
        }

        int hit = resize_edges_at(win, resize_x, resize_y);
        if (hit && (inside || !desktop_icon_at(resize_x, resize_y))) {
            *edges = hit;
            return win;
        }
        if (inside) break;
    }
    *edges = 0;
    return NULL;
}

static void resize_win(Window* w, int mouse_x, int mouse_y, int screen_w, int screen_h) {
    int x = w->x, y = w->y, width = w->width, height = w->height;
    if (g_resize_edges & RESIZE_LEFT) {
        int right = w->x + w->width;
        int max_x = right - w->min_width;
        if (max_x < 0) max_x = 0;
        x = CLAMP(mouse_x + g_resize_ofs_x, 0, max_x);
        width = right - x;
    } else if (g_resize_edges & RESIZE_RIGHT) {
        int max_width = screen_w - w->x;
        if (max_width < w->min_width) max_width = w->min_width;
        width = CLAMP(mouse_x + g_resize_ofs_x - w->x, w->min_width, max_width);
    }
    if (g_resize_edges & RESIZE_TOP) {
        int bottom = w->y + w->height;
        int max_y = bottom - w->min_height;
        if (max_y < 36) max_y = 36;
        y = CLAMP(mouse_y + g_resize_ofs_y, 36, max_y);
        height = bottom - y;
    } else if (g_resize_edges & RESIZE_BOTTOM) {
        int max_height = screen_h - w->y;
        if (max_height < w->min_height) max_height = w->min_height;
        height = CLAMP(mouse_y + g_resize_ofs_y - w->y, w->min_height, max_height);
    }
    if (x != w->x || y != w->y || width != w->width || height != w->height) {
        w->x = x;
        w->y = y;
        w->width = width;
        w->height = height;
        w->frame_cache_dirty = TRUE;
        is_bg_dirty(TRUE);
    }
}

static void toggle_maximise(Window* w) {
    int screen_w = (int)vbe_get_width();
    int screen_h = (int)vbe_get_height();
    int max_height = screen_h - 36;
    if (screen_w <= 0 || max_height <= 0) return;
    if (w->x == 0 && w->y == 36 && w->width == screen_w && w->height == max_height) {
        int width = w->default_width > w->min_width ? w->default_width : w->min_width;
        int height = w->default_height > w->min_height ? w->default_height : w->min_height;
        if (width > screen_w) width = screen_w;
        if (height > max_height) height = max_height;
        w->width = width;
        w->height = height;
        w->x = CLAMP(w->restore_x, 0, screen_w - width);
        w->y = CLAMP(w->restore_y, 36, screen_h - height);
    } else {
        w->restore_x = w->x;
        w->restore_y = w->y;
        w->x = 0;
        w->y = 36;
        w->width = screen_w;
        w->height = max_height;
    }
    w->frame_cache_dirty = TRUE;
    is_bg_dirty(TRUE);
}

void m_win_event_handler(int mouse_x, int mouse_y, BOOL mouse_down) {
    extern BOOL g_r_edge;
    extern int m_width, m_height;
    int resize_mouse_x = mouse_x + m_width / 2;
    int resize_mouse_y = mouse_y + m_height / 2;
    BOOL any_button_down = mouse_down || g_status.right_button || g_r_clicked;
    BOOL over_window = get_win_m_pos(mouse_x, mouse_y) != NULL;

    if (!g_resizing_win && g_r_edge && over_window) {
        close_desktop_menu();
    } else if (!g_resizing_win && g_r_edge) {
        const PON_MenuItem menu_items[] = {
            { "^ about kOSeki", desktop_req_about },
            { "^ choose wallpaper", desktop_req_wllp }
        };
        close_desktop_menu();
        desktop_menu = MENU(mouse_x, mouse_y, menu_items, sizeof(menu_items)/sizeof(menu_items[0]));
        if (desktop_menu) is_dirty(TRUE);
    }

    if (desktop_menu) {
        BOOL inside_menu = mouse_x >= desktop_menu->x &&
                           mouse_x < desktop_menu->x + desktop_menu->width &&
                           mouse_y >= desktop_menu->y &&
                           mouse_y < desktop_menu->y + desktop_menu->height;

        if (g_status.left_button && !menu_mouse_down) {
            if (inside_menu) {
                handle_mouse(desktop_menu, 0, 0, mouse_x, mouse_y, PON_MOUSE_DOWN);
                menu_mouse_down = TRUE;
            } else {
                close_desktop_menu();
            }
        } else if (!g_status.left_button && menu_mouse_down) {
            handle_mouse(desktop_menu, 0, 0, mouse_x, mouse_y, PON_MOUSE_UP);
            menu_mouse_down = FALSE;
        } else {
            handle_mouse(desktop_menu, 0, 0, mouse_x, mouse_y, PON_MOUSE_MOVE);
        }

        if (req_close_menu) close_desktop_menu();
        g_win_mdown = any_button_down;
        return;
    }

    valid_refs();

    Window* win_under_mouse = get_win_m_pos(mouse_x, mouse_y);
    int resize_edges = 0;
    Window* resize_target = resize_win_at(mouse_x, mouse_y, &resize_edges);

    if (g_mcapture_win) {
        if (g_mcapture_win == g_resizing_win) {
            resize_win(g_resizing_win, resize_mouse_x, resize_mouse_y, (int)vbe_get_width(), (int)vbe_get_height());
        } else if (g_mcapture_win->split_panes_is_active && g_mcapture_win->split_dragging) {
            Window* w = g_mcapture_win;
            int content_x = w->x + WIN_BORDER;
            int content_y = w->y + TITLEBAR_H + WIN_BORDER;
            int content_w = w->width - (2 * WIN_BORDER);
            int content_h = w->height - TITLEBAR_H - WIN_BORDER;

            int nx, ny;
            _get_split_normal(w, &nx, &ny);
            int s = _split_project(nx, ny, mouse_x - content_x, mouse_y - content_y);

            if (w->split_count <= 0) {
                int min_split = SPLIT_MIN_THICC;
                int max_split = content_w - SPLIT_MIN_THICC;

                if (s < min_split) s = min_split;
                if (s > max_split) s = max_split;
                w->split_pos = s;
            } else {
                int offsets[MAX_DIVIDERS];
                int k = _get_split_ofs(w, content_w, content_h, nx, ny, offsets);
                int idx = w->dragging_div_idx;

                if (idx >= 0 && idx < k) {
                    int min_s, max_s;
                    _get_split_bounds(content_w, content_h, nx, ny, &min_s, &max_s);
                    int lo = (idx == 0) ? min_s + SPLIT_MIN_THICC : offsets[idx - 1] + SPLIT_MIN_THICC;
                    int hi = (idx == k - 1) ? max_s - SPLIT_MIN_THICC : offsets[idx + 1] - SPLIT_MIN_THICC;
                    if (hi < lo) hi = lo;
                    if (s < lo) s = lo;
                    if (s > hi) s = hi;
                    w->split_ofs[idx] = s;
                }
            }

            is_dirty(TRUE);
        } else if (g_mcapture_win->on_mouse_move) {
            int content_x = mouse_x - (g_mcapture_win->x + WIN_BORDER);
            int content_y = mouse_y - (g_mcapture_win->y + TITLEBAR_H + WIN_BORDER);
            g_mcapture_win->on_mouse_move(g_mcapture_win, content_x, content_y);
        }
    } else if (!resize_target && win_under_mouse && win_under_mouse->on_mouse_move) {
        int content_x = mouse_x - (win_under_mouse->x + WIN_BORDER);
        int content_y = mouse_y - (win_under_mouse->y + TITLEBAR_H + WIN_BORDER);

        if (win_under_mouse->split_panes_is_active) {
            int pane_index = -1;
            int rel_x = 0;
            int rel_y = 0;

            BOOL on_divider = FALSE;
            if (_get_pane_for_point(win_under_mouse, mouse_x, mouse_y, &pane_index, &rel_x, &rel_y, &on_divider)) {
                if (pane_index >= 0) {
                    win_under_mouse->active_pane = pane_index;
                }
            }
        }
        win_under_mouse->on_mouse_move(win_under_mouse, content_x, content_y);
    }


    if (any_button_down && !g_win_mdown) {
        if (g_status.left_button && resize_target) win_under_mouse = resize_target;
        if (win_under_mouse) {
            focus_win(win_under_mouse);

            int content_x_abs = win_under_mouse->x + WIN_BORDER;
            int content_y_abs = win_under_mouse->y + TITLEBAR_H + WIN_BORDER;

            if (g_status.left_button && resize_target == win_under_mouse) {
                g_resizing_win = win_under_mouse;
                g_mcapture_win = win_under_mouse;
                g_last_mdown_win = NULL;
                g_resize_edges = resize_edges;
                g_resize_ofs_x = win_under_mouse->x +
                    ((resize_edges & RESIZE_RIGHT) ? win_under_mouse->width : 0) - resize_mouse_x;
                g_resize_ofs_y = win_under_mouse->y +
                    ((resize_edges & RESIZE_BOTTOM) ? win_under_mouse->height : 0) - resize_mouse_y;
            } else if (mouse_y < content_y_abs) {
                int close_button_x1 = win_under_mouse->x + win_under_mouse->width - TITLEBAR_H - WIN_BORDER;
                int close_button_y1 = win_under_mouse->y + WIN_BORDER + 2;
                int expand_x = close_button_x1 + 2 - TITLEBAR_H;
                int expand_y = close_button_y1;

                int hx, hy, hs;
                if (g_status.left_button && win_under_mouse->min_width > 0 &&
                    win_under_mouse->min_height > 0 &&
                    mouse_x >= expand_x && mouse_x < expand_x + TITLEBAR_H - 4 &&
                    mouse_y >= expand_y && mouse_y < expand_y + TITLEBAR_H - 4) {
                    toggle_maximise(win_under_mouse);
                } else if (help_btn_rect(win_under_mouse, &hx, &hy, &hs) &&
                    mouse_x >= hx - 2 && mouse_x <= hx + hs + 2 &&
                    mouse_y >= hy - 5 && mouse_y <= hy + hs + 5) {
                    win_under_mouse->guide_open = !win_under_mouse->guide_open;
                    win_under_mouse->guide_scroll = 0;
                    is_dirty(TRUE);
                } else if (close_button_hit_at(win_under_mouse, mouse_x, mouse_y)) {
                    kprint("[GUI] M-closed window %d\n", win_under_mouse->id);
                    close_win(win_under_mouse->id);
                    is_bg_dirty(TRUE);
                } else {
                    g_dragging_win = win_under_mouse;
                    g_drag_ofs_x = mouse_x - win_under_mouse->x;
                    g_drag_ofs_y = mouse_y - win_under_mouse->y;
                }
            } else {
                g_mcapture_win = win_under_mouse;
                g_last_mdown_win = win_under_mouse;
                g_last_mdown_x = mouse_x;
                g_last_mdown_y = mouse_y;

                BOOL started_divider_drag = FALSE;
                if (win_under_mouse->split_panes_is_active) {
                    int pane_index = -1;
                    int rel_x = 0;
                    int rel_y = 0;
                    BOOL on_divider = FALSE;
                    if (_get_pane_for_point(win_under_mouse, mouse_x, mouse_y, &pane_index, &rel_x, &rel_y, &on_divider)) {
                        if (on_divider) {
                            win_under_mouse->split_dragging = TRUE;
                            win_under_mouse->dragging_div_idx = pane_index; //div idx while on
                            started_divider_drag = TRUE;
                        } else if (pane_index >= 0) {
                            win_under_mouse->active_pane = pane_index;
                        }
                    }
                }
                if (!started_divider_drag && win_under_mouse->on_mouse_down) {
                    int content_x = mouse_x - content_x_abs;
                    int content_y = mouse_y - content_y_abs;
                    win_under_mouse->on_mouse_down(win_under_mouse, content_x, content_y);
                }
            }
        }
    }
    //released
    else if ((!any_button_down || (g_resizing_win && !g_status.left_button)) && (g_win_mdown || g_mcapture_win)) {
        //drag will wait for mouse up (release)
        if (g_mcapture_win) {
            if (g_mcapture_win == g_resizing_win) {
                g_resizing_win = NULL;
            } else if (g_mcapture_win->split_panes_is_active && g_mcapture_win->split_dragging) {
                g_mcapture_win->split_dragging = FALSE;
            } else if (g_mcapture_win->on_mouse_up) {
                int content_x = mouse_x - (g_mcapture_win->x + WIN_BORDER);
                int content_y = mouse_y - (g_mcapture_win->y + TITLEBAR_H + WIN_BORDER);
                g_mcapture_win->on_mouse_up(g_mcapture_win, content_x, content_y);
            }
            
            if (g_last_mdown_win == win_under_mouse) {
                int dx = mouse_x - g_last_mdown_x;
                int dy = mouse_y - g_last_mdown_y;
                if (dx*dx + dy*dy < 25) {
                    if (win_under_mouse && win_under_mouse->on_click) {
                        int content_x = mouse_x - (win_under_mouse->x + WIN_BORDER);
                        int content_y = mouse_y - (win_under_mouse->y + TITLEBAR_H + WIN_BORDER);
                        if (win_under_mouse->split_panes_is_active) {
                            int pane_index = -1;
                            int rel_x = 0;
                            int rel_y = 0;
                            BOOL on_divider = FALSE;
                            if (_get_pane_for_point(win_under_mouse, mouse_x, mouse_y, &pane_index, &rel_x, &rel_y, &on_divider)) {
                                if (pane_index >= 0) {
                                    win_under_mouse->active_pane = pane_index;
                                }
                            }
                        }
                        win_under_mouse->on_click(win_under_mouse, content_x, content_y);
                    }
                }
            }
        }

        g_dragging_win = NULL;
        g_mcapture_win = NULL;
        g_last_mdown_win = NULL;
    }

    if (g_dragging_win) {
        int max_x = (int)vbe_get_width() - g_dragging_win->width;
        int max_y = (int)vbe_get_height() - g_dragging_win->height;
        if (max_x < 0) max_x = 0;
        if (max_y < 36) max_y = 36;
        int x = CLAMP(mouse_x - g_drag_ofs_x, 0, max_x);
        int y = CLAMP(mouse_y - g_drag_ofs_y, 36, max_y);

        if (g_dragging_win->x != x || g_dragging_win->y != y) {
            g_dragging_win->x = x; g_dragging_win->y = y;
            is_bg_dirty(TRUE);
        }
    }
        
    g_win_mdown = any_button_down;
}

void m_update() {
    extern int g_mouse_x_pos, g_mouse_y_pos;
    extern int m_width, m_height;
    extern MOUSE_STATUS g_status;
    extern BOOL g_r_clicked;
    extern BOOL g_r_edge;

    BOOL was_resizing = g_resizing_win != NULL;
    int scroll_delta = mouse_take_wheel_delta();
    if (scroll_delta != 0)
        handle_scroll_event(g_mouse_x_pos, g_mouse_y_pos, scroll_delta);

    BOOL beebs_is_mclick = g_status.left_button && !g_beebs_mdown;
    g_beebs_mdown = g_status.left_button;
    BOOL desktop_blocked = desktop_icon_blocked(g_mouse_x_pos, g_mouse_y_pos, g_status.left_button, beebs_is_mclick);

    BOOL loc_sel_active = g_loc_hitray != NULL;
    BOOL is_loc_selected = FALSE;
    BOOL is_rdown = g_status.right_button || g_r_clicked;
    BOOL is_loc_suppressed = loc_sel_active || g_loc_block_right;

    if (_kb_ita()) {
        if (resize_cursor(NONE, FALSE, FALSE)) is_dirty(TRUE);
        (void)kb_getchar_nb();
        if (idle_secs <= 0) {
            g_ita_is_edit = FALSE;
            ita_set_edit(FALSE);
            ita_wakeup();
            g_win_mdown = g_status.left_button || is_rdown;
            return;
        }
        if (g_ita_is_edit) {
            g_ita_is_edit = FALSE;
            ita_set_edit(FALSE);
            ita_wakeup();
        } else {
            g_ita_is_edit = TRUE;
            ita_set_edit(TRUE);
            ita_init_edit();
            ita_start();
        }
        g_win_mdown = g_status.left_button || is_rdown;
        return;
    }

    if (ita_take_wake()) {
        if (!g_ita_is_edit) {
            if (resize_cursor(NONE, FALSE, FALSE)) is_dirty(TRUE);
            ita_wakeup();
            g_win_mdown = g_status.left_button || is_rdown;
            (void)kb_getchar_nb();
            return;
        }
    }

    if (g_ita_is_edit) {
        if (resize_cursor(NONE, FALSE, FALSE)) is_dirty(TRUE);
        ita_handle_edits();
        g_win_mdown = g_status.left_button || is_rdown;
        unsigned char key = kb_getchar_nb();
        if (key && g_ita_panel) {
            handle_key(g_ita_panel, key);
            is_dirty(TRUE);
        }
        return;
    }

    if (loc_sel_active) {
        if (is_rdown && !g_loc_is_r_clicked) {
            gsh_cancel_t cancel = g_loc_cancel;
            void* context = g_loc_select;
            if (cancel) cancel(context);
            g_loc_block_right = TRUE;
            g_r_edge = FALSE;
            cancel_picker();
        } else {
            if (g_status.left_button && !g_loc_is_clicked) {
                gsh_loc_hit_t hit_test = g_loc_hitray;
                void* context = g_loc_select;
                g_loc_click_idx = hit_test(
                    g_mouse_x_pos + m_width / 2,
                    g_mouse_y_pos + m_height / 2,
                    context);
            } else if (!g_status.left_button && g_loc_is_clicked) {
                int location_id = g_loc_click_idx;
                gsh_loc_fun_t action = g_loc_fun;
                void* context = g_loc_select;
                g_loc_click_idx = -1;
                if (location_id != -1 && action) {
                    action(location_id, context);
                    cancel_picker();
                }
            }
            g_loc_is_clicked = g_status.left_button;
            g_loc_is_r_clicked = is_rdown;
        }
    } else {
        if (g_loc_block_right) {
            if (!is_rdown) g_loc_block_right = FALSE;
        } else {
            if (g_resizing_win) {
                m_win_event_handler(g_mouse_x_pos, g_mouse_y_pos, g_status.left_button || is_rdown);
            } else if (g_yeet_visible) {
                yeet_handle_mouse(g_mouse_x_pos, g_mouse_y_pos, g_status.left_button, is_rdown);
            } else {
                BOOL any_button_down = g_status.left_button || is_rdown;
                valid_refs();
                if (guide_mouse(get_win_m_pos(g_mouse_x_pos, g_mouse_y_pos),
                                g_mouse_x_pos, g_mouse_y_pos, any_button_down, g_win_mdown)) {
                    is_loc_selected = TRUE;
                    g_win_mdown = any_button_down;
                } else if (g_gsh_mouse &&
                    g_gsh_mouse(g_mouse_x_pos, g_mouse_y_pos, g_status.left_button, g_gsh_ctx)) {
                    is_loc_selected = TRUE;
                } else {
                    if (biboo67_m_handle(g_mouse_x_pos, g_mouse_y_pos, g_status.left_button, beebs_is_mclick)) {
                        g_win_mdown = any_button_down;
                    } else {
                        m_win_event_handler(g_mouse_x_pos, g_mouse_y_pos, any_button_down);
                    }
                }
            }
        }
    }

    if (_kb_yeet()) {
        if (g_yeet_visible) yeet_close();
        else yeet_open();
        (void)kb_getchar_nb();
    }
    if (_kb_split()) _toggle_split();
    if (_kb_pixelate()) _toggle_pixelate();
    int switch_direction = _kb_wineye();
    if (switch_direction) {
        win_cycle(switch_direction);
        (void)kb_getchar_nb();
    }
    if (g_window_switcher_active && !kb_is_key_pressed(SCAN_CODE_KEY_ALT))
        close_wineye();
    if (_kb_maximise()) {
        Window* focused = get_active_win();
        if (focused && focused->min_width > 0 && focused->min_height > 0)
            toggle_maximise(focused);
    }
    if (_kb_guide()) {
        Window* w = get_active_win();
        if (w) { w->guide_open = !w->guide_open; w->guide_scroll = 0; is_dirty(TRUE); }
    }
    if (_kb_winclose()) {
        Window* focused = get_active_win();
        if (focused) {
            kprint("[GUI] KB-closed window %d\n", focused->id);
            close_win(focused->id);
        }
    }

    if (is_loc_suppressed)
        g_win_mdown = g_status.left_button || is_rdown;

    int hover_edges = 0;
    BOOL resize_hover = !g_loc_hitray && !g_loc_block_right && !g_yeet_visible &&
        !desktop_menu && !is_loc_selected && !g_dragging_win && !g_mcapture_win &&
        resize_win_at(g_mouse_x_pos, g_mouse_y_pos, &hover_edges) != NULL;
    int active_resize_edges = g_resizing_win ? g_resize_edges :
                              (resize_hover ? hover_edges : 0);
    if (resize_cursor(set_bae_ori(active_resize_edges),
                         (active_resize_edges & RESIZE_LEFT) != 0,
                         (active_resize_edges & RESIZE_TOP) != 0))
        is_dirty(TRUE);

    if (!loc_sel_active && !g_loc_block_right && !is_loc_selected) {
        if (was_resizing || g_resizing_win) switchstate(-1, -1, FALSE, TRUE);
        else switchstate(g_mouse_x_pos, g_mouse_y_pos, g_status.left_button,
                         desktop_blocked ||
                         get_win_m_pos(g_mouse_x_pos, g_mouse_y_pos) != NULL);
    }

    for (int i = 0; i < wincount; i++) {
        Window *win = window_list[i];
        if (win && win->on_update)
            win->on_update(win);
    }
}

void close_win(int window_id) {
    int i, j;
    Window* win = NULL;
    
    for (i = 0; i < wincount; i++) {
        if (window_list[i] && window_list[i]->id == window_id) {
            win = window_list[i];
            break;
        }
    }
    
    if (!win) {
        return;
    }
    
    int pid = win->pid;
    kprint("[ENDPROC] %s (ID: %d, PID: %d)\n", win->title, win->id, pid);
    
    if (g_dragging_win == win) {
        g_dragging_win = NULL;
        g_mdown_titlebar = FALSE;
    }
    if (g_resizing_win == win) {
        g_resizing_win = NULL;
    }
    if (g_mcapture_win == win) {
        g_mcapture_win = NULL;
    }
    if (g_last_mdown_win == win) {
        g_last_mdown_win = NULL;
    }
    
    if (win->on_close) {
        win->on_close(win);
    }

    unregister_for_process(pid);
    
    if (win->title) {
        kfree(win->title);
        win->title = NULL;
    }

    if (win->frame_cache) {
        kfree(win->frame_cache);
        win->frame_cache = NULL;
    }
    
    win->frame_cache_dirty = TRUE;
    win->last_x = 0;
    win->last_y = 0;
    
    kfree(win);
    
    if (i >= 0 && i < wincount) {
        for (j = i; j < wincount - 1; j++) {
            window_list[j] = window_list[j+1];
        }
        window_list[wincount - 1] = NULL;
        wincount--;
    }
    
    cleanup_process(pid);
    is_bg_dirty(TRUE);
}

void request_close_win(int window_id) {
    for (int i = 0; i < wincount; i++) {
        Window* win = window_list[i];
        if (win && win->id == window_id) {
            kprint("[GUI] request_close_win id=%d pid=%d title=%s\n",
                   win->id, win->pid, win->title);
            win->close_requested = TRUE;
            is_dirty(TRUE);
            return;
        }
    }
}

void switchstate(int mouse_x, int mouse_y, BOOL mouse_down, BOOL desktop_blocked) {
    for (int i = 0; i < button_count; i++) {
        icon_button_t* btn = button_list[i];
        BUTTON_STATE old_state = btn->state;
        int hit_height = btn->height;
        if (btn->label) {
            const FontInfo* font = get_font_info(FONT_DEFAULT);
            if (font) hit_height += font->height + 3;
        }
        BOOL is_hovering = (!(btn->is_desktop && desktop_blocked) &&
                            mouse_x >= btn->x && mouse_x <= btn->x + btn->width &&
                            mouse_y >= btn->y && mouse_y < btn->y + hit_height);

        if (is_hovering) {
            if (mouse_down) {
                btn->state = BUTTON_STATE_CLICKED;
            } else {
                btn->state = BUTTON_STATE_HOVER;
                if (old_state == BUTTON_STATE_CLICKED && btn->action) {
                    g_curr_r = btn->avg_r;
                    g_curr_g = btn->avg_g;
                    g_curr_b = btn->avg_b;
                    btn->action();
                }
            }
        } else {
            btn->state = BUTTON_STATE_NORMAL;
        }
        if (btn->state != old_state) is_dirty(TRUE);
    }
}

static uint32 g_mouse_save_buffer[32 * 32];
static int g_saved_mouse_x = -1;
static int g_saved_mouse_y = -1;
static int g_saved_mouse_w = 0;
static int g_saved_mouse_h = 0;

static Bitmap* g_badge_imgs[4] = { NULL };
static int g_badge_count = 0;
static BOOL g_assets_loaded = FALSE;
static Bitmap* g_plush_img = NULL;
static BOOL g_plush_loaded = FALSE;
static uint32* g_frame = NULL;
static size_t g_frame_size = 0;
static BOOL g_frame_valid = FALSE;
static BOOL g_frame_failed = FALSE;
static uint32* g_edit_frame = NULL;
static size_t g_edit_frame_size = 0;
static BOOL g_edit_frame_valid = FALSE;
static BOOL g_edit_frame_failed = FALSE;

static Bitmap* ita_load_badge_img(const char* path) {
    if (!path || !*path) return NULL;
    const char* extension = strrchr(path, '.');
    if (extension &&
        (strcmp(extension, ".wah") == 0 || strcmp(extension, ".WAH") == 0))
        return load_wah((char*)path);
    if (extension &&
        (strcmp(extension, ".png") == 0 || strcmp(extension, ".PNG") == 0))
        return load_png((char*)path);
    return NULL;
}

static BOOL ita_path_rendered(const char* path) {
    if (!path || !*path) return FALSE;
    Bitmap* image = ita_load_badge_img(path);
    if (!image) return FALSE;
    BOOL valid = image->data && image->width > 0 && image->height > 0;
    free_bmp(image);
    return valid;
}

static void ita_field_validate(PON_Comp* field) {
    if (!field || !field->data) return;
    PON_TextField_d* data = (PON_TextField_d*)field->data;
    if (!data->buffer || !data->buffer[0]) {
        data->text_color = RGB(245, 210, 120);
    } else {
        data->text_color = ita_path_rendered(data->buffer)
            ? RGB(80, 230, 120) : RGB(255, 90, 90);
    }
}

static void ita_path_change(PON_Comp* field, int rx, int ry) {
    (void)rx;
    (void)ry;
    ita_field_validate(field);
    is_dirty(TRUE);
}

static void ita_set_conf(const char* message, uint32 color) {
    if (!g_ita_confstat || !g_ita_confstat->data)
        return;
    PON_Text_d* text_data = (PON_Text_d*)g_ita_confstat->data;
    if (text_data->str) kfree(text_data->str);
    text_data->str = strdup(message);
    text_data->color = color;
}

static void ita_save_paths(PON_Comp* comp, int rx, int ry) {
    (void)comp;
    (void)rx;
    (void)ry;

    const char* paths[4];
    for (int i = 0; i < 4; i++) {
        if (!g_ita_path_fields[i] ||
            !g_ita_path_fields[i]->data) {
            kprint("[ita] badge path editor is unavailable\n");
            ita_set_conf("can't edit rn", RGB(255, 90, 90));
            return;
        }
        PON_TextField_d* data = (PON_TextField_d*)g_ita_path_fields[i]->data;
        paths[i] = data->buffer;
        ita_field_validate(g_ita_path_fields[i]);
        if (data->buffer[0] && !ita_path_rendered(data->buffer)) {
            ita_set_conf("invalid path!!", RGB(255, 90, 90));
            is_dirty(TRUE);
            return;
        }
    }

    if (config_save_element("badge_path", paths, 4) != 0) {
        ita_set_conf("Save failed", RGB(255, 90, 90));
        is_dirty(TRUE);
        return;
    }
    ita_load_spr();
    ita_set_conf("saved to config!", RGB(80, 230, 120));
    is_dirty(TRUE);
}

static void ita_build_pathpanel(void) {
    if (g_ita_panel) {
        for (int i = 0; i < 4; i++)
            ita_field_validate(g_ita_path_fields[i]);
        return;
    }

    const int panel_width = 350;
    const int panel_height = 214;
    int panel_x = (int)vbe_get_width() - panel_width - 12;
    if (panel_x < 0) panel_x = 0;

    g_ita_panel = PANEL(panel_x, 44, panel_width, panel_height, RGB(42, 30, 54));
    if (!g_ita_panel) {
        kprint("[ita] failed to create badge path editor\n");
        return;
    }

    PON_Comp* title = TEXT(12, 8, "images", RGB(255, 245, 255));
    if (title) PON_child(g_ita_panel, title);

    for (int i = 0; i < 4; i++) {
        char label_text[12];
        snprintf(label_text, sizeof(label_text), "#%d", i + 1);
        PON_Comp* label = TEXT(12, 39 + i * 32, label_text, RGB(225, 210, 235));
        if (label) PON_child(g_ita_panel, label);

        PON_Comp* field = TEXTFIELD(78, 34 + i * 32, 260, 24, 128);
        if (!field) {
            kprint("[ita] failed to create badge path field %d\n", i + 1);
            continue;
        }
        g_ita_path_fields[i] = field;
        field->on_change = ita_path_change;
        PON_TextField_d* data = (PON_TextField_d*)field->data;
        char* path = config_get_element("badge_path", i);
        if (path) {
            strncpy(data->buffer, path, data->max_len - 1);
            data->buffer[data->max_len - 1] = '\0';
            data->cursor_pos = strlen(data->buffer);
            kfree(path);
        }
        ita_field_validate(field);
        PON_child(g_ita_panel, field);
    }

    g_ita_confstat = TEXT(12, 180, "blanks are skipped!", RGB(245, 210, 120));
    if (g_ita_confstat)
        PON_child(g_ita_panel, g_ita_confstat);

    PON_Comp* save_button = BUTTON(232, 174, 106, 28, "SAVE", ita_save_paths);
    PON_Button_d* save_d = save_button->appdata;
    save_d->text_bold = TRUE;
    if (save_button) PON_child(g_ita_panel, save_button);
}

static void ita_init_edit(void) {
    g_edit_frame_valid = FALSE;
    g_frame_valid = FALSE;
    ita_build_pathpanel();
}

#define BADGE_R 84
#define BADGE_SPACING 140
#define PLUSH_PSECS 5

static BOOL ita_cache(uint32** buf, size_t* size, BOOL* failed, BOOL* valid) {
    size_t n = (size_t)vbe_get_width() * vbe_get_height() * sizeof(uint32);
    if (!n || *failed) return FALSE;
    if (!*buf || *size != n) {
        uint32* fresh = (uint32*)kmalloc(n);
        if (!fresh) {
            *failed = TRUE;
            uint32 heap_total = (uint32)((uintptr_t)g_kheap_end_addr -
                                         (uintptr_t)g_kheap_start_addr);
            kprint("[ita] failed to allocate cache (%u bytes; heap allocated=%u/%u bytes)\n",
                   (uint32)n, kheap_get_allocated_bytes(), heap_total);
            return FALSE;
        }
        if (*buf) kfree(*buf);
        *buf = fresh;
        *size = n;
    }
    memcpy(*buf, g_back_buffer, n);
    *valid = TRUE;
    return TRUE;
}

static BOOL cache_set_frame(void) {
    return ita_cache(&g_frame, &g_frame_size, &g_frame_failed, &g_frame_valid);
}

static BOOL cache_edit_frame(void) {
    return ita_cache(&g_edit_frame, &g_edit_frame_size, &g_edit_frame_failed, &g_edit_frame_valid);
}

static void restore_frame(void) {
    memcpy(g_back_buffer, g_frame, g_frame_size);
}

static void restore_edit_frame(void) {
    memcpy(g_back_buffer, g_edit_frame, g_edit_frame_size);
}

static void _restore_mouse_bg() {
    if (g_saved_mouse_x == -1) return;

    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();

    for (int y = 0; y < g_saved_mouse_h; y++) {
        int sy = g_saved_mouse_y + y;
        if (sy >= 0 && sy < screen_h) {
            for (int x = 0; x < g_saved_mouse_w; x++) {
                int sx = g_saved_mouse_x + x;
                if (sx >= 0 && sx < screen_w) {
                    g_back_buffer[sy * screen_w + sx] = g_mouse_save_buffer[y * 32 + x];
                }
            }
        }
    }
    g_saved_mouse_x = -1;
}

static void _save_mouse_bg(int x, int y, int w, int h) {
    if (w > 32) w = 32;
    if (h > 32) h = 32;

    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();

    g_saved_mouse_x = x;
    g_saved_mouse_y = y;
    g_saved_mouse_w = w;
    g_saved_mouse_h = h;

    for (int sy = 0; sy < h; sy++) {
        int py = y + sy;
        if (py >= 0 && py < screen_h) {
            for (int sx = 0; sx < w; sx++) {
                int px = x + sx;
                if (px >= 0 && px < screen_w) {
                    g_mouse_save_buffer[sy * 32 + sx] = g_back_buffer[py * screen_w + px];
                }
            }
        }
    }
}

static void ita_badge(int center_x, int center_y, int radius, Bitmap* image) {
    circle(center_x + 2, center_y + 3, radius + 2, RGBA(12, 8, 24, 200));
    circle(center_x, center_y, radius, RGB(234, 173, 237));
    circle(center_x, center_y, radius - 3, RGB(232, 175, 245));
    circle(center_x, center_y, radius, RGB(255, 242, 210));

    if (!image || !image->data || image->width <= 0 || image->height <= 0) return;

    int image_radius = radius - 6;
    int image_diameter = image_radius * 2 + 1;

    int source_side = image->width < image->height ? image->width : image->height;

    int source_x = (image->width - source_side) / 2;
    int source_y = (image->height - source_side) / 2;
    int image_radius_squared = image_radius * image_radius;

    for (int dy = -image_radius; dy <= image_radius; dy++) {
        for (int dx = -image_radius; dx <= image_radius; dx++) {
            if (dx * dx + dy * dy > image_radius_squared)
                continue;

            int source_x_offset = (dx + image_radius) * source_side / image_diameter;
            int source_y_offset = (dy + image_radius) * source_side / image_diameter;

            uint32 color = image->data[
                (source_y + source_y_offset) * image->width +
                source_x + source_x_offset];

            pixel(center_x + dx, center_y + dy, color);
        }
    }
}

static void ita_img(int center_x, int top_y, int img_w, int img_h) {
    if (!g_plush_img || !g_plush_img->data ||
        g_plush_img->width <= 0 || g_plush_img->height <= 0 ||
        img_w <= 0 || img_h <= 0)
        return;

    int source_width = g_plush_img->width;
    int source_height = g_plush_img->height;
    int left_x = center_x - img_w / 2;
    for (int y = 0; y < img_h; y++) {
        int source_y = y * source_height / img_h;
        for (int x = 0; x < img_w; x++) {
            int source_x = x * source_width / img_w;
            pixel(left_x + x, top_y + y, g_plush_img->data[source_y * source_width + source_x]);
        }
    }
}

static void ita_load_images(void) {
    if (!g_assets_loaded) {
        g_assets_loaded = TRUE;
        for (int i = 0; i < 4; i++) {
            char* badge_path = config_get_element("badge_path", i);
            if (!badge_path) break;
            if (!badge_path[0]) {
                kfree(badge_path);
                continue;
            }
            Bitmap* image = ita_load_badge_img(badge_path);
            if (!image) {
                kprint("[ita] failed to load %s\n", badge_path);
                kfree(badge_path);
                continue;
            }
            g_badge_imgs[g_badge_count++] = image;
            kfree(badge_path);
        }
    }
    if (!g_plush_loaded) {
        g_plush_loaded = TRUE;
        char* plush_path = config_get_str("plush_path");
        if (!plush_path) {
            kprint("[ita] config has no plush_path\n");
            return;
        }
        g_plush_img = load_png(plush_path);
        if (!g_plush_img)
            kprint("[ita] failed to load %s\n", plush_path);
        kfree(plush_path);
    }
}

static void ita_load_spr(void) {
    for (int i = 0; i < g_badge_count; i++) {
        free_bmp(g_badge_imgs[i]);
        g_badge_imgs[i] = NULL;
    }
    g_badge_count = 0;
    g_assets_loaded = FALSE;
    ita_free_spr();
    g_frame_valid = FALSE;
    g_edit_frame_valid = FALSE;
}

static int eval_bag_r(int screen_w, int screen_h) {
    int panel_width = screen_w * 3 / 4;
    int radius = BADGE_R;
    if (radius * 2 > panel_width) radius = panel_width / 2;
    if (radius * 2 > screen_h / 3) radius = screen_h / 6;
    return radius;
}

static void init_badges(int screen_w, int screen_h) {
    if (g_badges_init) return;

    int radius = eval_bag_r(screen_w, screen_h);
    int badge_margin = radius + 60;
    int first_row_y = 36 + 42 + radius;
    int last_row_y = screen_h - 42 - radius;
    int vertical_span = last_row_y - first_row_y;
    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 4; column++) {
            int index = row * 4 + column;
            g_badge_x[index] = badge_margin + column * BADGE_SPACING;
            g_badge_y[index] = first_row_y + row * vertical_span / 2;
        }
    }
    g_badges_init = TRUE;
}

static void ita_handle_edits(void) {
    extern int g_mouse_x_pos, g_mouse_y_pos;
    extern int m_width, m_height;
    extern MOUSE_STATUS g_status;

    int screen_w = (int)vbe_get_width();
    int screen_h = (int)vbe_get_height();
    int radius = eval_bag_r(screen_w, screen_h);
    int mouse_x = g_mouse_x_pos + m_width / 2;
    int mouse_y = g_mouse_y_pos + m_height / 2;
    BOOL mouse_down = g_status.left_button;

    init_badges(screen_w, screen_h);
    BOOL panel_hit = g_ita_panel &&
        mouse_x >= g_ita_panel->x &&
        mouse_x < g_ita_panel->x + g_ita_panel->width &&
        mouse_y >= g_ita_panel->y &&
        mouse_y < g_ita_panel->y + g_ita_panel->height;
    PON_MouseEvent panel_event = PON_MOUSE_MOVE;
    if (mouse_down != g_ita_edit_mdown) panel_event = mouse_down ? PON_MOUSE_DOWN : PON_MOUSE_UP;
    if (g_ita_panel) handle_mouse(g_ita_panel, 0, 0, mouse_x, mouse_y, panel_event);

    if (mouse_down && !g_ita_edit_mdown) {
        if (panel_hit) {
            g_ita_edit_mdown = mouse_down;
            return;
        }
        for (int row = 2; row >= 0 && g_badge_drag == -1; row--) {
            for (int column = 0; column < 4; column++) {
                int index = row * 4 + column;
                int dx = mouse_x - g_badge_x[index];
                int dy = mouse_y - g_badge_y[index];
                if (dx * dx + dy * dy <= radius * radius) {
                    g_badge_drag = index;
                    g_drag_ofs_x = dx;
                    g_drag_ofs_y = dy;
                    break;
                }
            }
        }
    }

    if (mouse_down && g_badge_drag != -1) {
        int index = g_badge_drag;
        int x = mouse_x + g_drag_ofs_x;
        int y = mouse_y + g_drag_ofs_y;
        if (x < radius) x = radius;
        if (x > screen_w - radius) x = screen_w - radius;
        if (y < radius) y = radius;
        if (y > screen_h - radius) y = screen_h - radius;
        if (g_badge_x[index] != x ||
            g_badge_y[index] != y) {
            g_badge_x[index] = x;
            g_badge_y[index] = y;
            if (!g_edit_frame_valid) g_frame_valid = FALSE;
        }
    }
    if (!mouse_down)
        g_badge_drag = -1;
    g_ita_edit_mdown = mouse_down;
}

#define SS_SPR_MAX 4
#define SS_BAG_X 14
#define SS_BAG_Y 44
#define SS_SPARKLES 12
#define SS_DOT 30

typedef struct { int x, y, w, h; } ss_box;

static uint32* g_ss_spr[SS_SPR_MAX];
static int* g_ss_hw;
static int g_ss_rad, g_ss_nspr;

static void ita_free_spr(void) {
    for (int i = 0; i < SS_SPR_MAX; i++) {
        if (g_ss_spr[i]) kfree(g_ss_spr[i]);
        g_ss_spr[i] = NULL;
    }
    if (g_ss_hw) kfree(g_ss_hw);
    g_ss_hw = NULL;
    g_ss_rad = g_ss_nspr = 0;
}

static void ita_release_cache(void) {
    for (int i = 0; i < g_badge_count; i++) {
        free_bmp(g_badge_imgs[i]);
        g_badge_imgs[i] = NULL;
    }
    g_badge_count = 0;
    g_assets_loaded = FALSE;
    ita_free_spr();

    if (g_plush_img) {
        free_bmp(g_plush_img);
        g_plush_img = NULL;
    }
    g_plush_loaded = FALSE;

    if (g_frame) {
        kfree(g_frame);
        g_frame = NULL;
        g_frame_size = 0;
    }
    g_frame_valid = FALSE;
    g_frame_failed = FALSE;

    if (g_edit_frame) {
        kfree(g_edit_frame);
        g_edit_frame = NULL;
        g_edit_frame_size = 0;
    }
    g_edit_frame_valid = FALSE;
    g_edit_frame_failed = FALSE;
}

static ss_box ss_bag(int W, int H) {
    ss_box b = { SS_BAG_X, SS_BAG_Y, W * 3 / 4 - SS_BAG_X, H - SS_BAG_Y - 14 };
    return b;
}

static int ss_clamp(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

static uint32 ss_ms(void) {
    uint32 hz = g_refresh_hz;
    return (timer_ticks / hz % 3600) * 1000 + timer_ticks % hz * 1000 / hz;
}

static int ss_deg(uint32 ms, uint32 period, int shift) {
    return (int)((ms % period) * 360 / period) + shift;
}

static void ss_build(uint32* d, int r, Bitmap* im) {
    int D = r * 2 + 1, ir = r - 6, side = 0, ox = 0, oy = 0;
    BOOL ok = im && im->data && im->width > 0 && im->height > 0;
    if (ok) {
        side = im->width < im->height ? im->width : im->height;
        ox = (im->width - side) / 2;
        oy = (im->height - side) / 2;
    }
    for (int y = -r; y <= r; y++) {
        for (int x = -r; x <= r; x++) {
            int q = x * x + y * y;
            uint32 c = 0;
            if (q <= r * r) {
                int sh = -(x + y) * 40 / (2 * r);
                if (q > (r - 3) * (r - 3)) {
                    c = RGB(ss_clamp(238 + sh), ss_clamp(210 + sh), ss_clamp(156 + sh));
                } else {
                    c = RGB(47, 29, 66);
                    if (ok && q <= ir * ir) {
                        uint32 p = im->data[(oy + (y + ir) * side / (2 * ir + 1)) * im->width + ox + (x + ir) * side / (2 * ir + 1)];
                        if (p) c = p;
                    }
                }
            }
            d[(y + r) * D + x + r] = c;
        }
    }
}

static BOOL ss_ensure(int r) {
    if (g_ss_rad == r && g_ss_nspr) return TRUE;
    ita_free_spr();
    int D = r * 2 + 1, n = g_badge_count ? g_badge_count : 1;
    if (n > SS_SPR_MAX) n = SS_SPR_MAX;
    if (!(g_ss_hw = (int*)kmalloc(sizeof(int) * D))) return FALSE;
    for (int i = 0; i < D; i++) {
        int dy = i - r, dx = r;
        while (dx > 0 && dx * dx + dy * dy > r * r) dx--;
        g_ss_hw[i] = dx;
    }
    for (int i = 0; i < n; i++) {
        if (!(g_ss_spr[i] = (uint32*)kmalloc((size_t)D * D * sizeof(uint32)))) {
            ita_free_spr();
            return FALSE;
        }
        ss_build(g_ss_spr[i], r, g_badge_count ? g_badge_imgs[i] : NULL);
    }
    g_ss_rad = r;
    g_ss_nspr = n;
    return TRUE;
}

static void ss_blit(const uint32* s, int r, int cx, int cy) {
    int W = (int)vbe_get_width(), H = (int)vbe_get_height(), D = r * 2 + 1;
    for (int row = 0; row < D; row++) {
        int y = cy - r + row;
        if (y < 0 || y >= H) continue;
        int hw = g_ss_hw[row];
        for (int c = r - hw, x = cx - r + c; c <= r + hw; c++, x++)
            if (x >= 0 && x < W) g_back_buffer[y * W + x] = s[row * D + c];
    }
}

static void ss_dots(uint32 ms, ss_box b) {
    int x0 = b.x + 20, y0 = b.y + 20, x1 = b.x + b.w - 20, y1 = b.y + b.h - 20;
    int off = (int)(ms / 50 % (SS_DOT * 2));
    for (int k = 0, y = y0 - SS_DOT * 2 + off; y < y1; y += SS_DOT, k++) {
        for (int x = x0 - SS_DOT + off % SS_DOT + (k & 1) * SS_DOT / 2; x < x1; x += SS_DOT) {
            int l = x < x0 ? x0 : x, t = y < y0 ? y0 : y;
            int r = x + 3 > x1 ? x1 : x + 3, d = y + 3 > y1 ? y1 : y + 3;
            if (r > l && d > t) rect(l, t, r - l, d - t, RGB(255, 244, 250));
        }
    }
}

static void ss_sparkles(uint32 ms, ss_box b) {
    if (b.w < 120 || b.h < 120) return;
    for (int i = 0; i < SS_SPARKLES; i++) {
        int x = b.x + 30 + (i * 977) % (b.w - 60), y = b.y + 40 + (i * 613) % (b.h - 70);
        int s = (_sinx1000(ss_deg(ms, 2000, i * 72)) + 1000) * 5 / 2000;
        if (s < 1) continue;
        rect(x - s, y, s * 2 + 1, 1, RGBA(255, 246, 255, 150 + s * 20));
        rect(x, y - s, 1, s * 2 + 1, RGBA(255, 246, 255, 150 + s * 20));
    }
}

static void render_ita_badge() {
    ita_load_images();
    int W = (int)vbe_get_width(), H = (int)vbe_get_height();
    int r = eval_bag_r(W, H), n = g_badge_count;
    ss_box bag = ss_bag(W, H);
    uint32 ms = ss_ms();
    init_badges(W, H);
    BOOL ok = ss_ensure(r);

    ss_dots(ms, bag);
    for (int row = 0; row < 3; row++) {
        for (int col = 3; col >= 0; col--) {
            int i = row * 4 + col;
            int k = n == 2 ? (row + col) % 2 : (n == 3 ? row : (n >= 4 ? col : 0));
            int cx = g_badge_x[i], cy = g_badge_y[i], ox = 0, oy = 0;
            cx += ox;
            cy += oy;
            if (!ok || k >= g_ss_nspr) {
                ita_badge(cx, cy, r, n ? g_badge_imgs[k] : NULL);
                continue;
            }
            circle_f(cx + 3, cy + 4, r + 1, RGBA(12, 8, 24, 150));
            ss_blit(g_ss_spr[k], r, cx, cy);
        }
    }
    ss_sparkles(ms, bag);
}

static void render_ita_bag(int W, int H) {
    ss_box b = ss_bag(W, H);
    int x = b.x, y = b.y, w = b.w, h = b.h;
    if (w < 120 || h < 120) return;

    rrect_fill(x + 6, y + 8, w, h, 22, RGBA(0, 0, 0, 110));
    rrect_fill(x, y, w, h, 22, RGB(214, 168, 198));
    rrect_grad(x + 4, y + 4, w - 8, h - 8, 18, RGB(247, 228, 240), RGB(236, 208, 232));
    rrect_grad(x + 12, y + 12, w - 24, h - 24, 14, RGB(255, 226, 240), RGB(214, 200, 248));

    static const int band[2][3] = { { 70, 48, 20 }, { 170, 16, 14 } };
    for (int yy = y + 16; yy < y + h - 16; yy++) {
        for (int i = 0; i < 2; i++) {
            int l = x + 12 + band[i][0] + (yy - y) * 2 / 3, r = l + band[i][1];
            if (l < x + 18) l = x + 18;
            if (r > x + w - 18) r = x + w - 18;
            if (r > l) rect(l, yy, r - l, 1, RGBA(255, 255, 255, band[i][2]));
        }
    }

    for (int k = 22; k < w - 22; k += 12) {
        rect(x + k, y + 8, 6, 1, RGB(200, 150, 185));
        rect(x + k, y + h - 9, 6, 1, RGB(200, 150, 185));
    }
    for (int k = 22; k < h - 22; k += 12) {
        rect(x + 8, y + k, 1, 6, RGB(200, 150, 185));
        rect(x + w - 9, y + k, 1, 6, RGB(200, 150, 185));
    }
}

static void ita_base(void) {
    int W = (int)vbe_get_width(), H = (int)vbe_get_height();
    ita_load_images();
    rect(0, 0, W, H, RGBA(0, 0, 0, 160));
    render_ita_bag(W, H);
    if (g_ita_is_edit) cache_edit_frame();
}

static int eval_jump_ofs(uint32 elapsed, uint32 period, int jump_height) {
    uint32 phase = elapsed % period, half = period / 2;
    BOOL rising = phase < half;
    uint32 p = (rising ? phase : phase - half) * 1000 / half;
    uint32 q = rising ? 1000 - p : p;
    return (int)((uint32)jump_height * (1000 - q * q / 1000) / 1000);
}

static void ss_pouch(int x, int y, int w, int h) {
    rrect_fill_border(x, y, w, h, 14, 2, RGBA(255, 255, 255, 30), RGBA(255, 255, 255, 120));
    rect(x + 8, y + 4, w - 16, 11, RGBA(255, 255, 255, 70));
    rect(x + 8, y + 9, w - 16, 1, RGBA(150, 120, 160, 150));
    for (int k = 0; k + 8 <= w - 20; k += 8) {
        rect(x + 12 + k, y + 5, 3, 4, RGB(255, 255, 255));
        rect(x + 15 + k, y + 10, 5, 4, RGB(238, 210, 156));
    }
}

static void draw_ita_splush(void) {
    int W = (int)vbe_get_width(), H = (int)vbe_get_height(), pad = 10, m = 12;
    uint32 hz = g_refresh_hz;
    int px = W * 3 / 4 + m, pw = W - m - px;
    int ih = (pw - pad * 2) * 198 / 141;
    if (ih > H / 2) ih = H / 2;
    if (ih < 1) return;
    int iw = ih * 141 / 198, ph = ih + pad + 16;
    int jump = H - ph - m * 2 - 32;
    if (jump < 0) jump = 0;
    int py = H - ph - m - eval_jump_ofs(timer_ticks, hz * PLUSH_PSECS, jump);
    ita_img(px + pw / 2, py + 16, iw, ih);
    ss_pouch(px, py, pw, ph);
}

static BOOL gui_needs_animated_refresh(void) {
    if (beebs_allow_redraw() || g_gsh_draw) return TRUE;

    for (int i = 0; i < wincount; i++) {
        Window* win = window_list[i];
        if (win && (win->animated_refresh || win->split_anim_active ||
                    win->pixelate_is_active))
            return TRUE;
    }

    return FALSE;
}

static BOOL gui_beebs_allow_partial(void) {
    return !g_force_render && !g_bg_dirty && !g_full_redraw_requested &&
           !g_gsh_draw && !g_loc_hitray && !g_loc_highlight &&
           wincount == 0 && !notif_active() &&
           g_icon_preload_idx >= button_count &&
           beebs_allow_partial();
}

void redraw_all() {
    extern int g_mouse_x_pos, g_mouse_y_pos;
    extern int m_width, m_height;
    static int last_gui_mouse_x, last_gui_mouse_y = -1;
    static uint32 last_tick, last_frame_time = 0;

    int old_mouse_x = g_saved_mouse_x;
    int old_mouse_y = g_saved_mouse_y;
    int old_mouse_w = g_saved_mouse_w;
    int old_mouse_h = g_saved_mouse_h;

    _restore_mouse_bg();
    BOOL active = ita_active();
    size_t fb_size = (size_t)vbe_get_width() * vbe_get_height() * sizeof(uint32);
    if (g_frame_valid &&
        g_frame_size != fb_size)
        g_frame_valid = FALSE;
    if (g_edit_frame_valid &&
        g_edit_frame_size != fb_size)
        g_edit_frame_valid = FALSE;
    if (!active) {
        ita_release_cache();
    } else if (!g_frame_valid) {
        is_bg_dirty(TRUE);
    }

    if (g_loc_hitray) {
        int hover_id = g_loc_hitray(
            g_mouse_x_pos + m_width / 2,
            g_mouse_y_pos + m_height / 2,
            g_loc_select);
        if (hover_id != g_loc_hover_idx) {
            g_loc_hover_idx = hover_id;
            is_bg_dirty(TRUE);
        }
    }

    if (button_count > 0 && g_icon_preload_idx < button_count) {
        icon_button_t* btn = button_list[g_icon_preload_idx];
        if (btn && btn->icon_path && !btn->icon_pixel_data) {
            load_icon_data(btn);
            if (btn->icon_pixel_data) {
                g_screen_dirty = TRUE;
                g_full_redraw_requested = TRUE;
            }
        }
        g_icon_preload_idx++;
        if (g_icon_preload_idx >= button_count) {
            g_icon_preload_idx = button_count;
        }
    }

    //keep thos ahead of frame limit
    static BOOL input_pending = FALSE;
    static uint32 last_key_events = 0;
    static int last_buttons = 0;
    static int latch_x = -1, lacth_y = -1;
    int buttons = (g_status.left_button ? 1 : 0) | (g_status.right_button || g_r_clicked ? 2 : 0);
    uint32 key_events = kb_event_count();
    if (buttons || buttons != last_buttons || key_events != last_key_events ||
        g_mouse_x_pos != latch_x || g_mouse_y_pos != lacth_y) {
        input_pending = TRUE;
    }
    last_buttons = buttons;
    last_key_events = key_events;
    latch_x = g_mouse_x_pos;
    lacth_y = g_mouse_y_pos;

    uint32 target_fps = active ? (g_ita_is_edit && g_edit_frame_valid ? 60 : (g_frame_valid ? 30 : 5)) : BRAIN_TICKS;
    uint32 ticks_per_frame = g_timer_hz / target_fps;
    if (ticks_per_frame == 0) ticks_per_frame = 1;
    if (timer_ticks - last_frame_time < ticks_per_frame) return;

    BOOL mouse_moved = (g_mouse_x_pos != last_gui_mouse_x || g_mouse_y_pos != last_gui_mouse_y);
    uint32 refresh_hz = g_refresh_hz;
    // idle
    uint32 refresh_interval = (refresh_hz + 3) / 4;
    if (gui_needs_animated_refresh()) refresh_interval = (refresh_hz + 19) / 20;
    if (refresh_interval == 0) refresh_interval = 1;

    if (!active) {
        if (input_pending) is_dirty(TRUE);
        else if (beebs_frame_hungy()) {
            if (gui_beebs_allow_partial()) gui_sprite_dirty();
            else is_dirty(TRUE);
        }
    }
    input_pending = FALSE;

    BOOL kronii_refresh = (timer_ticks - last_tick >= refresh_interval);
    if (kronii_refresh) {
        last_tick = timer_ticks;
        if (!mouse_moved && gui_beebs_allow_partial()) gui_sprite_dirty();
        else is_dirty(TRUE);
    }

    if (active && ((g_ita_is_edit && g_edit_frame_valid) || g_frame_valid)) {
        if (g_ita_is_edit && g_edit_frame_valid) {
            restore_edit_frame();
        } else {
            restore_frame();
        }
        render_ita_badge();
        draw_ita_splush();
        if (g_ita_is_edit) {
            if (g_ita_panel) PON_render(g_ita_panel, 0, 0);
            extern void m_render(int x, int y);
            m_render(g_mouse_x_pos, g_mouse_y_pos);
        }
        g_saved_mouse_x = -1;
        g_screen_dirty = FALSE;
        last_frame_time = timer_ticks;
        swapbuf();
        record_render_frame();
        last_gui_mouse_x = g_mouse_x_pos;
        last_gui_mouse_y = g_mouse_y_pos;
        return;
    }

    if (g_screen_dirty && g_sprite_dirty && !mouse_moved &&
        gui_beebs_allow_partial()) {
        int sprite_x, sprite_y, sprite_w, sprite_h;
        if (beebs_get_bounds(&sprite_x, &sprite_y, &sprite_w, &sprite_h) &&
            sprite_y + sprite_h + 64 >= (int)vbe_get_height()) {
            int damage_x = sprite_x - 32;
            int damage_y = sprite_y - 32;
            int damage_w = sprite_w + 64;
            int damage_h = sprite_h + 96;

            g_screen_dirty = FALSE;
            g_sprite_dirty = FALSE;
            g_full_redraw_requested = FALSE;
            set_clip(damage_x, damage_y, damage_w, damage_h);
            wllp_rendcache_region(damage_x, damage_y, damage_w, damage_h);

            rect_grad(0, 0, vbe_get_width(), 36, RGB(110, 80, 140), RGB(160, 120, 185));
            rect_grad(0, 0, vbe_get_width(), 16, RGB(230, 210, 245), RGB(190, 160, 220));
            rect(0, 36, vbe_get_width(), 1, RGB(225, 215, 250));

            static time_t partial_time;
            get_time(&partial_time);
            draw_clock(&partial_time, CLOCK_X, CLOCK_Y);
            draw_perf_widget();

            for (int i = 0; i < button_count; i++) {
                icon_button_t* btn = button_list[i];
                button_v(btn->x, btn->y, btn->width, btn->height, btn->state,
                         btn->avg_r, btn->avg_g, btn->avg_b);
                if (btn->icon_pixel_data) draw_icon_glyph(btn);
                draw_icon_label(btn);
            }

            notif();
            spawn_the_child();
            reset_clip();

            int new_x, new_y, new_w, new_h;
            BOOL sprite_still_partial =
                beebs_allow_partial() &&
                beebs_get_bounds(&new_x, &new_y, &new_w, &new_h) &&
                new_x >= damage_x && new_y >= damage_y &&
                new_x + new_w <= damage_x + damage_w &&
                new_y + new_h + 32 <= damage_y + damage_h &&
                !g_bg_dirty && !g_full_redraw_requested;
            if (!sprite_still_partial) {
                g_screen_dirty = TRUE;
                g_bg_dirty = TRUE;
                g_full_redraw_requested = TRUE;
                g_sprite_dirty = FALSE;
                return;
            }

            int mw = (m_width > 0) ? m_width + 1 : 32;
            int mh = (m_height > 0) ? m_height + 1 : 32;
            _save_mouse_bg(g_mouse_x_pos, g_mouse_y_pos, mw, mh);
            extern void m_render(int x, int y);
            m_render(g_mouse_x_pos, g_mouse_y_pos);

            swapbuf_region(damage_x, damage_y, damage_w, damage_h);
            if (old_mouse_x != -1) {
                swapbuf_region(old_mouse_x, old_mouse_y, old_mouse_w, old_mouse_h);
            }
            swapbuf_region(g_mouse_x_pos, g_mouse_y_pos, mw, mh);
            record_render_frame();
            last_frame_time = timer_ticks;
            last_gui_mouse_x = g_mouse_x_pos;
            last_gui_mouse_y = g_mouse_y_pos;
            return;
        }
    }
    
    if (!g_force_render && !g_screen_dirty && !mouse_moved && !kronii_refresh) return;
    last_frame_time = timer_ticks;

    if (g_screen_dirty) {
        g_screen_dirty = FALSE;
        g_sprite_dirty = FALSE;
        g_full_redraw_requested = FALSE;
        if (g_bg_dirty || beebs_get_bounds(NULL, NULL, NULL, NULL)) {
            wllp_rendcache();
            g_bg_dirty = FALSE;
        }

        rect_grad(0, 0, vbe_get_width(), 36, RGB(110, 80, 140), RGB(160, 120, 185));
        rect_grad(0, 0, vbe_get_width(), 16, RGB(230, 210, 245), RGB(190, 160, 220));
        rect(0, 36, vbe_get_width(), 1, RGB(225, 215, 250));

        static time_t t;
        get_time(&t);
        draw_clock(&t, CLOCK_X, CLOCK_Y);
        draw_perf_widget();

        for (int i = 0; i < button_count; i++) {
            icon_button_t* btn = button_list[i];
            button_v(btn->x, btn->y, btn->width, btn->height, btn->state, btn->avg_r, btn->avg_g, btn->avg_b);
            if (btn->icon_pixel_data) draw_icon_glyph(btn);
            draw_icon_label(btn);
        }

        notif();
        draw_all_win();
        if (g_gsh_draw) g_gsh_draw(g_gsh_ctx);
        spawn_the_child();
        win_eye();
        if (g_loc_hover_idx != -1 && g_loc_highlight) {
            g_loc_highlight(g_loc_hover_idx, g_loc_select);
        }
        if (active) {
            ita_base();
            if (cache_set_frame()) g_saved_mouse_x = -1;
            render_ita_badge();
            draw_ita_splush();
            if (g_ita_is_edit) {
                if (g_ita_panel) PON_render(g_ita_panel, 0, 0);
                extern void m_render(int x, int y);
                m_render(g_mouse_x_pos, g_mouse_y_pos);
            }
        }
        //recapture
        int mw = (m_width > 0) ? m_width + 1 : 32;
        int mh = (m_height > 0) ? m_height + 1 : 32;
        if (active) {
            g_saved_mouse_x = -1;
        } else {
            _save_mouse_bg(g_mouse_x_pos, g_mouse_y_pos, mw, mh);
            extern void m_render(int x, int y);
            m_render(g_mouse_x_pos, g_mouse_y_pos);
        }
        swapbuf();
        record_render_frame();
    } else if (mouse_moved && !active) {
        int mw = (m_width > 0) ? m_width + 1 : 32;
        int mh = (m_height > 0) ? m_height + 1 : 32;
        _save_mouse_bg(g_mouse_x_pos, g_mouse_y_pos, mw, mh);

        extern void m_render(int x, int y);
        m_render(g_mouse_x_pos, g_mouse_y_pos);

        if (old_mouse_x != -1) {
            swapbuf_region(old_mouse_x, old_mouse_y, old_mouse_w, old_mouse_h);
        }
        swapbuf_region(g_mouse_x_pos, g_mouse_y_pos, mw, mh);
    }

    last_gui_mouse_x = g_mouse_x_pos;
    last_gui_mouse_y = g_mouse_y_pos;
}

BOOL is_drag_win(void) {
    return g_dragging_win != NULL || g_resizing_win != NULL;
}

void free_icn(icon_button_t* btn) {
    if (btn) {
        if (btn->icon_pixel_data) {
            kfree(btn->icon_pixel_data);
            btn->icon_pixel_data = NULL;
        }
        if (btn->icon_path) {
            kfree(btn->icon_path);
            btn->icon_path = NULL;
        }
        kfree(btn);
    }
}

BOOL get_icn_col(const char* icon_path, uint8* r, uint8* g, uint8* b) {
    if (!icon_path) return FALSE;
    for (int i = 0; i < button_count; i++) {
        if (button_list[i]->icon_path && strcmp(button_list[i]->icon_path, icon_path) == 0) {
            if (r) *r = button_list[i]->avg_r;
            if (g) *g = button_list[i]->avg_g;
            if (b) *b = button_list[i]->avg_b;
            return TRUE;
        }
    }
    return FALSE;
}

void handle_scroll_event(int mouse_x, int mouse_y, int scroll_delta) {
    valid_refs();

    Window* win_under_mouse = NULL;
    for (int i = wincount - 1; i >= 0; i--) {
        Window* win = window_list[i];
        if (!win) continue;
        if (mouse_x >= win->x && mouse_x < win->x + win->width &&
            mouse_y >= win->y && mouse_y < win->y + win->height) {
            win_under_mouse = win;
            break;
        }
    }

    if (guide_scroll(win_under_mouse, mouse_x, mouse_y, scroll_delta)) return;

    if (win_under_mouse && win_under_mouse->on_scroll) {
        win_under_mouse->on_scroll(win_under_mouse, scroll_delta);
        is_dirty(TRUE);
    }
}

void gui_cleanup() {
    cancel_picker();
    resize_cursor(NONE, FALSE, FALSE);

    if (g_ita_panel) {
        PON_free(g_ita_panel);
        g_ita_panel = NULL;
        for (int i = 0; i < 4; i++) g_ita_path_fields[i] = NULL;
        g_ita_confstat = NULL;
    }

    ita_release_cache();

    for (int i = 0; i < button_count; i++) {
        if (button_list[i]) {
            free_icn(button_list[i]);
            button_list[i] = NULL;
        }
    }
    button_count = 0;

    if (g_close_icon) {
        free_preloaded_bmp(g_close_icon);
        g_close_icon = NULL;
    }
    if (g_expand_icon) {
        free_preloaded_bmp(g_expand_icon);
        g_expand_icon = NULL;
    }

    g_dragging_win = NULL;
    g_resizing_win = NULL;
    g_mdown_titlebar = FALSE;

    for (int i = 0; i < wincount; i++) {
        if (window_list[i]) {
            kprint("[GUI] cleanup closing window %d\n", window_list[i]->id);
            close_win(window_list[i]->id);
        }
    }
}

Window* get_active_win() {
    if (wincount > 0) {
        return window_list[wincount - 1];
    }
    return NULL;
}

Window* get_win_by_pid(int pid) {
    for (int i = 0; i < wincount; i++) {
        if (window_list[i] && window_list[i]->pid == pid) {
            return window_list[i];
        }
    }
    return NULL;
}

int get_win_count(void) { return wincount; }

Window* get_win(int index) {
    if (index < 0 || index >= wincount) return NULL;
    return window_list[index];
}

#define CLAMP_U8(v) ((uint8)((int)(v) > 255 ? 255 : ((int)(v) < 0 ? 0 : (int)(v))))

void button_v(int x, int y, int width, int height, BUTTON_STATE state, uint8 r, uint8 g, uint8 b) {
    int ri = r, gi = g, bi = b;

    int gray = (ri + gi + bi) / 3;
    ri = (ri * 7 / 10) + (gray * 3 / 10) + 12;
    gi = (gi * 7 / 10) + (gray * 3 / 10);
    bi = (bi * 7 / 10) + (gray * 3 / 10);

    ri = ri > 255 ? 255 : ri;

    uint32 face = RGB(ri, gi, bi);
    uint32 light_shad = RGB(CLAMP_U8(ri + 20), CLAMP_U8(gi + 20), CLAMP_U8(bi + 10));
    uint32 dark_shad = RGB(ri * 7 / 10, gi * 7 / 10, bi * 7 / 10);

    uint32 face_color = face;
    uint32 top_left_shadow = light_shad;
    uint32 bottom_right_shadow = dark_shad;

    if (state == BUTTON_STATE_HOVER) {
        face_color = RGB(ri * 9 / 10, gi * 9 / 10, bi * 9 / 10);
    } else if (state == BUTTON_STATE_CLICKED) {
        face_color = RGB(CLAMP_U8(ri - 15), CLAMP_U8(gi - 15), CLAMP_U8(bi - 10));
        top_left_shadow = dark_shad;
        bottom_right_shadow = light_shad;
    }

    rect(x, y, width, height, light_shad);
    rect(x + 2, y + 2, width - 2, height - 2, bottom_right_shadow);
    rect(x, y, width - 2, height - 2, top_left_shadow);
    rect(x + 2, y + 2, width - 4, height - 4, face_color);
}

void button(int x, int y, int width, int height, BUTTON_STATE state) {
    button_v(x, y, width, height, state, 195, 180, 225);
}

static void add_icon(int x, int y, int width, int height, const char* icon_path,
                     const char* label, button_action_t action, BOOL is_desktop) {
    if (button_count >= MAX_BUTTONS) return;

    icon_button_t* btn = (icon_button_t*)kmalloc(sizeof(icon_button_t));
    if (!btn) {
        kprint("[GUI] failed to allocate desktop icon\n");
        return;
    }
    memset(btn, 0, sizeof(*btn));
    btn->x = x;
    btn->y = y;
    btn->width = width;
    btn->height = height;
    btn->action = action;
    btn->state = BUTTON_STATE_NORMAL;
    btn->label = label;
    btn->is_desktop = is_desktop;
    btn->avg_r = 195; btn->avg_g = 180; btn->avg_b = 225;
    
    if (icon_path) {
        btn->icon_path = (char*)kmalloc(strlen(icon_path) + 1);
        if (!btn->icon_path) {
            kfree(btn);
            kprint("[GUI] failed to allocate desktop icon path\n");
            return;
        }
        strcpy(btn->icon_path, icon_path);
    }

    button_list[button_count++] = btn;
}

void icon(int x, int y, int width, int height, const char* icon_path, button_action_t action) {
    add_icon(x, y, width, height, icon_path, NULL, action, FALSE);
}

void icon_labeled(int x, int y, int width, int height, const char* icon_path, const char* label, button_action_t action) {
    add_icon(x, y, width, height, icon_path, label, action, TRUE);
}

static void draw_icon_label(icon_button_t* btn) {
    if (!btn || !btn->label) return;
    const FontInfo* font = get_font_info(FONT_DEFAULT);
    if (!font) return;

    int label_width = strlen(btn->label) * (font->width + 2);
    int label_x = btn->x + (btn->width - label_width) / 2;
    int label_y = btn->y + btn->height + 3;
    text(btn->label, label_x + 1, label_y + 1, RGB(0, 0, 0), FONT_DEFAULT, TRUE);
    text(btn->label, label_x, label_y, RGB(255, 255, 255), FONT_DEFAULT, TRUE);
}

static icon_button_t* icon_for_window(const Window* win) {
    Process* process = get_process(win->pid);
    if (!process || !process->name) return NULL;

    for (size_t app_i = 0; app_i < app_count; app_i++) {
        const AppDef* app = &app_registry[app_i];
        if (!app->process_name || strcmp(app->process_name, process->name) != 0)
            continue;
        if (app->path) {
            for (int icon_i = 0; icon_i < button_count; icon_i++) {
                icon_button_t* icon = button_list[icon_i];
                if (icon && icon->icon_path &&
                    strcmp(icon->icon_path, app->path) == 0)
                    return icon;
            }
        }
    }

    for (int icon_i = 0; icon_i < button_count; icon_i++) {
        icon_button_t* icon = button_list[icon_i];
        if (icon && icon->label && strcmp(icon->label, process->name) == 0)
            return icon;
    }
    return NULL;
}

static void win_eye(void) {
    if (!g_window_switcher_active) return;

    BOOL open_icons[MAX_BUTTONS] = { FALSE };
    BOOL focused_icons[MAX_BUTTONS] = { FALSE };
    int focused_id = -1;
    if (g_switch_window_index >= 0 &&
        g_switch_window_index < g_switch_window_count)
        focused_id = g_switch_window_ids[g_switch_window_index];

    for (int win_i = 0; win_i < wincount; win_i++) {
        Window* win = window_list[win_i];
        if (!win) continue;
        icon_button_t* icon = icon_for_window(win);
        if (!icon) continue;

        for (int icon_i = 0; icon_i < button_count; icon_i++) {
            if (button_list[icon_i] != icon) continue;
            open_icons[icon_i] = TRUE;
            if (win->id == focused_id) focused_icons[icon_i] = TRUE;
            break;
        }
    }

    rect(0, 0, (int)vbe_get_width(), 36, RGBA(0, 0, 0, 170));
    for (int icon_i = 0; icon_i < button_count; icon_i++) {
        icon_button_t* icon = button_list[icon_i];
        if (!open_icons[icon_i] || !icon) continue;
        if (icon->icon_pixel_data) draw_icon_glyph(icon);
        if (!focused_icons[icon_i]) continue;
        rect_border(icon->x, icon->y, icon->width, icon->height, RGB(220, 185, 255));
    }
}

#define NOTIF_W 230
#define NOTIF_H 80
#define NOTIF_DURATION 50

typedef struct {
    char title[64];
    char message[128];
    uint32 start_ticks;
    BOOL active;
} notif_t;

static notif_t g_notif;

static BOOL notif_active(void) {
    return g_notif.active;
}

void notif_handler(const char* title, const char* message) {
    // coooldown
    static uint32 last_notify_ticks = 0;
    if (timer_ticks - last_notify_ticks < 500 && g_notif.active) {
        return;
    }

    memset(g_notif.title, 0, sizeof(g_notif.title));
    memset(g_notif.message, 0, sizeof(g_notif.message));
    
    strncpy(g_notif.title, title, 63);
    g_notif.title[63] = '\0';
    strncpy(g_notif.message, message, 127);
    g_notif.message[127] = '\0';
    
    g_notif.start_ticks = timer_ticks;
    last_notify_ticks = timer_ticks;
    g_notif.active = TRUE;
    is_bg_dirty(TRUE);
}

#define MAX_LINES 10
#define MAX_LINE_LEN 128

#define NOTIF_TITLEBAR_H 16
#define PADDING 7
#define B_PAD 6
#define LINE_SPACING 2

static int wrap_text(const char* input, char lines[MAX_LINES][MAX_LINE_LEN], int max_chars) {
    int line = 0;

    while (*input && line < MAX_LINES) {
        int len = 0;
        int last_space = -1;

        while (input[len] && len < max_chars) {
            if (input[len] == ' ') last_space = len;
            len++;
        }

        int split = len;

        if (input[len]) {
            if (last_space != -1) {
                split = last_space;
            } else {
                split = max_chars;
            }
        }

        memcpy(lines[line], input, split);
        lines[line][split] = '\0';

        input += split;

        while (*input == ' ') input++;

        line++;
    }

    return line;
}

static void notif() {
    if (!g_notif.active) return;

    if (timer_ticks - g_notif.start_ticks > NOTIF_DURATION) {
        g_notif.active = FALSE;
        is_bg_dirty(TRUE);
        return;
    }
    is_dirty(TRUE);

    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();

    int max_chars = (NOTIF_W - 20) / 10;

    char lines[MAX_LINES][MAX_LINE_LEN];
    int lc = wrap_text(g_notif.message, lines, max_chars);

    int lh = 8 + LINE_SPACING;

    int content_height = lc * lh + (lc - 1) * LINE_SPACING;
    int notif_height = NOTIF_TITLEBAR_H + content_height +(PADDING * 2) + B_PAD;

    int x = screen_w - NOTIF_W - 10;
    int y = screen_h - notif_height - 10;

    rect(x - 2, y + 2, NOTIF_W + 4, notif_height + 2, RGBA(50, 40, 80, 55));
    rect(x, y, NOTIF_W, notif_height, RGB(136, 130, 160));
    rect(x + 1, y + 1, NOTIF_W - 2, notif_height - 2, RGB(252, 252, 255));
    rect(x + 2, y + 2, NOTIF_W - 4, notif_height - 4, RGB(205, 185, 220));
    
    rect_grad(x + 2, y + 2, NOTIF_W - 4, NOTIF_TITLEBAR_H, RGB(176, 136, 238), RGB(140, 84, 224));
    text(g_notif.title, x + 8, y, RGB(255, 255, 255), FONT_KALNIA, TRUE);

    int ty = y + NOTIF_TITLEBAR_H + PADDING;
    
    for (int i = 0; i < lc; i++) {
        text(lines[i], x + 8, ty, RGB(48, 36, 80), FONT_KALNIA, FALSE);

        ty += lh + LINE_SPACING;
        if (lc == MAX_LINES && g_notif.message[0] != '\0') {
            int len = strlen(lines[MAX_LINES - 1]);
            if (len > 3) {
                lines[MAX_LINES - 1][len - 3] = '.';
                lines[MAX_LINES - 1][len - 2] = '.';
                lines[MAX_LINES - 1][len - 1] = '.';
            }
        }
    }
}

void desktop() {
    int screen_w = (int)vbe_get_width();
    wllp_rendcache();

    rect_grad(0, 0, screen_w, 36, RGB(192, 165, 202), RGB(197, 151, 208));

    time_t t;
    get_time(&t);
    draw_clock(&t, CLOCK_X, CLOCK_Y);
    draw_perf_widget();

    for (int i = 0; i < button_count; i++) {
        icon_button_t* btn = button_list[i];
        button_v(btn->x, btn->y, btn->width, btn->height, btn->state, btn->avg_r, btn->avg_g, btn->avg_b);
        if (btn->icon_pixel_data) draw_icon_glyph(btn);
        draw_icon_label(btn);
    }

    if (g_gsh_draw) g_gsh_draw(g_gsh_ctx);
    spawn_the_child();
    notif();
}