#ifndef CMDTREE_H
#define CMDTREE_H

#include "vesa.h"
#include "pmm.h"
#define PROMPT_TEXT "$BIBOO > "

typedef struct {
    const char *label;
    const char *value;
    uint32 label_color;
    uint32 value_color;
} FetchInfo;

extern FetchInfo info[];
extern char mem_uf_str[64];

typedef struct {
    char* buf;
    int* len;
} pbshPrint;

static pbshPrint g_pbsh_print;

struct Process;

void pbsh_buf_print(char* pbsh_buf, int* pbsh_len, const char* str);
void pbsh_buf_print_ex(char* pbsh_buf, int* pbsh_len, const char* str, uint32 color);
static void pbsh_bx2_print(const char* text) { pbsh_buf_print(g_pbsh_print.buf, g_pbsh_print.len, text); }

void trim_pbsh_buf(char* pbsh_buf, int* pbsh_len);
void cmd(char* command_line, char* pbsh_buf, int* pbsh_len, struct Process* owner);

#endif