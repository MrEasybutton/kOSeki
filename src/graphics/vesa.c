#include "vesa.h"
#include "bios32.h"
#include "console.h"
#include "ports.h"
#include "serial.h"
#include "isr.h"
#include "graphics.h"
#include "string.h"
#include "types.h"
#include "kheap.h"
#include "multiboot.h"

VBE2_INFOBLOCK g_vbe_infoblock;
VBE2_MODEINFOBLOCK g_vbe_modeinfoblock;

int g_selected_mode = -1;
uint32 g_width = 0, g_height = 0;
uint32 *g_vbe_buffer = NULL;
uint32 *g_back_buffer = NULL;
uint32 g_vbe_pitch = 0;
static const MULTIBOOT_INFO *g_boot_info;
static BOOL g_img_rows_b_up = FALSE;
#if defined(__x86_64__)
static BOOL g_buf_fail_logged = FALSE;
#endif
static int g_image_rows_override = -1;

void vesa_set_boot_info(const struct MULTIBOOT_INFO *boot_info) {
    g_boot_info = boot_info;
}

uint32 vbe_get_width() { return g_width; }
uint32 vbe_get_height() { return g_height; }
BOOL is_img_rows_b_up() { return g_img_rows_b_up; }
void vbe_set_img_rows_b_up(BOOL bottom_up) {
    g_image_rows_override = bottom_up ? TRUE : FALSE;
    g_img_rows_b_up = bottom_up;
    kprint("[VBE] image row override bottom_up=%d\n", bottom_up);
}

#if !defined(__x86_64__)
#define VBE_FAR_TO_LINEAR(fp) ((((fp) >> 16) << 4) + ((fp) & 0xFFFF))

static BOOL vbe_is_qemu(void) { // casewise check cause theres some kooky shit happening on hardware and hypervisors
    uint32 max_leaf;
    uint32 eax, ebx, ecx, edx;
    uint8 signature[13];

    asm volatile("cpuid"
                 : "=a"(max_leaf), "=b"(ebx), "=c"(ecx), "=d"(edx)
                 : "a"(0x40000000));
    if (max_leaf < 0x40000000) return FALSE;

    asm volatile("cpuid"
                 : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                 : "a"(0x40000000));
    memcpy(signature + 0, &ebx, sizeof(ebx));
    memcpy(signature + 4, &ecx, sizeof(ecx));
    memcpy(signature + 8, &edx, sizeof(edx));
    signature[12] = '\0';

    BOOL bottom_up = memcmp(signature, "TCGTCGTCGTCG", 12) == 0 ||
                     memcmp(signature, "KVMKVMKVM", 9) == 0 ||
                     memcmp(signature, "Microsoft Hv", 12) == 0 ||
                     memcmp(signature, "kOSeki-WHPX", 11) == 0;
    kprint("[VBE] hypervisor='%s' bottom_up=%d\n", signature, bottom_up);
    return bottom_up;
}

int rq_info() {
    printf("1");
    REGISTERS16 in = {0}, out = {0};
    in.ax = 0x4F00;
    printf("2");
    in.di = BIOS_CONVENTIONAL_MEMORY;
    
    //request 2.0+ spec info
    memcpy((void *)BIOS_CONVENTIONAL_MEMORY, "VBE2", 4);
    
    int86(0x10, &in, &out);
    printf("3");
    memcpy(&g_vbe_infoblock, (void *)BIOS_CONVENTIONAL_MEMORY, sizeof(VBE2_INFOBLOCK));
    return (out.ax == 0x4F);
}

void vbe_rq_info(uint16 mode, VBE2_MODEINFOBLOCK *mode_info) {
    REGISTERS16 in = {0}, out = {0};
    in.ax = 0x4F01;
    in.cx = mode;
    in.di = BIOS_CONVENTIONAL_MEMORY + 1024;
    int86(0x10, &in, &out);
    memcpy(mode_info, (void *)BIOS_CONVENTIONAL_MEMORY + 1024, sizeof(VBE2_MODEINFOBLOCK));
}

void vbe_setmode(uint32 mode) {
    REGISTERS16 in = {0}, out = {0};
    in.ax = 0x4F02;
    in.bx = mode;
    int86(0x10, &in, &out);
}

uint32 vbe_srcmodes(uint32 width, uint32 height, uint32 bpp) {
    if (g_vbe_infoblock.VideoModePtr == 0) return -1;
    
    uint32 mode_list_ptr = VBE_FAR_TO_LINEAR(g_vbe_infoblock.VideoModePtr);
    if (mode_list_ptr == 0) return -1;

    // copy modelist to heap
    uint16 *orig_mode_list = (uint16 *)mode_list_ptr;
    int mode_count = 0;
    while (orig_mode_list[mode_count] != 0xffff && mode_count < 1024) {
        mode_count++;
    }

    uint16 *safe_mode_list = (uint16 *)kmalloc((mode_count + 1) * sizeof(uint16));
    if (!safe_mode_list) {
        kprint("[VBE] failed to allocate memory for safe list\n");
        return -1;
    }

    memcpy(safe_mode_list, orig_mode_list, mode_count * sizeof(uint16));
    safe_mode_list[mode_count] = 0xffff; // terminate list

    uint16 *current_mode = safe_mode_list;
    uint32 found_mode = -1;

    while (*current_mode != 0xffff) {
        uint16 mode = *current_mode++;
        vbe_rq_info(mode, &g_vbe_modeinfoblock);
        if (g_vbe_modeinfoblock.XResolution == width && 
            g_vbe_modeinfoblock.YResolution == height && 
            g_vbe_modeinfoblock.BitsPerPixel == bpp) {
            found_mode = mode;
            break;
        }
    }

    kfree(safe_mode_list);
    return found_mode;
}
#endif

uint32 blend_pixel(uint32 fg_color, uint32 bg_color) {
    uint8 fg_alpha = (fg_color >> 24) & 0xFF;
    uint8 fg_red = (fg_color >> 16) & 0xFF;
    uint8 fg_green = (fg_color >> 8) & 0xFF;
    uint8 fg_blue = fg_color & 0xFF;

    uint8 bg_red = (bg_color >> 16) & 0xFF;
    uint8 bg_green = (bg_color >> 8) & 0xFF;
    uint8 bg_blue = bg_color & 0xFF;

    uint8 out_red = (fg_red * fg_alpha + bg_red * (255 - fg_alpha)) / 255;
    uint8 out_green = (fg_green * fg_alpha + bg_green * (255 - fg_alpha)) / 255;
    uint8 out_blue = (fg_blue * fg_alpha + bg_blue * (255 - fg_alpha)) / 255;

    return RGBA(out_red, out_green, out_blue, 255);
}

// (internal only)
#define FF_PUTPIXEL(x, y, color) g_back_buffer[(y) * g_width + (x)] = (color)
#define FF_GETPIXEL(x, y) g_back_buffer[(y) * g_width + (x)]

void pixel(int x, int y, int color) {
    if ((unsigned)x >= g_width || (unsigned)y >= g_height ||
        !clipper_contains(x, y)) return;

    uint8 alpha = (color >> 24) & 0xFF;
    uint32 i = y * g_width + x;

    if (alpha == 255) {
        g_back_buffer[i] = color;
    } else if (alpha > 0) {
        uint32 bg_color = g_back_buffer[i];
        g_back_buffer[i] = blend_pixel(color, bg_color);
    }
}

uint32 getpixel(int x, int y) {
    if ((unsigned)x >= g_width || (unsigned)y >= g_height) return 0;
    return g_back_buffer[y * g_width + x];
}

void swapbuf(void) {
    for (uint32 row = 0; row < g_height; row++) {
        memcpy((uint8 *)g_vbe_buffer + row * g_vbe_pitch,
                        g_back_buffer + row * g_width,
                        g_width * sizeof(uint32));
    }
}

void swapbuf_region(int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > (int)g_width) w = g_width - x;
    if (y + h > (int)g_height) h = g_height - y;
    if (w <= 0 || h <= 0) return;

    for (int row = 0; row < h; row++) {
        uint32* src = &g_back_buffer[(y + row) * g_width + x];
        uint32* dst = (uint32 *)((uint8 *)g_vbe_buffer + (y + row) * g_vbe_pitch) + x;
        memcpy(dst, src, w * sizeof(uint32));
    }
}

void vesa_cleanup() {
    if (g_back_buffer) {
        kfree(g_back_buffer);
        g_back_buffer = NULL;
    }

    g_width = 0;
    g_height = 0;
    g_vbe_buffer = NULL;
    g_vbe_pitch = 0;
    g_selected_mode = -1;
}

int vesa_init(uint32 width, uint32 height, uint32 bpp) {
    vesa_cleanup();

#if defined(__x86_64__)
    if (!g_boot_info) {
        if (!g_buf_fail_logged) {
            kprint("[FB] Multiboot information is unavailable\n");
            g_buf_fail_logged = TRUE;
        }
        return -1;
    }
    uint64 framebuffer_size =
        (uint64)g_boot_info->framebuffer_pitch * g_boot_info->framebuffer_height;
    if (!(g_boot_info->flags & (1u << 12)) ||
        g_boot_info->framebuffer_type != 1 ||
        g_boot_info->framebuffer_bpp != bpp ||
        g_boot_info->framebuffer_width < width ||
        g_boot_info->framebuffer_height < height ||
        g_boot_info->framebuffer_pitch < width * sizeof(uint32) ||
        g_boot_info->framebuffer_addr > 0x100000000ULL ||
        framebuffer_size > 0x100000000ULL - g_boot_info->framebuffer_addr) {
        if (!g_buf_fail_logged) {
            kprint("[FB] unsupported GRUB framebuffer: flags=0x%x type=%d bpp=%d size=%dx%d pitch=%d addr=%llx\n",
                   g_boot_info->flags, (int)g_boot_info->framebuffer_type,
                   (int)g_boot_info->framebuffer_bpp, (int)g_boot_info->framebuffer_width,
                   (int)g_boot_info->framebuffer_height, (int)g_boot_info->framebuffer_pitch,
                   g_boot_info->framebuffer_addr);
            g_buf_fail_logged = TRUE;
        }
        return -1;
    }

    g_width = g_boot_info->framebuffer_width;
    g_height = g_boot_info->framebuffer_height;
    g_vbe_pitch = g_boot_info->framebuffer_pitch;
    g_vbe_buffer = (uint32 *)(uintptr_t)g_boot_info->framebuffer_addr;
    g_back_buffer = (uint32 *)kmalloc(g_width * g_height * sizeof(uint32));
    if (!g_back_buffer) {
        if (!g_buf_fail_logged) {
            kprint("[FB] could not allocate back buffer for %ux%u\n", g_width, g_height);
            g_buf_fail_logged = TRUE;
        }
        g_width = 0;
        g_height = 0;
        g_vbe_buffer = NULL;
        g_vbe_pitch = 0;
        return -1;
    }
    memset(g_back_buffer, 0, g_width * g_height * sizeof(uint32));
    g_img_rows_b_up = FALSE;
    kprint("[FB] using GRUB framebuffer %dx%d pitch=%d bpp=%d RGB=%d/%d/%d\n",
           (int)g_width, (int)g_height, (int)g_vbe_pitch, (int)g_boot_info->framebuffer_bpp,
           (int)g_boot_info->framebuffer_red_field_position,
           (int)g_boot_info->framebuffer_green_field_position,
           (int)g_boot_info->framebuffer_blue_field_position);
    return 0;
#else
    bios32_init();
    printf("initializing vesa vbe 2.0\n");
    if (!rq_info()) {
        printf("No VBE2 was detected\n");
        return -1;
    }
    g_img_rows_b_up = g_image_rows_override >= 0 ? (BOOL)g_image_rows_override : vbe_is_qemu();
    printf("\ngot info!");

    g_selected_mode = vbe_srcmodes(width, height, bpp);
    if (g_selected_mode == -1 && width == SCREEN_WIDTH && height == SCREEN_HEIGHT) {
        kprint("[VBE] preferred mode unavailable; trying 1024x768\n");
        g_selected_mode = vbe_srcmodes(1024, 768, bpp);
    }
    kprint("\nsearching for mode %dx%d@%dbpp\n", width, height, bpp);
    printf("\nfound: %d\n", g_selected_mode);
    if (g_selected_mode == -1) {
        printf("failed to find mode for %d-%d\n", width, height);
        kprint("failed to find mode\n");
        return -1;
    }
    kprint("selected mode: 0x%x\n", g_selected_mode);
    printf("\nselected mode: %d \n", g_selected_mode);

    g_width = g_vbe_modeinfoblock.XResolution;
    g_height = g_vbe_modeinfoblock.YResolution;
    g_vbe_buffer = (uint32 *)g_vbe_modeinfoblock.PhysBasePtr;
    g_vbe_pitch = g_vbe_modeinfoblock.BytesPerScanLine;

    g_back_buffer = (uint32 *)kmalloc(g_width * g_height * sizeof(uint32));
    if (!g_back_buffer) {
        printf("failed to allocate back buffer!\n");
        return -1;
    }
    memset(g_back_buffer, 0, g_width * g_height * sizeof(uint32));

    vbe_setmode(g_selected_mode);

    return 0;
#endif
}