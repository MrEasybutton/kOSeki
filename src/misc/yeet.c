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
#include "apps/CLPlayer.h"
#include "apps/CLStudio.h"
#include "apps/Novella.h"
#include "apps/WAHtercolour.h"
#include "apps/CLStudio.c"
#include "apps/manechan.h"
#include "biboo67/biboo67.h"

#define QUERY_LEN 96
#define RESULT_LIM 5
#define INDEX_LEN 512
#define PROG_COUNT 12
#define PANEL_W 520
#define PANEL_H 252
#define PAD 20
#define FIELD_Y 20
#define LIST_Y 66
#define ROW_H 34
#define C_RAD 6
#define OPEN_TICKS 8
#define OPEN_OFS 30

#define UI_SHADOW_1     RGBA(50, 40, 80, 28)
#define UI_SHADOW_2     RGBA(50, 40, 80, 55)
#define UI_EDGE         RGB(136, 130, 160)
#define UI_EDGE_LIGHT   RGB(252, 252, 255)
#define UI_ACCENT       RGB(176, 136, 238)
#define UI_ACCENT_DEEP  RGB(140, 84, 224)
#define UI_TEXT         RGB(48, 36, 80)
#define UI_TEXT_DIM     RGB(110, 90, 160)
#define UI_PLACEHOLDER  RGB(150, 144, 176)

typedef struct {
    char name[MAX_FILENAME_LEN];
    char path[256];
    const char* icon_path;
    preloaded_t* icon;
    const char* const* keywords;
    size_t keyword_count;
    int app_id;
    uint8 title_r;
    uint8 title_g;
    uint8 title_b;
    int score;
    BOOL is_dir;
    BOOL is_peb;
} Result;

BOOL g_yeet_visible = FALSE;
static char query[QUERY_LEN];
static PON_Comp* yeet_field = NULL;
static Result yeet_index[INDEX_LEN];
static int index_count = 0;
static int prog_index_count = 0;
static BOOL index_ready = FALSE;
static uint32 index_gen = 0;
static Result results[RESULT_LIM];
static int result_count = 0;
static PON_Comp* btns[RESULT_LIM];
static PON_Comp* root = NULL;
static int select_idx = 0;
static BOOL m_down = FALSE;
static uint32 open_ticks = 0;
static BOOL g_yeet_trigger = FALSE;
static BOOL g_yeet_open_req = FALSE;
extern uint8 g_curr_r, g_curr_g, g_curr_b;

void yeet_close(void);
static void regen_buttons(void);

static void destroy_buttons(void) {
    if (root) PON_free(root);
    root = NULL;
    for (int i = 0; i < RESULT_LIM; i++) btns[i] = NULL;
}

static int open_ofs(void) {
    if (!g_yeet_trigger) return 0;
    if (g_yeet_open_req) return OPEN_OFS;

    uint32 elapsed = timer_ticks - open_ticks;
    if (elapsed >= OPEN_TICKS) {
        g_yeet_trigger = FALSE;
        return 0;
    }

    int remaining = OPEN_TICKS - (int)elapsed;
    return (OPEN_OFS * remaining * remaining) / (OPEN_TICKS * OPEN_TICKS);
}

void referral_app_col(uint8 r, uint8 g, uint8 b) {
    g_curr_r = r;
    g_curr_g = g;
    g_curr_b = b;
}

extern void launch_Casefiles(const char* path);
extern void launch_SBG(void);
extern void launch_DOOM(void);
extern void launch_Gawrculator(void);
extern void launch_Baetracer_d(void);
extern void launch_reaper(void);
extern void launch_pbsh(void);
extern void launch_Novella(const char* filename, int flags);
extern void launch_WAHtercolour(const char* filename);
extern void launch_CLStudio(const char* filename);
extern void launch_prefs(char* page);

typedef struct {
    const char* name;
    const char* icon_path;
    const char* const* keywords;
    size_t keyword_count;
    int app_id;
} YeetConf;

#define ARRAY_LEN(a) (sizeof(a) / sizeof((a)[0]))

static const char* const g_preferences_keywords[] = { "prefs", "settings" };
static const char* const g_pebbleshell_keywords[] = { "pbsh", "peb", "" };
static const char* const g_clstudio_keywords[] = { "daw", "irys", "audio", "music" };
static const char* const g_casefiles_keywords[] = { "ame", "files" };
static const char* const g_novella_keywords[] = { "shiori", "editor", "notepad" };
static const char* const g_wahtercolour_keywords[] = { "ina", "paint", "drawr" };
static const char* const g_shoebox_games_keywords[] = { "gigi", "ggcc", "games" };
static const char* const g_doom_keywords[] = { "raora", "game", "beeg cat" };
static const char* const g_reaper_keywords[] = { "calli", "mori", "internet" };
static const char* const g_gawrculator_keywords[] = { "gura", "calculator", "math", "stinky" };
static const char* const g_baetracer_keywords[] = { "chaos", "dice", "3d" };
static const char* const g_manechan_keywords[] = { "mane-chan", "gemm-chan", "task manager" };

#define APP_KEYWORDS(arr) arr, ARRAY_LEN(arr)

static const YeetConf g_launcher_apps[PROG_COUNT] = {
    { "Preferences",   "SYSTEM/prf-ic.bmp",     APP_KEYWORDS(g_preferences_keywords),   1 },
    { "Pebbleshell",   "SYSTEM/peb-ic.bmp",     APP_KEYWORDS(g_pebbleshell_keywords),   2 },
    { "CL Studio",     "SYSTEM/iry-ic.bmp",     APP_KEYWORDS(g_clstudio_keywords),      3 },
    { "Casefiles",     "SYSTEM/ame-ic.bmp",     APP_KEYWORDS(g_casefiles_keywords),     4 },
    { "Novella",       "SYSTEM/nov-ic.bmp",     APP_KEYWORDS(g_novella_keywords),       5 },
    { "WAHtercolour",  "SYSTEM/wah-ic.bmp",     APP_KEYWORDS(g_wahtercolour_keywords),  6 },
    { "Shoebox Games", "SYSTEM/ggq-ic.bmp",     APP_KEYWORDS(g_shoebox_games_keywords), 7 },
    { "DOOM",          "SYSTEM/rao-ic.bmp",     APP_KEYWORDS(g_doom_keywords),          8 },
    { "Reaper Browser","SYSTEM/mor-ic.bmp",     APP_KEYWORDS(g_reaper_keywords),        9 },
    { "Gawrculator",   "SYSTEM/gur-ic.bmp",     APP_KEYWORDS(g_gawrculator_keywords),   10 },
    { "Baetracer",     "SYSTEM/bae-ic.bmp",     APP_KEYWORDS(g_baetracer_keywords),     11 },
    { "GEMm-chan",     "SYSTEM/gemchan-ic.bmp", APP_KEYWORDS(g_manechan_keywords),      12 }
};

static char lowercase(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static int eval_dist(const char* a, const char* b) {
    int a_len = strlen(a);
    int b_len = strlen(b);
    int previous[MAX_FILENAME_LEN + 1];
    int current[MAX_FILENAME_LEN + 1];

    if (a_len > MAX_FILENAME_LEN) a_len = MAX_FILENAME_LEN;
    if (b_len > MAX_FILENAME_LEN) b_len = MAX_FILENAME_LEN;
    for (int j = 0; j <= b_len; j++) previous[j] = j;

    for (int i = 1; i <= a_len; i++) {
        current[0] = i;
        for (int j = 1; j <= b_len; j++) {
            int substitution = previous[j - 1] + (lowercase(a[i - 1]) == lowercase(b[j - 1]) ? 0 : 1);
            int insertion = current[j - 1] + 1;
            int deletion = previous[j] + 1;
            int best = substitution < insertion ? substitution : insertion;
            current[j] = best < deletion ? best : deletion;
        }
        for (int j = 0; j <= b_len; j++) previous[j] = current[j];
    }
    return previous[b_len];
}

static BOOL contains_query(const char* text, const char* query) {
    int text_len = strlen(text);
    int query_len = strlen(query);
    if (query_len == 0) return TRUE;
    if (query_len > text_len) return FALSE;

    for (int i = 0; i <= text_len - query_len; i++) {
        int j = 0;
        while (j < query_len && lowercase(text[i + j]) == lowercase(query[j])) j++;
        if (j == query_len) return TRUE;
    }
    return FALSE;
}

static int eval_score(const char* query, const char* text) {
    int query_len = strlen(query);
    int text_len = strlen(text);
    int score = eval_dist(query, text);
    BOOL prefix = query_len <= text_len;

    for (int i = 0; prefix && i < query_len; i++) {
        if (lowercase(query[i]) != lowercase(text[i])) prefix = FALSE;
    }
    if (prefix) score -= 1000;
    else if (contains_query(text, query)) score -= 400;
    return score;
}

static void clear_results(void) {
    result_count = 0;
    memset(results, 0, sizeof(results));
}


static void prog_register(const YeetConf* app) {
    if (!app || index_count >= INDEX_LEN) return;
    strncpy(yeet_index[index_count].name, app->name, MAX_FILENAME_LEN - 1);
    yeet_index[index_count].path[0] = '\0';
    yeet_index[index_count].icon_path = app->icon_path;
    yeet_index[index_count].keywords = app->keywords;
    yeet_index[index_count].keyword_count = app->keyword_count;
    yeet_index[index_count].icon = preload_bmp(app->icon_path);
    yeet_index[index_count].app_id = app->app_id;
    preloaded_t* icon = yeet_index[index_count].icon;
    sample_icn(icon ? icon->pixel_data : NULL,
                      icon ? icon->width : 0,
                      icon ? icon->height : 0,
                      icon ? icon->row_padded : 0,
                      &yeet_index[index_count].title_r,
                      &yeet_index[index_count].title_g,
                      &yeet_index[index_count].title_b);
    if (app->app_id == 12) {
        yeet_index[index_count].title_r = 67;
        yeet_index[index_count].title_g = 180;
        yeet_index[index_count].title_b = 220;
    }
    if (app->app_id == 12) {
        yeet_index[index_count].title_r = 67;
        yeet_index[index_count].title_g = 180;
        yeet_index[index_count].title_b = 220;
    }
    index_count++;
}

static void audit(const char* name, const char* path, BOOL is_dir, BOOL is_peb) {
    if (!name || !path || name[0] == '.' || index_count >= INDEX_LEN) return;
    strncpy(yeet_index[index_count].name, name, MAX_FILENAME_LEN - 1);
    strncpy(yeet_index[index_count].path, path, sizeof(yeet_index[index_count].path) - 1);

    yeet_index[index_count].icon_path = NULL;
    yeet_index[index_count].icon = NULL;
    yeet_index[index_count].keywords = NULL;
    yeet_index[index_count].keyword_count = 0;
    yeet_index[index_count].app_id = 0;
    yeet_index[index_count].title_r = 140;
    yeet_index[index_count].title_g = 90;
    yeet_index[index_count].title_b = 200;
    yeet_index[index_count].is_dir = FALSE;
    yeet_index[index_count].is_peb = FALSE;
    yeet_index[index_count].is_dir = is_dir;
    yeet_index[index_count].is_peb = is_peb;
    index_count++;
}

static BOOL extract_manifest(const char* path, char* name, int name_size) {
    char* content = fat_read_file((char*)path);
    if (!content) return FALSE;

    char* field = strstr(content, "\"name\"");
    if (!field) {
        kfree(content);
        return FALSE;
    }
    field = strchr(field, ':');
    if (!field) {
        kfree(content);
        return FALSE;
    }
    field = strchr(field, '"');
    if (!field) {
        kfree(content);
        return FALSE;
    }
    field++;
    char* end = strchr(field, '"');
    if (!end || end == field) {
        kfree(content);
        return FALSE;
    }

    int length = end - field;
    if (length >= name_size) length = name_size - 1;
    memcpy(name, field, length);
    name[length] = '\0';
    kfree(content);
    return TRUE;
}

static void scan_dir(uint32 cluster, const char* prefix, BOOL scan_children) {
    FAT_DirList* list = fat_get_dir_ls(cluster);
    if (!list) return;

    for (uint32 i = 0; i < list->count; i++) {
        FAT_FileEntry* entry = &list->entries[i];
        char path[256];
        if (prefix[0] == '\0') snprintf(path, sizeof(path), "/%s", entry->name);
        else snprintf(path, sizeof(path), "%s/%s", prefix, entry->name);

        char indexed_name[MAX_FILENAME_LEN];
        strncpy(indexed_name, entry->name, MAX_FILENAME_LEN - 1);
        indexed_name[MAX_FILENAME_LEN - 1] = '\0';
        if ((entry->attributes & 0x10) &&
            (strstr(entry->name, ".pebble") || strstr(entry->name, ".PEBBLE"))) {
            char manifest_path[256];
            snprintf(manifest_path, sizeof(manifest_path), "%s/manifest.jdon", path);
            extract_manifest(manifest_path, indexed_name, sizeof(indexed_name));
        }
        BOOL is_dir = (entry->attributes & 0x10) != 0;
        BOOL is_peb = is_dir && (strstr(entry->name, ".pebble") || strstr(entry->name, ".PEBBLE")) != NULL;
        audit(indexed_name, path, is_dir, is_peb);
        if (scan_children && is_dir &&
            strcmp(entry->name, ".") != 0 && strcmp(entry->name, "..") != 0) {
            scan_dir(entry->cluster, path, FALSE);
        }
    }
    kfree(list->entries);
    kfree(list);
}

static void rebuild_index(void) {
    if (!index_ready) {
        index_count = 0;
        for (int i = 0; i < PROG_COUNT; i++) prog_register(&g_launcher_apps[i]);
        prog_index_count = index_count;
        index_ready = TRUE;
    }

    index_count = prog_index_count;
    index_gen = fat_get_namespace_generation();
    scan_dir(2, "", TRUE);
}

static void refresh(void) {
    clear_results();
    if (query[0] == '\0') {
        regen_buttons();
        return;
    }

    for (int i = 0; i < index_count; i++) {
        Result* candidate = &yeet_index[i];
        int score = eval_score(query, candidate->name);
        if (candidate->keywords) {
            for (size_t j = 0; j < candidate->keyword_count; j++) {
                int keyword_score = eval_score(query, candidate->keywords[j]) - 100;
                if (keyword_score < score) score = keyword_score;
            }
        }
        int insert_at = result_count;
        if (insert_at > RESULT_LIM - 1) insert_at = RESULT_LIM - 1;
        if (result_count >= RESULT_LIM &&
            score >= results[RESULT_LIM - 1].score) {
            continue;
        }
        
        while (insert_at > 0 && score < results[insert_at - 1].score) insert_at--;
        if (result_count < RESULT_LIM) result_count++;
        if (insert_at >= RESULT_LIM) continue;
        for (int j = result_count - 1; j > insert_at; j--) {
            results[j] = results[j - 1];
        }
        results[insert_at] = *candidate;
        results[insert_at].score = score;
    }
    select_idx = 0;
    regen_buttons();
}

static void set_app_col(int app_id) {
    for (int i = 0; i < index_count; i++) {
        Result* app = &yeet_index[i];
        if (app->app_id == app_id) {
            referral_app_col(app->title_r, app->title_g, app->title_b);
            return;
        }
    }
}

static int ext_eq(const char *path, const char *ext) {
    const char *p = strrchr(path, '.');
    if (!p) return FALSE;

    while (*p && *ext) {
        char a = *p++;
        char b = *ext++;

        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';

        if (a != b) return FALSE;
    }

    return *p == '\0' && *ext == '\0';
}

static void trigger(int index) {
    if (index < 0 || index >= result_count) return;

    Result *result = &results[index];
    uint8 prev_r = g_curr_r;
    uint8 prev_g = g_curr_g;
    uint8 prev_b = g_curr_b;

    if (result->app_id != 5)
        referral_app_col(result->title_r, result->title_g, result->title_b);

    switch (result->app_id) {
        case 1: launch_prefs(NULL); break;
        case 2: launch_pbsh(); break;
        case 3: launch_CLStudio(NULL); break;
        case 4: launch_Casefiles(NULL); break;
        case 5: launch_Novella(NULL, 0); break;
        case 6: launch_WAHtercolour(NULL); break;
        case 7: launch_SBG(); break;
        case 8: launch_DOOM(); break;
        case 9: launch_reaper(); break;
        case 10: launch_Gawrculator(); break;
        case 11: launch_Baetracer_d(); break;
        case 12: launch_GEMmChan(); break;
        default:
            if (!result->path[0]) break;

            if (result->is_dir && result->is_peb) {
                launch_program(result->path);
            } else if (result->is_dir) {
                set_app_col(4);
                launch_Casefiles(result->path);
            } else if (ext_eq(result->path, ".txt") || ext_eq(result->path, ".jdon")) {
                launch_Novella(result->path, 0);
            } else if (ext_eq(result->path, ".bx2")) {
                launch_Novella(result->path, FLAG_BAUBAU);
            } else if (ext_eq(result->path, ".wav") || ext_eq(result->path, ".mp3")) {
                launch_CLPlayer(result->path);
            } else if (ext_eq(result->path, ".rys")) {
                set_app_col(3);
                launch_CLStudio(result->path);
            } else if (ext_eq(result->path, ".bmp") || ext_eq(result->path, ".wah") || ext_eq(result->path, ".png")) {
                set_app_col(6);
                launch_WAHtercolour(result->path);
            }
            break;
    }

    yeet_close();
    g_curr_r = prev_r;
    g_curr_g = prev_g;
    g_curr_b = prev_b;
}

static void on_click(PON_Comp* comp, int rel_x, int rel_y) {
    (void)rel_x;
    (void)rel_y;
    if (comp && comp->appdata) trigger((int)(uintptr_t)comp->appdata - 1);
}

static void regen_buttons(void) {
    destroy_buttons();
    if (!g_yeet_visible || result_count == 0) return;

    int sw = vbe_get_width();
    int sh = vbe_get_height();
    int x = (sw - PANEL_W) / 2;
    int y = (sh - PANEL_H) / 2;
    int field_x = x + PAD;
    int field_w = PANEL_W - 2 * PAD;
    root = PON_summon(COMP_GENERIC, 0, 0, sw, sh);
    if (!root) return;

    for (int i = 0; i < result_count; i++) {
        PON_Comp* button = BUTTON(field_x, y + LIST_Y + i * ROW_H, field_w, 30, "", on_click);
        if (!button) continue;
        button->appdata = (void*)(uintptr_t)(i + 1);
        button->selected = i == select_idx;
        PON_Button_d* button_data = (PON_Button_d*)button->data;

        int base_r = 238;
        int min_r = 214;
        int denom = (result_count > 1) ? (result_count - 1) : 1;
        int r = base_r - ((base_r - min_r) * i) / denom;

        button_data->bg_color = RGB(r, r - 10, 250);
        btns[i] = button;
        PON_child(root, button);
    }
}

static void select(int index) {
    if (result_count == 0) return;
    if (index < 0) index = result_count - 1;
    if (index >= result_count) index = 0;
    select_idx = index;
    for (int i = 0; i < result_count; i++) {
        if (btns[i]) btns[i]->selected = i == select_idx;
    }
    is_dirty(TRUE);
}

void yeet_handle_mouse(int mouse_x, int mouse_y, BOOL left_down, BOOL right_down) {
    if (!g_yeet_visible) return;

    int sw = vbe_get_width();
    int sh = vbe_get_height();
    int panel_x = (sw - PANEL_W) / 2;
    int panel_y = (sh - PANEL_H) / 2 + open_ofs();
    BOOL inside_panel = mouse_x >= panel_x && mouse_x < panel_x + PANEL_W && mouse_y >= panel_y && mouse_y < panel_y + PANEL_H;
    if ((left_down || right_down) && !inside_panel) {
        yeet_close();
        m_down = FALSE;
        return;
    }
    if (!root) return;
    if (left_down && !m_down) {
        handle_mouse(root, 0, open_ofs(), mouse_x, mouse_y, PON_MOUSE_DOWN);
        m_down = TRUE;
    } else if (!left_down && m_down) {
        handle_mouse(root, 0, open_ofs(), mouse_x, mouse_y, PON_MOUSE_UP);
        m_down = FALSE;
    } else {
        handle_mouse(root, 0, open_ofs(), mouse_x, mouse_y, PON_MOUSE_MOVE);
    }
}

void yeet_close(void) {
    g_yeet_visible = FALSE;
    g_yeet_trigger = FALSE;
    g_yeet_open_req = FALSE;
    is_dirty(TRUE);
}

static void ui_gloss(int x, int y, int w, int h, int full_h, int a1, int a2) {
    int d = h > 1 ? h - 1 : 1;
    for (int i = 0; i < h; i++) {
        int in = rrect_inset(i, w, full_h, C_RAD);
        rect(x + in, y + i, w - 2 * in, 1, RGBA(255, 255, 255, a1 + (a2 - a1) * i / d));
    }
}

static void field_draw(PON_Comp* comp, int ax, int ay) {
    PON_TextField_d* d = (PON_TextField_d*)comp->data;
    if (!d || !d->buffer) return;

    int fx = ax + 1;
    int fy = ay + 1;
    int fw = comp->width - 2;

    rrect_fill(ax, ay, comp->width, comp->height, 4, UI_ACCENT);
    rrect_grad(fx, fy, fw, 30, 4, RGB(226, 224, 238), RGB(254, 254, 255));

    const FontInfo* font = get_font_info(FONT_KALNIA);
    int adv = font ? font->width + 1 : 11;
    int text_x = fx + 12;
    int text_y = fy + 7;
    int visible_width = fw - 24;
    int visible_chars = visible_width / adv;
    if (visible_chars < 1) visible_chars = 1;

    int len = strlen(d->buffer);
    int start = d->cursor_pos >= visible_chars ? d->cursor_pos - visible_chars + 1 : 0;

    char visible[QUERY_LEN];
    int n = 0;
    for (int i = start; i < len && n < visible_chars && n < QUERY_LEN - 1; i++)
        visible[n++] = d->buffer[i];
    visible[n] = '\0';

    set_clip(text_x, fy + 3, visible_width + 2, 24);
    if (len == 0) {
        text("search...", text_x + 3, text_y, RGB(210, 200, 225), FONT_KALNIA, FALSE);
        text("search...", text_x + 2, text_y - 1, UI_PLACEHOLDER, FONT_KALNIA, FALSE);
    } else {
        text(visible, text_x + 3, text_y, RGB(210, 200, 225), FONT_KALNIA, FALSE);
        text(visible, text_x + 2, text_y - 1, UI_TEXT, FONT_KALNIA, FALSE);
    }
    reset_clip();

    rect(text_x + (d->cursor_pos - start) * adv, text_y, 1, 16, UI_ACCENT_DEEP);
}

static void field_ensure(void) {
    if (yeet_field) return;
    int field_w = PANEL_W - 2 * PAD;
    yeet_field = TEXTFIELD(PAD - 1, FIELD_Y - 1, field_w + 2, 32, QUERY_LEN);
    if (!yeet_field) return;
    yeet_field->draw = field_draw;
    yeet_field->focused = TRUE;
}

void yeet_open(void) {
    g_yeet_visible = TRUE;
    field_ensure();
    g_yeet_trigger = TRUE;
    g_yeet_open_req = TRUE;
    if (!index_ready ||
        index_gen != fat_get_namespace_generation())
        rebuild_index();
    if (query[0] != '\0') refresh();
    else {
        clear_results();
        regen_buttons();
    }
    is_dirty(TRUE);
}

static void sync_query(void) {
    if (!yeet_field) return;
    PON_TextField_d* d = (PON_TextField_d*)yeet_field->data;
    if (!d || !d->buffer) return;
    if (strcmp(d->buffer, query) == 0) return;
    strncpy(query, d->buffer, QUERY_LEN - 1);
    query[QUERY_LEN - 1] = '\0';
    refresh();
}

void render_yeet(void) {
    if (!g_yeet_visible) return;

    if (g_yeet_open_req) {
        open_ticks = timer_ticks;
        g_yeet_open_req = FALSE;
    }

    int sw = vbe_get_width();
    int sh = vbe_get_height();
    int x = (sw - PANEL_W) / 2;
    int open_offset = open_ofs();
    int y = (sh - PANEL_H) / 2 + open_offset;
    int w = PANEL_W;
    int h = PANEL_H;
    if (g_yeet_trigger) is_dirty(TRUE);

    rrect_fill(x - 2, y + 2, w + 4, h + 4, C_RAD, UI_SHADOW_1);
    rrect_fill(x, y + 4, w, h + 1, C_RAD, UI_SHADOW_2);

    rrect_fill_border(x, y, w, h, C_RAD, 1, UI_EDGE_LIGHT, UI_EDGE);
    rrect_grad(x + 2, y + 2, w - 4, h - 4, C_RAD - 2, RGB(205, 185, 220), RGB(205, 180, 215));
    ui_gloss(x + 2, y + 2, w - 4, (h - 4) * 45 / 100, h - 4, 120, 30);

    int field_x = x + PAD;
    int field_w = w - 2 * PAD;

    field_ensure();
    if (yeet_field) PON_render(yeet_field, x, y);

    if (root) PON_render(root, 0, open_offset);

    for (int i = 0; i < result_count; i++) {
        int by = y + LIST_Y + i * ROW_H;
        rect(field_x, by, field_w, 15, RGBA(255, 255, 255, 90));
        rect(field_x, by + 29, field_w, 1, RGBA(120, 90, 180, 60));
        if (i == select_idx) {
            rect(field_x, by, field_w, 30, RGBA(170, 110, 240, 70));
            rect(field_x, by, field_w, 1, UI_ACCENT);
            rect(field_x, by + 29, field_w, 1, UI_ACCENT);
            rect(field_x, by, 1, 30, UI_ACCENT);
            rect(field_x + field_w - 1, by, 1, 30, UI_ACCENT);
        }

        int row_y = by + 4;
        text(results[i].name, field_x + (results[i].icon ? 36 : 8), row_y, UI_TEXT, FONT_KALNIA, FALSE);
        if (results[i].path[0]) {
            const FontInfo* font = get_font_info(FONT_KALNIA);
            int path_width = font ? strlen(results[i].path) * (font->width + 1) : 0;
            int path_x = field_x + field_w - 10 - path_width;
            text(results[i].path, path_x, row_y, UI_TEXT_DIM, FONT_KALNIA, FALSE);
        }
        if (results[i].icon) {
            preloaded_t* icon = results[i].icon;
            predraw_bmp_icn(icon->pixel_data, icon->width, icon->height, icon->row_padded, field_x + 2, row_y - 2, 24, 24);
        }
    }
}

BOOL _kb_yeet(void) {
    static BOOL was_pressed = FALSE;
    BOOL pressed = (kb_is_key_pressed(SCAN_CODE_KEY_ALT) && kb_is_key_pressed(SCAN_CODE_KEY_SPACE)) ||
                   (kb_is_key_pressed(SCAN_CODE_KEY_F1)) ||
                   (kb_is_key_pressed(SCAN_CODE_KEY_ALT) && kb_is_key_pressed(SCAN_CODE_KEY_0));
    if (pressed && !was_pressed) {
        was_pressed = TRUE;
        return TRUE;
    }
    if (!pressed) was_pressed = FALSE;
    return FALSE;
}

BOOL is_yeet_visible(void) {
    return g_yeet_visible;
}

void yeet_handle_key(unsigned char key) {
    if (key == 27) {
        yeet_close();
        return;
    }
    if (key == KEY_UP) {
        select(select_idx - 1);
        return;
    }
    if (key == KEY_DOWN) {
        select(select_idx + 1);
        return;
    }
    if (key == '\n' || key == '\r') {
        trigger(select_idx);
        return;
    }

    field_ensure();
    if (!yeet_field) return;
    handle_key(yeet_field, key);
    sync_query();
    is_dirty(TRUE);
}