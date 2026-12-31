#include "ports.h"
#include "serial.h"
#include "string.h"
#include <stdarg.h>

static char g_serial_log[SERIAL_LOG_LINE_COUNT][SERIAL_LOG_LINE_LENGTH];
static char g_serial_log_current[SERIAL_LOG_LINE_LENGTH];
static int g_serial_log_start = 0;
static int g_serial_log_count = 0;
static int g_serial_log_current_len = 0;

static void serial_log_commit(void) {
    int slot;
    if (g_serial_log_count < SERIAL_LOG_LINE_COUNT) {
        slot = (g_serial_log_start + g_serial_log_count) % SERIAL_LOG_LINE_COUNT;
        g_serial_log_count++;
    } else {
        slot = g_serial_log_start;
        g_serial_log_start = (g_serial_log_start + 1) % SERIAL_LOG_LINE_COUNT;
    }

    for (int i = 0; i < g_serial_log_current_len; i++)
        g_serial_log[slot][i] = g_serial_log_current[i];
    g_serial_log[slot][g_serial_log_current_len] = '\0';
    g_serial_log_current_len = 0;
    g_serial_log_current[0] = '\0';
}

static void serial_log_char(char c) {
    if (c == '\r') return;
    if (c == '\n') {
        serial_log_commit();
        return;
    }

    if (g_serial_log_current_len >= SERIAL_LOG_LINE_LENGTH - 1)
        serial_log_commit();
    g_serial_log_current[g_serial_log_current_len++] = c;
    g_serial_log_current[g_serial_log_current_len] = '\0';
}

int serial_log_count(void) {
    return g_serial_log_count + (g_serial_log_current_len > 0 ? 1 : 0);
}

BOOL serial_log_get(int index, char* out, int out_size) {
    int committed = g_serial_log_count;
    int total = serial_log_count();
    int slot;
    int copied = 0;

    if (!out || out_size <= 0 || index < 0 || index >= total)
        return FALSE;

    if (index < committed) {
        slot = (g_serial_log_start + index) % SERIAL_LOG_LINE_COUNT;
        while (copied < out_size - 1 && g_serial_log[slot][copied])
            out[copied] = g_serial_log[slot][copied], copied++;
    } else {
        while (copied < out_size - 1 && g_serial_log_current[copied])
            out[copied] = g_serial_log_current[copied], copied++;
    }
    out[copied] = '\0';
    return TRUE;
}

void serial_init(void) {
    outportb(SERIAL_COM1_INTERRUPT_ENABLE_PORT, 0x00);
    outportb(SERIAL_COM1_LINE_CTRL_REG_PORT, 0x80);
    outportb(SERIAL_COM1_INTERRUPT_DIVISOR_LOW, 0x01);
    outportb(SERIAL_COM1_INTERRUPT_DIVISOR_HIGH, 0x00);
    outportb(SERIAL_COM1_LINE_CTRL_REG_PORT, 0x03);
    outportb(SERIAL_COM1_INT_ID_FIFO_CTRL_PORT, 0xC7);
    outportb(SERIAL_COM1_MODEM_CTRL_REG_PORT, 0x0B);
}

static inline int serial_received(void) {
    return inportb(SERIAL_COM1_LINE_STATUS_REG_PORT) & 1;
}

static inline int serial_tx_ready(void) {
    return inportb(SERIAL_COM1_LINE_STATUS_REG_PORT) & 0x20;
}

char serial_getc(void) {
    while (!serial_received());
    return inportb(SERIAL_COM1_DATA_REGISTER_PORT);
}

void serial_putc(char c) {
    serial_log_char(c);
    while (!serial_tx_ready());
    outportb(SERIAL_COM1_DATA_REGISTER_PORT, c);
}

void serial_puts(const char *s) {
    while (*s)
        serial_putc(*s++);
}

void kprint(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);

    char buf[256];

    while (*fmt) {
        if (*fmt != '%') {
            serial_putc(*fmt++);
            continue;
        }

        fmt++;

        int width = 0;
        if (*fmt == '0')
            while (*++fmt >= '0' && *fmt <= '9')
                width = width * 10 + (*fmt - '0');

        int prec = -1;
        if (fmt[0] == '.' && fmt[1] == '*') {
            prec = va_arg(ap, int);
            fmt += 2;
        }

        switch (*fmt) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            for (int i = 0; (prec < 0 || i < prec) && s[i]; i++)
                serial_putc(s[i]);
            break;
        }

        case 'd':
        case 'i':
            itoa(buf, 'd', va_arg(ap, int));
            serial_puts(buf);
            break;

        case 'u': {
            unsigned int value = va_arg(ap, unsigned int);
            char digits[10];
            int count = 0;
            do {
                digits[count++] = (char)('0' + value % 10);
                value /= 10;
            } while (value);
            while (count > 0)
                serial_putc(digits[--count]);
            break;
        }

        case 'x':
        case 'p': {
            itoa(buf, 'x', va_arg(ap, int));

            int len = strlen(buf);
            while (len++ < width)
                serial_putc('0');

            serial_puts(buf);
            break;
        }

        case 'c':
            serial_putc((char)va_arg(ap, int));
            break;

        case '%':
            serial_putc('%');
            break;
        }

        fmt++;
    }

    va_end(ap);
}