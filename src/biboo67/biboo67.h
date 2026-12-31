#ifndef BIBOO67_H
#define BIBOO67_H

#include "types.h"

extern BOOL senpai_tax;

void biboo67_init(void);
void spawn_the_child(void);
BOOL beebs_allow_redraw(void);
BOOL beebs_allow_partial(void);
BOOL beebs_frame_hungy(void);

BOOL biboo67_m_handle(int mouse_x, int mouse_y, BOOL mouse_down, BOOL mouse_pressed);
BOOL beebs_get_bounds(int* x, int* y, int* width, int* height);
BOOL win_sink_on(void);
void set_win_sink(BOOL enabled);

#endif