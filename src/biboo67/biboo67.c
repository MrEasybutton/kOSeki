#include "biboo67/biboo67.h"
#include "procsys.h"
#include "graphics.h"
#include "vesa.h"
#include "fat32.h"
#include "kheap.h"
#include "string.h"
#include "serial.h"
#include "bae.h"
#include "ac97.h"
#include "mp3.h"
#include "gui.h"
#include "keyboard.h"
#include "utils.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_STDIO
#define STBI_MALLOC(sz) kmalloc(sz)
#define STBI_REALLOC(p, sz) krealloc(p, sz)
#define STBI_FREE(p) kfree(p)
#define STBI_ONLY_PNG
#define STBI_SUPPORT_ZLIB
#define STBI_ASSERT(x)
#define NDEBUG
#include "apps/stb_image.h"

extern uint32 timer_ticks;
extern void is_bg_dirty(BOOL dirty);
extern BOOL ita_active(void);

#define ANIMFRAMES 24
#define BIBOO_MARGIN_X 24
#define BIBOO_MARGIN_Y 24

#define BRAIN_TICKS 67
#define ACT_FLOOR (4 * BRAIN_TICKS)
#define ACT_CEIL (14 * BRAIN_TICKS)

#define SPRITE_SCALEDOWN 3
#define GRAVITY 0.5
#define FRICTION 1

#define HITBOX_PAD 3
#define WINLAND_MARGIN 8
#define WINLAND_OFS 8
#define WINLAND_H_INSET 60
#define THROW_MAX_VEL 16
#define THROW_SENS_X 4
#define YEET_SPEED_MIN 12
#define YEET_DIST_MIN 167
#define YEET_DIST_CAP 320
#define THROW_GLIDE_MAX_VX 22
#define THROW_GLIDE_MAX_VY 13
#define THROW_BOOST_MIN 80
#define THROW_BOOST_RANGE 60
#define THROW_AIR_DRAG_TICKS 6
#define WIPE_FRAMES 4
#define WOAH_FRAMES 4
#define WOAH_DELAY_TICK 12
#define WOAH_FALL_THRESH 20

#define BAT_FRAMES 5
#define BAT_ANIM_DELAY_TICK 8
#define BIBOO_BAT_WAIT_TICKS 5

#define PEBBLE_THRUST_VX 20
#define PEBBLE_THRUST_VY -20

#define PEBBLE_BOUNCE_DAMPEN 0.42f
#define PEBBLE_FLOOR_FRICTION 0.67f
#define PEBBLE_SPIN_DAMPEN 0.88f
#define PEBBLE_MIN_BOUNCE_VEL 2.4f
#define PEBBLE_SPIN_FROM_VX 0.12f
#define PEBBLE_MAX_BOUNCES 6
#define PEBBLE_STUCK_RADIUS 6

#define SHADOW_H 18
#define SHADOW_ALPHA 72
#define SHADOW_MAX_LIFT 420

#define WALK_FRAMES 6
#define WALK_ANIM_DELAY_TICK 6
#define WALK_SPEED 2
#define WALK_MIN_DISTANCE 67
#define WALK_MAX_DISTANCE 670

#define JUMP_VEL -14
#define FOLLOW_CHANCE 67
#define SAFEREGION 4

#define MAX_PLATFORM_NODES (MAX_WINDOWS * (MAX_WINDOWS + 1) + 1)
#define MAX_ROUTE_POINTS (MAX_PLATFORM_NODES + 1)

typedef struct {
    uint8* frames[BAT_FRAMES];
    int w[BAT_FRAMES];
    int h[BAT_FRAMES];
    int frame_counts;
    BOOL try_load;

    BOOL pending;
    uint32 wait_start;
    BOOL playing;
    int current;
    uint32 prev_tick;
} TripTState;

typedef struct {
    uint8* pixels;
    int w, h;

    BOOL active;
    int x, y;
    int vel_x;
    float vel_y;
    float angle; // rad
    float angular_vel;
    BOOL thrust_done;
    int bounce_count;
    int last_land_x;
    int last_land_y;
    BOOL has_last_land;
    int prev_land_x;
    int prev_land_y;
    BOOL has_prev_land;
    uint32 last_phys_tick;
    BOOL resting;
} PebbleState;

typedef struct {
    uint8* frames[WIPE_FRAMES];
    int w[WIPE_FRAMES];
    int h[WIPE_FRAMES];
    int count;
} ActAnim;

typedef struct {
    uint8* frames[WOAH_FRAMES];
    int w[WOAH_FRAMES];
    int h[WOAH_FRAMES];
    int count;
    int current;
    uint32 prev_tick;
    BOOL was_falling;
} WoahAnim;

typedef struct {
    uint8* frames[WALK_FRAMES];
    int w[WALK_FRAMES];
    int h[WALK_FRAMES];
    int count;
    int current;
    uint32 prev_tick;
} WalkAnim;

typedef struct {
    Window* window;
    int window_id;
    int original_y;
    int last_y;
    int offset;
    int start_offset;
    int target_offset;
    uint32 start_tick;
    BOOL animating;
} WinSink;

typedef struct {
    uint8** frames;
    int widths[ANIMFRAMES];
    int heights[ANIMFRAMES];

    int frame_counts;
    int idle_count;
    uint8* idle_frames[ANIMFRAMES];
    int current;
    uint32 prev_tick;

    int pos_x;
    int pos_y;
    int vel_x;
    float vel_y;

    BOOL dragging;
    BOOL grabbed;
    BOOL is_playing;
    int act_itercount;
    int act_itertarget;

    ActAnim act;

    int drag_ofs_x;
    int drag_ofs_y;
    int drag_dir;
    BOOL is_hover;

    uint8* lift_pixels;
    int lift_w;
    int lift_h;

    WoahAnim woah;

    BOOL try_act;
    BOOL try_lift;
    BOOL try_woah;
    BOOL airborne;
    BOOL jump_active;
    int jump_start_y;
    int jump_apex_y;
    int fall_origin_y;

    int throw_svx;
    int throw_svy;
    int throw_dist;
    BOOL gliding;
    uint32 glide_tick;

    WalkAnim walk;
    BOOL try_walk;

    BOOL is_walking;
    int walk_dir;
    uint32 wander_next_tick;

    int walk_start_x;
    int walk_target;

    BOOL follow_cursor;
    int path_target_x;
    int path_target_y;
    int hitbox_h;
    int route_x[MAX_ROUTE_POINTS];
    int route_y[MAX_ROUTE_POINTS];
    int route_count;

    uint8* hitbox_mask;
    int hitbox_w;
    int hitbox_mask_h;

    WinSink sink_cands[MAX_WINDOWS];

    Window* support_win;
    int support_win_id;
    int support_x;
    int support_y;

    TripTState bat;
    PebbleState pebble;
} BeebsState;

typedef struct {
    int left;
    int right;
    int y;
} BeebsPlatform;

typedef struct {
    int left;
    int right;
} BeebsSpan;

static BeebsState* g_beebs_state = NULL;
BOOL senpai_tax = FALSE;
static BOOL g_win_sink = TRUE;
static sint16* g_tinktink_pcm = NULL;
static uint32 g_tinktink_samples = 0;
static uint16 g_tinktink_sample_rate = 0;
static BOOL g_tinktink_load_attempted = FALSE;
static BOOL g_tinktink_play_error_logged = FALSE;

#define SINK_DIST 12
#define SINK_TICKS 16

static BOOL is_win_sinking(const BeebsState* state) {
    if (!state) return FALSE;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        if (state->sink_cands[i].window && state->sink_cands[i].animating) return TRUE;
    }
    return FALSE;
}

static BOOL pebl_flying(const PebbleState* pebl) {
    return pebl->active && (!pebl->thrust_done || !pebl->resting || pebl->vel_x != 0 || fabs(pebl->angular_vel) > 0.001f);
}

BOOL beebs_allow_redraw(void) {
    BeebsState* state = g_beebs_state;
    return state && (state->dragging || state->is_playing || state->is_walking ||
                     state->airborne || state->gliding || state->bat.pending || state->bat.playing ||
                     pebl_flying(&state->pebble) || state->woah.was_falling ||
                     is_win_sinking(state));
}

BOOL beebs_frame_hungy(void) {
    BeebsState* state = g_beebs_state;
    if (!state || state->frame_counts <= 0) return FALSE;
    return beebs_allow_redraw() ||
           (!state->follow_cursor && timer_ticks >= state->wander_next_tick) ||
           timer_ticks - state->prev_tick >= BRAIN_TICKS;
}

BOOL beebs_allow_partial(void) {
    BeebsState* state = g_beebs_state;
    return state && state->is_walking && !state->dragging &&
           !state->airborne && !state->follow_cursor &&
           !state->is_playing && !state->bat.pending &&
           !state->bat.playing && !state->pebble.active;
}

BOOL beebs_get_bounds(int* x, int* y, int* width, int* height) {
    BeebsState* state = g_beebs_state;
    if (!state || state->frame_counts <= 0 || state->widths[0] <= 0 ||
        state->hitbox_h <= 0) return FALSE;

    if (x) *x = state->pos_x;
    if (y) *y = state->pos_y + 12;
    if (width) *width = state->widths[0];
    if (height) *height = state->hitbox_h;
    return TRUE;
}

static void formatframe(int index, const char* folder, char* out_path, int out_size) {
    char index_buf[8];
    int digits = 0;
    int tmp = index;

    while (tmp > 0) { tmp /= 10; digits++; }

    if (digits <= 0) digits = 1;
    int pad = 4 - digits;
    if (pad < 0) pad = 0;

    int pos = 0;
    for (int i = 0; i < pad; i++) {
        index_buf[pos++] = '0';
    }

    char num_buf[8];
    snprintf(num_buf, sizeof(num_buf), "%d", index);
    for (int i = 0; num_buf[i] != '\0' && pos < (int)sizeof(index_buf) - 1; i++) {
        index_buf[pos++] = num_buf[i];
    }
    index_buf[pos] = '\0';

    snprintf(out_path, out_size, "/SYSTEM/biboo67/%s/frame%s.png", folder, index_buf);
}

static BOOL load_frame_r(const char* path, uint8** out_pixels, int* out_w, int* out_h) {
    if (!path || !out_pixels || !out_w || !out_h) return FALSE;

    *out_pixels = NULL;
    *out_w = 0; *out_h = 0;

    FAT_dirent* dirent = fat_find_file(path);
    if (!dirent) {
        kprint("beebs_load_frame_r: dirent NOT FOUND for %s\n", path);
        return FALSE;
    }

    char* file_data = fat_read_file((char*)path);
    if (!file_data) {
        // kprint("beebs_load_frame_r: fat_read_file FAILED for %s (size=%d)\n", path, dirent->Size);
        kfree(dirent);
        return FALSE;
    }

    // kprint("beebs_load_frame_r: %s hbytes:", path);
    // for (int hb = 0; hb < 32 && hb < dirent->Size; hb++) kprint(" %02x", (uint8)file_data[hb]);
    // kprint("\n");

    int width = 0; int height = 0;
    int channels = 0;
    uint8* pixels = stbi_load_from_memory((const stbi_uc*)file_data, (int)dirent->Size, &width, &height, &channels, 4);
    if (!pixels) {
        kprint("beebs_load_frame_r: stbi FAILED for %s: %s\n", path, stbi_failure_reason());
    } else {
        kprint("beebs_load_frame_r: %s size=%d decoded=%p w=%d h=%d ch=%d\n", path, dirent->Size, (void*)pixels, width, height, channels);
    }
    kfree(file_data);
    kfree(dirent);

    if (!pixels || width <= 0 || height <= 0) return FALSE;

    *out_pixels = pixels;
    *out_w = width;
    *out_h = height;
    return TRUE;
}

static uint8* scaledown(const uint8* src, int src_w, int src_h, int* out_w, int* out_h) {
    if (!src || src_w <= 0 || src_h <= 0) return NULL;

    int dst_w = src_w / SPRITE_SCALEDOWN;
    int dst_h = src_h / SPRITE_SCALEDOWN;
    if (dst_w <= 0 || dst_h <= 0) return NULL;

    uint8* dst = (uint8*)kmalloc((uint32)(dst_w * dst_h * 4));
    if (!dst) return NULL;

    for (int row = 0; row < dst_h; row++) {
        int src_row = row * SPRITE_SCALEDOWN;
        if (is_img_rows_b_up()) src_row = src_h - 1 - src_row;
        for (int col = 0; col < dst_w; col++) {
            int src_col = col * SPRITE_SCALEDOWN;
            int src_index = (src_row * src_w + src_col) * 4;
            int dst_index = (row * dst_w + col) * 4;
            dst[dst_index + 0] = src[src_index + 0];
            dst[dst_index + 1] = src[src_index + 1];
            dst[dst_index + 2] = src[src_index + 2];
            dst[dst_index + 3] = src[src_index + 3];
        }
    }

    *out_w = dst_w;
    *out_h = dst_h;
    return dst;
}

static BOOL load_frame(const char* path, uint8** out_pixels, int* out_w, int* out_h) {
    uint8* full_pixels = NULL;
    int full_w = 0, full_h = 0;

    if (!load_frame_r(path, &full_pixels, &full_w, &full_h)) return FALSE;

    int scaled_w = 0, scaled_h = 0;
    uint8* scaled_pixels = scaledown(full_pixels, full_w, full_h, &scaled_w, &scaled_h);
    STBI_FREE(full_pixels);

    if (!scaled_pixels) return FALSE;

    *out_pixels = scaled_pixels;
    *out_w = scaled_w;
    *out_h = scaled_h;
    return TRUE;
}

static int load_frameset(const char* folder, uint8** frames, int* w, int* h, int max_frames) {
    char frame_path[256];
    int count = 0;
    for (int i = 0; i < max_frames; i++) {
        formatframe(i, folder, frame_path, sizeof(frame_path));
        if (!load_frame(frame_path, &frames[i], &w[i], &h[i])) break;
        count++;
    }
    return count;
}

static BOOL build_hitbox(BeebsState* state) {
    if (!state || !state->idle_frames[0] || state->widths[0] <= 0 || state->heights[0] <= 0) {
        return FALSE;
    }

    int source_w = state->widths[0];
    int source_h = state->heights[0];
    int mask_w = source_w + HITBOX_PAD * 2;
    int mask_h = source_h + HITBOX_PAD * 2;
    uint8* mask = (uint8*)kmalloc((uint32)(mask_w * mask_h));
    if (!mask) return FALSE;

    memset(mask, 0, (uint32)(mask_w * mask_h));
    for (int row = 0; row < source_h; row++) {
        for (int col = 0; col < source_w; col++) {
            int source_index = (row * source_w + col) * 4;
            uint8 r = state->idle_frames[0][source_index + 0];
            uint8 g = state->idle_frames[0][source_index + 1];
            uint8 b = state->idle_frames[0][source_index + 2];
            uint8 a = state->idle_frames[0][source_index + 3];
            if (a == 0 || (r == 0 && g == 0 && b == 0)) continue;

            for (int mask_row = row; mask_row <= row + HITBOX_PAD * 2; mask_row++) {
                for (int mask_col = col; mask_col <= col + HITBOX_PAD * 2; mask_col++) {
                    mask[mask_row * mask_w + mask_col] = 1;
                }
            }
        }
    }

    state->hitbox_mask = mask;
    state->hitbox_w = mask_w;
    state->hitbox_mask_h = mask_h;
    return TRUE;
}

static void valid_lift(BeebsState* state);
static void valid_woah(BeebsState* state);
static void valid_walk(BeebsState* state);

static Window* get_sink_win(const WinSink* sink) {
    if (!sink || !sink->window) return NULL;
    for (int i = 0; i < get_win_count(); i++) {
        Window* win = get_win(i);
        if (win == sink->window && win->id == sink->window_id) {
            return win;
        }
    }
    return NULL;
}

static WinSink* get_sink_slot(BeebsState* state, const Window* win) {
    if (!state || !win) return NULL;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        WinSink* sink = &state->sink_cands[i];
        if (sink->window == win && sink->window_id == win->id)
            return sink;
    }
    return NULL;
}

static WinSink* new_sink_slot(BeebsState* state, Window* win, uint32 now) {
    if (!state || !win) return NULL;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        WinSink* sink = &state->sink_cands[i];
        if (!sink->window) {
            memset(sink, 0, sizeof(*sink));
            sink->window = win;
            sink->window_id = win->id;
            sink->original_y = win->y;
            sink->last_y = win->y;
            sink->start_tick = now;
            return sink;
        }
    }
    return NULL;
}

static Window* find_window(const Window* target, int id) {
    if (!target) return NULL;
    for (int i = 0; i < get_win_count(); i++) {
        Window* win = get_win(i);
        if (win == target && win->id == id) return win;
    }
    return NULL;
}

BOOL win_sink_on(void) { return g_win_sink; }
void set_win_sink(BOOL enabled) { g_win_sink = enabled; }

void biboo67_init(void) {
    if (g_beebs_state) return;

    Process* p = create_process("biboo67");
    if (!p) return;

    BeebsState* state = (BeebsState*)kmalloc(sizeof(BeebsState));
    if (!state) {
        cleanup_process(p->pid);
        return;
    }

    memset(state, 0, sizeof(*state));

    extern void splash();
    splash("jem will be here soon :D");

    state->frame_counts = load_frameset("bibooidle", state->idle_frames, state->widths, state->heights, ANIMFRAMES);

    state->frames = state->idle_frames;
    state->idle_count = state->frame_counts;
    state->hitbox_h = state->heights[0];
    if (!build_hitbox(state))
        kprint("[biboo67] hitbox could not construct, fallback to rect\n");

    // lazy load the anims
    for (int i = 0; i < WIPE_FRAMES; i++) {
        state->act.frames[i] = NULL;
        state->act.w[i] = 0;
        state->act.h[i] = 0;
    }

    if (state->frame_counts <= 0) {
        for (int i = 0; i < ANIMFRAMES; i++) {
            if (state->idle_frames[i]) {
                STBI_FREE(state->idle_frames[i]);
                state->idle_frames[i] = NULL;
            }
        }
        kfree(state);
        cleanup_process(p->pid);
        return;
    }

    int screen_h = vbe_get_height();
    int scaled_h = state->heights[0];
    state->pos_x = 67;
    state->pos_y = screen_h - scaled_h - BIBOO_MARGIN_Y;

    p->data = state;
    p->proc_isowner = TRUE;
    g_beebs_state = state;

    valid_lift(state);
    valid_woah(state);
    valid_walk(state);

    state->wander_next_tick = timer_ticks + ACT_FLOOR;
}

static int visible_ledge(int win_index, const Window* win, int edge_y, BeebsSpan* spans) {
    int screen_w = (int)vbe_get_width();
    int screen_h = (int)vbe_get_height();
    if (edge_y < 0 || edge_y >= screen_h) return 0;

    spans[0].left = win->x > 0 ? win->x : 0;
    spans[0].right = win->x + win->width;
    if (spans[0].right > screen_w) spans[0].right = screen_w;
    if (spans[0].left >= spans[0].right) return 0;

    int count = 1;
    for (int i = win_index + 1; i < get_win_count(); i++) {
        Window* above = get_win(i);
        if (!above || edge_y < above->y || edge_y >= above->y + above->height)
            continue;

        int left = above->x;
        int right = above->x + above->width;
        for (int j = 0; j < count; j++) {
            if (right <= spans[j].left || left >= spans[j].right) continue;
            if (left <= spans[j].left && right >= spans[j].right) {
                for (int k = j; k + 1 < count; k++) spans[k] = spans[k + 1];
                count--;
                j--;
            } else if (left <= spans[j].left) {
                spans[j].left = right;
            } else if (right >= spans[j].right) {
                spans[j].right = left;
            } else {
                for (int k = count; k > j + 1; k--) spans[k] = spans[k - 1];
                spans[j + 1].left = right;
                spans[j + 1].right = spans[j].right;
                spans[j].right = left;
                count++;
                j++;
            }
        }
    }
    return count;
}

static BOOL ledge_under_pet(int win_index, const Window* win, int edge_y, int pet_left, int pet_right) {
    BeebsSpan spans[MAX_WINDOWS + 1];
    int count = visible_ledge(win_index, win, edge_y, spans);
    for (int i = 0; i < count; i++) {
        if (pet_right > spans[i].left && pet_left < spans[i].right) return TRUE;
    }
    return FALSE;
}

static void try_win_top(BeebsState* state, int frame_w, int frame_h, int prev_y) {
    if (!state || state->dragging || state->vel_y <= 0) return;

    int pet_left = state->pos_x + WINLAND_H_INSET;
    int pet_right = state->pos_x + frame_w - WINLAND_H_INSET;
    int pet_bottom = state->pos_y + frame_h;
    int prev_bottom = prev_y + frame_h;

    int landing_y = 0;
    int landing_pos_y = 0;
    BOOL found = FALSE;
    for (int i = 0; i < get_win_count(); i++) {
        Window* win = get_win(i);
        if (!win) continue;
        if (pet_right <= win->x || pet_left >= win->x + win->width) continue;

        int top_y = win->y + WINLAND_MARGIN;
        int bottom_y = win->y + win->height - WINLAND_MARGIN + 12;

        if (prev_bottom <= top_y && pet_bottom >= top_y &&
            (!found || top_y < landing_y) &&
            ledge_under_pet(i, win, win->y, pet_left, pet_right)) {
            landing_y = top_y;
            landing_pos_y = win->y - frame_h + WINLAND_OFS;
            found = TRUE;
        }

        if (prev_bottom <= bottom_y && pet_bottom >= bottom_y &&
            (!found || bottom_y < landing_y) &&
            ledge_under_pet(i, win, win->y + win->height - 1, pet_left, pet_right)) {
            landing_y = bottom_y;
            landing_pos_y = bottom_y - frame_h;
            found = TRUE;
        }
    }
    if (found) {
        state->pos_y = landing_pos_y;
        state->vel_y = 0.0f;
        state->airborne = FALSE;
        state->jump_active = FALSE;
    }
}

static void update_pos(BeebsState* state, int frame_w, int frame_h) {
    if (!state) return;

    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();

    if (!state->dragging) {
        int prev_x = state->pos_x;
        int prev_y = state->pos_y;
        BOOL was_airborne = state->airborne;

        state->vel_y += GRAVITY;
        state->pos_x += state->vel_x;
        state->pos_y += (int)state->vel_y;

        try_win_top(state, frame_w, frame_h, prev_y);
        if (state->jump_active && state->airborne &&
            state->pos_y < state->jump_apex_y) {
            state->jump_apex_y = state->pos_y;
        }
        if (state->vel_y > 0) state->airborne = TRUE;

        if (state->pos_x < 0) {
            state->pos_x = 0;
            state->vel_x = 0;
        } else if (state->pos_x + frame_w > screen_w) {
            state->pos_x = screen_w - frame_w;
            state->vel_x = 0;
        }

        if (state->pos_y < 0) {
            state->pos_y = 0;
            state->vel_y = 0.0f;
        } else if (state->pos_y + frame_h >= screen_h) {
            state->pos_y = screen_h - frame_h;
            state->vel_y = 0.0f;
            state->airborne = FALSE;
            state->jump_active = FALSE;
            state->vel_x -= (state->vel_x > 0) ? FRICTION : (state->vel_x < 0) ? -FRICTION : 0;
            if (fabs(state->vel_x) < FRICTION) state->vel_x = 0;
        }
        if (state->gliding) {
            BOOL on_floor = state->pos_y + frame_h >= screen_h;
            if (state->airborne) { //sum drag for the yeet
                if ((++state->glide_tick % THROW_AIR_DRAG_TICKS) == 0)
                    state->vel_x -= (state->vel_x > 0) ? 1 : (state->vel_x < 0) ? -1 : 0;
            } else if (!on_floor) {
                state->vel_x -= (state->vel_x > 0) ? FRICTION : (state->vel_x < 0) ? -FRICTION : 0;
                if (fabs(state->vel_x) < FRICTION) state->vel_x = 0;
            }
            if (!state->airborne && state->vel_x == 0) state->gliding = FALSE;
        }
        if (!state->airborne) state->jump_active = FALSE;
        if (was_airborne || state->airborne || state->vel_x != 0 || 
            state->pos_x != prev_x || state->pos_y != prev_y) {
            if (beebs_allow_partial()) gui_sprite_dirty();
            else is_bg_dirty(TRUE);
        }
    }
}

static BOOL standing_on_window(const BeebsState* state, int win_index, const Window* win, int frame_w, int frame_h) {
    if (!state || !win || state->dragging || state->airborne) return FALSE;

    int pet_left = state->pos_x + WINLAND_H_INSET;
    int pet_right = state->pos_x + frame_w - WINLAND_H_INSET;
    if (pet_right <= win->x || pet_left >= win->x + win->width) return FALSE;

    int top_platform_y = win->y - frame_h + WINLAND_OFS;
    int inner_platform_y = win->y + win->height - WINLAND_MARGIN + 12 - frame_h;
    int floor_platform_y = (int)vbe_get_height() - frame_h;
    if (inner_platform_y > floor_platform_y)
        inner_platform_y = floor_platform_y;
    int top_distance = state->pos_y - top_platform_y;
    int inner_distance = state->pos_y - inner_platform_y;
    if (top_distance < 0) top_distance = -top_distance;
    if (inner_distance < 0) inner_distance = -inner_distance;
    return (top_distance <= 2 &&
            ledge_under_pet(win_index, win, win->y, pet_left, pet_right)) ||
           (inner_distance <= 2 &&
            ledge_under_pet(win_index, win, win->y + win->height - 1,
                                  pet_left, pet_right));
}

static BOOL is_on_window(const BeebsState* state, int frame_w, int frame_h) {
    if (!state || state->dragging) return FALSE;
    if (state->airborne) return FALSE;
    for (int i = 0; i < get_win_count(); i++) {
        if (standing_on_window(state, i, get_win(i), frame_w, frame_h))
            return TRUE;
    }
    return FALSE;
}

static void update_supps(BeebsState* state, int frame_w, int frame_h, uint32 now) {
    if (!state) return;
    Window* prev_support = find_window(state->support_win, state->support_win_id);
    if (prev_support && !state->dragging) {
        int support_index = -1;
        for (int i = 0; i < get_win_count(); i++) {
            if (get_win(i) == prev_support) {
                support_index = i;
                break;
            }
        }
        int dx = prev_support->x - state->support_x;
        int dy = prev_support->y - state->support_y;
        if (support_index >= 0 && (dx != 0 || dy != 0) && dy <= 2) {
            int pet_left = state->pos_x + WINLAND_H_INSET;
            int pet_right = state->pos_x + frame_w - WINLAND_H_INSET;

            // overlap with prev support
            if (pet_right > state->support_x &&
                pet_left < state->support_x + prev_support->width) {
                int prev_top_platform_y = state->support_y - frame_h + WINLAND_OFS;
                int prev_inner_platform_y = state->support_y + prev_support->height -
                    WINLAND_MARGIN + 12 - frame_h;
                int top_distance = state->pos_y - prev_top_platform_y;
                int inner_distance = state->pos_y - prev_inner_platform_y;
                if (top_distance < 0) top_distance = -top_distance;
                if (inner_distance < 0) inner_distance = -inner_distance;
                Window prev_position = *prev_support;
                prev_position.x = state->support_x;
                prev_position.y = state->support_y;
                if ((top_distance <= 2 &&
                     ledge_under_pet(support_index, &prev_position, prev_position.y, pet_left, pet_right)) || (inner_distance <= 2 &&
                     ledge_under_pet(support_index, &prev_position, prev_position.y + prev_position.height - 1, pet_left, pet_right))) {
                    state->pos_x += dx;
                    if (state->pos_x < 0) state->pos_x = 0;
                    if (state->pos_x + frame_w > (int)vbe_get_width())
                        state->pos_x = (int)vbe_get_width() - frame_w;
                    if (dy < 0) {
                        state->pos_y += dy;
                        state->vel_y = 0.0f;
                        state->airborne = FALSE;
                        state->jump_active = FALSE;
                    }
                    is_bg_dirty(TRUE);
                }
            }
        }
    }

    Window* support_win = NULL;
    for (int i = 0; i < get_win_count(); i++) {
        Window* win = get_win(i);
        if (standing_on_window(state, i, win, frame_w, frame_h)) {
            support_win = win;
            break;
        }
    }

    if (g_win_sink && support_win &&
        !get_sink_slot(state, support_win))
        new_sink_slot(state, support_win, now);

    for (int i = 0; i < MAX_WINDOWS; i++) {
        WinSink* sink = &state->sink_cands[i];
        Window* win = get_sink_win(sink);
        if (!win) {
            memset(sink, 0, sizeof(*sink));
            continue;
        }

        sink->original_y += win->y - sink->last_y;
        int floor_clearance = (int)vbe_get_height() -
            (sink->original_y + win->height);
        if (floor_clearance < 0) floor_clearance = 0;
        if (floor_clearance > SINK_DIST) floor_clearance = SINK_DIST;
        int target_offset = g_win_sink && win == support_win
            ? floor_clearance : 0;
        if (target_offset != sink->target_offset) {
            sink->start_offset = sink->offset;
            sink->target_offset = target_offset;
            sink->start_tick = now;
            sink->animating = TRUE;
        }

        if (sink->animating) {
            uint32 elapsed = now - sink->start_tick;
            if (elapsed >= SINK_TICKS) {
                sink->offset = sink->target_offset;
                sink->animating = FALSE;
            } else {
                int progress = (int)((elapsed * 1000) / SINK_TICKS);
                int remaining = 1000 - progress;
                int eased = 1000 - (remaining * remaining * remaining) / 1000000;
                sink->offset = sink->start_offset + (sink->target_offset - sink->start_offset) * eased / 1000;
            }
        }

        int target_y = sink->original_y + sink->offset;
        if (win->y != target_y) {
            int delta_y = target_y - win->y;
            win->y = target_y;
            if (win == support_win) {
                state->pos_y += delta_y;
                int floor_y = (int)vbe_get_height() - frame_h;
                if (state->pos_y > floor_y) state->pos_y = floor_y;
            }
            is_bg_dirty(TRUE);
        }
        sink->last_y = win->y;

        if (!sink->animating && sink->target_offset == 0 &&
            sink->offset == 0)
            memset(sink, 0, sizeof(*sink));
    }

    // ok idk why she keeps sliding but its fine honestly
    if (support_win) {
        state->support_win = support_win;
        state->support_win_id = support_win->id;
        state->support_x = support_win->x;
        state->support_y = support_win->y;
    } else {
        state->support_win = NULL;
        state->support_win_id = 0;
        state->support_x = 0;
        state->support_y = 0;
    }
}

static void valid_bat(BeebsState* state) {
    if (!state || state->bat.try_load) return;
    state->bat.try_load = TRUE;

    state->bat.frame_counts = load_frameset("biboobat", state->bat.frames, state->bat.w, state->bat.h, BAT_FRAMES);

    if (!load_frame("/SYSTEM/biboo67/biboobat/pebblebat.png", &state->pebble.pixels, &state->pebble.w, &state->pebble.h)) {
        kprint("[biboo67] pebble load FAILED\n");
    }

    kprint("[biboo67] bat load frames=%d\n", state->bat.frame_counts);
}

static void shadow(int draw_x, int feet_y, int scaled_w, int screen_w, int screen_h) {
    int floor_y = screen_h;
    int lift = floor_y - feet_y;
    if (lift < 0) lift = 0;
    if (lift > SHADOW_MAX_LIFT) lift = SHADOW_MAX_LIFT;

    int shrink = (lift * 60) / SHADOW_MAX_LIFT;
    int shadow_w = scaled_w - (scaled_w * shrink) / 100;
    int shadow_h = SHADOW_H - (SHADOW_H * shrink) / 100;
    int alpha = SHADOW_ALPHA - (SHADOW_ALPHA * shrink) / 100;

    if (alpha <= 0) return;

    int center_x = draw_x + scaled_w / 2;
    int shadow_y = floor_y - (shadow_h / 2);
    int radius_x = shadow_w / 2;
    int radius_y = shadow_h / 2;

    if (radius_x <= 0 || radius_y <= 0) return;

    long rx2 = (long)radius_x * radius_x;
    long ry2 = (long)radius_y * radius_y;
    long denom = rx2 * ry2;
    for (int oy = 0; oy <= radius_y; oy++) {
        long ny = (long)oy * radius_x;
        long ny2 = ny * ny;

        int py_top = shadow_y - oy;
        int py_bot = shadow_y + oy;
        BOOL top_in = (py_top >= 0 && py_top < screen_h);
        BOOL bot_in = (oy != 0 && py_bot >= 0 && py_bot < screen_h);
        if (!top_in && !bot_in) continue;

        for (int ox = 0; ox <= radius_x; ox++) {
            long nx = (long)ox * radius_y;
            long dist2 = nx * nx + ny2;

            if (dist2 > denom) continue;

            long t2_scaled = (dist2 * 1000) / denom;
            int falloff = 1000 - (int)t2_scaled;
            int px_alpha = (alpha * falloff) / 1000;
            if (px_alpha <= 0) continue;

            uint32 colour = RGBA(0, 0, 0, px_alpha);
            int px_left = center_x - ox;
            int px_right = center_x + ox;
            BOOL left_in = (px_left >= 0 && px_left < screen_w);
            BOOL right_in = (ox != 0 && px_right >= 0 && px_right < screen_w);

            if (top_in) {
                if (left_in) pixel(px_left, py_top, colour);
                if (right_in) pixel(px_right, py_top, colour);
            }
            if (bot_in) {
                if (left_in) pixel(px_left, py_bot, colour);
                if (right_in) pixel(px_right, py_bot, colour);
            }
        }
    }
}

static BOOL test_hit(BeebsState* state, int mouse_x, int mouse_y) {
    if (!state) return FALSE;

    if (state->hitbox_mask) {
        int local_x = mouse_x - state->pos_x + HITBOX_PAD;
        int local_y = mouse_y - state->pos_y + HITBOX_PAD;
        if (local_x < 0 || local_x >= state->hitbox_w ||
            local_y < 0 || local_y >= state->hitbox_mask_h) return FALSE;
        return state->hitbox_mask[local_y * state->hitbox_w + local_x] != 0;
    }

    int frame_w = state->widths[state->current];
    int frame_h = state->heights[state->current];

    int left = state->pos_x - HITBOX_PAD;
    int top = state->pos_y - HITBOX_PAD;
    int right = state->pos_x + frame_w + HITBOX_PAD;
    int bottom = state->pos_y + frame_h + HITBOX_PAD;

    return mouse_x >= left && mouse_x < right && mouse_y >= top && mouse_y < bottom;
}

static void valid_lift(BeebsState* state) {
    if (!state || state->try_lift) return;
    state->try_lift = TRUE;

    BOOL lift_ok = load_frame("/SYSTEM/biboo67/beebsbrace.png", &state->lift_pixels, &state->lift_w, &state->lift_h);
    kprint("[biboo67] lift load ok=%d w=%d h=%d ptr=%p\n", lift_ok, state->lift_w, state->lift_h, (void*)state->lift_pixels);
}

static void valid_woah(BeebsState* state) {
    if (!state || state->try_woah) return;
    state->try_woah = TRUE;

    state->woah.count = load_frameset("biboowoah", state->woah.frames, state->woah.w, state->woah.h, WOAH_FRAMES);

    kprint("[biboo67] woah load frames=%d\n", state->woah.count);
}

static void valid_walk(BeebsState* state) {
    if (!state || state->try_walk) return;
    state->try_walk = TRUE;

    state->walk.count = load_frameset("biboowalk", state->walk.frames, state->walk.w, state->walk.h, WALK_FRAMES);

    kprint("[biboo67] walk load frames=%d\n", state->walk.count);
}

static BOOL load_tinktink(void) {
    static const char path[] = "/SYSTEM/biboo67/sfx/tinktink.mp3";
    if (g_tinktink_load_attempted) return g_tinktink_pcm != NULL;
    g_tinktink_load_attempted = TRUE;

    FAT_dirent* dirent = fat_find_file(path);
    if (!dirent) {
        kprint("[biboo67] tinktink sound not found\n");
        return FALSE;
    }
    uint32 file_size = dirent->Size;
    kfree(dirent);

    char* file_data = fat_read_file((char*)path);
    if (!file_data) {
        kprint("[biboo67] failed to read tinktink sound\n");
        return FALSE;
    }

    uint32 sample_count = 0;
    int sample_rate = 0;
    sint16* pcm = mp3_decode((const uint8*)file_data, file_size,
                            &sample_count, &sample_rate);
    kfree(file_data);
    if (!pcm || sample_count == 0 || sample_rate <= 0 || sample_rate > 65535) {
        if (pcm) kfree(pcm);
        kprint("[biboo67] failed to decode tinktink sound\n");
        return FALSE;
    }

    g_tinktink_pcm = pcm;
    g_tinktink_samples = sample_count;
    g_tinktink_sample_rate = (uint16)sample_rate;
    return TRUE;
}

static void play_tinktink(void) {
    if (!load_tinktink()) return;

    if (ac97_play_buffer(g_tinktink_pcm, g_tinktink_samples,
                         g_tinktink_sample_rate, NULL) < 0 &&
        !g_tinktink_play_error_logged) {
        kprint("[biboo67] failed to play tinktink sound\n");
        g_tinktink_play_error_logged = TRUE;
    }
}

static int eval_arch_reach(int rise) {
    if (rise <= 0) return 0;
    enum { MAX_CACHED_RISE = 128 * -JUMP_VEL };
    static sint16 reach_cache[MAX_CACHED_RISE + 1];
    if (rise > MAX_CACHED_RISE) return -1;
    if (reach_cache[rise]) return reach_cache[rise];

    float vel_y = JUMP_VEL;
    int offset_y = 0;
    for (int tick = 1; tick <= 128; tick++) {
        int previous_offset_y = offset_y;
        vel_y += GRAVITY;
        offset_y += (int)vel_y;
        if (vel_y > 0 && previous_offset_y <= -rise && offset_y >= -rise) {
            reach_cache[rise] = tick * WALK_SPEED;
            return reach_cache[rise];
        }
    }
    reach_cache[rise] = -1;
    return -1;
}

static int build_platforms(BeebsPlatform* platforms, int frame_w, int frame_h, int screen_w, int screen_h) {
    typedef struct {
        BOOL present;
        int x, y, width, height;
    } WindowGeometry;
    static WindowGeometry geometry[MAX_WINDOWS];
    static BeebsPlatform cached[MAX_PLATFORM_NODES];
    static int cached_count, cached_windows;
    static int cached_frame_w, cached_frame_h, cached_screen_w, cached_screen_h;
    static BOOL valid;
    int window_count = get_win_count();
    BOOL changed = !valid || cached_windows != window_count ||
        cached_frame_w != frame_w || cached_frame_h != frame_h ||
        cached_screen_w != screen_w || cached_screen_h != screen_h;
    for (int i = 0; i < window_count; i++) {
        Window* win = get_win(i);
        if (geometry[i].present != (win != NULL) ||
            (win && (geometry[i].x != win->x || geometry[i].y != win->y ||
                     geometry[i].width != win->width || geometry[i].height != win->height)))
            changed = TRUE;
    }
    if (!changed) {
        memcpy(platforms, cached, cached_count * sizeof(*platforms));
        return cached_count;
    }
    for (int i = 0; i < window_count; i++) {
        Window* win = get_win(i);
        geometry[i].present = win != NULL;
        if (win) {
            geometry[i].x = win->x;
            geometry[i].y = win->y;
            geometry[i].width = win->width;
            geometry[i].height = win->height;
        }
    }
    cached_windows = window_count;
    cached_frame_w = frame_w;
    cached_frame_h = frame_h;
    cached_screen_w = screen_w;
    cached_screen_h = screen_h;
    valid = TRUE;

    int max_x = screen_w - frame_w;
    if (max_x < 0) max_x = 0;

    platforms[0].left = 0;
    platforms[0].right = max_x;
    platforms[0].y = screen_h - frame_h;
    int count = 1;

    for (int i = 0; i < window_count; i++) {
        Window* win = get_win(i);
        if (!win) continue;

        for (int edge = 0; edge < 2; edge++) {
            int edge_y = edge == 0 ? win->y : win->y + win->height - 1;
            int platform_y = edge == 0 ? win->y - frame_h + WINLAND_OFS
                                       : win->y + win->height - WINLAND_MARGIN + 12 - frame_h;
            BeebsSpan spans[MAX_WINDOWS + 1];
            int span_count = visible_ledge(i, win, edge_y, spans);
            int first = count;
            for (int j = 0; j < span_count; j++) {
                int left = spans[j].left - frame_w + WINLAND_H_INSET + 1;
                int right = spans[j].right - WINLAND_H_INSET - 1;
                if (left < 0) left = 0;
                if (right > max_x) right = max_x;
                if (left > right) continue;
                if (count > first && left <= platforms[count - 1].right + 1) {
                    if (right > platforms[count - 1].right) {
                        platforms[count - 1].right = right;
                    }
                    continue;
                }
                platforms[count].left = left;
                platforms[count].right = right;
                platforms[count].y = platform_y;
                count++;
            }
        }
    }

    memcpy(cached, platforms, count * sizeof(*platforms));
    cached_count = count;
    return count;
}

static int best_match_x(const BeebsPlatform* platforms, int count, int x, int target_y, int frame_h) {
    int best = 0;
    for (int i = 1; i < count; i++) {
        if (x < platforms[i].left || x > platforms[i].right) continue;

        if (target_y < 0) {
            if (platforms[i].y < platforms[best].y) best = i;
        } else {
            int d_new = platforms[i].y + frame_h - target_y;
            int d_best = platforms[best].y + frame_h - target_y;
            if (d_new < 0) d_new = -d_new;
            if (d_best < 0) d_best = -d_best;
            if (d_new < d_best) best = i;
        }
    }
    return best;
}

static int get_closest(const BeebsState* state, const BeebsPlatform* platforms, int count) {
    int best = 0;
    int best_distance = 0x7fffffff;
    for (int i = 0; i < count; i++) {
        int x_distance = state->pos_x - platforms[i].right;
        if (state->pos_x < platforms[i].left)
            x_distance = platforms[i].left - state->pos_x;
        else if (state->pos_x <= platforms[i].right)
            x_distance = 0;
        int y_distance = state->pos_y - platforms[i].y;
        if (y_distance < 0) y_distance = -y_distance;
        if (x_distance > WALK_SPEED * 2 + SAFEREGION || y_distance > 12)
            continue;
        int distance = y_distance * 16 + x_distance;
        if (distance < best_distance) {
            best = i;
            best_distance = distance;
        }
    }
    return best;
}

static int eval_gap(const BeebsPlatform* a, const BeebsPlatform* b) {
    if (a->right < b->left) return b->left - a->right;
    if (b->right < a->left) return a->left - b->right;
    return 0;
}

static int eval_dist(const BeebsPlatform* platform, int x) {
    if (x < platform->left) return platform->left - x;
    if (x > platform->right) return x - platform->right;
    return 0;
}

static BOOL reachable(const BeebsPlatform* from, const BeebsPlatform* to) {
    int rise = from->y - to->y;
    if (rise > 6) {
        int reach = eval_arch_reach(rise);
        return reach >= 0 && eval_gap(from, to) <= reach;
    }

    if (rise >= -6) return FALSE;
    return to->left < from->left || to->right > from->right;
}

static int clamp_x(int x, int left, int right) {
    if (x < left) return left;
    if (x > right) return right;
    return x;
}

static void append_coord(BeebsState* state, int x, int y) {
    if (state->route_count >= MAX_ROUTE_POINTS){
        return;
    }
    state->route_x[state->route_count] = x;
    state->route_y[state->route_count] = y;
    state->route_count++;
}

static int eval_target(BeebsState* state, int final_target_x, int final_target_y,
                              int frame_w, int frame_h, int screen_w, int screen_h,
                              BOOL* out_shld_jump, BOOL* out_proceed) {
    BeebsPlatform platforms[MAX_PLATFORM_NODES];
    int count = build_platforms(platforms, frame_w, frame_h, screen_w, screen_h);
    int start = get_closest(state, platforms, count);
    int goal = best_match_x(platforms, count, final_target_x, final_target_y, frame_h);
    int previous[MAX_PLATFORM_NODES];
    int depth[MAX_PLATFORM_NODES];
    int queue[MAX_PLATFORM_NODES];
    int head = 0;
    int tail = 0;
    BOOL can_jump = state->pos_y > 36 + frame_h;

    *out_shld_jump = FALSE;
    *out_proceed = FALSE;
    state->route_count = 0;
    append_coord(state, state->pos_x + frame_w / 2, platforms[start].y + frame_h);
    if (goal == start) {
        int target_x = clamp_x(final_target_x, platforms[start].left, platforms[start].right);
        append_coord(state, target_x + frame_w / 2, platforms[start].y + frame_h);
        return target_x;
    }

    for (int i = 0; i < count; i++) {
        previous[i] = -1;
        depth[i] = -1;
    }
    queue[tail++] = start;
    depth[start] = 0;

    while (head < tail) {
        int from = queue[head++];
        for (int to = 0; to < count; to++) {
            BOOL moves_toward_target = final_target_x > platforms[from].right ? (platforms[to].right > platforms[from].right)
                                     : final_target_x < platforms[from].left ? platforms[to].left < platforms[from].left
                                     : TRUE;
            if (depth[to] >= 0 ||
                (from != 0 && !moves_toward_target) ||
                (!can_jump && platforms[from].y - platforms[to].y > 6) ||
                !reachable(&platforms[from], &platforms[to]))
                continue;
            previous[to] = from;
            depth[to] = depth[from] + 1;
            queue[tail++] = to;
            if (to == goal) break;
        }
        if (depth[goal] >= 0) break;
    }

    if (depth[goal] < 0) {
        int best_distance = eval_dist(&platforms[start], final_target_x);
        int best_depth = depth[start];
        goal = start;
        for (int i = 0; i < count; i++) {
            if (depth[i] < 0) continue;
            int distance = eval_dist(&platforms[i], final_target_x);
            if (distance < best_distance ||
                (distance == best_distance && depth[i] < best_depth)) {
                best_distance = distance;
                best_depth = depth[i];
                goal = i;
            }
        }
    }

    if (goal == start) {
        int target_x = clamp_x(final_target_x, platforms[start].left, platforms[start].right);
        append_coord(state, target_x + frame_w / 2, platforms[start].y + frame_h);
        return target_x;
    }

    int route_nodes[MAX_PLATFORM_NODES];
    int route_node_count = 0;
    for (int node = goal; node != start && node >= 0 && route_node_count < count;
         node = previous[node]) {
        route_nodes[route_node_count++] = node;
    }
    for (int i = route_node_count - 1; i >= 0; i--) {
        BeebsPlatform* platform = &platforms[route_nodes[i]];
        append_coord(state, (platform->left + platform->right) / 2 + frame_w / 2, platform->y + frame_h);
    }

    int next = goal;
    while (previous[next] != start && previous[next] >= 0) next = previous[next];

    BeebsPlatform* from = &platforms[start];
    BeebsPlatform* to = &platforms[next];
    *out_proceed = TRUE;
    int rise = from->y - to->y;
    if (rise > 6) {
        int reach = eval_arch_reach(rise);
        int launch_left = to->left - reach;
        int launch_right = to->right + reach;
        if (launch_left < from->left) launch_left = from->left;
        if (launch_right > from->right) launch_right = from->right;

        int launch_x = clamp_x(state->pos_x, launch_left, launch_right);
        int landing_x = clamp_x(launch_x, to->left, to->right);
        if (state->pos_x >= launch_left && state->pos_x <= launch_right) {
            *out_shld_jump = TRUE;
            return landing_x;
        }
        return launch_x;
    }

    int exit_x;
    if (to->left < from->left) exit_x = clamp_x(from->left - 1, to->left, to->right);
    else exit_x = clamp_x(from->right + 1, to->left, to->right);
    return exit_x;
}

static void draw_route(const BeebsState* state, int frame_w, int frame_h) {
    if (!state->follow_cursor || state->route_count < 2) return;
    int from_x = state->pos_x + frame_w / 2;
    int from_y = state->pos_y + frame_h;
    for (int i = 1; i < state->route_count; i++) {
        line(from_x, from_y, state->route_x[i], state->route_y[i], RGBA(190, 130, 255, 150));
        from_x = state->route_x[i];
        from_y = state->route_y[i];
    }
}

static int abs_i(int v) { return v < 0 ? -v : v; }

static void try_throw(BeebsState* state) {
    int speed16 = abs_i(state->throw_svx) + abs_i(state->throw_svy);
    if (speed16 < YEET_SPEED_MIN * 16 || state->throw_dist < YEET_DIST_MIN) return;

    int dist = state->throw_dist > YEET_DIST_CAP ? YEET_DIST_CAP : state->throw_dist;
    int boost = THROW_BOOST_MIN + dist * THROW_BOOST_RANGE / YEET_DIST_CAP;
    int vx = state->throw_svx * boost / (16 * 100);
    int vy = state->throw_svy * boost / (16 * 100);

    if (vx > THROW_GLIDE_MAX_VX) vx = THROW_GLIDE_MAX_VX;
    if (vx < -THROW_GLIDE_MAX_VX) vx = -THROW_GLIDE_MAX_VX;
    if (vy > THROW_GLIDE_MAX_VY) vy = THROW_GLIDE_MAX_VY;
    if (vy < -THROW_GLIDE_MAX_VY) vy = -THROW_GLIDE_MAX_VY;
    if (vx == 0 && vy == 0) return;

    state->vel_x = vx;
    state->vel_y = (float)vy;
    state->gliding = TRUE;
    state->glide_tick = 0;
    state->jump_active = FALSE;
}

BOOL biboo67_m_handle(int mouse_x, int mouse_y, BOOL mouse_down, BOOL mouse_pressed) {
    if (!g_beebs_state) return FALSE;

    BeebsState* state = g_beebs_state;

    BOOL hit = test_hit(state, mouse_x, mouse_y);
    BOOL consumed = state->dragging || (mouse_pressed && hit);
    state->is_hover = hit;

    if (hit) {
        valid_lift(state);
        valid_woah(state);
    }

    if (mouse_pressed && hit && !state->dragging) {
        state->dragging = TRUE;
        state->grabbed = TRUE;
        state->is_walking = FALSE;
        state->jump_active = FALSE;
        state->gliding = FALSE;
        state->throw_svx = 0;
        state->throw_svy = 0;
        state->throw_dist = 0;
        state->drag_ofs_x = mouse_x - state->pos_x;
        state->drag_ofs_y = mouse_y - state->pos_y;
        state->drag_dir = (state->walk_dir != 0) ? state->walk_dir : 1;
        state->vel_x = 0;
        state->vel_y = 0.0f;
        state->woah.current = 0;
        state->woah.prev_tick = timer_ticks;
    } else if (!mouse_down && state->dragging) {
        state->dragging = FALSE;
        state->grabbed = FALSE;
        state->airborne = TRUE;
        try_throw(state);
    }

    if (state->dragging) {
        int new_pos_x = mouse_x - state->drag_ofs_x;
        int new_pos_y = mouse_y - state->drag_ofs_y;

        int raw_dx = new_pos_x - state->pos_x;
        int raw_dy = new_pos_y - state->pos_y;

        // expsmooth
        state->throw_svx += (raw_dx * 16 - state->throw_svx) / 4;
        state->throw_svy += (raw_dy * 16 - state->throw_svy) / 4;
        if (abs_i(state->throw_svx) + abs_i(state->throw_svy) >= YEET_SPEED_MIN * 16)
            state->throw_dist += abs_i(raw_dx) + abs_i(raw_dy);
        else
            state->throw_dist = 0;

        int delta_x = raw_dx * THROW_SENS_X;
        int delta_y = raw_dy;

        if (delta_x > THROW_MAX_VEL) delta_x = THROW_MAX_VEL;
        if (delta_x < -THROW_MAX_VEL) delta_x = -THROW_MAX_VEL;
        if (delta_y > THROW_MAX_VEL) delta_y = THROW_MAX_VEL;
        if (delta_y < -THROW_MAX_VEL) delta_y = -THROW_MAX_VEL;

        state->vel_x = delta_x;
        state->vel_y = (float)delta_y;

        state->pos_x = new_pos_x;
        state->pos_y = new_pos_y;
        is_bg_dirty(TRUE);
    } else if (!mouse_down && state->grabbed) is_bg_dirty(TRUE);

    return consumed;
}

static BOOL pebl_spot_stuck(PebbleState* pebl, int x, int y) {
    if (pebl->has_last_land &&
        fabs(x - pebl->last_land_x) <= PEBBLE_STUCK_RADIUS &&
        fabs(y - pebl->last_land_y) <= PEBBLE_STUCK_RADIUS) return TRUE;

    if (pebl->has_prev_land &&
        fabs(x - pebl->prev_land_x) <= PEBBLE_STUCK_RADIUS &&
        fabs(y - pebl->prev_land_y) <= PEBBLE_STUCK_RADIUS) return TRUE;

    return FALSE;
}

static void pebl_record_spot(PebbleState* pebl, int x, int y) {
    pebl->prev_land_x = pebl->last_land_x;
    pebl->prev_land_y = pebl->last_land_y;
    pebl->has_prev_land = pebl->has_last_land;

    pebl->last_land_x = x;
    pebl->last_land_y = y;
    pebl->has_last_land = TRUE;
}

static void pebl_bounce(PebbleState* pebl, int new_y) {
    BOOL stuck = pebl_spot_stuck(pebl, pebl->x, new_y);
    pebl->y = new_y;
    pebl_record_spot(pebl, pebl->x, new_y);

    float speed = pebl->vel_y > 0 ? pebl->vel_y : -pebl->vel_y;

    if (!stuck && speed > PEBBLE_MIN_BOUNCE_VEL && pebl->bounce_count < PEBBLE_MAX_BOUNCES) {
        pebl->vel_y = -pebl->vel_y * PEBBLE_BOUNCE_DAMPEN;
        pebl->bounce_count++;
    } else {
        if (pebl->vel_y > 0) pebl->resting = TRUE;
        pebl->vel_y = 0.0f;
    }
}

static void pebl_land(PebbleState* pebl, int rest_y) {
    pebl_bounce(pebl, rest_y);
    pebl->vel_x = (int)(pebl->vel_x * PEBBLE_FLOOR_FRICTION);
}

static void pebl_collider(BeebsState* state, int prev_y) {
    PebbleState* pebl = &state->pebble;
    if (!pebl->active) return;

    int l_pebl = pebl->x;
    int r_pebl = pebl->x + pebl->w;
    int curr_top = pebl->y;

    for (int i = 0; i < get_win_count(); i++) {
        Window* win = get_win(i);
        if (!win) continue;
        if (r_pebl <= win->x || l_pebl >= win->x + win->width) continue;

        int top_y = win->y;
        int bottom_y = win->y + win->height;

        int rest_out_top = top_y - pebl->h;
        int rest_out_bottom = bottom_y;
        int rest_in_bottom = bottom_y - pebl->h;

        if (pebl->vel_y > 0 && prev_y <= rest_out_top && curr_top >= rest_out_top) {
            pebl_land(pebl, rest_out_top); return;
        }
        if (pebl->vel_y < 0 && prev_y >= rest_out_bottom && curr_top <= rest_out_bottom) {
            pebl_bounce(pebl, rest_out_bottom);
            return;
        }

        if (pebl->vel_y < 0 && prev_y >= top_y && curr_top <= top_y && prev_y < rest_out_bottom) {
            pebl_bounce(pebl, top_y);
            return;
        }

        if (pebl->vel_y > 0 && prev_y <= rest_in_bottom && curr_top >= rest_in_bottom && prev_y > rest_out_top) {
            pebl_land(pebl, rest_in_bottom); return;
        }
    }
}

static void load_action(BeebsState* state) {
    if (!state || state->try_act) return;
    state->try_act = TRUE;

    state->act.count = load_frameset("biboowipe", state->act.frames, state->act.w, state->act.h, WIPE_FRAMES);
}

static BOOL try_wipe(void) {
    static BOOL was_pressed = FALSE;
    BOOL pressed = kb_is_key_pressed(SCAN_CODE_KEY_ALT) && kb_is_key_pressed(SCAN_CODE_KEY_W);

    if (pressed && !was_pressed) {
        was_pressed = TRUE;
        return TRUE;
    }

    if (!pressed) was_pressed = FALSE;
    return FALSE;
}

static BOOL try_bat(void) {
    static BOOL was_pressed = FALSE;
    BOOL pressed = kb_is_key_pressed(SCAN_CODE_KEY_ALT) && kb_is_key_pressed(SCAN_CODE_KEY_B);

    if (pressed && !was_pressed) { was_pressed = TRUE; return TRUE; }
    if (!pressed) was_pressed = FALSE;
    return FALSE;
}

static BOOL follow_me(void) {
    static BOOL was_pressed = FALSE;
    BOOL pressed = kb_is_key_pressed(SCAN_CODE_KEY_ALT) && kb_is_key_pressed(SCAN_CODE_KEY_F);

    if (pressed && !was_pressed) { was_pressed = TRUE; return TRUE; }
    if (!pressed) was_pressed = FALSE;
    return FALSE;
}


static void update_walk(BeebsState* state, uint32 now, int screen_w, int screen_h, int frame_w, int frame_h) {
    if (!state->try_walk) valid_walk(state);

    BOOL senpai_right = senpai_tax && !state->airborne &&
                        !is_on_window(state, frame_w, frame_h);
    if (senpai_right) {
        state->follow_cursor = FALSE;
        state->path_target_x = screen_w - frame_w;
        state->path_target_y = -1;
        state->is_walking = TRUE;
    } else if (follow_me()) {
        state->follow_cursor = !state->follow_cursor;
    }

    if (state->follow_cursor) {
        int mx = mouse_getx() - frame_w / 2;
        if (mx < 0) mx = 0;
        if (mx > screen_w - frame_w) mx = screen_w - frame_w;
        state->path_target_x = mx;
        state->path_target_y = mouse_gety();
    } else if (!senpai_right && now >= state->wander_next_tick) {
        state->path_target_y = -1;
        state->wander_next_tick = now + randrange(ACT_FLOOR, ACT_CEIL);
        state->is_walking = TRUE;

        if (randrange(1, 100) <= FOLLOW_CHANCE) {
            state->path_target_x = randrange(0, screen_w - frame_w);
            state->path_target_y = -1;
        } else {
            int dir = (krand() & 1) ? 1 : -1;
            int tx = state->pos_x + dir * randrange(WALK_MIN_DISTANCE, WALK_MAX_DISTANCE);
            if (tx < 0) tx = 0;
            if (tx > screen_w - frame_w) tx = screen_w - frame_w;
            state->path_target_x = tx;
        }
    }

    if ((state->is_walking || state->follow_cursor) && !state->airborne) {
        BOOL shld_jump = FALSE;
        BOOL continue_path = FALSE;
        int step_x = eval_target(state, state->path_target_x, state->path_target_y, frame_w, frame_h, screen_w, screen_h, &shld_jump, &continue_path);

        int dx = step_x - state->pos_x;
        BOOL at_target = dx >= -SAFEREGION && dx <= SAFEREGION;
        if (continue_path && !shld_jump) at_target = FALSE;
        if (state->follow_cursor)
            state->is_walking = !at_target || shld_jump || continue_path;

        if (!at_target) {
            state->walk_dir = (dx > 0) ? 1 : -1;
            state->vel_x = state->walk_dir * WALK_SPEED;

            BOOL reached_x = (state->walk_dir > 0 && state->pos_x >= step_x) || (state->walk_dir < 0 && state->pos_x <= step_x);
            if (reached_x) state->vel_x = 0;
        } else {
            state->vel_x = 0;
        }

        if (shld_jump) {
            state->vel_y = JUMP_VEL;
            state->airborne = TRUE;
            state->jump_active = TRUE;
            state->jump_start_y = state->pos_y;
            state->jump_apex_y = state->pos_y;
        } else if (at_target && !continue_path) {
            state->is_walking = FALSE;
        }
    } else if (!state->is_walking) {
        state->vel_x = 0;
    }

    if (state->is_walking && state->walk.count > 0) {
        if (now - state->walk.prev_tick >= WALK_ANIM_DELAY_TICK) {
            state->walk.current = (state->walk.current + 1) % state->walk.count;
            state->walk.prev_tick = now;
            if (g_win_sink && state->walk.current == 2)
                play_tinktink();
        }
    }
}

void spawn_the_child(void) {
    if (!g_beebs_state || g_beebs_state->frame_counts <= 0) return;

    BeebsState* state = g_beebs_state;
    uint32 now = timer_ticks;
    if (ita_active()) {
        state->prev_tick = now;
        state->walk.prev_tick = now;
        state->woah.prev_tick = now;
        state->bat.prev_tick = now;
        state->bat.wait_start = now;
        state->pebble.last_phys_tick = now;
        return;
    }

    int screen_w = vbe_get_width();
    int screen_h = vbe_get_height();

    BOOL wipe_triggered = try_wipe();
    if (wipe_triggered) load_action(state);

    if (wipe_triggered && state->act.count > 0) {
        state->is_playing = TRUE;
        state->act_itercount = 0;
        state->act_itertarget = 4;
        state->current = 0;
        state->frames = state->act.frames;
        state->prev_tick = now;
        state->is_walking = FALSE;
        state->walk.current = 0;
        ac97_play("/SYSTEM/biboo67/sfx/beebslaugh.mp3");
    }

    TripTState* bat = &state->bat;
    PebbleState* pebl = &state->pebble;

    BOOL bat_triggered = try_bat();
    if (bat_triggered && !bat->pending && !bat->playing) {
        valid_bat(state);
        bat->pending = TRUE;
        bat->wait_start = now;
    }

    if (bat->pending && (now - bat->wait_start >= BIBOO_BAT_WAIT_TICKS)) {
        bat->pending = FALSE;

        if (bat->frame_counts > 0) {
            bat->playing = TRUE;
            bat->current = 0;
            bat->prev_tick = now;
            pebl->thrust_done = FALSE;
            pebl->resting = FALSE;
            pebl->bounce_count = 0;
            pebl->has_last_land = FALSE;
            pebl->has_prev_land = FALSE;

            int biboo_frame_w = state->widths[0];
            int facing_dir = (state->walk_dir < 0) ? -1 : 1;

            pebl->active = TRUE;
            pebl->x = (facing_dir > 0) ? state->pos_x + biboo_frame_w - 64 : state->pos_x - pebl->w + 64;
            pebl->y = state->pos_y - 167;
            pebl->vel_x = 0;
            pebl->vel_y = 0.0f;
            pebl->angle = 0.0f;
            pebl->angular_vel = 0.0f;
            pebl->last_phys_tick = now;
        }
    }

    if (!state->dragging && !state->is_playing && !bat->playing && !state->gliding) {
        update_walk(state, now, screen_w, screen_h, state->widths[0], state->hitbox_h);
    }

    if (state->is_playing) {
        if (now - state->prev_tick >= 8) {
            state->current++;
            state->prev_tick = now;

            if (state->current >= state->act.count) {
                state->current = 0;
                state->act_itercount++;

                if (state->act_itercount >= state->act_itertarget) {
                    state->is_playing = FALSE;
                    state->frame_counts = state->idle_count;
                    state->frames = state->idle_frames;
                    state->current = 0;
                }
            }
        }
    } else if (!state->is_walking && now - state->prev_tick >= BRAIN_TICKS) {
        state->current = (state->current + 1) % state->frame_counts;
        state->prev_tick = now;
        // is_bg_dirty(TRUE);
    }

    if (bat->playing && now - bat->prev_tick >= BAT_ANIM_DELAY_TICK) {
        bat->current++;
        bat->prev_tick = now;

        if (bat->current >= bat->frame_counts - 1 && !pebl->thrust_done) {
            pebl->thrust_done = TRUE;

            int facing_dir = (state->walk_dir < 0) ? -1 : 1;
            pebl->vel_x = PEBBLE_THRUST_VX * facing_dir;
            pebl->vel_y = PEBBLE_THRUST_VY;
            pebl->angular_vel = (0.35f + (float)(randrange(0, 40)) / 100.0f) * facing_dir;
        }

        if (bat->current >= bat->frame_counts) {
            bat->playing = FALSE;
            bat->current = 0;
        }
    }

    if (pebl->active) {
        int p_screen_w = screen_w;
        int p_screen_h = screen_h;

        if (!pebl->thrust_done) {
            int strike_y = state->pos_y + 14;

            uint32 elapsed = now - pebl->last_phys_tick;
            if (elapsed > 0) {
                if (elapsed > 8) elapsed = 8;
                pebl->last_phys_tick = now;

                for (uint32 step = 0; step < elapsed; step++) {
                    pebl->vel_y += GRAVITY;
                    pebl->y += (int)pebl->vel_y;

                    if (pebl->y >= strike_y) {
                        pebl->y = strike_y;
                        pebl->vel_y = 0.0f;
                        break;
                    }
                }
            }

            int facing_dir = (state->walk_dir < 0) ? -1 : 1;
            int biboo_frame_w = state->widths[0];
            pebl->x = (facing_dir > 0) ? state->pos_x + biboo_frame_w - 64 : state->pos_x - pebl->w + 64;
            pebl->vel_x = 0;
        } else {
            uint32 elapsed = now - pebl->last_phys_tick;
            if (elapsed > 0) {
                if (elapsed > 8) elapsed = 8;
                if (pebl->resting) elapsed = 1;
                pebl->last_phys_tick = now;

                for (uint32 step = 0; step < elapsed; step++) {
                    int prev_y = pebl->y;
                    pebl->resting = FALSE;

                    pebl->vel_y += GRAVITY;
                    pebl->x += pebl->vel_x;
                    pebl->y += (int)pebl->vel_y;

                    pebl->angular_vel += pebl->vel_x * PEBBLE_SPIN_FROM_VX * 0.01f;
                    pebl->angle += pebl->angular_vel;
                    pebl->angular_vel *= PEBBLE_SPIN_DAMPEN;

                    pebl_collider(state, prev_y);

                    if (pebl->y + pebl->h >= p_screen_h) {
                        pebl_land(pebl, p_screen_h - pebl->h);
                        if (pebl->vel_x > -1 && pebl->vel_x < 1) pebl->vel_x = 0;
                    }

                    //wall
                    if (pebl->x < 0) {
                        pebl->x = 0;
                        pebl->vel_x = -(int)(pebl->vel_x * PEBBLE_BOUNCE_DAMPEN);
                    } else if (pebl->x + pebl->w > p_screen_w) {
                        pebl->x = p_screen_w - pebl->w;
                        pebl->vel_x = -(int)(pebl->vel_x * PEBBLE_BOUNCE_DAMPEN);
                    }
                }
            }
        }

        if (pebl_flying(pebl)) is_bg_dirty(TRUE);
    }

    BOOL falling = !state->dragging && state->airborne && state->vel_y > 0;
    if (!falling) state->fall_origin_y = state->pos_y;
    BOOL fall_far_enough = (state->pos_y - state->fall_origin_y) >= WOAH_FALL_THRESH;
    int jump_rise = state->jump_start_y - state->jump_apex_y;
    int jump_fall = state->pos_y - state->jump_apex_y;
    BOOL falling_woah = falling && fall_far_enough &&
                        (!state->jump_active || jump_fall > jump_rise);
    if (state->gliding && state->airborne && !state->dragging) falling_woah = TRUE;
    BOOL woah_active = state->dragging || falling_woah;
    if (woah_active) valid_woah(state);

    if (woah_active && !state->woah.was_falling) {
        state->woah.current = 0;
        state->woah.prev_tick = now;
    }
    state->woah.was_falling = woah_active;

    if (woah_active && state->woah.count > 0) {
        if (now - state->woah.prev_tick >= WOAH_DELAY_TICK) {
            state->woah.current = (state->woah.current + 1) % state->woah.count;
            state->woah.prev_tick = now;
        }
    }

    uint8* frame_pixels = NULL;
    int frame_w = 0;
    int frame_h = 0;

    if (state->is_playing && state->act.count > 0) {
        frame_pixels = state->act.frames[state->current];
        frame_w = state->act.w[state->current];
        frame_h = state->act.h[state->current];
    } else {
        frame_pixels = state->frames[state->current];
        frame_w = state->widths[state->current];
        frame_h = state->heights[state->current];
    }

    if (state->dragging && state->woah.count > 0) {
        frame_pixels = state->woah.frames[state->woah.current];
        frame_w = state->woah.w[state->woah.current];
        frame_h = state->woah.h[state->woah.current];
    } else if (!state->dragging && state->bat.playing && state->bat.frame_counts > 0) {
        int bat_idx = state->bat.current;
        if (bat_idx >= state->bat.frame_counts) bat_idx = state->bat.frame_counts - 1;
        frame_pixels = state->bat.frames[bat_idx];
        frame_w = state->bat.w[bat_idx];
        frame_h = state->bat.h[bat_idx];
    } else if (falling_woah && state->woah.count > 0) {
        frame_pixels = state->woah.frames[state->woah.current];
        frame_w = state->woah.w[state->woah.current];
        frame_h = state->woah.h[state->woah.current];
    } else if (!state->dragging && state->airborne && state->lift_pixels &&
               (state->jump_active || fall_far_enough)) {
        frame_pixels = state->lift_pixels;
        frame_w = state->lift_w;
        frame_h = state->lift_h;
    } else if (!state->dragging && state->is_walking && state->walk.count > 0) {
        frame_pixels = state->walk.frames[state->walk.current];
        frame_w = state->walk.w[state->walk.current];
        frame_h = state->walk.h[state->walk.current];
    }
    if (frame_w <= 0 || frame_h <= 0) return;

    BOOL is_flip_hrz = ((!state->dragging && state->walk.count > 0 && state->walk_dir < 0) ||
                        (state->dragging && state->woah.count > 0 && state->drag_dir < 0) ||
                        (falling_woah && state->woah.count > 0 && state->walk_dir < 0));

    int scaled_w = frame_w;
    int scaled_h = frame_h;

    int draw_x = state->pos_x;
    int draw_y = state->pos_y;

    if (state->pos_x == 0 && state->pos_y == 0 && state->vel_x == 0 && state->vel_y == 0 && state->frame_counts > 0) {
        draw_x = screen_w - scaled_w - BIBOO_MARGIN_X;
        draw_y = screen_h - scaled_h - BIBOO_MARGIN_Y;
    }

    update_pos(state, frame_w, state->hitbox_h);
    update_supps(state, frame_w, state->hitbox_h, now);

    draw_x = state->pos_x;
    draw_y = state->pos_y;

    draw_route(state, frame_w, state->hitbox_h);
    shadow(draw_x, draw_y + scaled_h, scaled_w, screen_w, screen_h);

    draw_y += 12;

    for (int row = 0; row < scaled_h; row++) {
        int src_row_base = row * frame_w * 4;
        for (int col = 0; col < scaled_w; col++) {
            int src_col = is_flip_hrz ? (scaled_w - 1 - col) : col;
            int src_index = src_row_base + src_col * 4;
            uint8 r = frame_pixels[src_index + 0];
            uint8 g = frame_pixels[src_index + 1];
            uint8 b = frame_pixels[src_index + 2];
            uint8 a = frame_pixels[src_index + 3];
            if (a == 0 || (r == 0 && g == 0 && b == 0)) continue;

            int sx = draw_x + col + 2, sy = draw_y + row + 2;
            if (sx >= 0 && sy >= 0 && sx < screen_w && sy < screen_h) pixel(sx, sy, RGBA(0, 0, 0, 67));

            int px = draw_x + col, py = draw_y + row;
            if (px >= 0 && py >= 0 && px < screen_w && py < screen_h) pixel(px, py, RGBA(r, g, b, a));
        }
    }

    if (pebl->active && pebl->pixels && pebl->w > 0 && pebl->h > 0) {
        float cos_a = cosf(-pebl->angle);
        float sin_a = sinf(-pebl->angle);

        int cx = pebl->w / 2;
        int cy = pebl->h / 2;
        int lway = (int)((cx > cy ? cx : cy) * 1.42f) + 1;

        for (int dy = -lway; dy <= lway; dy++) {
            float row_x = -dy * sin_a + cx;
            float row_y = dy * cos_a + cy;
            int py = pebl->y + cy + dy;
            if (py < 0 || py >= screen_h) continue;

            for (int dx = -lway; dx <= lway; dx++) {
                int src_x = (int)(dx * cos_a + row_x);
                int src_y = (int)(dx * sin_a + row_y);
                if (src_x < 0 || src_y < 0 || src_x >= pebl->w || src_y >= pebl->h) continue;

                int src_index = (src_y * pebl->w + src_x) * 4;
                uint8 a = pebl->pixels[src_index + 3];
                if (a == 0) continue;
                uint8 r = pebl->pixels[src_index + 0];
                uint8 g = pebl->pixels[src_index + 1];
                uint8 b = pebl->pixels[src_index + 2];
                if (r == 0 && g == 0 && b == 0) continue;

                int px = pebl->x + cx + dx;
                if (px < 0 || px >= screen_w) continue;
                pixel(px, py, RGBA(r, g, b, a));
            }
        }
    }
}