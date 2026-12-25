#ifndef YEET_H
#define YEET_H

void render_yeet(void);
void yeet_handle_mouse(int mouse_x, int mouse_y, BOOL left_down, BOOL right_down);
BOOL g_yeet_visible;
BOOL _kb_yeet(void);
void yeet_open(void);
void yeet_close(void);

#endif