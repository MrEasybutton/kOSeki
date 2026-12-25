#include "guide.h"
#include "graphics.h"
#include "procsys.h"
#include "string.h"
#include "vesa.h"

typedef struct { const char* app; const char* md; } GuideEntry;

static const GuideEntry g_guides[] = {
    { "pbsh",
        "# Pebbleshell v1.0\n"
        "- **help**: see command list\n"
        "- **ENTER**: run command\n" },
    { "sysprefs",
        "# Preferences\n"
        "Customise kOSeki to your liking and view your system specs.\n" },
    { "Casefiles",
        "# Casefiles\n"
        "- **OPEN**: Open a file or launch a Pebble.\n"
        "- **SHRED**: Delete a file or folder.\n"
        "- **UP**: Move one directory up.\n"
        "kOSeki's very own file explorer, themed after Ame. \n"
        "Files are application-associated by their extensions.\n" },
    { "Novella",
        "# Novella\n"
        "Shiori's minimal text editor. \n" //possibly abandoned??
        "**[CTRL+S]**: Save the file.\n"
        "**[CTRL+O]**: Open an existing file.\n"
        "**[CTRL+B]**: Toggle baudol!\n" },
    { "WAHtercolour",
        "# WAHtercolour\n"
        "Paint a WAHnderful masterpiece here! \n"
        "**[CTRL+S]**: Save a WAH image.\n"
        "**[CTRL+O]**: Open an existing image.\n"
        "**[CTRL]**: Colour picker! Hover and click to select.\n" },
    { "ShoeboxGames",
        "# Shoebox Games\n"
        "SBG introduces online \njaming in kOSeki, through \n3 exciting james:\n"
        "- **CHASER**: Snake\n"
        "- **4-BLOX**: Legally-distinct blocks. Attack opponents\n by sending garbage!\n"
        "- **POKAELAJAN** : Gambling.\n\n"
        "**[L]**: Toggle leaderboard.\n"
        "Choose a game, type a username and click **CREATE ROOM** to make a lobby.\n"
        "Type the lobby code and \nclick **JOIN ROOM** to enter \nan existing 8-player lobby.\n" },
    { "Doom",
        "# DOOM\n"
        "No Novelites were harmed in \nthe making of this jame.\n"
        "**[W/S]**: Movement\n"
        "**[A/D]**: Look left/right\n"
        "**[E]**: Shoot or DOOM (after 16 kills)\n"
        "**[CTRL+1/2]** : Skip to the \nchosen level.\n" },
    { "CLPlayer",
        "# CL Player\n"
        "Play music!\n"
        "- **PLAY**: Start audio.\n"
        "- **STOP**: Stop audio.\n" },
    { "CL Studio",
        "# CL Studio\n\n"
        "**[CTRL+S]**: Save a RYS.\n"
        "You can export the audio as a WAV for easy playback\nor save your work as a RYS to edit later.\n" },
    { "Reaper Browser",
        "# Reaper Browser\n"
        "Surfing the interwebz with Dad has \nnever been so easy! \n"
        "Reaper is made to handle Web 1.0 sites, but can also render other sites. \n"
        "The top bar accepts only URLs, so use \nthe search field in the homepage for \nyour queries. \n"
        "Try searching for gifs or images!\n"
        "Go to **about:whoops**  to play Jump King!\n" },
    { "gawrculator",
        "# Gawrculator\n"
        "Crunch some numbers with Gura and hope for the correct answer!\n"
        "type 'dum' to ragebait!" },
    { "Baetracer",
        "# Baetracer\n"
        "**[WASD]**: Movement\n"
        "**[M]**: Capture mouse to look around\n"
        "**[SPACE/SHIFT]** : Up/Down\n"
        "**[B]**: reroll\n"
        "Explore the gallery and Play Dice as the BALLS of Council float over you!\n" },
    { "GEMm-chan",
        "# GEMm-chan\n"
        "Select any entry to see its details!\n"
        "- **END**: Close an active window.\n"
        "GEMm-chan cannot close itself or programs without a window.\n" },
};

#define PAD 12
#define SB_W 12

#define G_SH1 RGBA(50, 40, 80, 28)
#define G_SH2 RGBA(50, 40, 80, 55)
#define G_EDGE RGB(136, 130, 160)
#define G_EDGE_LT RGB(252, 252, 255)
#define G_ACCENT RGB(176, 136, 238)
#define G_KEY RGB(140, 84, 224)
#define G_TEXT RGB(48, 36, 80)
#define G_DIM RGB(110, 90, 160)
#define G_TXT_SH RGB(210, 200, 225)

static GuideEntry g_dyn[16];
static int g_dyn_n = 0;
static int V0, V1;
static int WRAP;

void guide_register(const char* app, const char* md) {
    if (!app || !md) return;
    for (int i = 0; i < g_dyn_n; i++) {
        if (!strcmp(g_dyn[i].app, app)) {
            g_dyn[i].md = md;
            return;
        }
    }
    if (g_dyn_n < 16) {
        g_dyn[g_dyn_n].app = app;
        g_dyn[g_dyn_n++].md = md;
    }
}

static const char* find(const char* name) {
    if (name) {
        for (int i = 0; i < g_dyn_n; i++) {
            if (!strcmp(g_dyn[i].app, name)) {
                return g_dyn[i].md;
            }
        }
        for (int i = 0; i < (int)(sizeof(g_guides) / sizeof(*g_guides)); i++) {
            if (!strcmp(g_guides[i].app, name)) {
                return g_guides[i].md;
            }
        }
    }
    return "# what the beep?\nThe developer has not\nprovided a guide for \nthis Pebble.";
}

static const uint8 CR[8] = { 5, 3, 2, 1, 1, 0, 0, 0 };
static int inset(int i, int h) { return i < 8 ? CR[i] : (i >= h - 8 ? CR[h - 1 - i] : 0); }

static void rr(int x, int y, int w, int h, uint32 c) {
    for (int i = 0; i < h; i++) { int n = inset(i, h); rect(x + n, y + i, w - 2 * n, 1, c); }
}

static void body(int x, int y, int w, int h) {
    const uint32 c = RGB(205, 183, 218);
    const uint32 gl = RGBA(255, 255, 255, 40);
    int gh = h * 45 / 100;

    if (h > 16) {
        rect(x, y + 8, w, h - 16, c);
        int gm = (gh < h - 8 ? gh : h - 8) - 8;
        if (gm > 0) rect(x, y + 8, w, gm, gl);
    }

    for (int i = 0; i < h; i++) {
        if (h > 16 && i == 8) i = h - 8;
        int n = inset(i, h);
        rect(x + n, y + i, w - 2 * n, 1, c);
        if (i < gh) rect(x + n, y + i, w - 2 * n, 1, gl);
    }
}

static void put(const char* s, int x, int y, uint32 c, BOOL b) {
    text(s, x + 1, y + 1, G_TXT_SH, FONT_KALNIA, b);
    text(s, x, y, c, FONT_KALNIA, b);
}

static int md_pass(const char* md, int x, int y, BOOL draw, int* mw) {
    const FontInfo* f = get_font_info(FONT_KALNIA);
    int adv = f->width + 1, lh = f->height + 4, y0 = y;

    for (const char* s = md; *s; ) {
        int n = 0, m, ind = 0;
        while (s[n] && s[n] != '\n') n++;
        const char* t = s;
        BOOL head = FALSE, dim = FALSE, bold;
        m = n;
        if (n >= 2 && t[1] == ' ' && (t[0] == '#' || t[0] == '-' || t[0] == '>')) {
            head = t[0] == '#'; dim = t[0] == '>'; ind = t[0] == '-' ? 10 : 0;
            t += 2; m -= 2;
        }
        int cols = WRAP > 0 ? (WRAP - ind) / adv : 9999;
        if (cols < 1) cols = 1;
        bold = head;

        if (n == 0) y += lh / 2;
        else for (int i0 = 0; ; ) {
            int e = i0, vc = 0, sp = -1, next;
            for (; e < m; e++) {
                if (t[e] == '*' && e + 1 < m && t[e + 1] == '*') { e++; continue; }
                if (vc >= cols) break;
                if (t[e] == ' ') sp = e;
                vc++;
            }
            next = e;
            if (e < m && t[e] == ' ') next = e + 1;
            else if (e < m && sp > i0) { e = sp; next = sp + 1; }

            BOOL vis = draw && y + lh > V0 && y < V1;
            if (vis && ind && i0 == 0) rect(x, y + f->height / 2 - 1, 4, 4, G_ACCENT);
            
            #define SEG_MAX 255
            int cols = WRAP > 0 ? (WRAP - ind) / adv : 9999;
            if (cols < 1) cols = 1;
            if (cols > SEG_MAX) cols = SEG_MAX;

            char seg[SEG_MAX + 1];
            int sl = 0, w = 0, cx = x + ind;
            for (int i = i0; i <= e; i++) {
                BOOL mk = i < e && t[i] == '*' && i + 1 < e && t[i + 1] == '*';
                if (i == e || mk) {
                    if (sl) {
                        seg[sl] = '\0';
                        if (vis) put(seg, cx, y, dim ? G_DIM : (bold && !head ? G_KEY : G_TEXT), bold);
                        cx += sl * adv; w += sl; sl = 0;
                    }
                    if (mk) { if (!head) bold = !bold; i++; }
                } else if (sl < SEG_MAX) seg[sl++] = t[i];
            }
            if (mw && ind + w * adv > *mw) *mw = ind + w * adv;

            y += lh;
            if (next >= m) break;
            i0 = next;
        }
        s += n;
        if (*s == '\n') s++;
    }
    return y - y0;
}

typedef struct { int x, y, w, h, vh, total, sb; const char* md; } Geo;

static Geo g_geo_cache;
static int g_geo_w = -1, g_geo_h = -1;
static Window* g_geo_win = NULL;

typedef struct { int cw, ch; const char* md; int w, h, vh, total, sb, wrap; } SizeCache;

#define SC_N 4
static SizeCache g_sc[SC_N];
static int g_sc_next = 0;

void guide_forget(const char* md) {
    if (!md) return;
    for (int i = 0; i < SC_N; i++)
        if (g_sc[i].md == md) g_sc[i].md = NULL;
}

static BOOL geom(Window* win, Geo* g) {
    if (!win || !get_font_info(FONT_KALNIA)) return FALSE;
    int cx = win->x + WIN_BORDER, cy = win->y + TITLEBAR_H + WIN_BORDER;
    int cw = win->width - 2 * WIN_BORDER, ch = win->height - TITLEBAR_H - WIN_BORDER;
    if (cw < 100 || ch < 60) return FALSE;

    Process* p = get_process(win->pid);
    g->md = p && p->is_pebble
        ? (p->pebble_guide ? p->pebble_guide : find(NULL))
        : find(p ? p->name : NULL);

    SizeCache* c = NULL;
    for (int i = 0; i < SC_N; i++)
        if (g_sc[i].md == g->md && g_sc[i].cw == cw && g_sc[i].ch == ch) { c = &g_sc[i]; break; }

    if (!c) {
        c = &g_sc[g_sc_next++ % SC_N];
        c->cw = cw; c->ch = ch; c->md = g->md;

        int mw = 0;
        c->wrap = cw * 92 / 100 - 2 * PAD - (SB_W + 6);
        WRAP = c->wrap;
        c->total = md_pass(g->md, 0, 0, FALSE, &mw);

        c->h = c->total + 2 * PAD;
        if (c->h > ch * 80 / 100) c->h = ch * 80 / 100;
        c->vh = c->h - 2 * PAD;
        c->sb = c->total > c->vh ? SB_W + 6 : 0;

        c->w = mw + 2 * PAD + c->sb;
        if (c->w < 140) c->w = 140;
        if (c->w > cw * 80 / 100) c->w = cw * 80 / 100;
    }

    WRAP = c->wrap;
    g->w = c->w; g->h = c->h; g->vh = c->vh; g->total = c->total; g->sb = c->sb;

    g->x = cx + (cw - g->w) / 2;
    g->y = cy + (ch - g->h) / 2;
    return TRUE;
}

static void thumb(const Window* win, const Geo* g, int* top, int* th, int* max) {
    *max = g->total - g->vh;
    if (*max < 0) *max = 0;
    *th = g->vh * g->vh / g->total;
    if (*th < 16) *th = 16;
    *top = g->y + PAD + (*max ? win->guide_scroll * (g->vh - *th) / *max : 0);
}

static BOOL inside(const Geo* g, int mx, int my) {
    return mx >= g->x && mx < g->x + g->w && my >= g->y && my < g->y + g->h;
}

static void scroll_to(Window* win, const Geo* g, int my, int grab) {
    int top, th, max;
    thumb(win, g, &top, &th, &max);
    int span = g->vh - th;
    int s = span > 0 ? (my - grab - (g->y + PAD)) * max / span : 0;
    win->guide_scroll = s < 0 ? 0 : (s > max ? max : s);
    is_dirty(TRUE);
}

void guide_draw(Window* win) {
    Geo g;
    if (!geom(win, &g)) return;
    int x = g.x, y = g.y, w = g.w, h = g.h;

    rr(x - 2, y + 2, w + 4, h + 4, G_SH1);
    rr(x, y + 4, w, h + 1, G_SH2);
    rr(x, y, w, h, G_EDGE);
    rr(x + 1, y + 1, w - 2, h - 2, G_EDGE_LT);
    body(x + 2, y + 2, w - 4, h - 4);

    int max = g.total - g.vh;
    if (max < 0) max = 0;
    if (win->guide_scroll > max) win->guide_scroll = max;

    V0 = y + PAD;
    V1 = V0 + g.vh;
    set_clip(x + 2, V0, w - 4 - g.sb, g.vh);
    md_pass(g.md, x + PAD, V0 - win->guide_scroll, TRUE, NULL);
    reset_clip();

    if (g.sb) {
        int sx = x + w - SB_W - 5, tt, th;
        thumb(win, &g, &tt, &th, &max);
        rect(sx, V0, SB_W, g.vh, RGBA(50, 40, 80, 40));
        rect(sx + 1, tt, SB_W - 2, th, G_ACCENT);
        rect(sx + 1, tt, SB_W - 2, 1, G_EDGE_LT);
    }
}

BOOL guide_scroll(Window* win, int mx, int my, int delta) {
    Geo g;
    if (!win || !win->guide_open || !geom(win, &g) || !inside(&g, mx, my)) {
        return FALSE;
    }

    int max = g.total - g.vh;
    if (max < 0) max = 0;
    int s = win->guide_scroll + (delta > 0 ? 1 : -1) * 2 * (get_font_info(FONT_KALNIA)->height + 4);
    win->guide_scroll = s < 0 ? 0 : (s > max ? max : s);
    is_dirty(TRUE);
    return TRUE;
}

BOOL guide_mouse(Window* win, int mx, int my, BOOL down, BOOL was_down) {
    static Window* drag = NULL;
    static int grab = 0;
    static BOOL owned = FALSE;
    Geo g;

    if (drag) {
        if (!down || !drag->guide_open || !geom(drag, &g)) { drag = NULL; owned = FALSE; return TRUE; }
        scroll_to(drag, &g, my, grab);
        return TRUE;
    }
    if (owned) {
        if (!down) owned = FALSE;
        return TRUE;
    }

    if (!win || !win->guide_open || !geom(win, &g) || !inside(&g, mx, my)) {
        return FALSE;
    }
    if (!down) return TRUE;
    if (was_down) return FALSE;

    owned = TRUE;
    focus_win(win);
    is_dirty(TRUE);

    if (g.sb && mx >= g.x + g.w - SB_W - 8) {
        int top, th, max;
        thumb(win, &g, &top, &th, &max);
        grab = (my >= top && my < top + th) ? my - top : th / 2;
        drag = win;
        scroll_to(win, &g, my, grab);
    }
    return TRUE;
}