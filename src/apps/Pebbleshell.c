#include "apps/Pebbleshell.h"
#include "procsys.h"
#include "gui.h"
#include "string.h"
#include "graphics.h"
#include "kheap.h"
#include "vesa.h"
#include "fonts.h"
#include "serial.h"

#define WIN_BORDER 2
#define TITLEBAR_H 20
#define PROMPT_TEXT "$BIBOO > "
#define FONT FONT_KALNIA

typedef struct {
    int y_ofs;
    int max_y_ofs;
    int content_height;
    int view_height;
    
    BOOL is_dragging;
    int drag_start_y;
    int drag_start_y_ofs;
    BOOL is_hovered;

    int bar_x, bar_y, bar_w, bar_h;
    int thumb_x, thumb_y, thumb_width, thumb_height;
} ScrollView;

static int hex_char_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return 0;
}

static uint32 hex6_to_rgb(const char* hex) {
    int r = (hex_char_val(hex[0]) << 4) | hex_char_val(hex[1]);
    int g = (hex_char_val(hex[2]) << 4) | hex_char_val(hex[3]);
    int b = (hex_char_val(hex[4]) << 4) | hex_char_val(hex[5]);
    return RGB(r, g, b);
}

static BOOL advance_col_tag(const char** ptr) {
    if (strncmp(*ptr, "<C:", 3) == 0) {
        const char* p = *ptr + 3;
        while (*p && *p != '>') p++;
        if (*p == '>') p++;
        *ptr = p;
        return TRUE;
    }
    if (strncmp(*ptr, "</C>", 4) == 0) {
        *ptr += 4;
        return TRUE;
    }
    return FALSE;
}

static int chars_per_line(Window* win, int font_w) {
    int n = (win->width - (2 * WIN_BORDER) - 12) / font_w;
    return (n > 0) ? n : 1;
}

int get_line_count(const char* buffer, int max_line_chars) {
    if (!buffer || max_line_chars <= 0) return 0;
    
    int line_count = 0;
    const char* ptr = buffer;
    
    while (*ptr != '\0') {
        int chars_in_line = 0;
        
        while (*ptr != '\0' && *ptr != '\n' && chars_in_line < max_line_chars) {
            if (advance_col_tag(&ptr)) continue;
            ptr++;
            chars_in_line++;
        }
        line_count++;
        
        if (*ptr == '\n') ptr++;
        // if (chars_in_line >= max_line_chars && *ptr != '\0' && *ptr != '\n') {  }
    }
    
    return line_count;
}

void render_pbsh(Window* win) {
    if (!win) return;

    Process* p = get_process(win->pid);
    if (!p) return;

    ScrollView* sv = (ScrollView*)p->data;
    if (!sv) return;

    int content_x = win->x + WIN_BORDER;
    int content_y = win->y + TITLEBAR_H + WIN_BORDER;
    int content_width = win->width - (2 * WIN_BORDER);
    int content_height = win->height - TITLEBAR_H - (2 * WIN_BORDER);

    rect_grad(content_x, content_y, content_width, content_height, RGB(0, 0, 0), RGB(0, 0, 0));

    const FontInfo* font_info = get_font_info(FONT);
    if (!font_info) return;

    int font_width = font_info->width;
    int font_height = font_info->height;

    if (font_width <= 0 || font_height <= 0) return;

    int max_line_chars = chars_per_line(win, font_width);
    if (max_line_chars <= 0) max_line_chars = 1;
    int max_vis_lines = (content_height - 10) / font_height;
    if (max_vis_lines <= 0) max_vis_lines = 1;

    const char* TERM_PROMPT = "$BIBOO > ";
    int prompt_len = 9;
    
    int total_lines = get_line_count(p->buf, max_line_chars);
    
    sv->view_height = max_vis_lines * font_height;
    sv->content_height = total_lines * font_height;
    sv->max_y_ofs = (sv->content_height > sv->view_height) ? (sv->content_height - sv->view_height) : 0;
    
    int max_scroll_ofs = total_lines - max_vis_lines;
    if (max_scroll_ofs < 0) max_scroll_ofs = 0;
    
    sv->y_ofs = p->scroll_ofs * font_height;
    if (sv->y_ofs > sv->max_y_ofs) {
        sv->y_ofs = sv->max_y_ofs;
        p->scroll_ofs = sv->y_ofs / font_height;
    }
    
    if (p->scroll_ofs > max_scroll_ofs) {
        p->scroll_ofs = max_scroll_ofs;
    }
    if (p->scroll_ofs < 0) {
        p->scroll_ofs = 0;
    }

    if (!p->is_scrolled || p->scroll_ofs >= max_scroll_ofs) {
        p->scroll_ofs = max_scroll_ofs;
        sv->y_ofs = p->scroll_ofs * font_height;
    }
    
    char* render_ptr = p->buf;
    int current_line = 0;
    int draw_y = content_y + 5;

    while (*render_ptr != '\0' && current_line < p->scroll_ofs) {
        int chars_in_line = 0;
        
        while (*render_ptr != '\0' && *render_ptr != '\n' && chars_in_line < max_line_chars) {
            if (advance_col_tag((const char**)&render_ptr)) continue;
            render_ptr++;
            chars_in_line++;
        }
        
        if (*render_ptr == '\n') {
            render_ptr++;
        }
        
        current_line++;
    }

    int lines_rendered = 0;
    uint32 default_color = RGB(255, 255, 255);
    uint32 cur_color = default_color;
    while (*render_ptr != '\0' && 
           lines_rendered < max_vis_lines && 
           (draw_y + font_height) <= (content_y + content_height - 5)) {
        
        int draw_x = content_x + 5;
        cur_color = default_color;

        //ignore them tags
        const char* temp_ptr = render_ptr;
        while (*temp_ptr) {
            if (strncmp(temp_ptr, "</C>", 4) == 0) { temp_ptr += 4; continue; }
            if (strncmp(temp_ptr, "<C:", 3) == 0) {
                const char* p = temp_ptr + 3;
                while (*p && *p != '>') p++;
                if (*p == '>') { temp_ptr = p + 1; continue; }
                break;
            }
            break;
        }

        BOOL at_prompt = TRUE;
        for (int i = 0; i < prompt_len; i++) {
            if (temp_ptr[i] != TERM_PROMPT[i]) {
                at_prompt = FALSE;
                break;
            }
        }

        if (at_prompt) {
            for (int i = 0; i < prompt_len; i++) {
                char ch[2] = {TERM_PROMPT[i], '\0'};
                text(ch, draw_x, draw_y, RGB(235, 175, 255), FONT, TRUE);
                draw_x += font_width;
            }
            // advance tags n prompt
            render_ptr = (char*)(temp_ptr + prompt_len);
            cur_color = default_color;
        }

        int chars_drawn = at_prompt ? prompt_len : 0;
        char line_buf[256];
        int lbuf_len = 0;
        while (*render_ptr != '\0' && *render_ptr != '\n' && chars_drawn < max_line_chars && lbuf_len < 255) {
            if (strncmp(render_ptr, "<C:", 3) == 0) {
                int tag_len = 3;
                const char* tag_ptr = render_ptr + 3;
                while (*tag_ptr && *tag_ptr != '>' && tag_len < 255) {
                    tag_len++;
                    tag_ptr++;
                }
                if (*tag_ptr == '>') {
                    tag_len++;
                }
                if (lbuf_len + tag_len >= 255) break;
                memcpy(&line_buf[lbuf_len], render_ptr, tag_len);
                lbuf_len += tag_len;
                render_ptr += tag_len;
                continue;
            }
            if (strncmp(render_ptr, "</C>", 4) == 0) {
                if (lbuf_len + 4 >= 255) break;
                memcpy(&line_buf[lbuf_len], render_ptr, 4);
                lbuf_len += 4;
                render_ptr += 4;
                continue;
            }
            line_buf[lbuf_len++] = *render_ptr++;
            chars_drawn++;
        }
        line_buf[lbuf_len] = '\0';
        if (lbuf_len > 0) {
            int idx = 0;
            int seg_start = 0;

            while (idx < lbuf_len) {
                if (idx <= lbuf_len - 4 && strncmp(&line_buf[idx], "</C>", 4) == 0) {
                    int seg_len = idx - seg_start;
                    if (seg_len > 0) {
                        char seg[256];
                        if (seg_len > 255) seg_len = 255;
                        memcpy(seg, &line_buf[seg_start], seg_len);
                        seg[seg_len] = '\0';
                        text_clip(seg, draw_x, draw_y, cur_color, FONT);
                        draw_x += seg_len * font_width;
                    }
                    cur_color = default_color;
                    idx += 4;
                    seg_start = idx;
                    continue;
                }

                if (idx <= lbuf_len - 4 && strncmp(&line_buf[idx], "<C:", 3) == 0) {
                    int seg_len = idx - seg_start;
                    if (seg_len > 0) {
                        char seg[256];
                        if (seg_len > 255) seg_len = 255;
                        memcpy(seg, &line_buf[seg_start], seg_len);
                        seg[seg_len] = '\0';
                        text_clip(seg, draw_x, draw_y, cur_color, FONT);
                        draw_x += seg_len * font_width;
                    }

                    int j = idx + 3;
                    char hex[7];
                    int h = 0;
                    while (j < lbuf_len && h < 6 && line_buf[j] != '>') {
                        hex[h++] = line_buf[j++];
                    }
                    hex[h] = '\0';
                    if (h == 6 && j < lbuf_len && line_buf[j] == '>') {
                        cur_color = hex6_to_rgb(hex);
                        idx = j + 1;
                        seg_start = idx;
                        continue;
                    } else { idx++; continue; }
                }

                idx++;
            }

            if (seg_start < lbuf_len) {
                int seg_len = lbuf_len - seg_start;
                char seg[256];
                
                if (seg_len > 255) seg_len = 255;
                memcpy(seg, &line_buf[seg_start], seg_len);
                seg[seg_len] = '\0';
                text_clip(seg, draw_x, draw_y, cur_color, FONT);
                draw_x += seg_len * font_width;
            }
        }
        
        draw_y += font_height;
        lines_rendered++;
        
        if (*render_ptr == '\n') {
            render_ptr++;
        }
    }
    
    if (total_lines > max_vis_lines) {
        sv->bar_x = content_width - 12;
        sv->bar_y = 0;
        sv->bar_w = 12;
        sv->bar_h = content_height;

        if (sv->content_height > 0) {
            sv->thumb_height = (sv->bar_h * sv->view_height) / sv->content_height;
            if (sv->thumb_height < 20) sv->thumb_height = 20;
            if (sv->thumb_height > sv->bar_h) sv->thumb_height = sv->bar_h;
        } else {
            sv->thumb_height = sv->bar_h;
        }
        
        if (sv->max_y_ofs > 0) {
            sv->thumb_y = sv->bar_y + (sv->y_ofs * (sv->bar_h - sv->thumb_height)) / sv->max_y_ofs;
        } else {
            sv->thumb_y = sv->bar_y;
        }
        sv->thumb_x = sv->bar_x;
        sv->thumb_width = sv->bar_w;

        rect_grad(content_x + sv->bar_x, content_y + sv->bar_y, sv->bar_w, sv->bar_h, RGB(40, 40, 40), RGB(40, 40, 40));
        
        uint32 thumb_col = sv->is_hovered ? RGB(200, 200, 200) : RGB(180, 180, 180);
        rect_grad(content_x + sv->bar_x + 2, content_y + sv->thumb_y + 2, sv->bar_w - 4, sv->thumb_height - 4, thumb_col, RGB(120, 120, 120));
    }
}

void pbsh_handle_scroll(Window* win, int scroll_delta) {
    kprint("pbsh_handle_scroll: Called with scroll_delta = %d\n", scroll_delta);
    if (!win) return;
    
    Process* p = get_process(win->pid);
    if (!p) return;
    
    const FontInfo* font_info = get_font_info(FONT);
    if (!font_info || font_info->width <= 0 || font_info->height <= 0) return;
    
    int content_height = win->height - TITLEBAR_H - (2 * WIN_BORDER);
    int max_line_chars = chars_per_line(win, font_info->width);
    if (max_line_chars <= 0) max_line_chars = 1;
    int max_vis_lines = (content_height - 10) / font_info->height;
    if (max_vis_lines <= 0) max_vis_lines = 1;

    int total_lines = get_line_count(p->buf, max_line_chars);
    
    p->scroll_ofs += scroll_delta;

    int max_scroll_ofs = total_lines - max_vis_lines;
    if (max_scroll_ofs < 0) max_scroll_ofs = 0;

    if (p->scroll_ofs > max_scroll_ofs) {
        p->scroll_ofs = max_scroll_ofs;
    }
    if (p->scroll_ofs < 0) {
        p->scroll_ofs = 0;
    }

    if (p->scroll_ofs < max_scroll_ofs) {
        p->is_scrolled = TRUE;
    } else p->is_scrolled = FALSE;
}

void pbsh_m_down(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    ScrollView* sv = (ScrollView*)p->data;

    if (x >= sv->thumb_x && x < sv->thumb_x + sv->thumb_width &&
        y >= sv->thumb_y && y < sv->thumb_y + sv->thumb_height) {
        
        sv->is_dragging = TRUE;
        sv->drag_start_y = y;
        sv->drag_start_y_ofs = p->scroll_ofs;
    }
}

void pbsh_m_up(Window* win, int x __attribute__((unused)), int y __attribute__((unused))) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    ScrollView* sv = (ScrollView*)p->data;
    sv->is_dragging = FALSE;
}

void pbsh_m_move(Window* win, int x, int y) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    ScrollView* sv = (ScrollView*)p->data;

    BOOL was_hovered = sv->is_hovered;
    sv->is_hovered = (x >= sv->thumb_x && x < sv->thumb_x + sv->thumb_width &&
                      y >= sv->thumb_y && y < sv->thumb_y + sv->thumb_height);
    
    if (was_hovered != sv->is_hovered) {
        is_dirty(TRUE);
    }

    if (sv->is_dragging) {
        int content_height = win->height - TITLEBAR_H - (2 * WIN_BORDER);
        const FontInfo* font_info = get_font_info(FONT);
        if (!font_info || font_info->width <= 0 || font_info->height <= 0) return;

        int max_line_chars = chars_per_line(win, font_info->width);
        if (max_line_chars <= 0) max_line_chars = 1;
        int max_vis_lines = (content_height - 10) / font_info->height;
        if (max_vis_lines <= 0) max_vis_lines = 1;
        int total_lines = get_line_count(p->buf, max_line_chars);
        
        int dy = y - sv->drag_start_y;
        int thumb_travel = sv->bar_h - sv->thumb_height;
        int max_scroll_ofs = total_lines - max_vis_lines;
        if (max_scroll_ofs < 0) max_scroll_ofs = 0;
        
        int ofs_delta = (thumb_travel > 0) ? (dy * max_scroll_ofs) / thumb_travel : 0;
        int new_scroll_ofs = sv->drag_start_y_ofs + ofs_delta;
        if (new_scroll_ofs < 0) new_scroll_ofs = 0;
        if (new_scroll_ofs > max_scroll_ofs) new_scroll_ofs = max_scroll_ofs;
        
        p->scroll_ofs = new_scroll_ofs;
        sv->y_ofs = p->scroll_ofs * font_info->height;
        
        p->is_scrolled = TRUE;
        
        is_dirty(TRUE);
    }
}

void pbsh_cleanup(Window* win) {
    if (!win) return;
    Process* p = get_process(win->pid);
    if (p && p->data) {
        kfree(p->data);
        p->data = NULL;
    }
}

void launch_pbsh() {
    Process* p = create_process("pbsh");
    if (!p) return;

    ScrollView* sv = (ScrollView*)kmalloc(sizeof(ScrollView));
    if (!sv) {
        cleanup_process(p->pid);
        return;
    }
    memset(sv, 0, sizeof(ScrollView));
    p->data = sv;

    strcpy(p->buf, "PebbleShell v2.0\n"
                   "Use with caution! :D\n"
                   "$BIBOO > ");
    p->curr_buf_len = strlen(p->buf);
    p->scroll_ofs = 0;
    p->is_scrolled = FALSE;

    Window* w = window(p->pid, "kOSeki Pebbleshell", -1, -1, 340, 240);
    if (!w) {
        kfree(sv);
        cleanup_process(p->pid);
        return;
    }

    w->min_width = 340;
    w->min_height = 240;
    w->content_renderer = render_pbsh;
    w->on_close = pbsh_cleanup;
    w->on_mouse_down = pbsh_m_down;
    w->on_mouse_up = pbsh_m_up;
    w->on_mouse_move = pbsh_m_move;
    w->on_scroll = pbsh_handle_scroll;
}