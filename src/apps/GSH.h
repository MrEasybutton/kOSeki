#ifndef GSH_H
#define GSH_H

#include "gui.h"

void launch_gsh(void);
typedef void (*gsh_draw_t)(void* context);
typedef BOOL (*gsh_mouse_t)(int x, int y, BOOL left_down, void* context);

void gui_gsh_init(gsh_draw_t draw, gsh_mouse_t mouse, void* context);
void gui_gsh_clear(void* context);

#endif
