#ifndef SBG_GAME_H
#define SBG_GAME_H

#include "sbg_shared.h"

#define BOARDFRAME_PAD 2

typedef struct {
    int x, y, width, height;
} jame_region_t;

typedef struct {
    int origin_x, origin_y;
    jame_region_t play_area;
    jame_region_t board;
    jame_region_t sidebar;
    jame_region_t controls;
} jame_view_t;

void rrect_border(int x, int y, int width, int height, uint32 color);

typedef enum {
    SBG_POINTER_MOVE,
    SBG_POINTER_DOWN,
    SBG_POINTER_UP
} SBG_ptr_action_t;

typedef uint16 SBG_action_id_t;

typedef struct {
    SBG_ptr_action_t action;
    int x, y;
} SBG_ptr_event_t;

typedef enum {
    SBG_INPUT_PRESSED,
    SBG_INPUT_RELEASED
} SBG_input_phase_t;

typedef struct {
    SBG_action_id_t action_id;
    SBG_input_phase_t phase;
} SBG_input_event_t;

typedef struct {
    unsigned int key;
    uint8 scan_code;
    SBG_action_id_t action_id;
} SBG_key_binding_t;

BOOL inp_down(const SBG_state_t *app, SBG_action_id_t action_id);

typedef struct game_contr {
    const char *id;
    const char *title;

    void (*init)(SBG_state_t *app, void **game_data, uint32 seed);
    void (*update)(SBG_state_t *app, void *game_data);
    void (*render)(SBG_state_t *app, void *game_data, const jame_view_t *view);
    void (*render_sidebar)(SBG_state_t *app, void *game_data, const jame_view_t *view);
    const SBG_key_binding_t *key_bindings;
    int key_binding_count;
    
    void (*input_handler)(SBG_state_t *app, void *game_data, const SBG_input_event_t *event);
    void (*ptr_handler)(SBG_state_t *app, void *game_data, const jame_view_t *view, const SBG_ptr_event_t *event);
    void (*mqtt_handler)(SBG_state_t *app, void *game_data, const char *subtopic, const uint8 *payload, uint16 len);
    void (*cleanup)(void *game_data);
} jame_contr_t;

#endif
