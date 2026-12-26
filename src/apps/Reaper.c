#include "apps/Reaper.h"
#include "apps/html_engine.h"
#include "procsys.h"
#include "gui.h"
#include "string.h"
#include "graphics.h"
#include "bmp.h"
#include "kheap.h"
#include "vesa.h"
#include "serial.h"
#include "keyboard.h"
#include "lwip/tcp.h"
#include "lwip/dns.h"
#include "lwip/altcp.h"
#include "lwip/altcp_tcp.h"
#include "lwip/altcp_tls.h"
#include "mbedtls/ssl.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_STDIO
#define STBI_MALLOC(sz) kmalloc(sz)
#define STBI_REALLOC(p,sz) krealloc(p,sz)
#define STBI_FREE(p) kfree(p)
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_SUPPORT_ZLIB
#define STBI_ASSERT(x)
#define NDEBUG
#include "apps/stb_image.h"

extern uint32 timer_ticks;
extern uint64 g_total_size;

#define WIN_BORDER 2
#define TITLEBAR_H 20
#define TAB_BAR_HEIGHT 24
#define URL_BAR_HEIGHT 30
#define STATUS_BAR_HEIGHT 18
#define BUTTON_WIDTH 40
#define BUTTON_HEIGHT 20
#define BACK_BUTTON_WIDTH 30
#define MAX_TABS 8
#define MAX_HISTORY 32
#define TAB_MAX_WIDTH 120
#define TAB_MIN_WIDTH 60
#define INPUT_HEIGHT 22
#define SUBMIT_HEIGHT 22
#define INPUT_PADDING_X 6
#define INPUT_PADDING_Y 3
#define MAX_ACTIVE_IMAGE_FETCHES 3
#define IMAGE_INITIAL_BUFFER 65536
#define IMAGE_MAX_RESPONSE (4 * 1024 * 1024)
#define IMAGE_MAX_DIMENSION 2048
#define GIF_MAX_FRAMES 24
#define GIF_MAX_PIXELS (500 * 375 * GIF_MAX_FRAMES)
#define MAX_RESULTS 16
#define CARD_GAP 8

#define COLOR_BG_DARK RGB(210, 160, 175)
#define COLOR_BG_LIGHT RGB(122, 13, 32)
#define ACCENT_MAIN RGB(180, 80, 110)
#define TEXT_COL_1 RGB( 60, 20, 35)
#define TEXT_COL_2 RGB(130, 70, 90)
#define BORDER_COL RGB(195, 140, 158)
#define COLOR_PAGE_BG RGB(255, 245, 248)
#define COLOR_SCROLLBAR RGB(220, 170, 185)
#define COLOR_THUMB RGB(180, 110, 135)
#define COLOR_THUMB_HOV RGB(150, 80, 110)
#define COLOR_BTN_HOV RGB(225, 175, 190)
#define COLOR_TAB_ACTIVE RGB(255, 240, 245)
#define COLOR_TAB_INACTIVE RGB(200, 155, 170)
#define COLOR_TAB_HOV RGB(230, 195, 210)
#define COLOR_STATUS_BG RGB(200, 155, 170)
#define COLOR_STATUS_TEXT RGB( 60, 20, 35)
#define COLOR_BACK_DISABLED RGB(180, 145, 158)
#define COLOR_INPUT_BG RGB(255, 255, 255)
#define COLOR_INPUT_BORDER RGB(160, 120, 140)
#define COLOR_INPUT_FOCUSED RGB(100, 60, 180)
#define COLOR_SUBMIT_BG RGB(180, 80, 110)
#define COLOR_SUBMIT_HOV RGB(210, 100, 130)
#define COLOR_SUBMIT_TEXT RGB(255, 255, 255)

static const char HOMEPAGE_HTML[] =
    "<h1>REAPER BROWSER</h1>"
    "<p>>>>>>>></p>"
    "<form action=\"https://lite.duckduckgo.com/lite/\" method=\"get\">"
    "<input type=\"text\" name=\"q\" placeholder=\"Cobblin D...\" size=\"40\">"
    "<input type=\"submit\" value=\"Search\">"
    "</form>"
    "<h1>\n</h1>"
    "<img src=\"/SYSTEM/reaper/moreap.bmp\" width=\"150\" height=\"150\" alt=\"[MORI]\">";

static int jk_tab = -1, jk_active, db_y, db_vy, db_ox = 100, db_jd, db_dir, db_charge = -1, dino_score;
static const char* const PLANKS[] = { "deadbeat", "reaper", "Death-Sensei", "mori", "calli", "scythe", "guh" };
#define PLK_N 7
#define PLK_SP 50
static int plk_x(int i, int cw) { return cw / 2 - 40 + ((i * 2) % 5 - 2) * 40; }
static uint32 dino_last;
static const uint16 DINO_SPR[16] = {
    0b0000000000000000,
    0b0000111111111000,
    0b1101000000000100,
    0b0111111111111110,
    0b1111111111111111,
    0b0011000000000001,
    0b0010011000001101,
    0b0010011000001101,
    0b0010011001001101,
    0b0010000011100001,
    0b0001000000000010,
    0b0000100000000010,
    0b0000010010100100,
    0b0000010010100100,
    0b0000011111111100,
    0b0000000000000000
};

static const char ERR_UNREACHABLE_HTML[] =
    "<h1>network unreachable!</h1>"
    "<p>Calli can't reach the network right now.</p>"
    "<p>Check back later, deadbeat.</p>"
    "<h1>\n \n</h1>"
    "<img src=\"/SYSTEM/reaper/chasecalli.png\" width=\"150\" height=\"150\" alt=\"[angy_calli]\">"
    "<p>^ press SPACE for a good time ^</p>";

static const char ERR_DNS_HTML[] =
    "<h1>what did ya say?</h1>"
    "<h1> \n</h1>"
    "<p>The address '<b>%s</b>' couldn't be resolved!</p>"
    "<p>Did you make a typo?</p>"
    "<h1>\n \n</h1>"
    "<img src=\"/SYSTEM/reaper/angycalli.png\" width=\"150\" height=\"150\" alt=\"[angy_calli]\">";

static const char ERR_CONN_HTML[] =
    "<h1>guh.</h1>"
    "<p>Calli couldn't connect to <b>%s</b> (error %d).</p>"
    "<p>Check back later, deadbeat.</p>"
    "<h1>\n \n</h1>"
    "<img src=\"/SYSTEM/reaper/takamori.png\" width=\"150\" height=\"150\" alt=\"[angy_calli]\">";

static const char ERR_ABORTED_HTML[] =
    "<h1>ma! there's a weird *beep*ing cat outside!</h1>"
    "<p>Your connection was aborted by a remote host.</p>"
    "<h1>\n \n</h1>"
    "<img src=\"/SYSTEM/reaper/weirdcat.png\" width=\"150\" height=\"150\" alt=\"[angy_calli]\">";

typedef struct {
    char entries[MAX_HISTORY][1024];
    int count, current;
} History;

static void text_clip_b(const char* str, int x, int y, int r_margin, int view_y, int view_h, uint32 color, BOOL bold);
static void rect_clip(int x, int y, int w, int h, int r_margin, int view_y, int view_h, uint32 color);
static void rect_clip_outl(int x, int y, int w, int h, int r_margin, int view_y, int view_h, uint32 color);
static void rect_outl(int x, int y, int w, int h, uint32 color);
static int eval_visible(RenderList* list, int l_margin, int r_margin);
static void draw_wrapped_text(const char* str, int* draw_x, int* draw_y,
                              int l_margin, int r_margin, int view_y,
                              int view_h, uint32 color, BOOL bold, int scale);

static void history_init(History* h) { memset(h, 0, sizeof(*h)); h->current = -1; }
static void history_push(History* h, const char* url) {
    h->count = h->current + 1;
    if (h->count >= MAX_HISTORY) {
        for (int i = 0; i < MAX_HISTORY - 1; i++)
            memcpy(h->entries[i], h->entries[i + 1], 1024);
        h->count = MAX_HISTORY - 1;
        h->current = MAX_HISTORY - 2;
    }
    strncpy(h->entries[++h->current], url, 1023);
    h->entries[h->current][1023] = '\0';
    h->count++;
}


static BOOL is_newgen(History* h) { return h->current > 0; }
static const char* history_back(History* h) {
    if (!is_newgen(h)) return NULL;
    return h->entries[--h->current];
}

typedef struct {
    char title[256];
    char snippet[512];
    char display_url[256];
    char target_url[1024];
} SrxResult;

typedef struct {
    const char* site;
    const char* message;
} EasterPair;

static const EasterPair EASTER[] = {
    { "https://hololive.hololivepro.com", "seems familiar." },
    { "https://calliopemori.com", "that's me!" }
};

typedef struct {
    char url[1024];
    BOOL is_loading;
    int scroll_offset, content_height, view_height;
    char* html_buffer;
    int html_buffer_len, html_buffer_size;
    char pending_url[1024];
    int redirect_ticks;
    RenderList render_list;
    History history;
    char title[64];
    char status[128];
    int id;
    int active_image_fetches;
    BOOL on_engine;
    SrxResult results[MAX_RESULTS];
    int result_count;
    int card_heights[MAX_RESULTS];
    int content_start;
} Tab;

typedef struct {
    Tab* tabs[MAX_TABS];
    int tab_count, active_tab;
    int mouse_hover_go, mouse_hover_back, mouse_hover_tab;
    int mouse_hover_newtab, link_hover_idx, hover_submit_idx;
    int mouse_hover_close;
    int hover_result;
    int next_tab_id;
    BOOL sb_is_dragging, sb_is_hovered;
    int drag_start_y, drag_start_offset;
    int bar_x, bar_y, bar_w, bar_h;
    int thumb_x, thumb_y, thumb_width, thumb_height;
    BOOL url_bar_focused;
    int url_cursor_pos;
    int url_view_offset;
    uint32 img_mem_used;
    uint32 img_mem_limit;
} Meta;

typedef struct { char host[128]; int port; char path[1024]; } ParsedURL;

typedef struct {
    int pid, tab_id, port;
    char* host;
    char* path;
    BOOL is_https;
    char* post_body;
    struct altcp_tls_config* tls_config;
} FetchCtx;

typedef struct {
    int pid, tab_id, elem_index, port;
    char* host;
    char* path;
    BOOL is_https;
    // for raw response
    char* buf;
    int buf_len, buf_size;
    uint32 image_memory_bytes;
    struct altcp_tls_config* tls_config;
    int redirect_count;
} ImageFetchCtx;

static void fetch_img(Window* win, Tab* t);
static int find_tab_by_id(Meta* bd, int tab_id);

static BOOL reserve_img_mem(Meta* bd, uint32 bytes) {
    if (!bd || bytes > bd->img_mem_limit - bd->img_mem_used) return FALSE;
    bd->img_mem_used += bytes;
    return TRUE;
}

static void release_img(Meta* bd, uint32 bytes) {
    if (!bd) return;
    if (bytes >= bd->img_mem_used) bd->img_mem_used = 0;
    else bd->img_mem_used -= bytes;
}

static void release_tab_img(Tab* t, Meta* bd) {
    if (!t || !bd) return;
    for (int i = 0; i < t->render_list.count; i++) {
        RenderElement* el = &t->render_list.elements[i];
        release_img(bd, el->image_memory_bytes);
        el->image_memory_bytes = 0;
    }
}

static void free_img_ctx(ImageFetchCtx* ctx) {
    if (!ctx) return;
    int pid = ctx->pid;
    Process* proc = get_process(ctx->pid);
    Meta* bd = proc ? (Meta*)proc->data : NULL;
    int tab_index = find_tab_by_id(bd, ctx->tab_id);
    Tab* t = (bd && tab_index >= 0) ? bd->tabs[tab_index] : NULL;
    if (t && t->active_image_fetches > 0) {
        t->active_image_fetches--;
        if (ctx->elem_index >= 0 && ctx->elem_index < t->render_list.count) {
            RenderElement* el = &t->render_list.elements[ctx->elem_index];
            if (el->image_state == 1) el->image_state = 3;
        }
        release_img(bd, ctx->image_memory_bytes);
    }
    if (ctx->tls_config) { altcp_tls_free_config(ctx->tls_config); ctx->tls_config = NULL; }
    if (ctx->buf) kfree(ctx->buf);
    if (ctx->host) kfree(ctx->host);
    if (ctx->path) kfree(ctx->path);
    kfree(ctx);

    Window* win = get_active_win();
    if (win && win->pid == pid && t)
        fetch_img(win, t);
}

static void image(RenderElement* el, int x, int y, int r_margin, int view_y, int view_h) {
    if (!el->pixels || el->img_width <= 0 || el->img_height <= 0) {
        int bw = el->img_width > 0 ? el->img_width : 64;
        int bh = el->img_height > 0 ? el->img_height : 64;
        if (y + bh <= view_y || y >= view_y + view_h) return;
        rect_clip(x, y, bw, bh, r_margin, view_y, view_h, RGB(200, 200, 200));
        rect_clip_outl(x, y, bw, bh, r_margin, view_y, view_h, RGB(160, 160, 160));
        if (el->alt_text[0]) {
            text_clip_b(el->alt_text, x + 4, y + 4, r_margin, view_y, view_h, RGB(80, 80, 80), FALSE);
        }
        return;
    }

    if (el->frame_count > 1 && el->frames && el->delays) {
        uint32 now = timer_ticks;
        int delay_ticks = (el->delays[el->current_frame] * 18) / 100;
        if (delay_ticks < 1) delay_ticks = 1;
        
        if (now - el->last_frame_ticks >= (uint32)delay_ticks) {
            el->current_frame = (el->current_frame + 1) % el->frame_count;
            el->pixels = el->frames[el->current_frame];
            el->last_frame_ticks = now;
            is_dirty(TRUE);
        }
    }

    int sw = vbe_get_width(), sh = vbe_get_height();
    int iw = el->img_width, ih = el->img_height;

    for (int row = 0; row < ih; row++) {
        int py = y + row;
        if (py < view_y || py >= view_y + view_h) continue;
        if (py < 0 || py >= sh) continue;
        uint32* dst = &g_back_buffer[py * sw];
        for (int col = 0; col < iw; col++) {
            int px = x + col;
            if (px < 0 || px >= sw || px >= r_margin) break;
            uint32 argb = el->pixels[row * iw + col];
            uint8 a = (argb >> 24) & 0xFF;
            if (a == 0) continue;
            if (!clipper_contains(px, py)) continue;
            uint8 r = (argb >> 16) & 0xFF;
            uint8 g = (argb >> 8) & 0xFF;
            uint8 b = argb & 0xFF;
            if (a == 0xFF) {
                dst[px] = RGB(r, g, b);
            } else {
                uint8 inv = 255 - a;
                uint32 bg = dst[px];
                r = (uint8)((r * a + ((bg >> 16) & 0xFF) * inv) >> 8);
                g = (uint8)((g * a + ((bg >> 8) & 0xFF) * inv) >> 8);
                b = (uint8)((b * a + (bg & 0xFF) * inv) >> 8);
                dst[px] = RGB(r, g, b);
            }
        }
    }
}

static BOOL is_resultURL(const char* url) {
    return url && strstr(url, "duckduckgo.com/l/?uddg=") != NULL;
}

static BOOL is_displayURL(const char* text) {
    if (!text || !text[0] || strchr(text, ' ')) return FALSE;
    return strstr(text, ".") != NULL || strncmp(text, "www.", 4) == 0;
}

static BOOL is_result_nl(const char* text) {
    if (!text || !text[0]) return FALSE;
    while (*text >= '0' && *text <= '9') text++;
    return (*text == '.' || *text == ')') && text[1] == '\0';
}

static const char* get_URL_message(const char* url) {
    for (int i = 0; i < (int)(sizeof(EASTER) / sizeof(EASTER[0])); i++) {
        const char* site = EASTER[i].site;
        if (strstr(url, site) != NULL) return EASTER[i].message;
    }
    return NULL;
}

static void append_result_text(char* dst, int dst_len, const char* text) {
    if (!text || !text[0]) return;
    if (is_result_nl(text)) return;
    int used = strlen(dst);
    if (used >= 220) return;
    if (used > 0 && used < dst_len - 1) dst[used++] = ' ';
    while (*text && used < dst_len - 1) dst[used++] = *text++;
    dst[used] = '\0';
}

static void build_result(Tab* t) {
    t->result_count = 0;
    t->content_start = 128;
    if (!t->on_engine) return;

    for (int i = 0; i < t->render_list.count && t->result_count < MAX_RESULTS; i++) {
        RenderElement* title_el = &t->render_list.elements[i];
        if (!title_el->link_url || !is_resultURL(title_el->link_url)) continue;

        SrxResult* result = &t->results[t->result_count++];
        memset(result, 0, sizeof(*result));
        if (title_el->text) {
            strncpy(result->title, title_el->text, sizeof(result->title) - 1);
            result->title[sizeof(result->title) - 1] = '\0';
        }
        strncpy(result->target_url, title_el->link_url, sizeof(result->target_url) - 1);
        result->target_url[sizeof(result->target_url) - 1] = '\0';

        for (int j = i + 1; j < t->render_list.count; j++) {
            RenderElement* part = &t->render_list.elements[j];
            if (part->link_url && is_resultURL(part->link_url))
                break;
            if (!part->text || !part->text[0]) continue;
            if (is_result_nl(part->text)) {
                continue;
            } else if (is_displayURL(part->text)) {
                strncpy(result->display_url, part->text, sizeof(result->display_url) - 1);
                result->display_url[sizeof(result->display_url) - 1] = '\0';
            } else {
                append_result_text(result->snippet, sizeof(result->snippet), part->text);
            }
        }
    }
}

static int get_result_lines(const char* text, int width) {
    int chars = width / 11;
    int lines = 1, line_chars = 0;
    if (chars < 1) chars = 1;
    if (!text || !text[0]) return 0;
    while (*text) {
        if (*text == '\n' || line_chars >= chars) {
            lines++;
            line_chars = 0;
            if (*text == '\n') {
                text++;
                continue;
            }
        }
        line_chars++;
        text++;
    }
    return lines;
}

static int result_card_h(SrxResult* result, int width) {
    int title_lines = get_result_lines(result->title, width - 20);
    int snippet_lines = get_result_lines(result->snippet, width - 20);
    int url_lines = get_result_lines(result->display_url, width - 20);
    int height = 14 + (title_lines + snippet_lines + url_lines) * 18 + 10;
    if (height < 82) height = 82;
    return height;
}

static void render_results(Tab* t, int left, int right, int view_y, int view_h) {
    int width = right - left;
    int y = view_y + t->content_start - t->scroll_offset;
    rect_clip(left, y - 18, width, t->content_height - t->content_start + 18, right, view_y, view_h, COLOR_PAGE_BG);
    for (int i = 0; i < t->result_count; i++) {
        SrxResult* result = &t->results[i];
        int card_height = t->card_heights[i];
        int card_y = y;
        if (card_y + card_height > view_y && card_y < view_y + view_h) {
            rect_clip(left, card_y, width, card_height, right, view_y, view_h, RGB(255, 252, 253));
            rect_clip_outl(left, card_y, width, card_height, right, view_y, view_h, BORDER_COL);

            text_clip_b(result->title, left + 10, card_y + 9, right - 10, view_y, view_h, RGB(25, 70, 170), TRUE);
            int snippet_x = left + 10, snippet_y = card_y + 31;
            draw_wrapped_text(result->snippet, &snippet_x, &snippet_y, left + 10, right - 10, view_y, view_h, TEXT_COL_1, FALSE, 1);
            text_clip_b(result->display_url, left + 10, card_y + card_height - 22, right - 10, view_y, view_h, RGB(45, 125, 70), FALSE);
        }
        y += card_height + CARD_GAP;
    }
}

void search(Window* win);
static void browser_fetch(Window* win, const char* url, const char* post_body);
static void fetch_img(Window* win, Tab* t);
static void resp_form(Window* win, int form_id);

static Tab* active_tab(Meta* d) { return d->tabs[d->active_tab]; }

static Tab* tab_create(int id) {
    Tab* t = (Tab*)kmalloc(sizeof(Tab));
    if (!t) {
        kprint("[Reaper] tab_create: kmalloc(%d) failed for Tab\n", (int)sizeof(Tab));
        return NULL;
    }
    memset(t, 0, sizeof(*t));
    t->id = id;
    t->html_buffer_size = 4096;
    t->html_buffer = (char*)kmalloc(t->html_buffer_size);
    if (!t->html_buffer) {
        kprint("[Reaper] tab_create: kmalloc(%d) failed for html_buffer\n", t->html_buffer_size);
        kfree(t);
        return NULL;
    }
    t->html_buffer[0] = '\0';
    history_init(&t->history);
    strcpy(t->title, "Home");
    return t;
}

static void tab_free(Tab* t) {
    if (!t) return;
    html_free_list(&t->render_list);
    if (t->html_buffer) { kfree(t->html_buffer); t->html_buffer = NULL; }
    kfree(t);
}

static int find_tab_by_id(Meta* bd, int tab_id) {
    if (!bd) return -1;
    for (int i = 0; i < bd->tab_count; i++) {
        if (bd->tabs[i]->id == tab_id) return i;
    }
    return -1;
}

static void close_tab(Window* win, int index) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    Meta* bd = (Meta*)p->data;
    if (index < 0 || index >= bd->tab_count) return;

    release_tab_img(bd->tabs[index], bd);
    tab_free(bd->tabs[index]);

    for (int i = index; i < bd->tab_count - 1; i++) {
        bd->tabs[i] = bd->tabs[i + 1];
    }
    bd->tab_count--;

    bd->mouse_hover_tab = -1;
    bd->mouse_hover_close = -1;

    if (bd->tab_count == 0) {
        close_win(win->id);
        return;
    }

    if (bd->active_tab >= bd->tab_count) {
        bd->active_tab = bd->tab_count - 1;
    }

    is_dirty(TRUE);
}

static void derive_title(Tab* t, const char* url) {
    const char* p = url;
    if (strncmp(p, "http://", 7) == 0) p += 7;
    if (strncmp(p, "https://", 8) == 0) p += 8;
    int i = 0;
    while (*p && *p != '/' && *p != ':' && i < 62) t->title[i++] = *p++;
    t->title[i] = '\0';
    if (i == 0) strcpy(t->title, "New Tab");
}

static void ddx_res_title(Tab* t) {
    const char* query = strstr(t->url, "?q=");
    if (!query) query = strstr(t->url, "&q=");
    if (!query) return;
    query += 3;

    int i = 0;
    while (*query && *query != '&' && i < (int)sizeof(t->title) - 1) {
        if (*query == '+') {
            t->title[i++] = ' ';
            query++;
        } else if (*query == '%' &&
                   ((query[1] >= '0' && query[1] <= '9') ||
                    (query[1] >= 'A' && query[1] <= 'F') ||
                    (query[1] >= 'a' && query[1] <= 'f')) &&
                   ((query[2] >= '0' && query[2] <= '9') ||
                    (query[2] >= 'A' && query[2] <= 'F') ||
                    (query[2] >= 'a' && query[2] <= 'f'))) {
            int hi = query[1] <= '9' ? query[1] - '0' :
                     query[1] <= 'F' ? query[1] - 'A' + 10 :
                     query[1] - 'a' + 10;
            int lo = query[2] <= '9' ? query[2] - '0' :
                     query[2] <= 'F' ? query[2] - 'A' + 10 :
                     query[2] - 'a' + 10;
            t->title[i++] = (char)((hi << 4) | lo);
            query += 3;
        } else {
            t->title[i++] = *query++;
        }
    }
    t->title[i] = '\0';
    if (i == 0) strcpy(t->title, "DuckDuckGo");
}

static void tab_load_homepage(Tab* t) {
    t->scroll_offset = 0;
    t->is_loading = FALSE;
    html_free_list(&t->render_list);
    html_parse(HOMEPAGE_HTML, &t->render_list);
    strcpy(t->title, "Home");
    strcpy(t->status, "guh~");
    strcpy(t->url, "");
}

static void tab_load_error_page(Window* win, Tab* t, const char* html) {
    t->scroll_offset = 0;
    t->is_loading = FALSE;
    Process* proc = get_process(win->pid);
    Meta* bd = proc ? (Meta*)proc->data : NULL;
    release_tab_img(t, bd);
    html_free_list(&t->render_list);
    html_parse(html, &t->render_list);
    jk_tab = (html == ERR_UNREACHABLE_HTML) ? t->id : -1;
    jk_active = 0;
    fetch_img(win, t);
    is_dirty(TRUE);
}

static void tab_load_error_pagef(Window* win, Tab* t, const char* fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    fetch_img(win, t);
    tab_load_error_page(win, t, buf);
}

static void parse_url(const char* url, ParsedURL* out) {
    memset(out, 0, sizeof(*out));
    out->port = 80;
    strcpy(out->path, "/");
    const char* p = url;
    if (strncmp(p, "http://", 7) == 0) p += 7;
    else if (strncmp(p, "https://", 8) == 0) { p += 8; out->port = 443; }
    int i = 0;
    while (*p && *p != ':' && *p != '/' && i < 127) out->host[i++] = *p++;
    out->host[i] = '\0';
    if (*p == ':') {
        p++; out->port = 0;
        while (*p >= '0' && *p <= '9') {
            out->port = out->port * 10 + (*p++ - '0');
        }
    }
    if (*p == '/') { strncpy(out->path, p, 1023); out->path[1023] = '\0'; }
}

static void normalize_path(const char* path, char* out, int out_len) {
    const char* suf = path;
    while (*suf && *suf != '?' && *suf != '#') suf++;

    int out_idx = 0;
    BOOL trslash = suf > path && suf[-1] == '/';
    if (out_len < 2) {
        if (out_len > 0) out[0] = '\0';
        return;
    }
    out[out_idx++] = '/';

    const char* p = path;
    while (p < suf) {
        while (p < suf && *p == '/') p++;
        if (p >= suf) break;

        const char* start = p;
        while (p < suf && *p != '/') p++;
        int seg_len = (int)(p - start);
        BOOL dot = seg_len == 1 && start[0] == '.';
        BOOL parent = seg_len == 2 && start[0] == '.' && start[1] == '.';

        if (parent) {
            while (out_idx > 1 && out[out_idx - 1] != '/') out_idx--;
            if (out_idx > 1) out_idx--;
        } else if (!dot && seg_len > 0) {
            if (out_idx > 1) {
                if (out_idx + 1 >= out_len) break;
                out[out_idx++] = '/';
            }
            if (out_idx + seg_len >= out_len) break;
            memcpy(out + out_idx, start, seg_len);
            out_idx += seg_len;
        }

        if ((dot || parent) && p == suf) trslash = TRUE;
    }

    if (trslash && out_idx > 1 && out[out_idx - 1] != '/' && out_idx + 1 < out_len) {
        out[out_idx++] = '/';
    }
    while (*suf && out_idx + 1 < out_len) out[out_idx++] = *suf++;
    out[out_idx] = '\0';
}

static void resolve_url(const char* base_url, const char* href, char* out, int out_len) {
    if (!href || !href[0]) {
        out[0]='\0';
        return;
    }

    //alr absolute
    if (!strncmp(href,"http://",7) ||
        !strncmp(href,"https://",8))
    {
        strncpy(out,href,out_len-1);
        out[out_len-1]='\0';
        return;
    }

    ParsedURL base;
    parse_url(base_url,&base);

    const char* proto =
        !strncmp(base_url,"https://",8)
        ? "https"
        : "http";

    //relative to protocol
    if (!strncmp(href,"//",2)) {
        snprintf(out,out_len, "%s:%s", proto,href);
        return;
    }

    // relative to root
    if (href[0]=='/') {
        char path[1024];
        normalize_path(href, path, sizeof(path));
        snprintf(out,out_len, "%s://%s%s", proto, base.host, path);
        return;
    }

    char dir[1024];
    strncpy(dir,base.path,sizeof(dir)-1);
    dir[sizeof(dir)-1]='\0';

    char* last=strrchr(dir,'/');

    if (last)
        *(last+1)='\0';
    else
        strcpy(dir,"/");

    char joined[1024], path[1024];
    snprintf(joined, sizeof(joined), "%s%s", dir, href);
    normalize_path(joined, path, sizeof(path));
    snprintf(out,out_len, "%s://%s%s", proto, base.host, path);

    kprint(
        "resolve: %s + %s -> %s\n",
        base_url,
        href,
        out
    );
}

static void rect_clip(int x, int y, int w, int h, int r_margin, int view_y, int view_h, uint32 color) {
    if (y + h <= view_y || y >= view_y + view_h) return;
    int dy = y, dh = h;
    if (dy < view_y) { dh -= (view_y - dy); dy = view_y; }
    if (dy + dh > view_y + view_h) { dh = (view_y + view_h) - dy; }
    if (dh <= 0) return;

    int dx = x, dw = w;
    if (dx + dw > r_margin) { dw = r_margin - dx; }
    if (dx < 0) { dw += dx; dx = 0; }
    if (dw <= 0) return;
    
    rect(dx, dy, dw, dh, color);
}

static void rect_clip_outl(int x, int y, int w, int h, int r_margin, int view_y, int view_h, uint32 color) {
    rect_clip(x, y, w, 1, r_margin, view_y, view_h, color);
    rect_clip(x, y + h - 1, w, 1, r_margin, view_y, view_h, color);
    rect_clip(x, y, 1, h, r_margin, view_y, view_h, color);
    rect_clip(x + w - 1, y, 1, h, r_margin, view_y, view_h, color);
}

static void rect_outl(int x, int y, int w, int h, uint32 color) {
    rect(x, y, w, 1, color);
    rect(x, y + h - 1, w, 1, color);
    rect(x, y, 1, h, color);
    rect(x + w - 1, y, 1, h, color);
}

static void ctx_free(FetchCtx* ctx) {
    if (ctx->tls_config) { altcp_tls_free_config(ctx->tls_config); ctx->tls_config = NULL; }
    if (ctx->post_body) { kfree(ctx->post_body); ctx->post_body = NULL; }
    kfree(ctx->host); kfree(ctx->path); kfree(ctx);
}

static int hex_to_int(const char* s, char** end) {
    int res = 0;
    while (*s) {
        char c = *s;
        if (c >= '0' && c <= '9') res = res * 16 + (c - '0');
        else if (c >= 'a' && c <= 'f') res = res * 16 + (c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') res = res * 16 + (c - 'A' + 10);
        else break;
        s++;
    }
    if (end) *end = (char*)s;
    return res;
}

static int decode_chunked_bin(unsigned char* body, int len) {
    unsigned char *src = body, *dst = body;
    unsigned char *end = body + len;
    int total = 0;
    while (src < end) {
        char* hex_end;
        int size = hex_to_int((char*)src, &hex_end);
        if (src == (unsigned char*)hex_end) break;
        src = (unsigned char*)hex_end;

        //skip chunk extensions
        while (src < end && *src != '\r' && *src != '\n') src++;
        while (src < end && (*src == '\r' || *src == '\n')) src++;
        if (size <= 0) break;
        if (src + size > end) size = (int)(end - src);
        memmove(dst, src, size);
        dst += size; src += size; total += size;
        while (src < end && (*src == '\r' || *src == '\n')) src++;
    }
    return total;
}

static void decode_chunked(char* body) {
    char *src = body, *dst = body;
    while (*src) {
        char* end; int size = hex_to_int(src, &end);
        if (src == end) break;
        src = end;
        while (*src == '\r' || *src == '\n') src++;
        if (size == 0) break;
        for (int i = 0; i < size && *src; i++) *dst++ = *src++;
        while (*src == '\r' || *src == '\n') src++;
    }
    *dst = '\0';
}

void check_redir(void) {
    Process* bp = get_process_by_name("Reaper Browser");
    if (!bp || !bp->data) return;
    Meta* bd = (Meta*)bp->data;
    for (int i = 0; i < bd->tab_count; i++) {
        Tab* t = bd->tabs[i];
        if (t->redirect_ticks > 0 && --t->redirect_ticks == 0 && i == bd->active_tab)
            search(bp->window);
    }
}

static BOOL process_resp(FetchCtx* ctx, struct altcp_pcb* tpcb, Meta* bd, int tab_index) {
    Tab* t = bd->tabs[tab_index];
    if (!t || !t->html_buffer) return FALSE;

    char* body = strstr(t->html_buffer, "\r\n\r\n");
    if (!body) { html_parse(t->html_buffer, &t->render_list); return FALSE; }
    *body = '\0'; body += 4;

    kprint("Browser[tab%d]: Headers:\n%s\n", tab_index, t->html_buffer);

    // 3xx redirect
    BOOL is_redirect = FALSE;
    char* status_end = strstr(t->html_buffer, "\r\n");
    if (status_end) { char* sp = strchr(t->html_buffer, ' '); if (sp && sp < status_end) { while (*sp == ' ') sp++; if (sp[0] == '3') is_redirect = TRUE; } }

    if (is_redirect) {
        char* loc = strcasestr(t->html_buffer, "Location: ");
        if (loc) {
            loc += 10;
            char* end = strstr(loc, "\r\n"); if (end) *end = '\0';
            while (*loc == ' ') loc++;
            char new_url[1024];
            if (strncmp(loc, "http", 4) == 0) strncpy(new_url, loc, 1023);
            else if (loc[0] == '/') {
                const char* proto = ctx->is_https ? "https" : "http";
                if (ctx->port != 80 && ctx->port != 443)
                    snprintf(new_url, sizeof(new_url), "%s://%s:%d%s", proto, ctx->host, ctx->port, loc);
                else
                    snprintf(new_url, sizeof(new_url), "%s://%s%s", proto, ctx->host, loc);
            } else strncpy(new_url, loc, 1023);
            new_url[1023] = '\0';
            strncpy(t->url, new_url, 1023);
            kprint("Browser[tab%d]: Redirect -> %s\n", tab_index, t->url);
            altcp_close(tpcb); ctx_free(ctx); t->redirect_ticks = 2;
            return TRUE;
        }
    }

    if (strcasestr(t->html_buffer, "Transfer-Encoding: chunked")) decode_chunked(body);
    html_parse(body, &t->render_list);
    t->on_engine = (strcmp(ctx->host, "lite.duckduckgo.com") == 0);
    build_result(t);

    for (int i = 0; i < t->render_list.count; i++) {
        RenderElement* el = &t->render_list.elements[i];

        if (el->type != ELEM_IMAGE)
            continue;

        if (!el->src_url[0])
            continue;

        char resolved[256];

        resolve_url(t->url, el->src_url, resolved, sizeof(resolved));

        strncpy(el->src_url, resolved, sizeof(el->src_url)-1);
        el->src_url[sizeof(el->src_url)-1] = '\0';
    }
    
    derive_title(t, t->url);
    if (t->on_engine) ddx_res_title(t);
    snprintf(t->status, sizeof(t->status), "> %s", t->url);
    return FALSE;
}

static err_t recv_callback(void* arg, struct altcp_pcb* tpcb, struct pbuf* p, err_t err) {
    FetchCtx* ctx = (FetchCtx*)arg;
    Meta* bd = get_process(ctx->pid) ? (Meta*)get_process(ctx->pid)->data : NULL;
    int tab_index = find_tab_by_id(bd, ctx->tab_id);
    Tab* t = (bd && tab_index >= 0) ? bd->tabs[tab_index] : NULL;

    if (p == NULL) {
        kprint("Browser[tab%d]: Connection closed (err=%d)\n", tab_index, err);
        if (t && t->is_loading) {
            t->is_loading = FALSE; t->scroll_offset = 0;
            release_tab_img(t, bd);
            html_free_list(&t->render_list);
            if (process_resp(ctx, tpcb, bd, tab_index)) return ERR_OK;
        }
        altcp_close(tpcb);

        //img fetches here
        if (t) {
            Window* _w = get_active_win();
            if (_w && _w->pid == ctx->pid) fetch_img(_w, t);
        }
        ctx_free(ctx); is_dirty(TRUE);
        return ERR_OK;
    }

    if (t) {
        int new_len = t->html_buffer_len + p->tot_len;
        if (new_len + 1 > t->html_buffer_size) {
            int new_size = t->html_buffer_size * 2;
            if (new_size < new_len + 1) new_size = new_len + 16384;
            char* nb = (char*)krealloc(t->html_buffer, new_size);
            if (nb) { t->html_buffer = nb; t->html_buffer_size = new_size; }
        }
        if (t->html_buffer && new_len + 1 <= t->html_buffer_size) {
            pbuf_copy_partial(p, t->html_buffer + t->html_buffer_len, p->tot_len, 0);
            t->html_buffer_len = new_len;
            t->html_buffer[t->html_buffer_len] = '\0';
            snprintf(t->status, sizeof(t->status), "Receiving... %d bytes", t->html_buffer_len);
            altcp_recved(tpcb, p->tot_len);
        } else {
            kprint("Browser[tab%d]: Buffer limit!\n", tab_index);
            altcp_recved(tpcb, p->tot_len);
        }

        char* hdr_end = strstr(t->html_buffer, "\r\n\r\n");
        if (hdr_end && t->is_loading) {
            BOOL done = FALSE;
            char* cl = strcasestr(t->html_buffer, "Content-Length: ");
            if (cl) {
                cl += 16; int clen = 0;
                while (*cl >= '0' && *cl <= '9') clen = clen * 10 + (*cl++ - '0');
                if (t->html_buffer_len - (int)(hdr_end - t->html_buffer) - 4 >= clen) done = TRUE;
            } else if (strcasestr(t->html_buffer, "Transfer-Encoding: chunked")) {
                if (t->html_buffer_len >= 5 &&
                    strcmp(t->html_buffer + t->html_buffer_len - 5, "0\r\n\r\n") == 0)
                    done = TRUE;
            }
            if (done) {
                t->is_loading = FALSE; t->scroll_offset = 0;
                release_tab_img(t, bd);
                html_free_list(&t->render_list);
                pbuf_free(p);
                if (process_resp(ctx, tpcb, bd, tab_index)) return ERR_OK;
                altcp_close(tpcb);

                //fetch img starts here
                { Window* _w = get_active_win();
                  if (_w && _w->pid == ctx->pid) fetch_img(_w, t); }
                ctx_free(ctx); is_dirty(TRUE);
                return ERR_OK;
            }
        }
    }
    pbuf_free(p);
    return ERR_OK;
}

static void err_callback(void* arg, err_t err) {
    if (!arg) return;
    FetchCtx* ctx = (FetchCtx*)arg;
    Process* proc = get_process(ctx->pid);
    (void)proc;
    Meta* bd = get_process(ctx->pid) ? (Meta*)get_process(ctx->pid)->data : NULL;
    int tab_index = find_tab_by_id(bd, ctx->tab_id);
    Tab* t = (bd && tab_index >= 0) ? bd->tabs[tab_index] : NULL;
    Window* _w = get_active_win();
    if (_w && _w->pid == ctx->pid) fetch_img(_w, t);
    
    kprint("Browser[tab%d]: Connection error %d\n", tab_index, err);
    if (t && t->is_loading) {
        t->is_loading = FALSE; t->scroll_offset = 0;
        release_tab_img(t, bd);
        html_free_list(&t->render_list);
        snprintf(t->status, sizeof(t->status), "Error: connection failed (%d)", err);
        if (err == ERR_ABRT)
            tab_load_error_page(_w, t, ERR_ABORTED_HTML);
        else
            tab_load_error_pagef(_w, t, ERR_CONN_HTML, ctx->host, err);
        is_dirty(TRUE);
    }
    ctx_free(ctx);
}

static err_t sent_callback(void* arg, struct altcp_pcb* tpcb, u16_t len) {
    (void)arg; (void)tpcb; (void)len; return ERR_OK;
}

static err_t conn_callback(void* arg, struct altcp_pcb* tpcb, err_t err) {
    FetchCtx* ctx = (FetchCtx*)arg;
    Meta* bd = get_process(ctx->pid) ? (Meta*)get_process(ctx->pid)->data : NULL;
    int tab_index = find_tab_by_id(bd, ctx->tab_id);
    if (err != ERR_OK) { kprint("Browser[tab%d]: Connect error %d\n", tab_index, err); ctx_free(ctx); return err; }

    char request[4096];
    if (ctx->post_body) {
        snprintf(request, sizeof(request),
                "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: kOSeki-Browser/1.0\r\n"
                "Accept: text/html, */*\r\nAccept-Encoding: identity\r\n"
                "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: %d\r\n"
                "Connection: close\r\n\r\n%s",
            ctx->path, ctx->host, (int)strlen(ctx->post_body), ctx->post_body);
    } else {
        snprintf(request, sizeof(request),
                "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: kOSeki-Browser/1.0\r\n"
                "Accept: text/html, */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
            ctx->path, ctx->host);
    }

    altcp_recv(tpcb, recv_callback);
    altcp_sent(tpcb, sent_callback);
    err_t w = altcp_write(tpcb, request, strlen(request), TCP_WRITE_FLAG_COPY);
    if (w != ERR_OK) { kprint("Browser[tab%d]: write failed %d\n", tab_index, w); altcp_close(tpcb); ctx_free(ctx); return ERR_OK; }
    altcp_output(tpcb);
    return ERR_OK;
}

static void dns_callback(const char* name, const ip_addr_t* ipaddr, void* cb) {
    (void)name;
    FetchCtx* ctx = (FetchCtx*)cb;
    if (ipaddr) {
        struct altcp_pcb* pcb = NULL;
        if (ctx->is_https) {
            struct altcp_tls_config* cfg = altcp_tls_create_config_client(NULL, 0);
            if (!cfg) { ctx->tls_config = NULL; ctx_free(ctx); return; }
            ctx->tls_config = cfg;
            pcb = altcp_tls_new(cfg, IPADDR_TYPE_V4);
            if (!pcb) { ctx_free(ctx); return; }
            mbedtls_ssl_context* ssl = (mbedtls_ssl_context*)altcp_tls_context(pcb);
            if (ssl) mbedtls_ssl_set_hostname(ssl, ctx->host);
        } else {
            ctx->tls_config = NULL;
            pcb = altcp_tcp_new_ip_type(IPADDR_TYPE_V4);
            if (!pcb) { ctx_free(ctx); return; }
        }
        altcp_arg(pcb, ctx);
        altcp_err(pcb, err_callback);
        err_t err = altcp_connect(pcb, ipaddr, ctx->port, conn_callback);
        if (err != ERR_OK && err != ERR_INPROGRESS) { err_callback(ctx, err); altcp_close(pcb); }
    } else {
        Process* proc = get_process(ctx->pid);
        Meta* bd = proc ? (Meta*)proc->data : NULL;
        int tab_index = find_tab_by_id(bd, ctx->tab_id);
        Tab* t = (bd && tab_index >= 0) ? bd->tabs[tab_index] : NULL;
        Window* _w = get_active_win();
        if (_w && _w->pid == ctx->pid) fetch_img(_w, t);
        if (t) {
            t->is_loading = FALSE;
            snprintf(t->status, sizeof(t->status), "Error: DNS failed for %s", ctx->host);
            tab_load_error_pagef(_w, t, ERR_DNS_HTML, ctx->host);
        }
        ctx_free(ctx); is_dirty(TRUE);
    }
}

static void img_ctx_close(struct altcp_pcb* pcb, ImageFetchCtx* ctx) {
    if (pcb) altcp_close(pcb);
    free_img_ctx(ctx);
}

static void browser_img_start_fetch(ImageFetchCtx* ctx);

static err_t img_recv_callback(void* arg, struct altcp_pcb* pcb, struct pbuf* p, err_t err) {
    ImageFetchCtx* ctx = (ImageFetchCtx*)arg;
    if (!p || err != ERR_OK) {
        goto decode;
    }
    altcp_recved(pcb, p->tot_len);
    int needed = ctx->buf_len + (int)p->tot_len;
    if (needed > IMAGE_MAX_RESPONSE) {
        kprint("[Reaper] Response exceeds %d-byte limit for %s\n", IMAGE_MAX_RESPONSE, ctx->host);
        pbuf_free(p);
        img_ctx_close(pcb, ctx);
        return ERR_OK;
    }
    if (needed >= ctx->buf_size) {
        int ns = ctx->buf_size * 2;
        if (ns < needed + 1) ns = needed + 1;
        if (ns > IMAGE_MAX_RESPONSE) ns = IMAGE_MAX_RESPONSE;
        Process* proc = get_process(ctx->pid);
        Meta* bd = proc ? (Meta*)proc->data : NULL;
        uint32 extra = (uint32)(ns - ctx->buf_size);
        if (!reserve_img_mem(bd, extra)) {
            kprint("[Reaper] Image memory budget reached for %s\n", ctx->host);
            pbuf_free(p);
            img_ctx_close(pcb, ctx);
            return ERR_OK;
        }
        char* nb = (char*)kmalloc(ns);
        if (!nb) { 
            kprint("[Reaper] Failed to grow buffer to %d bytes for %s\n", ns, ctx->host);
            release_img(bd, extra);
            pbuf_free(p); 
            img_ctx_close(pcb, ctx); 
            return ERR_OK; 
        }
        if (ctx->buf) { memcpy(nb, ctx->buf, ctx->buf_len); kfree(ctx->buf); }
        ctx->buf = nb; ctx->buf_size = ns;
        ctx->image_memory_bytes += extra;
    }
    pbuf_copy_partial(p, ctx->buf + ctx->buf_len, p->tot_len, 0);
    ctx->buf_len += p->tot_len;
    pbuf_free(p);
    return ERR_OK;

decode:;
    if (ctx->buf && ctx->buf_len < ctx->buf_size) ctx->buf[ctx->buf_len] = '\0';
    Process* proc = get_process(ctx->pid);
    Meta* bd = proc ? (Meta*)proc->data : NULL;
    int tab_index = find_tab_by_id(bd, ctx->tab_id);
    Tab* t = (bd && tab_index >= 0) ? bd->tabs[tab_index] : NULL;
    if (!t || ctx->elem_index < 0 || ctx->elem_index >= t->render_list.count)
        { img_ctx_close(pcb, ctx); return ERR_OK; }

    RenderElement* el = &t->render_list.elements[ctx->elem_index];

    char* body = ctx->buf ? strstr(ctx->buf, "\r\n\r\n") : NULL;
    if (!body) { img_ctx_close(pcb, ctx); return ERR_OK; }
    *body = '\0'; body += 4;

    int status = 0;
    char* sp = strchr(ctx->buf, ' ');
    if (sp) {
        while (*sp == ' ') sp++;
        while (*sp >= '0' && *sp <= '9') status = status * 10 + (*sp++ - '0');
    }

    kprint("[Reaper] Host %s, Status %d\n", ctx->host, status);

    if (status >= 300 && status < 400 && ctx->redirect_count < 5) {
        char* loc = strcasestr(ctx->buf, "Location: ");
        if (loc) {
            loc += 10;
            char* end = strstr(loc, "\r\n"); if (end) *end = '\0';
            while (*loc == ' ') loc++;
            
            char base_url[1024];
            snprintf(base_url, sizeof(base_url), "%s://%s:%d%s", 
                     ctx->is_https ? "https" : "http", ctx->host, ctx->port, ctx->path);
            
            char new_url[1024];
            resolve_url(base_url, loc, new_url, sizeof(new_url));
            
            kprint("[Reaper] Redirect -> %s\n", new_url);
            
            ParsedURL pu; parse_url(new_url, &pu);
            kfree(ctx->host); ctx->host = strdup(pu.host);
            kfree(ctx->path); ctx->path = strdup(pu.path);
            ctx->port = pu.port;
            ctx->is_https = (pu.port == 443 || strncmp(new_url, "https://", 8) == 0);
            ctx->buf_len = 0;
            ctx->redirect_count++;
            
            if (pcb) altcp_close(pcb);
            if (ctx->tls_config) { altcp_tls_free_config(ctx->tls_config); ctx->tls_config = NULL; }
            
            browser_img_start_fetch(ctx);
            return ERR_OK;
        }
    }

    if (status != 200) {
        kprint("[Reaper] Non-200 status for %s\n", ctx->path);
        img_ctx_close(pcb, ctx);
        return ERR_OK;
    }

    int body_len = ctx->buf_len - (int)(body - ctx->buf);
    if (body_len <= 0) { img_ctx_close(pcb, ctx); return ERR_OK; }

    if (strcasestr(ctx->buf, "Transfer-Encoding: chunked")) {
        kprint("[Reaper] Decoding chunked data...\n");
        body_len = decode_chunked_bin((unsigned char*)body, body_len);
        kprint("[Reaper] Decoded len %d\n", body_len);
    }

    int w = 0, h = 0, ch = 0;
    if (body_len > 10 && body[0] == 'G' && body[1] == 'I' && body[2] == 'F') {
        if (body_len > IMAGE_MAX_RESPONSE) {
            kprint("[Reaper] GIF response too large (%d bytes)\n", body_len);
            img_ctx_close(pcb, ctx);
            return ERR_OK;
        }
        int frames = 0;
        int* delays = NULL;
        unsigned char* decoded = stbi_load_gif_from_memory(
            (const unsigned char*)body, body_len, &delays, &w, &h, &frames, &ch, 4);
        
        if (decoded && frames > 1 && frames <= GIF_MAX_FRAMES &&
            w > 0 && h > 0 && w <= IMAGE_MAX_DIMENSION &&
            h <= IMAGE_MAX_DIMENSION && w * h <= GIF_MAX_PIXELS) {
            uint32 frame_bytes = (uint32)(w * h * sizeof(uint32));
            uint32 gif_bytes = frame_bytes * (uint32)frames;
            if (!reserve_img_mem(bd, gif_bytes)) {
                stbi_image_free(decoded);
                kfree(delays);
                img_ctx_close(pcb, ctx);
                return ERR_OK;
            }
            kprint("[Reaper] decoded gif %dx%d, %d frames\n", w, h, frames);
            el->img_width = w; el->img_height = h;
            el->frame_count = frames;
            el->frames = (uint32**)kmalloc(sizeof(uint32*) * frames);
            el->delays = (int*)kmalloc(sizeof(int) * frames);
            if (!el->frames || !el->delays) {
                if (el->frames) { kfree(el->frames); el->frames = NULL; }
                if (el->delays) { kfree(el->delays); el->delays = NULL; }
                el->frame_count = 0;
                release_img(bd, gif_bytes);
                stbi_image_free(decoded);
                kfree(delays);
                img_ctx_close(pcb, ctx);
                return ERR_OK;
            }
            memset(el->frames, 0, sizeof(uint32*) * frames);
            for (int f = 0; f < frames; f++) {
                int d = delays[f];
                if (d < 3) d = 1;
                d = d / 2;
                el->delays[f] = d;
                uint32* fpix = (uint32*)kmalloc(w * h * sizeof(uint32));
                if (!fpix) {
                    kprint("[Reaper] failed to allocate frame %d\n", f);
                    for (int old = 0; old < f; old++) if (el->frames[old]) kfree(el->frames[old]);
                    kfree(el->frames); el->frames = NULL;
                    kfree(el->delays); el->delays = NULL;
                    el->frame_count = 0;
                    release_img(bd, gif_bytes);
                    stbi_image_free(decoded);
                    kfree(delays);
                    img_ctx_close(pcb, ctx);
                    return ERR_OK;
                }
                unsigned char* fsrc = decoded + (f * w * h * 4);
                for (int i = 0; i < w * h; i++) {
                    int row = i / w;
                    int col = i % w;
                    int src_row = is_img_rows_b_up() ? h - 1 - row : row;
                    int si = (src_row * w + col) * 4;
                    uint8 r = fsrc[si+0], g = fsrc[si+1], b = fsrc[si+2], a = fsrc[si+3];
                    fpix[i] = ((uint32)a << 24) | ((uint32)r << 16) | ((uint32)g << 8) | b;
                }
                el->frames[f] = fpix;
            }
            el->pixels = el->frames[0];
            el->image_state = 2;
            el->image_memory_bytes = gif_bytes;
            el->current_frame = 0;
            el->last_frame_ticks = timer_ticks;
            stbi_image_free(decoded);
            kfree(delays);
            goto done_decode;
        }
        if (decoded) stbi_image_free(decoded);
        if (delays) kfree(delays);
    }

    unsigned char* decoded = stbi_load_from_memory(
        (const unsigned char*)body, body_len, &w, &h, &ch, 4);
    if (decoded && w > 0 && h > 0) {
        if (w > IMAGE_MAX_DIMENSION || h > IMAGE_MAX_DIMENSION) {
            kprint("[Reaper] Image dimensions too large (%dx%d)\n", w, h);
            stbi_image_free(decoded);
            img_ctx_close(pcb, ctx);
            return ERR_OK;
        }
        kprint("[Reaper] Decoded %dx%d (%d channels)\n", w, h, ch);
        if (el->img_width <= 0) el->img_width = w;
        if (el->img_height <= 0) el->img_height = h;
        int dw = el->img_width, dh = el->img_height;

        if (dw > 500) { dh = (dh * 500) / dw; dw = 500; }
        if (dh > 375) { dw = (dw * 375) / dh; dh = 375; }

        uint32 pixel_bytes = (uint32)(dw * dh * sizeof(uint32));
        uint32* pixels = reserve_img_mem(bd, pixel_bytes)
            ? (uint32*)kmalloc(pixel_bytes) : NULL;
        if (pixels) {
            if (dw == w && dh == h) {
                for (int i = 0; i < w * h; i++) {
                    int row = i / w;
                    int col = i % w;
                    int src_row = is_img_rows_b_up() ? h - 1 - row : row;
                    int src_idx = (src_row * w + col) * 4;
                    uint8 r = decoded[src_idx+0], g = decoded[src_idx+1],
                        b = decoded[src_idx+2], a = decoded[src_idx+3];
                    pixels[i] = ((uint32)a << 24) | ((uint32)r << 16)
                            | ((uint32)g << 8) | (uint32)b;
                }
            } else {
                for (int dy2 = 0; dy2 < dh; dy2++) {
                    int sy = (dy2 * h) / dh;
                    int src_row = is_img_rows_b_up() ? h - 1 - sy : sy;
                    for (int dx2 = 0; dx2 < dw; dx2++) {
                        int sx = (dx2 * w) / dw;
                        int si = (src_row * w + sx) * 4;
                        uint8 r = decoded[si+0], g = decoded[si+1],
                              b = decoded[si+2], a = decoded[si+3];
                        pixels[dy2*dw+dx2] = ((uint32)a << 24) | ((uint32)r << 16)
                                           | ((uint32)g << 8) | (uint32)b;
                    }
                }
            }
            if (el->pixels) kfree(el->pixels);
            el->pixels = pixels;
            el->img_width = dw;
            el->img_height = dh;
            el->image_state = 2;
            el->image_memory_bytes = pixel_bytes;
        } else {
            release_img(bd, pixel_bytes);
            kprint("[Reaper] Failed to allocate pixel buffer\n");
        }
        stbi_image_free(decoded);

        done_decode:;
        Window* win = get_active_win();
        if (win && win->pid == ctx->pid) {
            win->frame_cache_dirty = TRUE;
            is_dirty(TRUE);
        }
        if (t) {
            int lm = 8, rm = 500 - 24;
            t->content_height = eval_visible(&t->render_list, lm, rm);
        }
    } else {
        kprint("[Reaper] stbi_load_from_memory failed: %s\n", stbi_failure_reason());
    }
    img_ctx_close(pcb, ctx);
    return ERR_OK;
}

static void browser_img_start_fetch(ImageFetchCtx* ctx);

static err_t img_connected_callback(void* arg, struct altcp_pcb* pcb, err_t err)
{
    ImageFetchCtx* ctx = (ImageFetchCtx*)arg;
    if (err != ERR_OK) { img_ctx_close(pcb, ctx); return err; }

    char req[4096];
    snprintf(req, sizeof(req),
             "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\nUser-Agent: kOSeki-Browser/1.0\r\n\r\n",
             ctx->path, ctx->host);
    altcp_write(pcb, req, strlen(req), TCP_WRITE_FLAG_COPY);
    altcp_output(pcb);
    return ERR_OK;
}

static void img_dns_callback(const char* name, const ip_addr_t* ipaddr, void* arg)
{
    (void)name;
    ImageFetchCtx* ctx = (ImageFetchCtx*)arg;
    if (!ipaddr) { free_img_ctx(ctx); return; }

    struct altcp_pcb* pcb;
    if (ctx->is_https) {
        struct altcp_tls_config* cfg = altcp_tls_create_config_client(NULL, 0);
        if (!cfg) { free_img_ctx(ctx); return; }
        ctx->tls_config = cfg;
        pcb = altcp_tls_new(cfg, IPADDR_TYPE_V4);
        if (!pcb) { free_img_ctx(ctx); return; }
        mbedtls_ssl_context* ssl = (mbedtls_ssl_context*)altcp_tls_context(pcb);
        if (ssl) mbedtls_ssl_set_hostname(ssl, ctx->host);
    } else {
        pcb = altcp_tcp_new_ip_type(IPADDR_TYPE_ANY);
        if (!pcb) { free_img_ctx(ctx); return; }
    }

    altcp_recv(pcb, img_recv_callback);
    altcp_arg(pcb, ctx);

    ip_addr_t addr = *ipaddr;
    err_t e = altcp_connect(pcb, &addr, ctx->port, img_connected_callback);
    if (e != ERR_OK) { altcp_close(pcb); free_img_ctx(ctx); }
}

static void browser_img_start_fetch(ImageFetchCtx* ctx)
{
    ip_addr_t addr;
    err_t e = dns_gethostbyname(ctx->host, &addr, img_dns_callback, ctx);
    if (e == ERR_OK) {
        img_dns_callback(ctx->host, &addr, ctx);
    } else if (e != ERR_INPROGRESS) {
        free_img_ctx(ctx);
    }
}

//async fetch if no px but src
static void fetch_img(Window* win, Tab* t) {
    if (!win || !t) return;
    
    for (int i = 0; i < t->render_list.count; i++) {
        if (t->active_image_fetches >= MAX_ACTIVE_IMAGE_FETCHES) break;
        RenderElement* el = &t->render_list.elements[i];
        if (el->type != ELEM_IMAGE) continue;
        if (el->src_url[0] == '\0') continue;
        if (el->image_state != 0) continue;

        const char* src_ptr = el->src_url;
        if (src_ptr[0] == '/') src_ptr++;

        if (strncmp(src_ptr, "SYSTEM/", 7) == 0) {
            el->image_state = 3;
            Process* proc = get_process(win->pid);
            Meta* bd = proc ? (Meta*)proc->data : NULL;
            int dw, dh;
            uint32* pixels = NULL;
            size_t slen = strlen(src_ptr);
            BOOL is_bmp = (slen > 4 && strcasecmp(src_ptr + slen - 4, ".bmp") == 0);

            if (is_bmp) {
                Bitmap* bmp = load_bmp((char*)src_ptr);
                if (!bmp) continue;

                dw = el->img_width > 0 ? el->img_width : bmp->width;
                dh = el->img_height > 0 ? el->img_height : bmp->height;
                if (dw > 500) { dh = (dh * 500) / dw; dw = 500; }
                if (dh > 375) { dw = (dw * 375) / dh; dh = 375; }

                uint32 pixel_bytes = (uint32)(dw * dh * sizeof(uint32));
                pixels = reserve_img_mem(bd, pixel_bytes)
                    ? (uint32*)kmalloc(pixel_bytes) : NULL;
                if (!pixels) release_img(bd, pixel_bytes);
                if (pixels) {
                    for (int dy2 = 0; dy2 < dh; dy2++) {
                        int sy = (dy2 * bmp->height) / dh;
                        for (int dx2 = 0; dx2 < dw; dx2++) {
                            int sx = (dx2 * bmp->width) / dw;
                            //expecting argb
                            uint32 c = bmp->data[sy * bmp->width + sx];
                            uint8 b = (c >> 0) & 0xFF,
                                g = (c >> 8) & 0xFF,
                                r = (c >> 16) & 0xFF;
                            pixels[dy2 * dw + dx2] =
                                (0xFFu << 24) | ((uint32)r << 16) | ((uint32)g << 8) | b;
                        }
                    }
                }
                free_bmp(bmp);
            } else {
                Bitmap* bmp = load_png((char*)src_ptr);
                if (!bmp) continue;

                dw = el->img_width > 0 ? el->img_width : bmp->width;
                dh = el->img_height > 0 ? el->img_height : bmp->height;
                if (dw > 500) { dh = (dh * 500) / dw; dw = 500; }
                if (dh > 375) { dw = (dw * 375) / dh; dh = 375; }

                uint32 pixel_bytes = (uint32)(dw * dh * sizeof(uint32));
                pixels = reserve_img_mem(bd, pixel_bytes)
                    ? (uint32*)kmalloc(pixel_bytes) : NULL;
                if (!pixels) release_img(bd, pixel_bytes);
                if (pixels) {
                    for (int dy2 = 0; dy2 < dh; dy2++) {
                        int sy = (dy2 * bmp->height) / dh;
                        for (int dx2 = 0; dx2 < dw; dx2++) {
                            int sx = (dx2 * bmp->width) / dw;
                            pixels[dy2 * dw + dx2] = bmp->data[sy * bmp->width + sx];  // already ARGB
                        }
                    }
                }
                free_bmp(bmp);
            }

            if (pixels) {
                uint32 pixel_bytes = (uint32)(dw * dh * sizeof(uint32));
                if (el->pixels) kfree(el->pixels);
                el->pixels = pixels;
                el->img_width = dw;
                el->img_height = dh;
                el->image_state = 2;
                el->image_memory_bytes = pixel_bytes;
                is_dirty(TRUE);
            }
            continue;
        }
        
        char abs_url[1024];
        resolve_url(t->url, el->src_url, abs_url, sizeof(abs_url));

        ParsedURL pu; parse_url(abs_url, &pu);

        ImageFetchCtx* ctx = (ImageFetchCtx*)kmalloc(sizeof(ImageFetchCtx));
        if (!ctx) continue;
        memset(ctx, 0, sizeof(*ctx));
        ctx->pid = win->pid;
        ctx->tab_id = t->id;
        ctx->elem_index = i;
        ctx->port = pu.port;
        ctx->host = strdup(pu.host);
        ctx->path = strdup(pu.path);
        ctx->buf_size = IMAGE_INITIAL_BUFFER;
        Process* proc = get_process(win->pid);
        Meta* bd = proc ? (Meta*)proc->data : NULL;
        if (!reserve_img_mem(bd, ctx->buf_size)) {
            kfree(ctx->host);
            kfree(ctx->path);
            kfree(ctx);
            break;
        }
        ctx->image_memory_bytes = ctx->buf_size;
        ctx->buf = (char*)kmalloc(ctx->buf_size);
        ctx->buf_len = 0;
        ctx->is_https = (pu.port == 443 || strncmp(abs_url, "https://", 8) == 0);

        if (!ctx->buf || !ctx->host || !ctx->path) {
            free_img_ctx(ctx);
            continue;
        }
        el->image_state = 1;
        t->active_image_fetches++;
        browser_img_start_fetch(ctx);
    }
}

static void browser_fetch(Window* win, const char* url, const char* post_body) {
    Process* p = get_process(win->pid);
    Meta* bd = (Meta*)p->data;
    Tab* t = active_tab(bd);

    jk_tab = -1;
    t->on_engine = FALSE;
    t->result_count = 0;
    if (strcmp(url, "about:whoops") == 0) {
        tab_load_error_page(win, t, ERR_UNREACHABLE_HTML);
        strcpy(t->url, url); strcpy(t->title, "whoops!");
        return;
    }

    if (url[0] == '\0' || strcmp(url, "about:home") == 0) {
        tab_load_homepage(t);
        fetch_img(win, t);
        is_dirty(TRUE);
        return;
    }

    if (t->redirect_ticks == 0) history_push(&t->history, url);
    strncpy(t->url, url, 1023); t->url[1023] = '\0';
    t->is_loading = TRUE; t->html_buffer_len = 0;
    if (t->html_buffer) t->html_buffer[0] = '\0';
    release_tab_img(t, bd);
    html_free_list(&t->render_list);
    snprintf(t->status, sizeof(t->status), "Connecting to %s...", t->url);
    derive_title(t, t->url);

    ParsedURL parsed; parse_url(t->url, &parsed);
    FetchCtx* ctx = (FetchCtx*)kmalloc(sizeof(FetchCtx));
    memset(ctx, 0, sizeof(FetchCtx));
    ctx->pid = win->pid;
    ctx->tab_id = t->id;
    ctx->host = (char*)kmalloc(strlen(parsed.host) + 1); strcpy(ctx->host, parsed.host);
    ctx->port = parsed.port;
    ctx->path = (char*)kmalloc(strlen(parsed.path) + 1); strcpy(ctx->path, parsed.path);
    ctx->is_https = (parsed.port == 443 || strncmp(t->url, "https://", 8) == 0);
    ctx->post_body = NULL;
    if (post_body && post_body[0]) { ctx->post_body = (char*)kmalloc(strlen(post_body) + 1); strcpy(ctx->post_body, post_body); }

    Window* _w = get_active_win();
    if (_w && _w->pid == ctx->pid) fetch_img(_w, t);

    kprint("Browser[tab%d]: %s %s (Host: %s Port: %d Path: %s)\n",
            bd->active_tab, post_body ? "POST" : "GET", t->url, 
            parsed.host, parsed.port, parsed.path);

    ip_addr_t addr;
    err_t err = dns_gethostbyname(parsed.host, &addr, dns_callback, ctx);
    if (err == ERR_OK) dns_callback(parsed.host, &addr, ctx);
    else if (err != ERR_INPROGRESS) {
        t->is_loading = FALSE;
        snprintf(t->status, sizeof(t->status), "Error: Network unreachable");
        tab_load_error_page(_w, t, ERR_UNREACHABLE_HTML);
        ctx_free(ctx);
    }
    is_dirty(TRUE);
}

void search(Window* win) {
    Process* p = get_process(win->pid);
    Meta* bd = (Meta*)p->data;
    Tab* t = active_tab(bd);
    bd->url_bar_focused = FALSE;
    t->render_list.focused_element = -1;
    browser_fetch(win, t->url, NULL);
}

static void resp_form(Window* win, int form_id) {
    Process* p = get_process(win->pid);
    Meta* bd = (Meta*)p->data;
    Tab* t = active_tab(bd);
    if (form_id < 0 || form_id >= t->render_list.form_count) return;
    FormDescriptor* fd = &t->render_list.forms[form_id];
    char encoded[1024];
    html_form_encode(&t->render_list, form_id, encoded, sizeof(encoded));
    char action_url[512];
    if (fd->action[0] == '\0') strncpy(action_url, t->url, sizeof(action_url) - 1);
    else resolve_url(t->url, fd->action, action_url, sizeof(action_url));
    kprint("Browser: form submit method=%s action=%s body=%s\n", fd->method, action_url, encoded);
    if (strcmp(fd->method, "POST") == 0) {
        browser_fetch(win, action_url, encoded);
    } else {
        char get_url[768];
        if (encoded[0]) snprintf(get_url, sizeof(get_url), "%s?%s", action_url, encoded);
        else strncpy(get_url, action_url, sizeof(get_url) - 1);
        get_url[sizeof(get_url) - 1] = '\0';
        browser_fetch(win, get_url, NULL);
    }
}

static int eval_visible(RenderList* list, int l_margin, int r_margin) {
    const int base_lh = 18, base_cw = 11, base_sw = 4;
    int draw_x = l_margin, draw_y = 0;
    for (int i = 0; i < list->count; i++) {
        RenderElement* el = &list->elements[i];
        int scale = (el->scale > 0) ? el->scale : 1;
        int lh = base_lh * scale, cw = (base_cw - 1) * scale + (el->bold ? scale : 0), sw = base_sw * scale;
        if (el->type == ELEM_NEWLINE || el->newline) { draw_x = l_margin; draw_y += lh; continue; }
        if (el->type == ELEM_INPUT_TEXT || el->type == ELEM_INPUT_SUBMIT) { draw_x += el->input_width + 11; if (draw_x > r_margin) { draw_x = l_margin; draw_y += INPUT_HEIGHT + 6; } continue; }
        if (el->type == ELEM_IMAGE) {
            int iw = el->img_width > 0 ? el->img_width : 64;
            int ih = el->img_height > 0 ? el->img_height : 64;
            if (draw_x + iw > r_margin && draw_x > l_margin) { draw_x = l_margin; draw_y += lh; }
            draw_x += iw + 4;
            if (ih > lh) draw_y += ih - lh; //tall images
            continue;
        }
        if (el->type == ELEM_INPUT_HIDDEN || !el->text) continue;
        const char* str = el->text;
        while (*str) {
            if (*str == '\n') { draw_x = l_margin; draw_y += lh; str++; continue; }
            int w = 0; while (*str && *str != ' ' && *str != '\n' && w < 127) { w++; str++; }
            if (*str == ' ') str++;
            if (w == 0) continue;
            int wpx = w * cw;
            if (draw_x + wpx > r_margin && draw_x > l_margin) { draw_x = l_margin; draw_y += lh; }
            draw_x += wpx + sw;
        }
    }
    return draw_y + base_lh;
}

static void char_clip(int ch, int x, int y, int r_margin, int view_y, int view_h, uint32 color, BOOL bold, int scale, const FontInfo* fi) {
    int sw = vbe_get_width(), sh = vbe_get_height();
    if (ch < 32 || ch > 126) ch = 32;
    for (int row = 0; row < fi->height; row++) {
        int py = y + row * scale;
        if (py + scale <= view_y || py >= view_y + view_h || py + scale <= 0 || py >= sh) { if (py >= view_y + view_h) break; continue; }
        unsigned int rd = fi->get_char(ch, row);
        for (int col = 0; col < fi->width; col++) {
            if (!((rd >> (fi->width - 1 - col)) & 1)) continue;
            int px = x + col * scale;
            if (px >= r_margin || px >= sw) break;
            if (px + scale <= 0 || px < 0) continue;
            rect(px, py, scale, scale, color);
            if (bold) { int pbx = px + 1; if (pbx < r_margin && pbx < sw) rect(pbx, py, scale, scale, color); }
        }
    }
}

static void text_clip_b(const char* str, int x, int y, int r_margin, int view_y, int view_h, uint32 color, BOOL bold)
{
    const FontInfo* fi = get_font_info(FONT_DEFAULT);
    if (!fi) return;
    int sw = vbe_get_width();
    int cw = 11;

    while (*str) {
        if (x >= r_margin || x >= sw) break;
        if (x + cw > 0) {
            char_clip((int)*str, x, y, r_margin, view_y, view_h, color, bold, 1, fi);
        }
        x += cw;
        str++;
    }
}

static void draw_wrapped_text(const char* str, int* draw_x, int* draw_y, int l_margin, int r_margin, int view_y, int view_h, uint32 color, BOOL bold, int scale) {
    const int base_lh = 18, base_cw = 11, base_sw = 4;
    int lh = base_lh * scale, cw = (base_cw - 1) * scale + (bold ? scale : 0), sw = base_sw * scale;
    const FontInfo* fi = get_font_info(FONT_DEFAULT);
    if (!fi) return;
    while (*str) {
        if (*str == '\n') { *draw_x = l_margin; *draw_y += lh; str++; continue; }
        const char* ws = str; int w = 0;
        while (*str && *str != ' ' && *str != '\n' && w < 127) { w++; str++; }
        if (*str == ' ') str++;
        if (w == 0) continue;
        int wpx = w * cw;
        if (*draw_x + wpx > r_margin && *draw_x > l_margin) { *draw_x = l_margin; *draw_y += lh; }
        if (*draw_y >= view_y + view_h) return;
        if (*draw_y + lh <= view_y) { *draw_x += wpx + sw; continue; }
        int cx = *draw_x;
        for (int i = 0; i < w; i++) {
            if (cx >= r_margin) break;
            char_clip((int)ws[i], cx, *draw_y, r_margin, view_y, view_h, color, bold, scale, fi);
            cx += cw;
        }
        *draw_x += wpx + sw;
    }
}

static void draw_input_text(RenderElement* el, int x, int y, int r_margin, int view_y, int view_h, BOOL focused) {
    if (y + INPUT_HEIGHT <= view_y || y >= view_y + view_h) return;
    int w = el->input_width;

    uint32 bc = focused ? COLOR_INPUT_FOCUSED : COLOR_INPUT_BORDER;
    rect_clip(x, y, w, INPUT_HEIGHT, r_margin, view_y, view_h, COLOR_INPUT_BG);
    rect_clip_outl(x, y, w, INPUT_HEIGHT, r_margin, view_y, view_h, bc);
    if (focused) rect_clip_outl(x - 1, y - 1, w + 2, INPUT_HEIGHT + 2, r_margin, view_y, view_h, bc);

    const char* display = el->field_value;
    BOOL use_ph = (display[0] == '\0' && el->placeholder[0] != '\0');
    if (use_ph) display = el->placeholder;

    char masked[256];
    if (el->is_password && !use_ph) {
        int len = strlen(el->field_value); if (len > 255) len = 255;
        for (int i = 0; i < len; i++) masked[i] = 0xF8;
        masked[len] = '\0'; display = masked;
    }
    text_clip_b(display, x + INPUT_PADDING_X, y + INPUT_PADDING_Y,
              x + w - 4 < r_margin ? x + w - 4 : r_margin, view_y, view_h,
              use_ph ? RGB(180, 150, 165) : TEXT_COL_1, FALSE);
    if (focused) {
        int cx = x + INPUT_PADDING_X + (strlen(el->field_value) * 11);
        if (cx < x + w - 4 && cx < r_margin) 
            rect_clip(cx, y + INPUT_PADDING_Y + 1, 2, INPUT_HEIGHT - 8, r_margin, view_y, view_h, ACCENT_MAIN);
    }
}

static void draw_submit_button(RenderElement* el, int x, int y, int r_margin, int view_y, int view_h, BOOL hovered) {
    if (y + SUBMIT_HEIGHT <= view_y || y >= view_y + view_h) return;
    const char* label = el->field_value[0] ? el->field_value : "enter";
    int btn_w = strlen(label) * 11 + 20; if (btn_w < 60) btn_w = 60;
    rect_clip(x, y, btn_w, SUBMIT_HEIGHT, r_margin, view_y, view_h, hovered ? COLOR_SUBMIT_HOV : COLOR_SUBMIT_BG);
    rect_clip_outl(x, y, btn_w, SUBMIT_HEIGHT, r_margin, view_y, view_h, RGB(140, 50, 80));
    text_clip_b(label, x + 10, y + INPUT_PADDING_Y, r_margin, view_y, view_h, COLOR_SUBMIT_TEXT, TRUE);
    el->input_width = btn_w;
}

void render_Reaper(Window* win) {
    Process* p = get_process(win->pid);
    Meta* bd = (Meta*)p->data;
    Tab* t = active_tab(bd);
    int sh = vbe_get_height();

    int cx = win->x + WIN_BORDER;
    int cy = win->y + TITLEBAR_H + WIN_BORDER;
    int cw = win->width - (2 * WIN_BORDER);
    int ch = win->height - TITLEBAR_H - (2 * WIN_BORDER);

    rect(cx, cy, cw, TAB_BAR_HEIGHT, COLOR_BG_LIGHT);
    rect(cx, cy + TAB_BAR_HEIGHT - 1, cw, 1, BORDER_COL);
    int tab_area_w = cw - 26;
    int tab_w = (bd->tab_count > 0) ? tab_area_w / bd->tab_count : tab_area_w;
    if (tab_w > TAB_MAX_WIDTH) tab_w = TAB_MAX_WIDTH;
    if (tab_w < TAB_MIN_WIDTH) tab_w = TAB_MIN_WIDTH;
    for (int i = 0; i < bd->tab_count; i++) {
        int tx = cx + i * tab_w, ty = cy;
        BOOL ia = (i == bd->active_tab), ih = (i == bd->mouse_hover_tab);
        uint32 tc = ia ? COLOR_TAB_ACTIVE : (ih ? COLOR_TAB_HOV : COLOR_TAB_INACTIVE);
        rect(tx, ty, tab_w, TAB_BAR_HEIGHT, tc);
        rect_outl(tx, ty, tab_w, TAB_BAR_HEIGHT, BORDER_COL);
        
        int mc = (tab_w - 24) / 7; if (mc < 1) mc = 1; if (mc > 19) mc = 19;
        char st[21]; strncpy(st, bd->tabs[i]->title, mc); st[mc] = '\0';
        if ((int)strlen(bd->tabs[i]->title) > mc && mc > 2) st[mc - 1] = '.';
        text_clip_b(st, tx + 4, ty + 5, tx + tab_w - 20, 0, sh, ia ? TEXT_COL_1 : TEXT_COL_2, ia);

        int close_x = tx + tab_w - 18;
        int close_y = ty + 6;
        BOOL hc = (i == bd->mouse_hover_close);
        if (hc) {
            rect(close_x, close_y - 2, 14, 16, RGB(240, 150, 150));
        }
        text("x", close_x + 4, close_y - 4, hc ? RGB(120, 10, 10) : (ia ? TEXT_COL_1 : TEXT_COL_2), FONT_KALNIA, FALSE);
    }
    int plus_x = cx + bd->tab_count * tab_w;
    rect(plus_x, cy, 24, TAB_BAR_HEIGHT - 1, bd->mouse_hover_newtab ? COLOR_BTN_HOV : COLOR_BG_DARK);
    rect_outl(plus_x, cy, 24, TAB_BAR_HEIGHT - 1, BORDER_COL);
    text("+", plus_x + 6, cy + 5, TEXT_COL_1, FONT_DEFAULT, TRUE);

    int uby = cy + TAB_BAR_HEIGHT;
    rect(cx, uby, cw, URL_BAR_HEIGHT, COLOR_BG_LIGHT);
    rect(cx, uby + URL_BAR_HEIGHT - 1, cw, 1, BORDER_COL);
    BOOL can_back = is_newgen(&t->history);
    uint32 back_col = bd->mouse_hover_back ? COLOR_BTN_HOV : COLOR_BG_DARK;
    if (!can_back) back_col = COLOR_BACK_DISABLED;
    rect(cx + 4, uby + 5, BACK_BUTTON_WIDTH, BUTTON_HEIGHT, back_col);
    rect_outl(cx + 4, uby + 5, BACK_BUTTON_WIDTH, BUTTON_HEIGHT, BORDER_COL);
    text("<", cx + 11, uby + 8, can_back ? TEXT_COL_1 : TEXT_COL_2, FONT_DEFAULT, TRUE);
    text("URL", cx + 38, uby + 8, ACCENT_MAIN, FONT_DEFAULT, TRUE);
    
    int input_x = cx + 78, input_w = cw - 138;
    rect(input_x, uby + 5, input_w, 20, COLOR_BG_DARK);
    rect_outl(input_x, uby + 5, input_w, 20, bd->url_bar_focused ? COLOR_INPUT_FOCUSED : BORDER_COL);
    
    int max_chars_visible = (input_w - 10) / 11;
    int url_len = strlen(t->url);

    if (bd->url_cursor_pos < bd->url_view_offset) {
        bd->url_view_offset = bd->url_cursor_pos;
    } else if (bd->url_cursor_pos >= bd->url_view_offset + max_chars_visible) {
        bd->url_view_offset = bd->url_cursor_pos - max_chars_visible + 1;
    }
    
    if (url_len < max_chars_visible) {
        bd->url_view_offset = 0;
    } else if (bd->url_view_offset + max_chars_visible > url_len) {
        bd->url_view_offset = url_len - max_chars_visible;
    }

    if (bd->url_view_offset < 0) bd->url_view_offset = 0;
    if (bd->url_view_offset > url_len) bd->url_view_offset = url_len;

    text_clip_b(t->url + bd->url_view_offset, input_x + 5, uby + 8, input_x + input_w - 5, 0, sh, TEXT_COL_1, FALSE);
    
    if (bd->url_bar_focused) {
        int cursor_x = input_x + 5 + (int)((bd->url_cursor_pos - bd->url_view_offset) * 11);
        if (cursor_x < input_x + input_w - 5) {
            rect(cursor_x, uby + 7, 2, 16, ACCENT_MAIN);
        }
    }
    
    int btn_x = cx + cw - 50;
    rect(btn_x, uby + 5, BUTTON_WIDTH, BUTTON_HEIGHT, bd->mouse_hover_go ? COLOR_BTN_HOV : COLOR_BG_DARK);
    rect_outl(btn_x, uby + 5, BUTTON_WIDTH, BUTTON_HEIGHT, BORDER_COL);
    text("GO", btn_x + 12, uby + 8, TEXT_COL_1, FONT_DEFAULT, TRUE);

    int view_y = uby + URL_BAR_HEIGHT;
    int view_h = ch - TAB_BAR_HEIGHT - URL_BAR_HEIGHT - STATUS_BAR_HEIGHT;
    rect(cx, view_y, cw, view_h, t->render_list.has_page_bg ? t->render_list.page_bg_color : COLOR_PAGE_BG);

    bd->thumb_width = bd->thumb_height = 0;
    if (t->is_loading && t->html_buffer_len == 0) {
        text("Loading...", cx + 10, view_y + 10, TEXT_COL_1, FONT_DEFAULT, FALSE);
    } else {
        int left_m = cx + 8, right_m = cx + cw - 24;
        if (t->on_engine && t->result_count > 0) {
            int card_total = 0;
            for (int i = 0; i < t->result_count; i++) {
                t->card_heights[i] = result_card_h(&t->results[i],
                                                         right_m - left_m);
                card_total += t->card_heights[i];
            }
            if (t->result_count > 1)
                card_total += (t->result_count - 1) * CARD_GAP;
            t->content_height = t->content_start + card_total + 12;
        } else
            t->content_height = eval_visible(&t->render_list, left_m, right_m);
        t->view_height = view_h;
        int max_scroll = t->content_height - t->view_height;
        if (max_scroll < 0) max_scroll = 0;
        if (t->scroll_offset > max_scroll) t->scroll_offset = max_scroll;
        if (t->scroll_offset < 0) t->scroll_offset = 0;

        {
        const int base_lh = 18, base_cw = 11, base_sw = 4;
        int draw_x = left_m, draw_y = view_y + 2 - t->scroll_offset;
        for (int i = 0; i < t->render_list.count; i++) {
            RenderElement* el = &t->render_list.elements[i];
            int scale = (el->scale > 0) ? el->scale : 1;
            int lh = base_lh * scale;
            if (el->type == ELEM_NEWLINE || el->newline) { draw_x = left_m; draw_y += lh; continue; }
            if (el->type == ELEM_INPUT_HIDDEN) continue;
            if (el->type == ELEM_INPUT_TEXT) {
                draw_input_text(el, draw_x, draw_y, right_m, view_y, view_h, t->render_list.focused_element == i);
                draw_x += el->input_width + 11; continue;
            }
            if (el->type == ELEM_INPUT_SUBMIT) {
                draw_submit_button(el, draw_x, draw_y, right_m, view_y, view_h, bd->hover_submit_idx == i);
                draw_x += el->input_width + 11; continue;
            }
            if (el->type == ELEM_IMAGE) {
                int iw = el->img_width > 0 ? el->img_width : 64;
                int ih = el->img_height > 0 ? el->img_height : 64;
                if (draw_x + iw > right_m && draw_x > left_m) { draw_x = left_m; draw_y += lh; }
                image(el, draw_x, draw_y, right_m, view_y, view_h);
                draw_x += iw + 4;
                if (ih > lh) draw_y += ih - lh;
                continue;
            }
            if (draw_y >= view_y + view_h) break;
            if (el->text) draw_wrapped_text(el->text, &draw_x, &draw_y, left_m, right_m, view_y, view_h, el->color, el->bold, scale);
        }
        }
        if (t->on_engine && t->result_count > 0)
            render_results(t, left_m, right_m, view_y, view_h);

        if (t->id == jk_tab && jk_active) {
            rect(cx, view_y, cw, view_h, COLOR_PAGE_BG);   /* covers the error page */
            int gy = view_y + view_h - 6, cam = db_y > view_h / 2 ? db_y - view_h / 2 : 0;
            if (timer_ticks != dino_last) {
                dino_last = timer_ticks;
                int i = db_y > 0 ? db_y / PLK_SP : 0, air = db_vy, held = kb_is_key_pressed(SCAN_CODE_KEY_SPACE);
                if (!held && db_charge == -2) db_charge = -1;
                if (!air && held && db_charge != -2) db_charge = db_charge < 0 ? 0 : db_charge < 20 ? db_charge + 1 : 20;
                else if (!air && !held && db_charge >= 0) { db_vy = 16; db_jd = db_dir * (db_charge / 2); db_charge = -1; db_dir = 0; }
                if (air) db_ox += db_jd;
                if (db_ox < 0) db_ox = 0;
                if (db_ox > cw - 32) db_ox = cw - 32;
                db_y += db_vy; db_vy -= 1;
                if (db_vy < 10 - PLK_SP) db_vy = 10 - PLK_SP;
                if (db_vy < 0 && db_y <= i * PLK_SP && (i == 0 ||
                    (db_ox + 24 > plk_x(i, cw) && db_ox + 8 < plk_x(i, cw) + (int)strlen(PLANKS[i % PLK_N]) * 11))) {
                    db_y = i * PLK_SP; db_vy = db_jd = 0;
                }
                if (db_y / 10 > dino_score) dino_score = db_y / 10;
            }
            for (int i = cam / PLK_SP; i <= (cam + view_h) / PLK_SP; i++) {
                int sy = gy - (i * PLK_SP - cam);
                if (i == 0) rect_clip(cx, sy, cw, 1, cx + cw, view_y, view_h, TEXT_COL_1);
                else text_clip_b(PLANKS[i % PLK_N], cx + plk_x(i, cw), sy, cx + cw, view_y, view_h, RGB(120, 45, 50), TRUE);
            }
            int top = gy - (db_y - cam) - 32;
            for (int r = 0; r < 16; r++) for (int c = 0; c < 16; c++)
                if (DINO_SPR[r] >> (15 - c) & 1) rect_clip(cx + db_ox + c * 2, top + r * 2, 2, 2, cx + cw, view_y, view_h, TEXT_COL_1);
            rect_clip(cx + 10, view_y + 10, 160, 14, cx + cw, view_y, view_h, RGB(200, 200, 200));
            rect_clip(cx + 11, view_y + 11, (db_charge > 0 ? db_charge : 0) / 2 * 16, 12, cx + cw, view_y, view_h, RGB(200, 40, 40));
            text_ex(db_dir < 0 ? "<" : db_dir > 0 ? ">" : "^", cx + 180, view_y + 2, TEXT_COL_1, FONT_DEFAULT, TRUE, 2);
            char sb[32]; snprintf(sb, sizeof(sb), "[%d]", dino_score);
            text(sb, cx + cw - 80, view_y + 20, TEXT_COL_1, FONT_DEFAULT, TRUE);
            is_dirty(TRUE);
        }

        if (t->content_height > t->view_height) {
            int sb_rx = cw - 14 - WIN_BORDER, sb_ry = TAB_BAR_HEIGHT + URL_BAR_HEIGHT + WIN_BORDER;
            bd->bar_x = sb_rx; bd->bar_y = sb_ry; bd->bar_w = 18; bd->bar_h = view_h;
            int thumb_h = (bd->bar_h * t->view_height) / t->content_height;
            if (thumb_h < 20) thumb_h = 20;
            if (thumb_h > bd->bar_h) thumb_h = bd->bar_h;
            int thumb_y = bd->bar_y + (max_scroll > 0 ? (t->scroll_offset * (bd->bar_h - thumb_h)) / max_scroll : 0);
            bd->thumb_x = sb_rx - 2; bd->thumb_y = thumb_y; bd->thumb_width = bd->bar_w + 4; bd->thumb_height = thumb_h;
            int abs_bx = cx + cw - 18;
            rect(abs_bx, view_y, bd->bar_w, bd->bar_h, COLOR_SCROLLBAR);
            rect(abs_bx + 2, view_y + (thumb_y - sb_ry) + 2, bd->bar_w - 4, thumb_h - 4,
                 bd->sb_is_hovered ? COLOR_THUMB_HOV : COLOR_THUMB);
        }
    }

    int status_y = view_y + view_h;
    rect(cx, status_y, cw, STATUS_BAR_HEIGHT, COLOR_STATUS_BG);
    rect(cx, status_y, cw, 1, BORDER_COL);
    if (bd->hover_result >= 0 &&
        bd->hover_result < t->result_count) {
        char sl[256];
        snprintf(sl, sizeof(sl), "Open: %s",
                 t->results[bd->hover_result].title);
        text_clip_b(sl, cx + 6, status_y + 3, cx + cw - 6, 0, sh,
                    COLOR_STATUS_TEXT, FALSE);
        goto status_done;
    }
    if (bd->link_hover_idx != -1) {
        RenderElement* el = &t->render_list.elements[bd->link_hover_idx];
        if (el->link_url) {
            char sl[256]; snprintf(sl, sizeof(sl), "Link: %s", el->link_url);
            text_clip_b(sl, cx + 6, status_y + 3, cx + cw - 6, 0, sh, COLOR_STATUS_TEXT, FALSE);
            goto status_done;
        }
    }
    const char* site_message = get_URL_message(t->url);
    text_clip_b(site_message ? site_message : t->status,
                cx + 6, status_y + 3, cx + cw - 6, 0, sh,
                COLOR_STATUS_TEXT, FALSE);
    status_done:;
}

static void on_m_move(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    Meta* bd = (Meta*)p->data;
    Tab* t = active_tab(bd);
    int cw = win->width - (2 * WIN_BORDER);
    int url_bar_rel_y = TAB_BAR_HEIGHT + WIN_BORDER;

    int old_go = bd->mouse_hover_go, btn_x = cw - 50;
    bd->mouse_hover_go = (x >= btn_x && x < btn_x + BUTTON_WIDTH && y >= url_bar_rel_y + 5 && y < url_bar_rel_y + 5 + BUTTON_HEIGHT);
    int old_back = bd->mouse_hover_back;
    bd->mouse_hover_back = (x >= 4 && x < 4 + BACK_BUTTON_WIDTH && y >= url_bar_rel_y + 5 && y < url_bar_rel_y + 5 + BUTTON_HEIGHT);

    int tab_w = (bd->tab_count > 0) ? (cw - 26) / bd->tab_count : (cw - 26);
    if (tab_w > TAB_MAX_WIDTH) tab_w = TAB_MAX_WIDTH;
    if (tab_w < TAB_MIN_WIDTH) tab_w = TAB_MIN_WIDTH;
    int old_tab = bd->mouse_hover_tab;
    bd->mouse_hover_tab = -1;
    int old_close = bd->mouse_hover_close;
    bd->mouse_hover_close = -1;
    bd->hover_result = -1;
    if (y >= 0 && y < TAB_BAR_HEIGHT) {
        for (int i = 0; i < bd->tab_count; i++) {
            if (x >= i * tab_w && x < (i + 1) * tab_w) {
                bd->mouse_hover_tab = i;
                int close_x_min = (i + 1) * tab_w - 18;
                int close_x_max = (i + 1) * tab_w - 4;
                int close_y_min = 6;
                int close_y_max = 18;
                if (x >= close_x_min && x < close_x_max && y >= close_y_min && y < close_y_max) {
                    bd->mouse_hover_close = i;
                }
                break;
            }
        }
    }

    int old_newtab = bd->mouse_hover_newtab, plus_x_rel = bd->tab_count * tab_w;
    bd->mouse_hover_newtab = (y >= 0 && y < TAB_BAR_HEIGHT && x >= plus_x_rel && x < plus_x_rel + 24);
    BOOL was_hov = bd->sb_is_hovered;
    bd->sb_is_hovered = (x >= bd->thumb_x && x < bd->thumb_x + bd->thumb_width && y >= bd->thumb_y && y < bd->thumb_y + bd->thumb_height);

    int old_link = bd->link_hover_idx; bd->link_hover_idx = -1;
    int old_sub = bd->hover_submit_idx; bd->hover_submit_idx = -1;
    int old_res = bd->hover_result; bd->hover_result = -1;

    int page_rel_y = TAB_BAR_HEIGHT + URL_BAR_HEIGHT + WIN_BORDER;
    if (y >= page_rel_y && y < win->height - STATUS_BAR_HEIGHT - TITLEBAR_H) {
        if (t->on_engine && t->result_count > 0) {
            int card_y = page_rel_y + t->content_start - t->scroll_offset;
            for (int i = 0; i < t->result_count; i++) {
                if (y >= card_y && y < card_y + t->card_heights[i] &&
                    x >= 8 && x < cw - 24) {
                    bd->hover_result = i;
                    break;
                }
                card_y += t->card_heights[i] + CARD_GAP;
            }
            goto end_hover;
        }
        const int base_lh = 18, base_cw = 11, base_sw = 4;
        int left_m = 8, right_m = cw - 24;
        int draw_x = left_m, draw_y = page_rel_y + 2 - t->scroll_offset;
        for (int i = 0; i < t->render_list.count; i++) {
            RenderElement* el = &t->render_list.elements[i];
            int scale = (el->scale > 0) ? el->scale : 1;
            int lh = base_lh * scale, cw2 = (base_cw - 1) * scale + (el->bold ? scale : 0), sw = base_sw * scale;
            if (el->type == ELEM_NEWLINE || el->newline) { draw_x = left_m; draw_y += lh; continue; }
            if (el->type == ELEM_INPUT_HIDDEN) continue;
            if (el->type == ELEM_INPUT_TEXT || el->type == ELEM_INPUT_SUBMIT) {
                if (x >= draw_x && x < draw_x + el->input_width && y >= draw_y && y < draw_y + INPUT_HEIGHT)
                    if (el->type == ELEM_INPUT_SUBMIT) bd->hover_submit_idx = i;
                draw_x += el->input_width + 8; continue;
            }
            if (el->type == ELEM_IMAGE) {
                int iw = el->img_width > 0 ? el->img_width : 64;
                int ih = el->img_height > 0 ? el->img_height : 64;
                if (draw_x + iw > right_m && draw_x > left_m) { draw_x = left_m; draw_y += lh; }
                draw_x += iw + 4;
                if (ih > lh) draw_y += ih - lh;
                continue;
            }
            if (!el->text) continue;
            const char* str = el->text;
            while (*str) {
                if (*str == '\n') { draw_x = left_m; draw_y += lh; str++; continue; }
                int w = 0; while (*str && *str != ' ' && *str != '\n' && w < 127) { w++; str++; }
                if (*str == ' ') str++;
                if (w == 0) continue;
                int wpx = w * cw2;
                if (draw_x + wpx > right_m && draw_x > left_m) { draw_x = left_m; draw_y += lh; }
                if (el->link_url && x >= draw_x && x < draw_x + wpx && y >= draw_y && y < draw_y + lh) { bd->link_hover_idx = i; goto end_hover; }
                draw_x += wpx + sw;
            }
        }
    }
    end_hover:
    if (bd->sb_is_dragging) {
        int max_scroll = t->content_height - t->view_height; if (max_scroll < 0) max_scroll = 0;
        int travel = bd->bar_h - bd->thumb_height;
        int dy = y - bd->drag_start_y;
        int no = bd->drag_start_offset + (travel > 0 ? (dy * max_scroll) / travel : 0);
        if (no < 0) no = 0;
        if (no > max_scroll) no = max_scroll;
        t->scroll_offset = no; is_dirty(TRUE);
    }
    if (old_go != bd->mouse_hover_go || old_back != bd->mouse_hover_back ||
        old_tab != bd->mouse_hover_tab || old_newtab != bd->mouse_hover_newtab ||
        old_close != bd->mouse_hover_close ||
        was_hov != bd->sb_is_hovered || old_link != bd->link_hover_idx ||
        old_sub != bd->hover_submit_idx || old_res != bd->hover_result) is_dirty(TRUE);
}

static char* unwrap_redir(const char* url) {
    const char* marker = "uddg=";
    const char* p = strstr(url, marker);
    if (!p) return NULL;
    p += strlen(marker);

    int len = strlen(p);
    char* out = (char*)kmalloc(len + 1);
    char* dst = out;
    while (*p && *p != '&') {
        if (*p == '%' &&
            ((p[1] >= '0' && p[1] <= '9') || (p[1] >= 'a' && p[1] <= 'f') || (p[1] >= 'A' && p[1] <= 'F')) &&
            ((p[2] >= '0' && p[2] <= '9') || (p[2] >= 'a' && p[2] <= 'f') || (p[2] >= 'A' && p[2] <= 'F')))
        {
            int hi = (p[1] >= 'a') ? p[1]-'a'+10 : (p[1] >= 'A') ? p[1]-'A'+10 : p[1]-'0';
            int lo = (p[2] >= 'a') ? p[2]-'a'+10 : (p[2] >= 'A') ? p[2]-'A'+10 : p[2]-'0';
            *dst++ = (char)((hi << 4) | lo);
            p += 3;
        } else if (*p == '+') {
            *dst++ = ' '; p++;
        } else {
            *dst++ = *p++;
        }
    }
    *dst = '\0';
    return out;
}

static BOOL on_scroll_thumb(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return FALSE;
    Meta* bd = (Meta*)p->data;
    return bd->thumb_width > 0 && bd->thumb_height > 0 &&
           x >= bd->thumb_x && x < bd->thumb_x + bd->thumb_width &&
           y >= bd->thumb_y && y < bd->thumb_y + bd->thumb_height;
}

static void on_m_down(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    Meta* bd = (Meta*)p->data;
    Tab* t = active_tab(bd);
    int cw = win->width - (2 * WIN_BORDER);
    int url_bar_rel_y = TAB_BAR_HEIGHT + WIN_BORDER;

    if (y >= 0 && y < TAB_BAR_HEIGHT) {
        int tab_w = (bd->tab_count > 0) ? (cw - 26) / bd->tab_count : (cw - 26);
        if (tab_w > TAB_MAX_WIDTH) tab_w = TAB_MAX_WIDTH;
        if (tab_w < TAB_MIN_WIDTH) tab_w = TAB_MIN_WIDTH;
        for (int i = 0; i < bd->tab_count; i++) {
            if (x >= i * tab_w && x < (i + 1) * tab_w) {
                int close_x_min = (i + 1) * tab_w - 18;
                int close_x_max = (i + 1) * tab_w - 4;
                int close_y_min = 6;
                int close_y_max = 18;
                if (x >= close_x_min && x < close_x_max && y >= close_y_min && y < close_y_max) {
                    close_tab(win, i);
                } else {
                    bd->active_tab = i;
                    is_dirty(TRUE);
                }
                return;
            }
        }
        int plus_x_rel = bd->tab_count * tab_w;
        if (x >= plus_x_rel && x < plus_x_rel + 24 && bd->tab_count < MAX_TABS) {
            Tab* new_tab = tab_create(bd->next_tab_id++);
            if (new_tab) {
                bd->tabs[bd->tab_count] = new_tab;
                tab_load_homepage(new_tab);
                fetch_img(win, new_tab);
                bd->active_tab = bd->tab_count++;
                is_dirty(TRUE);
            } else {
                kprint("[Reaper] new tab: allocation failed, ignoring click\n");
            }
        }
        return;
    }

    int ix = 78, iw = cw - 138;
    if (x >= ix && x < ix + iw && y >= url_bar_rel_y + 5 && y < url_bar_rel_y + 25) {
        bd->url_bar_focused = TRUE; 
        bd->url_cursor_pos = strlen(t->url);
        t->render_list.focused_element = -1; 
        is_dirty(TRUE); return;
    }

    int btn_x = cw - 50;
    if (x >= btn_x && x < btn_x + BUTTON_WIDTH && y >= url_bar_rel_y + 5 && y < url_bar_rel_y + 5 + BUTTON_HEIGHT) {
        search(win); return;
    }
    
    if (x >= 4 && x < 4 + BACK_BUTTON_WIDTH && y >= url_bar_rel_y + 5 && y < url_bar_rel_y + 5 + BUTTON_HEIGHT) {
        const char* prev = history_back(&t->history);
        if (prev) { strncpy(t->url, prev, 1023); t->url[1023] = '\0'; browser_fetch(win, t->url, NULL); }
        return;
    }

    //page area
    int page_rel_y = TAB_BAR_HEIGHT + URL_BAR_HEIGHT + WIN_BORDER;
    if (y < page_rel_y) return;
    int left_m = 8, right_m = cw - 24;
    bd->url_bar_focused = FALSE;

    if (on_scroll_thumb(win, x, y)) {
        bd->sb_is_dragging = TRUE;
        bd->drag_start_y = y;
        bd->drag_start_offset = t->scroll_offset;
        is_dirty(TRUE);
        return;
    }

    if (t->on_engine && t->result_count > 0) {
        int card_y = page_rel_y + t->content_start - t->scroll_offset;
        for (int i = 0; i < t->result_count; i++) {
            if (x >= left_m && x < right_m &&
                y >= card_y && y < card_y + t->card_heights[i]) {
                char nav_url[1024];
                resolve_url(t->url, t->results[i].target_url,
                            nav_url, sizeof(nav_url));
                char* unwrapped = unwrap_redir(nav_url);
                if (unwrapped) {
                    strncpy(nav_url, unwrapped, sizeof(nav_url) - 1);
                    nav_url[sizeof(nav_url) - 1] = '\0';
                    kfree(unwrapped);
                }
                browser_fetch(win, nav_url, NULL);
                return;
            }
            card_y += t->card_heights[i] + CARD_GAP;
        } //form stuff before results
    }

    const int base_lh = 18, base_cw = 11, base_sw = 4;
    int draw_x = left_m, draw_y = page_rel_y + 2 - t->scroll_offset;
    for (int i = 0; i < t->render_list.count; i++) {
        RenderElement* el = &t->render_list.elements[i];
        int scale = (el->scale > 0) ? el->scale : 1;
        int lh = base_lh * scale, cw2 = (base_cw - 1) * scale + (el->bold ? scale : 0), sw = base_sw * scale;
        if (el->type == ELEM_NEWLINE || el->newline) { draw_x = left_m; draw_y += lh; continue; }
        if (el->type == ELEM_INPUT_HIDDEN) continue;
        if (el->type == ELEM_INPUT_TEXT) {
            if (x >= draw_x && x < draw_x + el->input_width && y >= draw_y && y < draw_y + INPUT_HEIGHT)
                { t->render_list.focused_element = i; is_dirty(TRUE); return; }
            draw_x += el->input_width + 11; continue;
        }
        if (el->type == ELEM_INPUT_SUBMIT) {
            if (x >= draw_x && x < draw_x + el->input_width && y >= draw_y && y < draw_y + SUBMIT_HEIGHT)
                { resp_form(win, el->form_id); return; }
            draw_x += el->input_width + 11; continue;
        }
        if (el->type == ELEM_IMAGE) {
            int iw = el->img_width > 0 ? el->img_width : 64;
            int ih = el->img_height > 0 ? el->img_height : 64;
            if (draw_x + iw > right_m && draw_x > left_m) { draw_x = left_m; draw_y += lh; }
            if (el->link_url && x >= draw_x && x < draw_x + iw && y >= draw_y && y < draw_y + ih) {
                char nav_url[1024]; resolve_url(t->url, el->link_url, nav_url, sizeof(nav_url));
                char* unwrapped = unwrap_redir(nav_url);
                if (unwrapped) { strncpy(nav_url, unwrapped, sizeof(nav_url) - 1); nav_url[sizeof(nav_url)-1] = '\0'; kfree(unwrapped); }
                strncpy(t->url, nav_url, 1023); t->url[1023] = '\0';
                browser_fetch(win, t->url, NULL); return;
            }
            draw_x += iw + 4;
            if (ih > lh) draw_y += ih - lh;
            continue;
        }
        if (!el->text) continue;
        const char* str = el->text;
        while (*str) {
            if (*str == '\n') { draw_x = left_m; draw_y += lh; str++; continue; }
            int w = 0; while (*str && *str != ' ' && *str != '\n' && w < 127) { w++; str++; }
            if (*str == ' ') str++;
            if (w == 0) continue;
            int wpx = w * cw2;
            if (draw_x + wpx > right_m && draw_x > left_m) { draw_x = left_m; draw_y += lh; }
            if (el->link_url && x >= draw_x && x < draw_x + wpx && y >= draw_y && y < draw_y + lh) {
                char nav_url[1024]; resolve_url(t->url, el->link_url, nav_url, sizeof(nav_url));
                char* unwrapped = unwrap_redir(nav_url);
                if (unwrapped) { strncpy(nav_url, unwrapped, sizeof(nav_url) - 1); nav_url[sizeof(nav_url)-1] = '\0'; kfree(unwrapped); }
                strncpy(t->url, nav_url, 1023); t->url[1023] = '\0';
                browser_fetch(win, t->url, NULL); return;
            }
            draw_x += wpx + sw;
        }
    }

    is_dirty(TRUE);
}

static void on_m_up(Window* win, int x __attribute__((unused)), int y __attribute__((unused))) {
    ((Meta*)get_process(win->pid)->data)->sb_is_dragging = FALSE;
}

static void on_scroll(Window* win, int delta) {
    Meta* bd = (Meta*)get_process(win->pid)->data;
    Tab* t = active_tab(bd);
    t->scroll_offset += delta * 24;
    fetch_img(win, t);
    is_dirty(TRUE);
}

static void on_key_inp(Window* win, unsigned int c) {
    Process* p = get_process(win->pid);
    Meta* bd = (Meta*)p->data;
    Tab* t = active_tab(bd);
    int focused = t->render_list.focused_element;

    if (t->id == jk_tab && !bd->url_bar_focused && (c == ' ' || c == KEY_LEFT || c == KEY_RIGHT)) {
        if (!jk_active) {
            if (c == ' ') { jk_active = 1; db_y = db_vy = db_jd = db_dir = dino_score = 0; db_ox = 100; db_charge = -2; dino_last = timer_ticks; }
        } else if (c != ' ') db_dir = c == KEY_LEFT ? -1 : 1;
        goto key_done;
    }

    if (focused >= 0 && focused < t->render_list.count) {
        RenderElement* el = &t->render_list.elements[focused];
        if (el->type == ELEM_INPUT_TEXT) {
            if (c == '\n' || c == '\r') { resp_form(win, el->form_id); }
            else if (c == '\b') {
                int len = strlen(el->field_value);
                if (len > 0) el->field_value[len - 1] = '\0';
            }
            else if (c >= 32 && c <= 126) {
                int len = strlen(el->field_value);
                if (len < (int)sizeof(el->field_value) - 1) {
                    el->field_value[len] = c;
                    el->field_value[len + 1] = '\0';
                }
            }
            else if (c == '\t') {
                for (int i = focused + 1; i < t->render_list.count; i++)
                    if (t->render_list.elements[i].type == ELEM_INPUT_TEXT) { t->render_list.focused_element = i; goto key_done; }
                for (int i = 0; i < focused; i++)
                    if (t->render_list.elements[i].type == ELEM_INPUT_TEXT) { t->render_list.focused_element = i; goto key_done; }
            }
            goto key_done;
        }
    }

    if (bd->url_bar_focused) {
        int len = strlen(t->url);
        if (c == '\n' || c == '\r') {
            search(win);
        } else if (c == '\b') {
            if (bd->url_cursor_pos > 0) {
                memmove(t->url + bd->url_cursor_pos - 1, t->url + bd->url_cursor_pos, len - bd->url_cursor_pos + 1);
                bd->url_cursor_pos--;
            }
        } else if (c == KEY_LEFT) {
            if (bd->url_cursor_pos > 0) bd->url_cursor_pos--;
        } else if (c == KEY_RIGHT) {
            if (bd->url_cursor_pos < len) bd->url_cursor_pos++;
        } else if (c == KEY_HOME) {
            bd->url_cursor_pos = 0;
        } else if (c == KEY_END) {
            bd->url_cursor_pos = len;
        } else if (c == KEY_DELETE) {
            if (bd->url_cursor_pos < len) {
                memmove(t->url + bd->url_cursor_pos, t->url + bd->url_cursor_pos + 1, len - bd->url_cursor_pos);
            }
        } else if ((unsigned char)c >= 32 && (unsigned char)c <= 126) {
            if (len < 254) {
                memmove(t->url + bd->url_cursor_pos + 1, t->url + bd->url_cursor_pos, len - bd->url_cursor_pos + 1);
                t->url[bd->url_cursor_pos] = c;
                bd->url_cursor_pos++;
            }
        }
    }

    key_done:
    is_dirty(TRUE);
}

static void reaper_cleanup(Window* win) {
    Process* p = get_process(win->pid);
    if (p && p->data) {
        Meta* bd = (Meta*)p->data;
        for (int i = 0; i < bd->tab_count; i++) {
            release_tab_img(bd->tabs[i], bd);
            tab_free(bd->tabs[i]);
        }
        kfree(p->data); p->data = NULL;
    }
    jk_tab = -1;
    jk_active = 0;
    db_y = db_vy = db_jd = db_dir = dino_score = 0;
    db_ox = 100;
    db_charge = -1;
    dino_last = 0;
}

void launch_reaper(void) {
    Process* p = create_process("Reaper Browser");
    if (!p) return;

    Meta* bd = (Meta*)kmalloc(sizeof(Meta));
    if (!bd) {
        kprint("[Reaper] launch_reaper: kmalloc(%d) failed for Meta\n", (int)sizeof(Meta));
        cleanup_process(p->pid);
        return;
    }
    memset(bd, 0, sizeof(Meta));
    bd->img_mem_limit = (uint32)((g_total_size * 20ull) / 100ull);
    if (bd->img_mem_limit < IMAGE_INITIAL_BUFFER)
        bd->img_mem_limit = IMAGE_INITIAL_BUFFER;
    bd->mouse_hover_tab = -1;
    bd->mouse_hover_close = -1;
    bd->hover_submit_idx = -1;
    bd->link_hover_idx = -1;
    bd->url_bar_focused = FALSE;
    bd->next_tab_id = 1;

    bd->tabs[0] = tab_create(bd->next_tab_id++);
    if (!bd->tabs[0]) {
        kprint("[Reaper] launch_reaper: tab_create failed, aborting launch\n");
        kfree(bd);
        cleanup_process(p->pid);
        return;
    }
    tab_load_homepage(bd->tabs[0]);
    bd->tab_count = 1;
    bd->active_tab = 0;
    bd->url_cursor_pos = 0;
    bd->url_view_offset = 0;
    p->data = (char*)bd;

    Window* w = window(p->pid, "Reaper Browser", -1, -1, 540, 440);
    if (!w) { tab_free(bd->tabs[0]); kfree(bd); cleanup_process(p->pid); return; }

    w->min_width = 540;
    w->min_height = 440;
    w->content_renderer = render_Reaper;
    w->on_key_press = on_key_inp;
    w->on_mouse_move = on_m_move;
    w->on_mouse_down = on_m_down;
    w->on_mouse_interact = on_scroll_thumb;
    w->on_mouse_up = on_m_up;
    w->on_scroll = on_scroll;
    w->on_close = reaper_cleanup;
    fetch_img(w, bd->tabs[0]); 
}