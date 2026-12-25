#include "misc/config.h"
#include "fat32.h"
#include "kheap.h"
#include "string.h"
#include "serial.h"

static char* g_config_data = NULL;
static const char g_empty_config[] =
    "{\n"
    "    \"badge_path\": [\"\", \"\", \"\", \"\"],\n"
    "    \"plush_path\": \"\",\n"
    "    \"wallpaper\": \"\",\n"
    "    \"mouse_sens\": 100,\n"
    "    \"timezone\": 8,\n"
    "    \"idle_secs\": 30,\n"
    "    \"draw_perf_widget\": 1,\n"
    "    \"beebs_sink_win\": 0\n"
    "}\n";

static const char* skip_ws(const char* text) {
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') text++;
    return text;
}

static const char* find_field_val(const char* jdon, const char* field) {
    if (!jdon || !field || !*field) return NULL;

    const char* cursor = jdon;
    while (*cursor) {
        if (*cursor != '"') {
            cursor++;
            continue;
        }

        const char* key = ++cursor;
        while (*cursor && *cursor != '"') {
            if (*cursor == '\\' && cursor[1]) cursor++;
            cursor++;
        }
        if (!*cursor) return NULL;

        int key_length = cursor - key;
        const char* val = skip_ws(cursor + 1);
        if (key_length == strlen(field) &&
            strncmp(key, field, key_length) == 0 && *val == ':')
            return skip_ws(val + 1);

        cursor++;
    }

    return NULL;
}

static const char* find_val_end(const char* val) {
    if (!val) return NULL;

    if (*val == '"') {
        val++;
        while (*val) {
            if (*val == '\\' && val[1]) {
                val += 2;
                continue;
            }
            if (*val++ == '"') return val;
        }
        return NULL;
    }

    if (*val == '[' || *val == '{') {
        char stack[32];
        int depth = 0;
        BOOL in_string = FALSE;
        while (*val) {
            if (in_string) {
                if (*val == '\\' && val[1]) {
                    val += 2; continue;
                }
                if (*val == '"') in_string = FALSE;
            } else if (*val == '"') {
                in_string = TRUE;
            } else if (*val == '[' || *val == '{') {
                if (depth >= (int)sizeof(stack)) return NULL;
                stack[depth++] = *val;
            } else if (*val == ']' || *val == '}') {
                if (depth == 0) return NULL;
                char expected = *val == ']' ? '[' : '{';
                if (stack[--depth] != expected) return NULL;
                if (depth == 0) return val + 1;
            }
            val++;
        }
        return NULL;
    }

    const char* start = val;
    while (*val && *val != ',' && *val != '}') val++;
    while (val > start && (val[-1] == ' ' ||
           val[-1] == '\t' ||
           val[-1] == '\r' ||
           val[-1] == '\n')) {
        val--;
    }
    return val;
}

static char* strcpy_jdon(const char* val) { //TODO: is partial
    if (!val || *val != '"') return NULL;

    val++;
    char* result = (char*)kmalloc(strlen(val) + 1);
    if (!result) return NULL;

    int length = 0;
    while (*val && *val != '"') {
        if (*val == '\\' && val[1]) {
            val++;
            switch (*val) {
                case '"': result[length++] = '"'; break;
                case '\\': result[length++] = '\\'; break;
                case '/': result[length++] = '/'; break;
                case 'n': result[length++] = '\n'; break;
                case 'r': result[length++] = '\r'; break;
                case 't': result[length++] = '\t'; break;
                default: result[length++] = *val; break;
            }
            val++;
        } else {
            result[length++] = *val++;
        }
    }

    if (*val != '"') {
        kfree(result);
        return NULL;
    }
    result[length] = '\0';
    return result;
}

char* jdon_get_field(const char* jdon, const char* field) {
    return strcpy_jdon(find_field_val(jdon, field));
}

char* jdon_get_element(const char* jdon, const char* field, int index) {
    if (index < 0) return NULL;

    const char* val = find_field_val(jdon, field);
    if (!val || *val != '[') return NULL;
    val++;

    for (int current = 0; ; current++) {
        val = skip_ws(val);
        if (*val == ']') return NULL;
        if (*val != '"') return NULL;

        if (current == index)
            return strcpy_jdon(val);

        val++;
        while (*val && *val != '"') {
            if (*val == '\\' && val[1]) val++;
            val++;
        }
        if (*val != '"') return NULL;
        val = skip_ws(val + 1);
        if (*val == ',') {
            val++;
            continue;
        }
        return NULL;
    }
}

void config_init(void) {
    if (g_config_data) return;

    FAT_dirent* entry = fat_find_file("/SYSTEM/config.jdon");
    if (entry) {
        kfree(entry);
    } else {
        if (fat_create_file("/SYSTEM/config.jdon") != 0 ||
            fat_write_file("/SYSTEM/config.jdon", g_empty_config,
                           sizeof(g_empty_config) - 1) != 0) {
            kprint("[config] failed to create /SYSTEM/config.jdon\n");
            return;
        }
        kprint("[config] created /SYSTEM/config.jdon with default fields\n");
    }

    g_config_data = fat_read_file("/SYSTEM/config.jdon");
    if (!g_config_data) {
        kprint("[config] failed to read /SYSTEM/config.jdon\n");
    } else kprint("[config] loaded /SYSTEM/config.jdon\n");
}

char* config_get_str(const char* field) {
    return jdon_get_field(g_config_data, field);
}

char* config_get_element(const char* field, int index) {
    return jdon_get_element(g_config_data, field, index);
}

int config_get_int(const char* field, int* val) {
    if (!val) return -1;
    const char* text = find_field_val(g_config_data, field);
    if (!text) return -1;

    int negative = FALSE;
    if (*text == '-') {
        negative = TRUE;
        text++;
    }
    if (*text < '0' || *text > '9') return -1;

    int result = 0;
    while (*text >= '0' && *text <= '9') {
        int digit = *text++ - '0';
        if (result > (2147483647 - digit) / 10) return -1;
        result = result * 10 + digit;
    }
    text = skip_ws(text);
    if (*text != ',' && *text != '}') return -1;
    *val = negative ? -result : result;
    return 0;
}

static char* encode_str(char* output, const char* val) {
    *output++ = '"';
    while (*val) {
        unsigned char c = (unsigned char)*val++;
        if (c == '"' || c == '\\') {
            *output++ = '\\';
            *output++ = (char)c;
        } else if (c == '\n' || c == '\r' || c == '\t') {
            *output++ = '\\';
            *output++ = c == '\n' ? 'n' : (c == '\r' ? 'r' : 't');
        } else {
            *output++ = (char)c;
        }
    }
    *output++ = '"';
    return output;
}

static int update_val(const char* field, const char* cand) {
    if (!g_config_data || !field || !*field || !cand) {
        kprint("[config] can't save field '%s'\n", field ? field : "(null)");
        return -1;
    }

    const char* prev = find_field_val(g_config_data, field);
    const char* prev_end = prev ? find_val_end(prev) : NULL;
    if (prev && !prev_end) {
        kprint("[config] invalid val for field '%s'\n", field);
        return -1;
    }

    uint32 prev_len = strlen(g_config_data);
    if (!prev_len && !prev) {
        kprint("[config] can't save to an empty config file\n");
        return -1;
    }

    uint32 pre_len;
    uint32 suf_len;
    if (prev) {
        pre_len = prev - g_config_data;
        suf_len = prev_len - (prev_end - g_config_data);
    } else {
        const char* close = g_config_data + prev_len - 1;
        while (close > g_config_data && (*close == ' ' || *close == '\t' ||
               *close == '\r' || *close == '\n'))
            close--;
        if (*close != '}') {
            kprint("[config] can't add field '%s' to malformed config\n", field);
            return -1;
        }
        pre_len = close - g_config_data;
        while (pre_len > 0 && (g_config_data[pre_len - 1] == ' ' ||
               g_config_data[pre_len - 1] == '\t' ||
               g_config_data[pre_len - 1] == '\r' ||
               g_config_data[pre_len - 1] == '\n')) {
            pre_len--;
        }
        suf_len = prev_len - (close - g_config_data);
    }

    uint32 insert_len = 0;
    if (!prev) {
        insert_len = strlen(field) + 9 + (pre_len > 0 && g_config_data[pre_len - 1] != '{');
    }
    uint32 cand_len = strlen(cand);
    uint32 len = pre_len + cand_len + suf_len + insert_len;
    char* updated = (char*)kmalloc(len + 1);
    if (!updated) return -1;

    char* out = updated;
    memcpy(out, g_config_data, pre_len);
    out += pre_len;
    if (!prev) {
        if (pre_len > 0 && updated[pre_len - 1] != '{') {
            *out++ = ',';
        }
        
        *out++ = '\n';
        *out++ = ' ';
        *out++ = ' ';
        *out++ = ' ';
        *out++ = ' ';
        *out++ = '"';
        memcpy(out, field, strlen(field));
        out += strlen(field);
        *out++ = '"';
        *out++ = ':';
        *out++ = ' ';
    }
    memcpy(out, cand, cand_len);
    out += cand_len;
    if (prev) {
        memcpy(out, prev_end, suf_len);
        out += suf_len;
    } else {
        memcpy(out, g_config_data + prev_len - suf_len, suf_len);
        out += suf_len;
    }
    *out = '\0';

    if (fat_write_file("/SYSTEM/config.jdon", updated, len) != 0) {
        kfree(updated);
        kprint("[config] failed to save /SYSTEM/config.jdon\n");
        return -1;
    }

    kfree(g_config_data);
    g_config_data = updated;
    return 0;
}

int config_save_str(const char* field, const char* val) {
    if (!val) {
        kprint("[config] can't save null string field '%s'\n", field ? field : "(null)");
        return -1;
    }

    uint32 size = strlen(val) * 2 + 3;
    char* enc = (char*)kmalloc(size);
    if (!enc) return -1;
    char* end = encode_str(enc, val);
    *end = '\0';
    int result = update_val(field, enc);
    kfree(enc);
    return result;
}

int config_save_int(const char* field, int val) {
    char enc[16];
    snprintf(enc, sizeof(enc), "%d", val);
    return update_val(field, enc);
}

int config_save_element(const char* field, const char* const* values, int count) {
    if (!values || count < 0) {
        kprint("[config] can't save array field '%s'\n", field ? field : "(null)");
        return -1;
    }

    uint32 replacement_size = 8;
    for (int i = 0; i < count; i++) {
        if (!values[i]) return -1;
        replacement_size += strlen(values[i]) * 2 + 4;
    }

    char* cand = (char*)kmalloc(replacement_size);
    if (!cand) return -1;
    char* out = cand;
    *out++ = '[';
    for (int i = 0; i < count; i++) {
        if (i) *out++ = ',';
        out = encode_str(out, values[i]);
    }
    *out++ = ']';
    *out = '\0';

    int result = update_val(field, cand);
    kfree(cand);
    return result;
}