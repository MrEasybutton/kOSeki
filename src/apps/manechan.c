#include "apps/manechan.h"
#include "procsys.h"
#include "gui.h"
#include "pon.h"
#include "graphics.h"
#include "string.h"
#include "kheap.h"
#include "vesa.h"
#include "fonts.h"
#include "console.h"
#include "pmm.h"
#include "serial.h"
#include "kronii.h"

#define WIN_BORDER 2
#define TITLEBAR_H 20

#define MCHAN_CLOSE_WINDOW(w) close_win((w)->id)
#define MCHAN_LIVE_REFRESH 1
extern uint32 g_timer_hz;

#define MCHAN_COL_MAIN RGB(67, 197, 245)
#define MCHAN_COL_2 RGB(0, 219, 244)
#define MCHAN_TEXT RGB(20, 58, 78)
#define MCHAN_TEXT_DIM RGB(78, 124, 144)
#define MCHAN_TEXT_SHADOW RGB(214, 242, 248)

#define MCHAN_COL_OK RGB(22, 150, 110)
#define MCHAN_COL_ERR RGB(206, 62, 76)
#define MCHAN_COL_END RGB(140, 160, 170)

// hey uhhh awkward moment here
// I had gpt do the layout macros so its kinda rough, I promise I'll fix it later

#define MCHAN_RADIUS 6
#define MCHAN_ROW_H 26
#define MCHAN_VISIBLE_ROWS 8
#define MCHAN_HEAD_H 20
#define MCHAN_PAD 6
#define MCHAN_SB_W 12
#define MCHAN_WIN_W 640
#define MCHAN_MAIN_W 360
#define MCHAN_SIDE_GAP 8
#define MCHAN_SIDE_X (MCHAN_MAIN_W + MCHAN_SIDE_GAP)
#define MCHAN_SIDE_W (MCHAN_WIN_W - 2 * WIN_BORDER - MCHAN_SIDE_X - MCHAN_PAD)
#define MCHAN_HISTORY_CAP 120
#define MCHAN_LOG_VISIBLE 12
#define MCHAN_LOG_LINE_H 15
#define MCHAN_LOG_CHARS ((MCHAN_SIDE_W - 20) / 10)

#define MCHAN_BOX_W (MCHAN_MAIN_W - 2 * MCHAN_PAD - 2 * WIN_BORDER)
#define MCHAN_VIEW_H (MCHAN_VISIBLE_ROWS * MCHAN_ROW_H)

#define MCHAN_WELL_Y (MCHAN_PAD + MCHAN_HEAD_H)
#define MCHAN_WELL_H (MCHAN_VIEW_H + 6)
#define MCHAN_LIST_X (MCHAN_PAD + 3)
#define MCHAN_LIST_Y (MCHAN_WELL_Y + 3)
#define MCHAN_LIST_W (MCHAN_BOX_W - 6)

#define MCHAN_INFO_Y (MCHAN_WELL_Y + MCHAN_WELL_H + MCHAN_PAD)
#define MCHAN_INFO_H 52
#define MCHAN_RAM_Y (MCHAN_INFO_Y + MCHAN_INFO_H + MCHAN_PAD)
#define MCHAN_RAM_H 36

#define MCHAN_SIDE_LOG_H (MCHAN_LOG_VISIBLE * MCHAN_LOG_LINE_H + 30)
#define MCHAN_WIN_H 480
#define MCHAN_SIDE_LOG_Y (MCHAN_WIN_H - MCHAN_SIDE_LOG_H - MCHAN_PAD) - 22
#define MCHAN_GRAPH_H (MCHAN_SIDE_LOG_Y - 20 - MCHAN_PAD)
#define MCHAN_GRAPH_BOX_H ((MCHAN_GRAPH_H - MCHAN_PAD) / 2) - 5

#define MCHAN_COL_PID 8
#define MCHAN_COL_NAME 48
#define MCHAN_COL_KIND 214
#define MCHAN_NAME_MAX 16

#define MCHAN_END_W 36
#define MCHAN_END_H 18
#define MCHAN_END_Y ((MCHAN_ROW_H - MCHAN_END_H) / 2)

typedef struct {
    int pid;
    PON_Comp* list;
    int row_count;
    uint32 sig;
    int selected_pid;
    char status[40];
    uint8 cpu_history[MCHAN_HISTORY_CAP];
    uint8 ram_history[MCHAN_HISTORY_CAP];
    int history_count;
    int history_head;
    uint32 last_sample_tick;
    int log_scroll;
} GEMmChan_d;

typedef struct { int pid; int idx; } TaskRow;
typedef struct { const char* phrase; uint32 color; } LogFlag;

static const LogFlag g_MCHAN_log_colors[] = {
    { "FAT", RGB(156, 102, 54) },
    { "PROCSYS", RGB(80, 185, 102) },
    { "ENDPROC", RGB(200, 80, 100) },
    { "GUI", RGB(175, 105, 195) },
    { "pebble", RGB(85, 50, 105) },
};

static GEMmChan_d* g_tm = NULL;
static int g_view_y = 0;
static int g_view_h = 0;

static void reGLOSS(int x, int y, int w, int gloss_h, int full_h, int a1, int a2) {
    int d = gloss_h > 1 ? gloss_h - 1 : 1;
    for (int i = 0; i < gloss_h; i++) {
        int in = rrect_inset(i, w, full_h, MCHAN_RADIUS);
        rect(x + in, y + i, w - 2 * in, 1, RGBA(255, 255, 255, a1 + (a2 - a1) * i / d));
    }
}
static void box(int x, int y, int w, int h) {
    rrect_fill_border(x, y, w, h, MCHAN_RADIUS, 1, RGB(252, 255, 255), RGB(104, 148, 164));
    rrect_grad(x + 2, y + 2, w - 4, h - 4, MCHAN_RADIUS - 2, RGB(238, 251, 254), RGB(202, 234, 243));
    reGLOSS(x + 2, y + 2, w - 4, (h - 4) * 45 / 100, h - 4, 130, 20);
}

static int text_adv(void) {
    const FontInfo* font = get_font_info(FONT_KALNIA);
    return font ? font->width + 1 : 11;
}

static void text_shadowed(const char* s, int x, int y, uint32 color) { //TODO: make global
    text(s, x + 1, y + 1, MCHAN_TEXT_SHADOW, FONT_KALNIA, FALSE);
    text(s, x, y, color, FONT_KALNIA, FALSE);
}
static void text_r_align(const char* s, int right_x, int y, uint32 color) {
    text_shadowed(s, right_x - (int)strlen(s) * text_adv(), y, color);
}

static void status(GEMmChan_d* d, const char* msg) {
    strncpy(d->status, msg, sizeof(d->status) - 1);
    d->status[sizeof(d->status) - 1] = '\0';
}

static void stat_sample(GEMmChan_d* d) {
    if (!d) return;

    uint32 interval = g_timer_hz / 4;
    if (interval == 0) interval = 1;
    if (d->history_count > 0 && timer_ticks - d->last_sample_tick < interval) {
        return;
    }

    uint32 heap_start = (uint32)(uintptr_t)g_kheap_start_addr;
    uint32 heap_end = (uint32)(uintptr_t)g_kheap_end_addr;
    uint32 heap_total = heap_end > heap_start ? heap_end - heap_start : 0;
    uint32 heap_used = kheap_get_allocated_bytes();
    uint8 mem = heap_total ? (uint8)((heap_used * 100u) / heap_total) : 0;
    if (mem > 100) mem = 100;

    d->cpu_history[d->history_head] = (uint8)cpu_usage();
    d->ram_history[d->history_head] = mem;
    d->history_head = (d->history_head + 1) % MCHAN_HISTORY_CAP;
    if (d->history_count < MCHAN_HISTORY_CAP) d->history_count++;
    d->last_sample_tick = timer_ticks;
}

static double get_heap_perc(void) {
    uint32 heap_start = (uint32)(uintptr_t)g_kheap_start_addr;
    uint32 heap_end = (uint32)(uintptr_t)g_kheap_end_addr;
    uint32 heap_total = heap_end > heap_start ? heap_end - heap_start : 0;
    return heap_total ? (double)kheap_get_allocated_bytes() / (double)heap_total * 100.0
                      : 0.0;
}

static void resgraph_conn(int x0, int y0, int x1, int y1, uint32 color) {
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;

    for (;;) {
        rect(x0, y0, 2, 2, color);
        if (x0 == x1 && y0 == y1) break;
        int twice_err = 2 * err;
        if (twice_err >= dy) {
            err += dy;
            x0 += sx;
        }
        if (twice_err <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void resgraph_series(const uint8* history, const GEMmChan_d* d,
                            int graph_x, int graph_y, int graph_w, int graph_h,
                            uint32 color) {
    if (!history || !d || d->history_count <= 0 || graph_w <= 1 || graph_h <= 1)
        return;

    int prev_x = 0;
    int prev_y = 0;

    for (int i = 0; i < d->history_count; i++) {
        int logical = d->history_count - 1 - i;
        int slot = (d->history_head - 1 - logical + MCHAN_HISTORY_CAP) % MCHAN_HISTORY_CAP;
        int px = graph_x + (d->history_count == 1 ? 0 : (i * (graph_w - 1)) / (d->history_count - 1));
        int py = graph_y + graph_h - 1 - ((int)history[slot] * (graph_h - 2)) / 100;
        if (i > 0) resgraph_conn(prev_x, prev_y, px, py, color);
        prev_x = px;
        prev_y = py;
    }
}

static void resgraph(const char* title, const uint8* history, uint32 current, const GEMmChan_d* d,
                     int x, int y, int w, int h, uint32 color) {
    int graph_x = x + 10;
    int graph_y = y + 22;
    int graph_w = w - 20;
    int graph_h = h - 30;

    char stats[64];
    if (strcmp(title, "CPU") == 0) snprintf(stats, sizeof(stats), "%s %u%%", title, current);
    else snprintf(stats, sizeof(stats), "%s %.1f%%", title, get_heap_perc());

    text_shadowed(stats, x + 10, y + 5, MCHAN_TEXT);
    rect(graph_x, graph_y, graph_w, graph_h, RGB(218, 240, 246));
    for (int i = 1; i < 4; i++)
        rect(graph_x, graph_y + graph_h * i / 4, graph_w, 1, RGB(190, 220, 230));

    if (d->history_count < 1) return;
    set_clip(graph_x, graph_y, graph_w, graph_h);
    resgraph_series(history, d, graph_x, graph_y, graph_w, graph_h, color);
    reset_clip();
}

static uint32 log_col(const char* line) {
    if (!line || line[0] != '[') return MCHAN_TEXT_DIM;

    const char* end = strchr(line + 1, ']');
    if (!end) return MCHAN_TEXT_DIM;

    char process[40];
    int length = (int)(end - line - 1);
    if (length <= 0) return MCHAN_TEXT_DIM;
    if (length >= (int)sizeof(process)) length = sizeof(process) - 1;
    memcpy(process, line + 1, length);
    process[length] = '\0';

    for (int i = 0; i < (int)(sizeof(g_MCHAN_log_colors) / sizeof(g_MCHAN_log_colors[0])); i++) {
        if (strstr(process, g_MCHAN_log_colors[i].phrase)) {
            return g_MCHAN_log_colors[i].color;
        }
    }
    return MCHAN_TEXT_DIM;
}

static void sidepanel(GEMmChan_d* d, int x, int y) {
    int graph_w = MCHAN_SIDE_W;
    int graph_y = y + 26;
    int log_y = y + MCHAN_SIDE_LOG_Y;

    box(x, graph_y, graph_w, MCHAN_GRAPH_BOX_H);
    resgraph("CPU", d->cpu_history, cpu_usage(), d, x, graph_y, graph_w, MCHAN_GRAPH_BOX_H, RGB(34, 150, 205));
    graph_y += MCHAN_GRAPH_BOX_H + MCHAN_PAD;
    box(x, graph_y, graph_w, MCHAN_GRAPH_BOX_H);
    resgraph("MEM", d->ram_history, (uint32)get_heap_perc(), d, x, graph_y, graph_w, MCHAN_GRAPH_BOX_H, MCHAN_COL_OK);

    box(x, log_y, graph_w, MCHAN_SIDE_LOG_H);
    int total = serial_log_count();
    int max_scroll = total > MCHAN_LOG_VISIBLE ? total - MCHAN_LOG_VISIBLE : 0;
    if (d->log_scroll > max_scroll) d->log_scroll = max_scroll;
    if (d->log_scroll < 0) d->log_scroll = 0;

    char header[40];
    sprintf(header, "SERIAL");
    text_shadowed(header, x + 10, log_y + 5, MCHAN_TEXT);

    int first = total - MCHAN_LOG_VISIBLE - d->log_scroll;
    if (first < 0) first = 0;
    int line_y = log_y + 22;
    set_clip(x + 8, line_y, graph_w - 16, MCHAN_LOG_VISIBLE * MCHAN_LOG_LINE_H);
    for (int i = 0; i < MCHAN_LOG_VISIBLE && first + i < total; i++) {
        char line[SERIAL_LOG_LINE_LENGTH];
        if (!serial_log_get(first + i, line, sizeof(line))) continue;
        if ((int)strlen(line) > MCHAN_LOG_CHARS) line[MCHAN_LOG_CHARS] = '\0';
        text_shadowed(line, x + 10, line_y + i * MCHAN_LOG_LINE_H, log_col(line));
    }
    reset_clip();
}

static void shortname(char* out, const char* src, int max) {
    strncpy(out, src ? src : "?", max);
    out[max] = '\0';
    if (src && (int)strlen(src) > max && max >= 2) {
        out[max - 2] = '.';
        out[max - 1] = '.';
    }
}

static Process* MCHAN_proc(int pid) {
    Process* p = (pid >= 0 && pid < MAX_PROCESSES) ? processes[pid] : NULL;
    return (p && p->is_valid) ? p : NULL;
}

static BOOL MCHAN_in_view(int ay) {
    return ay >= g_view_y && ay + MCHAN_ROW_H <= g_view_y + g_view_h;
}

static void MCHAN_row_destroy(PON_Comp* comp) {
    if (comp && comp->data) kfree(comp->data);
}

static void MCHAN_noop_draw(PON_Comp* comp, int ax, int ay) {
    (void)comp; (void)ax; (void)ay;
}

static void taskrow(PON_Comp* comp, int ax, int ay) {
    TaskRow* row = (TaskRow*)comp->data;
    if (!row || !g_tm) return;
    if (!MCHAN_in_view(ay)) return;

    Process* p = MCHAN_proc(row->pid);
    if (!p) return;

    ay += 1;

    int w = comp->width - 8;
    int h = MCHAN_ROW_H - 2;
    BOOL selected = (row->pid == g_tm->selected_pid);
    ax += 4;

    rect(ax, ay, w, h, (row->idx & 1) ? RGB(230, 245, 250) : RGB(246, 252, 254));
    rect(ax, ay, w, h / 2, RGBA(255, 255, 255, 110));
    rect(ax, ay + h - 1, w, 1, RGBA(60, 150, 170, 55));

    if (selected) {
        rect(ax, ay, w, h, RGBA(67, 197, 245, 85));
        rect(ax, ay, w, 1, MCHAN_COL_MAIN);
        rect(ax, ay + h - 1, w, 1, MCHAN_COL_MAIN);
        rect(ax, ay, 1, h, MCHAN_COL_MAIN);
        rect(ax + w - 1, ay, 1, h, MCHAN_COL_MAIN);
        rect(ax + 1, ay + 1, 3, h - 2, MCHAN_COL_2);
    }

    uint32 name_color = MCHAN_TEXT;
    if (row->pid == g_tm->pid) name_color = RGB(22, 116, 170);
    if (p->state == PROCESS_STATE_ERROR) name_color = MCHAN_COL_ERR;
    else if (p->state == PROCESS_STATE_TERMINATED) name_color = MCHAN_COL_END;

    char buf[16];
    sprintf(buf, "%d", p->pid);
    text_shadowed(buf, ax + MCHAN_COL_PID, ay + 4, MCHAN_TEXT_DIM);

    char name[MCHAN_NAME_MAX + 1];
    shortname(name, p->name, MCHAN_NAME_MAX);
    text_shadowed(name, ax + MCHAN_COL_NAME, ay + 4, name_color);

    text_shadowed(p->window_exists ? "win" : "BG", ax + MCHAN_COL_KIND, ay + 4,
                  p->window_exists ? MCHAN_TEXT : MCHAN_TEXT_DIM);
}

static int get_PID(PON_Comp* comp) { return comp ? (int)(uintptr_t)comp->appdata - 1 : -1; }

static void click_task(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x; (void)rel_y;
    if (!g_tm) return;
    int pid = get_PID(comp);
    if (!MCHAN_proc(pid)) return;
    g_tm->selected_pid = pid;
    g_tm->status[0] = '\0';
    is_dirty(TRUE);
}

static void end_btn(PON_Comp* comp, int ax, int ay) {
    if (!g_tm) return;
    int pid = get_PID(comp);
    Process* p = MCHAN_proc(pid);
    if (!p) return;
    if (ay - MCHAN_END_Y < g_view_y || ay - MCHAN_END_Y + MCHAN_ROW_H > g_view_y + g_view_h) return;

    int adv = text_adv();
    int w = comp->width, h = comp->height;

    if (pid == g_tm->pid) {
        text_shadowed(" ^", ax + (w - 3 * adv) / 2, ay + 1, RGB(34, 150, 205));
        return;
    }
    if (!p->window_exists) {
        text_shadowed("-", ax + (w - adv) / 2, ay + 1, MCHAN_COL_END);
        return;
    }

    rect(ax, ay, w, h, RGB(150, 36, 52));
    rect_grad(ax + 1, ay + 1, w - 2, h - 2, RGB(250, 120, 124), RGB(206, 52, 68));
    rect(ax + 1, ay + 1, w - 2, (h - 2) / 2, RGBA(255, 255, 255, 70));
    int tx = ax + (w - 3 * adv) / 2;
    text("END", tx + 3, ay + 2, RGB(128, 26, 40), FONT_KALNIA, FALSE);
    text("END", tx + 2, ay + 1, RGB(255, 255, 255), FONT_KALNIA, FALSE);
}

static void on_end_click(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x; (void)rel_y;
    GEMmChan_d* d = g_tm;
    if (!d) return;

    int pid = get_PID(comp);
    Process* target = MCHAN_proc(pid);
    if (!target) { status(d, "task has already been closed."); is_dirty(TRUE); return; }
    if (pid == d->pid) { status(d, "huh"); is_dirty(TRUE); return; }

    Window* win = get_win_by_pid(pid);
    if (!win) { status(d, "no window can be closed"); is_dirty(TRUE); return; }

    char name[MCHAN_NAME_MAX + 1];
    shortname(name, target->name, MCHAN_NAME_MAX);

    MCHAN_CLOSE_WINDOW(win);

    if (d->selected_pid == pid) d->selected_pid = -1;
    char msg[40];
    sprintf(msg, "Ended %s", name);
    status(d, msg);
    is_dirty(TRUE);
}

static PON_Comp* comp_task_row(int y, int pid, int idx, int row_w) {
    int end_x = row_w - MCHAN_END_W - 4;
    PON_Comp* comp = PON_summon(COMP_GENERIC, 0, y, row_w, MCHAN_ROW_H);
    if (!comp) return NULL;

    TaskRow* row = (TaskRow*)kmalloc(sizeof(TaskRow));
    if (!row) {
        PON_free(comp);
        return NULL;
    }
    row->pid = pid;
    row->idx = idx;
    comp->data = row;
    comp->destroy = MCHAN_row_destroy;
    comp->draw = taskrow;

    PON_Comp* sel = BUTTON(0, 0, end_x - 2, MCHAN_ROW_H, "", click_task);
    if (sel) {
        sel->appdata = (void*)(uintptr_t)(pid + 1);
        sel->draw = MCHAN_noop_draw;
        PON_child(comp, sel);
    }

    PON_Comp* end = BUTTON(end_x, MCHAN_END_Y, MCHAN_END_W, MCHAN_END_H, "END", on_end_click);
    if (end) {
        end->appdata = (void*)(uintptr_t)(pid + 1);
        end->draw = end_btn;
        PON_child(comp, end);
    }
    return comp;
}

static uint32 crackSig(void) {
    uint32 sig = 2166136261u;
    for (int pid = 0; pid < MAX_PROCESSES; pid++) {
        Process* p = processes[pid];
        if (!p) continue;
        sig = (sig ^ (uint32)(pid + 1)) * 16777619u;
        sig = (sig ^ ((uint32)p->state | ((uint32)p->is_valid << 4) | ((uint32)p->window_exists << 5))) * 16777619u;
        if (p->name) {
            for (const char* c = p->name; *c; c++) sig = (sig ^ (uint8)*c) * 16777619u;
        }
    }
    return sig;
}

static int max_scroll(const GEMmChan_d* d) {
    int max = (d->row_count - MCHAN_VISIBLE_ROWS) * MCHAN_ROW_H;
    return max > 0 ? max : 0;
}

static void rebuild(GEMmChan_d* d) {
    int keep_scroll = d->list ? d->list->scroll_y : 0;
    if (d->list) PON_free(d->list);

    d->list = PANEL(MCHAN_LIST_X, MCHAN_LIST_Y, MCHAN_LIST_W, MCHAN_VIEW_H, RGB(238, 249, 252));
    d->row_count = 0;
    if (!d->list) return;

    int total = 0;
    for (int pid = 0; pid < MAX_PROCESSES; pid++) {
        if (MCHAN_proc(pid)) total++;
    }
    int row_w = total > MCHAN_VISIBLE_ROWS ? MCHAN_LIST_W - MCHAN_SB_W - 2 : MCHAN_LIST_W;

    for (int pid = 0; pid < MAX_PROCESSES; pid++) {
        Process* p = processes[pid];
        if (!p || !p->is_valid) continue;
        PON_Comp* row = comp_task_row(d->row_count * MCHAN_ROW_H, pid, d->row_count, row_w);
        if (!row) continue;
        PON_child(d->list, row);
        d->row_count++;
    }

    int max = max_scroll(d);
    if (keep_scroll > max) keep_scroll = max;
    if (keep_scroll < 0) keep_scroll = 0;
    d->list->scroll_y = keep_scroll;

    if (d->selected_pid >= 0 && !MCHAN_proc(d->selected_pid)) d->selected_pid = -1;
}

static void on_scroll(GEMmChan_d* d, int dir) {
    if (!d->list) return;
    int s = d->list->scroll_y + dir * MCHAN_ROW_H;
    int max = max_scroll(d);
    if (s > max) s = max;
    if (s < 0) s = 0;
    d->list->scroll_y = s;
    is_dirty(TRUE);
}

static GEMmChan_d* get_data(Window* win) {
    if (!win) return NULL;
    Process* p = get_process(win->pid);
    return p ? (GEMmChan_d*)p->data : NULL;
}

static void task_deets(GEMmChan_d* d, int bx, int by) {
    int right = bx + MCHAN_BOX_W - 10;
    int lx = bx + 10;
    Process* sp = MCHAN_proc(d->selected_pid);

    if (!sp) {
        text_shadowed(d->status[0] ? d->status : "Select a task to see more.", lx, by + 8, MCHAN_TEXT_DIM);
        text_shadowed("(click END to close a task)", lx, by + 28, MCHAN_TEXT_DIM);
        return;
    }

    char name[20];
    shortname(name, sp->name, 18);
    char line[64];
    sprintf(line, "#%d %s", sp->pid, name);
    text_shadowed(line, lx, by + 4, sp->pid == d->pid ? RGB(22, 116, 170) : MCHAN_TEXT);

    Window* w = sp->window_exists ? (Window*)sp->window : NULL;
    if (w) sprintf(line, "win #%d %dx%d at %d,%d", w->id, w->width, w->height, w->x, w->y);
    else sprintf(line, "No window (background task)");
    text_shadowed(line, lx, by + 19, MCHAN_TEXT_DIM);

    sprintf(line, "data: %s bufsize: %d B",
            sp->data ? (sp->proc_isowner ? "owned" : "shared") : "none",
            (int)sp->curr_buf_len);
    text_shadowed(line, lx, by + 34, RGB(108, 150, 204));
}

static void render_GEMmChan(Window* win) {
    GEMmChan_d* d = get_data(win);
    if (!d) return;

    uint32 sig = crackSig();
    if (!d->list || sig != d->sig) {
        d->sig = sig;
        rebuild(d);
    }
    if (!d->list) return;

    int cx = win->x + WIN_BORDER;
    int cy = win->y + TITLEBAR_H + WIN_BORDER;
    int cw = win->width - 2 * WIN_BORDER;
    int ch = win->height - TITLEBAR_H - 2 * WIN_BORDER;
    int bx = cx + MCHAN_PAD;
    stat_sample(d);

    int dg = ch > 1 ? ch - 1 : 1;
    for (int i = 0; i < ch; i++)
        rect(cx, cy + i, cw, 1, (RGB(25 + (15 - 25) * i / dg,
                                     180 + (145 - 180) * i / dg,
                                     220 + (190 - 220) * i / dg)));

    int sheen_h = ch * 35 / 100;
    for (int i = 0; i < sheen_h; i++) {
        rect(cx, cy + i, cw, 1, RGBA(255, 255, 255, 80 - 75 * i / (sheen_h > 1 ? sheen_h - 1 : 1)));
    }

    int tx = cx + MCHAN_LIST_X;
    int ty = cy + MCHAN_PAD + 2;
    text_shadowed("PID", tx + MCHAN_COL_PID, ty, MCHAN_TEXT);
    text_shadowed("NAME", tx + MCHAN_COL_NAME, ty, MCHAN_TEXT);
    text_shadowed("TYPE", tx + MCHAN_COL_KIND, ty, MCHAN_TEXT);
    rrect_fill_border(bx, cy + MCHAN_WELL_Y, MCHAN_BOX_W, MCHAN_WELL_H, MCHAN_RADIUS, 1, RGB(238, 249, 252), RGB(104, 148, 164));

    g_view_y = cy + MCHAN_LIST_Y;
    g_view_h = MCHAN_VIEW_H;
    set_clip(cx + MCHAN_LIST_X, g_view_y, MCHAN_LIST_W, g_view_h);
    PON_render(d->list, cx, cy);
    reset_clip();

    if (d->row_count > MCHAN_VISIBLE_ROWS) {
        int sb_x = cx + MCHAN_LIST_X + MCHAN_LIST_W - MCHAN_SB_W;
        int sb_h = g_view_h;
        int thumb_h = (sb_h * MCHAN_VISIBLE_ROWS) / d->row_count;
        if (thumb_h < 18) thumb_h = 18;
        int thumb_y = g_view_y + (d->list->scroll_y * (sb_h - thumb_h)) / max_scroll(d);
        rrect_fill(sb_x, g_view_y, MCHAN_SB_W, sb_h, MCHAN_RADIUS, RGB(206, 230, 238));
        rrect_fill(sb_x + 1, thumb_y, MCHAN_SB_W - 2, thumb_h, MCHAN_RADIUS - 1, RGB(34, 150, 205));
        rrect_grad(sb_x + 2, thumb_y + 1, MCHAN_SB_W - 4, thumb_h - 2, MCHAN_RADIUS - 2, RGB(120, 236, 252), RGB(67, 197, 245));
        reGLOSS(sb_x + 2, thumb_y + 1, MCHAN_SB_W - 4, (thumb_h - 2) / 2, thumb_h - 2, 150, 30);
    }

    box(bx, cy + MCHAN_INFO_Y, MCHAN_BOX_W, MCHAN_INFO_H);
    task_deets(d, bx, cy + MCHAN_INFO_Y);

    uint32 total_mb = pmm_get_max_blocks() / 256;
    uint32 used_mb = pmm_get_used_blocks() / 256;
    int windows = 0;
    for (int pid = 0; pid < MAX_PROCESSES; pid++) {
        Process* p = MCHAN_proc(pid);
        if (p && p->window_exists) windows++;
    }

    int ram_y = cy + MCHAN_RAM_Y;
    box(bx, ram_y, MCHAN_BOX_W, MCHAN_RAM_H);

    char info[48];
    sprintf(info, "RAM %u/%u MB", used_mb, total_mb);
    text_shadowed(info, bx + 10, ram_y + 4, MCHAN_TEXT);
    sprintf(info, "%d tasks, %d win", d->row_count, windows);
    text_r_align(info, bx + MCHAN_BOX_W - 10, ram_y + 4, MCHAN_TEXT_DIM);

    int meter_x = bx + 10;
    int meter_w = MCHAN_BOX_W - 20;
    int meter_y = ram_y + 23;
    rrect_fill_border(meter_x, meter_y, meter_w, 8, MCHAN_RADIUS, 1, RGB(214, 236, 244), RGB(252, 255, 255));
    if (total_mb > 0) {
        int fill = (int)(((uint64)used_mb * (uint64)(meter_w - 2)) / total_mb);
        if (fill > meter_w - 2) fill = meter_w - 2;
        if (fill >= 4) {
            rrect_grad(meter_x + 1, meter_y + 1, fill, 6, MCHAN_RADIUS - 2, RGB(0, 219, 244), RGB(67, 197, 245));
            reGLOSS(meter_x + 1, meter_y + 1, fill, 3, 6, 160, 40);
        }

        sidepanel(d, cx + MCHAN_SIDE_X, cy);
    }

#if MCHAN_LIVE_REFRESH
    is_dirty(TRUE);
#endif
}

static BOOL m_handler(Window* win, int x, int y, int type) {
    GEMmChan_d* d = get_data(win);
    if (!d || !d->list) return FALSE;

    int ox = win->x + WIN_BORDER;
    int oy = win->y + TITLEBAR_H + WIN_BORDER;

    BOOL over_view = x >= MCHAN_LIST_X && x < MCHAN_LIST_X + MCHAN_LIST_W &&
                     y >= MCHAN_LIST_Y && y < MCHAN_LIST_Y + MCHAN_VIEW_H;
    int mx = over_view ? ox + x : -10000;
    int my = over_view ? oy + y : -10000;

    BOOL changed = handle_mouse(d->list, ox, oy, mx, my, type) ? TRUE : FALSE;
    if (changed) is_dirty(TRUE);
    return changed;
}

static void m_down(Window* win, int x, int y) { m_handler(win, x, y, PON_MOUSE_DOWN); }
static void m_up(Window* win, int x, int y) { m_handler(win, x, y, PON_MOUSE_UP); }
static void m_move(Window* win, int x, int y) { m_handler(win, x, y, PON_MOUSE_MOVE); }
static void m_scroll(Window* win, int delta) {
    GEMmChan_d* d = get_data(win);
    if (!d || delta == 0) return;

    extern int g_mouse_x_pos;
    extern int g_mouse_y_pos;
    int side_x = win->x + WIN_BORDER + MCHAN_SIDE_X;
    int log_y = win->y + TITLEBAR_H + WIN_BORDER + MCHAN_SIDE_LOG_Y;
    if (g_mouse_x_pos >= side_x && g_mouse_x_pos < side_x + MCHAN_SIDE_W &&
        g_mouse_y_pos >= log_y && g_mouse_y_pos < log_y + MCHAN_SIDE_LOG_H) {
        d->log_scroll += delta > 0 ? -1 : 1;
        int total = serial_log_count();
        int max_scroll = total > MCHAN_LOG_VISIBLE ? total - MCHAN_LOG_VISIBLE : 0;
        if (d->log_scroll < 0) d->log_scroll = 0;
        if (d->log_scroll > max_scroll) d->log_scroll = max_scroll;
        is_dirty(TRUE);
        return;
    }
    on_scroll(d, delta > 0 ? 1 : -1);
}

static void GEMmChan_cleanup(Window* win) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p) return;
    GEMmChan_d* d = (GEMmChan_d*)p->data;
    if (d) {
        if (d->list) PON_free(d->list);
        kfree(d);
        p->data = NULL;
    }
    g_tm = NULL;
}

void launch_GEMmChan(void) {
    if (g_tm) return;

    Process* p = create_process("GEMm-chan");
    if (!p) return;

    GEMmChan_d* d = (GEMmChan_d*)kmalloc(sizeof(GEMmChan_d));
    if (!d) {
        cleanup_process(p->pid);
        return;
    }
    memset(d, 0, sizeof(GEMmChan_d));
    d->pid = p->pid;
    d->selected_pid = -1;
    p->data = d;

    Window* w = window(p->pid, "GEMm-chan", -1, -1, MCHAN_WIN_W, MCHAN_WIN_H);
    if (!w) {
        kfree(d);
        p->data = NULL;
        cleanup_process(p->pid);
        return;
    }

    g_tm = d;
    w->content_renderer = render_GEMmChan;
    w->on_click = NULL;
    w->on_mouse_down = m_down;
    w->on_mouse_up = m_up;
    w->on_mouse_move = m_move;
    w->on_scroll = m_scroll;
    w->on_close = GEMmChan_cleanup;

    is_dirty(TRUE);
}