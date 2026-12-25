#include "kernel.h"
#include "cmdtree.h"
#include "grem.h"
#include "registry.h"
#include "console.h"
#include "string.h"
#include "gdt.h"
#include "idt.h"
#include "keyboard.h"
#include "bae.h"
#include "multiboot.h"
#include "graphics.h"
#include "ide.h"
#include "8259_pic.h"
#include "pmm.h"
#include "kheap.h"
#include "vesa.h"
#include "fat32.h"
#include "bmp.h"
#include "video.h"
#include "gui.h"
#include "ac97.h"
#include "apps/CLPlayer.h"
#include "synth.h"
#include "fat32.h"
#include "speaker.h"
#include "cmos.h"
#include "isr.h"
#include "kronii.h"
#include "pci.h"
#include "e1000.h"
#include "net.h"
#include "utils.h"
#include "procsys.h"
#include "timer.h"

#define INITIAL_HEAP_BLOCKS 1024u
#define MAX_HEAP_BLOCKS 8192u
#include "cmos.h"
#include "serial.h"
#include "lwip/timeouts.h"
#include "kmath.h"
#include "string.h"
#include "apps/Pebbleshell.h"
#include "apps/Reaper.h"
#include "apps/WAHtercolour.h"
#include "apps/Novella.h"
#include "apps/CLStudio.h"
#include "biboo67/biboo67.h"
#include "baux2/baux2.h"
#include "misc/config.h"

int CLOCK_X = 880;
int CLOCK_Y = 3;

uint32 PM1A_CNT_BLK, PM1B_CNT_BLK = 0;

KERNEL_MEMORY_MAP g_kmap;
uint8 g_video_mode = VIDEO_MODE_TEXT;

extern char* fat_read_file(char* fpath);
extern void preload_thumbnails();
extern void launch_gsh(void);

int atoi(const char* str) {
    int result = 0;
    for (size_t i = 0; str[i] != '\0'; i++) {
        if (str[i] < '0' || str[i] > '9') break;
        result = result * 10 + (str[i] - '0');
    }
    return result;
}

uint32 g_current_dir_cluster = 2;
char g_current_path[256] = "/";

char* g_wllp_path = "SYSTEM/wllp/bliss-wllp.png";
char* g_wallpaper_bmp_base_data = NULL;
char* g_wllp_data = NULL;
static Bitmap* g_wallpaper_bitmap = NULL;
int g_wllp_width = 0;
int g_wllp_height = 0;
int g_wallpaper_row_padded = 0;

static uint32* g_wallpaper_cache = NULL;
static int g_wallpaper_cache_width = 0;
static int g_wallpaper_cache_height = 0;
static BOOL g_wallpaper_cache_valid = FALSE;

static int init_graphics(void) {
    int result = vesa_init(SCREEN_WIDTH, SCREEN_HEIGHT, 32);
    if (result == 0) {
        CLOCK_X = (int)vbe_get_width() - 144;
        if (CLOCK_X < 8) CLOCK_X = 8;
    }
    return result;
}

static void draw_bootfrm(const char* title, const char* message) {
    int screen_width = (int)vbe_get_width();
    int screen_height = (int)vbe_get_height();
    rect_grad(0, 0, screen_width, screen_height, RGB(186, 158, 224), RGB(240, 182, 224));

    rect_grad(0, 0, screen_width, 36, RGB(118, 90, 168), RGB(168, 132, 198));
    rect_grad(0, 0, screen_width, 16, RGB(255, 250, 255), RGB(196, 168, 220));
    rect(0, 36, screen_width, 1, RGB(240, 232, 250));

    int box_x = (screen_width - 360) / 2;
    int box_y = (screen_height - 140) / 2;
    int box_w = 360;
    int box_h = 140;
    int pad_x = 16;
    int text_x = box_x + pad_x;

    rect(box_x + 4, box_y + 6, box_w, box_h, RGB(150, 130, 176));

    rect(box_x, box_y, box_w, box_h, RGB(255, 255, 255));
    rect(box_x + 2, box_y + 2, box_w - 4, box_h - 4, RGB(214, 198, 236));
    rect(box_x + 6, box_y + 6, box_w - 12, box_h - 12, RGB(247, 242, 255));

    rect_grad(box_x + 6, box_y + 6, box_w - 12, (box_h - 12) * 2 / 5, RGB(255, 255, 255), RGB(247, 242, 255));

    rect(box_x + 6, box_y + 6, box_w - 12, 2, RGB(255, 255, 255));

    if (title)
        text_ex(title, text_x, box_y + 12, RGB(74, 62, 104), FONT_DEFAULT, TRUE, 2);

    if (message) {
        char l1[96] = {0}, l2[96] = {0};

        if (strlen(message) > 34) {
            int split = 34;
            while (split > 0 && message[split] != ' ')
                split--;

            if (split > 0) {
                memcpy(l1, message, split);
                l1[split] = 0;
                strcpy(l2, message + split + 1);

                text_ex(l1, text_x, box_y + 50, RGB(94, 80, 120), FONT_KALNIA, FALSE, 1);
                text_ex(l2, text_x, box_y + 64, RGB(94, 80, 120), FONT_KALNIA, FALSE, 1);
            } else {
                text_ex(message, text_x, box_y + 57, RGB(94, 80, 120), FONT_KALNIA, FALSE, 1);
            }
        } else text_ex(message, text_x, box_y + 57, RGB(94, 80, 120), FONT_KALNIA, FALSE, 1);
    }

    text_ex("BIBOO is preparing...", text_x, box_y + 88, RGB(122, 108, 152), FONT_DEFAULT, TRUE, 1);
    text_ex("please wait warmly", text_x, box_y + 106, RGB(122, 108, 152), FONT_DEFAULT, TRUE, 1);

    swapbuf();
}

void splash(const char* message) {
    if (init_graphics() < 0) return;
    draw_bootfrm("kOSeki", message ? message : "BOOTING...");
}

static uint8 panic_glyph(char ch, int row) {
    static const uint8 k[7] = {0x11, 0x11, 0x12, 0x1C, 0x12, 0x11, 0x11};
    static const uint8 b[7] = {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    static const uint8 e[7] = {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    static const uint8 r[7] = {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    static const uint8 n[7] = {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    static const uint8 l[7] = {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    static const uint8 w[7] = {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A};
    static const uint8 h[7] = {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    static const uint8 m[7] = {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    static const uint8 p[7] = {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    static const uint8 a[7] = {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    static const uint8 i[7] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F};
    static const uint8 cglyph[7] = {0x0F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0F};
    static const uint8 o[7] = {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    static const uint8 d[7] = {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E};
    static const uint8 s[7] = {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    static const uint8 t[7] = {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    static const uint8 u[7] = {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    static const uint8 y[7] = {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04};
    static const uint8 g[7] = {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E};
    static const uint8 LB[7] = {0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E};
    static const uint8 RB[7] = {0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E};
    static const uint8 ell[7] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x15};
    static const uint8 exclamation[7] = {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
    static const uint8 glyph_empty[7] = {0, 0, 0, 0, 0, 0, 0};
    const uint8* glyph = glyph_empty;

    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - ('a' - 'A'));
    switch (ch) {
        case 'K': glyph = k; break;
        case 'B': glyph = b; break;
        case 'E': glyph = e; break;
        case 'R': glyph = r; break;
        case 'N': glyph = n; break;
        case 'L': glyph = l; break;
        case 'W': glyph = w; break;
        case 'H': glyph = h; break;
        case 'M': glyph = m; break;
        case 'P': glyph = p; break;
        case 'A': glyph = a; break;
        case 'I': glyph = i; break;
        case 'C': glyph = cglyph; break;
        case 'O': glyph = o; break;
        case 'D': glyph = d; break;
        case 'S': glyph = s; break;
        case 'T': glyph = t; break;
        case 'U': glyph = u; break;
        case 'Y': glyph = y; break;
        case 'G': glyph = g; break;
        case '(': glyph = LB; break;
        case ')': glyph = RB; break;
        case '~': glyph = ell; break;
        case '!': glyph = exclamation; break;
        default: break;
    }
    return row >= 0 && row < 7 ? glyph[row] : 0;
}

static void panic_draw_text(const char* text, int x, int y, int scale, uint32 colour) {
    for (int i = 0; text[i] != '\0'; i++) {
        if (text[i] != ' ') {
            for (int row = 0; row < 7; row++) {
                uint8 bits = panic_glyph(text[i], row);
                for (int col = 0; col < 5; col++) {
                    if (bits & (1u << (4 - col))) {
                        for (int py = 0; py < scale; py++) {
                            int draw_y = y + row * scale + py;
                            if (draw_y < 0 || draw_y >= (int)g_height) continue;
                            uint32* dst = (uint32 *)((uint8 *)g_vbe_buffer +
                                draw_y * g_vbe_pitch);
                            for (int px = 0; px < scale; px++) {
                                int draw_x = x + col * scale + px;
                                if (draw_x >= 0 && draw_x < (int)g_width)
                                    dst[draw_x] = colour;
                            }
                        }
                    }
                }
            }
        }
        x += 6 * scale;
    }
}

void panic_splash(void) {
    static const uint16_t icon[16] = {
        0x0000,
        0x0000,
        0x821C,
        0x4424,
        0x4444,
        0x2884,
        0x2884,
        0x1084,
        0x1084,
        0x2884,
        0x2884,
        0x4444,
        0x4424,
        0x821C,
        0x0000,
        0x0000,
    };
    const uint32 bg = RGB(28, 8, 48);
    const uint32 accent = RGB(200, 120, 255);
    const uint32 textcol = RGB(240, 232, 255);
    const uint32 subcol = RGB(180, 165, 220);
    const int size = 10;

    if (!g_vbe_buffer || !g_vbe_pitch || !g_width || !g_height) return;
    for (uint32 y = 0; y < g_height; y++) {
        uint32* row = (uint32 *)((uint8 *)g_vbe_buffer + y * g_vbe_pitch);
        for (uint32 x = 0; x < g_width; x++) row[x] = bg;
    }

    int icon_width = 16 * size;
    
    const char* title = "bweh! rock down";
    const char* subtitle = "kOSeki has been halted (GP)";
    const char* prompt = "gomennasai~ please try restarting!";
    const int title_scale = 5;
    const int subtitle_scale = 3;
    const int prompt_scale = 2;
    const int text_gap = 52;
    const int line_gap = 18;
    int title_width = strlen(title) * 6 * title_scale;
    int subtitle_width = strlen(subtitle) * 6 * subtitle_scale;
    int prompt_width = strlen(prompt) * 6 * prompt_scale;
    int text_width = title_width;
    if (subtitle_width > text_width) text_width = subtitle_width;
    if (prompt_width > text_width) text_width = prompt_width;

    int group_width = icon_width + text_gap + text_width;
    int group_x = ((int)g_width - group_width) / 2;
    int icon_x = group_x;
    int icon_y = ((int)g_height - icon_width) / 2;
    int text_x = icon_x + icon_width + text_gap;
    
    for (int row = 0; row < 16; row++) {
        for (int col = 0; col < 16; col++) {
            if (icon[row] & (1u << (15 - col))) {
                for (int py = 0; py < size; py++) {
                    int draw_y = icon_y + row * size + py;
                    if (draw_y < 0 || draw_y >= (int)g_height) continue;
                    uint32* dst = (uint32 *)((uint8 *)g_vbe_buffer +
                        draw_y * g_vbe_pitch);
                    for (int px = 0; px < size; px++) {
                        int draw_x = icon_x + col * size + px;
                        if (draw_x >= 0 && draw_x < (int)g_width)
                            dst[draw_x] = accent;
                    }
                }
            }
        }
    }
    
    int text_height = 7 * title_scale + line_gap +
                      7 * subtitle_scale + line_gap +
                      7 * prompt_scale;
    int text_y = ((int)g_height - text_height) / 2;

    panic_draw_text(title, text_x, text_y, title_scale, textcol);
    text_y += 7 * title_scale + line_gap;
    panic_draw_text(subtitle, text_x, text_y, subtitle_scale, subcol);
    text_y += 7 * subtitle_scale + line_gap;
    panic_draw_text(prompt, text_x, text_y, prompt_scale, textcol);
}

void set_text_mode() {
    g_video_mode = VIDEO_MODE_TEXT;
    console_init(COLOR_BRIGHT_MAGENTA, COLOR_BLACK);
    printf("text. \n");
}

void placeholdact() {
    printf("icon clicked\n");
}

void delay(uint32 value) {
    for (volatile uint32 i = 0; i < value;) {
        __asm__ __volatile__ (
            "nop\n"
        );
        i++;
    }
}

extern BOOL _kb_combo(BOOL* was_pressed, uint8 key1, uint8 key2);
static BOOL _kb_reboot(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_LEFT_CTRL, SCAN_CODE_KEY_R);
}
static BOOL _kb_shutdown(void) {
    static BOOL was_pressed = FALSE;
    return _kb_combo(&was_pressed, SCAN_CODE_KEY_LEFT_CTRL, SCAN_CODE_KEY_Q);
}

/* murder
static BOOL _kb_gp_test(void) {
    static BOOL was_pressed = FALSE;
    if (!_kb_combo(&was_pressed, SCAN_CODE_KEY_K, SCAN_CODE_KEY_4)) return FALSE;

#if defined(__i386__) || defined(__x86_64__)
    __asm__ __volatile__ (
        "movw $0xffff, %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        :
        :
        : "ax", "memory"
    );
#endif
    return TRUE;
}
*/

static inline void outb(uint16 port, uint8 val) {
    asm volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline void outw(uint16 port, uint16 val) {
    asm volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

void reboot(void) {
    asm volatile("cli");
    outb(0x64, 0xFE);
    while (1) asm volatile("hlt");
}

void shutdown(uint32 pm1a_cnt, uint32 pm1b_cnt) {
    asm volatile("cli");

    // no fadt parsed? fallback to kb reset
    if (pm1a_cnt == 0) {
        outb(0x64, 0xFE);
        while (1) asm volatile("hlt");
    }

    uint16 slp_en = (1 << 13);
    uint16 slp_typ[] = { 5, 0, 7, 1, 2 }; //commons

    for (int i = 0; i < 5; i++) {
        uint16 payload = (slp_typ[i] << 10) | slp_en;
        outw((uint16)pm1a_cnt, payload);
        if (pm1b_cnt) outw((uint16)pm1b_cnt, payload);
        for (volatile int d = 0; d < 200000; d++);
    }

    while (1) asm volatile("hlt");
}

static int desktop_icon_count(void) {
    return (int)len_app_ic();
}

int get_mm(KERNEL_MEMORY_MAP *kmap, MULTIBOOT_INFO *mboot_info) {
    uint32 i;

    if (kmap == NULL) return -1;
    kmap->kernel.k_start_addr = (uint32)&__kernel_section_start;
    kmap->kernel.k_end_addr = (uint32)&__kernel_section_end;
    kmap->kernel.k_len = ((uint32)&__kernel_section_end - (uint32)&__kernel_section_start);

    kmap->kernel.text_start_addr = (uint32)&__kernel_text_section_start;
    kmap->kernel.text_end_addr = (uint32)&__kernel_text_section_end;
    kmap->kernel.text_len = ((uint32)&__kernel_text_section_end - (uint32)&__kernel_text_section_start);

    kmap->kernel.data_start_addr = (uint32)&__kernel_data_section_start;
    kmap->kernel.data_end_addr = (uint32)&__kernel_data_section_end;
    kmap->kernel.data_len = ((uint32)&__kernel_data_section_end - (uint32)&__kernel_data_section_start);

    kmap->kernel.rodata_start_addr = (uint32)&__kernel_rodata_section_start;
    kmap->kernel.rodata_end_addr = (uint32)&__kernel_rodata_section_end;
    kmap->kernel.rodata_len = ((uint32)&__kernel_rodata_section_end - (uint32)&__kernel_rodata_section_start);

    kmap->kernel.bss_start_addr = (uint32)&__kernel_bss_section_start;
    kmap->kernel.bss_end_addr = (uint32)&__kernel_bss_section_end;
    kmap->kernel.bss_len = ((uint32)&__kernel_bss_section_end - (uint32)&__kernel_bss_section_start);

    kmap->system.total_memory = mboot_info->mem_low + mboot_info->mem_high;

    for (i = 0; i < mboot_info->mmap_length; i += sizeof(MULTIBOOT_MEMORY_MAP)) {
        MULTIBOOT_MEMORY_MAP *mmap = (MULTIBOOT_MEMORY_MAP *)(mboot_info->mmap_addr + i);
        if (mmap->type != MULTIBOOT_MEMORY_AVAILABLE) continue;
        if (mmap->addr_low == kmap->kernel.text_start_addr) {
            kmap->available.start_addr = kmap->kernel.k_end_addr + 1024 * 1024;
            kmap->available.end_addr = mmap->addr_low + mmap->len_low;
            kmap->available.size = kmap->available.end_addr - kmap->available.start_addr;
            return 0;
        }
    }

    return -1;
}

void report_mm(KERNEL_MEMORY_MAP *kmap) {
    printf("kernel:\n");
    printf("kernel-start: 0x%x, kernel-end: 0x%x, TOTAL: %d bytes\n",
            kmap->kernel.k_start_addr, kmap->kernel.k_end_addr, kmap->kernel.k_len);
    printf("text-start: 0x%x, text-end: 0x%x, TOTAL: %d bytes\n",
            kmap->kernel.text_start_addr, kmap->kernel.text_end_addr, kmap->kernel.text_len);
    printf("data-start: 0x%x, data-end: 0x%x, TOTAL: %d bytes\n",
            kmap->kernel.data_start_addr, kmap->kernel.data_end_addr, kmap->kernel.data_len);
    printf("rodata-start: 0x%x, rodata-end: 0x%x, TOTAL: %d\n",
            kmap->kernel.rodata_start_addr, kmap->kernel.rodata_end_addr, kmap->kernel.rodata_len);
    printf("bss-start: 0x%x, bss-end: 0x%x, TOTAL: %d\n", 
            kmap->kernel.bss_start_addr, kmap->kernel.bss_end_addr, kmap->kernel.bss_len);

    printf("total_memory: %d KB\n", kmap->system.total_memory);
    printf("available:\n");
    printf("start_adddr: 0x%x\n end_addr: 0x%x\n size: %d\n", 
            kmap->available.start_addr, kmap->available.end_addr, kmap->available.size);
}

BOOL is_cd(char *b) {
    if((b[0]=='c')&&(b[1]=='d'))
        if(b[2]==' '||b[2]=='\0')
            return TRUE;
    return FALSE;
}

BOOL is_cat(char *b) {
    if((b[0]=='c')&&(b[1]=='a')&&(b[2]=='t'))
        if(b[3]==' '||b[3]=='\0')
            return TRUE;
    return FALSE;
}

void wllp_rendcache(void) {
    int screen_width = vbe_get_width();
    int screen_height = vbe_get_height();
    
    if (g_wallpaper_cache_valid && g_wallpaper_cache) {
        uint32* dst = g_back_buffer;
        uint32* src = g_wallpaper_cache;
        
        int pixels = screen_width * screen_height;
        memcpy(dst, src, pixels * sizeof(uint32));
        return;
    }
    
    if (!g_wllp_data) {
        rect_grad(0, 0, screen_width, screen_height, RGB(222, 200, 219), RGB(227, 161, 218));
        return;
    }
    
    // this should not happen
    rect_grad(0, 0, screen_width, screen_height, RGB(222, 200, 219), RGB(227, 161, 218));
}

void wllp_rendcache_region(int x, int y, int width, int height) {
    int screen_width = vbe_get_width();
    int screen_height = vbe_get_height();
    int left = x < 0 ? 0 : x;
    int top = y < 0 ? 0 : y;
    int right = x + width;
    int bottom = y + height;
    if (right > screen_width) right = screen_width;
    if (bottom > screen_height) bottom = screen_height;
    if (left >= right || top >= bottom) return;

    if (g_wallpaper_cache_valid && g_wallpaper_cache &&
        g_wallpaper_cache_width == screen_width &&
        g_wallpaper_cache_height == screen_height) {
        for (int row = top; row < bottom; row++) {
            memcpy(g_back_buffer + row * screen_width + left,
                   g_wallpaper_cache + row * screen_width + left,
                   (right - left) * sizeof(uint32));
        }
        return;
    }

    set_clip(left, top, right - left, bottom - top);
    rect_grad(0, 0, screen_width, screen_height, RGB(222, 200, 219), RGB(227, 161, 218));
    reset_clip();
}

void wllp_asmcache(void) {
    int screen_width = vbe_get_width();
    int screen_height = vbe_get_height();
    
    if (g_wallpaper_cache) {
        kfree(g_wallpaper_cache);
        g_wallpaper_cache = NULL;
    }
    
    g_wallpaper_cache_valid = FALSE;
    
    int cache_size = screen_width * screen_height * sizeof(uint32);
    g_wallpaper_cache = (uint32*)kmalloc(cache_size);
    
    if (!g_wallpaper_cache) {
        kprint("ERROR: Failed to allocate wallpaper cache!\n");
        return;
    }
    
    g_wallpaper_cache_width = screen_width;
    g_wallpaper_cache_height = screen_height;
    
    if (g_wllp_data || g_wallpaper_bitmap) {
        BOOL bottom_up = !g_wallpaper_bitmap && g_wllp_height > 0;
        int source_height = bottom_up ? g_wllp_height : -g_wllp_height;
        if (g_wallpaper_bitmap) source_height = g_wallpaper_bitmap->height;
        int dst_w;
        int dst_h;
        if ((uint64)screen_width * source_height >= (uint64)screen_height * g_wllp_width) {
            dst_w = screen_width;
            dst_h = (int)(((uint64)screen_width * source_height + g_wllp_width - 1) / g_wllp_width);
        } else {
            dst_h = screen_height;
            dst_w = (int)(((uint64)screen_height * g_wllp_width + source_height - 1) / source_height);
        }
        int offset_x = (screen_width - dst_w) / 2;
        int offset_y = ((screen_height - dst_h) / 2) - 6;
        int min_offset_y = screen_height - dst_h;
        if (offset_y < min_offset_y) offset_y = min_offset_y;
        const int bottom_shrink = 10;
        dst_h = dst_h > bottom_shrink ? dst_h - bottom_shrink : 1;
        int wallpaper_bottom = offset_y + dst_h;
        if (wallpaper_bottom > screen_height) wallpaper_bottom = screen_height;
        
        for (int screen_y = 0; screen_y < wallpaper_bottom; screen_y++) {
            int dy = screen_y - offset_y;
            int sy = (int)(((int64)dy * source_height) / dst_h);
            if (sy < 0) sy = 0;
            if (sy >= source_height) sy = source_height - 1;
            
            int row_index = bottom_up ? (source_height - 1 - sy) : sy;
            char* src_row = g_wallpaper_bitmap ? NULL : g_wllp_data + row_index * g_wallpaper_row_padded;
            
            uint32* cache_row = g_wallpaper_cache + screen_y * screen_width;
            
            for (int screen_x = 0; screen_x < screen_width; screen_x++) {
                int dx = screen_x - offset_x;
                int sx = (int)(((int64)dx * g_wllp_width) / dst_w);
                if (sx < 0) sx = 0;
                if (sx >= g_wllp_width) sx = g_wllp_width - 1;
                
                if (g_wallpaper_bitmap) {
                    uint32 color = g_wallpaper_bitmap->data[sy * g_wllp_width + sx];
                    cache_row[screen_x] = RGB((color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF);
                } else {
                    uint8 b = src_row[sx * 3 + 0];
                    uint8 g = src_row[sx * 3 + 1];
                    uint8 r = src_row[sx * 3 + 2];
                    cache_row[screen_x] = RGB(r, g, b);
                }
            }
        }
        uint32 color1 = RGB(222, 200, 219);
        uint32 color2 = RGB(227, 161, 218);
        uint8 r1 = (color1 >> 16) & 0xFF;
        uint8 g1 = (color1 >> 8) & 0xFF;
        uint8 b1 = color1 & 0xFF;
        uint8 r2 = (color2 >> 16) & 0xFF;
        uint8 g2 = (color2 >> 8) & 0xFF;
        uint8 b2 = color2 & 0xFF;

        for (int y = wallpaper_bottom; y < screen_height; y++) {
            int blend = (y * 255) / screen_height;
            uint8 r = r1 + ((r2 - r1) * blend) / 255;
            uint8 g = g1 + ((g2 - g1) * blend) / 255;
            uint8 b = b1 + ((b2 - b1) * blend) / 255;
            uint32* row = g_wallpaper_cache + y * screen_width;
            for (int x = 0; x < screen_width; x++) {
                row[x] = RGB(r, g, b);
            }
        }
    } else {
        uint32 color1 = RGB(222, 200, 219);
        uint32 color2 = RGB(227, 161, 218);
        
        uint8 r1 = (color1 >> 16) & 0xFF;
        uint8 g1 = (color1 >> 8) & 0xFF;
        uint8 b1 = color1 & 0xFF;
        
        uint8 r2 = (color2 >> 16) & 0xFF;
        uint8 g2 = (color2 >> 8) & 0xFF;
        uint8 b2 = color2 & 0xFF;
        
        for (int y = 0; y < screen_height; y++) {
            int blend = (y * 255) / screen_height;
            
            uint8 r = r1 + ((r2 - r1) * blend) / 255;
            uint8 g = g1 + ((g2 - g1) * blend) / 255;
            uint8 b = b1 + ((b2 - b1) * blend) / 255;
            
            uint32 color = RGB(r, g, b);
            uint32* row = g_wallpaper_cache + y * screen_width;
            
            for (int x = 0; x < screen_width; x++) {
                row[x] = color;
            }
        }
    }
    
    g_wallpaper_cache_valid = TRUE;
    kprint("built wallpaper cache: %dx%d\n", screen_width, screen_height);
}

typedef struct __attribute__((packed)) {
    char sig[8];
    uint8 checksum;
    char oem_id[6];
    uint8 revision;
    uint32 rsdt_addr;
} ACPI_RSDP;

typedef struct __attribute__((packed)) {
    char sig[4];
    uint32 length;
    uint8 rev;
    uint8 checksum;
    char oem_id[6];
    char oem_table_id[8];
    uint32 oem_rev;
    uint32 creator_id;
    uint32 creator_rev;
} ACPI_SDT_HEADER;

void acpi_init(void) {
    ACPI_RSDP* rsdp = NULL;
    for (uint32 addr = 0xE0000; addr < 0x100000; addr += 16) {
        if (!strncmp((char*)addr, "RSD PTR ", 8)) { rsdp = (ACPI_RSDP*)addr; break; }
    }
    if (!rsdp) return; // pm1A stay 0 for reset

    ACPI_SDT_HEADER* rsdt = (ACPI_SDT_HEADER*)rsdp->rsdt_addr;
    uint32* entries = (uint32*)((uint8*)rsdt + sizeof(ACPI_SDT_HEADER));
    int count = (rsdt->length - sizeof(ACPI_SDT_HEADER)) / 4;

    for (int i = 0; i < count; i++) {
        ACPI_SDT_HEADER* table = (ACPI_SDT_HEADER*)entries[i];
        if (!strncmp(table->sig, "FACP", 4)) {
            PM1A_CNT_BLK = *(uint32*)((uint8*)table + 64);
            PM1B_CNT_BLK = *(uint32*)((uint8*)table + 68);
            break;
        }
    }
}

void kmain(unsigned long magic __attribute__((unused)), unsigned long addr) {
    g_video_mode = VIDEO_MODE_TEXT;
    console_init(COLOR_BRIGHT_MAGENTA, COLOR_BLUE);
    serial_init();
    MULTIBOOT_INFO *mboot_info;
    gdt_init();
    idt_init();
    //register_interrupt_handler(IRQ_BASE + IRQ0_TIMER, timer_handler);
    printf("Biboo is preparing...\n");
    printf("please wait warmly :D\n");

    printf("*cue the obligatory ASCII art*\n");
    printf("\n\n\n\n");
    printf(
        " /$$           /$$$$$$      /$$$$$$            /$$         /$$\n"
        "| $$          /$$__  $$    /$$__  $$           | $$        |__/\n"
        "| $$   /$$   | $$  \\ $$  | $$  \\__/  /$$$$$$  | $$  /$$   /$$\n"
        "| $$  /$$/   | $$  | $$   |  $$$$$$  /$$__  $$  | $$ /$$/  | $$\n"
        "| $$$$$$/    | $$  | $$   \\____  $$ | $$$$$$$$  | $$$$$$/  | $$\n"
        "| $$_  $$    | $$  | $$   /$$  \\ $$| $$_____ |  | $$_$$|   | $$\n"
        "| $$ \\  $$  |  $$$$$$$/  | $$$$$$/ | $$$$$$$| $ | $ \\$$|  | $$\n"
        "|__/  \\__/   \\______/    \\______/  \\_______/ | $_/ \\__/|__/\n"
    );
    printf("\n\n");
    
    mboot_info = (MULTIBOOT_INFO *)addr;
    vesa_set_boot_info(mboot_info);

    if ((mboot_info->flags & 0x4) && mboot_info->cmdline) {
        const char* cmdline = (const char*)(uintptr_t)mboot_info->cmdline;
        kprint("[BOOT] cmdline='%s'\n", cmdline);

        if (strstr(cmdline, "IMG_TOPDOWN")) {
            vbe_set_img_rows_b_up(FALSE);
        } else if (strstr(cmdline, "WHPX_IMG_BOTTOM")) {
            vbe_set_img_rows_b_up(TRUE);
        }
    } else {
        kprint("[BOOT] no cmdline\n");
    }
    
    if ((mboot_info->flags & 0x8) && mboot_info->modules_count > 0) {
        MULTIBOOT_MODULE *mods = (MULTIBOOT_MODULE *)mboot_info->modules_addr;
        g_ramdisk_base = (uint8 *)mods[0].mod_start;
        g_ramdisk_size = mods[0].mod_end - mods[0].mod_start;
        g_using_ramdisk = 1;
    }

    if (get_mm(&g_kmap, mboot_info) < 0) return;
    pmm_init(g_kmap.available.start_addr, g_kmap.available.size);
    pmm_init_region(g_kmap.available.start_addr, g_kmap.available.size);

    acpi_init();

    if (g_using_ramdisk) {
        uint32 base = (uint32)g_ramdisk_base;
        uint32 start = base & ~(PMM_BLOCK_SIZE - 1);
        uint32 end = (base + g_ramdisk_size + PMM_BLOCK_SIZE - 1) & ~(PMM_BLOCK_SIZE - 1);

        pmm_deinit_region(start, end - start);

        printf("[multiboot] 0x%x - 0x%x (%u bytes), reserved 0x%x - 0x%x from PMM\n",
            base, base + g_ramdisk_size, g_ramdisk_size, start, end);
        kprint("[multiboot] 0x%x - 0x%x (%u bytes), reserved 0x%x - 0x%x from PMM\n",
            base, base + g_ramdisk_size, g_ramdisk_size, start, end);
    }

    uint32 free_blocks = pmm_get_max_blocks() - pmm_get_used_blocks();
    uint32 heap_blocks = free_blocks / 2;

    void *start = NULL;
    while (heap_blocks > 0) {
        start = pmm_alloc_blocks(heap_blocks);
        if (start != NULL) break;
        heap_blocks /= 2;
    }
    
    if (start == NULL) {
        printf("!CRITICAL! Failed to allocate memory for heap!\n");
        printf("available: %d, free blocks: %d\n", g_kmap.available.size, free_blocks);
        kprint("!CRITICAL! Failed to allocate memory for heap!\n");
        kprint("available: %d, free blocks: %d\n", g_kmap.available.size, free_blocks);
        for(;;);
    }

    void *end = (void*)((uint32)start + (heap_blocks * PMM_BLOCK_SIZE));
    k_init(start, end);
    init_procsys();
    
    timer_init(67);
    sti();

    splash("preparing ur storage");

    ata_init();

    // check ATA/ATAPI (i beeped up the img loading, you can use it to check the found drives and their models)
    // char ide_summary[512];
    // ide_get_summary(ide_summary, sizeof(ide_summary));
    // splash(ide_summary);
    // while (kb_getchar_nb() == 0) { press any key }

    // point IDE to module e.g. GRUB cfg arg, fallback is ata_init
    if ((mboot_info->flags & 0x8) && mboot_info->modules_count > 0) {
        MULTIBOOT_MODULE *mods = (MULTIBOOT_MODULE *)mboot_info->modules_addr;
        g_ramdisk_base = (uint8 *)mods[0].mod_start;
        g_ramdisk_size = mods[0].mod_end - mods[0].mod_start;
        g_using_ramdisk = 1;
        kprint("[ATA] module found: 0x%x - 0x%x (%u bytes), using as ramdisk\n", mods[0].mod_start, mods[0].mod_end, g_ramdisk_size);
    }

    printf("\n\n\n\n\n\n\n\n\n");
    fat_init();
    config_init();
    int config_value;
    if (config_get_int("mouse_sens", &config_value) == 0 &&
        config_value >= 50 && config_value <= 150)
        g_mouse_sens = config_value;
    if (config_get_int("timezone", &config_value) == 0 &&
        config_value >= -12 && config_value <= 12)
        g_timezone_ofs = config_value;
    if (config_get_int("idle_secs", &config_value) == 0 &&
        config_value >= 0 && config_value <= 60)
        idle_secs = config_value;
    if (config_get_int("draw_perf_widget", &config_value) == 0 &&
        (config_value == 0 || config_value == 1))
        g_draw_perf_widget = config_value ? TRUE : FALSE;
    if (config_get_int("beebs_sink_win", &config_value) == 0 &&
        (config_value == 0 || config_value == 1))
        set_win_sink(config_value ? TRUE : FALSE);
    char* configured_wallpaper = config_get_str("wallpaper");
    if (configured_wallpaper && configured_wallpaper[0])
        set_wllp(configured_wallpaper);
    if (configured_wallpaper)
        kfree(configured_wallpaper);
    printf("Scanning storage left...\n");
    uint64 free_space = fat_get_free_space();
    printf("REMAINING SPACE: %llu bytes\n", free_space);
    printf("--------------|> %llu MB\n", free_space / (1024 * 1024));
    printf("available blocks: %d\n", free_blocks);

    //delay(1000);
    printf("ROCK IN\n");
    init_gui();

    splash("preparing desktop...");
    preload_thumbnails();

    pci_init();
    
    splash("testing network...");
    extern void tester();
    tester();
    ac97_play("/SYSTEM/startup.wav");
    keyboard_init();
    //mouse_set_abs(TRUE);
    mouse_init();

    net_send_arp_req(htonl((10 << 24) | (0 << 16) | (2 << 8) | 2));
    net_ping(htonl((10 << 24) | (0 << 16) | (2 << 8) | 2));
    keyboard_is_ready(TRUE); // input gate might not be the best fix moving forward but beep it
    pic8259_unmask(IRQ0_TIMER);

    for (;;) {
        if (g_video_mode == VIDEO_MODE_GRAPHICS) {
            m_update();
        }

        unsigned char c = (unsigned char)kb_getchar_nb();
        if (c != 0) {
            if (is_yeet_visible()) {
                yeet_handle_key(c);
                is_dirty(TRUE);
                goto service_loop;
            }
            //kprint("pressed %c (0x%x)\n", c, c);
            Window* active_window = get_active_win();
            if (active_window) {
                BOOL ctrl_pressed = kb_is_key_pressed(SCAN_CODE_KEY_LEFT_CTRL);
                BOOL alt_pressed = kb_is_key_pressed(SCAN_CODE_KEY_ALT);
                BOOL novella_shortcut = c == 19 || c == 15 || c == 2 || c == 18;
                Process* active_process = get_process(active_window->pid);
                BOOL grem_cancel_key = c == 3 && active_process && active_process->grem_job;
                if (alt_pressed || (ctrl_pressed && !novella_shortcut && !grem_cancel_key)) goto service_loop;

                //kprint("%s in focus\n", active_window->title);
                if (active_window->on_key_press) {
                    active_window->on_key_press(active_window, c);
                    is_dirty(TRUE);
                } else {
                    Process* p = get_process(active_window->pid);
                    // if (p) kprint(" Process name: %s\n", p->name);
                    if (p && p->name && strcmp(p->name, "pbsh") == 0) {
                        if (p->grem_job) {
                            if (c == 3) {
                                grem_cancel(p);
                                pbsh_buf_print(p->buf, &p->curr_buf_len, "grem: cancelled\n");
                                trim_pbsh_buf(p->buf, &p->curr_buf_len);
                                pbsh_buf_print(p->buf, &p->curr_buf_len, PROMPT_TEXT);
                                is_dirty(TRUE);
                            }
                            goto service_loop;
                        }
                        if (c == '`' || c == '|') {
                            pbsh_handle_scroll(active_window, c == '`' ? -5 : 5);
                            is_dirty(TRUE);
                            goto service_loop;
                        }
                        char* pbsh_buf = p->buf;
                        int* pbsh_len = &p->curr_buf_len;

                        if (c == '\b') {
                            char* last_prompt = NULL;
                            char* search = pbsh_buf;
                            while (1) {
                                char* found = strstr(search, PROMPT_TEXT);
                                if (!found) break;
                                last_prompt = found;
                                search = found + 1;
                            }
                            
                            int min_len = last_prompt ? (last_prompt - pbsh_buf) + strlen(PROMPT_TEXT) : 0;
                            
                            if (!last_prompt && *pbsh_len > 0) {
                                min_len = *pbsh_len; 
                            }

                            if (*pbsh_len > min_len && *pbsh_len > 0) {
                                (*pbsh_len)--;
                                pbsh_buf[*pbsh_len] = '\0';
                            }
                        } else if (c == '\n') {
                            char* last_prompt = NULL;
                            char* search = pbsh_buf;
                            while (1) {
                                char* found = strstr(search, PROMPT_TEXT);
                                if (!found) break;
                                last_prompt = found;
                                search = found + 1;
                            }
                            
                            int min_len = last_prompt ? (last_prompt - pbsh_buf) + strlen(PROMPT_TEXT) : 0;
                            char *command_start = pbsh_buf + min_len;
                            pbsh_buf_print(pbsh_buf, pbsh_len, "\n");
                            cmd(command_start, pbsh_buf, pbsh_len, p);

                        } else if (c >= 32 && c < 127) {
                            if (*pbsh_len < MAX_SHBUF_SIZE -1) {
                                pbsh_buf[*pbsh_len] = c;
                                (*pbsh_len)++;
                                pbsh_buf[*pbsh_len] = '\0';
                            }
                        }
                        p->is_scrolled = FALSE;
                        is_dirty(TRUE);
                    }
                }
            } else {
                kprint(" No active window.\n");
            }
        }

service_loop:
        // if (_kb_gp_test()) continue;
        if (_kb_reboot()) reboot();
        if (_kb_shutdown()) shutdown(PM1A_CNT_BLK, PM1B_CNT_BLK);

        if (g_video_mode == VIDEO_MODE_GRAPHICS) {
            redraw_all();
        }

        ac97_update_streams();
        BOOL network_pending = net_poll();
        check_redir();
        BOOL search_active = grem_update();
        if (!c && !network_pending && !search_active) kronii_idle_wait();
    }
}

void render_icons(void) {
    const int icon_width = 34;
    const int icon_height = 34;
    const int start_x = 2;
    const int start_y = 1;
    const int spacing = 4;

    int icon_count = desktop_icon_count();
    for (int i = 0; i < icon_count; i++) {
        int x = start_x + i * (icon_width + spacing);
        int y = start_y;
        const AppDef* app = loc_app_ic((size_t)i);
        if (app)
            icon(x, y, icon_width, icon_height, app->path, app->launch);
    }

    const int kaela_size = 50;
    icon_labeled((int)vbe_get_width() - kaela_size - 12, 50, kaela_size, kaela_size, "SYSTEM/kaela-ic.bmp", "GSH", launch_gsh);
}

BOOL desktop_icon_bounds(int index, int* x, int* y, int* width, int* height) {
    const int icon_width = 34;
    const int icon_height = 34;
    const int start_x = 2;
    const int start_y = 1;
    const int spacing = 4;

    if (index < 0 || index >= desktop_icon_count()) return FALSE;
    if (x) *x = start_x + index * (icon_width + spacing);
    if (y) *y = start_y;
    if (width) *width = icon_width;
    if (height) *height = icon_height;
    return TRUE;
}

static void release_wallpaper_data(void) {
    if (g_wallpaper_bmp_base_data) {
        kfree(g_wallpaper_bmp_base_data);
        g_wallpaper_bmp_base_data = NULL;
    }
    if (g_wallpaper_bitmap) {
        free_bmp(g_wallpaper_bitmap);
        g_wallpaper_bitmap = NULL;
    }
    g_wllp_data = NULL;
    g_wllp_width = 0;
    g_wllp_height = 0;
    g_wallpaper_row_padded = 0;
}

static BOOL load_wallpaper_data(char* path) {
    release_wallpaper_data();
    if (!path) return FALSE;

    const char* extension = strrchr(path, '.');
    if (extension &&
        (strcmp(extension, ".PNG") == 0 || strcmp(extension, ".png") == 0 ||
         strcmp(extension, ".WAH") == 0 || strcmp(extension, ".wah") == 0)) {
        g_wallpaper_bitmap = (strcmp(extension, ".PNG") == 0 || strcmp(extension, ".png") == 0)
            ? load_png(path) : load_wah(path);
        if (!g_wallpaper_bitmap || !g_wallpaper_bitmap->data ||
            g_wallpaper_bitmap->width <= 0 || g_wallpaper_bitmap->height <= 0) {
            if (g_wallpaper_bitmap) free_bmp(g_wallpaper_bitmap);
            g_wallpaper_bitmap = NULL;
            return FALSE;
        }
        g_wllp_width = g_wallpaper_bitmap->width;
        g_wllp_height = g_wallpaper_bitmap->height;
        return TRUE;
    }

    g_wallpaper_bmp_base_data = fat_read_file(path);
    if (!g_wallpaper_bmp_base_data) return FALSE;
    BMP_FILE_H *fh = (BMP_FILE_H *)g_wallpaper_bmp_base_data;
    BMP_INFO_H *ih = (BMP_INFO_H *)(g_wallpaper_bmp_base_data + sizeof(*fh));
    if (fh->type != 0x4D42 || ih->bpp != 24 || ih->width <= 0 || ih->height <= 0) {
        release_wallpaper_data();
        return FALSE;
    }
    g_wllp_width = ih->width;
    g_wllp_height = ih->height;
    g_wllp_data = g_wallpaper_bmp_base_data + fh->offset;
    g_wallpaper_row_padded = (g_wllp_width * 3 + 3) & ~3;
    return TRUE;
}

void set_wllp(const char* filename) {
    static char new_path[256];
    if (!filename) return;

    strcpy(new_path, "SYSTEM/wllp/");
    strcat(new_path, filename);
    g_wllp_path = new_path;
    if (load_wallpaper_data(new_path)) {
        wllp_asmcache();
        if (config_save_str("wallpaper", filename) != 0) {
            kprint("[preferences] failed to save wallpaper selection\n");
        }
    }
    is_bg_dirty(TRUE);
}

void sys_cleanup() {
    gui_cleanup();
    vesa_cleanup();

    release_wallpaper_data();
    
    if (g_wallpaper_cache) {
        kfree(g_wallpaper_cache);
        g_wallpaper_cache = NULL;
        g_wallpaper_cache_valid = FALSE;
    }

    kprint("CLEANUP DONE\n");
}

void init_gui() {
    if (init_graphics() < 0) {
        set_text_mode();
        return;
    }
    g_video_mode = VIDEO_MODE_GRAPHICS;
    
    splash("preparing desktop...");

    g_init();

    if (!g_wallpaper_bmp_base_data && !g_wallpaper_bitmap && g_wllp_path)
        load_wallpaper_data(g_wllp_path);

    wllp_asmcache();

    biboo67_init();
    render_icons();
    desktop();
    swapbuf();
}