#include "apps/Casefiles.h"
#include "apps/Novella.h"
#include "apps/WAHtercolour.h"
#include "apps/CLPlayer.h"
#include "apps/CLStudio.h"
#include "procsys.h"
#include "gui.h"
#include "pon.h"
#include "string.h"
#include "graphics.h"
#include "console.h"
#include "serial.h"
#include "kheap.h"
#include "vesa.h"
#include "fat32.h"
#include "bmp.h"
#include "kronii.h"
#include "misc/config.h"

#define WIN_BORDER 2
#define TITLEBAR_H 20
#define BUTTON_HEIGHT 28
#define SCROLLBAR_WIDTH 12
#define PREVIEW_WIDTH 190
#define DIALOG_WIDTH 280
#define DIALOG_HEIGHT 140

enum { B_OPEN, B_REFRESH, B_UP, B_NEWFILE, B_NEWDIR, B_SHRED, BUTTON_COUNT };

#define COLOR_BG_DARK RGB(28, 20, 12)
#define COLOR_BG_MEDIUM RGB(42, 32, 22)
#define COLOR_BG_LIGHT RGB(58, 46, 32)
#define COLOR_BG_ELEVATED RGB(72, 58, 40)
#define ACCENT_MAIN RGB(210, 170, 95)
#define ACCENT_SEC RGB(160, 120, 70)
#define COLOR_ACCENT_HOVER RGB(230, 190, 120)
#define TEXT_COL_1 RGB(245, 235, 220)
#define TEXT_COL_2 RGB(210, 190, 160)
#define COLOR_TEXT_MUTED RGB(150, 130, 110)
#define BORDER_COL RGB(50, 50, 58)
#define COLOR_SELECTION RGB(237, 197, 96)
#define COLOR_SELECTION_BG RGB(50, 46, 35)
#define COLOR_SCROLLBAR_TRACK RGB(28, 28, 32)
#define COLOR_SCROLLBAR_THUMB RGB(60, 60, 68)
#define COLOR_SCROLLBAR_HOVER RGB(80, 80, 90)
#define COLOR_DELETE_BTN RGB(180, 60, 60)
#define COLOR_DELETE_HOVER RGB(200, 80, 80)
#define COLOR_DISABLED RGB(50, 42, 40)
#define COLOR_OPEN_BTN RGB(171, 114, 22)

typedef enum {
    DIALOG_MODE_NONE,
    DIALOG_MODE_NEW_FILE,
    DIALOG_MODE_NEW_DIR
} DialogMode;

typedef struct {
    int y_offset;
    int max_y_offset;
    int content_height;
    int view_height;
    
    BOOL is_dragging;
    int drag_start_y;
    int drag_start_y_ofs;
    BOOL is_hovered;

    int bar_x, bar_y, bar_w, bar_h;
    int thumb_x, thumb_y, thumb_width, thumb_height;
} ScrollView;

typedef struct {
    FAT_DirList* dir_list;
    int selected_file_index;
    Bitmap* preview_bmp;
    Bitmap* pebble_icon;
    char** pebble_names;

    PON_Comp* root;
    PON_Comp* view;
    PON_Comp* btn[BUTTON_COUNT];
    PON_Comp* dialog;
    PON_Comp* dialog_label;
    PON_Comp* dialog_input;
    DialogMode dialog_mode;
    BOOL consume_click;

    ScrollView scroll_view;

    uint32 current_cluster;
    char current_path[256];

    //double click (scuffed)
    uint32 last_click_ticks;
    int last_click_index;
} CasefilesData;

#define CB_ARGS PON_Comp* comp __attribute__((unused)), int rx __attribute__((unused)), int ry __attribute__((unused))

static void on_open(CB_ARGS);
static void on_refresh(CB_ARGS);
static void on_up(CB_ARGS);
static void on_new_file(CB_ARGS);
static void on_new_dir(CB_ARGS);
static void on_shred(CB_ARGS);
static void cf_view(PON_Comp* comp, int ax, int ay);
void cf_on_key_press(Window* win, unsigned int key);

static CasefilesData* cf_appdata(Window** out) {
    Window* win = get_active_win();
    if (out) *out = win;
    return (CasefilesData*)get_process(win->pid)->data;
}

static void build_path(const CasefilesData* app_data, const char* name, char* out) {
    strcpy(out, app_data->current_path);
    if (out[strlen(out)-1] != '/') strcat(out, "/");
    strcat(out, name);
}

void rrect_outline(int x, int y, int width, int height, uint32 color) {
    rect(x + 1, y, width - 2, 1, color);
    rect(x + 1, y + height - 1, width - 2, 1, color);
    
    rect(x, y + 1, 1, height - 2, color);
    rect(x + width - 1, y + 1, 1, height - 2, color);
}

void free_cf_previews(CasefilesData* app_data) {
    if (app_data && app_data->preview_bmp) {
        free_bmp(app_data->preview_bmp);
        app_data->preview_bmp = NULL;
    }
}

static const struct { const char* label; event_cb_t act; uint32 bg, hover; } cf_specs[BUTTON_COUNT] = {
    [B_OPEN] = { "OPEN", on_open, COLOR_OPEN_BTN, COLOR_ACCENT_HOVER },
    [B_REFRESH] = { "REFRESH", on_refresh, COLOR_BG_ELEVATED, COLOR_ACCENT_HOVER },
    [B_UP] = { "UP", on_up, COLOR_BG_ELEVATED, COLOR_ACCENT_HOVER },
    [B_NEWFILE] = { "NEW FILE", on_new_file, COLOR_BG_ELEVATED, ACCENT_SEC },
    [B_NEWDIR] = { "NEW FOLDER", on_new_dir, COLOR_BG_ELEVATED, ACCENT_SEC },
    [B_SHRED] = { "shred", on_shred, COLOR_DELETE_BTN,  COLOR_DELETE_HOVER },
};

static BOOL cmp_dirstream(const char* path, const char* indir) {
    if (!path || !indir) return FALSE;
    size_t prefix_len = strlen(indir);
    return strlen(path) >= prefix_len && strncasecmp(path, indir, prefix_len) == 0 &&
           (path[prefix_len] == '\0' || path[prefix_len] == '/');
}

static BOOL cybersecurity100(const CasefilesData* a, const FAT_FileEntry* e) {
    if (cmp_dirstream(a->current_path, "/SYSTEM")) return TRUE;
    if (!e) return FALSE;
    char path[512];
    build_path(a, e->name, path);
    return cmp_dirstream(path, "/SYSTEM");
}

static void cf_enable(CasefilesData* a, int slot, BOOL on) {
    PON_Comp* b = a->btn[slot];
    PON_Button_d* d = (PON_Button_d*)b->data;
    b->enabled = on;
    d->bg_color = on ? cf_specs[slot].bg : COLOR_DISABLED;
    d->hover_color = on ? cf_specs[slot].hover : COLOR_DISABLED;
    d->text_color = on ? TEXT_COL_1 : COLOR_TEXT_MUTED;
}

static void cf_sync_btns(CasefilesData* a) {
    if (!a->btn[B_OPEN]) return;
    BOOL ok = FALSE;
    FAT_FileEntry* e = (a->selected_file_index >= 0) ? &a->dir_list->entries[a->selected_file_index] : NULL;
    if (e) {
        char* ext = strrchr(e->name, '.');
        ok = (e->attributes & 0x10) || (ext && (
            strcmp(ext, ".TXT") == 0 || strcmp(ext, ".txt") == 0 ||
            strcmp(ext, ".jdon") == 0 || strcmp(ext, ".JDON") == 0 ||
            strcmp(ext, ".bx2") == 0 || strcmp(ext, ".BX2") == 0 ||
            strcmp(ext, ".bmp") == 0 || strcmp(ext, ".wah") == 0 || strcmp(ext, ".png") == 0 ||
            strcmp(ext, ".WAV") == 0 || strcmp(ext, ".wav") == 0 ||
            strcmp(ext, ".MP3") == 0 || strcmp(ext, ".mp3") == 0 ||
            strcmp(ext, ".RYS") == 0 || strcmp(ext, ".rys") == 0));
    }
    cf_enable(a, B_OPEN, ok);
    cf_enable(a, B_SHRED, e && !cybersecurity100(a, e));
}

void cf_refresh_dirs(CasefilesData* app_data) {
    if (app_data->dir_list) {
        if (app_data->pebble_names) {
            for (uint32 i = 0; i < app_data->dir_list->count; i++) {
                if (app_data->pebble_names[i]) kfree(app_data->pebble_names[i]);
            }
            kfree(app_data->pebble_names);
            app_data->pebble_names = NULL;
        }
        if (app_data->dir_list->entries) {
            kfree(app_data->dir_list->entries);
        }
        kfree(app_data->dir_list);
    }
    app_data->dir_list = fat_get_dir_ls(app_data->current_cluster);
    app_data->selected_file_index = -1;
    
    if (app_data->dir_list && app_data->dir_list->count > 0) {
        app_data->pebble_names = (char**)kmalloc(sizeof(char*) * app_data->dir_list->count);
        memset(app_data->pebble_names, 0, sizeof(char*) * app_data->dir_list->count);
        
        for (uint32 i = 0; i < app_data->dir_list->count; i++) {
            FAT_FileEntry* entry = &app_data->dir_list->entries[i];
            if ((entry->attributes & 0x10) && 
                (strstr(entry->name, ".pebble") != NULL || strstr(entry->name, ".PEBBLE") != NULL)) {
                
                char manifest_path[512];
                build_path(app_data, entry->name, manifest_path);
                strcat(manifest_path, "/manifest.jdon");
                
                char* content = fat_read_file(manifest_path);
                if (content) {
                    app_data->pebble_names[i] = jdon_get_field(content, "name");
                    kfree(content);
                }
            }
        }
    }

    free_cf_previews(app_data);
    cf_sync_btns(app_data);
    is_dirty(TRUE);
}

void navigate_to(CasefilesData* app_data, uint32 cluster, const char* name) {
    if (cluster == 0) cluster = 2;
    app_data->current_cluster = cluster;
    
    if (cluster == 2) {
        strcpy(app_data->current_path, "/");
    } else if (name) {
        if (strcmp(name, "..") == 0) {
            char* last_slash = strrchr(app_data->current_path, '/');
            if (last_slash == app_data->current_path) {
                app_data->current_path[1] = '\0';
            } else if (last_slash) {
                *last_slash = '\0';
            }
        } else if (strcmp(name, ".") != 0) {
            if (app_data->current_path[strlen(app_data->current_path)-1] != '/') {
                strcat(app_data->current_path, "/");
            }
            strcat(app_data->current_path, name);
        }
    }
    
    app_data->scroll_view.y_offset = 0;
    cf_refresh_dirs(app_data);
}

static void on_open(CB_ARGS) {
    CasefilesData* app_data = cf_appdata(NULL);
    if (app_data->selected_file_index >= 0) {
        FAT_FileEntry* entry = &app_data->dir_list->entries[app_data->selected_file_index];
        char path[512];
        build_path(app_data, entry->name, path);

        if (entry->attributes & 0x10) {
            if (strstr(entry->name, ".pebble") != NULL || strstr(entry->name, ".PEBBLE") != NULL) {
                launch_program(path);
            } else {
                navigate_to(app_data, entry->cluster, entry->name);
            }
        } else {
            char* ext = strrchr(entry->name, '.');
            if (ext) {
                if (strcmp(ext, ".TXT") == 0 || strcmp(ext, ".txt") == 0 ||
                    strcmp(ext, ".jdon") == 0 || strcmp(ext, ".JDON") == 0) {
                    launch_Novella(path, 0);
                } else if (strcmp(ext, ".BX2") == 0 || strcmp(ext, ".bx2") == 0) {
                    launch_Novella(path, FLAG_BAUBAU);
                } else if (strcmp(ext, ".bmp") == 0 || strcmp(ext, ".wah") == 0 || strcmp(ext, ".png") == 0 || strcmp(ext, ".BMP") == 0 || strcmp(ext, ".WAH") == 0 || strcmp(ext, ".PNG") == 0) {
                    launch_WAHtercolour(path);
                } else if (strcmp(ext, ".WAV") == 0 || strcmp(ext, ".wav") == 0 || strcmp(ext, ".MP3") == 0 || strcmp(ext, ".mp3") == 0) {
                    launch_CLPlayer(path);
                } else if (strcmp(ext, ".RYS") == 0 || strcmp(ext, ".rys") == 0) {
                    launch_CLStudio(path);
                }
            }
        }
    }
}

static void on_up(CB_ARGS) {
    CasefilesData* app_data = cf_appdata(NULL);

    if (app_data->current_cluster != 2) {
        for (uint32 i = 0; i < app_data->dir_list->count; i++) {
            if (strcmp(app_data->dir_list->entries[i].name, "..") == 0) {
                navigate_to(app_data, app_data->dir_list->entries[i].cluster, "..");
                return;
            }
        }
        navigate_to(app_data, 2, NULL);
    }
}

static void on_refresh(CB_ARGS) {
    cf_refresh_dirs(cf_appdata(NULL));
}

static void on_shred(CB_ARGS) {
    CasefilesData* app_data = cf_appdata(NULL);
    if (app_data->selected_file_index == -1) return;
    FAT_FileEntry* entry = &app_data->dir_list->entries[app_data->selected_file_index];
    if (!cybersecurity100(app_data, entry)) {
        char path[512];
        build_path(app_data, entry->name, path);
        fat_delete_file(path);
        kprint("deleted %s\n", path);
        cf_refresh_dirs(app_data);
    }
}

static void update_scroll(CasefilesData* app_data, int list_width, int list_height) {
    ScrollView* sv = &app_data->scroll_view;
    sv->view_height = list_height - 36 - 32;
    
    int line_height = 20;
    sv->content_height = app_data->dir_list->count * line_height;
    sv->max_y_offset = (sv->content_height > sv->view_height) ? (sv->content_height - sv->view_height) : 0;
    
    if (sv->y_offset > sv->max_y_offset) {
        sv->y_offset = sv->max_y_offset;
    }
    
    int up_btn_reserved = 36;
    sv->bar_x = list_width - SCROLLBAR_WIDTH - 8;
    sv->bar_y = 8;
    sv->bar_w = SCROLLBAR_WIDTH;
    sv->bar_h = list_height - sv->bar_y - up_btn_reserved;

    if (sv->content_height > 0) {
        sv->thumb_height = (sv->bar_h * sv->view_height) / sv->content_height;
        if (sv->thumb_height < 30) sv->thumb_height = 30;
        if (sv->thumb_height > sv->bar_h) sv->thumb_height = sv->bar_h;
    } else {
        sv->thumb_height = sv->bar_h;
    }
    
    sv->thumb_y = sv->max_y_offset > 0
                ? sv->bar_y + (sv->y_offset * (sv->bar_h - sv->thumb_height)) / sv->max_y_offset
                : sv->bar_y;
    sv->thumb_x = sv->bar_x;
    sv->thumb_width = sv->bar_w;
}

static void close_dlg(Window* win, CasefilesData* app_data) {
    app_data->dialog_mode = DIALOG_MODE_NONE;
    app_data->dialog->visible = FALSE;
    app_data->consume_click = TRUE;
    win->on_key_press = NULL;
    is_dirty(TRUE);
}

static void on_dlg_cancel(CB_ARGS) {
    Window* win;
    CasefilesData* app_data = cf_appdata(&win);
    close_dlg(win, app_data);
}

static void on_dlg_ok(CB_ARGS) {
    Window* win;
    CasefilesData* app_data = cf_appdata(&win);
    PON_TextField_d* input = (PON_TextField_d*)app_data->dialog_input->data;

    if (input->buffer && input->buffer[0]) {
        char path[512];
        build_path(app_data, input->buffer, path);
        if (app_data->dialog_mode == DIALOG_MODE_NEW_FILE) fat_create_file(path);
        else fat_create_dir(path);
        cf_refresh_dirs(app_data);
    }
    close_dlg(win, app_data);
}

static void open_dlg(DialogMode mode) {
    Window* win;
    CasefilesData* app_data = cf_appdata(&win);
    BOOL is_file = (mode == DIALOG_MODE_NEW_FILE);

    PON_Dialog_d* dlg = (PON_Dialog_d*)app_data->dialog->data;
    if (dlg->title) kfree(dlg->title);
    dlg->title = strdup(is_file ? "create a file" : "create a folder");
    update_str(app_data->dialog_label, is_file ? "file name:" : "folder name:");

    PON_TextField_d* input = (PON_TextField_d*)app_data->dialog_input->data;
    input->buffer[0] = '\0';
    input->cursor_pos = 0;

    app_data->dialog_mode = mode;
    app_data->dialog->visible = TRUE;
    app_data->dialog_input->focused = TRUE;
    win->on_key_press = cf_on_key_press;
    is_dirty(TRUE);
}

static void on_new_file(CB_ARGS) { open_dlg(DIALOG_MODE_NEW_FILE); }
static void on_new_dir(CB_ARGS) { open_dlg(DIALOG_MODE_NEW_DIR); }

static void cf_dlg(PON_Comp* comp, int ax, int ay) {
    PON_Dialog_d* d = (PON_Dialog_d*)comp->data;
    int w = comp->width, h = comp->height;

    rect(ax + 3, ay + 3, w, h, RGB(8, 8, 10));
    rect(ax, ay, w, h, COLOR_BG_ELEVATED);
    rrect_outline(ax, ay, w, h, ACCENT_SEC);

    rect(ax + 1, ay + 1, w - 2, 35, COLOR_BG_LIGHT);
    rect(ax + 1, ay + 1, 4, 35, ACCENT_MAIN);
    if (d->title) text(d->title, ax + 15, ay + 12, TEXT_COL_1, FONT_DEFAULT, FALSE);
}

static BOOL cf_build_ui(CasefilesData* a, int pid) {
    a->root = PANEL(0, 0, 0, 0, COLOR_BG_DARK);
    a->view = PON_summon(COMP_GENERIC, 0, 0, 0, 0);
    if (!a->root || !a->view) return FALSE;
    a->view->draw = cf_view;
    a->view->appdata = (void*)pid;
    PON_child(a->root, a->view);

    for (int i = 0; i < BUTTON_COUNT; i++) {
        PON_Comp* b = a->btn[i] = BUTTON(0, 0, 0, 0, cf_specs[i].label, cf_specs[i].act);
        if (!b) return FALSE;
        PON_Button_d* d = (PON_Button_d*)b->data;
        d->bg_color = cf_specs[i].bg;
        d->hover_color = cf_specs[i].hover;
        d->text_color = TEXT_COL_1;
        PON_child(a->root, b);
    }

    a->dialog = DIALOG(DIALOG_WIDTH, DIALOG_HEIGHT, "create a file");
    a->dialog_label = TEXT(20, 50, "filename:", TEXT_COL_2);
    a->dialog_input = TEXTFIELD(20, 68, DIALOG_WIDTH - 40, 26, MAX_FILENAME_LEN);
    PON_Comp* cancel = BUTTON(20, DIALOG_HEIGHT - 38, 80, 26, "CANCEL", on_dlg_cancel);
    PON_Comp* ok = BUTTON(DIALOG_WIDTH - 100, DIALOG_HEIGHT - 38, 80, 26, "CREATE", on_dlg_ok);
    if (!a->dialog || !a->dialog_label || !a->dialog_input || !cancel || !ok) return FALSE;

    PON_TextField_d* in = (PON_TextField_d*)a->dialog_input->data;
    in->bg_color = COLOR_BG_DARK;
    in->text_color = TEXT_COL_1;
    PON_Button_d* c = (PON_Button_d*)cancel->data;
    c->bg_color = COLOR_BG_LIGHT;
    c->hover_color = COLOR_BG_ELEVATED;
    c->text_color = TEXT_COL_2;
    PON_Button_d* o = (PON_Button_d*)ok->data;
    o->bg_color = ACCENT_SEC;
    o->hover_color = ACCENT_MAIN;
    o->text_color = COLOR_BG_DARK;

    a->dialog->visible = FALSE;
    a->dialog->draw = cf_dlg;
    PON_child(a->dialog, a->dialog_label);
    PON_child(a->dialog, a->dialog_input);
    PON_child(a->dialog, cancel);
    PON_child(a->dialog, ok);
    PON_child(a->root, a->dialog);

    cf_sync_btns(a);
    return TRUE;
}

static void cf_layout(CasefilesData* a, Window* win) {
    int w = win->width - (2 * WIN_BORDER);
    int h = win->height - TITLEBAR_H - (2 * WIN_BORDER);
    int px = w - PREVIEW_WIDTH - 8 + 12;
    int by = 12 + 24 + (PREVIEW_WIDTH - 24) + 6;

    a->root->width = a->view->width = w;
    a->root->height = a->view->height = h;

    for (int i = 0, row = 0; i < BUTTON_COUNT; i++) {
        PON_Comp* b = a->btn[i];
        if (i == B_REFRESH) { b->x = w - PREVIEW_WIDTH - 52 - 91; b->y = h - 32; b->width = 88; b->height = 24; continue; }
        if (i == B_UP) { b->x = w - PREVIEW_WIDTH - 52; b->y = h - 32; b->width = 36; b->height = 24; continue; }
        b->x = px;
        b->y = by + (row++ * (BUTTON_HEIGHT + 2));
        b->width = PREVIEW_WIDTH - 24;
        b->height = BUTTON_HEIGHT;
    }

    a->dialog->x = (w - DIALOG_WIDTH) / 2;
    a->dialog->y = (h - DIALOG_HEIGHT) / 2;
}

static void cf_view(PON_Comp* comp, int content_x, int content_y) {
    Process* p = get_process((int)comp->appdata);
    if (!p || !p->data) return;
    CasefilesData* app_data = (CasefilesData*)p->data;
    if (!app_data->dir_list) return;

    int content_width = comp->width;
    int content_height = comp->height;

    int list_width = content_width - PREVIEW_WIDTH - 8;
    int list_height = content_height;

    rect(content_x + 4, content_y + 4, list_width - 8, list_height - 8, COLOR_BG_MEDIUM);
    rrect_outline(content_x + 4, content_y + 4, list_width - 8, list_height - 8, BORDER_COL);

    int preview_x = content_x + list_width;
    rect(preview_x + 4, content_y + 4, PREVIEW_WIDTH - 8, list_height - 8, COLOR_BG_ELEVATED);
    rrect_outline(preview_x + 4, content_y + 4, PREVIEW_WIDTH - 8, list_height - 8, BORDER_COL);

    char path_label[300] = "> ";
    strcat(path_label, app_data->current_path);
    text(path_label, content_x + 12, content_y + 8, TEXT_COL_2, FONT_DEFAULT, FALSE);

    int line_height = 20;
    int list_area_x = content_x + 8;
    int list_area_width = list_width - SCROLLBAR_WIDTH - 24;

    update_scroll(app_data, list_width, list_height);
    int start_y = content_y + 36 - app_data->scroll_view.y_offset;
    for (uint32 i = 0; i < app_data->dir_list->count; i++) {
        int current_y = start_y + (i * line_height);
        if (current_y + line_height - 10 < content_y + 32 || current_y > content_y + list_height - 32) {
            continue;
        }

        FAT_FileEntry* entry = &app_data->dir_list->entries[i];
        uint32 text_color = TEXT_COL_1;
        uint32 icon_color = COLOR_TEXT_MUTED;

        if (i == (uint32)app_data->selected_file_index) {
            rect(list_area_x, current_y - 2, list_area_width, line_height - 2, COLOR_SELECTION_BG);
            rect(list_area_x, current_y - 2, 3, line_height - 2, ACCENT_MAIN);
            text_color = COLOR_SELECTION;
        }

        BOOL is_pebble = FALSE;
        if (entry->attributes & 0x10) {
            is_pebble = (strstr(entry->name, ".pebble") != NULL || strstr(entry->name, ".PEBBLE") != NULL);
        }

        if (is_pebble && app_data->pebble_icon) {
            draw_objbmp(app_data->pebble_icon, list_area_x + 12, current_y - 1, 16, 16);
            char* display_name = (app_data->pebble_names && app_data->pebble_names[i]) ? app_data->pebble_names[i] : entry->name;
            text(display_name, list_area_x + 38, current_y - 2, text_color, FONT_DEFAULT, FALSE);
        } else if (entry->attributes & 0x10) {
            text_color = (i == (uint32)app_data->selected_file_index) ? COLOR_ACCENT_HOVER : ACCENT_SEC;
            icon_color = text_color;
            text("[d]", list_area_x + 8, current_y, icon_color, FONT_DEFAULT, TRUE); // TODO: replace this bs with icons
            text(entry->name, list_area_x + 38, current_y - 2, text_color, FONT_DEFAULT, FALSE);
        } else {
            text("[f]", list_area_x + 8, current_y, icon_color, FONT_DEFAULT, TRUE);
            text(entry->name, list_area_x + 38, current_y - 2, text_color, FONT_DEFAULT, FALSE);
        }
    }
    
    ScrollView* sv = &app_data->scroll_view;

    rect(content_x + sv->bar_x, content_y + sv->bar_y, sv->bar_w, sv->bar_h, COLOR_SCROLLBAR_TRACK);
    
    uint32 thumb_color = sv->is_hovered ? COLOR_SCROLLBAR_HOVER : COLOR_SCROLLBAR_THUMB;
    rect(content_x + sv->thumb_x + 2, content_y + sv->thumb_y + 2, sv->thumb_width - 4, sv->thumb_height - 4, thumb_color);

    int preview_content_x = preview_x + 12;
    int preview_content_y = content_y + 12;
    
    char fn_display[MAX_FILENAME_LEN + 1];
    if (app_data->selected_file_index >= 0 && (uint32)app_data->selected_file_index < app_data->dir_list->count) {
        if (app_data->pebble_names && app_data->pebble_names[app_data->selected_file_index]) {
            strncpy(fn_display, app_data->pebble_names[app_data->selected_file_index], MAX_FILENAME_LEN);
        } else {
            FAT_FileEntry* entry = &app_data->dir_list->entries[app_data->selected_file_index];
            strncpy(fn_display, entry->name, MAX_FILENAME_LEN);
            char* dot = strrchr(fn_display, '.');
            if (dot) *dot = '\0';
        }
        fn_display[MAX_FILENAME_LEN] = '\0';
    } else {
        strcpy(fn_display, "PREVIEW");
    }

    text(fn_display, preview_content_x, preview_content_y, TEXT_COL_2, FONT_DEFAULT, TRUE);
    
    int preview_img_y = preview_content_y + 24;
    int preview_img_size = PREVIEW_WIDTH - 24;
    
    if (app_data->preview_bmp) {
        int bmp_w = app_data->preview_bmp->width;
        int bmp_h = app_data->preview_bmp->height;
        int target_w = bmp_w;
        int target_h = bmp_h;

        // scale
        if (target_w > preview_img_size || target_h > preview_img_size) {
            if (bmp_w > bmp_h) {
                target_w = preview_img_size;
                target_h = (bmp_h * preview_img_size) / bmp_w;
            } else {
                target_h = preview_img_size;
                target_w = (bmp_w * preview_img_size) / bmp_h;
            }
        }

        int draw_x = preview_content_x + (preview_img_size - target_w) / 2;
        int draw_y = preview_img_y + (preview_img_size - target_h) / 2;

        rect(preview_content_x, preview_img_y, preview_img_size, preview_img_size, COLOR_BG_DARK);
        draw_objbmp(app_data->preview_bmp, draw_x, draw_y, target_w, target_h);
        rrect_outline(preview_content_x, preview_img_y, preview_img_size, preview_img_size, BORDER_COL);
    } else {
        rect(preview_content_x, preview_img_y, preview_img_size, preview_img_size, COLOR_BG_DARK);
        rrect_outline(preview_content_x, preview_img_y, preview_img_size, preview_img_size, BORDER_COL);
        
        text("no preview", preview_content_x + 28, preview_img_y + preview_img_size / 2 - 6, COLOR_TEXT_MUTED, FONT_DEFAULT, FALSE);
    }

    rect(content_x + 5, content_y + list_height - 34, list_width - 10, 28, ACCENT_SEC);
}


static void render_Casefiles(Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    CasefilesData* app_data = (CasefilesData*)p->data;
    if (!app_data->root) return;

    cf_layout(app_data, win);
    PON_render(app_data->root, win->x + WIN_BORDER, win->y + TITLEBAR_H + WIN_BORDER);
}

void preview(CasefilesData* app_data) {
    free_cf_previews(app_data);
    if (app_data->selected_file_index < 0 || (uint32)app_data->selected_file_index >= app_data->dir_list->count) {
        return;
    }

    FAT_FileEntry* entry = &app_data->dir_list->entries[app_data->selected_file_index];
    char* ext = strrchr(entry->name, '.');
    if (ext && ((strcmp(ext, ".BMP") == 0 || strcmp(ext, ".bmp") == 0) ||
                (strcmp(ext, ".WAH") == 0 || strcmp(ext, ".wah") == 0) ||
                (strcmp(ext, ".PNG") == 0 || strcmp(ext, ".png") == 0) ||
                (strcmp(ext, ".RYS") == 0 || strcmp(ext, ".rys") == 0))) {
        char path[512];
        build_path(app_data, entry->name, path);
        if (strcmp(ext, ".BMP") == 0 || strcmp(ext, ".bmp") == 0) {
            app_data->preview_bmp = load_bmp(path);
        } else if (strcmp(ext, ".WAH") == 0 || strcmp(ext, ".wah") == 0) {
            app_data->preview_bmp = load_wah(path);
        } else if (strcmp(ext, ".PNG") == 0 || strcmp(ext, ".png") == 0){
            app_data->preview_bmp = load_png(path);
        } else {
            app_data->preview_bmp = NULL;
        }
    }
}

void cf_on_click(Window* win, int click_x, int click_y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    CasefilesData* app_data = (CasefilesData*)p->data;
    if (app_data->dialog_mode != DIALOG_MODE_NONE) return;
    if (app_data->consume_click) { app_data->consume_click = FALSE; return; }

    int list_width = win->width - (2 * WIN_BORDER) - PREVIEW_WIDTH - 8;
    int list_bottom = win->height - TITLEBAR_H - (2 * WIN_BORDER) - 32;
    int y_in_list = click_y - 36;
    if (click_x >= list_width - SCROLLBAR_WIDTH - 16 || y_in_list < 0 || click_y >= list_bottom) return;

    int line_height = 20;
    int clicked_line_index = (y_in_list + app_data->scroll_view.y_offset) / line_height;
    if (clicked_line_index < 0 || (uint32)clicked_line_index >= app_data->dir_list->count) return;

    uint32 current_ticks = timer_ticks;
    if (clicked_line_index == app_data->last_click_index &&
        (current_ticks - app_data->last_click_ticks) < 20) {
        app_data->selected_file_index = clicked_line_index;
        on_open(NULL, 0, 0);
        app_data->last_click_ticks = 0;
        return;
    }

    app_data->last_click_index = clicked_line_index;
    app_data->last_click_ticks = current_ticks;
    app_data->selected_file_index = clicked_line_index;
    cf_sync_btns(app_data);
    preview(app_data);
    is_dirty(TRUE);
}

static void cf_update_PON(Window* win, CasefilesData* app_data, int x, int y, PON_MouseEvent ev) {
    if (handle_mouse(app_data->root, win->x + WIN_BORDER,
                     win->y + TITLEBAR_H + WIN_BORDER,
                     win->x + WIN_BORDER + x,
                     win->y + TITLEBAR_H + WIN_BORDER + y, ev)) {
        is_dirty(TRUE);
    }
}

void cf_on_mouse_down(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    CasefilesData* app_data = (CasefilesData*)p->data;
    app_data->consume_click = FALSE;

    ScrollView* sv = &app_data->scroll_view;
    if (x >= sv->thumb_x && x < sv->thumb_x + sv->thumb_width &&
        y >= sv->thumb_y && y < sv->thumb_y + sv->thumb_height) {
        
        sv->is_dragging = TRUE;
        sv->drag_start_y = y;
        sv->drag_start_y_ofs = sv->y_offset;
    }
    cf_update_PON(win, app_data, x, y, PON_MOUSE_DOWN);
}

void cf_on_mouse_up(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    CasefilesData* app_data = (CasefilesData*)p->data;
    app_data->scroll_view.is_dragging = FALSE;
    cf_update_PON(win, app_data, x, y, PON_MOUSE_UP);
}

void cf_on_mouse_move(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    CasefilesData* app_data = (CasefilesData*)p->data;
    ScrollView* sv = &app_data->scroll_view;
    
    BOOL was_hovered = sv->is_hovered;
    sv->is_hovered = (x >= sv->thumb_x && x < sv->thumb_x + sv->thumb_width &&
                      y >= sv->thumb_y && y < sv->thumb_y + sv->thumb_height);
    
    if (was_hovered != sv->is_hovered) is_dirty(TRUE);

    if (sv->is_dragging) {
        int dy = y - sv->drag_start_y;
        int thumb_travel = sv->bar_h - sv->thumb_height;
        int offset_delta = (thumb_travel > 0) ? (dy * sv->max_y_offset) / thumb_travel : 0;
        sv->y_offset = sv->drag_start_y_ofs + offset_delta;

        if (sv->y_offset < 0) sv->y_offset = 0;
        if (sv->y_offset > sv->max_y_offset) sv->y_offset = sv->max_y_offset;
        
        is_dirty(TRUE);
    }

    cf_update_PON(win, app_data, x, y, PON_MOUSE_MOVE);
}

void cf_on_scroll(Window* win, int delta) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;

    ScrollView* sv = &((CasefilesData*)p->data)->scroll_view;
    sv->y_offset += delta * 20;
    if (sv->y_offset < 0) sv->y_offset = 0;
    if (sv->y_offset > sv->max_y_offset) sv->y_offset = sv->max_y_offset;
    is_dirty(TRUE);
}

void cf_on_key_press(Window* win, unsigned int key) {
    if (!win) return;
    CasefilesData* app_data = (CasefilesData*)get_process(win->pid)->data;

    if (key == '\n') on_dlg_ok(NULL, 0, 0);
    else if (key == 27) on_dlg_cancel(NULL, 0, 0);
    else handle_key(app_data->dialog, key);
    is_dirty(TRUE);
}

void cf_cleanup(Window* win) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (p && p->data) {
        CasefilesData* app_data = (CasefilesData*)p->data;
        if (app_data) {
            free_cf_previews(app_data);
            if (app_data->root) PON_free(app_data->root);
            if (app_data->pebble_icon) {
                free_bmp(app_data->pebble_icon);
            }
            if (app_data->dir_list) {
                if (app_data->pebble_names) {
                    for (uint32 i = 0; i < app_data->dir_list->count; i++) {
                        if (app_data->pebble_names[i]) kfree(app_data->pebble_names[i]);
                    }
                    kfree(app_data->pebble_names);
                }
                if (app_data->dir_list->entries) {
                    kfree(app_data->dir_list->entries);
                }
                kfree(app_data->dir_list);
            }
            kfree(app_data);
            p->data = NULL;
        }
    }
}

static void cf_launch_internal(const char* initial_path, uint32 initial_cluster) {
    Process* p = create_process("Casefiles");
    if (!p) return;

    CasefilesData* app_data = (CasefilesData*)kmalloc(sizeof(CasefilesData));
    if (!app_data) {
        cleanup_process(p->pid);
        return;
    }
    memset(app_data, 0, sizeof(CasefilesData));
    app_data->selected_file_index = -1;
    app_data->current_cluster = initial_cluster ? initial_cluster : 2;
    strncpy(app_data->current_path, initial_path && initial_path[0] ? initial_path : "/", sizeof(app_data->current_path) - 1);
    app_data->current_path[sizeof(app_data->current_path) - 1] = '\0';
    app_data->pebble_icon = load_bmp("/SYSTEM/peb-ic.bmp");
    p->data = (char*)app_data;

    cf_refresh_dirs(app_data);
    if (!app_data->dir_list) {
        kfree(app_data);
        p->data = NULL;
        cleanup_process(p->pid);
        return;
    }

    Window* w = NULL;
    if (!cf_build_ui(app_data, p->pid) || !(w = window(p->pid, "Casefiles", -1, -1, 452, 360))) {
        if (app_data->root) PON_free(app_data->root);
        kfree(app_data);
        p->data = NULL;
        cleanup_process(p->pid);
        return;
    }

    w->min_width = 452;
    w->min_height = 360;
    w->content_renderer = render_Casefiles;
    w->on_close = cf_cleanup;
    w->on_click = cf_on_click;
    w->on_mouse_down = cf_on_mouse_down;
    w->on_mouse_up = cf_on_mouse_up;
    w->on_mouse_move = cf_on_mouse_move;
    w->on_scroll = cf_on_scroll;

    kprint("[CASEFILES] launch with PID %d\n", p->pid);
}

void launch_Casefiles(const char* path) {
    if (!path || !path[0]) {
        cf_launch_internal("/", 2);
        return;
    }

    FAT_dirent* entry = fat_find_file(path);
    if (!entry) {
        kprint("[CASEFILES] folder not found: %s\n", path);
        return;
    }
    if (!(entry->Attributes & 0x10)) {
        kprint("[CASEFILES] not a folder: %s\n", path);
        kfree(entry);
        return;
    }

    uint32 cluster = ((uint32)entry->FirstClusterHigh << 16) | entry->FirstClusterLow;
    kfree(entry);
    cf_launch_internal(path, cluster);
}