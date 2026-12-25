#ifndef GUI_H
#define GUI_H

#include "types.h"

#define MAX_WINDOWS 16
#define TITLEBAR_H 20
#define WIN_BORDER 2

struct Window; 

typedef void (*window_content_renderer_t)(struct Window* window);
typedef void (*window_update_t)(struct Window* window);
#define MAX_DIVIDERS 4

typedef struct Window {
    int id;
    int pid;
    int x, y;
    int width, height;
    int min_width, min_height;
    int default_width, default_height;
    int restore_x, restore_y;
    char* title;
    BOOL active;
    BOOL close_requested;

    void (*content_renderer)(struct Window* win);
    void (*on_close)(struct Window* win);
    void (*on_click)(struct Window* win, int x, int y);
    void (*on_mouse_down)(struct Window* win, int x, int y);
    BOOL (*on_mouse_interact)(struct Window* win, int x, int y);
    void (*on_mouse_up)(struct Window* win, int x, int y);
    void (*on_mouse_move)(struct Window* win, int x, int y);
    void (*on_key_press)(struct Window* win, unsigned int key);
    void (*on_scroll)(struct Window* win, int scroll_delta);
    window_update_t on_update;
    BOOL animated_refresh;

    BOOL split_panes_is_active;
    int split_pos;
    int active_pane;
    BOOL split_dragging;
    
    uint32* frame_cache;
    BOOL frame_cache_dirty; //need rebuild?
    int last_x, last_y;
    int last_w, last_h;

    uint8 avg_r;
    uint8 avg_g;
    uint8 avg_b;

    BOOL split_is_active;
    BOOL split_anim_active;
    BOOL pixelate_is_active;
    int pixelate_block_size;
    uint32 split_anim_ticks;

    int split_dir_x;
    int split_dir_y;
    int split_count;
    int split_ofs[MAX_DIVIDERS];
    int dragging_div_idx;
    int split_anim_last_ofs;

    BOOL guide_open;
    int guide_scroll;
} Window;

void gui_sprite_dirty(void);

typedef enum {
    BUTTON_STATE_NORMAL,
    BUTTON_STATE_HOVER,
    BUTTON_STATE_CLICKED
} BUTTON_STATE;

typedef void (*button_action_t)();
typedef int (*gsh_loc_hit_t)(int x, int y, void* context);
typedef void (*gsh_loc_fun_t)(int location_id, void* context);
typedef void (*gsh_loc_highlight_t)(int location_id, void* context);
typedef void (*gsh_cancel_t)(void* context);

typedef struct {
    int x;
    int y;
    int width;
    int height;
    button_action_t action;
    BUTTON_STATE state;
    char* icon_pixel_data;
    int icon_width;
    int icon_height;
    int icon_row_padded;
    char* icon_path;
    const char* label;
    BOOL is_desktop;

    uint8 avg_r;
    uint8 avg_g;
    uint8 avg_b;
} icon_button_t;

void icon(int x, int y, int width, int height, const char* icon_path, button_action_t action);
void icon_labeled(int x, int y, int width, int height, const char* icon_path, const char* label, button_action_t action);
BOOL desktop_icon_bounds(int index, int* x, int* y, int* width, int* height);
void switchstate(int mouse_x, int mouse_y, BOOL mouse_down, BOOL desktop_blocked);

void g_init(void);
void redraw_all(void);
void close_win(int window_id);
void request_close_win(int window_id);
void focus_win(Window* win);
void desktop();

Window* window(int pid, const char* title, int x, int y, int width, int height); // -1 for autocasc
Window* window_r(int pid, const char* title, int x, int y, int width, int height, uint8 r, uint8 g, uint8 b);
void draw_all_win();
static Window* resize_win_at(int x, int y, int* edges);
static void resize_win(Window* w, int mouse_x, int mouse_y, int screen_w, int screen_h);
void m_win_event_handler(int mouse_x, int mouse_y, BOOL mouse_down);
void m_update(void);
void gui_start_ita(void);

void gsh_start_loc(gsh_loc_hit_t hit_test, gsh_loc_fun_t action, gsh_loc_highlight_t highlight, gsh_cancel_t cancel, void* context);
void gui_cancel_location_pick(void);
BOOL is_yeet_visible(void);

void yeet_handle_key(unsigned char key);

void notif_handler(const char* title, const char* message);
void is_dirty(BOOL dirty);
void is_bg_dirty(BOOL dirty);
void free_icn(icon_button_t* btn);
void handle_scroll_event(int mouse_x, int mouse_y, int scroll_delta);
void gui_cleanup();
void cancel_picker(void);

BOOL get_icn_col(const char* icon_path, uint8* r, uint8* g, uint8* b);
void sample_icn(const char* pixel_data, int width, int height,
                int row_padded, uint8* out_r, uint8* out_g,
                uint8* out_b);

extern BOOL g_screen_dirty;
extern BOOL g_draw_perf_widget;

BOOL is_drag_win(void);
Window* get_active_win();
Window* get_win_by_pid(int pid);
int get_win_count(void);
Window* get_win(int index);

#endif