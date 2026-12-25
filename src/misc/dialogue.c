#include "dialogue.h"
#include "gui.h"
#include "string.h"
#include "kernel.h"
#include "kronii.h"
#include "utils.h"

void dialogue_init(Dialogue* d, const char* spr_path, int spr_size, const chattheme* theme) {
    if (!d) return;
    memset(d, 0, sizeof(*d));
    d->spr_path = spr_path;
    d->spr_size = spr_size;
    d->ticks_per_char = 1;
    d->font = FONT_KALNIA;
    if (theme) d->theme = *theme;
}

void dialogue_set(Dialogue* d, const char* text) {
    if (!d || !text) return;
    strncpy(d->text, text, DIALOGUE_MAX_LEN - 1);
    d->text[DIALOGUE_MAX_LEN - 1] = '\0';
    d->start_ticks = timer_ticks;
    is_dirty(TRUE);
}

static int visible_chars(const Dialogue* d) {
    int len = strlen(d->text);
    uint32 per = d->ticks_per_char ? d->ticks_per_char : 1;
    uint32 shown = (timer_ticks - d->start_ticks) / per;
    return shown >= (uint32)len ? len : (int)shown;
}

BOOL dialogue_ended(const Dialogue* d) {
    return !d || visible_chars(d) >= (int)strlen(d->text);
}

void dialogue_skip(Dialogue* d) {
    if (!d) return;
    uint32 per = d->ticks_per_char ? d->ticks_per_char : 1;
    d->start_ticks = timer_ticks - (uint32)strlen(d->text) * per;
    is_dirty(TRUE);
}

BOOL dialogue_draw(Dialogue* d, int x, int y, int w, int h) {
    if (!d) return FALSE;
    const chattheme* t = &d->theme;

    if (d->spr_path && !d->spr) {
        d->spr = load_png((char*)d->spr_path);
    }
    int psize = d->spr_path ? d->spr_size : 0;

    rect(x, y, w, h, t->bg);
    rect(x, y, w, 2, t->border_lo);
    rect(x, y + h - 2, w, 2, t->border_hi);
    rect(x, y, 2, h, t->border_lo);
    rect(x + w - 2, y, 2, h, t->border_hi);

    int visible = visible_chars(d);
    char shown[DIALOGUE_MAX_LEN];
    memcpy(shown, d->text, visible);
    shown[visible] = '\0';

    const FontInfo* font_info = get_font_info((font_t)d->font);
    int char_width = font_info ? font_info->width + 1 : 8;
    int line_height = font_info ? font_info->height : 12;
    int text_x = x + 12;
    int text_w = w - psize - 30;
    int max_chars = text_w / char_width;
    if (max_chars < 1) max_chars = 1;

    char wrapped[DIALOGUE_MAX_LEN];
    int line_starts[DIALOGUE_MAX_LEN];
    int line_lengths[DIALOGUE_MAX_LEN];
    int line_count = 1;
    int output_len = 0;
    line_starts[0] = 0;
    line_lengths[0] = 0;

    const char* input = shown;
    while (*input && output_len < DIALOGUE_MAX_LEN - 1) {
        if (*input == '\n') {
            wrapped[output_len++] = '\n';
            line_starts[line_count] = output_len;
            line_lengths[line_count++] = 0;
            input++;
            continue;
        }
        if (*input == ' ') {
            input++;
            continue;
        }

        const char* word = input;
        int word_len = 0;
        while (input[word_len] && input[word_len] != ' ' && input[word_len] != '\n')
            word_len++;

        if (line_lengths[line_count - 1] > 0) {
            if (line_lengths[line_count - 1] + 1 + word_len <= max_chars) {
                wrapped[output_len++] = ' ';
                line_lengths[line_count - 1]++;
            } else {
                wrapped[output_len++] = '\n';
                line_starts[line_count] = output_len;
                line_lengths[line_count++] = 0;
            }
        }

        int copied = 0;
        while (copied < word_len && output_len < DIALOGUE_MAX_LEN - 1) {
            int line_index = line_count - 1;
            int remaining = max_chars - line_lengths[line_index];
            if (remaining == 0) {
                wrapped[output_len++] = '\n';
                line_starts[line_count] = output_len;
                line_lengths[line_count++] = 0;
                continue;
            }

            int chunk = word_len - copied;
            if (chunk > remaining) chunk = remaining;
            memcpy(wrapped + output_len, word + copied, chunk);
            output_len += chunk;
            line_lengths[line_index] += chunk;
            copied += chunk;

            if (copied < word_len) {
                wrapped[output_len++] = '\n';
                line_starts[line_count] = output_len;
                line_lengths[line_count++] = 0;
            }
        }

        input += word_len;
    }
    wrapped[output_len] = '\0';

    const int line_spacing = 2;
    int text_height = line_count * line_height + (line_count - 1) * line_spacing;
    int text_y = y + (h - text_height) / 2 + d->text_y_ofs;
    char line[DIALOGUE_MAX_LEN];

    set_clip(text_x, y + 2, text_w, h - 4);
    for (int i = 0; i < line_count; i++) {
        int len = line_lengths[i];
        memcpy(line, wrapped + line_starts[i], len);
        line[len] = '\0';
        int line_y = text_y + i * (line_height + line_spacing);
        text_ex(line, text_x + 2, line_y + 2, t->dropsh, (font_t)d->font, FALSE, 1);
        text_ex(line, text_x, line_y, t->text, (font_t)d->font, FALSE, 1);
    }
    reset_clip();

    if (d->spr && psize) {
        draw_objbmp(d->spr, x + w - psize - 4, y + (h - psize) / 2, psize, psize);
    }

    BOOL typing = visible < (int)strlen(d->text);
    if (typing) is_dirty(TRUE);
    return typing;
}