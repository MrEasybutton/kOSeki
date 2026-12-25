#ifndef KRONII_H
#define KRONII_H

#include "isr.h"
#include "cmos.h"

extern uint32_t timer_ticks;
extern int idle_secs;

void format_time(time_t* t, char* buf);
void draw_digit(int digit, int x, int y, int font, BOOL bold);
void draw_clock(time_t* t, int clock_x, int clock_y);
void timer_handler(REGISTERS* r);
void timer_init(uint32 frequency);
BOOL kronii_timekeep(void);

BOOL ita_active(void);
void ita_set_edit(BOOL editing);
BOOL ita_is_edit(void);
BOOL ita_take_wake(void);
void ita_start(void);
void ita_wakeup(void);

uint32 cpu_usage(void);
void kronii_idle_wait(void);
void kronii_idle_interrupt(void);

#endif