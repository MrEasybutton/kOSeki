#ifndef CLSTUDIO_H
#define CLSTUDIO_H

#include "types.h"
#include "gui.h"
#include "synth.h"
#include "pon.h"

#define DAW_TRACKS 5
#define DAW_STEPS 512
#define DAW_NOTES 36
#define MAX_NOTES_PER_TRACK 256
#define BR_PARAM_COUNT 9
#define CLS_PATH_LEN 512

typedef enum {
    PROFILE_BLOODRAVEN = 0,
    PROFILE_COUNT = 1,
} sound_profile_t;

typedef struct {
    BOOL open;
    int x, y;
    BOOL dragging;
    int drag_off_x, drag_off_y;
    int hovered_row;
    int edit_row;
    int edit_start_x;
    float edit_start_val;
} br_panel_state_t;

typedef struct {
    int x, y, w;
    BOOL open;
    int hovered_item;
} dropdown_state_t;

typedef struct {
    PON_Comp* drawer;
    PON_Comp* preset_btn;
    PON_Comp* preset_items[5];
    PON_Comp* modify_btn;
    PON_Comp* clear_btn;
    PON_Comp* drum_volume;

    PON_Comp* br_panel;
    PON_Comp* br_header;
    PON_Comp* br_close_btn;
    PON_Comp* br_rows[BR_PARAM_COUNT];

    PON_Comp* export_dialog;
    PON_Comp* export_filename;
    PON_Comp* export_wav_btn;
    PON_Comp* export_rys_btn;
    PON_Comp* export_cancel_btn;
    PON_Comp* export_ok_btn;
    PON_Comp* open_dialog;
    PON_Comp* open_filename;
    PON_Comp* open_cancel_btn;
    PON_Comp* open_ok_btn;
} cls_pon_ui_t;

typedef struct {
    sound_profile_t profile;
    wave_type_t wave;
    yuri_params_t br;
    dropdown_state_t profile_dd;
    dropdown_state_t wave_dd;
    dropdown_state_t preset_dd;
    int selected_preset;
    br_panel_state_t br_panel;
} track_sound_t;

typedef struct {
    int note_index;
    int start_step;
    int length_steps;
    BOOL active;
} daw_note_t;

typedef struct {
    char name[32];
    daw_note_t notes[MAX_NOTES_PER_TRACK];
} daw_track_t;

typedef enum {
    EXPORT_MODE_NONE,
    EXPORT_MODE_WAV,
    EXPORT_MODE_RYS
} export_mode_t;

typedef struct {
    daw_track_t tracks[DAW_TRACKS];
    track_sound_t sound[DAW_TRACKS];
    int active_track;
    void* pregen_notes[DAW_TRACKS][DAW_NOTES][DAW_STEPS];
    BOOL is_playing;

    cls_pon_ui_t pon;

    int drag_note_idx;
    BOOL is_resizing;
    int drag_offset_step;
    int drag_offset_note;
    int last_preview_note;

    BOOL drawer_open;

    float playhead_step;
    BOOL is_dragging_playhead;
    uint32 play_start_tick;
    int play_handle;

    sint16* play_sentinel_buf;
    uint32 play_total_ms;
    uint32 play_start_step;

    BUTTON_STATE reset_btn_state;
    BUTTON_STATE play_btn_state;
    BUTTON_STATE stop_btn_state;
    BUTTON_STATE export_btn_state;
    BUTTON_STATE open_btn_state;

    int note_height;
    int pr_h;

    int scroll_step;
    BOOL is_dragging_scroll;
    int note_scroll;
    BOOL is_dragging_note_scroll;
    BOOL drum_volume_dragging;

    export_mode_t dialog_mode;
    export_mode_t export_type;
    char dialog_input_buffer[64];
    int dialog_input_pos;
    char current_filename[CLS_PATH_LEN];
} daw_state_t;

void launch_CLStudio(const char* filename);

#endif