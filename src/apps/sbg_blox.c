#include "sbg_game.h"
#include "vesa.h"
#include "graphics.h"
#include "string.h"
#include "kheap.h"
#include "keyboard.h"
#include "utils.h"

extern uint32 timer_ticks;
extern void sbg_publish(SBG_state_t *g, const char *subtopic, const char *msg);

#define COLS 10
#define ROWS 20
#define HIDDEN 2
#define TOTLINES (ROWS + HIDDEN)
#define CELL 12
#define BOARD_W (COLS * CELL)
#define BOARD_H (ROWS * CELL)

#define DAS_DELAY 4
#define DAS_REPEAT 8
#define LOCK_DELAY 42
#define MAGIC 0x81800555u

static const uint32 PIECE_COLOR[8] = {
    0, 
    RGB(0, 220, 220),
    RGB(220, 160, 0),
    RGB(160, 0, 220),
    RGB(0, 220, 0),
    RGB(220, 0, 0),
    RGB(0, 0, 220),
    RGB(220, 100, 0),
};

#define C_GHOST RGB(40,40,40)
#define C_BG RGB( 6, 6, 6)
#define C_GRID RGB(16,16,16)
#define C_BORDER RGB(60,54,38)
#define C_TXT_HI RGB(220,220,210)
#define C_TXT_MID RGB(140,128,108)
#define C_DANGER RGB(255, 80, 70)
#define C_WARN RGB(200,200, 80)
#define C_SCORE RGB(255,210, 80)

#define SBG_ORANGE RGB(227, 140, 34)
#define SBG_ORANGE_HI RGB(255, 185, 80)
#define SBG_TXT_MID RGB(140, 128, 108)
#define SBG_TXT_DIM RGB( 80, 72, 58)

enum {
    BLOX_INPUT_RIGHT,
    BLOX_INPUT_DOWN,
    BLOX_INPUT_LEFT,
    BLOX_INPUT_ROTATE_CW,
    BLOX_INPUT_ROTATE_CCW,
    BLOX_INPUT_ROTATE_180,
    BLOX_INPUT_DROP,
    BLOX_INPUT_HOLD
};

typedef struct { sint8 c, r; } cell_t;

static const cell_t PIECES[7][4][4] = {
    {{{-1,0},{0,0},{1,0},{2,0}}, {{1,-1},{1,0},{1,1},{1,2}}, {{-1,1},{0,1},{1,1},{2,1}}, {{0,-1},{0,0},{0,1},{0,2}}}, // I
    {{{ 0,0},{1,0},{0,1},{1,1}}, {{ 0,0},{1,0},{0,1},{1,1}}, {{ 0,0},{1,0},{0,1},{1,1}}, {{ 0,0},{1,0},{0,1},{1,1}}}, // O
    {{{ 0,0},{-1,0},{1,0},{0,-1}}, {{ 0,0},{0,-1},{0,1},{1,0}}, {{ 0,0},{-1,0},{1,0},{0,1}}, {{ 0,0},{0,-1},{0,1},{-1,0}}}, // T
    {{{-1,0},{0,0},{0,-1},{1,-1}}, {{0,-1},{0,0},{1,0},{1,1}}, {{-1,1},{0,1},{0,0},{1,0}}, {{-1,-1},{-1,0},{0,0},{0,1}}}, // S
    {{{-1,-1},{0,-1},{0,0},{1,0}}, {{1,-1},{1,0},{0,0},{0,1}}, {{-1,0},{0,0},{0,1},{1,1}}, {{0,-1},{0,0},{-1,0},{-1,1}}}, // Z
    {{{ 0,0},{-1,0},{1,0},{-1,-1}}, {{ 0,0},{0,-1},{0,1},{1,-1}}, {{ 0,0},{-1,0},{1,0},{1,1}}, {{ 0,0},{0,-1},{0,1},{-1,1}}}, // J
    {{{ 0,0},{-1,0},{1,0},{1,-1}}, {{ 0,0},{0,-1},{0,1},{1,1}}, {{ 0,0},{-1,0},{1,0},{-1,1}}, {{ 0,0},{0,-1},{0,1},{-1,-1}}}, // L
};

typedef struct { sint8 dc, dr; } kick_t;

static const kick_t KICKS_JLSTZ[4][2][5] = {
    {{{0,0}, {-1,0}, {-1, 1}, {0,-2}, {-1,-2}}, {{0,0}, { 1,0}, { 1, 1}, {0,-2}, { 1,-2}}},
    {{{0,0}, { 1,0}, { 1,-1}, {0, 2}, { 1, 2}}, {{0,0}, { 1,0}, { 1, 1}, {0,-2}, { 1,-2}}},
    {{{0,0}, {-1,0}, {-1, 1}, {0,-2}, {-1,-2}}, {{0,0}, { 1,0}, { 1, 1}, {0,-2}, { 1,-2}}},
    {{{0,0}, {-1,0}, {-1,-1}, {0, 2}, {-1, 2}}, {{0,0}, {-1,0}, {-1, 1}, {0,-2}, {-1,-2}}}
};

static const kick_t KICKS_I[4][2][5] = {
    {{{0,-1}, {-1,-1}, {2,-1}, {2,-2}, {-1,1}}, {{1,0}, {2,0}, {-1,0}, {-1,-1}, {2,2}}},
    {{{-1,0}, {-2,0}, {1,0}, {-2,-2}, {1,1}}, {{0,-1}, {-1,-1}, {2,-1}, {-1,1}, {2,-2}}},
    {{{0,1}, {-2,1}, {1,1}, {-2,2}, {1,-1}}, {{-1,0}, {1,0}, {-2,0}, {1,1}, {-2,-2}}},
    {{{1,0}, {2,0}, {-1,0}, {2,2}, {-1,-1}}, {{0,1}, {1,1}, {-2,1}, {1,-1}, {-2,2}}}
};

static const kick_t KICKS180_JLSTZ[4][6] = {
    {{0,0}, {0,1}, {1,1}, {-1,1}, {1,0}, {-1,0}},
    {{0,0}, {1,0}, {1,2}, {1,1}, {0,2}, {0,1}},
    {{0,0}, {0,-1}, {-1,-1}, {1,-1}, {-1,0}, {1,0}},
    {{0,0}, {-1,0}, {-1,2}, {-1,1}, {0,2}, {0,1}}
};

static const kick_t KICKS180_I[4][6] = {
    {{1,-1}, {1,0}, {2,0}, {0,0}, {2,-1}, {0,-1}},
    {{-1,-1}, {0,-1}, {0,1}, {0,0}, {-1,1}, {-1,0}},
    {{-1,1}, {-1,0}, {-2,0}, {0,0}, {-2,1}, {0,1}},
    {{1,1}, {0,1}, {0,3}, {0,2}, {1,3}, {1,2}}
};

typedef struct {
    uint8 board[TOTLINES][COLS];
    int well[TOTLINES];
    uint32 magic;
    int piece, rot, pc, pr;
    int next[3];
    int hold, hold_used;
    int bag[7], bag_idx;
    int lines_cleared;
    int lines_this_drop;
    int combo;
    int garbage_pending;
    int bullshit;
    uint32 gravity_timer;
    uint32 lock_timer;
    int lock_active;
    int soft_drop;
    int level;
    local_rng_t rng;
    int das_dir;
    uint32 das_timer;
    int das_charged;
    int last_was_tspin;
} state_t;

static void fill_bag(state_t *t) {
    for (int i = 0; i < 7; i++) t->bag[i] = i;
    for (int i = 6; i > 0; i--) {
        int j = (int)local_randrange(&t->rng, 0, (uint32)i);
        int tmp = t->bag[i]; t->bag[i] = t->bag[j]; t->bag[j] = tmp;
    }
    t->bag_idx = 0;
}

static int next_piece(state_t *t) {
    if (t->bag_idx >= 7) fill_bag(t);
    return t->bag[t->bag_idx++];
}

static int collides(state_t *t, int piece, int rot, int pc, int pr) {
    for (int i = 0; i < 4; i++) {
        int c = pc + PIECES[piece][rot][i].c;
        int r = pr + PIECES[piece][rot][i].r;
        if (c < 0 || c >= COLS || r >= TOTLINES) return 1;
        if (r >= 0 && t->board[r][c]) return 1;
    }
    return 0;
}

static int lock_piece(state_t *t) {
    for (int i = 0; i < 4; i++) {
        int c = t->pc + PIECES[t->piece][t->rot][i].c;
        int r = t->pr + PIECES[t->piece][t->rot][i].r;
        if (r >= 0 && r < TOTLINES && c >= 0 && c < COLS)
            t->board[r][c] = (uint8)(t->piece + 1);
    }
    int cleared = 0;
    for (int r = TOTLINES - 1; r >= 0; r--) {
        int full = 1;
        for (int c = 0; c < COLS; c++) if (!t->board[r][c]) { full = 0; break; }
        if (full) {
            for (int rr = r; rr > 0; rr--) {
                for (int c = 0; c < COLS; c++) t->board[rr][c] = t->board[rr-1][c];
                t->well[rr] = t->well[rr-1];
            }
            for (int c = 0; c < COLS; c++) t->board[0][c] = 0;
            t->well[0] = -1;
            cleared++; r++;
        }
    }
    t->lines_this_drop = cleared;
    t->lines_cleared += cleared;
    if (cleared) { t->combo++; } else { t->combo = 0; }
    return cleared;
}

static int spawn_piece(state_t *t, int piece) {
    t->piece = piece;
    t->rot = 0;
    t->pc = COLS / 2 - 1;
    t->pr = HIDDEN - 1;
    t->lock_active = 0;
    t->lock_timer = 0;
    t->soft_drop = 0;
    t->das_dir = 0; t->das_charged = 0;
    if (collides(t, t->piece, t->rot, t->pc, t->pr)) return 0;
    return 1;
}

static uint32 gravity_delay(int level) {
    uint32 d = 40;
    for (int i = 1; i < level && d > 2; i++) d = d * 9 / 10;
    return d;
}

static int next_hole(state_t *t) {
    int hole_counts[COLS] = {0};
    for (int r = 0; r < TOTLINES; r++) {
        int hole = t->well[r];
        if (hole >= 0 && hole < COLS) hole_counts[hole]++;
    }

    int min_count = hole_counts[0];
    for (int c = 1; c < COLS; c++)
        if (hole_counts[c] < min_count) min_count = hole_counts[c];

    int candidates = 0;
    for (int c = 0; c < COLS; c++)
        if (hole_counts[c] == min_count) candidates++;
    int selected = (int)local_randrange(&t->rng, 0, candidates - 1);
    for (int c = 0; c < COLS; c++) {
        if (hole_counts[c] != min_count) continue;
        if (selected-- == 0) return c;
    }
    return 0;
}

static void add_garbage(state_t *t, int lines) {
    if (lines > TOTLINES) lines = TOTLINES;
    if (lines <= 0) return;

    for (int r = 0; r < TOTLINES - lines; r++)
    {
        for (int c = 0; c < COLS; c++)
            t->board[r][c] = t->board[r + lines][c];
        t->well[r] = t->well[r + lines];
    }

    for (int r = TOTLINES - lines; r < TOTLINES; r++)
    {
        int gap = next_hole(t);
        t->well[r] = gap;
        for (int c = 0; c < COLS; c++)
            t->board[r][c] = (c == gap) ? 0 : 8;
    }
}

static int ghost_row(state_t *t) {
    int gr = t->pr;
    while (!collides(t, t->piece, t->rot, t->pc, gr + 1)) gr++;
    return gr;
}

static int check_tspin(state_t *t, int kick_index) {
    if (t->piece != 2) return 0;

    static const sint8 corners[4][2] = {{-1,-1},{1,-1},{1,1},{-1,1}};
    static const int front[4][2] = {{0,1},{1,2},{2,3},{3,0}};

    int filled = 0;
    for (int i = 0; i < 4; i++) {
        int cc = t->pc + corners[i][0];
        int cr = t->pr + corners[i][1];
        int blocked = (cc < 0 || cc >= COLS || cr >= TOTLINES ||
                       (cr >= 0 && t->board[cr][cc]));
        if (blocked) filled++;
    }
    if (filled < 3) return 0;

    int f_filled = 0;
    for (int i = 0; i < 2; i++) {
        int idx = front[t->rot][i];
        int cc = t->pc + corners[idx][0];
        int cr = t->pr + corners[idx][1];
        int blocked = (cc < 0 || cc >= COLS || cr >= TOTLINES ||
                       (cr >= 0 && t->board[cr][cc]));
        if (blocked) f_filled++;
    }

    if (f_filled == 2 || kick_index >= 4) return 2;
    return 1;
}

static int try_rotate(state_t *t, int dir) {
    int new_rot = (t->rot + dir + 4) % 4;
    int is_180 = (dir == -2 || dir == 2);
    int kick_type = (dir == 1) ? 0 : 1;
    int num_kicks = is_180 ? 6 : 5;

    for (int k = 0; k < num_kicks; k++) {
        int dc, dr;
        if (is_180) {
            if (t->piece == 0) {
                dc = KICKS180_I[t->rot][k].dc;
                dr = KICKS180_I[t->rot][k].dr;
            } else {
                dc = KICKS180_JLSTZ[t->rot][k].dc;
                dr = KICKS180_JLSTZ[t->rot][k].dr;
            }
        } else {
            if (t->piece == 0) {
                dc = KICKS_I[t->rot][kick_type][k].dc;
                dr = KICKS_I[t->rot][kick_type][k].dr;
            } else {
                dc = KICKS_JLSTZ[t->rot][kick_type][k].dc;
                dr = KICKS_JLSTZ[t->rot][kick_type][k].dr;
            }
        }

        int nc = t->pc + dc;
        int nr = t->pr - dr;
        if (!collides(t, t->piece, new_rot, nc, nr)) {
            t->rot = new_rot; t->pc = nc; t->pr = nr;
            t->lock_active = 0;
            t->last_was_tspin = check_tspin(t, k);
            return 1;
        }
    }
    return 0;
}

static void hard_drop(SBG_state_t *app, state_t *t) {
    while (!collides(t, t->piece, t->rot, t->pc, t->pr + 1)) t->pr++;
    int cleared = lock_piece(t);

    int tspin = t->last_was_tspin;
    t->last_was_tspin = 0;

    static const int LINE_SCORE[5] = {0, 100, 300, 500, 800};
    int garbage_sent = 0;
    if (tspin == 2) {
        static const int TS_SCORE[4] = {0, 200, 800, 1400};
        static const int TS_GARB[4] = {0, 2, 4, 6};
        int idx = (cleared <= 3) ? cleared : 3;
        app->score += TS_SCORE[idx] * t->level + t->combo * 50;
        if (cleared > 0) garbage_sent = TS_GARB[idx];
    } else if (tspin == 1 && cleared >= 1) {
        app->score += 100 * t->level + t->combo * 50;
        garbage_sent = 1;
    } else {
        int ls = (cleared <= 4) ? LINE_SCORE[cleared] : 800;
        app->score += ls * t->level + t->combo * 50;
        if (cleared >= 2) garbage_sent = cleared - 1;
    }

    if (garbage_sent > 0) {
        if (t->garbage_pending >= garbage_sent) {
            t->garbage_pending -= garbage_sent;
            garbage_sent = 0;
        } else {
            garbage_sent -= t->garbage_pending;
            t->garbage_pending = 0;
        }
    }
    t->bullshit += garbage_sent;

    if (cleared == 0 && t->garbage_pending > 0) {
        add_garbage(t, t->garbage_pending);
        t->garbage_pending = 0;
    }

    if (!spawn_piece(t, t->next[0])) { app->game_over = 1; return; }
    t->next[0] = t->next[1]; t->next[1] = t->next[2]; t->next[2] = next_piece(t);
    t->hold_used = 0;
    t->level = (t->lines_cleared / 10) + 1;
    t->gravity_timer = timer_ticks;
}

static void init(SBG_state_t *app, void **game_data, uint32 seed) {
    state_t *t = (state_t*)kmalloc(sizeof(state_t));
    memset(t, 0, sizeof(state_t));
    *game_data = t;
    for (int r = 0; r < TOTLINES; r++) t->well[r] = -1;

    local_seed(&t->rng, seed ^ 0xDEADBEEFu);
    t->magic = MAGIC;
    t->hold = -1; t->level = 1;
    fill_bag(t);
    int first = next_piece(t);
    t->next[0] = next_piece(t);
    t->next[1] = next_piece(t);
    t->next[2] = next_piece(t);
    spawn_piece(t, first);
    t->gravity_timer = timer_ticks;

    app->score = 0; app->game_over = 0; app->lives = 1;
    app->last_pub_score = -1;
}

static void tick(SBG_state_t *app, void *game_data) {
    state_t *t = (state_t*)game_data;
    if (t->magic != MAGIC) return;
    if (!app->game_started || app->countdown > 0 || app->game_over) return;

    t->soft_drop = inp_down(app, BLOX_INPUT_DOWN);
    BOOL left_down = inp_down(app, BLOX_INPUT_LEFT);
    BOOL right_down = inp_down(app, BLOX_INPUT_RIGHT);
    int held_dir = (left_down == right_down) ? 0 : (left_down ? -1 : 1);
    if (held_dir != t->das_dir) {
        t->das_dir = held_dir;
        t->das_timer = timer_ticks;
        t->das_charged = 0;
    }
    if (t->das_dir) {
        uint32 elapsed = timer_ticks - t->das_timer;
        if (!t->das_charged && elapsed >= DAS_DELAY) { t->das_charged = 1; t->das_timer = timer_ticks; }
        if (t->das_charged && (timer_ticks - t->das_timer) >= DAS_REPEAT) {
            int nc = t->pc + t->das_dir;
            if (!collides(t, t->piece, t->rot, nc, t->pr)) {
                t->pc = nc; t->lock_active = 0; t->last_was_tspin = 0;
            }
            t->das_timer = timer_ticks;
        }
    }

    uint32 gdelay = t->soft_drop ? 2 : gravity_delay(t->level);
    if (!t->lock_active && (timer_ticks - t->gravity_timer) >= gdelay) {
        if (!collides(t, t->piece, t->rot, t->pc, t->pr + 1)) {
            t->pr++; t->last_was_tspin = 0;
        } else {
            t->lock_active = 1; t->lock_timer = timer_ticks;
        }
        t->gravity_timer = timer_ticks;
    }

    if (t->lock_active && (timer_ticks - t->lock_timer) >= LOCK_DELAY) {
        if (collides(t, t->piece, t->rot, t->pc, t->pr + 1)) {
            hard_drop(app, t);
        } else {
            t->lock_active = 0;
        }
    }

    if (t->bullshit > 0 && app->mqtt_state == MQ_CONNECTED) {
        char val[8];
        int n = t->bullshit, vi = 0;
        if (n >= 10) { val[vi++] = '0' + n / 10; }
        val[vi++] = '0' + n % 10; val[vi] = '\0';
        for (int p = 0; p < app->num_players; p++) {
            if (strncmp(app->players[p].name, app->username, 15) == 0)
                continue;
            char sub[48];
            snprintf(sub, sizeof(sub), "garbage/%s", app->players[p].name);
            sbg_publish(app, sub, val);
        }
        t->bullshit = 0;
    }
}

static void draw_cell(int x, int y, uint32 col) {
    rect(x + 1, y + 1, CELL - 2, CELL - 2, col);

    uint32 hi = 0xFF000000u | (((col & 0xFF0000u) >> 16) + 60 > 255 ? col | 0xFF0000u : col + 0x3C0000u);
    rect(x + 1, y + 1, CELL - 2, 1, hi);
    rect(x + 1, y + 1, 1, CELL - 2, hi);
}

static void minimino(int px, int py, int piece) {
    #define MC 8
    for (int i = 0; i < 4; i++) {
        int c = PIECES[piece][0][i].c + 1;
        int r = PIECES[piece][0][i].r + 1;
        rect(px + c*MC, py + r*MC, MC-1, MC-1, PIECE_COLOR[piece + 1]);
    }
}

static void render(SBG_state_t *app, void *game_data, const jame_view_t *view) {
    state_t *t = (state_t*)game_data;
    if (t->magic != MAGIC) return;
    int gx = view->origin_x + view->board.x;
    int gy = view->origin_y + view->board.y;
    int ox = gx + (280 - BOARD_W) / 2;
    int oy = gy + (280 - BOARD_H) / 2;

    int hx = ox - 58;
    int hy = oy + 30;
    rect(hx - 1, hy - 1, 52, 44, C_BORDER);
    rect(hx, hy, 50, 42, C_BG);
    text("HOLD", hx + 2, hy - 20, C_TXT_MID, FONT_DEFAULT, 1);
    if (t->hold >= 0) minimino(hx + 5, hy + 6, t->hold);

    int mx = ox - 6;
    int my = oy;
    int mw = 4;
    int mh = BOARD_H;
    rect(mx - 1, my - 1, mw + 2, mh + 2, C_BORDER);
    rect(mx, my, mw, mh, C_BG);
    if (t->garbage_pending > 0) {
        int gh = (t->garbage_pending * mh) / ROWS;
        if (gh > mh) gh = mh;
        rect(mx, my + mh - gh, mw, gh, C_DANGER);
    }

    int nx = ox + BOARD_W + 6;
    int ny = oy + 30;
    rect(nx - 1, ny - 1, 52, 112, C_BORDER);
    rect(nx, ny, 50, 110, C_BG);
    text("NEXT", nx + 2, ny - 20, C_TXT_MID, FONT_DEFAULT, 1);
    for (int i = 0; i < 3; i++) minimino(nx + 5, ny + 5 + i * 35, t->next[i]);

    rect(ox, oy, BOARD_W, BOARD_H, C_BG);
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++)
            rect(ox + c*CELL, oy + r*CELL, CELL, 1, C_GRID);

    for (int r = HIDDEN; r < TOTLINES; r++) {
        for (int c = 0; c < COLS; c++) {
            uint8 ci = t->board[r][c];
            if (ci) {
                uint32 col = (ci <= 7) ? PIECE_COLOR[ci] : RGB(80,80,80);
                draw_cell(ox + c*CELL, oy + (r - HIDDEN)*CELL, col);
            }
        }
    }

    int gr = ghost_row(t);
    if (gr != t->pr) {
        for (int i = 0; i < 4; i++) {
            int c = t->pc + PIECES[t->piece][t->rot][i].c;
            int r = gr + PIECES[t->piece][t->rot][i].r - HIDDEN;
            if (r >= 0) rect(ox + c*CELL + 1, oy + r*CELL + 1, CELL-2, CELL-2, C_GHOST);
        }
    }

    for (int i = 0; i < 4; i++) {
        int c = t->pc + PIECES[t->piece][t->rot][i].c;
        int r = t->pr + PIECES[t->piece][t->rot][i].r - HIDDEN;
        if (r >= 0) draw_cell(ox + c*CELL, oy + r*CELL, PIECE_COLOR[t->piece + 1]);
    }

    
    if (!app->game_started || app->countdown > 0 || app->game_over) {
        for (int oy2 = oy; oy2 < oy + BOARD_H; oy2 += 2) {
            rect(ox, oy2, BOARD_W, 1, 0x040404u | (0xFFu<<24));
        }
        int bw = 256, bh = 52, bx2 = ox - 8 - BOARD_W / 2, by2 = oy + BOARD_H/2 - 26;
        rect(bx2, by2, bw, bh, RGB(10,8,6)); 
        rrect_border(bx2, by2, bw, bh, SBG_ORANGE);
        hline(bx2+2, by2+1, bw-4, SBG_ORANGE_HI);
        
        if (!app->game_started) { 
            text("WAITING", bx2+8, by2+10, SBG_TXT_MID, FONT_DEFAULT, 1); 
            text(app->is_host ? "press START to begin." : "Please wait warmly...", bx2+8, by2+28, SBG_TXT_DIM, FONT_DEFAULT, 1); 
        }
        else if (app->countdown > 0) { 
            text("READY", bx2+8, by2+8, SBG_TXT_MID, FONT_DEFAULT, 1); 
            char cd[2]={'0'+app->countdown,'\0'}; 
            text(cd, bx2+bw/2-4, by2+24, SBG_ORANGE, FONT_DEFAULT, 0); 
        } else {
            text("GAME OVER", bx2+6, by2+8, C_DANGER, FONT_DEFAULT, 0);
            char lb[20]; snprintf(lb, sizeof(lb), "Lines: %d", t->lines_cleared);
            text(lb, bx2+6, by2+28, C_TXT_MID, FONT_DEFAULT, 1);
        }
    }
}

static void render_sidebar(SBG_state_t *app, void *game_data, const jame_view_t *view) {
    (void)app; (void)game_data; (void)view;
}

static void handle_input(SBG_state_t *app, void *game_data, const SBG_input_event_t *event) {
    state_t *t = (state_t*)game_data;
    if (event->phase == SBG_INPUT_RELEASED) return;
    if (!app->game_started || app->countdown > 0 || app->game_over) return;

    if (event->action_id == BLOX_INPUT_LEFT || event->action_id == BLOX_INPUT_RIGHT) {
        int dir = (event->action_id == BLOX_INPUT_RIGHT) ? 1 : -1;
        if (t->das_dir != dir) {
            int nc = t->pc + dir;
            if (!collides(t, t->piece, t->rot, nc, t->pr)) { t->pc = nc; t->lock_active = 0; t->last_was_tspin = 0; }
            t->das_dir = dir; t->das_timer = timer_ticks; t->das_charged = 0;
        }
        return;
    }

    if (event->action_id == BLOX_INPUT_ROTATE_CCW) { try_rotate(t, -1); return; }
    if (event->action_id == BLOX_INPUT_ROTATE_CW) { try_rotate(t, 1); return; }
    if (event->action_id == BLOX_INPUT_ROTATE_180) { try_rotate(t, -2); return; }

    if (event->action_id == BLOX_INPUT_DROP) { hard_drop(app, t); return; }

    if (event->action_id == BLOX_INPUT_HOLD) {
        if (t->hold_used) return;
        int prev_hold = t->hold;
        t->hold = t->piece; t->hold_used = 1;
        int spawn = (prev_hold < 0) ? t->next[0] : prev_hold;
        if (prev_hold < 0) { t->next[0] = t->next[1]; t->next[1] = t->next[2]; t->next[2] = next_piece(t); }
        if (!spawn_piece(t, spawn)) { app->game_over = 1; }
        t->gravity_timer = timer_ticks;
        return;
    }
}

static const SBG_key_binding_t BLOX_KEY_BINDINGS[] = {
    { KEY_LEFT, SCAN_CODE_KEY_LEFT, BLOX_INPUT_LEFT },
    { KEY_RIGHT, SCAN_CODE_KEY_RIGHT, BLOX_INPUT_RIGHT },
    { KEY_DOWN, SCAN_CODE_KEY_DOWN, BLOX_INPUT_DOWN },
    { 'z', SCAN_CODE_KEY_Z, BLOX_INPUT_ROTATE_CCW },
    { 'x', SCAN_CODE_KEY_X, BLOX_INPUT_ROTATE_CW },
    { 'a', SCAN_CODE_KEY_A, BLOX_INPUT_ROTATE_180 },
    { ' ', SCAN_CODE_KEY_SPACE, BLOX_INPUT_DROP },
    { KEY_LSHIFT, SCAN_CODE_KEY_LEFT_SHIFT, BLOX_INPUT_HOLD }
};

static void handle_mqtt(SBG_state_t *app, void *game_data, const char *subtopic, const uint8 *payload, uint16 len) {
    state_t *t = (state_t*)game_data;

    if (strncmp(subtopic, "/start", 6) == 0) {
        if (t->magic != MAGIC) {
            init(app, &app->game_data, (int)timer_ticks);
            t = (state_t*)app->game_data;
        }
        if (!app->game_started) { app->game_started = 1; app->countdown = 3; app->countdown_timer = timer_ticks; }
    } else if (strncmp(subtopic, "/restart", 8) == 0) {
        kfree(app->game_data);
        init(app, &app->game_data, (int)timer_ticks);
        app->game_started = 1; app->countdown = 3; app->countdown_timer = timer_ticks;
    } else if (strncmp(subtopic, "/garbage/", 9) == 0) {
        const char *target = subtopic + 9;
        if (strncmp(target, app->username, 15) == 0 && len > 0 && len < 4) {
            char buf[4]; memcpy(buf, payload, len); buf[len] = '\0';
            int lines = 0;
            for (int i = 0; buf[i] >= '0' && buf[i] <= '9'; i++) lines = lines*10 + buf[i]-'0';
            if (lines > 0 && lines <= 20) t->garbage_pending += lines;
        }
    }
}

static void blox_cleanup(void *game_data) { if (game_data) kfree(game_data); }

jame_contr_t g_sbg_blox = {
    .id = "4-blox",
    .title = "4-BLOX",
    .init = init,
    .update = tick,
    .render = render,
    .render_sidebar = render_sidebar,
    .key_bindings = BLOX_KEY_BINDINGS,
    .key_binding_count = sizeof(BLOX_KEY_BINDINGS) / sizeof(BLOX_KEY_BINDINGS[0]),
    .input_handler = handle_input,
    .mqtt_handler = handle_mqtt,
    .cleanup = blox_cleanup,
};