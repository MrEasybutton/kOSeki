#include "bae.h"
#include "serial.h"
#include "8259_pic.h"
#include "kheap.h"
#include "console.h"
#include "idt.h"
#include "ports.h"
#include "isr.h"
#include "kronii.h"
#include "string.h"
#include "types.h"
#include "vesa.h"
#include "graphics.h"
#include "bmp.h"
#include "fat32.h"
#include "gui.h"

int g_mouse_x_pos, g_mouse_y_pos;
MOUSE_STATUS g_status;
static volatile int g_mouse_wheel_delta = 0;
static BOOL g_mouse_has_wheel = FALSE;
static BOOL g_last_right_clicked = FALSE;
BOOL g_r_clicked = FALSE;
BOOL g_r_edge = FALSE;

#define PS2_STATUS_OUTPUT_FULL (1 << 0)
#define PS2_STATUS_AUX_DATA (1 << 5)
#define PS2_KEYBOARD_DISABLE 0xAD
#define PS2_KEYBOARD_ENABLE 0xAE

int g_mouse_sens = 100;

#define BAE_DFSIZE 12
#define HELP_CURSOR_SIZE 28
#define EDGING 24

int m_width, m_height, m_row_padded;
static char *m_pixel_data;
typedef struct { char* pixels; int w, h, rp; } BaeOutfit;
static BaeOutfit g_cur_normal, g_cur_help;
static BaeOutfit g_cur_resize[4];
static BOOL g_gsh_active = FALSE;
static RESIZE_TYPE g_resize_cursor = NONE;
static BOOL g_resize_flip_x = FALSE;
static BOOL g_resize_flip_y = FALSE;
static BOOL g_cursor_flip_x = FALSE;
static BOOL g_cursor_flip_y = FALSE;
static int g_ass_w = BAE_DFSIZE;
static int g_ass_h = BAE_DFSIZE;

int mouse_getx(void) { return g_mouse_x_pos; }
int mouse_gety(void) { return g_mouse_y_pos; }
int mouse_take_wheel_delta(void) {
    int delta = g_mouse_wheel_delta;
    g_mouse_wheel_delta = 0;
    return delta;
}
BOOL sneaky_bae = FALSE;

static BaeOutfit cursor_load(const char* path) {
    BaeOutfit c = { NULL, BAE_DFSIZE, BAE_DFSIZE, 0 };
    char* file = fat_read_file(path);
    if (!file) return c;

    BMP_FILE_H* fh = (BMP_FILE_H*)file;
    BMP_INFO_H* ih = (BMP_INFO_H*)(file + sizeof(*fh));
    if (fh->type == 0x4D42 && ih->bpp == 24 && ih->width > 0 && ih->height > 0) {
        int rp = (ih->width * 3 + 3) & ~3;
        uint32 size = (uint32)rp * ih->height;
        char* px = (char*)kmalloc(size);
        if (px) {
            memcpy(px, file + fh->offset, size);
            c.pixels = px;
            c.w = ih->width;
            c.h = ih->height;
            c.rp = rp;
        }
    }
    kfree(file);
    return c;
}

static BOOL select_cursor(void) {
    const BaeOutfit* c = &g_cur_normal;
    BOOL flip_x = FALSE;
    BOOL flip_y = FALSE;
    if (g_gsh_active && g_cur_help.pixels) c = &g_cur_help;
    else if (g_resize_cursor != NONE && g_cur_resize[g_resize_cursor].pixels) {
        c = &g_cur_resize[g_resize_cursor];
        flip_x = g_resize_flip_x;
        flip_y = g_resize_flip_y;
    }
    BOOL changed = m_pixel_data != c->pixels || m_width != c->w ||
                   m_height != c->h || g_cursor_flip_x != flip_x ||
                   g_cursor_flip_y != flip_y;
    m_pixel_data = c->pixels;
    m_width = c->w;
    m_height = c->h;
    m_row_padded = c->rp;
    g_cursor_flip_x = flip_x;
    g_cursor_flip_y = flip_y;
    return changed;
}

void bae_get_some_help(BOOL enabled) {
    if (g_gsh_active == enabled) return;
    g_gsh_active = enabled;
    select_cursor();
}

BOOL resize_cursor(RESIZE_TYPE cur, BOOL flip_x, BOOL flip_y) {
    if (cur < NONE || cur > RESIZE_DIAG) {
        kprint("[bae] invalid resize cur %d\n", (int)cur);
        return FALSE;
    }
    if (g_resize_cursor == cur && g_resize_flip_x == flip_x && g_resize_flip_y == flip_y) {
        return FALSE;
    }
    g_resize_cursor = cur;
    g_resize_flip_x = flip_x;
    g_resize_flip_y = flip_y;
    return select_cursor();
}

static BOOL ps2_wait_output(BOOL aux) {
    uint32 t = 676767;
    while (t--) {
        uint8 s = inportb(PS2_CMD_PORT);
        if ((s & PS2_STATUS_OUTPUT_FULL) &&
           ((s & PS2_STATUS_AUX_DATA) != 0) == aux) {
            return TRUE;
        }
        asm volatile("pause");
    }
    return FALSE;
}

void mouse_wait(BOOL write) {
    if (!write) {
        if (!ps2_wait_output(TRUE)) kprint("[bae] timeout waiting for mouse response\n");
        return;
    }
    uint32 t = 676767;
    while (t--) {
        if (!(inportb(PS2_CMD_PORT) & 2)) return;
        asm volatile("pause");
    }
    kprint("[bae] timeout waiting for controller input\n");
}

void mouse_write(uint8 data) {
    mouse_wait(TRUE);
    outportb(PS2_CMD_PORT, 0xD4);
    mouse_wait(TRUE);
    outportb(MOUSE_DATA_PORT, data);
}

uint8 mouse_read(void) {
    mouse_wait(FALSE);
    return inportb(MOUSE_DATA_PORT);
}

static void PS2_flush_out(void) {
    for (uint32 count = 0; count < 10000; count++) {
        if (!(inportb(PS2_CMD_PORT) & PS2_STATUS_OUTPUT_FULL)) break;
        (void)inportb(MOUSE_DATA_PORT);
    }
}

static BOOL mouse_write_n_ack(uint8 cmd) {
    for (int attempt = 0; attempt < 3; attempt++) {
        mouse_write(cmd);
        if (mouse_read() == MOUSE_ACKNOWLEDGE) return TRUE;
    }
    return FALSE;
}

void get_mouse_status(char b, MOUSE_STATUS *s) {
    unsigned char packet = (unsigned char)b;
    memset(s, 0, sizeof(*s));
    s->left_button = (packet & 0x01) != 0;
    s->right_button = (packet & 0x02) != 0;
    s->middle_button = (packet & 0x04) != 0;
    s->always_1 = (packet & 0x08) != 0;
    s->x_sign = (packet & 0x10) != 0;
    s->y_sign = (packet & 0x20) != 0;
    s->x_overflow = (packet & 0x40) != 0;
    s->y_overflow = (packet & 0x80) != 0;
}

void m_render(int x, int y) {
    if (sneaky_bae) return;
    if (!m_pixel_data || m_width <= 0 || m_height <= 0) { // generic ass placeholder, if you see this you probably ran this without the assets disk image
        for (int sy = 0; sy < BAE_DFSIZE; sy++) {
            for (int sx = 0; sx < BAE_DFSIZE; sx++) {
                BOOL inside = (sy < 16 && sx <= sy / 2) || (sy >= 16 && sy < 24 && sx >= 2 && sx <= 10);
                BOOL border = inside && (sx == 0 || sx == sy / 2 || sy == 0 || (sy >= 16 && sx == 2) || (sy >= 16 && sx == 10));
                if (inside) { pixel(x + sx, y + sy, border ? RGB(0, 0, 0) : RGB(200, 125, 215)); }
            }
        }
        return;
    }

    int shadow_offset = 1;
    uint32 shadow_color = RGBA(0, 0, 0, 67);

    // i just love Latinas, Sonic
    for (int sy = 0; sy < m_height; sy++) {
        int source_y = g_cursor_flip_y ? m_height - 1 - sy : sy;
        char *row = m_pixel_data + (m_height - 1 - source_y) * m_row_padded;

        for (int sx = 0; sx < m_width; sx++) {
            int source_x = g_cursor_flip_x ? m_width - 1 - sx : sx;
            uint8 b = row[source_x * 3 + 0];
            uint8 g = row[source_x * 3 + 1];
            uint8 r = row[source_x * 3 + 2];

            if (!(r == 255 && g == 255 && b == 255)) {
                int dx = x + sx + shadow_offset;
                int dy = y + sy + shadow_offset;
                pixel(dx, dy, shadow_color);
            }
        }
    }

    for (int sy = 0; sy < m_height; sy++) {
        int source_y = g_cursor_flip_y ? m_height - 1 - sy : sy;
        char *row = m_pixel_data + (m_height - 1 - source_y) * m_row_padded;

        for (int sx = 0; sx < m_width; sx++) {
            int source_x = g_cursor_flip_x ? m_width - 1 - sx : sx;
            uint8 b = row[source_x * 3 + 0];
            uint8 g = row[source_x * 3 + 1];
            uint8 r = row[source_x * 3 + 2];

            if (r == 255 && g == 255 && b == 255)
                continue;

            uint32 c = RGB(r, g, b);
            pixel(x + sx, y + sy, c);
        }
    }
}

void m_handler(REGISTERS *r) {
    static uint8 cycle = 0;
    static uint8 b[4];
    static int dbg = 0;
    if (dbg < 3) { kprint("[bae] mouse irq fired\n"); dbg++; }

    while (inportb(PS2_CMD_PORT) & PS2_STATUS_OUTPUT_FULL) {
        uint8 status = inportb(PS2_CMD_PORT);
        if (!(status & PS2_STATUS_AUX_DATA)) break;

        uint8 data = inportb(MOUSE_DATA_PORT);
        if (cycle == 0 && !(data & 0x08)) continue;

        b[cycle++] = data;
        int packet_size = g_mouse_has_wheel ? 4 : 3;
        if (cycle == packet_size) {
            int old_mouse_x = g_mouse_x_pos;
            int old_mouse_y = g_mouse_y_pos;
            BOOL old_left_button = g_status.left_button;
            BOOL old_right_button = g_status.right_button;
            get_mouse_status(b[0], &g_status);
            g_r_edge = g_status.right_button && !g_last_right_clicked;
            g_r_clicked = g_status.right_button;
            g_last_right_clicked = g_status.right_button;

            // if (g_r_edge) kprint("[bae] right button packet: raw=%02x left=%d right=%d\n", (unsigned char)b[0], (int)g_status.left_button, (int)g_status.right_button);

            int w = m_width + 1;
            int h = m_height + 1;
            int sens = g_mouse_sens;
            if (sens < 1) sens = 1;

            g_mouse_x_pos += ((sint8)b[1] * sens) / 100;
            g_mouse_y_pos -= ((sint8)b[2] * sens) / 100;
            if (g_mouse_has_wheel) {
                int wheel = (int)(b[3] & 0x0F);
                if (wheel & 0x08) wheel -= 16;
                g_mouse_wheel_delta += wheel;
            }

            if (g_mouse_x_pos < 0) g_mouse_x_pos = 0;
            if (g_mouse_y_pos < 0) g_mouse_y_pos = 0;
            int max_x = (int)vbe_get_width() - w + EDGING;
            int max_y = (int)vbe_get_height() - h + EDGING;
            if (max_x < 0) max_x = 0;
            if (max_y < 0) max_y = 0;
            if (g_mouse_x_pos > max_x) g_mouse_x_pos = max_x;
            if (g_mouse_y_pos > max_y) g_mouse_y_pos = max_y;

            if (b[1] || b[2] || (g_mouse_has_wheel && b[3]) ||
                g_mouse_x_pos != old_mouse_x ||
                g_mouse_y_pos != old_mouse_y ||
                g_status.left_button != old_left_button ||
                g_status.right_button != old_right_button) {

                kronii_timekeep();
            }

            cycle = 0;
        }
    }

}


void set_mouse_rate(uint8 rate) {
    if (!mouse_write_n_ack(MOUSE_CMD_SAMPLE_RATE)) {
        kprint("[bae] failed to send mouse sample rate command\n");
        return;
    }
    if (!mouse_write_n_ack(rate)) kprint("[bae] failed to send mouse sample rate data\n");
}

void mouse_init(void) {
    extern void splash();
    splash("init bae...");
    uint8 s;

    // block input until bae resolves so it wont enter the buffer, also flush output
    mouse_wait(TRUE);
    outportb(PS2_CMD_PORT, PS2_KEYBOARD_DISABLE);
    PS2_flush_out();

    g_mouse_x_pos = (int)vbe_get_width() / 2 - 28;
    g_mouse_y_pos = (int)vbe_get_height() / 2 - 28;

    g_cur_normal = cursor_load("/SYSTEM/mausgem.bmp");
    g_cur_help = cursor_load("/SYSTEM/grindstone.bmp");
    static const char* resize_paths[] = {
        "/SYSTEM/mausdir/maushorz.bmp",
        "/SYSTEM/mausdir/mausvert.bmp",
        "/SYSTEM/mausdir/mausdiag.bmp"
    }; // custom soon??
    for (int i = RESIZE_HORZ; i <= RESIZE_DIAG; i++) {
        g_cur_resize[i] = cursor_load(resize_paths[i - RESIZE_HORZ]);
        if (!g_cur_resize[i].pixels) {
            kprint("[bae] resize cur %s unavailable!\n", resize_paths[i - RESIZE_HORZ]);
        } else if (g_cur_resize[i].w > 31 || g_cur_resize[i].h > 31) {
            kprint("[bae] resize cur %s is too large~\n", resize_paths[i - RESIZE_HORZ]);
            kfree(g_cur_resize[i].pixels);
            g_cur_resize[i].pixels = NULL;
        }
    }

    m_pixel_data = g_cur_normal.pixels;
    m_width = g_cur_normal.w;
    m_height = g_cur_normal.h;
    m_row_padded = g_cur_normal.rp;

    mouse_wait(TRUE);
    outportb(PS2_CMD_PORT, 0xA8);

    splash("preparing bae...");

    mouse_wait(TRUE);
    outportb(PS2_CMD_PORT, 0x20);
    if (!ps2_wait_output(FALSE)) {
        kprint("[bae] timeout reading controller configuration\n");
        mouse_wait(TRUE);
        outportb(PS2_CMD_PORT, PS2_KEYBOARD_ENABLE);
        return;
    }
    s = inportb(MOUSE_DATA_PORT) | 2;
    mouse_wait(TRUE);
    outportb(PS2_CMD_PORT, MOUSE_DATA_PORT);
    mouse_wait(TRUE);
    outportb(MOUSE_DATA_PORT, s);
    
    splash("...");

    if (!mouse_write_n_ack(MOUSE_CMD_SET_DEFAULTS)) {
        kprint("[bae] failed to ack set_defaults\n");
        mouse_wait(TRUE);
        outportb(PS2_CMD_PORT, PS2_KEYBOARD_ENABLE);
        return;
    }

    set_mouse_rate(200);
    set_mouse_rate(100);
    set_mouse_rate(80);

    mouse_write(MOUSE_CMD_MOUSE_ID);
    if (mouse_read() != MOUSE_ACKNOWLEDGE) {
        kprint("[bae] mouse did not ack ID command\n");
    } else {
        uint8 mouse_id = mouse_read();
        g_mouse_has_wheel = (mouse_id == 3);
        kprint("[bae] mouse ID=%d, wheel=%s\n", (int)mouse_id, g_mouse_has_wheel ? "yes" : "no");
    }

    set_mouse_rate(67);

    PS2_flush_out();
    if (!mouse_write_n_ack(MOUSE_CMD_ENABLE_PACKET_STREAMING)) {
        kprint("[bae] failed to ack enable_packet_sstreaming\n");
        mouse_wait(TRUE);
        outportb(PS2_CMD_PORT, PS2_KEYBOARD_ENABLE);
        return;
    }

    mouse_wait(TRUE);
    outportb(PS2_CMD_PORT, 0xD4);
    mouse_wait(TRUE);
    outportb(MOUSE_DATA_PORT, MOUSE_CMD_REQUEST_SINGLE_PACKET);
    if (mouse_read() == MOUSE_ACKNOWLEDGE) {
        PS2_flush_out();
    }

    register_interrupt_handler(IRQ_BASE + 12, m_handler);
    pic8259_unmask(12);
    mouse_wait(TRUE);
    outportb(PS2_CMD_PORT, PS2_KEYBOARD_ENABLE);
    kprint("[bae] mouse init complete! (irq12 registered)\n");
}