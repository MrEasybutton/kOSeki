#include "apps/CLStudio.h"
#include "procsys.h"
#include "gui.h"
#include "vesa.h"
#include "graphics.h"
#include "kheap.h"
#include "string.h"
#include "ac97.h"
#include "synth.h"
#include "kmath.h"
#include "serial.h"
#include "pon.h"
#include "bae.h"
#include "fonts.h"
#include <stdint.h>

extern uint32 timer_ticks;
static uint32 get_tick_ms() { return (timer_ticks * 1000) / 67; }
static BOOL g_cls_last_right_button = FALSE;


extern void button_v(int x, int y, int width, int height, BUTTON_STATE state, uint8 r, uint8 g, uint8 b);

#define STEP_WIDTH 20
#define NOTE_BASE_MIDI 54
#define DRUM_TRACK_INDEX (DAW_TRACKS - 1)
#define TABS_WIDTH 60
#define KEYS_WIDTH 30
#define DRAWER_WIDTH 140
#define MENU_BAR_HEIGHT 34
#define SCROLLBAR_H 24
#define NOTE_SCROLLBAR_W 12
#define PLAYHEAD_HEADER_H 12
#define BR_PARAM_LEN BR_PARAM_COUNT
#define BR_PANEL_W 172
#define BR_PANEL_H 240
#define BR_ROW_H 24
#define DROPDOWN_H 20
#define DROPDOWN_ITEM_H 16
#define DAW_DIALOG_W 300
#define DAW_DIALOG_H 160
#define OPEN_DIALOG_H 120

typedef struct {
    int cx, cy, cw, ch;
    int keys_x, pr_x, pr_y_base, pr_y, drawer_x, pr_w_vis;

    int dr_x, drawer_ys, drawer_h;
    int dd_abs_x, dd_w;
    int preset_dd_abs_y;
    int edit_btn_y;
    int clr_btn_y;
} daw_layout_t;

static void init_layout(const Window* win, daw_layout_t* L) {
    L->cx = win->x + 4;
    L->cy = win->y + 24;
    L->cw = win->width - 8;
    L->ch = win->height - 28;

    L->keys_x = L->cx + TABS_WIDTH + 5;
    L->pr_x = L->keys_x + KEYS_WIDTH;
    L->drawer_x = L->cx + L->cw - DRAWER_WIDTH;
    L->pr_w_vis = L->drawer_x - L->pr_x - NOTE_SCROLLBAR_W;
    L->pr_y_base = L->cy + MENU_BAR_HEIGHT + 5;
    L->pr_y = L->pr_y_base + PLAYHEAD_HEADER_H;

    L->dr_x = L->cx + L->cw - DRAWER_WIDTH;
    L->drawer_ys = L->cy + MENU_BAR_HEIGHT;
    L->drawer_h = L->ch - MENU_BAR_HEIGHT;
    L->dd_abs_x = L->dr_x + 10;
    L->dd_w = DRAWER_WIDTH - 20;

    L->preset_dd_abs_y = L->drawer_ys + 60;
    L->edit_btn_y = L->preset_dd_abs_y + DROPDOWN_H + 58;
    L->clr_btn_y = L->drawer_ys + L->drawer_h - 34;
}

//i was gonna do a visualiser with dynamic anims and stuff but i cant draw larger pixel art
static const char* BR_PRESET_NAMES[5] = { "E.R.B", "RISSA", "IRyS", "BIBOO", "CC" };

static void apply_preset_BR(yuri_params_t* br, int preset) {
    yuri_params_df(br);
    if (preset == 0) {
        br->voice = VOWEL_E; br->tract = 0.98f; br->warmth = 1.0f; br->belt_hz = 540.0f;
        br->vib_rate_hz = 6.4f; br->vib_depth_pct = 1.3f; br->vib_onset_ms = 450;
    } else if (preset == 1) {
        br->voice = VOWEL_A; br->volume = 75;
        br->tract = 1.0f; br->warmth = 0.0f; br->belt_hz = 0.0f;
        br->vib_rate_hz = 6.2f; br->vib_depth_pct = 1.733f; br->vib_onset_ms = 280;
        br->breath = 1.0f; br->shimmer = 1.0f;
    } else if (preset == 2) {
        br->voice = VOWEL_E; br->tract = 1.18f; br->warmth = 0.64f; br->belt_hz = 700.0f;
        br->vib_rate_hz = 7.2f; br->vib_depth_pct = 0.96f; br->vib_onset_ms = 456;
        br->breath = 1.25f; br->shimmer = 0.78f; br->scoop_cents = 2.42f;
    } else if (preset == 3) {
        br->voice = VOWEL_O; br->tract = 1.15f;
        br->vib_rate_hz = 6.2f; br->vib_depth_pct = 0.8f; br->vib_onset_ms = 300;
    } else if (preset == 4) {
        br->voice = VOWEL_V;
        br->vib_rate_hz = 5.4f; br->vib_depth_pct = 0.95f; br->vib_onset_ms = 450;
    }
}

static const char* BR_PARAM_LABELS[BR_PARAM_LEN] = {
    "VOICE", "VOLUME", "TRACT", "WARMTH",
    "VIB RATE", "VIB DEPTH", "VIB ONSET", "BREATH", "SHIMMER",
};

static void br_param_set(yuri_params_t* br, int row, float val);

#pragma pack(push, 1)
typedef struct {
    char riff[4]; uint32 overall_size; char wave[4];
    char fmt_chunk_marker[4]; uint32 length_of_fmt;
    uint16 format_type; uint16 channels;
    uint32 sample_rate; uint32 byterate;
    uint16 block_align; uint16 bits_per_sample;
    char data_chunk_header[4]; uint32 data_size;
} wav_header_t;
#pragma pack(pop)

static float get_note_freq(int index) {
    float n = (float)(index + NOTE_BASE_MIDI - 69) / 12.0f;
    return 440.0f * expf(n * 0.69314718f);
}

static synth_buf_t* get_808_buf(int note_idx, int len_steps, uint8 volume) {
    wave_type_t wave = WAVE_SINE;
    uint32 freq = (uint32)get_note_freq(note_idx);
    uint32 duration_ms = (uint32)(len_steps * 250);

    if (note_idx == DAW_NOTES - 1) {
        wave = WAVE_NOISE;
        duration_ms = 500;
    } else if (note_idx >= 30) {
        wave = WAVE_NOISE;
        duration_ms = 60;
    } else if (note_idx < 6) {
        freq = 55;
        duration_ms = 180;
    } else if (note_idx >= 18 && note_idx < 24) {
        wave = WAVE_NOISE;
        duration_ms = 120;
    }

    synth_buf_t* buf = ac97_synth_generate(wave, freq, duration_ms, volume, 48000);
    if (!buf || !buf->samples) return buf;

    uint32 fade_start = buf->num_samples / 2;
    for (uint32 i = fade_start; i < buf->num_samples; i++) {
        uint32 remaining = buf->num_samples - i;
        buf->samples[i] = (sint16)(((sint32)buf->samples[i] * (sint32)remaining) /
                                   (sint32)(buf->num_samples - fade_start));
    }
    return buf;
}

static void init_track(track_sound_t* ts, int track_idx, int win_x, int win_y, int drawer_local_x, int drawer_local_y) {
    ts->profile = PROFILE_BLOODRAVEN;
    ts->wave = WAVE_SINE;

    yuri_params_df(&ts->br);
    ts->br.vib_rate_hz = 5.8f;
    ts->br.vib_depth_pct = 1.73f;
    ts->selected_preset = -1;

    ts->br_panel = (br_panel_state_t){
        .open = FALSE, .x = 0, .y = 0,
        .dragging = FALSE, .drag_off_x = 0, .drag_off_y = 0,
        .hovered_row = -1, .edit_row = -1,
        .edit_start_x = 0, .edit_start_val = 0.0f,
    };

    (void)track_idx; (void)win_x; (void)win_y; (void)drawer_local_x; (void)drawer_local_y;
}

static synth_buf_t* get_note_buf(daw_state_t* state, int track_idx, int note_idx, int len_steps) {
    if (track_idx < 0 || track_idx >= DAW_TRACKS) return NULL;
    if (note_idx < 0 || note_idx >= DAW_NOTES) return NULL;
    if (len_steps <= 0 || len_steps > DAW_STEPS) return NULL;

    int slot = len_steps - 1;
    if (!state->pregen_notes[track_idx][note_idx][slot]) {
        track_sound_t* ts = &state->sound[track_idx];
        uint32 dur_ms = (uint32)(len_steps * 250);
        if (track_idx == DRUM_TRACK_INDEX) {
            state->pregen_notes[track_idx][note_idx][slot] = get_808_buf(note_idx, len_steps, ts->br.volume);
        }
        else if (ts->profile == PROFILE_BLOODRAVEN) {
            state->pregen_notes[track_idx][note_idx][slot] = yuri_note_ex(get_note_freq(note_idx), dur_ms, 48000, &ts->br);
        }
        else state->pregen_notes[track_idx][note_idx][slot] = ac97_synth_generate(ts->wave, (uint32)get_note_freq(note_idx), dur_ms, ts->br.volume, 48000);
    }
    return state->pregen_notes[track_idx][note_idx][slot];
}

static void note_preview(daw_state_t* state, int note_index) {
    synth_buf_t* b = get_note_buf(state, state->active_track, note_index, 1);
    if (!b) return;
    uint32 n = (48000 * 180 / 1000) * 2;
    if (n > b->num_samples) n = b->num_samples;
    ac97_play_buffer(b->samples, n, (uint16)b->sample_rate, NULL);
}

static void free_trkcache(daw_state_t* state) {
    if (state->is_playing || state->play_sentinel_buf) {
        ac97_stop_all();
        state->is_playing = FALSE;
        state->play_handle = -1;
        state->play_sentinel_buf = NULL;
    } else {
        ac97_stop_all();
    }
    for (int t = 0; t < DAW_TRACKS; t++)
        for (int n = 0; n < DAW_NOTES; n++)
            for (int l = 0; l < DAW_STEPS; l++)
                if (state->pregen_notes[t][n][l]) {
                    ac97_synth_free(state->pregen_notes[t][n][l]);
                    state->pregen_notes[t][n][l] = NULL;
                }
}

static void start_playback(daw_state_t* state) {
    if (state->is_playing) return;
    state->is_playing = TRUE;
    ac97_stop_all();
    if (state->play_sentinel_buf) { kfree(state->play_sentinel_buf); state->play_sentinel_buf = NULL; }

    int start_step = (int)state->playhead_step;
    int last_end = start_step + 1;
    for (int t = 0; t < DAW_TRACKS; t++)
        for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
            if (!state->tracks[t].notes[i].active) continue;
            int end = state->tracks[t].notes[i].start_step + state->tracks[t].notes[i].length_steps;
            if (end > last_end) last_end = end;
        }
    state->play_start_step = start_step;
    state->play_total_ms = (uint32)((last_end - start_step) * 250);
    state->playhead_step = (float)start_step;

    ac97_mixer_batch_begin();

    uint32 sentinel_samples = (48000 * state->play_total_ms / 1000) * 2;
    state->play_sentinel_buf = (sint16*)kmalloc(sentinel_samples * sizeof(sint16));
    if (state->play_sentinel_buf) {
        memset(state->play_sentinel_buf, 0, sentinel_samples * sizeof(sint16));
        state->play_handle = ac97_play_buffer(
            state->play_sentinel_buf, sentinel_samples, 48000, state->play_sentinel_buf);
    } else {
        state->play_handle = -1;
    }

    for (int t = 0; t < DAW_TRACKS; t++) {
        for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
            if (!state->tracks[t].notes[i].active) continue;
            int note_idx = state->tracks[t].notes[i].note_index;
            int note_start = state->tracks[t].notes[i].start_step;
            int len = state->tracks[t].notes[i].length_steps;
            if (note_start + len <= start_step) continue;

            int eff_start = note_start - start_step;
            int trim_samples = 0;
            if (eff_start < 0) {
                trim_samples = (-eff_start) * 250 * 48000 / 1000 * 2;
                eff_start = 0;
            }
            synth_buf_t* b = get_note_buf(state, t, note_idx, len);
            if (!b) continue;
            sint16* pcm_start = b->samples + trim_samples;
            uint32 play_samples = b->num_samples > (uint32)trim_samples ? b->num_samples - (uint32)trim_samples : 0;
            if (play_samples == 0) continue;
            ac97_play_buffer_delayed(pcm_start, play_samples, (uint16)b->sample_rate, NULL, (uint32)(eff_start * 250));
        }
    }
    state->play_start_tick = get_tick_ms();
    ac97_mixer_batch_end();
}

static void stop_playback(daw_state_t* state) {
    state->is_playing = FALSE;
    state->play_handle = -1;
    if (state->play_sentinel_buf) state->play_sentinel_buf = NULL;
    ac97_stop_all();
}

static void reset_playhead(daw_state_t* state) {
    stop_playback(state);
    state->playhead_step = 0.0f;
}

static void toggle_playback(daw_state_t* state) {
    if (state->is_playing) stop_playback(state);
    else start_playback(state);
}

// im gonna assume the cost is negligible here
static void cls_sync_size(const Window* win, daw_state_t* state) {
    if (!state->pon.drawer || !state->pon.open_dialog) return;
    daw_layout_t L; init_layout(win, &L);

    state->pon.drawer->x = L.cw - DRAWER_WIDTH;
    state->pon.drawer->height = L.ch - MENU_BAR_HEIGHT;
    state->pon.clear_btn->y = state->pon.drawer->height - 32;
    state->pon.export_dialog->x = state->pon.open_dialog->x = (L.cw - DAW_DIALOG_W) / 2;
    state->pon.export_dialog->y = (L.ch - DAW_DIALOG_H) / 2 + 4;
    state->pon.open_dialog->y = (L.ch - OPEN_DIALOG_H) / 2 + 4;

    int roll_h = L.ch - (MENU_BAR_HEIGHT + 8 + SCROLLBAR_H + PLAYHEAD_HEADER_H);
    if (roll_h > DAW_NOTES * state->note_height) roll_h = DAW_NOTES * state->note_height;
    state->pr_h = (roll_h / state->note_height) * state->note_height;

    int note_max = DAW_NOTES - state->pr_h / state->note_height;
    if (state->note_scroll > note_max) state->note_scroll = note_max;
    int step_max = DAW_STEPS - L.pr_w_vis / STEP_WIDTH;
    if (step_max < 0) step_max = 0;
    if (state->scroll_step > step_max) state->scroll_step = step_max;
}

static void on_scroll(Window* win, int delta) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    cls_sync_size(win, state);
    int note_scroll_max = DAW_NOTES - state->pr_h / state->note_height;
    if (note_scroll_max < 0) note_scroll_max = 0;
    state->note_scroll += delta;
    if (state->note_scroll < 0) state->note_scroll = 0;
    if (state->note_scroll > note_scroll_max) state->note_scroll = note_scroll_max;
    is_dirty(TRUE);
}

static void icn_play(int x, int y, int size, uint32 color) {
    for (int i = 0; i < size; i++) rect(x + (size - 1 - i), y + (size / 2) - (i / 2), 1, i + 1, color);
}

static void icn_stop(int x, int y, int size, uint32 color) {
    rect(x, y, size, size, color);
}
static void icn_reset(int x, int y, int size, uint32 color) {
    rect(x, y, 2, size, color);
    for (int i = 0; i < size; i++) {
        rect(x + 3 + (size/2 - 1) - i/2, y + i/2, 1, size - i, color);
        rect(x + 3 + (size - 1) - i/2, y + i/2, 1, size - i, color);
    }
}
static void icn_export(int x, int y, int size, uint32 color) {
    int ax = x + size/2;
    rect(x, y + size - 2, size, 2, color);
    rect(x, y + size/2, 1, size/2, color);
    rect(x + size - 1, y + size/2, 1, size/2, color);
    rect(ax - 1, y, 2, size - 6, color);
    rect(ax - 3, y + size - 8, 7, 1, color);
    rect(ax - 2, y + size - 7, 5, 1, color);
    rect(ax - 1, y + size - 6, 3, 1, color);
    rect(ax, y + size - 5, 1, 1, color);
}

static void icn_open(int x, int y, int size, uint32 color) {
    rect(x, y + 4, size - 1, size - 6, color);
    rect(x, y + 2, size / 2 - 2, 3, color);
}

static uint32 cls_note_color(const daw_state_t* state, int note_idx) {
    if (state->active_track != DRUM_TRACK_INDEX) return RGB(214, 6, 96);
    if (note_idx < 6) return RGB(235, 105, 45);
    if (note_idx >= 18 && note_idx < 24) return RGB(245, 190, 55);
    if (note_idx == DAW_NOTES - 1) return RGB(110, 220, 220);
    if (note_idx >= 30) return RGB(70, 155, 235);
    return RGB(170, 85, 220);
}

static uint32 cls_note_bg_color(const daw_state_t* state, int note_idx, BOOL key_strip) {
    if (state->active_track != DRUM_TRACK_INDEX) {
        return key_strip
            ? ((note_idx % 12 == 1 || note_idx % 12 == 3 || note_idx % 12 == 6 ||
                note_idx % 12 == 8 || note_idx % 12 == 10)
                   ? RGB(28, 28, 33) : RGB(210, 210, 220))
            : ((note_idx % 12 == 1 || note_idx % 12 == 3 || note_idx % 12 == 6 ||
                note_idx % 12 == 8 || note_idx % 12 == 10)
                   ? RGB(25, 25, 30) : RGB(35, 35, 40));
    }
    if (note_idx < 6) return key_strip ? RGB(245, 120, 55) : RGB(85, 35, 25);
    if (note_idx >= 18 && note_idx < 24) return key_strip ? RGB(255, 205, 70) : RGB(90, 70, 20);
    if (note_idx == DAW_NOTES - 1) return key_strip ? RGB(100, 235, 235) : RGB(28, 95, 100);
    if (note_idx >= 30) return key_strip ? RGB(80, 180, 255) : RGB(25, 68, 120);
    return key_strip ? RGB(195, 105, 245) : RGB(75, 35, 105);
}

static int eval_preset_BR(yuri_params_t* br, BOOL ext_param) {
    for (int i = 0; i < 5; i++) {
        yuri_params_t t; apply_preset_BR(&t, i);
        if (t.voice == br->voice && t.volume == br->volume &&
            (int)(t.tract * 100) == (int)(br->tract * 100) &&
            (int)(t.warmth * 100) == (int)(br->warmth * 100) &&
            (int)(t.vib_rate_hz * 100) == (int)(br->vib_rate_hz * 100) &&
            (int)(t.vib_depth_pct* 100) == (int)(br->vib_depth_pct* 100) &&
            t.vib_onset_ms == br->vib_onset_ms &&
            (int)(t.breath * 100) == (int)(br->breath * 100) &&
            (int)(t.shimmer * 100) == (int)(br->shimmer * 100) &&
            (!ext_param || ((int)t.belt_hz == (int)br->belt_hz && 
            (int)(t.scoop_cents * 100) == (int)(br->scoop_cents * 100))))
            return i;
    }
    return -1;
}

static BOOL parse_yuri_attr(char* text, int* values, int count) {
    char* field = text;
    for (int i = 0; i < count; i++) {
        while (*field == ' ') field++;
        if (*field == '\0') return FALSE;
        values[i] = atoi(field);
        field = strchr(field, ' ');
        if (i < count - 1 && !field) return FALSE;
        if (field) field++;
    }
    return TRUE;
}

static void sync_sidepanel(daw_state_t* state);

static void save_RYS(daw_state_t* state, const char* filename) {
    char* buf = (char*)kmalloc(65536);
    if (!buf) return;
    int p = 0;
    p += sprintf(buf + p, "RYSA36\n");
    for (int t = 0; t < DAW_TRACKS; t++) {
        p += sprintf(buf + p, "TRACK %d %s\n", t, state->tracks[t].name);
        track_sound_t* ts = &state->sound[t];
        if (ts->profile == PROFILE_BLOODRAVEN)
            p += sprintf(buf + p, "SYNTH BLOODRAVEN3 %d %d %d %d %d %d %d %d %d %d %d\n",
                (int)ts->br.voice, (int)ts->br.volume,
                (int)(ts->br.tract * 100 + 0.5f), (int)(ts->br.warmth * 100 + 0.5f),
                (int)(ts->br.vib_rate_hz * 100 + 0.5f), (int)(ts->br.vib_depth_pct * 100 + 0.5f),
                (int)ts->br.vib_onset_ms,
                (int)(ts->br.breath * 100 + 0.5f), (int)(ts->br.shimmer * 100 + 0.5f),
                (int)(ts->br.belt_hz + 0.5f), (int)(ts->br.scoop_cents * 100 + 0.5f));
        for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
            if (!state->tracks[t].notes[i].active) continue;
            daw_note_t* n = &state->tracks[t].notes[i];
            p += sprintf(buf + p, "NOTE %d %d %d\n", n->note_index, n->start_step, n->length_steps);
        }
    }
    extern int fat_create_file(const char* path);
    extern int fat_write_file(const char* path, const char* data, uint32 size);
    fat_create_file(filename);
    int res = fat_write_file(filename, buf, p);
    if (res == 0) notif_handler("CL Studio", "ur project has been saved");
    else notif_handler("CL Studio", "there was an issue saving ur project, please try again :(");
    kfree(buf);
}

static void load_RYS(daw_state_t* state, const char* filename) {
    char* data = fat_read_file((char*)filename);
    if (!data) return;
    if (memcmp(data, "RYSA", 4) != 0) { kfree(data); return; }
    BOOL legacy_note_range = memcmp(data, "RYSA36", 6) != 0;

    for (int t = 0; t < DAW_TRACKS; t++)
        memset(state->tracks[t].notes, 0, sizeof(state->tracks[t].notes));

    char* line = strtok(data, "\n");
    int current_track = -1;
    while (line) {
        if (strncmp(line, "TRACK ", 6) == 0) {
            char* p = line + 6;
            int t_idx = atoi(p);
            if (t_idx >= 0 && t_idx < DAW_TRACKS) {
                current_track = t_idx;
                char* name = strchr(p, ' ');
                if (name) { while (*name == ' ') name++; strcpy(state->tracks[t_idx].name, name); }
            }
        } else if (strncmp(line, "SYNTH ", 6) == 0 && current_track != -1) {
            char* p = line + 6;
            BOOL legacy_synth = strncmp(p, "BLOODRAVEN ", 11) == 0;
            BOOL current_synth = strncmp(p, "BLOODRAVEN2 ", 12) == 0;
            BOOL extended_synth = strncmp(p, "BLOODRAVEN3 ", 12) == 0;
            if (legacy_synth || current_synth || extended_synth) {
                int values[BR_PARAM_LEN + 2];
                int field_count = extended_synth ? BR_PARAM_LEN + 2 : BR_PARAM_LEN;
                p += (current_synth || extended_synth) ? 12 : 11;
                if (!parse_yuri_attr(p, values, field_count)) {
                    line = strtok(NULL, "\n");
                    continue;
                }
                track_sound_t* ts = &state->sound[current_track];
                ts->profile = PROFILE_BLOODRAVEN;
                yuri_params_df(&ts->br);
                br_param_set(&ts->br, BR_PARAM_VOICE, (float)values[0]);
                br_param_set(&ts->br, BR_PARAM_VOLUME, (float)values[1]);
                if (current_synth || extended_synth) {
                    br_param_set(&ts->br, BR_PARAM_TRACT, (float)values[2] / 100.0f);
                    br_param_set(&ts->br, BR_PARAM_WARMTH, (float)values[3] / 100.0f);
                    br_param_set(&ts->br, BR_PARAM_VIB_RATE, (float)values[4] / 100.0f);
                    br_param_set(&ts->br, BR_PARAM_VIB_DEPTH, (float)values[5] / 100.0f);
                    br_param_set(&ts->br, BR_PARAM_VIB_ONSET, (float)values[6]);
                    br_param_set(&ts->br, BR_PARAM_BREATH, (float)values[7] / 100.0f);
                    br_param_set(&ts->br, BR_PARAM_SHIMMER, (float)values[8] / 100.0f);
                }
                if (extended_synth) {
                    ts->br.belt_hz = (float)values[9];
                    ts->br.scoop_cents = (float)values[10] / 100.0f;
                }
                ts->selected_preset = eval_preset_BR(&ts->br, extended_synth);
                if (current_synth && !extended_synth && ts->selected_preset >= 0) {
                    yuri_params_t preset;
                    apply_preset_BR(&preset, ts->selected_preset);
                    ts->br.belt_hz = preset.belt_hz;
                    ts->br.scoop_cents = preset.scoop_cents;
                }
            }
        } else if (strncmp(line, "NOTE ", 5) == 0 && current_track != -1) {
            char* p = line + 5;
            int n_idx = atoi(p);
            if (legacy_note_range) n_idx += 6;
            if (n_idx < 0 || n_idx >= DAW_NOTES) {
                line = strtok(NULL, "\n");
                continue;
            }
            p = strchr(p, ' '); if (!p) { line = strtok(NULL, "\n"); continue; }
            while (*p == ' ') p++;
            int s_step = atoi(p);
            p = strchr(p, ' '); if (!p) { line = strtok(NULL, "\n"); continue; }
            while (*p == ' ') p++;
            int l_steps = atoi(p);
            for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
                if (!state->tracks[current_track].notes[i].active) {
                    state->tracks[current_track].notes[i] = (daw_note_t){
                        .active = TRUE, .note_index = n_idx,
                        .start_step = s_step, .length_steps = l_steps,
                    };
                    break;
                }
            }
        }
        line = strtok(NULL, "\n");
    }
    kfree(data);
    free_trkcache(state);
    sync_sidepanel(state);
    is_dirty(TRUE);
}

static void export(daw_state_t* state) {
    PON_TextField_d* tf = (PON_TextField_d*)state->pon.export_filename->data;
    if (!tf || !tf->buffer || tf->buffer[0] == '\0') return;

    char path[MAX_FILENAME_LEN + 8] = "/";
    strcat(path, tf->buffer);
    char* ext = strrchr(path, '.');
    char* slash = strrchr(path, '/');
    if (!ext || (slash && ext < slash)) strcat(path, state->export_type == EXPORT_MODE_WAV ? ".WAV" : ".RYS");

    if (state->export_type == EXPORT_MODE_WAV) {
        uint32 sample_rate = 48000;
        int last_end_step = 1;
        for (int t = 0; t < DAW_TRACKS; t++) {
            for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
                daw_note_t* note = &state->tracks[t].notes[i];
                if (!note->active) continue;
                int note_end = note->start_step + note->length_steps;
                if (note_end > last_end_step) last_end_step = note_end;
            }
        }
        if (last_end_step > DAW_STEPS) last_end_step = DAW_STEPS;
        uint32 total_ms = (uint32)last_end_step * 250;
        uint32 total_frames = (sample_rate * total_ms) / 1000;
        uint32 data_size = total_frames * 2 * sizeof(sint16);

        sint16* pcm = (sint16*)kmalloc(data_size);
        if (!pcm) { notif_handler("Export Error", "Failed to allocate PCM buffer."); return; }
        memset(pcm, 0, data_size);

        for (int t = 0; t < DAW_TRACKS; t++) {
            for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
                if (!state->tracks[t].notes[i].active) continue;
                daw_note_t* n = &state->tracks[t].notes[i];
                synth_buf_t* b = get_note_buf(state, t, n->note_index, n->length_steps);
                if (!b) continue;
                uint32 start_frame = (n->start_step * 250 * sample_rate) / 1000;
                for (uint32 s = 0; s < b->num_samples; s++) {
                    uint32 idx = (start_frame * 2) + s;
                    if (idx < total_frames * 2) {
                        sint32 mixed = (sint32)pcm[idx] + (sint32)b->samples[s];
                        if (mixed > 32767) mixed = 32767;
                        if (mixed < -32768) mixed = -32768;
                        pcm[idx] = (sint16)mixed;
                    }
                }
            }
        }

        wav_header_t head;
        memcpy(head.riff, "RIFF", 4);
        head.overall_size = sizeof(wav_header_t) + data_size - 8;
        memcpy(head.wave, "WAVE", 4);
        memcpy(head.fmt_chunk_marker, "fmt ", 4);
        head.length_of_fmt = 16; head.format_type = 1; head.channels = 2;
        head.sample_rate = sample_rate; head.bits_per_sample = 16;
        head.byterate = (sample_rate * 2 * 16) / 8;
        head.block_align = (2 * 16) / 8;
        memcpy(head.data_chunk_header, "data", 4);
        head.data_size = data_size;

        uint32 total_file_size = sizeof(wav_header_t) + data_size;
        char* file_buf = (char*)kmalloc(total_file_size);
        if (file_buf) {
            memcpy(file_buf, &head, sizeof(wav_header_t));
            memcpy(file_buf + sizeof(wav_header_t), pcm, data_size);
            extern int fat_create_file(const char* path);
            extern int fat_write_file(const char* path, const char* data, uint32 size);
            fat_create_file(path);
            int res = fat_write_file(path, file_buf, total_file_size);
            if (res == 0) notif_handler("Exported", "Exported song as WAV successfully!");
            else notif_handler("Error exporting!!", "Failed to write WAV");
            kfree(file_buf);
        }
        kfree(pcm);
    } else {
        save_RYS(state, path);
    }
}

static void prep_dlg_open(Window* win);
static void save_curr_session(Window* win);

static void on_keypress(Window* win, unsigned int key) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    if (key == ' ') toggle_playback(state);
    else if (key == 19) save_curr_session(win);
    else if (key == 15) prep_dlg_open(win);
    is_dirty(TRUE);
}

// DO NOT USE GET_ACTIVE_WIN()!!
static Window* g_event_win = NULL;

static void on_export_ok(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    PON_TextField_d* tf = (PON_TextField_d*)state->pon.export_filename->data;
    export(state);
    if (state->export_type == EXPORT_MODE_RYS && tf && tf->buffer && tf->buffer[0] != '\0') {
        char path[MAX_FILENAME_LEN + 8] = "/";
        strcat(path, tf->buffer);
        char* ext = strrchr(path, '.');
        char* slash = strrchr(path, '/');
        if (!ext || (slash && ext < slash)) strcat(path, ".RYS");
        strncpy(state->current_filename, path + 1, sizeof(state->current_filename) - 1);
        state->current_filename[sizeof(state->current_filename) - 1] = '\0';
    }
    state->dialog_mode = EXPORT_MODE_NONE;
    state->pon.export_dialog->visible = FALSE;
    win->on_key_press = on_keypress;
    is_dirty(TRUE);
}

static void on_export_cancel(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    state->dialog_mode = EXPORT_MODE_NONE;
    state->pon.export_dialog->visible = FALSE;
    win->on_key_press = on_keypress;
    is_dirty(TRUE);
}

static void on_export_format_click(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    state->export_type = (export_mode_t)(intptr_t)comp->appdata;
    state->pon.export_wav_btn->selected = (state->export_type == EXPORT_MODE_WAV);
    state->pon.export_rys_btn->selected = (state->export_type == EXPORT_MODE_RYS);
    is_dirty(TRUE);
}

static void on_keypress(Window* win, unsigned int key);

static void on_open_ok(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    PON_TextField_d* tf = (PON_TextField_d*)state->pon.open_filename->data;
    if (!tf || !tf->buffer || tf->buffer[0] == '\0') return;

    char path[MAX_FILENAME_LEN + 8] = "/";
    strcat(path, tf->buffer);
    char* ext = strrchr(path, '.');
    char* slash = strrchr(path, '/');
    if (!ext || (slash && ext < slash)) strcat(path, ".RYS");
    load_RYS(state, path);
    strncpy(state->current_filename, path + 1, sizeof(state->current_filename) - 1);
    state->current_filename[sizeof(state->current_filename) - 1] = '\0';
    state->pon.open_dialog->visible = FALSE;
    win->on_key_press = on_keypress;
    is_dirty(TRUE);
}

static void on_open_cancel(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    state->pon.open_dialog->visible = FALSE;
    win->on_key_press = on_keypress;
    is_dirty(TRUE);
}

static void dlg_keys(Window* win, unsigned int key) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    if (key == '\n') on_export_ok(NULL, 0, 0);
    else if (key == 27) on_export_cancel(NULL, 0, 0);
    else handle_key(state->pon.export_dialog, key);
    is_dirty(TRUE);
}

static void open_dlg_keys(Window* win, unsigned int key) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    if (key == '\n') on_open_ok(NULL, 0, 0);
    else if (key == 27) on_open_cancel(NULL, 0, 0);
    else handle_key(state->pon.open_dialog, key);
    is_dirty(TRUE);
}

static void prep_dlg_export(Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    state->dialog_mode = state->export_type = EXPORT_MODE_RYS;

    PON_TextField_d* tf = (PON_TextField_d*)state->pon.export_filename->data;
    if (tf && tf->buffer) { memset(tf->buffer, 0, tf->max_len); tf->cursor_pos = 0; }

    state->pon.export_wav_btn->selected = FALSE;
    state->pon.export_rys_btn->selected = TRUE;

    state->pon.export_dialog->visible = TRUE;
    state->pon.export_filename->focused = TRUE;
    win->on_key_press = dlg_keys;
    is_dirty(TRUE);
}

static void prep_dlg_open(Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    PON_TextField_d* tf = (PON_TextField_d*)state->pon.open_filename->data;
    if (tf && tf->buffer) {
        memset(tf->buffer, 0, tf->max_len);
        tf->cursor_pos = 0;
    }
    state->pon.open_dialog->visible = TRUE;
    state->pon.open_filename->focused = TRUE;
    win->on_key_press = open_dlg_keys;
    is_dirty(TRUE);
}

static void save_curr_session(Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    if (state->current_filename[0] == '\0') {
        prep_dlg_export(win);
        state->export_type = EXPORT_MODE_RYS;
        state->pon.export_wav_btn->selected = FALSE;
        state->pon.export_rys_btn->selected = TRUE;
        return;
    }
    char path[CLS_PATH_LEN + 2] = "/";
    strcat(path, state->current_filename);
    save_RYS(state, path);
}

static const char* VOWELS[VOWEL_COUNT] = { "A", "E", "I", "O", "U", "V" };

static float br_param_get_float(const yuri_params_t* br, int row) {
    switch (row) {
        case BR_PARAM_VOICE: return (float)br->voice;
        case BR_PARAM_VOLUME: return (float)br->volume;
        case BR_PARAM_TRACT: return br->tract;
        case BR_PARAM_WARMTH: return br->warmth;
        case BR_PARAM_VIB_RATE: return br->vib_rate_hz;
        case BR_PARAM_VIB_DEPTH: return br->vib_depth_pct;
        case BR_PARAM_VIB_ONSET: return (float)br->vib_onset_ms;
        case BR_PARAM_BREATH: return br->breath;
        case BR_PARAM_SHIMMER: return br->shimmer;
        default: return 0.0f;
    }
}

static void br_param_range(int row, float* out_min, float* out_max) {
    switch (row) {
        case BR_PARAM_VOICE: *out_min = 0; *out_max = (float)(VOWEL_COUNT - 1); break;
        case BR_PARAM_VOLUME: *out_min = 0; *out_max = 100; break;
        case BR_PARAM_TRACT: *out_min = 0.7f; *out_max = 1.5f; break;
        case BR_PARAM_WARMTH: *out_min = 0.0f; *out_max = 1.0f; break;
        case BR_PARAM_VIB_RATE: *out_min = 3.0f; *out_max = 9.0f; break;
        case BR_PARAM_VIB_DEPTH: *out_min = 0.0f; *out_max = 5.0f; break;
        case BR_PARAM_VIB_ONSET: *out_min = 0; *out_max = 600; break;
        case BR_PARAM_BREATH: *out_min = 0.0f; *out_max = 2.0f; break;
        case BR_PARAM_SHIMMER: *out_min = 0.0f; *out_max = 2.0f; break;
        default: *out_min = 0; *out_max = 1; break;
    }
}

static void br_param_set(yuri_params_t* br, int row, float val) {
    float mn, mx; br_param_range(row, &mn, &mx);
    if (val < mn) val = mn; if (val > mx) val = mx;
    switch (row) {
        case BR_PARAM_VOICE: br->voice = (vowel_t)(int)(val + 0.5f); break;
        case BR_PARAM_VOLUME: br->volume = (uint8)(int)(val + 0.5f); break;
        case BR_PARAM_TRACT: br->tract = val; break;
        case BR_PARAM_WARMTH: br->warmth = val; break;
        case BR_PARAM_VIB_RATE: br->vib_rate_hz = val; break;
        case BR_PARAM_VIB_DEPTH: br->vib_depth_pct = val; break;
        case BR_PARAM_VIB_ONSET: br->vib_onset_ms = (uint32)(int)(val + 0.5f); break;
        case BR_PARAM_BREATH: br->breath = val; break;
        case BR_PARAM_SHIMMER: br->shimmer = val; break;
    }
}

static void yuri_panel_draw(PON_Comp* comp, int ax, int ay) {
    Window* win = g_event_win;
    if (!win) return;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    track_sound_t* ts = &state->sound[state->active_track];
    yuri_params_t* br = &ts->br;

    int px = ax, py = ay;
    int pw = comp->width, ph = comp->height;
    int handle_h = 10;

    rect(px, py, pw, 1, RGB(200, 160, 250));
    rect(px, py + ph, pw, 1, RGB(10, 5, 20));
    rect(px, py, 1, ph, RGB(180, 130, 230));
    rect(px + pw, py, 1, ph + 1, RGB(30, 15, 55));
    rect(px + 1, py + 1, pw - 1, ph - 1, RGB(38, 22, 65));

    rect(px + 1, py + 1, pw - 1, handle_h / 2, RGB(105, 60, 160));
    rect(px + 1, py + 1 + handle_h/2, pw - 1, handle_h / 2, RGB(82, 45, 128));
    for (int g = 0; g < 5; g++) { rect(px + pw/2 - 8 + g * 4, py + 4, 2, 2, RGB(160, 110, 210)); }

    rect(px + 1, py + 1 + handle_h, pw - 1, 1, RGB(100, 55, 150));

    int row_y_base = py + 1 + handle_h + 4;
    int bar_w = pw - 20;

    for (int row = 0; row < BR_PARAM_LEN; row++) {
        int ry = row_y_base + row * BR_ROW_H;
        BOOL hovered = state->pon.br_rows[row] && state->pon.br_rows[row]->hovered;

        if (hovered) rect(px + 1, ry, pw - 1, BR_ROW_H - 1, RGB(55, 30, 90));

        text(BR_PARAM_LABELS[row], px + 4, ry + 2, hovered ? RGB(220, 185, 255) : RGB(160, 120, 210), FONT_KALNIA, FALSE);

        float mn, mx, cur;
        br_param_range(row, &mn, &mx);
        cur = br_param_get_float(br, row);
        int fill_px = (int)(((mx > mn) ? (cur - mn) / (mx - mn) : 0.0f) * (float)bar_w);

        int bar_x = px + 4, bar_y = ry + BR_ROW_H - 6;
        rect(bar_x, bar_y, bar_w, 3, RGB(25, 14, 45));
        if (fill_px > 0)
            rect(bar_x, bar_y, fill_px, 3,
                 hovered ? RGB(175, 100, 255) : RGB(140, 75, 210));
        rect(bar_x + fill_px - 1, bar_y - 1, 3, 5, RGB(220, 180, 255));

        char val_str[12];
        if (row == BR_PARAM_VOICE) {
            int voice = (int)cur;
            if (voice < 0 || voice >= VOWEL_COUNT) voice = 0;
            sprintf(val_str, "%s", VOWELS[voice]);
        } else if (row == BR_PARAM_TRACT || row == BR_PARAM_WARMTH ||
                   row == BR_PARAM_VIB_RATE || row == BR_PARAM_VIB_DEPTH ||
                   row == BR_PARAM_BREATH || row == BR_PARAM_SHIMMER) {
            int whole = (int)cur, frac2 = (int)((cur - (float)whole) * 100.0f + 0.5f);
            sprintf(val_str, "%d.%d", whole, frac2);
        } else {
            sprintf(val_str, "%d", (int)(cur + 0.5f));
        }

        text(val_str, px + pw - 38 - ((int)strlen(val_str) - 3) * 11, ry + 2,
             RGB(240, 210, 255), FONT_KALNIA, FALSE);

        if (row < BR_PARAM_LEN - 1)
            rect(px + 1, ry + BR_ROW_H - 1, pw - 1, 1, RGB(55, 30, 85));
    }
}

static const char* NOTES[12] = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

static void set_button_label(PON_Comp* btn, const char* label) {
    if (!btn || !btn->data) return;
    PON_Button_d* d = (PON_Button_d*)btn->data;
    if (d->label) kfree(d->label);
    d->label = label ? strdup(label) : NULL;
}

static void sync_sidepanel(daw_state_t* state) {
    BOOL is_drum = (state->active_track == DRUM_TRACK_INDEX);
    track_sound_t* ts = &state->sound[state->active_track];
    const char* label = (ts->selected_preset >= 0 && ts->selected_preset < 5) ? BR_PRESET_NAMES[ts->selected_preset] : "select...";

    set_button_label(state->pon.preset_btn, label);
    set_button_label(state->pon.modify_btn, state->pon.br_panel->visible ? "CLOSE" : "MODIFY");

    state->pon.preset_btn->visible = !is_drum;
    state->pon.modify_btn->visible = !is_drum;
    state->pon.clear_btn->visible = TRUE;
    state->pon.drum_volume->visible = is_drum;
    if (is_drum) {
        state->pon.br_panel->visible = FALSE;
        state->drum_volume_dragging = FALSE;
    }

    for (int i = 0; i < 5; i++) state->pon.preset_items[i]->visible = FALSE;
}

static void on_preset_header_click(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    BOOL now_open = !state->pon.preset_items[0]->visible;
    for (int i = 0; i < 5; i++) state->pon.preset_items[i]->visible = now_open;
    (void)comp;
    is_dirty(TRUE);
}

static void on_preset_item_click(PON_Comp* comp, int rx, int ry) {
    (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    track_sound_t* ts = &state->sound[state->active_track];
    int idx = (int)(intptr_t)comp->appdata;

    apply_preset_BR(&ts->br, idx);
    ts->selected_preset = idx;
    free_trkcache(state);
    set_button_label(state->pon.preset_btn, BR_PRESET_NAMES[idx]);
    for (int i = 0; i < 5; i++) state->pon.preset_items[i]->visible = FALSE;
    is_dirty(TRUE);
}

static void on_modify_click(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;

    daw_layout_t L; init_layout(win, &L);
    PON_Comp* panel = state->pon.br_panel;
    panel->visible = !panel->visible;

    if (panel->visible) {
        int spawn_x = L.cw - DRAWER_WIDTH - BR_PANEL_W - 20;
        if (spawn_x < 4) spawn_x = 4;
        int spawn_y = MENU_BAR_HEIGHT + 20;
        if (spawn_y + BR_PANEL_H > L.ch) spawn_y = L.ch - BR_PANEL_H;
        if (spawn_y < 0) spawn_y = 0;
        panel->x = spawn_x;
        panel->y = spawn_y;
    }

    set_button_label(state->pon.modify_btn, panel->visible ? "CLOSE" : "MODIFY");
    is_dirty(TRUE);
}

static void on_clear_click(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    memset(state->tracks[state->active_track].notes, 0, sizeof(state->tracks[state->active_track].notes));
    is_dirty(TRUE);
}

static void drum_vol(PON_Comp* comp, int ax, int ay) {
    Window* win = g_event_win;
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    int bar_x = ax + 4, bar_y = ay + 30, bar_w = comp->width - 8;
    int fill = ((int)state->sound[DRUM_TRACK_INDEX].br.volume * bar_w) / 100;

    text("VOLUME", ax + 4, ay + 4, RGB(170, 220, 255), FONT_KALNIA, FALSE);
    rect(bar_x, bar_y, bar_w, 5, RGB(5, 25, 55));
    if (fill > 0) rect(bar_x, bar_y, fill, 5, RGB(45, 155, 235));
    rect(bar_x + fill - 2, bar_y - 2, 4, 9, RGB(190, 235, 255));

    char value[8];
    sprintf(value, "%d", (int)state->sound[DRUM_TRACK_INDEX].br.volume);
    text(value, ax + comp->width - 28, ay + 4, RGB(220, 250, 255), FONT_KALNIA, FALSE);
}

static void on_drum_vol_mod(PON_Comp* comp, int rx, int ry) {
    (void)ry;
    Window* win = g_event_win;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    int bar_w = comp->width - 8;
    int volume = (rx - 4) * 100 / bar_w;
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    state->sound[DRUM_TRACK_INDEX].br.volume = (uint8)volume;
    state->drum_volume_dragging = TRUE;
    free_trkcache(state);
    is_dirty(TRUE);
}

static void sidepanel(daw_state_t* state, Window* win) {
    daw_layout_t L; init_layout(win, &L);
    int dr_x_rel = L.cw - DRAWER_WIDTH;
    int dd_x_rel = dr_x_rel + 10;
    int dd_w = DRAWER_WIDTH - 20;

    PON_Comp* drawer = PANEL(dr_x_rel, MENU_BAR_HEIGHT, DRAWER_WIDTH, L.ch - MENU_BAR_HEIGHT, RGB(58, 8, 30));
    state->pon.drawer = drawer;

    PON_Comp* title = TEXT(8, 8, "OPTIONS", RGB(255, 215, 235));
    PON_child(drawer, title);

    int y = 48;
    PON_Comp* preset_btn = BUTTON(10, y, dd_w, DROPDOWN_H, "select...", on_preset_header_click);
    ((PON_Button_d*)preset_btn->data)->bg_color = RGB(88, 50, 135);
    ((PON_Button_d*)preset_btn->data)->text_color = RGB(230, 200, 255);
    PON_child(drawer, preset_btn);
    state->pon.preset_btn = preset_btn;

    for (int i = 0; i < 5; i++) {
        PON_Comp* item = BUTTON(10, y + DROPDOWN_H + i * DROPDOWN_ITEM_H, dd_w, DROPDOWN_ITEM_H, BR_PRESET_NAMES[i], on_preset_item_click);
        ((PON_Button_d*)item->data)->bg_color = RGB(55, 30, 90);
        ((PON_Button_d*)item->data)->text_color = RGB(220, 190, 250);
        item->visible = FALSE;
        item->appdata = (void*)(intptr_t)i;
        PON_child(drawer, item);
        state->pon.preset_items[i] = item;
    }

    y += DROPDOWN_H + 88;
    PON_Comp* modify_btn = BUTTON(10, y, dd_w, 24, "MODIFY", on_modify_click);
    ((PON_Button_d*)modify_btn->data)->bg_color = RGB(88, 50, 135);
    ((PON_Button_d*)modify_btn->data)->text_color = RGB(230, 200, 255);
    PON_child(drawer, modify_btn);
    state->pon.modify_btn = modify_btn;

    y += 170;
    PON_Comp* clear_btn = BUTTON(10, y, dd_w, 24, "CLEAR", on_clear_click);
    ((PON_Button_d*)clear_btn->data)->bg_color = RGB(110, 55, 55);
    ((PON_Button_d*)clear_btn->data)->text_color = RGB(255, 200, 200);
    PON_child(drawer, clear_btn);
    state->pon.clear_btn = clear_btn;

    PON_Comp* drum_volume = PON_summon(COMP_GENERIC, 10, 48, dd_w, 44);
    drum_volume->draw = drum_vol;
    drum_volume->on_mouse_down = on_drum_vol_mod;
    drum_volume->visible = FALSE;
    PON_child(drawer, drum_volume);
    state->pon.drum_volume = drum_volume;
}

static void header_mdown(PON_Comp* comp, int rx, int ry) {
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    track_sound_t* ts = &state->sound[state->active_track];
    (void)comp;
    ts->br_panel.dragging = TRUE;
    ts->br_panel.drag_off_x = rx;
    ts->br_panel.drag_off_y = ry;
}

static void on_yuri_close(PON_Comp* comp, int rx, int ry) {
    (void)comp; (void)rx; (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    state->pon.br_panel->visible = FALSE;
    set_button_label(state->pon.modify_btn, "MODIFY");
    is_dirty(TRUE);
}

static void yuri_row_mdown(PON_Comp* comp, int rx, int ry) {
    (void)ry;
    Window* win = g_event_win;
    daw_state_t* state = (daw_state_t*)get_process(win->pid)->data;
    track_sound_t* ts = &state->sound[state->active_track];
    br_panel_state_t* bp = &ts->br_panel;
    int row = (int)(intptr_t)comp->appdata;

    int scr_x = win->x + comp->parent->x + comp->x + rx;

    int bar_w = BR_PANEL_W - 20;
    float frac = (float)(rx - 4) / (float)bar_w;
    if (frac < 0.0f) frac = 0.0f; if (frac > 1.0f) frac = 1.0f;
    float mn, mx; br_param_range(row, &mn, &mx);
    br_param_set(&ts->br, row, mn + frac * (mx - mn));
    ts->selected_preset = eval_preset_BR(&ts->br, TRUE);
    free_trkcache(state);

    bp->edit_row = row;
    bp->edit_start_x = scr_x;
    bp->edit_start_val = br_param_get_float(&ts->br, row);
    is_dirty(TRUE);
}

static void yuri_attr_menu(daw_state_t* state) {
    PON_Comp* panel = PON_summon(COMP_GENERIC, 0, 0, BR_PANEL_W, BR_PANEL_H);
    panel->draw = yuri_panel_draw;
    panel->visible = FALSE;
    state->pon.br_panel = panel;

    int handle_h = 10;
    PON_Comp* header = PON_summon(COMP_GENERIC, 0, 0, BR_PANEL_W, handle_h + 1);
    header->on_mouse_down = header_mdown;
    PON_child(panel, header);
    state->pon.br_header = header;

    PON_Comp* close_btn = BUTTON(BR_PANEL_W - 12, 0, 12, 12, " x", on_yuri_close);
    ((PON_Button_d*)close_btn->data)->bg_color = RGB(38, 22, 65);
    ((PON_Button_d*)close_btn->data)->text_color = RGB(200, 150, 240);
    PON_child(panel, close_btn);
    state->pon.br_close_btn = close_btn;

    int row_y_base = 1 + handle_h + 4;
    for (int row = 0; row < BR_PARAM_LEN; row++) {
        PON_Comp* r = PON_summon(COMP_GENERIC, 0, row_y_base + row * BR_ROW_H, BR_PANEL_W, BR_ROW_H);
        r->on_mouse_down = yuri_row_mdown;
        r->appdata = (void*)(intptr_t)row;
        PON_child(panel, r);
        state->pon.br_rows[row] = r;
    }
}

static void draw_export(PON_Comp* comp, int ax, int ay) {
    PON_Dialog_d* data = (PON_Dialog_d*)comp->data;
    int dw = comp->width, dh = comp->height;

    rect(ax + 5, ay + 5, dw, dh, RGB(3, 6, 14));
    rect(ax, ay, dw, dh, RGB(10, 12, 25));
    rect(ax, ay, dw, 16, RGB(10, 40, 90));
    rect(ax, ay + 16, dw, 14, RGB(5, 25, 60));
    if (data && data->title) text(data->title, ax + 10, ay + 9, RGB(180, 240, 255), FONT_KALNIA, FALSE);
    text("name ur masterpiece", ax + 20, ay + 36, RGB(90, 170, 220), FONT_KALNIA, FALSE);
    text("format", ax + 20, ay + 80, RGB(90, 170, 220), FONT_KALNIA, FALSE);
}

static void draw_open(PON_Comp* comp, int ax, int ay) {
    PON_Dialog_d* data = (PON_Dialog_d*)comp->data;
    int dw = comp->width, dh = comp->height;

    rect(ax + 5, ay + 5, dw, dh, RGB(3, 6, 14));
    rect(ax, ay, dw, dh, RGB(10, 12, 25));
    rect(ax, ay, dw, 16, RGB(10, 40, 90));
    rect(ax, ay + 16, dw, 14, RGB(5, 25, 60));
    if (data && data->title) text(data->title, ax + 10, ay + 9, RGB(180, 240, 255), FONT_KALNIA, FALSE);
    text("filename:", ax + 20, ay + 36, RGB(90, 170, 220), FONT_KALNIA, FALSE);
}

static void export_dlg(daw_state_t* state, Window* win) {
    daw_layout_t L; init_layout(win, &L);

    PON_Comp* dlg = DIALOG(DAW_DIALOG_W, DAW_DIALOG_H, "SAVE");
    dlg->x = (L.cw - DAW_DIALOG_W) / 2;
    dlg->y = (L.ch - DAW_DIALOG_H) / 2 + 4;
    dlg->draw = draw_export;
    dlg->visible = FALSE;
    state->pon.export_dialog = dlg;

    PON_Comp* filename = TEXTFIELD(20, 56, DAW_DIALOG_W - 40, 22, 64);
    PON_TextField_d* fd = (PON_TextField_d*)filename->data;
    fd->bg_color = RGB(5, 8, 18);
    fd->text_color = RGB(200, 245, 255);
    filename->on_submit = on_export_ok;
    PON_child(dlg, filename);
    state->pon.export_filename = filename;

    PON_Comp* rys_btn = BUTTON(20, 100, 52, 20, "RYS", on_export_format_click);
    ((PON_Button_d*)rys_btn->data)->bg_color = RGB(0, 60, 120);
    ((PON_Button_d*)rys_btn->data)->text_color = RGB(200, 245, 255);
    rys_btn->appdata = (void*)(intptr_t)EXPORT_MODE_RYS;
    rys_btn->selected = TRUE;
    PON_child(dlg, rys_btn);
    state->pon.export_rys_btn = rys_btn;

    PON_Comp* wav_btn = BUTTON(82, 100, 52, 20, "WAV", on_export_format_click);
    ((PON_Button_d*)wav_btn->data)->bg_color = RGB(0, 60, 120);
    ((PON_Button_d*)wav_btn->data)->text_color = RGB(200, 245, 255);
    wav_btn->appdata = (void*)(intptr_t)EXPORT_MODE_WAV;
    wav_btn->selected = FALSE;
    PON_child(dlg, wav_btn);
    state->pon.export_wav_btn = wav_btn;

    PON_Comp* cancel_btn = BUTTON(20, DAW_DIALOG_H - 30, 72, 24, "CANCEL", on_export_cancel);
    ((PON_Button_d*)cancel_btn->data)->bg_color = RGB(10, 30, 60);
    ((PON_Button_d*)cancel_btn->data)->text_color = RGB(180, 230, 255);
    PON_child(dlg, cancel_btn);
    state->pon.export_cancel_btn = cancel_btn;

    PON_Comp* ok_btn = BUTTON(DAW_DIALOG_W - 92, DAW_DIALOG_H - 30, 72, 24, "SAVE", on_export_ok);
    ((PON_Button_d*)ok_btn->data)->bg_color = RGB(0, 60, 120);
    ((PON_Button_d*)ok_btn->data)->text_color = RGB(180, 245, 255);
    PON_child(dlg, ok_btn);
    state->pon.export_ok_btn = ok_btn;
}

static void open_dlg(daw_state_t* state, Window* win) {
    daw_layout_t L;
    init_layout(win, &L);

    PON_Comp* dlg = DIALOG(DAW_DIALOG_W, OPEN_DIALOG_H, "OPEN");
    dlg->x = (L.cw - DAW_DIALOG_W) / 2;
    dlg->y = (L.ch - OPEN_DIALOG_H) / 2 + 4;
    dlg->draw = draw_open;
    dlg->visible = FALSE;
    state->pon.open_dialog = dlg;

    PON_Comp* filename = TEXTFIELD(20, 56, DAW_DIALOG_W - 40, 22, 64);
    PON_TextField_d* fd = (PON_TextField_d*)filename->data;
    fd->bg_color = RGB(5, 8, 18);
    fd->text_color = RGB(200, 245, 255);
    filename->on_submit = on_open_ok;
    PON_child(dlg, filename);
    state->pon.open_filename = filename;

    PON_Comp* cancel_btn = BUTTON(20, OPEN_DIALOG_H - 30, 72, 24, "CANCEL", on_open_cancel);
    ((PON_Button_d*)cancel_btn->data)->bg_color = RGB(10, 30, 60);
    ((PON_Button_d*)cancel_btn->data)->text_color = RGB(180, 230, 255);
    PON_child(dlg, cancel_btn);
    state->pon.open_cancel_btn = cancel_btn;

    PON_Comp* ok_btn = BUTTON(DAW_DIALOG_W - 92, OPEN_DIALOG_H - 30, 72, 24, "OPEN", on_open_ok);
    ((PON_Button_d*)ok_btn->data)->bg_color = RGB(0, 60, 120);
    ((PON_Button_d*)ok_btn->data)->text_color = RGB(180, 245, 255);
    PON_child(dlg, ok_btn);
    state->pon.open_ok_btn = ok_btn;
}

static void build_CLS_PON(daw_state_t* state, Window* win) {
    sidepanel(state, win);
    yuri_attr_menu(state);
    export_dlg(state, win);
    open_dlg(state, win);
}

static void render_CLStudio(struct Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    cls_sync_size(win, state);
    daw_layout_t L; init_layout(win, &L);

    rect(L.cx, L.cy, L.cw, L.ch, RGB(30, 30, 35));
    rect_grad(L.cx, L.cy, L.cw, MENU_BAR_HEIGHT, RGB(214, 6, 96), RGB(140, 2, 62));
    rect(L.cx, L.cy + MENU_BAR_HEIGHT - 1, L.cw, 1, RGB(255, 80, 155));

    button_v(L.cx + 2, L.cy + 2, 30, 30, state->reset_btn_state, 248, 240, 218);
    icn_reset(L.cx + 10, L.cy + 11, 12, RGB(80, 20, 48));
    button_v(L.cx + 38, L.cy + 2, 30, 30, state->play_btn_state, 248, 240, 218);
    icn_play(L.cx + 48, L.cy + 10, 12, state->is_playing ? RGB(214, 6, 96) : RGB(80, 20, 48));
    button_v(L.cx + 74, L.cy + 2, 30, 30, state->stop_btn_state, 248, 240, 218);
    icn_stop(L.cx + 83, L.cy + 11, 12, RGB(80, 20, 48));
    button_v(L.cx + 110, L.cy + 2, 30, 30, state->export_btn_state, 248, 240, 218);
    icn_export(L.cx + 119, L.cy + 11, 12, RGB(80, 20, 48));
    button_v(L.cx + 146, L.cy + 2, 30, 30, state->open_btn_state, 248, 240, 218);
    icn_open(L.cx + 153, L.cy + 9, 16, RGB(80, 20, 48));

    if (state->current_filename[0]) {
        const FontInfo* font = get_font_info(FONT_KALNIA);
        if (font) {
            int clip_left = L.cx + 184;
            int clip_right = L.cx + L.cw - 8;
            int text_width = (int)strlen(state->current_filename) * (font->width + 1);
            set_clip(clip_left, L.cy + 2, clip_right - clip_left, MENU_BAR_HEIGHT - 4);
            text(state->current_filename, clip_right - text_width - 5, L.cy + 10, RGB(255, 240, 218), FONT_KALNIA, TRUE);
            reset_clip();
        }
    }

    int tabs_y_start = L.cy + MENU_BAR_HEIGHT + 2;
    for (int t = 0; t < DAW_TRACKS; t++) {
        int tab_y = tabs_y_start + t * 40;
        BOOL active = (state->active_track == t);
        char tab_label[2] = { '1' + t, '\0' };
        BOOL is_drum = (t == DRUM_TRACK_INDEX);
        rect(L.cx, tab_y, TABS_WIDTH, 38,
             is_drum ? (active ? RGB(0, 100, 180) : RGB(0, 60, 120))
                     : (active ? RGB(214, 6, 96) : RGB(100, 2, 45)));
        text(tab_label, L.cx + 20, tab_y + 12,
             is_drum ? (active ? RGB(220, 250, 255) : RGB(150, 210, 245))
                     : (active ? RGB(255, 240, 218) : RGB(255, 140, 185)),
             FONT_KALNIA, FALSE);
    }

    int scroll_x_px = state->scroll_step * STEP_WIDTH;
    int note_scroll_px = state->note_scroll * state->note_height;
    for (int n = 0; n < DAW_NOTES; n++) {
        int ny = L.pr_y + (DAW_NOTES - 1 - n) * state->note_height - note_scroll_px;
        if (ny + state->note_height <= L.pr_y || ny >= L.pr_y + state->pr_h) continue;
        int noi = n % 12;
        BOOL is_black = (noi == 1 || noi == 3 || noi == 6 || noi == 8 || noi == 10);
        rect(L.keys_x, ny, KEYS_WIDTH, state->note_height, cls_note_bg_color(state, n, TRUE));
        rect(L.keys_x, ny, KEYS_WIDTH, 1, RGB(90, 90, 100));
        rect(L.keys_x + KEYS_WIDTH - 1, ny, 1, state->note_height, RGB(70, 70, 80));

        char label[4];
        uint32 label_color;
        if (noi == 0) {
            label[0] = 'C';
            label[1] = '0' + ((n + NOTE_BASE_MIDI) / 12 - 1);
            label[2] = '\0';
            label_color = RGB(40, 40, 50);
        } else {
            label[0] = NOTES[noi][0]; label[1] = NOTES[noi][1]; label[2] = '\0';
            label_color = state->active_track == DRUM_TRACK_INDEX
                ? RGB(25, 20, 30)
                : (is_black ? RGB(160, 160, 170) : RGB(90, 90, 105));
        }
        text(label, L.keys_x + 2, ny - 2, label_color, FONT_FUZZY, FALSE);
    }

    for (int n = 0; n < DAW_NOTES; n++) {
        int ny = L.pr_y + (DAW_NOTES - 1 - n) * state->note_height - note_scroll_px;
        if (ny + state->note_height <= L.pr_y || ny >= L.pr_y + state->pr_h) continue;
        int row_note = n % 12;
        BOOL row_is_black = (row_note == 1 || row_note == 3 || row_note == 6 ||
                             row_note == 8 || row_note == 10); // lowk questionable but whatever works works
        rect(L.pr_x, ny, L.pr_w_vis, state->note_height, row_is_black ? RGB(25, 25, 30) : RGB(35, 35, 40));
        rect(L.pr_x, ny, L.pr_w_vis, 1, RGB(45, 45, 50));
    }
    for (int s = state->scroll_step; s <= DAW_STEPS; s++) {
        int sx = L.pr_x + (s * STEP_WIDTH) - scroll_x_px;
        if (sx < L.pr_x) continue; if (sx >= L.pr_x + L.pr_w_vis) break;
        rect(sx, L.pr_y, 1, state->pr_h,
             (s % 4 == 0) ? RGB(80, 80, 90) : RGB(50, 50, 60));
    }

    daw_track_t* tr = &state->tracks[state->active_track];
    for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
        if (!tr->notes[i].active) continue;
        int nx = L.pr_x + tr->notes[i].start_step * STEP_WIDTH - scroll_x_px;
        int ny = L.pr_y + (DAW_NOTES - 1 - tr->notes[i].note_index) * state->note_height - note_scroll_px;
        int nw = tr->notes[i].length_steps * STEP_WIDTH;
        if (nx + nw <= L.pr_x || nx >= L.pr_x + L.pr_w_vis ||
            ny + state->note_height <= L.pr_y || ny >= L.pr_y + state->pr_h)
            continue;

        int draw_x = nx < L.pr_x ? L.pr_x : nx;
        int draw_w = nw - (draw_x - nx);
        if (draw_x + draw_w > L.pr_x + L.pr_w_vis) { draw_w = L.pr_x + L.pr_w_vis - draw_x; }
        if (draw_w > 0) {
            uint32 note_color = cls_note_color(state, tr->notes[i].note_index);
            rect(draw_x + 1, ny + 1, draw_w - 2, state->note_height - 2, note_color);
            if (nx + nw <= L.pr_x + L.pr_w_vis && nx + nw > L.pr_x) {
                rect(nx + nw - 4, ny + 1, 3, state->note_height - 2, RGB(255, 220, 180));
            }
        }
    }

    for (int s = state->scroll_step; s <= DAW_STEPS; s++) {
        int sx = L.pr_x + (s * STEP_WIDTH) - scroll_x_px;
        if (sx < L.pr_x) continue; if (sx >= L.pr_x + L.pr_w_vis) break;
        if (s % 4 == 0) {
            char measure[8]; sprintf(measure, "%d", s/16 + 1);
            text(measure, sx + 2, L.pr_y_base + 2, RGB(150, 150, 160), FONT_FUZZY, FALSE);
        }
    }

    if (state->is_playing) {
        uint32 elapsed_ms = get_tick_ms() - state->play_start_tick;
        if (elapsed_ms < state->play_total_ms) {
            float fraction = (float)elapsed_ms / (float)state->play_total_ms;
            state->playhead_step = (float)state->play_start_step
                                 + fraction * (float)(state->play_total_ms / 250);
            if (state->playhead_step > (float)DAW_STEPS)
                state->playhead_step = (float)DAW_STEPS;
            is_dirty(TRUE);
        } else {
            uint32 cur = 0, tot = 0;
            if (!ac97_get_voice_progress(state->play_handle, &cur, &tot)) {
                state->is_playing = FALSE; state->play_handle = -1; state->play_sentinel_buf = NULL;
            }
            is_dirty(TRUE);
        }
    }

    int ph_x = L.pr_x + (int)(state->playhead_step * (float)STEP_WIDTH) - scroll_x_px;
    if (ph_x >= L.pr_x && ph_x < L.pr_x + L.pr_w_vis) {
        rect(ph_x, L.pr_y, 1, state->pr_h, RGB(255, 60, 60));
        for (int row = 0; row < PLAYHEAD_HEADER_H - 1; row++)
            rect(ph_x - row, L.pr_y_base + row, row * 2 + 1, 1, RGB(255, 80, 80));
    }

    int sb_y = L.pr_y + state->pr_h + 2;
    int total_w = DAW_STEPS * STEP_WIDTH;
    int thumb_w = (L.pr_w_vis * L.pr_w_vis) / total_w;
    if (thumb_w < 20) thumb_w = 20;
    int thumb_x = L.pr_x + (scroll_x_px * (L.pr_w_vis - thumb_w)) / (total_w - L.pr_w_vis);
    rect(L.pr_x, sb_y, L.pr_w_vis, SCROLLBAR_H, RGB(40, 40, 45));
    rect(thumb_x, sb_y + 2, thumb_w, SCROLLBAR_H - 4, RGB(100, 100, 110));
    rect(thumb_x, sb_y + 2, thumb_w, 1, RGB(140, 140, 150));

    int note_total_h = DAW_NOTES * state->note_height;
    int note_thumb_h = (state->pr_h * state->pr_h) / note_total_h;
    if (note_thumb_h < 20) note_thumb_h = 20;
    int note_scroll_max = DAW_NOTES - state->pr_h / state->note_height;
    int note_thumb_range = state->pr_h - note_thumb_h;
    int note_thumb_y = L.pr_y + (note_scroll_max > 0
        ? state->note_scroll * note_thumb_range / note_scroll_max : 0);
    int note_sb_x = L.drawer_x - NOTE_SCROLLBAR_W;
    rect(note_sb_x, L.pr_y, NOTE_SCROLLBAR_W, state->pr_h, RGB(40, 40, 45));
    rect(note_sb_x + 2, note_thumb_y + 2, NOTE_SCROLLBAR_W - 4, note_thumb_h - 4, RGB(100, 100, 110));

    PON_render(state->pon.drawer, L.cx, L.cy);
    if (state->pon.br_panel->visible) PON_render(state->pon.br_panel, L.cx, L.cy);
    if (state->pon.export_dialog->visible) PON_render(state->pon.export_dialog, L.cx, L.cy);
    if (state->pon.open_dialog->visible) PON_render(state->pon.open_dialog, L.cx, L.cy);
}

static void mdown(struct Window* win, int x, int y) {
    g_event_win = win;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    cls_sync_size(win, state);
    BOOL right_click_press = g_status.right_button && !g_cls_last_right_button;
    g_cls_last_right_button = g_status.right_button;
 
    int mouse_x = win->x + 4 + x, mouse_y = win->y + 24 + y;

    if (state->pon.export_dialog->visible) {
        handle_mouse(state->pon.export_dialog, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_DOWN);
        is_dirty(TRUE); return;
    }
    if (state->pon.open_dialog->visible) {
        handle_mouse(state->pon.open_dialog, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_DOWN);
        is_dirty(TRUE); return;
    }

    if (state->pon.br_panel->visible &&
        handle_mouse(state->pon.br_panel, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_DOWN)) {
        is_dirty(TRUE); return;
    }
 
    if (y >= 2 && y <= 32) {
        if (x >= 6 && x <= 36) { state->reset_btn_state = BUTTON_STATE_CLICKED; reset_playhead(state); }
        else if (x >= 42 && x <= 72) { state->play_btn_state = BUTTON_STATE_CLICKED; start_playback(state); }
        else if (x >= 78 && x <= 108) { state->stop_btn_state = BUTTON_STATE_CLICKED; stop_playback(state); }
        else if (x >= 114 && x <= 144) { state->export_btn_state = BUTTON_STATE_CLICKED; prep_dlg_export(win); }
        else if (x >= 150 && x <= 180) { state->open_btn_state = BUTTON_STATE_CLICKED; prep_dlg_open(win); }
        is_dirty(TRUE); return;
    }
 
    daw_layout_t L; init_layout(win, &L);
    if (x >= (L.dr_x - L.cx)) {
        handle_mouse(state->pon.drawer, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_DOWN);
        is_dirty(TRUE); return;
    }
 
    if (x >= 0 && x <= TABS_WIDTH) {
        int t = (y - MENU_BAR_HEIGHT - 2) / 40;
        if (t >= 0 && t < DAW_TRACKS) {
            for (int i = 0; i < 5; i++) state->pon.preset_items[i]->visible = FALSE;
            state->active_track = t;
            sync_sidepanel(state);
            is_dirty(TRUE);
        }
        return;
    }
 
    int pr_x_rel = TABS_WIDTH + 5 + KEYS_WIDTH;
    int pr_y_base_rel = MENU_BAR_HEIGHT + 5;
    int dr_x_rel = (win->width - 8) - DRAWER_WIDTH;
    if (x >= pr_x_rel && x < dr_x_rel - NOTE_SCROLLBAR_W &&
        y >= pr_y_base_rel && y < pr_y_base_rel + PLAYHEAD_HEADER_H) {
        state->is_dragging_playhead = TRUE;
        float ns = (float)(x - pr_x_rel + state->scroll_step * STEP_WIDTH) / (float)STEP_WIDTH;
        if (ns < 0.0f) ns = 0.0f; if (ns > (float)DAW_STEPS) ns = (float)DAW_STEPS;
        state->playhead_step = ns;
        is_dirty(TRUE); return;
    }
 
    int sb_w = dr_x_rel - NOTE_SCROLLBAR_W - pr_x_rel;
    int total_w = DAW_STEPS * STEP_WIDTH;
    if (total_w > sb_w) {
        int pr_y_rel = pr_y_base_rel + PLAYHEAD_HEADER_H;
        int sb_y = pr_y_rel + state->pr_h + 2;
        if (x >= pr_x_rel && x <= pr_x_rel + sb_w && y >= sb_y && y < sb_y + SCROLLBAR_H) {
            state->is_dragging_scroll = TRUE;
            is_dirty(TRUE); return;
        }
    }
    
    int pr_y_rel = pr_y_base_rel + PLAYHEAD_HEADER_H;
    int scroll_x_px = state->scroll_step * STEP_WIDTH;
    int note_sb_x = dr_x_rel - NOTE_SCROLLBAR_W;
    if (x >= note_sb_x && x < dr_x_rel && y >= pr_y_rel && y < pr_y_rel + state->pr_h) {
        state->is_dragging_note_scroll = TRUE;
        is_dirty(TRUE);
        return;
    }
    if (x >= pr_x_rel && x < note_sb_x && y >= pr_y_rel && y < pr_y_rel + state->pr_h) {
        int s = (x - pr_x_rel + scroll_x_px) / STEP_WIDTH;
        int n = DAW_NOTES - 1 - (y - pr_y_rel) / state->note_height - state->note_scroll;
        if (n < 0 || n >= DAW_NOTES) return;
        daw_track_t* track = &state->tracks[state->active_track];
        state->drag_note_idx = -1;
 
        for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
            if (!track->notes[i].active) continue;
            if (n == track->notes[i].note_index &&
                s >= track->notes[i].start_step &&
                s < track->notes[i].start_step + track->notes[i].length_steps) {
                if (right_click_press || g_status.right_button) {
                    track->notes[i].active = FALSE;
                    is_dirty(TRUE);
                    return;
                }
 
                state->drag_note_idx = i;
                int note_end_x = pr_x_rel + (track->notes[i].start_step + track->notes[i].length_steps) * STEP_WIDTH - scroll_x_px;
                if (x >= note_end_x - 10) {
                    state->is_resizing = TRUE;
                } else {
                    state->is_resizing = FALSE;
                    state->drag_offset_step = s - track->notes[i].start_step;
                    state->drag_offset_note = n - track->notes[i].note_index;
                    state->last_preview_note = track->notes[i].note_index;
                }
                return;
            }
        }
        if (right_click_press || g_status.right_button) return;
 
        for (int i = 0; i < MAX_NOTES_PER_TRACK; i++) {
            if (!track->notes[i].active) {
                track->notes[i] = (daw_note_t){
                    .active = TRUE, .note_index = n, .start_step = s, .length_steps = 1,
                };
                state->drag_note_idx = i;
                state->is_resizing = TRUE;
                state->last_preview_note = n;
                note_preview(state, n);
                is_dirty(TRUE); return;
            }
        }
    }
}

static void m_move(struct Window* win, int x, int y) {
    g_event_win = win;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_layout_t L; init_layout(win, &L);

    daw_state_t* state = (daw_state_t*)p->data;
    cls_sync_size(win, state);
    track_sound_t* ts = &state->sound[state->active_track];
    BOOL dirty = FALSE;

    BUTTON_STATE old_r = state->reset_btn_state, old_pl = state->play_btn_state,
                 old_s = state->stop_btn_state, old_ex = state->export_btn_state,
                 old_op = state->open_btn_state;
    state->reset_btn_state = state->play_btn_state =
    state->stop_btn_state = state->export_btn_state = state->open_btn_state = BUTTON_STATE_NORMAL;
    if (y >= 2 && y <= 32) {
        if (x >= 6 && x <= 36) state->reset_btn_state = BUTTON_STATE_HOVER;
        else if (x >= 42 && x <= 72) state->play_btn_state = BUTTON_STATE_HOVER;
        else if (x >= 78 && x <= 108) state->stop_btn_state = BUTTON_STATE_HOVER;
        else if (x >= 114 && x <= 144) state->export_btn_state = BUTTON_STATE_HOVER;
        else if (x >= 150 && x <= 180) state->open_btn_state = BUTTON_STATE_HOVER;
    }
    if (state->reset_btn_state != old_r || state->play_btn_state != old_pl ||
        state->stop_btn_state != old_s || state->export_btn_state != old_ex ||
        state->open_btn_state != old_op)
        dirty = TRUE;

    int mouse_x = win->x + 4 + x, mouse_y = win->y + 24 + y;
    if (state->drum_volume_dragging) {
        int volume_x = x - (L.cw - DRAWER_WIDTH) - 10;
        int bar_w = state->pon.drum_volume->width - 8;
        int volume = (volume_x - 4) * 100 / bar_w;
        if (volume < 0) volume = 0;
        if (volume > 100) volume = 100;
        if (state->sound[DRUM_TRACK_INDEX].br.volume != (uint8)volume) {
            state->sound[DRUM_TRACK_INDEX].br.volume = (uint8)volume;
            free_trkcache(state);
            dirty = TRUE;
        }
    }
    if (ts->profile == PROFILE_BLOODRAVEN) {
        br_panel_state_t* bp = &ts->br_panel;
        int scr_x = mouse_x, scr_y = mouse_y;

        if (bp->dragging) {
            int new_x = (scr_x - bp->drag_off_x) - (win->x + 4);
            int new_y = (scr_y - bp->drag_off_y) - (win->y + 24);
            if (new_x < 0) new_x = 0;
            if (new_y < 0) new_y = 0;
            if (new_x + BR_PANEL_W > L.cw) new_x = L.cw - BR_PANEL_W;
            if (new_y + BR_PANEL_H > L.ch) new_y = L.ch - BR_PANEL_H;
            state->pon.br_panel->x = new_x;
            state->pon.br_panel->y = new_y;
            dirty = TRUE;
        }

        if (bp->edit_row >= 0) {
            float mn, mx; br_param_range(bp->edit_row, &mn, &mx);
            float new_val = bp->edit_start_val + (float)(scr_x - bp->edit_start_x) * (mx - mn) / 80.0f;
            br_param_set(&ts->br, bp->edit_row, new_val);
            ts->selected_preset = eval_preset_BR(&ts->br, TRUE);
            free_trkcache(state);
            dirty = TRUE;
        }
    }

    if (state->pon.export_dialog->visible) {
        dirty |= handle_mouse(state->pon.export_dialog, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_MOVE);
    } else if (state->pon.open_dialog->visible) {
        dirty |= handle_mouse(state->pon.open_dialog, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_MOVE);
    } else {
        if (state->pon.br_panel->visible) dirty |= handle_mouse(state->pon.br_panel, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_MOVE);
        dirty |= handle_mouse(state->pon.drawer, win->x + 4, win->y + 24, mouse_x, mouse_y, PON_MOUSE_MOVE);
    }

    if (state->is_dragging_scroll) {
        int pr_x = TABS_WIDTH + 5 + KEYS_WIDTH;
        int sb_w = (win->width - 8) - DRAWER_WIDTH - NOTE_SCROLLBAR_W - pr_x;
        int total_w = DAW_STEPS * STEP_WIDTH;
        int thumb_w = (sb_w * sb_w) / total_w; if (thumb_w < 20) thumb_w = 20;
        int scroll_range = total_w - sb_w;
        if (scroll_range > 0) {
            int thumb_range = sb_w - thumb_w;
            state->scroll_step = ((x - pr_x - thumb_w / 2) * scroll_range) / thumb_range / STEP_WIDTH;
            if (state->scroll_step < 0) state->scroll_step = 0;
            if (state->scroll_step > DAW_STEPS - (sb_w / STEP_WIDTH))
                state->scroll_step = DAW_STEPS - (sb_w / STEP_WIDTH);
            is_dirty(TRUE);
        }
        return;
    }

    if (state->is_dragging_note_scroll) {
        int note_scroll_max = DAW_NOTES - state->pr_h / state->note_height;
        int thumb_h = (state->pr_h * state->pr_h) / (DAW_NOTES * state->note_height);
        if (thumb_h < 20) thumb_h = 20;
        int thumb_range = state->pr_h - thumb_h;
        if (note_scroll_max > 0 && thumb_range > 0) {
            state->note_scroll = ((y - (MENU_BAR_HEIGHT + 5 + PLAYHEAD_HEADER_H) - thumb_h / 2)
                                  * note_scroll_max) / thumb_range;
            if (state->note_scroll < 0) state->note_scroll = 0;
            if (state->note_scroll > note_scroll_max) state->note_scroll = note_scroll_max;
            is_dirty(TRUE);
        }
        return;
    }

    if (state->is_dragging_playhead) {
        int pr_x = TABS_WIDTH + 5 + KEYS_WIDTH;
        float ns = (float)(x - pr_x + state->scroll_step * STEP_WIDTH) / (float)STEP_WIDTH;
        if (ns < 0.0f) ns = 0.0f; if (ns > (float)DAW_STEPS) ns = (float)DAW_STEPS;
        state->playhead_step = ns;
        is_dirty(TRUE); return;
    }

    // drga & resize
    if (state->drag_note_idx != -1) {
        int pr_x = TABS_WIDTH + 5 + KEYS_WIDTH;
        int pr_y = MENU_BAR_HEIGHT + 5 + PLAYHEAD_HEADER_H;
        int scroll_x_px = state->scroll_step * STEP_WIDTH;
        int s = (x - pr_x + scroll_x_px) / STEP_WIDTH;
        int n = DAW_NOTES - 1 - (y - pr_y) / state->note_height - state->note_scroll;
        daw_note_t* note = &state->tracks[state->active_track].notes[state->drag_note_idx];

        if (state->is_resizing) {
            int new_len = s - note->start_step + 1;
            if (new_len < 1) new_len = 1;
            if (note->start_step + new_len > DAW_STEPS) new_len = DAW_STEPS - note->start_step;
            note->length_steps = new_len;
        } else {
            int new_start = s - state->drag_offset_step;
            int new_note = n - state->drag_offset_note;
            if (new_start < 0) new_start = 0;
            if (new_start + note->length_steps > DAW_STEPS) new_start = DAW_STEPS - note->length_steps;
            if (new_note < 0) new_note = 0;
            if (new_note >= DAW_NOTES) new_note = DAW_NOTES - 1;
            note->start_step = new_start;
            if (new_note != note->note_index) {
                note->note_index = new_note;
                if (new_note != state->last_preview_note) {
                    state->last_preview_note = new_note;
                    note_preview(state, new_note);
                }
            }
        }
        dirty = TRUE;
    }

    if (dirty) is_dirty(TRUE);
}

static void m_up(struct Window* win, int x, int y) {
    g_event_win = win;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    track_sound_t* ts = &state->sound[state->active_track];

    state->reset_btn_state = state->play_btn_state =
    state->stop_btn_state = state->export_btn_state = state->open_btn_state = BUTTON_STATE_NORMAL;

    ts->br_panel.dragging = FALSE;
    ts->br_panel.edit_row = -1;
    ts->br_panel.edit_start_x = 0;
    state->drum_volume_dragging = FALSE;
    g_cls_last_right_button = FALSE;

    int origin_x = win->x + 4, origin_y = win->y + 24;
    int mouse_x = origin_x + x, mouse_y = origin_y + y;

    if (state->pon.export_dialog->visible) {
        handle_mouse(state->pon.export_dialog, origin_x, origin_y, mouse_x, mouse_y, PON_MOUSE_UP);
        return;
    }
    if (state->pon.open_dialog->visible) {
        handle_mouse(state->pon.open_dialog, origin_x, origin_y, mouse_x, mouse_y, PON_MOUSE_UP);
        return;
    }

    if (state->pon.br_panel->visible) {
        handle_mouse(state->pon.br_panel, origin_x, origin_y, mouse_x, mouse_y, PON_MOUSE_UP);
    }
    handle_mouse(state->pon.drawer, origin_x, origin_y, mouse_x, mouse_y, PON_MOUSE_UP);

    if (state->drag_note_idx >= 0 && state->is_resizing) {
        daw_note_t* note = &state->tracks[state->active_track].notes[state->drag_note_idx];
        if (note->active) get_note_buf(state, state->active_track, note->note_index, note->length_steps);
    }

    state->drag_note_idx = -1;
    state->is_dragging_playhead = FALSE;
    state->is_dragging_scroll = FALSE;
    state->is_dragging_note_scroll = FALSE;
    is_dirty(TRUE);
}

static void on_close(struct Window* win) {
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    daw_state_t* state = (daw_state_t*)p->data;
    if (state->is_playing) { ac97_stop_all(); state->play_sentinel_buf = NULL; }
    else if (state->play_sentinel_buf) { kfree(state->play_sentinel_buf); }
    free_trkcache(state);

    if (state->pon.drawer) PON_free(state->pon.drawer);
    if (state->pon.br_panel) PON_free(state->pon.br_panel);
    if (state->pon.export_dialog) PON_free(state->pon.export_dialog);
    if (state->pon.open_dialog) PON_free(state->pon.open_dialog);

    kfree(state);
    p->data = NULL;
}

void launch_CLStudio(const char* filename) {
    Process* p = create_process("CL Studio");
    if (!p) return;

    daw_state_t* state = (daw_state_t*)kmalloc(sizeof(daw_state_t));
    memset(state, 0, sizeof(daw_state_t));
    state->active_track = 0;
    state->drag_note_idx = -1;
    state->last_preview_note = -1;
    state->playhead_step = 0.0f;
    state->is_dragging_playhead = FALSE;
    state->play_handle = -1;
    state->play_sentinel_buf = NULL;
    state->dialog_mode = EXPORT_MODE_NONE;
    p->data = state;

    for (int t = 0; t < DAW_TRACKS; t++) {
        sprintf(state->tracks[t].name, "TR %d", t + 1);
    }
    strcpy(state->tracks[DRUM_TRACK_INDEX].name, "808");

    uint8 r = 184, g = 4, b = 80;
    Window* win = window_r(p->pid, "CL Studio", -1, -1, 760, 420, r, g, b);
    if (!win) { cleanup_process(p->pid); return; }
    win->min_width = 420;
    win->min_height = 420;

    int roll_wiggle_h = (win->height - 28) - (MENU_BAR_HEIGHT + 8 + SCROLLBAR_H + PLAYHEAD_HEADER_H);
    state->note_height = roll_wiggle_h / 24;
    if (state->note_height < 10) state->note_height = 10;
    state->pr_h = (roll_wiggle_h / state->note_height) * state->note_height;

    int drawer_local_x = (win->width - 8) - DRAWER_WIDTH + 10;
    int drawer_local_y = MENU_BAR_HEIGHT;
    for (int t = 0; t < DAW_TRACKS; t++)
        init_track(&state->sound[t], t, win->x, win->y, drawer_local_x, drawer_local_y);

    win->content_renderer = render_CLStudio;
    win->on_mouse_down = mdown;
    win->on_mouse_move = m_move;
    win->on_mouse_up = m_up;
    win->on_key_press = on_keypress;
    win->on_scroll = on_scroll;
    win->on_close = on_close;

    build_CLS_PON(state, win);
    sync_sidepanel(state);

    if (filename) {
        load_RYS(state, filename);
        while (*filename == '/') filename++;
        strncpy(state->current_filename, filename, sizeof(state->current_filename) - 1);
        state->current_filename[sizeof(state->current_filename) - 1] = '\0';
    }
}