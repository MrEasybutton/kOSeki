#include "apps/GSH.h"
#include "procsys.h"
#include "gui.h"
#include "pon.h"
#include "misc/dialogue.h"
#include "graphics.h"
#include "vesa.h"
#include "fat32.h"
#include "serial.h"
#include "kronii.h"
#include "biboo67/biboo67.h"
#include "kheap.h"
#include "string.h"
#include "keyboard.h"

extern unsigned char* stbi_load_from_memory(const unsigned char* buffer, int len, int* x, int* y, int* comp, int req_comp);

#define GSH_SPRITE_MARGIN_X -100
#define GSH_SPRITE_DIVISOR 1.5f
#define GSH_DIALOGUE_WIDTH 560
#define GSH_DIALOGUE_HEIGHT 120
#define GSH_DIALOGUE_BOTTOM 24
#define GSH_BUTTON_SIZE 42
#define GSH_BUTTON_GAP 8
#define GSH_BUTTON_SIDE_GAP 12
#define GSH_SLIDE_FRAMES 24

#define GSH_SPRITE_DIR "/SYSTEM/kaela"
#define GSH_SPRITE_PREFIX "spr_"
#define KAELA_DEFAULT "COOL"

#define GSH_FORGE_DARK RGB(52, 13, 9)
#define GSH_BLOOD RGB(122, 22, 14)
#define GSH_EMBER_ORANGE RGB(205, 105, 20)
#define GSH_FLAME RGB(246, 196, 58)
#define GSH_TEXT RGB(238, 216, 172)
#define GSH_IRON_FILL RGB(30, 20, 17)
#define GSH_SHADOW RGB(6, 4, 3)
#define GSH_DEFAULT_DIALOGUE "Need any help, Pebble?"
#define GSH_TAG_MAX 15

extern int CLOCK_X, CLOCK_Y;
extern void is_bg_dirty(BOOL dirty);

typedef struct {
    const char* process_name;
    const char* window_title;
    const char* const* pages;
    int page_count;
} Guide;

#define GUIDE_SPEECH(proc, title, ...) \
    { proc, title, \
      (const char* const[]){ __VA_ARGS__ }, \
      (int)(sizeof((const char* const[]){ __VA_ARGS__ }) / sizeof(const char*)) }

typedef struct { int x, y, w, h; } GSHRect;

typedef struct {
    uint8* pixels;
    int w, h;
} GSHSprite;

enum {
    GSH_UI_NONE = 0,
    GSH_UI_DIALOGUE,
    GSH_UI_ASK,
    GSH_UI_CLOSE,
    GSH_OPT_SYS,
    GSH_OPT_WHATSNEW
};

typedef struct {
    Dialogue dialogue;
    GSHSprite sprite;
    const Guide* active_guide;
    int dialogue_page;
    int pid;
    BOOL location_pick_active;
    int hover;
    int press;
    int option_selected;
    BOOL option_keyboard_selected;
    BOOL left_was_down;
    BOOL enter_was_down;
    BOOL up_was_down;
    BOOL down_was_down;
    BOOL show_options;
    char sprite_name[GSH_TAG_MAX + 1];
    int next_anim;
    int slide_frame;
    int sprite_x;
} GSHData;

static GSHData* g_gsh = NULL;
static BOOL gsh_set_sprite(GSHData* data, const char* name);
static void gsh_close(GSHData* data);

static const Guide guide_sys = GUIDE_SPEECH(NULL, NULL,
    "[GRIN]kOSeki is the Biboo-inspired operating system, made for Pebbles!",
    "Almost everything in this kernel is themed after Biboo or another Hololive talent!",
    "[COOL]I'm here if you need any help~" // she would not beeping say that, gotta watch more streams
);

static const Guide guide_whatsnew = GUIDE_SPEECH(NULL, NULL,
    "[GRIN]Welcome to kOSeki v3.67!",
    "[EXCITED]This update features tons of new features and fixes!",
    "[MAD](like resizable windows which the dev should've added a long time ago...)",
    "[COOL]Apart from that, you have me and Beejoe now...",
    "[GRIN]As well as new tools, wallpapers, and updates to every app!",
    "[EXCITED]There's an ita-bag screensaver as well?!",
    "[RIZZ]Have fun~!"
);

static const Guide app_guides[] = {
    GUIDE_SPEECH("sysprefs", "Preferences",
        "Use Preferences to change settings and see your specs!",
        "You can switch your wallpapers too!",
        "[GRIN]It also has a gacha text that will appear ~0.067% of the time!",
        "[RIZZ]Will you be the lucky pebble~?"
    ),
    GUIDE_SPEECH("pbsh", "kOSeki Pebbleshell",
        "[GRIN]Pebbleshell is the command prompt!",
        "[EXCITED]You can use it to read and create files! Or ask me to mine them to pieces!",
        "[GRIN]Biboo also added the 'peb' command so you can make new Pebbles!",
        "[COOL]Be careful, you cannot undo your commands!"
    ),
    GUIDE_SPEECH("Casefiles", "Casefiles",
        "If you make a pebble, art, or music...",
        "[GRIN]It will be found in Casefiles!",
        "[COOL]Ame took a trip to the future...and she says you'll make many memories here!"
    ),
    GUIDE_SPEECH("gawrculator", "Gawrculator",
        "Gooba has been very yabai so for her punishment...",
        "[GRIN]...she will be doing math!",
        "[MAD]If you send her an expression, the answer might be very very wrong..."
    ),
    GUIDE_SPEECH("WAHtercolour", "WAHtercolour",
        "[GRIN]Let's make a masterpiece with WAHtercolour!",
        "Every canvas is available for you to paint!",
        "[COOL]Remember to save your art when you are done!"
    ),
    GUIDE_SPEECH("Novella", "Novella",
        "Novella is a simple text editor, brought to you by Shiori!",
        "[RIZZ]\"An Archiver cannot make bookmarks without stories...",
        "[GRIN]And how else would you write stories if not for a wonderful notepad?\""
    ),
    GUIDE_SPEECH("Doom", "DOOM",
        "[GRIN]DOOM but Raora!",
        "Play as beeg cat and shoot as many Novelites as you can!",
        "[RIZZ](Or you can stay in her basement with me...)"
    ),
    GUIDE_SPEECH("ShoeboxGames", "Shoebox Games",
        "[GRIN]Shoebox Games is where you can play online minigames!",
        "[EXCITED]I heard the dev will soon add POKAJAN~",
        "[COOL]Let's gamba all night long~"
    ),
    GUIDE_SPEECH("Reaper Browser", "Reaper Browser",
        "[GRIN]Browse the internet with Calli!",
        "[MAD]It's a very basic browser so don't expect to watch streams yet...",
        "[GRIN](...if you have no internet, you can play Jump King here!)"
    ),
    GUIDE_SPEECH("CL Studio", "CL Studio",
        "[GRIN]Want to make a song? Use CL Studio!",
        "Place notes on the piano roll and choose a VSinger from the list!",
        "Cece can also play her violin for you!",
        "[COOL]You can save your track as a RYS to work on later or export to WAV."
    ),
    GUIDE_SPEECH("Baetracer", "Baetracer",
        "[GRIN]Baetracer is a 3D demo for you to explore!",
        "Use WASD to move, and press B to Play Dice!",
        "[EXCITED]You should try typing [P] as well!",
        "[COOL]It lets you play a legally distinct voxel game...",
        "[GRIN]Where you can yeet Pebbles and build stuff all day long!"
    ),
    GUIDE_SPEECH("CLPlayer", "CL Player",
        "[COOL]Are you listening to some music?",
        "[GRIN]Enjoy!"
    ),
    GUIDE_SPEECH("GSH", "GSH",
        "[EXCITED]That's me!",
        "[GRIN]For now I am just here to introduce you to all the COOL features in kOSeki v3.67!"
    ),
    GUIDE_SPEECH("GEMm-chan", "GEMm-chan",
        "[GRIN]GEMm-chan is Beejoe's manager!",
        "[COOL]They can help you inspect and close any windows!",
        "[RIZZ]If you want to inspect resource usage and serial logs, this is the place!"
    ),
    GUIDE_SPEECH(NULL, NULL,
        "[GRIN]This is a Pebble!",
        "[EXCITED]Did you know you can make them yourself?",
        "[COOL]Go to Pebbleshell and try the 'peb' command...",
        "[GRIN]Then open run.bx2 in Novella and code the run script in the BAUx2 language!",
        "[COOL]You can open your Pebble from YEET or Casefiles."
    )
};

static const Guide gsh_biboo_guide = GUIDE_SPEECH(NULL, NULL,
    "[EXCITED]that's beejoe!",
    "[GRIN]She can walk anywhere in kOSeki, or follow your mouse with ALT+F!",
    "[COOL]Use ALT+W to ask her to wipe your windows, or help her practise yeeting with ALT+B!"
);

#define GSH_NEXT_W 11
#define GSH_NEXT_H 7

static void next_tip(int x, int y, int frame) {
    static const sint8 bounce[24] = {
        0, 1, 1, 2, 3, 3, 4, 4, 4, 3, 3, 2,
        1, 0, 0, -1, -1, -1, -1, -1, -1, 0, 0, 0
    };
    int oy = bounce[frame % 24];
    int top = y + oy;

    for (int row = 0; row < GSH_NEXT_H; row++) {
        int w = GSH_NEXT_W - row * 2;
        if (w < 1) break;
        int rx = x + row;
        rect(rx + 1, top + row + 1, w, 1, RGBA(6, 4, 3, 140));
        rect(rx, top + row, w, 1, GSH_FLAME);
        rect(rx, top + row, 1, 1, GSH_EMBER_ORANGE);
        rect(rx + w - 1, top + row, 1, 1, GSH_EMBER_ORANGE);
    }
    rect(x, top, GSH_NEXT_W, 1, GSH_EMBER_ORANGE);
}

static void option_tip(int x, int y, int frame) {
    static const sint8 bounce[24] = {
        0, 1, 1, 2, 3, 3, 4, 4, 4, 3, 3, 2,
        1, 0, 0, -1, -1, -1, -1, -1, -1, 0, 0, 0
    };
    int left = x + bounce[frame % 24];

    for (int row = 0; row < GSH_NEXT_H; row++) {
        int w = row <= GSH_NEXT_H / 2 ? 1 + row * 2 : 1 + (GSH_NEXT_H - 1 - row) * 2;
        rect(left, y + row, w, 1, GSH_FLAME);
        rect(left, y + row, 1, 1, GSH_EMBER_ORANGE);
        rect(left + w - 1, y + row, 1, 1, GSH_EMBER_ORANGE);
    }
}

static BOOL gsh_parse_tag(const char* text, char* tag, const char** body) {
    if (!text || text[0] != '[') return FALSE;
    int n = 0;
    const char* p = text + 1;
    while (*p && *p != ']') {
        char c = *p;
        BOOL ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        if (!ok || n >= GSH_TAG_MAX) return FALSE;
        tag[n++] = c;
        p++;
    }
    if (*p != ']' || n == 0) return FALSE;
    tag[n] = '\0';
    p++;
    if (*p == ' ') p++;
    *body = p;
    return TRUE;
}

static void gsh_say(GSHData* data, const char* text) {
    char tag[GSH_TAG_MAX + 1];
    const char* body = text;
    if (gsh_parse_tag(text, tag, &body) && strcmp(tag, data->sprite_name) != 0) gsh_set_sprite(data, tag);

    dialogue_set(&data->dialogue, body);
    is_bg_dirty(TRUE);
}

static BOOL gsh_rect_has(const GSHRect* r, int x, int y) {
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

static BOOL gsh_biboo_at(int x, int y) {
    int bx, by, bw, bh;
    return beebs_get_bounds(&bx, &by, &bw, &bh) && x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static void gsh_layout(GSHRect* dialogue, GSHRect* ask) {
    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();
    int reserved = (GSH_BUTTON_SIZE + GSH_BUTTON_SIDE_GAP) * 2 + 16;

    int w = GSH_DIALOGUE_WIDTH;
    if (w > screen_w - reserved) w = screen_w - reserved;
    if (w < 160) w = 160;

    dialogue->w = w;
    dialogue->h = GSH_DIALOGUE_HEIGHT;
    dialogue->x = (screen_w - w) / 2;
    dialogue->y = screen_h - GSH_DIALOGUE_HEIGHT - GSH_DIALOGUE_BOTTOM;

    ask->w = GSH_BUTTON_SIZE;
    ask->h = GSH_DIALOGUE_HEIGHT - GSH_BUTTON_SIZE - GSH_BUTTON_GAP;
    ask->x = dialogue->x + dialogue->w + GSH_BUTTON_SIDE_GAP;
    ask->y = dialogue->y + GSH_BUTTON_SIZE + GSH_BUTTON_GAP;
}

static BOOL gsh_options_visible(const GSHData* data) {
    return data && data->show_options && dialogue_ended(&data->dialogue);
}

static int gsh_option_hit(int x, int y, const GSHRect* dialogue) {
    if (x < dialogue->x + 8 || x >= dialogue->x + dialogue->w - 8)
        return GSH_UI_NONE;
    if (y >= dialogue->y + 50 && y < dialogue->y + 74)
        return GSH_OPT_SYS;
    if (y >= dialogue->y + 74 && y < dialogue->y + 98)
        return GSH_OPT_WHATSNEW;
    return GSH_UI_NONE;
}

static int gsh_hit(int x, int y, GSHData* data) {
    GSHRect dialogue, ask, close;
    gsh_layout(&dialogue, &ask);
    if (gsh_options_visible(data)) {
        int option = gsh_option_hit(x, y, &dialogue);
        if (option != GSH_UI_NONE) return option;
    }
    close.x = ask.x;
    close.y = dialogue.y;
    close.w = ask.w;
    close.h = GSH_BUTTON_SIZE;
    if (gsh_rect_has(&close, x, y)) return GSH_UI_CLOSE;
    if (gsh_rect_has(&ask, x, y)) return GSH_UI_ASK;
    if (gsh_rect_has(&dialogue, x, y)) return GSH_UI_DIALOGUE;
    
    return GSH_UI_NONE;
}

static void gsh_free_sprite(GSHSprite* sprite) {
    if (sprite->pixels) kfree(sprite->pixels);
    sprite->pixels = NULL;
    sprite->w = 0;
    sprite->h = 0;
}

static uint8* gsh_shrink(const uint8* src, int w, int h, float div, int* out_w, int* out_h) {
    if (div <= 0.0f) return NULL;
    int dw = (int)((float)w / div);
    int dh = (int)((float)h / div);
    if (dw <= 0 || dh <= 0) return NULL;

    uint8* dst = (uint8*)kmalloc((uint32)(dw * dh * 4));
    if (!dst) return NULL;

    for (int dy = 0; dy < dh; dy++) {
        float y0 = (float)dy * div;
        float y1 = y0 + div;
        if (y1 > (float)h) y1 = (float)h;
        int iy0 = (int)y0;
        int iy1 = (int)y1;
        if ((float)iy1 < y1) iy1++;
        if (iy1 > h) iy1 = h;

        for (int dx = 0; dx < dw; dx++) {
            float x0 = (float)dx * div;
            float x1 = x0 + div;
            if (x1 > (float)w) x1 = (float)w;
            int ix0 = (int)x0;
            int ix1 = (int)x1;
            if ((float)ix1 < x1) ix1++;
            if (ix1 > w) ix1 = w;

            float sr = 0.0f, sg = 0.0f, sb = 0.0f, sa = 0.0f, area = 0.0f;
            for (int sy = iy0; sy < iy1; sy++) {
                float wy_hi = (y1 < (float)(sy + 1)) ? y1 : (float)(sy + 1);
                float wy_lo = (y0 > (float)sy) ? y0 : (float)sy;
                float wy = wy_hi - wy_lo;
                if (wy <= 0.0f) continue;
                for (int sx = ix0; sx < ix1; sx++) {
                    float wx_hi = (x1 < (float)(sx + 1)) ? x1 : (float)(sx + 1);
                    float wx_lo = (x0 > (float)sx) ? x0 : (float)sx;
                    float wx = wx_hi - wx_lo;
                    if (wx <= 0.0f) continue;

                    const uint8* p = src + (sy * w + sx) * 4;
                    float weight = wx * wy;
                    float a = (float)p[3] * weight;
                    sr += (float)p[0] * a;
                    sg += (float)p[1] * a;
                    sb += (float)p[2] * a;
                    sa += a;
                    area += weight;
                }
            }

            uint8* d = dst + (dy * dw + dx) * 4;
            if (sa > 0.0f && area > 0.0f) {
                d[0] = (uint8)(sr / sa + 0.5f);
                d[1] = (uint8)(sg / sa + 0.5f);
                d[2] = (uint8)(sb / sa + 0.5f);
                d[3] = (uint8)(sa / area + 0.5f);
            } else {
                d[0] = d[1] = d[2] = d[3] = 0;
            }
        }
    }
    *out_w = dw;
    *out_h = dh;
    return dst;
}

static BOOL gsh_set_sprite(GSHData* data, const char* name) {
    if (!data || !name || !name[0]) return FALSE;
    for (const char* c = name; *c; c++)
        if (*c == '/' || *c == '\\' || *c == '.') return FALSE;

    char path[96];
    snprintf(path, sizeof(path), "%s/%s%s.png", GSH_SPRITE_DIR, GSH_SPRITE_PREFIX, name);

    FAT_dirent* dirent = fat_find_file(path);
    if (!dirent) {
        kprint("GSH: sprite not found: %s\n", path);
        return FALSE;
    }
    char* file_data = fat_read_file(path);
    if (!file_data) {
        kfree(dirent);
        return FALSE;
    }

    int w = 0, h = 0, channels = 0;
    uint8* pixels = stbi_load_from_memory((const unsigned char*)file_data, (int)dirent->Size, &w, &h, &channels, 4);
    kfree(file_data);
    kfree(dirent);
    if (!pixels || w <= 0 || h <= 0) {
        if (pixels) kfree(pixels);
        kprint("GSH: sprite decode failed: %s\n", path);
        return FALSE;
    }

    int sw = 0, sh = 0;
    uint8* shrunk = gsh_shrink(pixels, w, h, GSH_SPRITE_DIVISOR, &sw, &sh);
    kfree(pixels);
    if (!shrunk) {
        kprint("GSH: sprite shrink failed: %s\n", path);
        return FALSE;
    }

    gsh_free_sprite(&data->sprite);
    data->sprite.pixels = shrunk;
    data->sprite.w = sw;
    data->sprite.h = sh;
    is_bg_dirty(TRUE);

    strncpy(data->sprite_name, name, GSH_TAG_MAX);
    data->sprite_name[GSH_TAG_MAX] = '\0';
    return TRUE;
}

static void gsh_draw_sprite(const GSHSprite* sprite, int x0) {
    if (!sprite->pixels) return;
    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();
    int y0 = screen_h - sprite->h;
    BOOL flip = is_img_rows_b_up();

    int col_start = x0 < 0 ? -x0 : 0;
    int col_end = sprite->w;
    if (x0 + col_end > screen_w) col_end = screen_w - x0;

    for (int row = 0; row < sprite->h; row++) {
        int py = y0 + row;
        if (py < 0 || py >= screen_h) continue;
        int src_row = flip ? (sprite->h - 1 - row) : row;
        const uint8* line = sprite->pixels + src_row * sprite->w * 4;
        for (int col = col_start; col < col_end; col++) {
            const uint8* px = line + col * 4;
            if (px[3] == 0) continue;
            pixel(x0 + col + 2, py + 2, RGBA(20, 16, 0, 42));
            pixel(x0 + col, py, RGBA(px[0], px[1], px[2], px[3]));
        }
    }
}

static void gsh_draw_magnifier(const GSHRect* r, uint32 color, int nudge) {
    int radius = r->w / 4;
    int cx = r->x + r->w / 2 - radius / 2 - 1 + nudge;
    int cy = r->y + r->h / 2 - radius / 2 - 1 + nudge;
    int inner = radius - 2;

    for (int dy = -radius; dy <= radius; dy++) {
        for (int dx = -radius; dx <= radius; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= radius * radius && d2 >= inner * inner) rect(cx + dx, cy + dy, 1, 1, color);
        }
    }

    int hx = cx + radius * 7 / 10;
    int hy = cy + radius * 7 / 10;
    for (int i = 0; i < radius + 2; i++) rect(hx + i, hy + i, 3, 3, color);
}

static void gsh_draw_square_button(const GSHRect* r, BOOL hover, BOOL pressed) {
    uint32 fill = pressed ? GSH_BLOOD : (hover ? GSH_FORGE_DARK : GSH_IRON_FILL);
    uint32 edge_a = pressed ? GSH_BLOOD : GSH_EMBER_ORANGE;
    uint32 edge_b = pressed ? GSH_EMBER_ORANGE : GSH_BLOOD;

    rect(r->x, r->y, r->w, r->h, fill);
    rect(r->x, r->y, r->w, 2, edge_a);
    rect(r->x, r->y, 2, r->h, edge_a);
    rect(r->x, r->y + r->h - 2, r->w, 2, edge_b);
    rect(r->x + r->w - 2, r->y, 2, r->h, edge_b);
}

static void gsh_draw_close_icon(const GSHRect* r, uint32 color, int nudge) {
    int left = r->x + (r->w - 20) / 2 - 2 + nudge;
    int top = r->y + (r->h - 20) / 2 + nudge;

    line(left, top, left + 20, top + 20, color);
    line(left + 1, top, left + 21, top + 20, color);
    line(left + 20, top, left, top + 20, color);
    line(left + 21, top, left + 1, top + 20, color);
}

static void gsh_draw_options(GSHData* data, const GSHRect* dialogue) {
    if (!gsh_options_visible(data)) return;

    int option = data->option_selected;
    if (!data->option_keyboard_selected) {
        if (data->hover == GSH_OPT_SYS) option = 0;
        else if (data->hover == GSH_OPT_WHATSNEW) option = 1;
    }

    int y = dialogue->y + (option == 0 ? 56 : 80);
    option_tip(dialogue->x + 12, y, data->next_anim++);
    text("ABOUT kOSeki", dialogue->x + 32, dialogue->y + 54,
         option == 0 ? GSH_FLAME : GSH_TEXT, FONT_KALNIA, TRUE);
    text("ABOUT v3.67", dialogue->x + 32, dialogue->y + 78,
         option == 1 ? GSH_FLAME : GSH_TEXT, FONT_KALNIA, TRUE);
    is_bg_dirty(TRUE);
}

static void gsh_overlay_draw(void* context) {
    GSHData* data = (GSHData*)context;
    if (!data) return;

    GSHRect dialogue, ask, close;
    gsh_layout(&dialogue, &ask);
    close.x = ask.x;
    close.y = dialogue.y;
    close.w = ask.w;
    close.h = GSH_BUTTON_SIZE;

    int sprite_x = GSH_SPRITE_MARGIN_X;
    if (data->slide_frame < GSH_SLIDE_FRAMES) {
        int inv = GSH_SLIDE_FRAMES - data->slide_frame;
        int remaining = data->sprite.w * inv * inv * inv / (GSH_SLIDE_FRAMES * GSH_SLIDE_FRAMES * GSH_SLIDE_FRAMES);
        sprite_x -= remaining;
        data->slide_frame++;
        is_bg_dirty(TRUE);
    }
    gsh_draw_sprite(&data->sprite, sprite_x);
    data->sprite_x = sprite_x;

    BOOL options_visible = gsh_options_visible(data);
    data->dialogue.text_y_ofs = options_visible ? -26 : 0;
    BOOL typing = dialogue_draw(&data->dialogue, dialogue.x, dialogue.y, dialogue.w, dialogue.h);
    BOOL enter = kb_is_key_pressed(SCAN_CODE_KEY_ENTER);
    BOOL up = kb_is_key_pressed(SCAN_CODE_KEY_UP);
    BOOL down = kb_is_key_pressed(SCAN_CODE_KEY_DOWN);
    if (options_visible) {
        if (up && !data->up_was_down) {
            data->option_selected = 0;
            data->option_keyboard_selected = TRUE;
        }
        if (down && !data->down_was_down) {
            data->option_selected = 1;
            data->option_keyboard_selected = TRUE;
        }
        if (enter && !data->enter_was_down) {
            data->active_guide = data->option_selected == 0
                ? &guide_sys : &guide_whatsnew;
            data->dialogue_page = 0;
            data->show_options = FALSE;
            gsh_say(data, data->active_guide->pages[0]);
        }
    }
    data->enter_was_down = enter;
    data->up_was_down = up;
    data->down_was_down = down;
    gsh_draw_options(data, &dialogue);
    BOOL has_next = !typing &&
                    dialogue_ended(&data->dialogue) &&
                    data->active_guide;

    if (has_next) {
        int ix = dialogue.x + dialogue.w - GSH_NEXT_W - 14;
        int iy = dialogue.y + dialogue.h - GSH_NEXT_H - 14;
        next_tip(ix, iy, data->next_anim++);
        text("CLICK", ix - 72, iy - 4, GSH_FLAME, FONT_KALNIA, TRUE);
        is_bg_dirty(TRUE);
    } else if (!options_visible) {
        data->next_anim = 0;
    }

    BOOL ask_hover = (data->hover == GSH_UI_ASK);
    BOOL ask_pressed = ask_hover && (data->press == GSH_UI_ASK);
    BOOL close_hover = (data->hover == GSH_UI_CLOSE);
    BOOL close_pressed = close_hover && (data->press == GSH_UI_CLOSE);
    gsh_draw_square_button(&close, close_hover, close_pressed);
    gsh_draw_close_icon(&close, close_hover ? GSH_TEXT : GSH_FLAME, close_pressed ? 1 : 0);
    gsh_draw_square_button(&ask, ask_hover, ask_pressed);
    gsh_draw_magnifier(&ask, ask_hover ? GSH_TEXT : GSH_FLAME, ask_pressed ? 1 : 0);

    if (typing) is_bg_dirty(TRUE);
}

static void skip_dialogue(GSHData* data) {
    if (!data) return;
    if (!dialogue_ended(&data->dialogue)) {
        dialogue_skip(&data->dialogue);
        is_bg_dirty(TRUE);
        return;
    }

    if (data->active_guide && data->dialogue_page < data->active_guide->page_count - 1) {
        data->dialogue_page++;
        gsh_say(data, data->active_guide->pages[data->dialogue_page]);
    } else if (data->active_guide) {
        data->active_guide = NULL;
        data->dialogue_page = -1;
        data->show_options = TRUE;
        data->option_keyboard_selected = FALSE;
        gsh_set_sprite(data, KAELA_DEFAULT);
        gsh_say(data, GSH_DEFAULT_DIALOGUE);
    }
}

static void gsh_select_option(GSHData* data, int option) {
    if (!data || !gsh_options_visible(data)) return;
    data->option_selected = option;
    data->active_guide = option == 0 ? &guide_sys : &guide_whatsnew;
    data->dialogue_page = 0;
    data->show_options = FALSE;
    gsh_say(data, data->active_guide->pages[0]);
}

#define GSH_TASKBAR_ICON_COUNT 11
#define GSH_LOCATION_BIBOO (GSH_TASKBAR_ICON_COUNT + 1)
#define GSH_LOCATION_ASK_BUTTON (GSH_LOCATION_BIBOO + 1)
#define GSH_LOCATION_CLOSE_BUTTON (GSH_LOCATION_ASK_BUTTON + 1)
#define GSH_LOCATION_SELF (GSH_LOCATION_CLOSE_BUTTON + 1)
#define GSH_LOCATION_GSH_ICON (GSH_LOCATION_SELF + 1)
#define GSH_LOCATION_GSH_SPRITE (GSH_LOCATION_GSH_ICON + 1)
#define GSH_GENERIC_GUIDE \
    (&app_guides[sizeof(app_guides) / sizeof(app_guides[0]) - 1])

static int gsh_location_bounds(int location_id, int* x, int* y, int* width, int* height, GSHData* data) {
    if (location_id <= -2) {
        int window_id = -location_id - 2;
        for (int i = 0; i < get_win_count(); i++) {
            Window* win = get_win(i);
            if (!win || win->id != window_id) continue;
            *x = win->x;
            *y = win->y;
            *width = win->width;
            *height = win->height;
            return TRUE;
        }
        return FALSE;
    }
    if (location_id == GSH_LOCATION_ASK_BUTTON) {
        GSHRect dialogue, ask;
        gsh_layout(&dialogue, &ask);
        *x = ask.x;
        *y = ask.y;
        *width = ask.w;
        *height = ask.h;
        return TRUE;
    }
    if (location_id == GSH_LOCATION_CLOSE_BUTTON) {
        GSHRect dialogue, ask;
        gsh_layout(&dialogue, &ask);
        *x = ask.x;
        *y = dialogue.y;
        *width = ask.w;
        *height = GSH_BUTTON_SIZE;
        return TRUE;
    }
    if (location_id == GSH_LOCATION_SELF) {
        GSHRect dialogue, ask;
        gsh_layout(&dialogue, &ask);
        *x = dialogue.x;
        *y = dialogue.y;
        *width = dialogue.w;
        *height = dialogue.h;
        return TRUE;
    }
    if (location_id == GSH_LOCATION_GSH_SPRITE) {
        if (!data || !data->sprite.pixels || data->sprite.w <= 0 || data->sprite.h <= 0)
            return FALSE;
        *x = data->sprite_x;
        *y = vbe_get_height() - data->sprite.h;
        *width = data->sprite.w;
        *height = data->sprite.h;
        return TRUE;
    }
    if (location_id == GSH_LOCATION_GSH_ICON) {
        const FontInfo* font = get_font_info(FONT_DEFAULT);
        *x = (int)vbe_get_width() - 62;
        *y = 50;
        *width = 50;
        *height = 50 + (font ? font->height + 3 : 0);
        return TRUE;
    }
    if (location_id == 0) {
        *x = CLOCK_X - 4;
        *y = CLOCK_Y - 5;
        *width = 148;
        *height = 38;
        return TRUE;
    }
    if (location_id >= 1 && location_id <= GSH_TASKBAR_ICON_COUNT)
        return desktop_icon_bounds(location_id - 1, x, y, width, height);
    if (location_id == GSH_LOCATION_BIBOO)
        return beebs_get_bounds(x, y, width, height);
    return FALSE;
}

static int gsh_location_hit_test(int x, int y, void* context) {
    GSHData* data = (GSHData*)context;
    int left, top, width, height;

    if (gsh_location_bounds(GSH_LOCATION_BIBOO, &left, &top, &width, &height, data) &&
        x >= left && x < left + width && y >= top && y < top + height)
        return GSH_LOCATION_BIBOO;

    int ui = gsh_hit(x, y, data);
    if (ui == GSH_UI_ASK) return GSH_LOCATION_ASK_BUTTON;
    if (ui == GSH_UI_CLOSE) return GSH_LOCATION_CLOSE_BUTTON;
    if (ui == GSH_UI_DIALOGUE) return GSH_LOCATION_SELF;

    if (gsh_location_bounds(GSH_LOCATION_GSH_SPRITE, &left, &top, &width, &height, data) &&
        x >= left && x < left + width && y >= top && y < top + height)
        return GSH_LOCATION_GSH_SPRITE;

    for (int i = get_win_count() - 1; i >= 0; i--) {
        Window* win = get_win(i);
        if (!win || win->width <= 0 || win->height <= 0)
            continue;
        if (x >= win->x && x < win->x + win->width &&
            y >= win->y && y < win->y + win->height)
            return -(win->id + 2);
    }

    if (gsh_location_bounds(GSH_LOCATION_GSH_ICON, &left, &top, &width, &height, data) &&
        x >= left && x <= left + width && y >= top && y < top + height)
        return GSH_LOCATION_GSH_ICON;

    for (int location_id = 1; location_id <= GSH_TASKBAR_ICON_COUNT; location_id++) {
        if (gsh_location_bounds(location_id, &left, &top, &width, &height, data) &&
            x >= left && x < left + width && y >= top && y < top + height)
            return location_id;
    }
    if (gsh_location_bounds(0, &left, &top, &width, &height, data) &&
        x >= left && x < left + width && y >= top && y < top + height)
        return 0;
    return -1;
}

static const Guide* gsh_guide_for_window(Window* win) {
    if (!win) return NULL;
    Process* process = get_process(win->pid);
    int guide_count = (int)(sizeof(app_guides) / sizeof(app_guides[0]));
    for (int i = 0; i < guide_count; i++) {
        const Guide* guide = &app_guides[i];
        if ((process && process->name && guide->process_name && strcmp(process->name, guide->process_name) == 0) ||
            (win->title && guide->window_title && strcmp(win->title, guide->window_title) == 0))
            return guide;
    }
    return NULL;
}

static void gsh_explain_location(int location_id, void* context) {
    GSHData* data = (GSHData*)context;
    if (!data) return;
    gsh_set_sprite(data, KAELA_DEFAULT);

    if (location_id <= -2) {
        int window_id = -location_id - 2;
        Window* selected = NULL;
        for (int i = 0; i < get_win_count(); i++) {
            Window* win = get_win(i);
            if (win && win->id == window_id) {
                selected = win;
                break;
            }
        }
        if (!selected) return;
        data->active_guide = gsh_guide_for_window(selected);
        data->show_options = FALSE;
        if (data->active_guide) {
            data->dialogue_page = 0;
            gsh_say(data, data->active_guide->pages[0]);
        } else {
            data->dialogue_page = -1;
            gsh_say(data, GSH_DEFAULT_DIALOGUE);
        }
    } else if (location_id >= 1 && location_id <= GSH_TASKBAR_ICON_COUNT) {
        data->active_guide = &app_guides[location_id - 1];
        data->show_options = FALSE;
        data->dialogue_page = 0;
        gsh_say(data, data->active_guide->pages[0]);
    } else if (location_id == 0) {
        data->active_guide = NULL;
        data->dialogue_page = -1;
        data->show_options = FALSE;
        time_t current_time;
        char formatted_time[9];
        char message[72];
        get_time(&current_time);
        format_time(&current_time, formatted_time);
        snprintf(message, sizeof(message), "[RIZZ]Kronii says it's %s!", formatted_time);
        gsh_say(data, message);
    } else if (location_id == GSH_LOCATION_BIBOO) {
        data->active_guide = &gsh_biboo_guide;
        data->show_options = FALSE;
        data->dialogue_page = 0;
        gsh_say(data, data->active_guide->pages[0]);
    } else if (location_id == GSH_LOCATION_SELF ||
               location_id == GSH_LOCATION_GSH_ICON ||
               location_id == GSH_LOCATION_GSH_SPRITE) {
        data->active_guide = NULL;
        int guide_count = (int)(sizeof(app_guides) / sizeof(app_guides[0]));
        for (int i = 0; i < guide_count; i++) {
            if (app_guides[i].process_name &&
                strcmp(app_guides[i].process_name, "GSH") == 0) {
                data->active_guide = &app_guides[i];
                break;
            }
        }
        if (!data->active_guide) return;
        data->show_options = FALSE;
        data->dialogue_page = 0;
        gsh_say(data, data->active_guide->pages[0]);
    } else if (location_id == GSH_LOCATION_ASK_BUTTON) {
        data->active_guide = NULL;
        data->dialogue_page = -1;
        data->show_options = TRUE;
        data->option_keyboard_selected = FALSE;
        gsh_say(data, GSH_DEFAULT_DIALOGUE);
    } else if (location_id == GSH_LOCATION_CLOSE_BUTTON) {
        gsh_close(data);
        return;
    } else {
        return;
    }
    data->location_pick_active = FALSE;
    is_bg_dirty(TRUE);
}

static void gsh_highlight_location(int location_id, void* context) {
    GSHData* data = (GSHData*)context;
    if (location_id == GSH_LOCATION_GSH_SPRITE && data && data->sprite.pixels) {
        int screen_w = vbe_get_width();
        int screen_h = vbe_get_height();
        int y0 = screen_h - data->sprite.h;
        int col_start = data->sprite_x < 0 ? -data->sprite_x : 0;
        int col_end = data->sprite.w;
        BOOL flip = is_img_rows_b_up();

        if (data->sprite_x + col_end > screen_w)
            col_end = screen_w - data->sprite_x;

        for (int row = 0; row < data->sprite.h; row++) {
            int py = y0 + row;
            if (py < 0 || py >= screen_h) continue;
            int src_row = flip ? data->sprite.h - 1 - row : row;
            const uint8* line = data->sprite.pixels + src_row * data->sprite.w * 4;
            for (int col = col_start; col < col_end; col++) {
                if (line[col * 4 + 3] != 0)
                    pixel(data->sprite_x + col, py, RGBA(255, 244, 204, 35));
            }
        }
        return;
    }

    int x, y, width, height;
    if (gsh_location_bounds(location_id, &x, &y, &width, &height, data)) {
        rect(x, y, width, height, RGBA(255, 244, 204, 35));
    }
}

static void gsh_cancel_location_pick(void* context) {
    GSHData* data = (GSHData*)context;
    if (!data) return;
    data->location_pick_active = FALSE;
    data->active_guide = NULL;
    data->dialogue_page = -1;
    data->show_options = TRUE;
    data->option_keyboard_selected = FALSE;
    gsh_say(data, GSH_DEFAULT_DIALOGUE);
}

static void arm_location_pick(GSHData* data) {
    if (!data) return;
    gsh_set_sprite(data, KAELA_DEFAULT);

    data->active_guide = NULL;
    data->dialogue_page = -1;
    data->show_options = FALSE;
    gsh_say(data, "Click on something and I'll tell you about it!");
    data->location_pick_active = TRUE;
    gsh_start_loc(gsh_location_hit_test, gsh_explain_location, gsh_highlight_location, gsh_cancel_location_pick, data);
}

static BOOL gsh_overlay_mouse(int mx, int my, BOOL left, void* context) {
    GSHData* data = (GSHData*)context;
    if (!data) return FALSE;

    int over = gsh_biboo_at(mx, my) ? GSH_UI_NONE : gsh_hit(mx, my, data);
    if (over != data->hover) {
        data->hover = over;
        is_bg_dirty(TRUE);
    }

    if (left && !data->left_was_down) {
        data->press = over;
        if (over != GSH_UI_NONE) is_bg_dirty(TRUE);
    }

    BOOL consumed = (data->press != GSH_UI_NONE) || (over != GSH_UI_NONE && !left && !data->left_was_down);

    if (!left && data->left_was_down) {
        int pressed = data->press;
        data->press = GSH_UI_NONE;
        data->left_was_down = FALSE;
        if (pressed != GSH_UI_NONE) {
            is_bg_dirty(TRUE);
            if (pressed == over) {
                if (pressed == GSH_UI_ASK) arm_location_pick(data);
                else if (pressed == GSH_UI_DIALOGUE) skip_dialogue(data);
                else if (pressed == GSH_OPT_SYS) {
                    gsh_select_option(data, 0);
                } else if (pressed == GSH_OPT_WHATSNEW) {
                    gsh_select_option(data, 1);
                } else if (pressed == GSH_UI_CLOSE) {
                    gsh_close(data);
                    return TRUE;
                }
            }
        }
        return consumed;
    }

    data->left_was_down = left;
    return consumed;
}

static void gsh_close(GSHData* data) {
    if (!data) return;
    int pid = data->pid;

    senpai_tax = FALSE;
    if (data->location_pick_active) cancel_picker();
    gui_gsh_clear(data);
    gsh_free_sprite(&data->sprite);

    Process* process = get_process(pid);
    if (process) process->data = NULL;
    kfree(data);
    g_gsh = NULL;

    is_bg_dirty(TRUE);
    cleanup_process(pid);
}

void launch_gsh(void) {
    if (g_gsh) { gsh_close(g_gsh); return; }

    Process* process = create_process("GSH");
    if (!process) return;

    GSHData* data = (GSHData*)kmalloc(sizeof(GSHData));
    if (!data) {
        cleanup_process(process->pid);
        return;
    }
    memset(data, 0, sizeof(*data));
    senpai_tax = TRUE;
    data->pid = process->pid;
    data->dialogue_page = -1;
    data->show_options = TRUE;
    data->hover = GSH_UI_NONE;
    data->press = GSH_UI_NONE;
    process->data = data;
    process->proc_isowner = TRUE;

    chattheme mommy = {
        .bg = GSH_IRON_FILL,
        .border_lo = GSH_EMBER_ORANGE,
        .border_hi = GSH_BLOOD,
        .text = GSH_TEXT,
        .dropsh = GSH_SHADOW
    };
    dialogue_init(&data->dialogue, NULL, 0, &mommy);
    dialogue_set(&data->dialogue, GSH_DEFAULT_DIALOGUE);

    gsh_set_sprite(data, KAELA_DEFAULT);
    g_gsh = data;
    gui_gsh_init(gsh_overlay_draw, gsh_overlay_mouse, data);
}