#ifndef GUIDE_H
#define GUIDE_H

#include "gui.h"

void guide_register(const char* app_name, const char* markdown);
void guide_forget(const char* markdown);
void guide_draw(Window* win);
BOOL guide_scroll(Window* win, int mx, int my, int delta);
BOOL guide_mouse(Window* win, int mx, int my, BOOL down, BOOL was_down);

#endif