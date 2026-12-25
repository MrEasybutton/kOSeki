#include "apps/Novella.h"
#include "procsys.h"
#include "gui.h"
#include "pon.h"
#include "string.h"
#include "graphics.h"
#include "kheap.h"
#include "vesa.h"
#include "fonts.h"
#include "console.h"
#include "serial.h"
#include "keyboard.h"
#include "fat32.h"
#include "baux2/baux2.h"

#define WIN_BORDER 2
#define TITLEBAR_H 20
#define FONT FONT_KALNIA // we gonna config this maybe
#define DIALOG_WIDTH 300
#define DIALOG_HEIGHT 160
#define BUTTON_HEIGHT 32
#define NOV_PATH_LEN 512

#define SCROLL_LEE 19
#define INK_COL RGB(25,20,40)
#define CHAT_COL RGB(100, 96, 112)

#define ACCENT_MAIN RGB(160, 154, 165)
#define ACCENT_SEC RGB(200, 187, 216)
#define TEXT_COL_1 RGB(240, 240, 245)
#define TEXT_COL_2 RGB(180, 180, 190)
#define BORDER_COL RGB(50, 50, 58)

#define BAUDOL_W 280
#define NOV_LIMIT 8192
#define LOG_LIMIT 4096
#define MAX_VISIBLE_LINES 512

typedef enum {
    DIALOG_MODE_NONE,
    DIALOG_MODE_SAVE,
    DIALOG_MODE_LOAD
} DialogMode;

typedef struct {
    PON_Comp* root;
    PON_Comp* notepad;
    PON_Comp* status_bar;
    PON_Comp* status_text;
    PON_Comp* dialog;
    PON_Comp* dialog_input;
    PON_Comp* baudol_panel;
    PON_Comp* var_explorer;
    PON_Comp* log;
    PON_Comp* btn_save;
    PON_Comp* btn_load;
    PON_Comp* btn_run;

    DialogMode dialog_mode;
    int pid;
    int base_window_width;
    int layout_width, layout_height;
    char current_filename[NOV_PATH_LEN];
    char asset_root[256];
    BOOL file_modified;
    BOOL baudol_mode;
    char text_buf[NOV_LIMIT];
    Env* debug_env;
    Stmt** debug_statements;
    int debug_stmt_count;
    char* debug_source;
    int debug_script_pid;
    char run_output[LOG_LIMIT];
    int run_output_len;
    int log_scroll_ofs;
    BOOL log_user_scrolled;
    int exp_scroll_ofs;
    int varexp_max_scroll;

    BOOL is_dragging;
    int drag_start_y;
    int drag_start_y_ofs;
    BOOL is_hovered;
    BOOL is_log_hovered;
    BOOL is_log_dragging;
    int log_drag_start_y;
    int log_drag_start_ofs;
    BOOL is_varexp_hovered; 
    BOOL is_varexp_dragging;
    int exp_drag_start_y;
    int exp_drag_start_ofs;
    int exp_bar_h;
    int exp_thumb_x, exp_thumb_y, exp_thumb_w, exp_thumb_h;
    int bar_x, bar_y, bar_w, bar_h;
    int thumb_x, thumb_y, thumb_width, thumb_height;
    int log_bar_x, log_bar_y, log_bar_width, log_bar_height;
    int log_thumb_x, log_thumb_y, log_thumb_width, log_thumb_height;

    int line_starts[MAX_VISIBLE_LINES];
} NovellaData;

static void nov_key_press(Window* win, unsigned int c);
static void handle_scroll(Window* win, int scroll_delta);

static void unleash_the_dawgs(Window* win);
static void update_layout(NovellaData* app_data);
static void draw_varexp(PON_Comp* comp, int ax, int ay);
static void draw_log(PON_Comp* comp, int ax, int ay);
static void nov_baux2_print(const char* text);
static void append_output_log(NovellaData* app_data, const char* text);

static void sanfl(char* dest, const char* src) {
    if (!dest || !src) return;
    strcpy(dest, src);
    int len = strlen(dest);
    
    if (len >= 4 && strcasecmp(dest + len - 4, ".bx2") == 0) return;
    if (len >= 5 && strcasecmp(dest + len - 5, ".jdon") == 0) return;
    if (len < 4 || strcasecmp(dest + len - 4, ".txt") != 0) {
        strcat(dest, ".txt");
    }
}

static void nov_set_asset_root(NovellaData* app_data, const char* file_path) {
    app_data->asset_root[0] = '\0';
    if (!file_path) return;

    const char* slash = strrchr(file_path, '/');
    if (!slash) return;
    int dir_length = (int)(slash - file_path);
    if (dir_length < 7 || dir_length >= (int)sizeof(app_data->asset_root) ||
        strncmp(file_path + dir_length - 7, ".pebble", 7) != 0) return;

    memcpy(app_data->asset_root, file_path, dir_length);
    app_data->asset_root[dir_length] = '\0';
}

static void append_output_log(NovellaData* app_data, const char* text) {
    if (!app_data || !text) return;

    int len = strlen(text);
    if (len <= 0) return;

    if (app_data->run_output_len + len >= LOG_LIMIT) {
        int overflow = (app_data->run_output_len + len) - (LOG_LIMIT - 1);
        if (overflow >= app_data->run_output_len) {
            app_data->run_output_len = 0;
            app_data->run_output[0] = '\0';
        } else {
            memmove(app_data->run_output, app_data->run_output + overflow, app_data->run_output_len - overflow);
            app_data->run_output_len -= overflow;
            app_data->run_output[app_data->run_output_len] = '\0';
        }
    }

    memcpy(app_data->run_output + app_data->run_output_len, text, len);
    app_data->run_output_len += len;
    app_data->run_output[app_data->run_output_len] = '\0';

    if (!app_data->log_user_scrolled) {
        int total_lines = 0;
        const char* tmp = app_data->run_output;
        if (*tmp) total_lines = 1;
        while (*tmp) {
            if (*tmp == '\n') total_lines++;
            tmp++;
        }

        const FontInfo* font_info = get_font_info(FONT);
        if (font_info && app_data->log) {
            int max_visible_lines = (app_data->log->height - 24) / font_info->height;
            if (max_visible_lines < 1) max_visible_lines = 1;
            int max_scroll = total_lines - max_visible_lines;
            if (max_scroll < 0) max_scroll = 0;
            app_data->log_scroll_ofs = max_scroll;
        }
    }
}

static NovellaData* g_nov_active_dbg = NULL;

static void nov_baux2_print(const char *text) {
    if (g_nov_active_dbg) {
        append_output_log(g_nov_active_dbg, text);
    }
}

static void nov_disable_bx2cb(PON_Comp* comp) {
    if (!comp) return;
    if (comp->appdata) {
        kfree(comp->appdata);
        comp->appdata = NULL;
    }
    comp->on_click = NULL;
    comp->on_change = NULL;
    comp->on_submit = NULL;
    for (int i = 0; i < comp->child_count; i++) {
        nov_disable_bx2cb(comp->children[i]);
    }
}

static void nov_release_dbg(NovellaData* app_data, BOOL close_window) {
    if (!app_data) return;

    Process* BAUx2_proc = (app_data->debug_script_pid >= 0) ? get_process(app_data->debug_script_pid) : NULL;
    if (BAUx2_proc && BAUx2_proc->data) {
        BAUx2_d* baux2_data = (BAUx2_d*)BAUx2_proc->data;
        baux2_data->frame_callback = NULL;
        nov_disable_bx2cb(baux2_data->root_comp);

        if (close_window && BAUx2_proc->window_exists && BAUx2_proc->window) {
            close_win(BAUx2_proc->window->id);
        } else if (close_window && !BAUx2_proc->window_exists) {
            BAUx2_cleanup_proc(BAUx2_proc);
            cleanup_process(BAUx2_proc->pid);
        }
    }

    for (int i = 0; i < app_data->debug_stmt_count; i++) {
        free_stmt(app_data->debug_statements[i]);
    }
    if (app_data->debug_statements) kfree(app_data->debug_statements);
    app_data->debug_statements = NULL;
    app_data->debug_stmt_count = 0;

    if (app_data->debug_env) {
        free_env(app_data->debug_env);
        app_data->debug_env = NULL;
    }
    if (app_data->debug_source) {
        kfree(app_data->debug_source);
        app_data->debug_source = NULL;
    }
    app_data->debug_script_pid = -1;
    app_data->exp_scroll_ofs = 0;
    app_data->varexp_max_scroll = 0;
    app_data->exp_thumb_w = 0;
    app_data->is_varexp_dragging = FALSE;
}

static void status_update(NovellaData* app_data) {
    if (!app_data || !app_data->status_text) return;
    char status[NOV_PATH_LEN + 16];
    strcpy(status, "> ");
    if (app_data->current_filename[0] == '\0') {
        strcat(status, "untitled");
    } else {
        strcat(status, app_data->current_filename);
        if (app_data->file_modified) strcat(status, " *");
    }
    update_str(app_data->status_text, status);
}

static void update_layout(NovellaData* app_data) {
    if (!app_data || !app_data->root || !app_data->notepad || !app_data->baudol_panel) return;

    Process* p = get_process(app_data->pid);
    if (!p || !p->window) return;
    Window* win = p->window;

    app_data->layout_width = win->width;
    app_data->layout_height = win->height;
    app_data->root->width = win->width - (2 * WIN_BORDER);
    app_data->root->height = win->height - TITLEBAR_H - (2 * WIN_BORDER);
    if (app_data->status_bar) {
        app_data->status_bar->width = app_data->root->width;
        app_data->status_bar->y = app_data->root->height - 36;
    }
    if (app_data->dialog) {
        app_data->dialog->x = (app_data->root->width - DIALOG_WIDTH) / 2;
        app_data->dialog->y = (app_data->root->height - DIALOG_HEIGHT) / 2;
    }

    int panel_width = app_data->baudol_mode ? BAUDOL_W : 0;
    if (panel_width && panel_width > app_data->root->width - 5) {
        panel_width = app_data->root->width > 5 ? app_data->root->width - 5 : 0;
    }
    int pad_w = app_data->root->width - panel_width - (panel_width > 0 ? 4 : 0);
    if (pad_w < 1) pad_w = 1;

    app_data->notepad->width = pad_w;
    app_data->notepad->y = 0;
    app_data->notepad->height = app_data->root->height - 32;
    app_data->baudol_panel->visible = app_data->baudol_mode;

    if (app_data->btn_save) app_data->btn_save->x = app_data->root->width - 110;
    if (app_data->btn_load) app_data->btn_load->x = app_data->root->width - 55;
    if (app_data->btn_run) {
        app_data->btn_run->x = app_data->root->width - 165;
        app_data->btn_run->visible = app_data->baudol_mode;
    }

    if (app_data->baudol_mode) {
        app_data->baudol_panel->x = pad_w + 4;
        app_data->baudol_panel->y = 0;
        app_data->baudol_panel->width = panel_width;
        app_data->baudol_panel->height = app_data->root->height - 32;

        int inner_w = panel_width - 8;
        int inner_h = app_data->baudol_panel->height - 12;
        int top_h = inner_h / 2;

        if (app_data->var_explorer) {
            app_data->var_explorer->x = 4;
            app_data->var_explorer->y = 4;
            app_data->var_explorer->width = inner_w;
            app_data->var_explorer->height = top_h;
        }
        if (app_data->log) {
            app_data->log->x = 4;
            app_data->log->y = 8 + top_h;
            app_data->log->width = inner_w;
            app_data->log->height = inner_h - top_h;
        }
    }
}

static void nov_set_baudol(NovellaData* data, Window* win, BOOL enabled) {
    int extra = BAUDOL_W + 4;
    int screen_w = (int)vbe_get_width();
    if (!data->baudol_mode) data->base_window_width = win->width;
    else if (data->layout_width != win->width) data->base_window_width = win->width - extra;
    data->baudol_mode = enabled;
    win->min_width = 328 + (enabled ? extra : 0);
    if (win->min_width > screen_w) win->min_width = screen_w;
    int width = data->base_window_width + (enabled ? extra : 0);
    if (width > screen_w) width = screen_w;
    if (width < win->min_width) width = win->min_width;
    win->width = width;
    if (win->x + width > screen_w) win->x = screen_w - width;
    if (win->x < 0) win->x = 0;
    win->frame_cache_dirty = TRUE;
    update_layout(data);
    is_bg_dirty(TRUE);
}

static void unleash_the_dawgs(Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    NovellaData* app_data = (NovellaData*)p->data;

    int filename_len = strlen(app_data->current_filename);
    if (filename_len >= 5 &&
        strcmp(app_data->current_filename + filename_len - 5, ".jdon") == 0) {
        app_data->run_output_len = 0;
        app_data->run_output[0] = '\0';
        append_output_log(app_data, "[BAUx2] u can't run a JDON config file! silly Ruffian!\n");
        is_dirty(TRUE);
        return;
    }

    nov_release_dbg(app_data, TRUE);
    app_data->run_output_len = 0;
    app_data->run_output[0] = '\0';

    char* source = strdup(app_data->text_buf);
    if (!source) {
        append_output_log(app_data, "[BAUx2] Unable to allocate script source.\n");
        is_dirty(TRUE);
        return;
    }

    int count = 0;
    Stmt **statements = parse(source, &count);
    if (statements == NULL) {
        kfree(source);
        append_output_log(app_data, "[BAUx2] there was an error parsing.\n");
        is_dirty(TRUE);
        return;
    }

    Process* BAUx2_proc = create_process("BAUx2 DAEMON DOGS!!");
    if (!BAUx2_proc) {
        append_output_log(app_data, "[BAUx2] there was an error creating the script process.\n");
        for (int i = 0; i < count; i++) {
            free_stmt(statements[i]);
        }
        kfree(statements);
        kfree(source);
        is_dirty(TRUE);
        return;
    }

    if (!baux2_init_process_data(BAUx2_proc)) {
        append_output_log(app_data, "[BAUx2] Out of memory for script execution.\n");
        for (int i = 0; i < count; i++) {
            free_stmt(statements[i]);
        }
        kfree(statements);
        kfree(source);
        cleanup_process(BAUx2_proc->pid);
        is_dirty(TRUE);
        return;
    }
    strncpy(((BAUx2_d*)BAUx2_proc->data)->asset_root, app_data->asset_root, sizeof(((BAUx2_d*)BAUx2_proc->data)->asset_root) - 1);
    app_data->debug_script_pid = BAUx2_proc->pid;

    BAUx2_print_t old_handler = BAUx2_print;
    int old_pid = g_baux2_curr_pid;
    g_baux2_curr_pid = BAUx2_proc->pid;
    g_nov_active_dbg = app_data;
    BAUx2_print = nov_baux2_print;

    Env* globals = interpret(statements, count);

    g_baux2_curr_pid = old_pid;
    BAUx2_print = old_handler;
    g_nov_active_dbg = NULL;

    app_data->debug_env = globals;
    app_data->debug_statements = statements;
    app_data->debug_stmt_count = count;
    app_data->debug_source = source;

    if (((BAUx2_d*)BAUx2_proc->data)->fatal_error &&
        BAUx2_proc->window_exists && BAUx2_proc->window) {
        kprint("[Novella] fatal script close request: PID=%d window=%d\n", BAUx2_proc->pid, BAUx2_proc->window->id);
        request_close_win(BAUx2_proc->window->id);
    }

    if (!BAUx2_proc->window_exists) {
        BAUx2_cleanup_proc(BAUx2_proc);
        cleanup_process(BAUx2_proc->pid);
        app_data->debug_script_pid = -1;
    }

    is_dirty(TRUE);
}

static void save(Window* win) {
    Process* p = get_process(win->pid);
    NovellaData* app_data = (NovellaData*)p->data;
    PON_TextField_d* input_data = (PON_TextField_d*)app_data->dialog_input->data;
    
    if (!input_data->buffer || input_data->buffer[0] == '\0') return;

    char clean_name[NOV_PATH_LEN];
    sanfl(clean_name, input_data->buffer);

    char path[NOV_PATH_LEN + 2] = "/";
    strcat(path, clean_name);
    
    int result = fat_write_file(path, app_data->text_buf, p->curr_buf_len);
    if (result != 0) {
        fat_create_file(path);
        fat_write_file(path, app_data->text_buf, p->curr_buf_len);
    }
    
    strcpy(app_data->current_filename, clean_name);
    app_data->file_modified = FALSE;
    status_update(app_data);
    
    app_data->dialog->visible = FALSE;
    win->on_key_press = nov_key_press;
    is_dirty(TRUE);
}

static void load(Window* win) {
    Process* p = get_process(win->pid);
    NovellaData* app_data = (NovellaData*)p->data;
    PON_TextField_d* input_data = (PON_TextField_d*)app_data->dialog_input->data;
    
    if (!input_data->buffer || input_data->buffer[0] == '\0') return;

    char clean_name[NOV_PATH_LEN];
    sanfl(clean_name, input_data->buffer);

    char path[NOV_PATH_LEN + 2] = "/";
    strcat(path, clean_name);
    
    char* content = fat_read_file(path);
    if (content) {
        int content_len = strlen(content);
        int copy_len = content_len;
        if (copy_len >= NOV_LIMIT) {
            copy_len = NOV_LIMIT - 1;
            notif_handler("Novella", "File is too large; text was truncated.");
        }
        memcpy(app_data->text_buf, content, copy_len);
        app_data->text_buf[copy_len] = '\0';
        p->curr_buf_len = copy_len;
        p->cursor_pos = p->curr_buf_len;
        strcpy(app_data->current_filename, clean_name);
        nov_set_asset_root(app_data, path);
        app_data->file_modified = FALSE;
        status_update(app_data);
        kfree(content);
    }
    
    app_data->dialog->visible = FALSE;
    win->on_key_press = nov_key_press;
    is_dirty(TRUE);
}


static void on_dlg_act(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    Window* win = get_active_win();
    NovellaData* app_data = (NovellaData*)get_process(win->pid)->data;
    if (app_data->dialog_mode == DIALOG_MODE_SAVE) save(win);
    else if (app_data->dialog_mode == DIALOG_MODE_LOAD) load(win);
}

static void on_dlg_cancel(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    Window* win = get_active_win();
    NovellaData* app_data = (NovellaData*)get_process(win->pid)->data;
    app_data->dialog->visible = FALSE;
    win->on_key_press = nov_key_press;
    is_dirty(TRUE);
}

#define DL_BG RGB(18, 12, 24)
#define DL_BORDER RGB(58, 46, 72)
#define DL_ACCENT RGB(115, 95, 145)
#define DL_TEXT RGB(238, 235, 245)

static void nov_dlg(PON_Comp* comp, int ax, int ay) {
    PON_Dialog_d* data = (PON_Dialog_d*)comp->data;

    int dx = ax + 16;
    int dy = ay;

    int dw = comp->width - 32;
    int dh = comp->height;

    rect(dx + 4, dy + 4, dw, dh, RGB(0, 0, 0));
    rect(dx, dy, dw, dh, DL_BG);

    rect(dx, dy, dw, 1, DL_BORDER);
    rect(dx, dy + dh - 1, dw, 1, DL_BORDER);
    rect(dx, dy, 1, dh, DL_BORDER);
    rect(dx + dw - 1, dy, 1, dh, DL_BORDER);

    rect(dx + 1, dy + 1, dw - 2, 35, DL_BORDER);
    rect(dx + 1, dy + 1, 4, 35, DL_ACCENT);

    if (data->title) text(data->title, dx + 15, dy + 12, DL_TEXT, FONT_KALNIA, TRUE);
}

static void nov_handle_keydlg(Window* win, unsigned int key) {
    Process* p = get_process(win->pid);
    NovellaData* app_data = (NovellaData*)p->data;
    
    if (key == '\n') on_dlg_act(NULL, 0, 0);
    else if (key == 27) on_dlg_cancel(NULL, 0, 0);
    else handle_key(app_data->dialog, key);
    
    is_dirty(TRUE);
}

typedef struct {
    const char* word;
    uint32 col;
} KeyCol;

static const KeyCol baux2_keywords[] = {
    { "FUWA", RGB(1, 77, 112) },
    { "MOCO", RGB(145, 0, 121) },
    { "PERO", RGB(47, 4, 64) },
    { "PONDE", RGB(1, 77, 112) },
    { "RING", RGB(145, 0, 121) },

    { "BAU", RGB(28, 10, 74) },
    { "OFFCOLLAB", RGB(35, 32, 38) },

    { "RUFF", RGB(65, 103, 181) },
    { "BAUBAU", RGB(72, 36, 181) },
    { "RUFFIAN", RGB(72, 36, 122) },

    { "FLUFFY", RGB(1, 77, 112) },
    { "FUZZY", RGB(145, 0, 121) },

    { "CHIHUAHUA", RGB(97, 2, 7) },

    { "PON", RGB(51, 3, 87) },
    { "PON.rgb", RGB(51, 3, 87) },
    { "PON.rect", RGB(51, 3, 87) },
    { "PON.circle", RGB(51, 3, 87) },
    { "PON.button", RGB(51, 3, 87) },
    { "PON.text", RGB(51, 3, 87) },
    { "PON.window", RGB(51, 3, 87) },
    { "PON.field", RGB(51, 3, 87) },
    { NULL, 0 }
};

static uint32 get_keyword_col(const char* word) {
    for (int i = 0; baux2_keywords[i].word != NULL; i++) {
        if (strcmp(word, baux2_keywords[i].word) == 0) return baux2_keywords[i].col;
    }
    return 0;
}

static BOOL is_chat_start(const char* text) {
    return (text[0] == '/' && text[1] == '/') || (text[0] == '~' && text[1] == '~');
}

static int sum_lines(const char* buf, int max_line_px, int normal_w, int bold_w, int cursor_pos, int* cursor_line) {
    if (cursor_line) *cursor_line = 0;
    if (!buf || !*buf) return 1;
    int lines = 1;
    int px = 0;
    int buffer_index = 0;
    const char* p = buf;
    BOOL in_chat = FALSE;
    BOOL in_string = FALSE;

    while (*p) {
        if (*p == '\n') {
            if (cursor_line && cursor_pos == buffer_index)
                *cursor_line = lines - 1;
            lines++;
            px = 0;
            in_chat = FALSE;
            in_string = FALSE;
            p++;
            buffer_index++;
            if (cursor_line && cursor_pos == buffer_index)
                *cursor_line = lines - 1;
            continue;
        }

        int advance_px, advance_chars;
        if (!in_chat && !in_string && is_chat_start(p))
            in_chat = TRUE;

        if (in_chat || in_string || *p == '"') {
            advance_px = normal_w;
            advance_chars = 1;
            if (!in_chat && *p == '"') in_string = !in_string;
        } else {
            char word_buf[64];
            int i = 0;
            while (i < 63 && p[i] && p[i] != ' ' && p[i] != '\n' && p[i] != '\t'
                   && p[i] != '(' && p[i] != ')' && p[i] != ';') {
                word_buf[i] = p[i]; i++;
            }
            word_buf[i] = '\0';

            uint32 kw_color = get_keyword_col(word_buf);
            if (i > 0 && kw_color != 0) {
                advance_px = i * bold_w;
                advance_chars = i;
            } else {
                advance_px = normal_w;
                advance_chars = 1;
            }
        }

        if (px + advance_px > max_line_px) {
            lines++;
            px = 0;
        }
        if (cursor_line && cursor_pos >= buffer_index &&
            cursor_pos <= buffer_index + advance_chars)
            *cursor_line = lines - 1;
        px += advance_px;
        p += advance_chars;
        buffer_index += advance_chars;
    }
    if (cursor_line && cursor_pos >= buffer_index)
        *cursor_line = lines - 1;
    return lines;
}

static void draw_pad(PON_Comp* comp, int ax, int ay) {
    Process* p = get_process((int)comp->appdata);
    if (!p) return;
    NovellaData* app_data = (NovellaData*)p->data;

    int content_width = comp->width;
    int content_height = comp->height;
    const FontInfo* font_info = get_font_info(FONT);
    if (!font_info) return;

    int font_width = font_info->width;
    int font_height = font_info->height;
    int bold_width = font_width + 2;

    int max_line_px = content_width - 5 - SCROLL_LEE;
    int max_draw_x = ax + 5 + max_line_px;

    int max_visible_lines = content_height / font_height;
    if (max_visible_lines < 1) max_visible_lines = 1;
    int cursor_line = 0;
    int total_lines = sum_lines(app_data->text_buf, max_line_px, font_width, bold_width, p->cursor_pos, &cursor_line);

    int max_scroll_offset = total_lines - max_visible_lines;
    if (max_scroll_offset < 0) max_scroll_offset = 0;
    if (p->scroll_ofs > max_scroll_offset) p->scroll_ofs = max_scroll_offset;
    if (p->scroll_ofs < 0) p->scroll_ofs = 0;

    char* render_ptr = app_data->text_buf;
    int current_line = 0;
    BOOL in_chat = FALSE;
    BOOL in_string = FALSE;
    while (*render_ptr && current_line < p->scroll_ofs) {
        int px = 0;
        while (*render_ptr && *render_ptr != '\n') {
            int advance_px, advance_chars;
            if (!in_chat && !in_string && is_chat_start(render_ptr))
                in_chat = TRUE;

            if (in_chat || in_string || *render_ptr == '"') {
                advance_px = font_width;
                advance_chars = 1;
                if (!in_chat && *render_ptr == '"') in_string = !in_string;
            } else {
                char word_buf[64];
                int i = 0;
                while (i < 63 && render_ptr[i] && render_ptr[i] != ' ' && render_ptr[i] != '\n'
                       && render_ptr[i] != '\t' && render_ptr[i] != '(' && render_ptr[i] != ')'
                       && render_ptr[i] != ';') {
                    word_buf[i] = render_ptr[i]; i++;
                }
                word_buf[i] = '\0';

                uint32 kw_color = get_keyword_col(word_buf);
                if (i > 0 && kw_color != 0) {
                    advance_px = i * bold_width;
                    advance_chars = i;
                } else {
                    advance_px = font_width;
                    advance_chars = 1;
                }
            }

            if (px + advance_px > max_line_px) break;
            px += advance_px;
            render_ptr += advance_chars;
        }
        if (*render_ptr == '\n') {
            render_ptr++;
            in_chat = FALSE;
            in_string = FALSE;
        }
        current_line++;
    }

    int draw_y = ay;
    int buffer_index = render_ptr - app_data->text_buf;
    BOOL buffer_ended = FALSE;

    do {
        int draw_x = ax + 5;
        uint32 paper = ((current_line % 2) == 0) ? RGB(167, 155, 186) : RGB(210,201,212);
        rect(ax, draw_y, content_width, font_height, paper);

        int cursor_draw_x = -1;
        if (buffer_index == p->cursor_pos) cursor_draw_x = draw_x;

        while (*render_ptr && *render_ptr != '\n' &&
               draw_x + font_width <= max_draw_x) {
            if (!in_chat && !in_string && is_chat_start(render_ptr))
                in_chat = TRUE;

            if (in_chat || in_string || *render_ptr == '"') {
                if (buffer_index == p->cursor_pos)
                    cursor_draw_x = draw_x;
                char ch[2] = {*render_ptr, 0};
                text(ch, draw_x, draw_y,
                     in_chat ? CHAT_COL : INK_COL, FONT, FALSE);
                draw_x += font_width;
                render_ptr++;
                buffer_index++;
                if (!in_chat && ch[0] == '"') in_string = !in_string;
                continue;
            }

            char word_buf[64];
            int i = 0;
            while (i < 63 && render_ptr[i] != ' ' && render_ptr[i] != '\n'
                   && render_ptr[i] != '\t' && render_ptr[i] != '(' && render_ptr[i] != ')'
                   && render_ptr[i] != ';' && render_ptr[i] != '\0') {
                word_buf[i] = render_ptr[i]; i++;
            }
            word_buf[i] = '\0';

            uint32 kw_color = get_keyword_col(word_buf);

            // wrap ts
            if (i > 0 && kw_color != 0) {
                int kw_px = i * bold_width;
                if (draw_x + kw_px > max_draw_x) break;

                for (int k = 0; k <= i; k++) {
                    if (buffer_index + k == p->cursor_pos) {
                        cursor_draw_x = draw_x + k * bold_width;
                        break;
                    }
                }
                text(word_buf, draw_x, draw_y, kw_color, FONT, TRUE);
                draw_x += kw_px;
                render_ptr += i;
                buffer_index += i;
            } else {
                if (buffer_index == p->cursor_pos)
                    cursor_draw_x = draw_x;
                char ch[2] = {*render_ptr, 0};
                text(ch, draw_x, draw_y, INK_COL, FONT, FALSE);
                draw_x += font_width;
                render_ptr++;
                buffer_index++;
            }
        }

        if (buffer_index == p->cursor_pos) {
            cursor_draw_x = draw_x;
        }

        if (cursor_draw_x >= 0) rect(cursor_draw_x, draw_y, 2, font_height, RGB(145, 55, 0));

        if (*render_ptr == '\n') {
            render_ptr++;
            buffer_index++;
            in_chat = FALSE;
            in_string = FALSE;
        } else if (*render_ptr == '\0') {
            buffer_ended = TRUE;
        }
        draw_y += font_height;
        current_line++;
    } while (!buffer_ended && current_line < p->scroll_ofs + max_visible_lines);

    while (current_line < p->scroll_ofs + max_visible_lines) {
        uint32 paper = ((current_line % 2) == 0) ? RGB(167, 155, 186) : RGB(210,201,212);
        rect(ax, draw_y, content_width, font_height, paper);
        draw_y += font_height;
        current_line++;
    }

    int partial_row_height = content_height - max_visible_lines * font_height;
    if (partial_row_height > 0) {
        uint32 paper = ((current_line % 2) == 0) ? RGB(167, 155, 186) : RGB(210,201,212);
        rect(ax, draw_y, content_width, partial_row_height, paper);
    }

    app_data->bar_w = app_data->thumb_width = 0;
    if (total_lines > max_visible_lines) {
        app_data->bar_x = content_width - 16;
        app_data->bar_y = 4;
        app_data->bar_w = 12;
        app_data->bar_h = content_height - 12;

        int thumb_h = (app_data->bar_h * max_visible_lines) / total_lines;
        if (thumb_h < 20) thumb_h = 20;
        app_data->thumb_height = thumb_h;
        app_data->thumb_width = app_data->bar_w;
        app_data->thumb_x = app_data->bar_x;

        if (max_scroll_offset > 0)
            app_data->thumb_y = app_data->bar_y + (p->scroll_ofs * (app_data->bar_h - app_data->thumb_height)) / max_scroll_offset;
        else
            app_data->thumb_y = app_data->bar_y;

        rect(ax + app_data->bar_x, ay + app_data->bar_y, app_data->bar_w, app_data->bar_h, RGB(40, 40, 45));
        uint32 thumb_col = app_data->is_hovered ? RGB(140, 130, 150) : RGB(100, 90, 110);
        rect(ax + app_data->thumb_x + 2, ay + app_data->thumb_y + 2, app_data->thumb_width - 4, app_data->thumb_height - 4, thumb_col);

        int marker_range = app_data->bar_h - 5;
        if (marker_range < 0) marker_range = 0;
        int marker_y = app_data->bar_y + 2;
        if (total_lines > 1) marker_y += (cursor_line * marker_range) / (total_lines - 1);
        rect(ax + app_data->bar_x + 2, ay + marker_y, 8, 2, RGB(205, 125, 220));
    }
}

static void render_Novella(Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    NovellaData* app_data = (NovellaData*)p->data;
    if (!app_data->root) return;

    if (app_data->layout_width != win->width || app_data->layout_height != win->height) {
        if (app_data->layout_width != win->width)
            app_data->base_window_width = win->width - (app_data->baudol_mode ? BAUDOL_W + 4 : 0);
        update_layout(app_data);
    }
    int content_x = win->x + WIN_BORDER;
    int content_y = win->y + TITLEBAR_H + WIN_BORDER;
    
    PON_render(app_data->root, content_x, content_y);
}

static void on_rq_save(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    Window* win = get_active_win();
    NovellaData* app_data = (NovellaData*)get_process(win->pid)->data;
    app_data->dialog_mode = DIALOG_MODE_SAVE;
    PON_Dialog_d* dlg_data = (PON_Dialog_d*)app_data->dialog->data;
    if (dlg_data->title) kfree(dlg_data->title);
    dlg_data->title = strdup("SAVE THIS FILE");
    PON_TextField_d* input_data = (PON_TextField_d*)app_data->dialog_input->data;
    if (input_data && input_data->buffer) {
        strncpy(input_data->buffer, app_data->current_filename, NOV_PATH_LEN - 5);
        input_data->buffer[NOV_PATH_LEN - 5] = '\0';
        input_data->cursor_pos = strlen(input_data->buffer);
    }
    app_data->dialog->visible = TRUE;
    app_data->dialog_input->focused = TRUE;
    win->on_key_press = nov_handle_keydlg;
    is_dirty(TRUE);
}

static void on_rq_run(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = get_active_win();
    if (win) unleash_the_dawgs(win);
}

static void qsave(Window* win) {
    Process* p = get_process(win->pid);
    NovellaData* app_data = (NovellaData*)p->data;
    
    if (app_data->current_filename[0] == '\0') {
        on_rq_save(NULL, 0, 0);
        return;
    }

    char path[NOV_PATH_LEN + 2] = "/";
    strcat(path, app_data->current_filename);
    
    fat_write_file(path, app_data->text_buf, p->curr_buf_len);
    app_data->file_modified = FALSE;
    status_update(app_data);
    is_dirty(TRUE);
}

static void on_rq_load(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    Window* win = get_active_win();
    NovellaData* app_data = (NovellaData*)get_process(win->pid)->data;
    app_data->dialog_mode = DIALOG_MODE_LOAD;
    PON_Dialog_d* dlg_data = (PON_Dialog_d*)app_data->dialog->data;
    if (dlg_data->title) kfree(dlg_data->title);
    dlg_data->title = strdup("OPEN A FILE");
    app_data->dialog->visible = TRUE;
    app_data->dialog_input->focused = TRUE;
    win->on_key_press = nov_handle_keydlg;
    is_dirty(TRUE);
}

typedef enum {
    NOV_SCROLLBAR_NONE,
    NOV_SCROLLBAR_VAREXP,
    NOV_SCROLLBAR_LOG,
    NOV_SCROLLBAR_NOTE
} NovScroll;

static NovScroll nov_scroll_at(NovellaData* app_data, int x, int y) {
    if (app_data->baudol_panel && app_data->baudol_panel->visible && app_data->var_explorer) {
        int thumb_x = app_data->baudol_panel->x + app_data->var_explorer->x + app_data->exp_thumb_x;
        int thumb_y = app_data->baudol_panel->y + app_data->var_explorer->y + app_data->exp_thumb_y;
        if (x >= thumb_x && x < thumb_x + app_data->exp_thumb_w &&
            y >= thumb_y && y < thumb_y + app_data->exp_thumb_h)
            return NOV_SCROLLBAR_VAREXP;
    }

    if (app_data->baudol_panel && app_data->baudol_panel->visible && app_data->log) {
        int thumb_x = app_data->baudol_panel->x + app_data->log->x + app_data->log_thumb_x;
        int thumb_y = app_data->baudol_panel->y + app_data->log->y + app_data->log_thumb_y;
        if (x >= thumb_x && x < thumb_x + app_data->log_thumb_width &&
            y >= thumb_y && y < thumb_y + app_data->log_thumb_height)
            return NOV_SCROLLBAR_LOG;
    }

    int note_x = app_data->notepad ? app_data->notepad->x : 0;
    int note_y = app_data->notepad ? app_data->notepad->y : 0;
    if (x >= note_x + app_data->bar_x && x < note_x + app_data->bar_x + app_data->bar_w &&
        y >= note_y + app_data->thumb_y && y < note_y + app_data->thumb_y + app_data->thumb_height)
        return NOV_SCROLLBAR_NOTE;

    return NOV_SCROLLBAR_NONE;
}

static BOOL nov_m_interact(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return FALSE;
    return nov_scroll_at((NovellaData*)p->data, x, y) != NOV_SCROLLBAR_NONE;
}

static void nov_m_down(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    NovellaData* app_data = (NovellaData*)p->data;
    NovScroll scrollbar = nov_scroll_at(app_data, x, y);

    if (scrollbar == NOV_SCROLLBAR_VAREXP) {
        app_data->is_varexp_dragging = TRUE;
        app_data->exp_drag_start_y = y;
        app_data->exp_drag_start_ofs = app_data->exp_scroll_ofs;
        is_dirty(TRUE);
        return;
    }

    if (scrollbar == NOV_SCROLLBAR_LOG) {
        app_data->is_log_dragging = TRUE;
        app_data->log_drag_start_y = y;
        app_data->log_drag_start_ofs = app_data->log_scroll_ofs;
        is_dirty(TRUE);
        return;
    }

    if (scrollbar == NOV_SCROLLBAR_NOTE) {
        app_data->is_dragging = TRUE;
        app_data->drag_start_y = y;
        app_data->drag_start_y_ofs = p->scroll_ofs;
        is_dirty(TRUE);
        return;
    }

    if (handle_mouse(app_data->root, win->x + WIN_BORDER, win->y + TITLEBAR_H + WIN_BORDER,
                     win->x + WIN_BORDER + x, win->y + TITLEBAR_H + WIN_BORDER + y,
                     PON_MOUSE_DOWN)) {
        is_dirty(TRUE);
    }
}

static void nov_m_up(Window* win, int x, int y) {
    NovellaData* app_data = (NovellaData*)get_process(win->pid)->data;
    app_data->is_dragging = FALSE;
    app_data->is_log_dragging = FALSE;
    app_data->is_varexp_dragging = FALSE;

    if (handle_mouse(app_data->root, win->x + WIN_BORDER, win->y + TITLEBAR_H + WIN_BORDER,
                     win->x + WIN_BORDER + x, win->y + TITLEBAR_H + WIN_BORDER + y,
                     PON_MOUSE_UP)) {
        is_dirty(TRUE);
    }
}

static void nov_m_move(Window* win, int x, int y) {
    Process* p = get_process(win->pid);
    NovellaData* app_data = (NovellaData*)p->data;

    BOOL was_hovered = app_data->is_hovered;
    int nb_abs_x = app_data->notepad ? app_data->notepad->x : 0;
    int nb_abs_y = app_data->notepad ? app_data->notepad->y : 0;
    app_data->is_hovered = (x >= nb_abs_x + app_data->bar_x && x < nb_abs_x + app_data->bar_x + app_data->bar_w &&
                            y >= nb_abs_y + app_data->thumb_y && y < nb_abs_y + app_data->thumb_y + app_data->thumb_height);
    if (was_hovered != app_data->is_hovered) is_dirty(TRUE);

    if (app_data->is_dragging) {
        int dy = y - app_data->drag_start_y;
        int travel = app_data->bar_h - app_data->thumb_height;

        const FontInfo* font_info = get_font_info(FONT);
        if (!font_info) return;
        int font_width = font_info->width;
        int font_height = font_info->height;
        int bold_width = font_width + 2;
        int max_line_px = app_data->notepad->width - 5 - SCROLL_LEE;
        int max_visible_lines = app_data->notepad->height / font_height;
        int total_lines = sum_lines(app_data->text_buf, max_line_px, font_width, bold_width, -1, NULL);

        int max_scroll = total_lines - max_visible_lines;
        if (max_scroll < 0) max_scroll = 0;

        if (travel > 0) {
            int offset_delta = (dy * max_scroll) / travel;
            p->scroll_ofs = app_data->drag_start_y_ofs + offset_delta;
            if (p->scroll_ofs < 0) p->scroll_ofs = 0;
            if (p->scroll_ofs > max_scroll) p->scroll_ofs = max_scroll;
        }
        p->is_scrolled = (p->scroll_ofs < max_scroll);
        is_dirty(TRUE);
    }

    if (app_data->is_varexp_dragging) {
        int travel = app_data->exp_bar_h - app_data->exp_thumb_h;
        if (travel > 0) {
            int dy = y - app_data->exp_drag_start_y;
            app_data->exp_scroll_ofs = app_data->exp_drag_start_ofs +
                (dy * app_data->varexp_max_scroll) / travel;
            if (app_data->exp_scroll_ofs < 0) app_data->exp_scroll_ofs = 0;
            if (app_data->exp_scroll_ofs > app_data->varexp_max_scroll)
                app_data->exp_scroll_ofs = app_data->varexp_max_scroll;
        }
        is_dirty(TRUE);
    }

    if (app_data->is_log_dragging) {
        int dy = y - app_data->log_drag_start_y;
        int travel = app_data->log_bar_height - app_data->log_thumb_height;

        const FontInfo* font_info = get_font_info(FONT);
        if (!font_info) return;
        int line_height = font_info->height;
        int max_visible_lines = (app_data->log->height - 24) / line_height;
        if (max_visible_lines < 1) max_visible_lines = 1;

        int total_lines = 0;
        const char* tmp = app_data->run_output;
        if (*tmp) total_lines = 1;
        while (*tmp) {
            if (*tmp == '\n') total_lines++;
            tmp++;
        }

        int max_scroll = total_lines - max_visible_lines;
        if (max_scroll < 0) max_scroll = 0;

        if (travel > 0) {
            int offset_delta = (dy * max_scroll) / travel;
            app_data->log_scroll_ofs = app_data->log_drag_start_ofs + offset_delta;
            if (app_data->log_scroll_ofs < 0) app_data->log_scroll_ofs = 0;
            if (app_data->log_scroll_ofs > max_scroll) app_data->log_scroll_ofs = max_scroll;
        }
        app_data->log_user_scrolled = (app_data->log_scroll_ofs < max_scroll);
        is_dirty(TRUE);
    }

    if (app_data->baudol_panel && app_data->baudol_panel->visible && app_data->var_explorer) {
        int table_x = app_data->baudol_panel->x + app_data->var_explorer->x;
        int table_y = app_data->baudol_panel->y + app_data->var_explorer->y;
        BOOL over_table = (x >= table_x && x < table_x + app_data->var_explorer->width &&
                           y >= table_y && y < table_y + app_data->var_explorer->height);
        if (over_table != app_data->is_varexp_hovered) {
            app_data->is_varexp_hovered = over_table;
            is_dirty(TRUE);
        }
    } else if (app_data->is_varexp_hovered) {
        app_data->is_varexp_hovered = FALSE;
        is_dirty(TRUE);
    }

    if (app_data->baudol_panel && app_data->baudol_panel->visible && app_data->log) {
        int log_x0 = app_data->baudol_panel->x + app_data->log->x;
        int log_y0 = app_data->baudol_panel->y + app_data->log->y;
        int log_x1 = log_x0 + app_data->log->width;
        int log_y1 = log_y0 + app_data->log->height;
        BOOL over_log = (x >= log_x0 && x < log_x1 && y >= log_y0 && y < log_y1);
        if (over_log != app_data->is_log_hovered) {
            app_data->is_log_hovered = over_log;
            is_dirty(TRUE);
        }
    } else if (app_data->is_log_hovered) {
        app_data->is_log_hovered = FALSE;
        is_dirty(TRUE);
    }

    if (handle_mouse(app_data->root, win->x + WIN_BORDER,
                     win->y + TITLEBAR_H + WIN_BORDER,
                     win->x + WIN_BORDER + x,
                     win->y + TITLEBAR_H + WIN_BORDER + y,
                     PON_MOUSE_MOVE)) {
        is_dirty(TRUE);
    }
}

static void nov_key_press(Window* win, unsigned int c) {
    if (get_active_win() != win) return;

    Process* p = get_process(win->pid);
    NovellaData* app_data = (NovellaData*)p->data;
    char* text_buf = app_data->text_buf;
    int* text_len = &p->curr_buf_len;

    if (c == 19) { qsave(win); return; } //s
    if (c == 15) { on_rq_load(NULL, 0, 0); return; } //o
    if (c == 2) {
        nov_set_baudol(app_data, win, !app_data->baudol_mode);
        if (win->title) kfree(win->title);
        const char* new_title = app_data->baudol_mode ? "baudol!" : "Novella";
        win->title = (char*)kmalloc(strlen(new_title) + 1);
        if (win->title) strcpy(win->title, new_title);
        is_dirty(TRUE);
        return;
    } // b
    if (c == 18) { unleash_the_dawgs(win); return; } //R
    p->is_scrolled = FALSE;

    const FontInfo* font_info = get_font_info(FONT);
    int max_chars_per_line = app_data->notepad->width / font_info->width;

    if (c == KEY_LEFT && p->cursor_pos > 0) {
        p->cursor_pos--;
    }
    else if (c == KEY_RIGHT && p->cursor_pos < *text_len) {
        p->cursor_pos++;
    }
    else if (c == KEY_HOME) {
        p->cursor_pos = 0;
        p->scroll_ofs = 0;
    }
    else if (c == KEY_END) {
        p->cursor_pos = *text_len;
        int max_line_px = app_data->notepad->width - 5 - SCROLL_LEE;
        int max_visible_lines = app_data->notepad->height / font_info->height;
        if (max_visible_lines < 1) max_visible_lines = 1;
        int total_lines = sum_lines(text_buf, max_line_px, font_info->width, font_info->width + 2, -1, NULL);
        p->scroll_ofs = total_lines - max_visible_lines;
        if (p->scroll_ofs < 0) p->scroll_ofs = 0;
    }
    else if (c == KEY_UP || c == KEY_DOWN) {
        int* line_starts = app_data->line_starts; 
        int line_count = 0;
        int current_pos = 0;
        int current_line_idx = -1;

        while (current_pos <= *text_len && line_count < MAX_VISIBLE_LINES) {
            line_starts[line_count] = current_pos;
            if (p->cursor_pos >= current_pos) current_line_idx = line_count;

            int chars = 0;
            while (current_pos < *text_len && text_buf[current_pos] != '\n' && chars < max_chars_per_line) {
                current_pos++;
                chars++;
            }
            
            if (p->cursor_pos == current_pos && current_line_idx == -1) current_line_idx = line_count;

            line_count++;
            if (current_pos < *text_len && text_buf[current_pos] == '\n') current_pos++;
            else if (current_pos == *text_len) break;
        }

        if (current_line_idx != -1) {
            int col = p->cursor_pos - line_starts[current_line_idx];
            if (c == KEY_UP && current_line_idx > 0) {
                int prev_start = line_starts[current_line_idx - 1];
                int prev_end = line_starts[current_line_idx];
                if (text_buf[prev_end-1] == '\n') prev_end--;
                int prev_len = prev_end - prev_start;
                p->cursor_pos = prev_start + (col < prev_len ? col : prev_len);
            }
            else if (c == KEY_DOWN && current_line_idx < line_count - 1) {
                int next_start = line_starts[current_line_idx + 1];
                int next_end = (current_line_idx + 2 < line_count) ? line_starts[current_line_idx + 2] : *text_len;
                if (next_end > next_start && text_buf[next_end-1] == '\n') next_end--;
                int next_len = next_end - next_start;
                p->cursor_pos = next_start + (col < next_len ? col : next_len);
            }
        }
    }
    else if (c == '\b' && p->cursor_pos > 0) {
        for (int i = p->cursor_pos - 1; i < *text_len; i++) text_buf[i] = text_buf[i + 1];
        (*text_len)--; p->cursor_pos--; text_buf[*text_len] = '\0';
        app_data->file_modified = TRUE;
        status_update(app_data);
    }
    else if ((c == '\n' || (c >= 32 && c < 127)) && *text_len < NOV_LIMIT - 1) {
        BOOL should_indent = FALSE;
        if (c == '\n' && p->cursor_pos > 0) {
            char prev = text_buf[p->cursor_pos - 1];
            if (prev == '{') {
                should_indent = TRUE;
            } else {
                //check PONDE or RING
                int line_start = p->cursor_pos - 1;
                while (line_start > 0 && text_buf[line_start-1] != '\n') line_start--;
                
                if (p->cursor_pos - line_start >= 5 && strncmp(&text_buf[line_start], "PONDE", 5) == 0) should_indent = TRUE;
                else if (p->cursor_pos - line_start >= 4 && strncmp(&text_buf[line_start], "RING", 4) == 0) should_indent = TRUE;
            }
        }

        for (int i = *text_len; i >= p->cursor_pos; i--) text_buf[i + 1] = text_buf[i];
        text_buf[p->cursor_pos] = c; (*text_len)++; p->cursor_pos++; text_buf[*text_len] = '\0';

        if (should_indent && *text_len + 2 < NOV_LIMIT - 1) {
            for (int j = 0; j < 2; j++) {
                for (int i = *text_len; i >= p->cursor_pos; i--) text_buf[i + 1] = text_buf[i];
                text_buf[p->cursor_pos] = ' '; (*text_len)++; p->cursor_pos++;
            }
            text_buf[*text_len] = '\0';
        }

        app_data->file_modified = TRUE;
        status_update(app_data);
    }
    is_dirty(TRUE);
}

static BOOL varexp_entry_visible(const EnvEntry* entry, BOOL* pon_shown) {
    if (entry->ghost) return FALSE;
    if (entry->value.type == VAL_NATIVE_FN && strcmp(entry->name, "BAUBAU") == 0) {
        const char* info = nativefn_informat(entry->value.native);
        if (info && strncmp(info, "BAUBAU(", 7) == 0) return FALSE;
    }
    if (entry->is_pon_api && entry->value.type == VAL_NATIVE_FN) {
        if (*pon_shown) return FALSE;
        *pon_shown = TRUE;
    }
    return TRUE;
}

static int len_varexp_rows(Env* env) {
    int count = 0;
    BOOL pon_shown = FALSE;
    for (; env; env = env->enclosing) {
        for (int i = 0; i < env->count; i++) {
            if (varexp_entry_visible(&env->entries[i], &pon_shown)) count++;
        }
    }
    return count;
}

static void draw_varexp(PON_Comp* comp, int ax, int ay) {
    Process* p = get_process((int)comp->appdata);
    if (!p) return;
    NovellaData* app_data = (NovellaData*)get_process(p->pid)->data;
    if (!app_data) return;

    rect(ax, ay, comp->width, comp->height, RGB(72, 24, 60));
    const FontInfo* font_info = get_font_info(FONT);
    if (!font_info) return;

    int line_height = font_info->height + 2;
    text("var explorer", ax + 6, ay + 4, TEXT_COL_1, FONT, TRUE);

    int row_y = ay + 24;
    int max_rows = (comp->height - 28) / line_height;
    if (max_rows < 1) max_rows = 1;
    int total_rows = len_varexp_rows(app_data->debug_env);
    app_data->varexp_max_scroll = total_rows - max_rows;
    if (app_data->varexp_max_scroll < 0) app_data->varexp_max_scroll = 0;
    if (app_data->exp_scroll_ofs > app_data->varexp_max_scroll)
        app_data->exp_scroll_ofs = app_data->varexp_max_scroll;
    if (app_data->exp_scroll_ofs < 0) app_data->exp_scroll_ofs = 0;
    app_data->exp_thumb_w = 0;

    int row = 0;
    int shown = 0;
    BOOL pon_shown = FALSE;
    Env* env = app_data->debug_env;
    while (env && shown < max_rows) {
        for (int i = 0; i < env->count && shown < max_rows; i++) {
            if (!varexp_entry_visible(&env->entries[i], &pon_shown)) continue;
            if (row++ < app_data->exp_scroll_ofs) continue;
            char value_buf[128] = {0};
            const char* name = env->entries[i].name;
            Value *val = &env->entries[i].value;
            char name_buf[128];
            if (val->type == VAL_FUNCTION) {
                snprintf(name_buf, sizeof(name_buf), "%s()", name);
                name = name_buf;
            }
            if (env->entries[i].is_pon_api && val->type == VAL_NATIVE_FN) {
                name = "PON";
                snprintf(value_buf, sizeof(value_buf), "OFFCOLLAB");
            } else if (val->type == VAL_NUMBER) {
                snprintf(value_buf, sizeof(value_buf), "num:%.3g", val->number);
            } else if (val->type == VAL_BOOL) {
                snprintf(value_buf, sizeof(value_buf), "bool:%s", val->boolean ? "FLUFFY" : "FUZZY");
            } else if (val->type == VAL_STRING) {
                snprintf(value_buf, sizeof(value_buf), "str:%s", val->string ? val->string : "");
            } else if (val->type == VAL_ARRAY) {
                if (val->array) snprintf(value_buf, sizeof(value_buf), "BAUBAU[%d]", val->array->len);
                else snprintf(value_buf, sizeof(value_buf), "BAUBAU[?]");
            } else if (val->type == VAL_NIL) {
                snprintf(value_buf, sizeof(value_buf), "nil");
            } else if (val->type == VAL_NATIVE_FN) {
                const char* info = nativefn_informat(val->native);
                snprintf(value_buf, sizeof(value_buf), "%s", info && strncmp(info, "BAUBAU(", 7) == 0 ? "BAUBAU" : "native fn");
            } else if (val->type == VAL_FUNCTION) {
                snprintf(value_buf, sizeof(value_buf), "RUFFIAN");
            } else {
                snprintf(value_buf, sizeof(value_buf), "<???>");
            }

            for (int j = 0; value_buf[j]; j++) {
                if ((unsigned char)value_buf[j] < 32) value_buf[j] = ' ';
            }
            int value_x = ax + comp->width - 16 - 12 * (font_info->width + 1);
            if (value_x < ax + 6) value_x = ax + 6;
            set_clip(ax + 6, row_y, value_x - ax - 12, line_height);
            text(name, ax + 6, row_y, RGB(100, 192, 235), FONT, FALSE);
            reset_clip();
            set_clip(value_x, row_y, ax + comp->width - 16 - value_x, line_height);
            text(value_buf, value_x, row_y, RGB(100, 192, 235), FONT, FALSE);
            reset_clip();
            row_y += line_height;
            shown++;
        }
        env = env->enclosing;
    }

    if (app_data->varexp_max_scroll > 0) {
        int bar_x = comp->width - 16;
        int bar_y = 24;
        app_data->exp_bar_h = comp->height - bar_y;
        int thumb_h = (app_data->exp_bar_h * max_rows) / total_rows;
        if (thumb_h < 20) thumb_h = 20;
        if (thumb_h > app_data->exp_bar_h) thumb_h = app_data->exp_bar_h;
        app_data->exp_thumb_x = bar_x;
        app_data->exp_thumb_y = bar_y + (app_data->exp_scroll_ofs *
            (app_data->exp_bar_h - thumb_h)) / app_data->varexp_max_scroll;
        app_data->exp_thumb_w = 12;
        app_data->exp_thumb_h = thumb_h;
        rect(ax + bar_x, ay + bar_y, 12, app_data->exp_bar_h, RGB(40, 40, 45));
        uint32 thumb_col = app_data->is_varexp_hovered ? RGB(140, 130, 150) : RGB(100, 90, 110);
        rect(ax + bar_x + 2, ay + app_data->exp_thumb_y + 2, 8, thumb_h - 4, thumb_col);
    }
}

static void draw_log(PON_Comp* comp, int ax, int ay) {
    Process* p = get_process((int)comp->appdata);
    if (!p) return;
    NovellaData* app_data = (NovellaData*)get_process(p->pid)->data;
    if (!app_data) return;

    rect(ax, ay, comp->width, comp->height, RGB(12, 36, 56));
    const FontInfo* font_info = get_font_info(FONT);
    if (!font_info) return;

    text("log", ax + 6, ay + 4, TEXT_COL_1, FONT, TRUE);
    int line_height = font_info->height;
    int row_y = ay + 24;
    int max_visible_lines = (comp->height - 24) / line_height;
    if (max_visible_lines < 1) max_visible_lines = 1;

    int avail_px = comp->width - 16 - 12;
    int max_chars = (font_info->width > 0) ? (avail_px / font_info->width) : 40;
    if (max_chars < 1) max_chars = 1;

    int sum_txtlns = 0;
    const char* tmp = app_data->run_output;
    while (*tmp) {
        int ln = 0;
        const char* s = tmp;
        while (*s && *s != '\n') { ln++; s++; }
        if (ln == 0) sum_txtlns += 1;
        else sum_txtlns += (ln + max_chars - 1) / max_chars;
        if (*s == '\n') tmp = s + 1; else tmp = s;
    }

    int max_scroll = sum_txtlns - max_visible_lines;
    if (max_scroll < 0) max_scroll = 0;
    if (app_data->log_scroll_ofs > max_scroll) app_data->log_scroll_ofs = max_scroll;
    if (app_data->log_scroll_ofs < 0) app_data->log_scroll_ofs = 0;

    const char* cursor = app_data->run_output;
    int vis = 0;
    while (*cursor && vis < app_data->log_scroll_ofs) {
        int ln = 0;
        const char* s = cursor;
        while (*s && *s != '\n') { ln++; s++; }
        int wraps = (ln == 0) ? 1 : ((ln + max_chars - 1) / max_chars);
        vis += wraps;
        if (*s == '\n') cursor = s + 1; else cursor = s;
    }

    int drawn = 0;
    while (*cursor && drawn < max_visible_lines) {
        char buf[256];
        int i = 0;
        while (*cursor && *cursor != '\n' && i < max_chars && i < (int)sizeof(buf)-1) buf[i++] = *cursor++;
        buf[i] = '\0';
        text(buf, ax + 6, row_y, RGB(245, 120, 205), FONT, FALSE);
        row_y += line_height;
        drawn++;
        if (*cursor && *cursor != '\n') continue;
        if (*cursor == '\n') cursor++;
    }

    app_data->log_thumb_width = 0;
    if (sum_txtlns > max_visible_lines) {
        app_data->log_bar_x = comp->width - 16;
        app_data->log_bar_y = 24;
        app_data->log_bar_width = 12;
        app_data->log_bar_height = comp->height - 24;

        int thumb_h = (app_data->log_bar_height * max_visible_lines) / sum_txtlns;
        if (thumb_h < 20) thumb_h = 20;
        app_data->log_thumb_height = thumb_h;
        app_data->log_thumb_width = app_data->log_bar_width;
        app_data->log_thumb_x = app_data->log_bar_x;

        if (max_scroll > 0) {
            app_data->log_thumb_y = (app_data->log_bar_y) 
                                  + (app_data->log_scroll_ofs * (app_data->log_bar_height - app_data->log_thumb_height)) 
                                  / (max_scroll);
        } else app_data->log_thumb_y = app_data->log_bar_y;

        rect(ax + app_data->log_bar_x, ay + app_data->log_bar_y, app_data->log_bar_width, app_data->log_bar_height, RGB(40, 40, 45));
        uint32 thumb_col = app_data->is_log_hovered ? RGB(140, 130, 150) : RGB(100, 90, 110);
        rect(ax + app_data->log_thumb_x + 2, ay + app_data->log_thumb_y + 2, app_data->log_thumb_width - 4, app_data->log_thumb_height - 4, thumb_col);
    }
}

static void handle_scroll(Window* win, int scroll_delta) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    NovellaData* app_data = (NovellaData*)p->data;

    if (app_data->baudol_mode && app_data->is_varexp_hovered && app_data->var_explorer) {
        app_data->exp_scroll_ofs += scroll_delta;
        if (app_data->exp_scroll_ofs < 0) app_data->exp_scroll_ofs = 0;
        if (app_data->exp_scroll_ofs > app_data->varexp_max_scroll)
            app_data->exp_scroll_ofs = app_data->varexp_max_scroll;
        is_dirty(TRUE);
        return;
    }

    if (app_data->baudol_mode && app_data->is_log_hovered && app_data->log) {
        const FontInfo* font_info = get_font_info(FONT);
        if (!font_info) return;
        int line_height = font_info->height;
        int max_visible_lines = (app_data->log->height - 24) / line_height;
        if (max_visible_lines < 1) max_visible_lines = 1;

        int total_lines = 0;
        const char* tmp = app_data->run_output;
        if (*tmp) total_lines = 1;
        while (*tmp) {
            if (*tmp == '\n') total_lines++;
            tmp++;
        }

        int max_scroll = total_lines - max_visible_lines;
        if (max_scroll < 0) max_scroll = 0;

        app_data->log_scroll_ofs += scroll_delta;
        if (app_data->log_scroll_ofs > max_scroll) app_data->log_scroll_ofs = max_scroll;
        if (app_data->log_scroll_ofs < 0) app_data->log_scroll_ofs = 0;
        app_data->log_user_scrolled = (app_data->log_scroll_ofs < max_scroll);
        is_dirty(TRUE);
        return;
    }

    const FontInfo* font_info = get_font_info(FONT);
    if (!font_info) return;
    int font_width = font_info->width;
    int font_height = font_info->height;
    int bold_width = font_width + 2;
    int max_line_px = app_data->notepad->width - 5 - SCROLL_LEE;
    int max_visible_lines = app_data->notepad->height / font_height;
    int total_lines = sum_lines(app_data->text_buf, max_line_px, font_width, bold_width, -1, NULL);

    p->scroll_ofs += scroll_delta;
    int max_scroll = total_lines - max_visible_lines;
    if (max_scroll < 0) max_scroll = 0;
    if (p->scroll_ofs > max_scroll) p->scroll_ofs = max_scroll;
    if (p->scroll_ofs < 0) p->scroll_ofs = 0;
    p->is_scrolled = (p->scroll_ofs < max_scroll);
    is_dirty(TRUE);
}

static void cleanup(Window* win) {
    Process* p = get_process(win->pid);
    if (p && p->data) {
        NovellaData* app_data = (NovellaData*)p->data;
        nov_release_dbg(app_data, FALSE);
        if (app_data->root) PON_free(app_data->root);
        kfree(app_data);
        p->data = NULL;
    }
}

void launch_Novella(const char* filename, int flags) {
    Process* p = create_process("Novella");
    if (!p) return;
    NovellaData* app_data = (NovellaData*)kmalloc(sizeof(NovellaData));
    if (!app_data) {
        cleanup_process(p->pid);
        return;
    }
    memset(app_data, 0, sizeof(NovellaData));
    app_data->debug_script_pid = -1;
    p->data = (char*)app_data;
    
    int win_w = 328, win_h = 420;
    app_data->root = PANEL(0, 0, win_w - (2*WIN_BORDER),
                           win_h - TITLEBAR_H - (2 * WIN_BORDER),
                           RGB(100, 96, 112));
    if (!app_data->root) {
        kfree(app_data);
        cleanup_process(p->pid);
        return;
    }
    app_data->pid = p->pid;
    app_data->base_window_width = win_w;
    app_data->log_scroll_ofs = 0;
    app_data->log_user_scrolled = FALSE;
    app_data->is_log_dragging = FALSE;
    app_data->is_log_hovered = FALSE;
    app_data->log_bar_x = app_data->log_bar_y = app_data->log_bar_width = app_data->log_bar_height = 0;
    app_data->log_thumb_x = app_data->log_thumb_y = app_data->log_thumb_width = app_data->log_thumb_height = 0;

    app_data->notepad = PON_summon(COMP_GENERIC, 0, 0, app_data->root->width, app_data->root->height - 32);
    if (app_data->notepad) {
        app_data->notepad->draw = draw_pad;
        app_data->notepad->appdata = (void*)p->pid;
        PON_child(app_data->root, app_data->notepad);
    }

    app_data->baudol_panel = PANEL(app_data->root->width - BAUDOL_W, 0, BAUDOL_W, app_data->root->height - 32, RGB(32, 32, 38));
    if (app_data->baudol_panel) {
        app_data->baudol_panel->visible = FALSE;
        PON_child(app_data->root, app_data->baudol_panel);

        app_data->var_explorer = PON_summon(COMP_GENERIC, 4, 4, BAUDOL_W - 8, (app_data->root->height - 32) / 2 - 8);
        if (app_data->var_explorer) {
            app_data->var_explorer->draw = draw_varexp;
            app_data->var_explorer->appdata = (void*)p->pid;
            PON_child(app_data->baudol_panel, app_data->var_explorer);
        }

        app_data->log = PON_summon(COMP_GENERIC, 4, (app_data->root->height - 32) / 2 + 4, BAUDOL_W - 8, (app_data->root->height - 32) / 2 - 8);
        if (app_data->log) {
            app_data->log->draw = draw_log;
            app_data->log->appdata = (void*)p->pid;
            PON_child(app_data->baudol_panel, app_data->log);
        }
    }
    
    app_data->status_bar = PANEL(0, app_data->root->height - 36, app_data->root->width, 36, RGB(38, 38, 45));
    if (app_data->status_bar) {
        PON_child(app_data->root, app_data->status_bar);
        
        app_data->status_text = TEXT(12, 10, "> untitled", TEXT_COL_2);
        if (app_data->status_text) PON_child(app_data->status_bar, app_data->status_text);

        app_data->btn_run = BUTTON(app_data->root->width - 165, 6, 50, 24, "RUN", on_rq_run);
        if (app_data->btn_run) {
            PON_Button_d* btn_run_data = (PON_Button_d*)app_data->btn_run->data;
            if (btn_run_data) {
                btn_run_data->bg_color = RGB(245, 200, 228);
                btn_run_data->hover_color = RGB(255, 220, 240);
                btn_run_data->text_color = RGB(55, 125, 180);
                btn_run_data->text_bold = TRUE;
            }
            PON_child(app_data->status_bar, app_data->btn_run);
        }
        
        app_data->btn_save = BUTTON(app_data->root->width - 110, 6, 50, 24, "SAVE", on_rq_save);
        if (app_data->btn_save) PON_child(app_data->status_bar, app_data->btn_save);
        
        app_data->btn_load = BUTTON(app_data->root->width - 55, 6, 50, 24, "OPEN", on_rq_load); 
        if (app_data->btn_load) PON_child(app_data->status_bar, app_data->btn_load);
    }
    
    app_data->dialog = DIALOG(DIALOG_WIDTH, DIALOG_HEIGHT, "SAVE THIS FILE");
    if (app_data->dialog) {
        app_data->dialog->x = (app_data->root->width - DIALOG_WIDTH) / 2;
        app_data->dialog->y = (app_data->root->height - DIALOG_HEIGHT) / 2;
        app_data->dialog->visible = FALSE;
        app_data->dialog->draw = nov_dlg;
        PON_child(app_data->root, app_data->dialog);
        
        PON_Comp* dlg_lbl = TEXT(26, 46, "filename:", DL_TEXT);
        if (dlg_lbl) PON_child(app_data->dialog, dlg_lbl);
        
        app_data->dialog_input = TEXTFIELD(24, 68, DIALOG_WIDTH - 48, 26, NOV_PATH_LEN - 5);
        if (app_data->dialog_input) {
            PON_TextField_d* input_data = (PON_TextField_d*)app_data->dialog_input->data;
            if (input_data) {
                input_data->bg_color = RGB(20, 10, 35);
                input_data->text_color = DL_TEXT;
            }
            PON_child(app_data->dialog, app_data->dialog_input);
        }
        
        PON_Comp* dlg_cancel = BUTTON(24, DIALOG_HEIGHT - 38, 80, 26, "CANCEL", on_dlg_cancel);
        if (dlg_cancel) {
            PON_Button_d* btn_c_data = (PON_Button_d*)dlg_cancel->data;
            if (btn_c_data) {
                btn_c_data->bg_color = DL_BORDER;
                btn_c_data->text_color = DL_TEXT;
            }
            PON_child(app_data->dialog, dlg_cancel);
        }
        
        PON_Comp* dlg_ok = BUTTON(DIALOG_WIDTH - 72, DIALOG_HEIGHT - 38, 48, 26, "OK", on_dlg_act);
        if (dlg_ok) {
            PON_Button_d* btn_ok_data = (PON_Button_d*)dlg_ok->data;
            if (btn_ok_data) {
                btn_ok_data->bg_color = DL_ACCENT;
                btn_ok_data->text_color = DL_TEXT;
            }
            PON_child(app_data->dialog, dlg_ok);
        }
    }

    if (filename) {
        char* content = fat_read_file((char*)filename);
        if (content) {
            strncpy(app_data->text_buf, content, NOV_LIMIT - 1);
            app_data->text_buf[NOV_LIMIT - 1] = '\0';
            p->curr_buf_len = strlen(app_data->text_buf);
            if (strlen(content) >= NOV_LIMIT)
                notif_handler("Novella", "File is too large; text was truncated.");
            kfree(content);
            nov_set_asset_root(app_data, filename);
            while (*filename == '/') filename++;
            strncpy(app_data->current_filename, filename, sizeof(app_data->current_filename) - 1);
            app_data->current_filename[sizeof(app_data->current_filename) - 1] = '\0';
            status_update(app_data);
        }
    }

    uint8 r = 58, g = 46, b = 72;
    const char* win_title = (flags & FLAG_BAUBAU) ? "baudol!" : "Novella";
    Window* w = window_r(p->pid, win_title, -1, -1, win_w, win_h, r, g, b);
    if (!w) {
        PON_free(app_data->root);
        kfree(app_data);
        p->data = NULL;
        cleanup_process(p->pid);
        return;
    }
    w->min_width = 328;
    w->min_height = 200;
    w->content_renderer = render_Novella;
    w->on_key_press = nov_key_press;
    w->on_mouse_down = nov_m_down;
    w->on_mouse_interact = nov_m_interact;
    w->on_mouse_up = nov_m_up;
    w->on_mouse_move = nov_m_move;
    w->on_scroll = handle_scroll;
    w->on_close = cleanup;

    if (flags & FLAG_BAUBAU) nov_set_baudol(app_data, w, TRUE);
    else update_layout(app_data);
    is_dirty(TRUE);
}