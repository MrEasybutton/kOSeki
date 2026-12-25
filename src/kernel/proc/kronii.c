#include "graphics.h"
#include "8259_pic.h"
#include "cmos.h"
#include "ports.h"
#include "string.h"
#include "vesa.h"
#include "isr.h"
#include "gui.h"

#define CLOCK_X 880
#define CLOCK_Y 3

#define DIGIT_W 15
#define DIGIT_H 20
#define FONT FONT_FUZZY
#define DIGIT_SPACING 4
#define GROUP_SPACING 7

// this will be expanded upon sometime, just trust me guys

uint32 timer_ticks = 0;
uint32 g_timer_hz = 0;
static volatile uint32 g_last_act_tick = 0;
static volatile BOOL g_ita_active = FALSE;
static volatile BOOL g_ita_wake_req = FALSE;
static volatile BOOL g_ita_editing = FALSE;
static volatile BOOL g_cpu_idle = FALSE;
static volatile uint32 g_cpu_usage_perc = 0;
static volatile uint32 g_cpu_idle_cycles = 0;
static volatile uint32 g_cpu_total_cycles = 0;
static uint32 g_cpu_idle_start_tsc = 0;
static uint32 g_cpu_last_tsc = 0;
static uint32 g_cpu_sample_ticks = 0;
static uint32 g_cpu_sample_inter = 1;

int idle_secs = 30;

uint32 cpu_usage(void) {
    return g_cpu_usage_perc;
}

static uint32 read_tsc_low(void) {
    uint32 low;
    __asm__ volatile("rdtsc" : "=a"(low) : : "edx");
    return low;
}

void kronii_idle_wait(void) {
    __asm__ volatile("cli" ::: "memory");
    g_cpu_idle = TRUE;
    g_cpu_idle_start_tsc = read_tsc_low();
    __asm__ volatile("sti; hlt; cli" ::: "memory");
    if (g_cpu_idle) {
        g_cpu_idle_cycles += read_tsc_low() - g_cpu_idle_start_tsc;
    }
    g_cpu_idle = FALSE;
    __asm__ volatile("sti" ::: "memory");
}

void kronii_idle_interrupt(void) {
    if (!g_cpu_idle) return;
    g_cpu_idle_cycles += read_tsc_low() - g_cpu_idle_start_tsc;
    g_cpu_idle = FALSE;
}

BOOL kronii_timekeep(void) {
    g_last_act_tick = timer_ticks;
    if (g_ita_active) {
        g_ita_wake_req = TRUE;
        return TRUE;
    }
    return FALSE;
}

BOOL ita_active(void) {
    return g_ita_active;
}

void ita_set_edit(BOOL editing) {
    g_ita_editing = editing;
    if (editing) g_ita_wake_req = FALSE;
}
BOOL ita_is_edit(void) {
    return g_ita_editing;
}

BOOL ita_take_wake(void) {
    if (!g_ita_wake_req) return FALSE;
    g_ita_wake_req = FALSE;
    return TRUE;
}

void ita_start(void) {
    if (g_ita_active) return;
    g_ita_active = TRUE;
    g_ita_wake_req = FALSE;
    is_dirty(TRUE);
}

void ita_wakeup(void) {
    if (!g_ita_active) return;
    g_ita_active = FALSE;
    g_ita_editing = FALSE;
    g_ita_wake_req = FALSE;
    g_last_act_tick = timer_ticks;
    is_bg_dirty(TRUE);
}

void format_time(time_t* t, char* buf) {
    char temp[3];
    
    itoa(temp, 'd', t->hour);
    if (t->hour < 10) {
        strcpy(buf, "0");
        strcat(buf, temp);
    } else {
        strcpy(buf, temp);
    }
    strcat(buf, ":");

    itoa(temp, 'd', t->minute);
    if (t->minute < 10) {
        strcat(buf, "0");
        strcat(buf, temp);
    } else {
        strcat(buf, temp);
    }
    strcat(buf, ":");

    itoa(temp, 'd', t->second);
    if (t->second < 10) {
        strcat(buf, "0");
        strcat(buf, temp);
    } else {
        strcat(buf, temp);
    }
}

void draw_digit(int digit, int x, int y, int font, bool bold) {
    char digit_str[2];
    digit_str[0] = digit + '0';
    digit_str[1] = '\0';

    rect_grad(x, y, 20, 30, RGB(172, 140, 188), RGB(147, 101, 158));
    text(digit_str, x + 6, y + 5, RGB(255, 255, 255), font, bold);
}

void draw_clock(time_t* t, int clock_x, int clock_y) {
    int x = clock_x;
    int y = clock_y;

    rect_grad(clock_x - 4, clock_y - 5, 148, 38, RGB(102, 72, 122), RGB(112, 84, 132));

    draw_digit(t->hour / 10, x, y, FONT, true);
    x += DIGIT_W + DIGIT_SPACING;

    draw_digit(t->hour % 10, x, y, FONT, true);
    x += DIGIT_W + GROUP_SPACING;

    text(":", x + 3, y + 5, RGB(225, 210, 245), FONT, true);
    x += 10;

    draw_digit(t->minute / 10, x, y, FONT, true);
    x += DIGIT_W + DIGIT_SPACING;

    draw_digit(t->minute % 10, x, y, FONT, true);
    x += DIGIT_W + GROUP_SPACING;

    text(":", x + 3, y + 5, RGB(225, 210, 245), FONT, true);
    x += 10;

    draw_digit(t->second / 10, x, y, FONT, true);
    x += DIGIT_W + DIGIT_SPACING;

    draw_digit(t->second % 10, x, y, FONT, true);
}

void timer_handler(REGISTERS* r) {
    timer_ticks++;
    uint32 now = read_tsc_low();
    g_cpu_total_cycles += now - g_cpu_last_tsc;
    g_cpu_last_tsc = now;
    g_cpu_sample_ticks++;

    if (g_cpu_sample_ticks >= g_cpu_sample_inter) {
        uint32 cycles_per_percent = g_cpu_total_cycles / 100;
        uint32 idle_percent = cycles_per_percent ? (g_cpu_idle_cycles / cycles_per_percent) : 0;
        if (idle_percent > 100) idle_percent = 100;
        g_cpu_usage_perc = 100 - idle_percent;
        g_cpu_sample_ticks = 0;
        g_cpu_idle_cycles = 0;
        g_cpu_total_cycles = 0;
    }

    if (idle_secs > 0 && !g_ita_active && g_timer_hz &&
        timer_ticks - g_last_act_tick >= g_timer_hz * idle_secs) {
        g_ita_active = TRUE;
        g_ita_wake_req = FALSE;
        is_dirty(TRUE);
    }
}

void timer_init(uint32 frequency) {
    g_timer_hz = frequency;
    g_cpu_sample_inter = frequency / 4;
    if (g_cpu_sample_inter == 0) g_cpu_sample_inter = 1;
    g_cpu_last_tsc = read_tsc_low();
    g_last_act_tick = timer_ticks;
    uint32 divisor = 1193180 / frequency;
    outportb(0x43, 0x36);
    outportb(0x40, divisor & 0xFF);
    outportb(0x40, (divisor >> 8) & 0xFF);

    register_interrupt_handler(IRQ_BASE + IRQ0_TIMER, timer_handler);
    pic8259_unmask(IRQ0_TIMER);
}