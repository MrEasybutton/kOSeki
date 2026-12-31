#include "baux2.h"
#include "../../include/serial.h"
#include "../../include/console.h"
#include "../../include/kheap.h"
#include "../../include/utils.h"
#include "../../include/gui.h"
#include "../../include/graphics.h"
#include "../../include/vesa.h"
#include "../../include/procsys.h"
#include "../../include/fat32.h"
#include "../../include/kronii.h"

extern uint32 g_timer_hz;

#define MAX_BAUBAU 4096 //normally there can never be too much bau bau, but resources are limited
#define MAX_IMG_B (1024u * 1024u)
#define MAX_IMG_PX 262144u
#define MAX_IMG_PX_BX2 1048576u // dev limit can be twice
#define MAX_ASSET_PATH 512
#define TEXT_RGUTT 16

static Env *g_baux2_native_env = NULL;

static uint32 baux2_frame_interval(void) {
    uint32 hz = g_timer_hz ? g_timer_hz : 67;
    uint32 interval = (hz + 59) / 60;
    return interval ? interval : 1;
}

static void text_wr(const DrawCmd *cmd, int x, int y, int max_width) {
    const FontInfo *font = get_font_info((font_t)cmd->font);
    if (!font || !cmd->text)
        return;

    int char_width = font->width + 1;
    int max_chars = max_width / char_width;
    if (max_chars < 1)
        max_chars = 1;
    if (max_chars > 1023)
        max_chars = 1023;

    const char *remaining = cmd->text;
    while (*remaining) {
        char line[1024];
        int length = 0;
        int last_space = -1;

        while (length < max_chars && remaining[length] &&
               remaining[length] != '\n') {
            line[length] = remaining[length];
            if (line[length] == ' ')
                last_space = length;
            length++;
        }

        int consumed = length;
        if (length == max_chars && remaining[length] &&
            remaining[length] != '\n' && last_space >= 0) {
            length = last_space;
            consumed = last_space + 1;
            while (remaining[consumed] == ' ')
                consumed++;
        }
        line[length] = '\0';
        text(line, x, y, cmd->color, (font_t)cmd->font, FALSE);
        y += font->height;
        remaining += consumed;
        if (*remaining == '\n')
            remaining++;
    }
}

BOOL baux2_init_process_data(Process *p) {
    if (!p || p->data)
        return FALSE;
    BAUx2_d *app_data = (BAUx2_d *)kmalloc(sizeof(BAUx2_d));
    if (!app_data)
        return FALSE;
    memset(app_data, 0, sizeof(BAUx2_d));
    p->data = app_data;
    return TRUE;
}

static Env *baux2_root_env(Env *env) {
    while (env && env->enclosing)
        env = env->enclosing;
    return env;
}

static Array *baux2_new_array(Env *env, int length) {
    if (!env || length < 0 || length > MAX_BAUBAU)
        return NULL;

    Array *array = (Array *)kmalloc(sizeof(Array));
    if (!array)
        return NULL;
    array->values = length ? (Value *)kmalloc(sizeof(Value) * length) : NULL;
    if (length && !array->values) {
        kfree(array);
        return NULL;
    }

    array->len = length;
    array->next = NULL;
    for (int i = 0; i < length; i++) {
        array->values[i] = (Value){.type = VAL_NIL};
    }

    Env *root = baux2_root_env(env);
    if (!root) {
        kfree(array->values);
        kfree(array);
        return NULL;
    }
    array->next = root->arrays;
    root->arrays = array;
    return array;
}

static void df_print(const char *text) {
    printf("%s", text); // alt
}

BAUx2_print_t BAUx2_print = df_print;

Value copy_value(Value value) {
    Value res = value;
    if (value.type == VAL_STRING) {
        res.string = strdup(value.string);
    }
    return res;
}

char *value_to_string(Value value) {
    char buf[256];
    switch (value.type) {
    case VAL_NUMBER:
        snprintf(buf, 256, "%g", value.number);
        return strdup(buf);
    case VAL_STRING:
        return strdup(value.string);
    case VAL_ARRAY:
        return strdup("<array>");
    case VAL_BOOL:
        return strdup(value.boolean ? "FLUFFY" : "FUZZY");
    case VAL_NIL:
        return strdup("nil");
    case VAL_FUNCTION:
        return strdup("<fn>");
    case VAL_NATIVE_FN:
        return strdup("<ntv_fn>");
    default:
        return strdup("unknown");
    }
}

void free_value(Value value) {
    if (value.type == VAL_STRING) {
        kfree(value.string);
    }
}

int g_baux2_curr_pid = 0;

static Value call_RUFFIAN(Function *fn, int arg_count, Value *args);

static BOOL baux2_runtime_failed(void) {
    Process *p = get_process(g_baux2_curr_pid);
    return p && p->data && ((BAUx2_d *)p->data)->fatal_error;
}

static void baux2_runtime_error(const char *message) {
    Process *p = get_process(g_baux2_curr_pid);
    if (p && p->data)
        ((BAUx2_d *)p->data)->fatal_error = TRUE;
    BAUx2_print(message);
}

static void baux2_request_fatal_close(Window *win, BAUx2_d *app_data) {
    if (win && app_data && app_data->fatal_error) {
        kprint("[BAUx2] fatal callback close request: PID=%d window=%d\n", win->pid, win->id);
        request_close_win(win->id);
    }
}

static Value native_array(int arg_count, Value *args) {
    if (arg_count < 2 || args[0].type != VAL_NUMBER ||
        args[0].number < 0 || args[0].number > MAX_BAUBAU ||
        args[0].number != (int)args[0].number) {
        BAUx2_print("err: ARRAY expects a length from 0 to 4096 and an initial value.\n");
        return (Value){.type = VAL_NIL};
    }

    int length = (int)args[0].number;
    Array *array = baux2_new_array(g_baux2_native_env, length);
    if (!array) {
        BAUx2_print("err: Unable to allocate BAUx2 array.\n");
        return (Value){.type = VAL_NIL};
    }
    for (int i = 0; i < length; i++) {
        array->values[i] = copy_value(args[1]);
    }
    return (Value){.type = VAL_ARRAY, .array = array};
}

static Value native_length(int arg_count, Value *args) {
    if (arg_count < 1) {
        BAUx2_print("err: LENGTH expects an array or string.\n");
        return (Value){.type = VAL_NIL};
    }

    if (args[0].type == VAL_ARRAY && args[0].array) {
        return (Value){.type = VAL_NUMBER, .number = args[0].array->len};
    }
    if (args[0].type == VAL_STRING && args[0].string) {
        return (Value){.type = VAL_NUMBER, .number = strlen(args[0].string)};
    }
    BAUx2_print("err: LENGTH expects an array or string.\n");
    return (Value){.type = VAL_NIL};
}

const char *nativefn_informat(Native native) {
    if (native == native_array)
        return "BAUBAU(n,init)";
    if (native == native_length)
        return "LEN(array/str)";
    return NULL;
}

void BAUx2_cleanup_proc(Process *p) {
    if (p && p->data) {
        BAUx2_d *app_data = (BAUx2_d *)p->data;

        for (int i = 0; i < app_data->count; i++) {
            if (app_data->cmds[i].type == DRAW_TEXT && app_data->cmds[i].text) {
                kfree(app_data->cmds[i].text);
            }
            else if (app_data->cmds[i].type == DRAW_BITMAP && app_data->cmds[i].bitmap) {
                free_bmp(app_data->cmds[i].bitmap);
            }
        }

        if (app_data->root_comp) {
            PON_free(app_data->root_comp);
        }

        if (app_data->statements) {
            for (int i = 0; i < app_data->stmt_count; i++) {
                free_stmt(app_data->statements[i]);
            }
            kfree(app_data->statements);
        }

        if (app_data->env) {
            free_env(app_data->env);
        }

        if (app_data->source) {
            kfree(app_data->source);
        }

        kfree(p->data);
        p->data = NULL;
    }
}

void BAUx2_cleanup_win(Window *win) {
    if (!win)
        return;
    Process *p = get_process(win->pid);
    BAUx2_cleanup_proc(p);
}

static void BAUx2_render_win(Window *win) {
    Process *p = get_process(win->pid);
    if (!p || !p->data)
        return;

    BAUx2_d *app_data = (BAUx2_d *)p->data;

    if (app_data->frame_callback) is_dirty(TRUE);

    if (app_data->frame_callback && (uint32)(timer_ticks - app_data->last_frame_tick) >= baux2_frame_interval()) {
        int old_pid = g_baux2_curr_pid;
        app_data->last_frame_tick = timer_ticks;
        g_baux2_curr_pid = win->pid;
        call_RUFFIAN(app_data->frame_callback, 0, NULL);
        g_baux2_curr_pid = old_pid;

        if (app_data->fatal_error) {
            baux2_request_fatal_close(win, app_data);
            return;
        }
    }

    int cx = win->x + WIN_BORDER;
    int cy = win->y + TITLEBAR_H + WIN_BORDER;

    // primitives
    for (int i = 0; i < app_data->count; i++) {
        DrawCmd *cmd = &app_data->cmds[i];
        if (cmd->type == DRAW_RECT) {
            rect(cx + cmd->x, cy + cmd->y, cmd->w, cmd->h, cmd->color);
        }
        else if (cmd->type == DRAW_TEXT) {
            int max_text_width = win->width - 2 * WIN_BORDER - cmd->x - TEXT_RGUTT;
            text_wr(cmd, cx + cmd->x, cy + cmd->y, max_text_width);
        }
        else if (cmd->type == DRAW_CIRCLE) {
            circle_f(cx + cmd->x, cy + cmd->y, cmd->w, cmd->color);
        }
        else if (cmd->type == DRAW_BITMAP && cmd->bitmap) {
            draw_objbmp_alpha(cmd->bitmap, cx + cmd->x, cy + cmd->y, cmd->w, cmd->h, cmd->opacity);
        }
    }

    if (app_data->root_comp) {
        PON_render(app_data->root_comp, cx, cy);
    }
}

static void BAUx2_win_m_down(Window *win, int x, int y) {
    Process *p = get_process(win->pid);
    if (p && p->data) {
        BAUx2_d *app_data = (BAUx2_d *)p->data;
        if (app_data->root_comp) {
            int old_pid = g_baux2_curr_pid;
            g_baux2_curr_pid = win->pid;
            handle_mouse(app_data->root_comp, 0, 0, x, y, PON_MOUSE_DOWN);
            g_baux2_curr_pid = old_pid;
            baux2_request_fatal_close(win, app_data);
            is_dirty(TRUE);
        }
    }
}

static void BAUx2_win_m_up(Window *win, int x, int y) {
    Process *p = get_process(win->pid);
    if (p && p->data) {
        BAUx2_d *app_data = (BAUx2_d *)p->data;
        if (app_data->root_comp) {
            int old_pid = g_baux2_curr_pid;
            g_baux2_curr_pid = win->pid;
            handle_mouse(app_data->root_comp, 0, 0, x, y, PON_MOUSE_UP);
            g_baux2_curr_pid = old_pid;
            baux2_request_fatal_close(win, app_data);
            is_dirty(TRUE);
        }
    }
}

static void BAUx2_win_m_move(Window *win, int x, int y) {
    Process *p = get_process(win->pid);
    if (p && p->data) {
        BAUx2_d *app_data = (BAUx2_d *)p->data;
        if (app_data->root_comp) {
            int old_pid = g_baux2_curr_pid;
            g_baux2_curr_pid = win->pid;
            handle_mouse(app_data->root_comp, 0, 0, x, y, PON_MOUSE_MOVE);
            g_baux2_curr_pid = old_pid;
            baux2_request_fatal_close(win, app_data);
            is_dirty(TRUE);
        }
    }
}

static void pebble_handle_key(Window *win, unsigned int key) {
    Process *p = get_process(win->pid);
    if (p && p->data) {
        BAUx2_d *app_data = (BAUx2_d *)p->data;
        if (app_data->root_comp) {
            int old_pid = g_baux2_curr_pid;
            g_baux2_curr_pid = win->pid;
            handle_key(app_data->root_comp, key);
            g_baux2_curr_pid = old_pid;
            baux2_request_fatal_close(win, app_data);
            is_dirty(TRUE);
        }
    }
}

static Value call_RUFFIAN(Function *fn, int arg_count, Value *args) {
    Env *env = new_env(fn->closure);
    for (int i = 0; i < fn->param_count && i < arg_count; i++) {
        char name[64];
        int len = fn->params[i].length < 63 ? fn->params[i].length : 63;
        memcpy(name, fn->params[i].start, len);
        name[len] = '\0';
        env_define(env, name, args[i]);
    }

    for (int i = 0; i < fn->body_count; i++) {
        execute(fn->body[i], env);
        if (env->is_returning || baux2_runtime_failed())
            break;
    }

    Value result = copy_value(env->return_value);
    free_env(env);
    return result;
}

static void PON_call_handler(PON_Comp *comp, int rx, int ry) {
    (void)rx;
    (void)ry;
    if (comp->appdata) {
        Value *callback = (Value *)comp->appdata;
        if (callback->type == VAL_FUNCTION) {
            call_RUFFIAN(callback->fn, 0, NULL);
        }
    }
}

static PON_Comp *PON_ensure_root(BAUx2_d *app_data) {
    if (!app_data->root_comp) {
        app_data->root_comp = PANEL(0, 0, 1000, 1000, 0);
        if (app_data->root_comp)
            app_data->root_comp->draw = NULL;
    }
    return app_data->root_comp;
}

static BOOL PON_has_comp(PON_Comp *root, PON_Comp *target) {
    if (!root || !target)
        return FALSE;
    if (root == target)
        return TRUE;
    for (int i = 0; i < root->child_count; i++) {
        if (PON_has_comp(root->children[i], target))
            return TRUE;
    }
    return FALSE;
}

static BOOL valid_RUFFnum(double number) {
    double max_value = (sizeof(uintptr_t) == 4) ? 4294967295.0 : 9007199254740991.0;
    return number >= 0 && number <= max_value && number == (double)(uintptr_t)number;
}

static Value native_pon_rgb(int arg_count, Value *args) {
    if (arg_count < 3)
        return (Value){.type = VAL_NUMBER, .number = 0};
    uint8 r = (uint8)args[0].number;
    uint8 g = (uint8)args[1].number;
    uint8 b = (uint8)args[2].number;
    return (Value){.type = VAL_NUMBER, .number = (double)(uint32)RGB(r, g, b)};
}

static Value native_pon_rect(int arg_count, Value *args) {
    if (arg_count < 5)
        return (Value){.type = VAL_NIL};

    Process *p = get_process(g_baux2_curr_pid);
    if (p && p->data) {
        BAUx2_d *app_data = (BAUx2_d *)p->data;
        if (app_data->count < MAX_DRAW_CMDS) {
            DrawCmd *cmd = &app_data->cmds[app_data->count++];
            cmd->type = DRAW_RECT;
            cmd->x = (int)args[0].number;
            cmd->y = (int)args[1].number;
            cmd->w = (int)args[2].number;
            cmd->h = (int)args[3].number;
            cmd->color = (uint32)args[4].number;
        } else {
            kprint("BAUx2 Warning: MAX_DRAW_CMDS reached!\n");
        }
    } else {
        rect((int)args[0].number,
             (int)args[1].number,
             (int)args[2].number,
             (int)args[3].number,
             (uint32)args[4].number);
    }

    is_dirty(TRUE);
    return (Value){.type = VAL_NIL};
}

static Value native_pon_text(int arg_count, Value *args) {
    if (arg_count < 4)
        return (Value){.type = VAL_NIL};

    char *text_str = value_to_string(args[0]);
    int x = (int)args[1].number;
    int y = (int)args[2].number;
    uint32 color = (uint32)args[3].number;

    bool text_param_flag = false;
    if (arg_count >= 5 && args[4].type == VAL_BOOL) {
        text_param_flag = args[4].boolean;
    }

    int font_id = 1;

    uint32 bg_color = RGBA(172, 160, 188, 0);

    Process *p = get_process(g_baux2_curr_pid);
    if (p && p->data) {
        BAUx2_d *app_data = (BAUx2_d *)p->data;

        int found_bg = -1;
        int found_txt = -1;

        for (int i = 0; i < app_data->count; i++) {
            if (app_data->cmds[i].x == x && app_data->cmds[i].y == y) {
                if (app_data->cmds[i].type == DRAW_RECT)
                    found_bg = i;
                else if (app_data->cmds[i].type == DRAW_TEXT)
                    found_txt = i;
            }
        }

        const FontInfo *font = get_font_info((font_t)font_id);
        int char_w = (font ? font->width + 1 : 8);
        int char_h = (font ? font->height : 12);
        int text_w = strlen(text_str) * char_w;

        if (found_bg != -1) {
            app_data->cmds[found_bg].w = text_w;
            app_data->cmds[found_bg].h = char_h;
            app_data->cmds[found_bg].color = bg_color;
            app_data->cmds[found_bg].type = DRAW_RECT;
        }
        else if (app_data->count < MAX_DRAW_CMDS) {
            DrawCmd *bg_cmd = &app_data->cmds[app_data->count++];
            bg_cmd->type = DRAW_RECT;
            bg_cmd->x = x;
            bg_cmd->y = y;
            bg_cmd->w = text_w;
            bg_cmd->h = char_h;
            bg_cmd->color = bg_color;
        }

        if (found_txt != -1) {
            if (app_data->cmds[found_txt].text)
                kfree(app_data->cmds[found_txt].text);
            app_data->cmds[found_txt].text = text_str;
            app_data->cmds[found_txt].color = color;
            app_data->cmds[found_txt].font = font_id;
            app_data->cmds[found_txt].type = DRAW_TEXT;
        }
        else if (app_data->count < MAX_DRAW_CMDS) {
            DrawCmd *cmd = &app_data->cmds[app_data->count++];
            cmd->type = DRAW_TEXT;
            cmd->x = x;
            cmd->y = y;
            cmd->text = text_str;
            cmd->color = color;
            cmd->font = font_id;
        } else {
            kfree(text_str);
        }
    } else {
        const FontInfo *font = get_font_info((font_t)font_id);
        int char_w = (font ? font->width + 1 : 8);
        int char_h = (font ? font->height : 12);

        rect(x, y, strlen(text_str) * char_w, char_h, bg_color);
        text(text_str, x, y, color, (font_t)font_id, text_param_flag);
        kfree(text_str);
    }

    is_dirty(TRUE);
    return (Value){.type = VAL_NIL};
}

static Value native_pon_label(int arg_count, Value *args) {
    if (arg_count < 4 || args[0].type != VAL_NUMBER || args[1].type != VAL_NUMBER ||
        args[2].type != VAL_STRING || args[3].type != VAL_NUMBER ||
        args[0].number < -32768 || args[0].number > 32767 ||
        args[1].number < -32768 || args[1].number > 32767) {
        BAUx2_print("err: PON.label expects x, y, text, and color.\n");
        return (Value){.type = VAL_NIL};
    }

    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    PON_Comp *root = PON_ensure_root(app_data);
    if (!root)
        return (Value){.type = VAL_NIL};

    PON_Comp *label = TEXT((int)args[0].number, (int)args[1].number,
                           args[2].string, (uint32)args[3].number);
    if (!label)
        return (Value){.type = VAL_NIL};
    PON_child(root, label);
    is_dirty(TRUE);
    return (Value){.type = VAL_NUMBER, .number = (double)(uintptr_t)label};
}

static Value native_pon_set_text(int arg_count, Value *args) {
    if (arg_count < 2 || args[0].type != VAL_NUMBER ||
        !valid_RUFFnum(args[0].number)) {
        BAUx2_print("err: PON.setText expects a label handle and replacement text.\n");
        return (Value){.type = VAL_NIL};
    }
    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    PON_Comp *label = (PON_Comp *)(uintptr_t)args[0].number;
    if (!PON_has_comp(app_data->root_comp, label) ||
        label->type != COMP_TEXT) {
        BAUx2_print("err: PON.setText expects a PON label handle.\n");
        return (Value){.type = VAL_NIL};
    }
    char *value = value_to_string(args[1]);
    if (!value) {
        BAUx2_print("err: Unable to allocate label text.\n");
        return (Value){.type = VAL_NIL};
    }
    update_str(label, value);
    kfree(value);
    is_dirty(TRUE);
    return (Value){.type = VAL_NIL};
}

static Value native_pon_circle(int arg_count, Value *args) {
    if (arg_count < 4 || args[0].type != VAL_NUMBER ||
        args[1].type != VAL_NUMBER || args[2].type != VAL_NUMBER ||
        args[3].type != VAL_NUMBER)
        return (Value){.type = VAL_NIL};

    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    if (app_data->count >= MAX_DRAW_CMDS) {
        BAUx2_print("err: PON drawing command limit reached.\n");
        return (Value){.type = VAL_NIL};
    }
    if (args[2].number < 1 || args[2].number > 128 ||
        args[0].number < -32768 || args[0].number > 32767 ||
        args[1].number < -32768 || args[1].number > 32767) {
        BAUx2_print("err: PON.circle coordinates or radius are out of range.\n");
        return (Value){.type = VAL_NIL};
    }

    int handle = app_data->count++;
    DrawCmd *cmd = &app_data->cmds[handle];
    cmd->type = DRAW_CIRCLE;
    cmd->x = (int)args[0].number;
    cmd->y = (int)args[1].number;
    cmd->w = (int)args[2].number;
    cmd->color = (uint32)args[3].number;
    is_dirty(TRUE);
    return (Value){.type = VAL_NUMBER, .number = handle};
}

static Value native_pon_move_circle(int arg_count, Value *args) {
    if (arg_count < 3 || args[0].type != VAL_NUMBER ||
        args[1].type != VAL_NUMBER || args[2].type != VAL_NUMBER) {
        return (Value){.type = VAL_NIL};
    }
    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    if (args[0].number < 0 || args[0].number >= app_data->count ||
        args[0].number != (int)args[0].number) {
        BAUx2_print("err: PON.moveCircle expects a valid circle handle and coordinates.\n");
        return (Value){.type = VAL_NIL};
    }
    int handle = (int)args[0].number;
    if (app_data->cmds[handle].type != DRAW_CIRCLE ||
        args[1].number < -32768 || args[1].number > 32767 ||
        args[2].number < -32768 || args[2].number > 32767) {
        BAUx2_print("err: PON.moveCircle expects a valid circle handle and coordinates.\n");
        return (Value){.type = VAL_NIL};
    }
    app_data->cmds[handle].x = (int)args[1].number;
    app_data->cmds[handle].y = (int)args[2].number;
    is_dirty(TRUE);
    return (Value){.type = VAL_NIL};
}

static Value native_pon_move_circles(int arg_count, Value *args) {
    if (arg_count < 3 || args[0].type != VAL_ARRAY || !args[0].array ||
        args[1].type != VAL_ARRAY || !args[1].array ||
        args[2].type != VAL_ARRAY || !args[2].array) {
        BAUx2_print("err: PON.moveCircles expects handle, x, and y arrays.\n");
        return (Value){.type = VAL_NIL};
    }

    Array *handles = args[0].array;
    Array *x_positions = args[1].array;
    Array *y_positions = args[2].array;
    if (handles->len != x_positions->len ||
        handles->len != y_positions->len) {
        BAUx2_print("err: PON.moveCircles arrays must have equal lengths.\n");
        return (Value){.type = VAL_NIL};
    }

    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;

    for (int i = 0; i < handles->len; i++) {
        Value handle = handles->values[i];
        Value x = x_positions->values[i];
        Value y = y_positions->values[i];
        if (handle.type != VAL_NUMBER || x.type != VAL_NUMBER ||
            y.type != VAL_NUMBER || handle.number < 0 ||
            handle.number >= app_data->count ||
            handle.number != (int)handle.number ||
            x.number < -32768 || x.number > 32767 ||
            y.number < -32768 || y.number > 32767 ||
            app_data->cmds[(int)handle.number].type != DRAW_CIRCLE) {
            BAUx2_print("err: PON.moveCircles received an invalid circle handle or position.\n");
            return (Value){.type = VAL_NIL};
        }
    }

    for (int i = 0; i < handles->len; i++) {
        int handle = (int)handles->values[i].number;
        app_data->cmds[handle].x = (int)x_positions->values[i].number;
        app_data->cmds[handle].y = (int)y_positions->values[i].number;
    }
    if (handles->len > 0)
        is_dirty(TRUE);
    return (Value){.type = VAL_NUMBER, .number = handles->len};
}

static BOOL baux2_valid_asset_name(const char *name) {
    if (!name || !*name || name[0] == '/' || name[0] == '\\')
        return FALSE;
    for (int i = 0; name[i]; i++) {
        if (name[i] == '\\' || name[i] == ':' ||
            (name[i] == '.' && name[i + 1] == '.'))
            return FALSE;
    }
    return TRUE;
}

static Value native_pon_image(int arg_count, Value *args) {
    if (arg_count < 5 || args[0].type != VAL_STRING ||
        args[1].type != VAL_NUMBER || args[2].type != VAL_NUMBER ||
        args[3].type != VAL_NUMBER || args[4].type != VAL_NUMBER) {
        BAUx2_print("err: PON.image expects filename, x, y, width, height, and optional opacity.\n");
        return (Value){.type = VAL_NIL};
    }

    double x_value = args[1].number;
    double y_value = args[2].number;
    double width_value = args[3].number;
    double height_value = args[4].number;
    if (x_value != x_value || y_value != y_value ||
        width_value != width_value || height_value != height_value ||
        x_value < -32768 || x_value > 32767 ||
        y_value < -32768 || y_value > 32767 ||
        width_value < 0 || width_value > 2048 ||
        height_value < 0 || height_value > 2048 ||
        width_value != (int)width_value ||
        height_value != (int)height_value) {
        BAUx2_print("err: PON.image position or dimensions are out of range.\n");
        return (Value){.type = VAL_NIL};
    }

    uint8 opacity = 255;
    if (arg_count >= 6) {
        if (args[5].type != VAL_NUMBER || args[5].number != args[5].number ||
            args[5].number < 0 || args[5].number > 255 ||
            args[5].number != (int)args[5].number) {
            BAUx2_print("err: PON.image opacity must be an integer from 0 to 255.\n");
            return (Value){.type = VAL_NIL};
        }
        opacity = (uint8)args[5].number;
    }
    if (opacity == 0)
        return (Value){.type = VAL_NIL};

    if (!baux2_valid_asset_name(args[0].string)) {
        BAUx2_print("err: PON.image filename must be relative to the Pebble assets folder.\n");
        return (Value){.type = VAL_NIL};
    }

    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    if (!app_data->asset_root[0]) {
        BAUx2_print("warning: images will not render in dev mode.\n");
        return (Value){.type = VAL_NIL};
    }
    if (app_data->count >= MAX_DRAW_CMDS) {
        BAUx2_print("err: PON.image exceeds the drawing command capacity.\n");
        return (Value){.type = VAL_NIL};
    }

    char path[MAX_ASSET_PATH];
    int path_length = snprintf(path, sizeof(path), "%s/assets/%s", app_data->asset_root, args[0].string);
    if (path_length < 0 || path_length >= (int)sizeof(path)) {
        BAUx2_print("err: PON.image asset path is too long.\n");
        return (Value){.type = VAL_NIL};
    }

    FAT_dirent *dirent = fat_find_file(path);
    if (!dirent) {
        BAUx2_print("err: PON.image asset was not found\n");
        return (Value){.type = VAL_NIL};
    }
    uint32 file_size = dirent->Size;
    BOOL is_dir = (dirent->Attributes & 0x10) != 0;
    kfree(dirent);
    if (is_dir || file_size == 0 || file_size > MAX_IMG_B) {
        BAUx2_print("err: PON.image asset is empty, a directory, or exceeds 1 MiB\n");
        return (Value){.type = VAL_NIL};
    }

    const char *extension = strrchr(args[0].string, '.');
    Bitmap *bitmap = NULL;
    if (extension && (!strcmp(extension, ".png") || !strcmp(extension, ".PNG"))) {
        bitmap = load_png_limited(path, MAX_IMG_B, MAX_IMG_PX);
    }
    else if (extension && (!strcmp(extension, ".wah") || !strcmp(extension, ".WAH"))) {
        bitmap = load_wah(path);
    } else {
        BAUx2_print("err: PON.image supports PNG and WAH assets only\n");
        return (Value){.type = VAL_NIL};
    }
    if (!bitmap) {
        BAUx2_print("err: PON.image could not decode the asset\n");
        return (Value){.type = VAL_NIL};
    }

    uint64 pixel_count = (uint64)bitmap->width * bitmap->height;
    if (pixel_count > MAX_IMG_PX_BX2 ||
        app_data->image_pixel_count > MAX_IMG_PX_BX2 - pixel_count) {
        free_bmp(bitmap);
        BAUx2_print("err: PON.image exceeds the per-Pebble decoded image limit\n");
        return (Value){.type = VAL_NIL};
    }

    int draw_width = width_value == 0 ? bitmap->width : (int)width_value;
    int draw_height = height_value == 0 ? bitmap->height : (int)height_value;
    if (draw_width < 1 || draw_width > 2048 || draw_height < 1 || draw_height > 2048) {
        free_bmp(bitmap);
        BAUx2_print("err: PON.image native dimensions exceed the 2048-pixel limit\n");
        return (Value){.type = VAL_NIL};
    }

    DrawCmd *cmd = &app_data->cmds[app_data->count++];
    cmd->type = DRAW_BITMAP;
    cmd->x = (int)x_value;
    cmd->y = (int)y_value;
    cmd->w = draw_width;
    cmd->h = draw_height;
    cmd->bitmap = bitmap;
    cmd->opacity = opacity;
    app_data->image_pixel_count += (uint32)pixel_count;
    is_dirty(TRUE);
    return (Value){.type = VAL_NIL};
}

static Value native_pon_bitmap(int arg_count, Value *args) {
    if (arg_count < 5 || args[0].type != VAL_ARRAY || !args[0].array ||
        args[1].type != VAL_NUMBER || args[2].type != VAL_NUMBER ||
        args[3].type != VAL_NUMBER || args[4].type != VAL_NUMBER) {
        BAUx2_print("err: PON.bitmap expects a 2D array, x, y, scale, and color.\n");
        return (Value){.type = VAL_NIL};
    }

    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    Array *bitmap = args[0].array;
    int height = bitmap->len;
    int width = -1;
    int pixels_to_draw = 0;
    if (height <= 0 || height > 32 || args[3].number < 1 || args[3].number > 16 ||
        args[1].number < -32768 || args[1].number > 32767 ||
        args[2].number < -32768 || args[2].number > 32767) {
        BAUx2_print("err: PON.bitmap dimensions, scale, or position are out of range.\n");
        return (Value){.type = VAL_NIL};
    }
    int scale = (int)args[3].number;
    if (args[3].number != scale) {
        BAUx2_print("err: PON.bitmap scale must be an integer.\n");
        return (Value){.type = VAL_NIL};
    }

    for (int y = 0; y < height; y++) {
        Value row_value = bitmap->values[y];
        if (row_value.type != VAL_ARRAY || !row_value.array ||
            row_value.array->len <= 0 || row_value.array->len > 32) {
            BAUx2_print("err: PON.bitmap rows must be non-empty arrays of binary pixels.\n");
            return (Value){.type = VAL_NIL};
        }
        if (width < 0)
            width = row_value.array->len;
        if (row_value.array->len != width) {
            BAUx2_print("err: PON.bitmap rows must all have the same width.\n");
            return (Value){.type = VAL_NIL};
        }
        for (int x = 0; x < width; x++) {
            Value pixel = row_value.array->values[x];
            if (pixel.type != VAL_BOOL && pixel.type != VAL_NUMBER) {
                BAUx2_print("err: PON.bitmap pixels must be 0, 1, FLUFFY, or FUZZY.\n");
                return (Value){.type = VAL_NIL};
            }
            if (pixel.type == VAL_NUMBER && pixel.number != 0 && pixel.number != 1) {
                BAUx2_print("err: PON.bitmap pixels must be 0, 1, FLUFFY, or FUZZY.\n");
                return (Value){.type = VAL_NIL};
            }
            if ((pixel.type == VAL_BOOL && pixel.boolean) ||
                (pixel.type == VAL_NUMBER && pixel.number != 0))
                pixels_to_draw++;
        }
    }

    if (pixels_to_draw > MAX_DRAW_CMDS - app_data->count) {
        BAUx2_print("err: PON.bitmap exceeds the remaining drawing command capacity.\n");
        return (Value){.type = VAL_NIL};
    }

    for (int y = 0; y < height; y++) {
        Array *row = bitmap->values[y].array;
        for (int x = 0; x < width; x++) {
            Value pixel = row->values[x];
            BOOL active = (pixel.type == VAL_BOOL) ? pixel.boolean : pixel.number != 0;
            if (!active)
                continue;
            DrawCmd *cmd = &app_data->cmds[app_data->count++];
            cmd->type = DRAW_RECT;
            cmd->x = (int)args[1].number + x * scale;
            cmd->y = (int)args[2].number + y * scale;
            cmd->w = scale;
            cmd->h = scale;
            cmd->color = (uint32)args[4].number;
        }
    }
    is_dirty(TRUE);
    return (Value){.type = VAL_NUMBER, .number = pixels_to_draw};
}

static Value native_pon_on_frame(int arg_count, Value *args) {
    if (arg_count < 1 || (args[0].type != VAL_FUNCTION && args[0].type != VAL_NIL)) {
        BAUx2_print("err: PON.onFrame expects a RUFFIAN callback or nil.\n");
        return (Value){.type = VAL_NIL};
    }
    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    app_data->frame_callback = (args[0].type == VAL_FUNCTION) ? args[0].fn : NULL;
    app_data->last_frame_tick = timer_ticks - baux2_frame_interval();
    is_dirty(TRUE);
    return (Value){.type = VAL_NIL};
}

static Value native_pon_window(int arg_count, Value *args) {
    if (arg_count < 3)
        return (Value){.type = VAL_NIL};
    const char *title = args[0].string ? args[0].string : "Pebble (BAUx2)";
    int w = (int)args[1].number;
    int h = (int)args[2].number;
    Window *win = window_r(g_baux2_curr_pid, title, -1, -1, w, h, 172, 160, 188);
    if (win) {
        win->content_renderer = BAUx2_render_win;
        win->on_close = BAUx2_cleanup_win;
        win->on_mouse_down = BAUx2_win_m_down;
        win->on_mouse_up = BAUx2_win_m_up;
        win->on_mouse_move = BAUx2_win_m_move;
        win->on_key_press = pebble_handle_key;
    }
    return (Value){.type = VAL_NUMBER, .number = (double)(win ? win->id : -1)};
}

static Value native_pon_button(int arg_count, Value *args) {
    if (arg_count < 5)
        return (Value){.type = VAL_NIL};

    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    if (!PON_ensure_root(app_data))
        return (Value){.type = VAL_NIL};

    const char *label = args[0].string;
    int x = (int)args[1].number;
    int y = (int)args[2].number;
    int w = (int)args[3].number;
    int h = (int)args[4].number;

    PON_Comp *btn = BUTTON(x, y, w, h, label, PON_call_handler);
    if (!btn)
        return (Value){.type = VAL_NIL};

    if (arg_count > 5 && args[5].type == VAL_FUNCTION) {
        btn->appdata = kmalloc(sizeof(Value));
        if (btn->appdata) {
            *((Value *)btn->appdata) = copy_value(args[5]);
        }
    }

    PON_child(app_data->root_comp, btn);
    is_dirty(TRUE);
    return (Value){.type = VAL_NUMBER, .number = (double)(uintptr_t)btn};
}

static Value native_pon_text_input(int arg_count, Value *args) {
    if (arg_count < 5)
        return (Value){.type = VAL_NIL};

    Process *p = get_process(g_baux2_curr_pid);
    if (!p || !p->data)
        return (Value){.type = VAL_NIL};
    BAUx2_d *app_data = (BAUx2_d *)p->data;
    if (!PON_ensure_root(app_data))
        return (Value){.type = VAL_NIL};

    int x = (int)args[0].number;
    int y = (int)args[1].number;
    int w = (int)args[2].number;
    int h = (int)args[3].number;
    int max_len = (int)args[4].number;

    PON_Comp *input = TEXTFIELD(x, y, w, h, max_len);
    if (input) {
        if (arg_count > 5 && args[5].type == VAL_FUNCTION) {
            input->appdata = kmalloc(sizeof(Value));
            if (input->appdata) {
                *((Value *)input->appdata) = copy_value(args[5]);
            }
            input->on_change = PON_call_handler;
        }
        PON_child(app_data->root_comp, input);
    }

    is_dirty(TRUE);
    return (Value){.type = VAL_NUMBER, .number = (double)(uintptr_t)input};
}

static Value native_pon_read(int arg_count, Value *args) {
    if (arg_count < 1 || args[0].type != VAL_NUMBER)
        return (Value){.type = VAL_NIL};

    PON_Comp *comp = (PON_Comp *)(uintptr_t)args[0].number;
    if (!comp)
        return (Value){.type = VAL_NIL};

    if (comp->type == COMP_TEXTFIELD) {
        PON_TextField_d *data = (PON_TextField_d *)comp->data;
        if (data && data->buffer) {
            return (Value){.type = VAL_STRING, .string = strdup(data->buffer)};
        }
    }
    else if (comp->type == COMP_TEXT) {
        PON_Text_d *data = (PON_Text_d *)comp->data;
        if (data && data->str) {
            return (Value){.type = VAL_STRING, .string = strdup(data->str)};
        }
    }
    else if (comp->type == COMP_BUTTON) {
        PON_Button_d *data = (PON_Button_d *)comp->data;
        if (data && data->label) {
            return (Value){.type = VAL_STRING, .string = strdup(data->label)};
        }
    }

    return (Value){.type = VAL_NIL};
}

static void register_pon_api(Env *env) {
    int first_entry = env->count;
    env_define(env, "PON.rgb", (Value){.type = VAL_NATIVE_FN, .native = native_pon_rgb});
    env_define(env, "PON.rect", (Value){.type = VAL_NATIVE_FN, .native = native_pon_rect});
    env_define(env, "PON.text", (Value){.type = VAL_NATIVE_FN, .native = native_pon_text});
    env_define(env, "PON.label", (Value){.type = VAL_NATIVE_FN, .native = native_pon_label});
    env_define(env, "PON.setText", (Value){.type = VAL_NATIVE_FN, .native = native_pon_set_text});
    env_define(env, "PON.circle", (Value){.type = VAL_NATIVE_FN, .native = native_pon_circle});
    env_define(env, "PON.moveCircle", (Value){.type = VAL_NATIVE_FN, .native = native_pon_move_circle});
    env_define(env, "PON.moveCircles", (Value){.type = VAL_NATIVE_FN, .native = native_pon_move_circles});
    env_define(env, "PON.image", (Value){.type = VAL_NATIVE_FN, .native = native_pon_image});
    env_define(env, "PON.bitmap", (Value){.type = VAL_NATIVE_FN, .native = native_pon_bitmap});
    env_define(env, "PON.onFrame", (Value){.type = VAL_NATIVE_FN, .native = native_pon_on_frame});
    env_define(env, "PON.window", (Value){.type = VAL_NATIVE_FN, .native = native_pon_window});
    env_define(env, "PON.button", (Value){.type = VAL_NATIVE_FN, .native = native_pon_button});
    env_define(env, "PON.field", (Value){.type = VAL_NATIVE_FN, .native = native_pon_text_input});
    env_define(env, "PON.text_input", (Value){.type = VAL_NATIVE_FN, .native = native_pon_text_input});
    env_define(env, "PON.read", (Value){.type = VAL_NATIVE_FN, .native = native_pon_read});
    for (int i = first_entry; i < env->count; i++) {
        env->entries[i].is_pon_api = true;
    }
}

static BOOL baux2_get_array_index(Value object, Value index_value, int *index) {
    if (object.type != VAL_ARRAY || !object.array) {
        baux2_runtime_error("err: Array indexing requires an array.\n");
        return FALSE;
    }
    if (index_value.type != VAL_NUMBER) {
        baux2_runtime_error("err: Array index must be a number.\n");
        return FALSE;
    }
    if (index_value.number < 0 || index_value.number >= object.array->len ||
        index_value.number != (int)index_value.number) {
        baux2_runtime_error("err: Array index is out of bounds or not an integer.\n");
        return FALSE;
    }
    *index = (int)index_value.number;
    return TRUE;
}

static BOOL baux2_integer_operand(double number, int *integer) {
    const double limit = 2147483648.0;
    if (number != number || number < -limit || number >= limit)
        return FALSE;
    *integer = (int)number;
    return (double)*integer == number;
}

Value eval_expr(Expr *expr, Env *env) {
    Value val;
    val.type = VAL_NIL;

    if (expr == NULL || baux2_runtime_failed())
        return val;

    switch (expr->type) {
    case EXPR_LITERAL:
        switch (expr->literal.lit_type) {
        case LIT_NIL:
            val.type = VAL_NIL;
            break;
        case LIT_STRING:
            val.type = VAL_STRING;
            val.string = strdup(expr->literal.string);
            break;
        case LIT_BOOL:
            val.type = VAL_BOOL;
            val.boolean = expr->literal.boolean;
            break;
        case LIT_NUMBER:
            val.type = VAL_NUMBER;
            val.number = expr->literal.number;
            break;
        }
        return val;

    case EXPR_ARRAY:
    {
        Array *array = baux2_new_array(env, expr->array.count);
        if (!array) {
            baux2_runtime_error("err: Unable to allocate BAUx2 array.\n");
            return val;
        }
        for (int i = 0; i < expr->array.count; i++) {
            array->values[i] = eval_expr(expr->array.elements[i], env);
        }
        return (Value){.type = VAL_ARRAY, .array = array};
    }

    case EXPR_VAR:
        if (!env_get(env, expr->var.name, &val)) {
            char err[128];
            snprintf(err, 128, "err: Undefined variable '%.*s'.\n",
                     expr->var.name.length, expr->var.name.start);
            baux2_runtime_error(err);
        }
        return val;

    case EXPR_ASSIGN:
        val = eval_expr(expr->assign.value, env);
        if (!env_assign(env, expr->assign.name, val)) {
            char err[128];
            snprintf(err, 128, "err: Undefined variable '%.*s'.\n",
                     expr->assign.name.length, expr->assign.name.start);
            baux2_runtime_error(err);
        }
        return val;

    case EXPR_INDEX:
    {
        Value object = eval_expr(expr->index.object, env);
        Value index_value = eval_expr(expr->index.index, env);
        int index = 0;
        if (baux2_get_array_index(object, index_value, &index)) {
            val = copy_value(object.array->values[index]);
        }
        free_value(object);
        free_value(index_value);
        return val;
    }

    case EXPR_INDEX_ASSIGN:
    {
        Value object = eval_expr(expr->index_assign.object, env);
        Value index_value = eval_expr(expr->index_assign.index, env);
        Value assigned = eval_expr(expr->index_assign.value, env);
        int index = 0;
        if (baux2_get_array_index(object, index_value, &index)) {
            Value old_value = object.array->values[index];
            if (expr->index_assign.op.type != TOKEN_EQUAL) {
                if (old_value.type != VAL_NUMBER || assigned.type != VAL_NUMBER) {
                    baux2_runtime_error("err: Augmented array assignment requires numeric values.\n");
                    free_value(object);
                    free_value(index_value);
                    free_value(assigned);
                    return val;
                }
                assigned.number = (expr->index_assign.op.type == TOKEN_PLUS_EQUAL)
                                      ? old_value.number + assigned.number
                                      : old_value.number - assigned.number;
            }
            free_value(old_value);
            object.array->values[index] = copy_value(assigned);
            val = copy_value(assigned);
        }
        free_value(object);
        free_value(index_value);
        free_value(assigned);
        return val;
    }

    case EXPR_BINARY:
    {
        Value left = eval_expr(expr->binary.left, env);
        Value right = eval_expr(expr->binary.right, env);
        switch (expr->binary.op.type) {
        case TOKEN_PLUS:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                val.type = VAL_NUMBER;
                val.number = left.number + right.number;
            }
            else if (left.type == VAL_STRING || right.type == VAL_STRING) {
                char *s1 = value_to_string(left);
                char *s2 = value_to_string(right);
                val.type = VAL_STRING;
                int len = strlen(s1) + strlen(s2);
                val.string = (char *)kmalloc(len + 1);
                strcpy(val.string, s1);
                strcat(val.string, s2);
                kfree(s1);
                kfree(s2);
            } else {
                baux2_runtime_error("err: Operands for '+' must be numbers or at least one must be a string.\n");
            } break;
        case TOKEN_MINUS:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                val.type = VAL_NUMBER;
                val.number = left.number - right.number;
            } else {
                baux2_runtime_error("err: Operands for '-' must be numbers.\n");
            } break;
        case TOKEN_STAR:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                val.type = VAL_NUMBER;
                val.number = left.number * right.number;
            } else {
                baux2_runtime_error("err: Operands for '*' must be numbers.\n");
            } break;
        case TOKEN_SLASH:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                if (right.number == 0) {
                    baux2_runtime_error("err: Division by zero.\n");
                    val.type = VAL_NUMBER;
                    val.number = 0;
                } else {
                    val.type = VAL_NUMBER;
                    val.number = left.number / right.number;
                }
            } else {
                baux2_runtime_error("err: Operands for '/' must be numbers.\n");
            } break;
        case TOKEN_PERCENT:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                int dividend, divisor;
                if (!baux2_integer_operand(left.number, &dividend) ||
                    !baux2_integer_operand(right.number, &divisor)) {
                    baux2_runtime_error("err: Operands for '%' must be signed 32-bit integers.\n");
                }
                else if (divisor == 0) {
                    baux2_runtime_error("err: Modulo by zero.\n");
                    val.type = VAL_NUMBER;
                    val.number = 0;
                } else {
                    uint32 dividend_magnitude = dividend < 0
                                                    ? (uint32)(-(dividend + 1)) + 1
                                                    : (uint32)dividend;
                    uint32 divisor_magnitude = divisor < 0
                                                   ? (uint32)(-(divisor + 1)) + 1
                                                   : (uint32)divisor;
                    uint32 remainder = dividend_magnitude % divisor_magnitude;
                    val.type = VAL_NUMBER;
                    val.number = dividend < 0 ? -(double)remainder : (double)remainder;
                }
            } else {
                baux2_runtime_error("err: Operands for '%' must be signed 32-bit integers.\n");
            } break;
        case TOKEN_GREATER:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                val.type = VAL_BOOL;
                val.boolean = left.number > right.number;
            } else {
                baux2_runtime_error("err: Operands for '>' must be numbers.\n");
            } break;
        case TOKEN_GREATER_EQUAL:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                val.type = VAL_BOOL;
                val.boolean = left.number >= right.number;
            } else {
                baux2_runtime_error("err: Operands for '>=' must be numbers.\n");
            } break;
        case TOKEN_LESS:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                val.type = VAL_BOOL;
                val.boolean = left.number < right.number;
            } else {
                baux2_runtime_error("err: Operands for '<' must be numbers.\n");
            } break;
        case TOKEN_LESS_EQUAL:
            if (left.type == VAL_NUMBER && right.type == VAL_NUMBER) {
                val.type = VAL_BOOL;
                val.boolean = left.number <= right.number;
            } else {
                baux2_runtime_error("err: Operands for '<=' must be numbers.\n");
            } break;
        case TOKEN_BANG_EQUAL:
            val.type = VAL_BOOL;
            if (left.type != right.type)
                val.boolean = true;
            else if (left.type == VAL_NUMBER)
                val.boolean = left.number != right.number;
            else if (left.type == VAL_BOOL)
                val.boolean = left.boolean != right.boolean;
            else if (left.type == VAL_STRING)
                val.boolean = strcmp(left.string, right.string) != 0;
            break;
        case TOKEN_EQUAL_EQUAL:
            val.type = VAL_BOOL;
            if (left.type != right.type)
                val.boolean = false;
            else if (left.type == VAL_NUMBER)
                val.boolean = left.number == right.number;
            else if (left.type == VAL_BOOL)
                val.boolean = left.boolean == right.boolean;
            else if (left.type == VAL_STRING)
                val.boolean = strcmp(left.string, right.string) == 0;
            break;
        default:
            break;
        }
        free_value(left);
        free_value(right);
        return val;
    }

    case EXPR_UNARY:
    {
        Value right = eval_expr(expr->unary.right, env);
        if (expr->unary.op.type == TOKEN_MINUS) {
            if (right.type == VAL_NUMBER) {
                val.type = VAL_NUMBER;
                val.number = -right.number;
            } else {
                baux2_runtime_error("err: Operand for '-' must be a number.\n");
            }
        }
        else if (expr->unary.op.type == TOKEN_BANG) {
            val.type = VAL_BOOL;
            val.boolean = (right.type == VAL_NIL || (right.type == VAL_BOOL && !right.boolean));
        }
        free_value(right);
        return val;
    }

    case EXPR_CALL:
    {
        Value callee = eval_expr(expr->call.callee, env);
        Value *args = (Value *)kmalloc(sizeof(Value) * expr->call.argc);
        if (expr->call.argc > 0 && !args) {
            baux2_runtime_error("err: Unable to allocate function arguments.\n");
            free_value(callee);
            return val;
        }
        for (int i = 0; i < expr->call.argc; i++) {
            args[i] = eval_expr(expr->call.args[i], env);
        }

        Value result;
        result.type = VAL_NIL;

        if (callee.type == VAL_NATIVE_FN) {
            Env *old_native_env = g_baux2_native_env;
            g_baux2_native_env = env;
            result = callee.native(expr->call.argc, args);
            g_baux2_native_env = old_native_env;
        }
        else if (callee.type == VAL_FUNCTION) {
            result = call_RUFFIAN(callee.fn, expr->call.argc, args);
        } else {
            baux2_runtime_error("err: Can only call functions.\n");
        }

        for (int i = 0; i < expr->call.argc; i++)
            free_value(args[i]);
        kfree(args);
        free_value(callee);
        return result;
    }

    default:
        return val;
    }
}

static Env *g_baux2_block_env_pool[32];
static int g_baux2_block_env_depth = 0;

static BOOL baux2_stmt_declares_function(Stmt *stmt) {
    if (!stmt)
        return FALSE;
    switch (stmt->type) {
    case STMT_FUNCTION:
        return TRUE;
    case STMT_BLOCK:
        for (int i = 0; i < stmt->block.count; i++) {
            if (baux2_stmt_declares_function(stmt->block.statements[i]))
                return TRUE;
        }
        return FALSE;
    case STMT_IF:
        return baux2_stmt_declares_function(stmt->if_stmt.then_branch) ||
               baux2_stmt_declares_function(stmt->if_stmt.else_branch);
    case STMT_WHILE:
        return baux2_stmt_declares_function(stmt->while_stmt.body);
    case STMT_FOR_RANGE:
        return baux2_stmt_declares_function(stmt->for_range.body);
    default:
        return FALSE;
    }
}

static Env *baux2_acquire_block_env(Env *parent) {
    if (g_baux2_block_env_depth >=
        (int)(sizeof(g_baux2_block_env_pool) / sizeof(g_baux2_block_env_pool[0]))) {
        return NULL;
    }

    Env *scope = g_baux2_block_env_pool[g_baux2_block_env_depth];
    if (!scope) {
        scope = new_env(parent);
        g_baux2_block_env_pool[g_baux2_block_env_depth] = scope;
    } else {
        scope->enclosing = parent;
        env_clear(scope);
    }
    if (!scope)
        return NULL;

    g_baux2_block_env_depth++;
    return scope;
}

static void baux2_release_block_env(Env *scope) {
    if (g_baux2_block_env_depth > 0 &&
        g_baux2_block_env_pool[g_baux2_block_env_depth - 1] == scope) {
        env_clear(scope);
        scope->enclosing = NULL;
        g_baux2_block_env_depth--;
    } else {
        free_env(scope);
    }
}

void execute(Stmt *stmt, Env *env) {
    if (!stmt || env->is_returning || baux2_runtime_failed())
        return;

    switch (stmt->type) {
    case STMT_PRINT:
    {
        Value val = eval_expr(stmt->print.EXPR, env);
        char buf[256];
        if (val.type == VAL_NUMBER)
            snprintf(buf, 256, "%d\n", (int)val.number);
        else if (val.type == VAL_STRING)
            snprintf(buf, 256, "%s\n", val.string);
        else if (val.type == VAL_BOOL)
            snprintf(buf, 256, "%s\n", val.boolean ? "FLUFFY" : "FUZZY");
        else if (val.type == VAL_ARRAY)
            snprintf(buf, 256, "<array:%d>\n", val.array ? val.array->len : 0);
        else if (val.type == VAL_NIL)
            snprintf(buf, 256, "nil\n");

        BAUx2_print(buf);
        free_value(val);
        break;
    }
    case STMT_VAR:
    {
        if (!stmt->var.names || stmt->var.name_count <= 0)
            break;
        for (int i = 0; i < stmt->var.name_count; i++) {
            Value val = (Value){.type = VAL_NIL};
            if (stmt->var.initializer != NULL) {
                val = eval_expr(stmt->var.initializer, env);
            }
            char name[64];
            int len = stmt->var.names[i].length < 63 ? stmt->var.names[i].length : 63;
            memcpy(name, stmt->var.names[i].start, len);
            name[len] = '\0';
            env_define(env, name, val);
            free_value(val);
        } break;
    }
    case STMT_BLOCK:
    {
        BOOL reusable = !baux2_stmt_declares_function(stmt);
        Env *new_scope = reusable ? baux2_acquire_block_env(env) : NULL;
        if (!new_scope) {
            reusable = FALSE;
            new_scope = new_env(env);
        }
        for (int i = 0; i < stmt->block.count; i++) {
            execute(stmt->block.statements[i], new_scope);
            if (new_scope->is_returning) {
                env->is_returning = true;
                env->return_value = copy_value(new_scope->return_value);
                break;
            }
        }
        if (reusable)
            baux2_release_block_env(new_scope);
        else
            free_env(new_scope);
        break;
    }
    case STMT_IF:
    {
        Value cond = eval_expr(stmt->if_stmt.condition, env);
        bool is_true = !(cond.type == VAL_NIL || (cond.type == VAL_BOOL && !cond.boolean) || (cond.type == VAL_NUMBER && cond.number == 0));
        if (is_true) {
            execute(stmt->if_stmt.then_branch, env);
        }
        else if (stmt->if_stmt.else_branch != NULL) {
            execute(stmt->if_stmt.else_branch, env);
        }
        free_value(cond);
        break;
    }
    case STMT_WHILE:
    {
        int iterations = 0;
        const int MAX_ITERATIONS = 10000;
        for (;;) {
            if (iterations++ > MAX_ITERATIONS) {
                baux2_runtime_error("err: Loop exceeded maximum iterations (10000).\n");
                break;
            }
            Value cond = eval_expr(stmt->while_stmt.condition, env);
            bool is_true = !(cond.type == VAL_NIL || (cond.type == VAL_BOOL && !cond.boolean) || (cond.type == VAL_NUMBER && cond.number == 0));
            if (!is_true) {
                free_value(cond);
                break;
            }
            execute(stmt->while_stmt.body, env);
            free_value(cond);
            if (env->is_returning || baux2_runtime_failed())
                break;
        } break;
    }
    case STMT_FOR_RANGE:
    {
        Value val = eval_expr(stmt->for_range.count_expr, env);
        if (val.type != VAL_NUMBER) {
            baux2_runtime_error("err: PONDE loop count must be a number.\n");
            free_value(val);
            break;
        }
        int count = (int)val.number;
        if (count > 10000)
            count = 10000;
        for (int i = 0; i < count; i++) {
            execute(stmt->for_range.body, env);
            if (env->is_returning || baux2_runtime_failed())
                break;
        }
        free_value(val);
        break;
    }
    case STMT_FUNCTION:
    {
        Function *fn = (Function *)kmalloc(sizeof(Function));
        fn->name = stmt->function.name;
        fn->params = stmt->function.params;
        fn->param_count = stmt->function.param_count;
        fn->body = stmt->function.body;
        fn->body_count = stmt->function.body_count;
        fn->closure = env;

        Value val;
        val.type = VAL_FUNCTION;
        val.fn = fn;

        char name[64];
        int len = fn->name.length < 63 ? fn->name.length : 63;
        memcpy(name, fn->name.start, len);
        name[len] = '\0';
        env_define(env, name, val);
        break;
    }
    case STMT_RETURN:
    {
        Value value = (Value){.type = VAL_NIL};
        if (stmt->return_stmt.value != NULL) {
            value = eval_expr(stmt->return_stmt.value, env);
        }
        env->is_returning = true;
        env->return_value = value;
        break;
    }
    case STMT_PANIC:
    {
        Value val = eval_expr(stmt->panic_stmt.message, env);
        char *msg = "BAUx2 Panic!";
        if (val.type == VAL_STRING)
            msg = val.string;
        panic(msg);
        free_value(val);
        break;
    }
    case STMT_EXPR:
    {
        Value val = eval_expr(stmt->expr.EXPR, env);
        free_value(val);
        break;
    }
    case STMT_IMPORT:
    {
        char name[64];
        int len = stmt->import_stmt.name.length < 63 ? stmt->import_stmt.name.length : 63;
        memcpy(name, stmt->import_stmt.name.start, len);
        name[len] = '\0';

        if (strcmp(name, "PON") == 0) {
            register_pon_api(env);
        }
        else {
            char err[128];
            snprintf(err, 128, "err: Unknown library '%s'.\n", name);
            baux2_runtime_error(err);
        } break;
    }
    default:
        break;
    }
}

static void define_builtin(Env *env, const char *name, Native native) {
    int index = env->count;
    env_define(env, name, (Value){.type = VAL_NATIVE_FN, .native = native});
    if (env->count > index)
        env->entries[index].ghost = true;
}

Env *interpret(Stmt **statements, int count) {
    Env *globals = new_env(NULL);
    define_builtin(globals, "BAUBAU", native_array);
    define_builtin(globals, "LEN", native_length);
    define_builtin(globals, "ARRAY", native_array);
    define_builtin(globals, "LENGTH", native_length);
    for (int i = 0; i < count; i++) {
        if (baux2_runtime_failed()) break;
        execute(statements[i], globals);
    }
    return globals;
}