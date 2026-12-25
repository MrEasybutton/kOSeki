#include "apps/DOOM.h"
#include "procsys.h"
#include "gui.h"
#include "string.h"
#include "graphics.h"
#include "vesa.h"
#include "console.h"
#include "kmath.h"
#include "keyboard.h"
#include "serial.h"
#include "bmp.h"
#include "kheap.h"
#include "texture_cache.h"
#include "utils.h"
#include "ac97.h"

#define COLOR_PRIMARY RGB(32, 18, 42)
#define COLOR_SECONDARY RGB(16, 6, 36)
#define COLOR_ACCENT RGB(217, 193, 150)

#define ENEMY_COLOR_PRIMARY RGB(250, 248, 252)
#define ENEMY_COLOR_SECONDARY RGB(20, 14, 22)
#define ENEMY_COLOR_ACCENT RGB(20, 20, 20)

#define PLAYER_PROJ_COLOR_PRIMARY RGB(230, 122, 181)
#define PLAYER_PROJ_COLOR_SECONDARY RGB(214, 4, 165)
#define PLAYER_PROJ_COLOR_ACCENT RGB(220, 24, 24)

#define ENEMY_PROJ_COLOR_PRIMARY RGB(12, 4, 20)
#define ENEMY_PROJ_COLOR_SECONDARY RGB(40, 20, 60)
#define ENEMY_PROJ_COLOR_ACCENT RGB(120, 80, 160)

#define CAM_H 0.55f
#define MAX_ENEMIES 24
#define MAX_PROJECTILES 48
#define THISTHATUNLOCK 16
#define MELT_SLICE_WIDTH 4

extern uint32 timer_ticks;

typedef enum {
    TEX_TYPE_BMP,
    TEX_TYPE_PNG,
    TEX_TYPE_PROCEDURAL
} DoomTextureType;

typedef struct {
    float x, y;
    float vx, vy;
    int active;
    float lifetime;
    int is_player_bullet;
} Projectile;

typedef struct {
    float x, y;
    int active;
    float shoot_timer;
    float move_timer;
    int is_dying;
    float die_timer;
} Enemy;

typedef struct {
    const char* identifier;
    DoomTextureType type;
    const uint8 (*pattern)[PROC_TEX_WIDTH];
} DoomTextureDef;

static const DoomTextureDef DOOM_TEXTURES_DEFS[] = {
    { "/SYSTEM/doom_splash.bmp", TEX_TYPE_BMP, NULL },
    { "/SYSTEM/doom/hand1.png", TEX_TYPE_PNG, NULL },
    { "/SYSTEM/doom/hand2.png", TEX_TYPE_PNG, NULL },
    { "wall", TEX_TYPE_PROCEDURAL, PROC_TEX_WALL_PATTERN },
    { "window", TEX_TYPE_PROCEDURAL, PROC_TEX_WINDOW_PATTERN },
    { "table", TEX_TYPE_PROCEDURAL, PROC_TEX_TABLE_PATTERN },
    { "enemy", TEX_TYPE_PROCEDURAL, PROC_TEX_NOVELITE },
    { "inkblot", TEX_TYPE_PROCEDURAL, PROC_TEX_NOVELITE_INKBLOT },
    { "player_bullet", TEX_TYPE_PROCEDURAL, PROC_TEX_PLAYER_BULLET }
};

#define COUNT(a) (sizeof(a) / sizeof(*(a)))
#define NUM_DOOM_TEXTURES COUNT(DOOM_TEXTURES_DEFS)

#define CR(c) (((c) >> 16) & 0xFF)
#define CG(c) (((c) >> 8) & 0xFF)
#define CB(c) ((c) & 0xFF)
    
static void doomsplash(int cx, int cy, int cw, int ch, Bitmap* splash_texture);

typedef enum {
    TEX_SPLASH = 0,
    TEX_HAND_IDLE = 1,
    TEX_HAND_SHOOT = 2,
    TEX_WALL = 3,
    TEX_WINDOW = 4,
    TEX_TABLE = 5,
    TEX_ENEMY = 6,
    TEX_ENEMY_PROJECTILE = 7,
    TEX_PLAYER_PROJECTILE = 8,
} DoomTextureID;

typedef struct {
    const char* name;
    const char* text;
} Dialog;

typedef struct {
    const char* name;
    const char* icon_path;
} Sprite;

static const Sprite SPRITES[] = {
    { "RAORA",  "SYSTEM/rao-ic.bmp" },
    { "SHIORI", "SYSTEM/nov-ic.bmp" },
};

static const char* dialog_icon(const Dialog* d) {
    for (size_t i = 0; i < COUNT(SPRITES); i++)
        if (strcmp(d->name, SPRITES[i].name) == 0) return SPRITES[i].icon_path;
    return NULL;
}

typedef struct {
    float player_x;
    float player_y;
    float player_a;
    int game_started;
    int player_moving;
    float hand_bob_phase;
    float hand_shoot_timer;
    
    Enemy enemies[MAX_ENEMIES];
    Projectile projectiles[MAX_PROJECTILES];
    
    Bitmap* textures[NUM_DOOM_TEXTURES];
    
    int health;
    float hurt_timer;
    int enemies_killed;
    
    int black_hole_unlocked;
    int black_hole_active;
    float black_hole_x;
    float black_hole_y;
    float black_hole_timer;
    float black_hole_radius;
    int music_handle;

    int melt_active;
    int* melt_offsets;
    uint32* melt_buffer;
    int melt_cw, melt_ch;

    int dialog_active;
    int current_dialog_idx;
    Bitmap* dialog_speaker;

    int current_level;
    const Dialog* current_dialog_ptr;
    int current_dialog_count;

    int flash_active;
    float flash_timer;
    int flash_stage;
} DoomGameState;

static const Dialog PRE_GAME_DIALOGS[] = {
    { "RAORA", "Stop right there, Archiver!" },
    { "SHIORI", "Oh? You're approaching me?" },
    { "RAORA", "I can't beat the pasta \nout of you without getting \ncloser." },
    { "SHIORI", "Oh ho!" },
    { "SHIORI", "Then come as close as \nyou'd like." }
};

static const Dialog STAGE2_DIALOGS[] = {
    { "SHIORI", "Impressive..." },
    { "RAORA", "Don't put your monocled \ngoons..." },
    { "RAORA", "Against my GOD EYES!" },
    { "SHIORI", "Confident, are we?" },
    { "SHIORI", "Ha! The others will be here \nsoon, anyway..." }
};

static const Dialog ABSOLUTECINEMA[] = {
    { "SHIORI", "I see you've defeated \nmy MONSTERS AND MEN..." },
    { "RAORA", "(...say that again.)" },
    { "SHIORI", "No matter! Oh, what's that \nnoise?" },
    { "SHIORI", "Seems the rest of Advent \nhave arrived!" },
    { "RAORA", "Then I'll beat you all!" },
    { "RAORA", "and if you don't surrender \nto Justice..." },
    { "RAORA", "I'll bring you ALL to your" } // [TITLE CARD lmao]
};

#define DECL_CONTENT_RECT(win) \
    int cx = (win)->x + WIN_BORDER; \
    int cy = (win)->y + TITLEBAR_H + WIN_BORDER; \
    int cw = (win)->width - (2 * WIN_BORDER); \
    int ch = (win)->height - TITLEBAR_H - (2 * WIN_BORDER)

#define WIN_BORDER 2
#define TITLEBAR_H 20
#define START_X 2.0f
#define START_Y 3.0f

#define MAP_WIDTH 24
#define MAP_HEIGHT 24

int stage1[MAP_WIDTH][MAP_HEIGHT] = {
    {2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2},
    {2,0,0,0,0,2,2,2,2,2,2,2,2,2,2,2,2,2,2,0,0,0,0,2},
    {2,0,0,0,0,6,2,0,0,0,0,0,0,0,0,0,0,2,7,0,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
    {2,2,2,4,2,2,0,0,9,2,0,0,0,0,2,8,0,0,2,2,4,2,2,2},
    {2,7,0,0,0,0,0,0,2,5,0,0,0,0,5,2,0,0,0,0,0,0,6,2},
    {2,0,0,0,0,0,0,0,2,5,0,0,0,0,5,2,0,0,0,0,0,0,0,2},
    {2,0,0,0,0,0,0,0,6,2,2,0,0,2,2,7,0,0,0,0,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
    {2,8,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,9,2},
    {2,2,2,4,2,2,0,0,2,2,2,0,0,2,2,2,0,0,2,2,4,2,2,2},
    {2,7,0,0,0,0,0,0,6,2,0,0,0,0,2,7,0,0,0,0,0,0,6,2},
    {2,0,0,0,0,0,0,0,0,4,0,0,0,0,4,0,0,0,0,0,0,0,0,2},
    {2,0,0,0,2,2,0,0,0,4,0,0,0,0,4,0,0,0,2,2,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,4,0,0,0,0,4,0,0,0,0,0,0,0,0,2},
    {2,8,0,0,0,0,0,0,9,2,0,0,0,0,2,8,0,0,0,0,0,0,9,2},
    {2,2,2,2,2,2,2,2,2,2,2,0,0,2,2,2,2,2,2,2,2,2,2,2},
    {2,7,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,6,2},
    {2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
    {2,0,0,0,0,0,0,0,9,2,8,0,0,9,2,8,0,0,0,0,0,0,0,2},
    {2,8,0,0,0,0,0,0,2,2,2,0,0,2,2,2,0,0,0,0,0,0,9,2},
    {2,2,2,2,2,2,2,2,2,2,2,4,4,2,2,2,2,2,2,2,2,2,2,2},
};

int stage2[MAP_WIDTH][MAP_HEIGHT] = {
    {2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2},
    {2,0,0,0,2,2,2,0,0,0,0,0,0,0,0,0,0,2,2,2,0,0,0,2},
    {2,0,0,0,6,2,7,0,0,0,0,0,0,0,0,0,0,6,2,7,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,0,2,4,4,2,0,0,0,0,0,0,0,0,0,2},
    {2,2,2,2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,2,2,2,2},
    {2,7,0,6,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,7,0,6,2},
    {2,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,2},
    {2,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,2},
    {2,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,9,2,0,0,2,8,0,0,0,0,0,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,2,0,0,0,0,2,0,0,0,0,0,0,0,0,2},
    {2,0,0,0,0,0,0,0,0,2,0,0,0,0,2,0,0,0,0,0,0,0,0,2},
    {2,0,2,2,2,4,4,2,2,7,0,0,0,0,6,2,2,4,4,2,2,2,0,2},
    {2,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,2},
    {2,0,2,0,9,2,2,2,2,2,0,0,0,0,2,2,2,2,2,8,0,2,0,2},
    {2,0,4,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,4,0,2},
    {2,0,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,4,0,2},
    {2,0,4,0,0,0,0,0,0,0,2,0,0,2,0,0,0,0,0,0,0,4,0,2},
    {2,0,4,0,0,0,0,0,2,2,7,0,0,6,2,2,0,0,0,0,0,4,0,2},
    {2,0,4,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,0,4,0,2},
    {2,0,2,0,6,2,2,2,0,0,2,0,0,2,0,0,2,2,2,7,0,2,0,2},
    {2,0,2,0,0,0,0,0,0,0,2,0,0,2,0,0,0,0,0,0,0,2,0,2},
    {2,2,2,2,2,2,2,2,4,4,2,4,4,2,4,4,2,2,2,2,2,2,2,2},
};

static void stop_music(DoomGameState* game) {
    if (game->music_handle != -1) {
        ac97_stop_voice(game->music_handle);
        game->music_handle = -1;
    }
}

static void reset_to_title(DoomGameState* game) {
    game->game_started = 0;
    game->player_x = START_X;
    game->player_y = START_Y;
    game->player_a = 0.0f;
    stop_music(game);
    for (int i = 0; i < MAX_PROJECTILES; i++) game->projectiles[i].active = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) game->enemies[i].active = 0;
}

static int spawn_proj(DoomGameState* game, float x, float y, float vx, float vy, float lifetime, int is_player) {
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        Projectile* p = &game->projectiles[i];
        if (p->active) continue;
        p->x = x;
        p->y = y;
        p->vx = vx;
        p->vy = vy;
        p->active = 1;
        p->lifetime = lifetime;
        p->is_player_bullet = is_player;
        return 1;
    }
    return 0;
}

static int project_to_view(float dx, float dy, float player_a, float* dist, float* angle_diff) {
    *dist = sqrt(dx * dx + dy * dy);
    if (*dist < 0.1f || *dist > 20.0f) return 0;

    float a = atan2(dy, dx) * 180.0f / 3.14159f;
    a -= player_a;
    while (a > 180) a -= 360;
    while (a < -180) a += 360;
    *angle_diff = a;
    return !(a < -36.0f || a > 36.0f);
}

// ts only exists because the actual bitmap texturing crashed the OS early-on and i cba to fix it
Bitmap* draw_p_bmp(const uint8 pattern[PROC_TEX_HEIGHT][PROC_TEX_WIDTH], uint32 color1, uint32 color2, uint32 color3, uint8 tp_idx) {
    Bitmap* bmp = (Bitmap*)kmalloc(sizeof(Bitmap));
    if (!bmp) {
        kprint("PROC_TEX: Failed to allocate Bitmap struct\n");
        return NULL;
    }

    bmp->width = PROC_TEX_WIDTH;
    bmp->height = PROC_TEX_HEIGHT;
    bmp->data = (uint32*)kmalloc(bmp->width * bmp->height * sizeof(uint32));
    if (!bmp->data) {
        kprint("PROC_TEX: Failed to allocate pixel data\n");
        kfree(bmp);
        return NULL;
    }

    const uint32 pal[4] = { RGB(0, 0, 0), color1, color2, color3 };
    for (int y = 0; y < PROC_TEX_HEIGHT; y++) {
        for (int x = 0; x < PROC_TEX_WIDTH; x++) {
            uint8 v = pattern[y][x];
            bmp->data[y * bmp->width + x] =
                (v == tp_idx) ? RGB(255, 255, 255) : (v < 4) ? pal[v] : RGB(0, 0, 0);
        }
    }

    kprint("PROC_TEX: procBMP done\n");
    return bmp;
}

static inline int (*get_map(DoomGameState* game))[MAP_HEIGHT] {
    return (game->current_level == 1) ? stage2 : stage1;
}

static int map_position_is_open(int (*map)[MAP_HEIGHT], float x, float y) {
    if (x < 0.0f || y < 0.0f || x >= MAP_WIDTH || y >= MAP_HEIGHT) return 0;
    return map[(int)x][(int)y] == 0;
}

void init_enemies(DoomGameState* game) {
    int (*map)[MAP_HEIGHT] = get_map(game);
    int spawn_cells[MAP_WIDTH * MAP_HEIGHT];
    int spawn_count = 0;
    const float min_distance_sq = 6.0f * 6.0f;

    for (int x = 0; x < MAP_WIDTH; x++) {
        for (int y = 0; y < MAP_HEIGHT; y++) {
            if (map[x][y] != 0) continue;

            float dx = ((float)x + 0.5f) - START_X;
            float dy = ((float)y + 0.5f) - START_Y;
            if (dx * dx + dy * dy < min_distance_sq) continue;

            spawn_cells[spawn_count++] = x * MAP_HEIGHT + y;
        }
    }

    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy* e = &game->enemies[i];
        if (spawn_count == 0) {
            e->active = 0;
            continue;
        }

        int index = (int)(randf() * spawn_count);
        if (index >= spawn_count) index = spawn_count - 1;

        int cell = spawn_cells[index];
        spawn_cells[index] = spawn_cells[--spawn_count];

        e->x = (float)(cell / MAP_HEIGHT) + 0.5f;
        e->y = (float)(cell % MAP_HEIGHT) + 0.5f;
        e->active = 1;
        e->is_dying = 0;
        e->die_timer = 0;
        e->shoot_timer = randf() * 3.0f;
        e->move_timer = randf() * 0.5f;
    }
}

void update_enemies(DoomGameState* game, float dt) {
    int (*map)[MAP_HEIGHT] = get_map(game);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy* e = &game->enemies[i];
        if (!e->active) continue;

        if (e->is_dying) {
            e->die_timer -= dt;
            if (e->die_timer <= 0) e->active = 0;
            continue;
        }

        e->shoot_timer -= dt;
        e->move_timer -= dt;

        if (e->shoot_timer <= 0) {
            float dx = game->player_x - e->x;
            float dy = game->player_y - e->y;
            float dist = sqrt(dx * dx + dy * dy);

            if (dist > 0.1f && dist < 15.0f)
                spawn_proj(game, e->x, e->y, (dx / dist) * 0.05f, (dy / dist) * 0.05f, 7.5f, 0);

            e->shoot_timer = 3.0f + randf() * 5.0f;
        }

        if (e->move_timer <= 0) {
            float dx = game->player_x - e->x;
            float dy = game->player_y - e->y;
            float dist = sqrt(dx * dx + dy * dy);

            float move_x = 0, move_y = 0, jitter = 0.2f;
            if (dist > 2.0f && dist < 32.0f) { //chasing
                move_x = (dx / dist) * 0.42f;
                move_y = (dy / dist) * 0.42f;
                jitter = 0.12f;
            }
            float angle = randf() * 360.0f;
            move_x += cos_deg(angle) * jitter;
            move_y += sin_deg(angle) * jitter;

            if (map_position_is_open(map, e->x + move_x, e->y)) e->x += move_x;
            if (map_position_is_open(map, e->x, e->y + move_y)) e->y += move_y;

            e->move_timer = 2.0f + randf() * 1.0f;
        }
    }
}

static int hit_diag(int (*map)[MAP_HEIGHT], float start_x, float start_y, float end_x, float end_y) {
    int min_x = (int)floor((start_x < end_x) ? start_x : end_x);
    int max_x = (int)floor((start_x > end_x) ? start_x : end_x);
    int min_y = (int)floor((start_y < end_y) ? start_y : end_y);
    int max_y = (int)floor((start_y > end_y) ? start_y : end_y);

    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    if (max_x >= MAP_WIDTH) max_x = MAP_WIDTH - 1;
    if (max_y >= MAP_HEIGHT) max_y = MAP_HEIGHT - 1;

    float move_dx = end_x - start_x;
    float move_dy = end_y - start_y;

    for (int x = min_x; x <= max_x; x++) {
        for (int y = min_y; y <= max_y; y++) {
            int tile = map[x][y];
            if (tile < 6 || tile > 9) continue;

            int flip = (tile == 7 || tile == 9);
            float wall_start_x = (float)(x + flip);
            float wall_start_y = (float)y;
            float wall_dx = flip ? -1.0f : 1.0f;
            float wall_dy = 1.0f;
            float offset_x = wall_start_x - start_x;
            float offset_y = wall_start_y - start_y;
            float denom = move_dx * wall_dy - move_dy * wall_dx;

            if (fabs(denom) > 0.00001f) {
                float move_t = (offset_x * wall_dy - offset_y * wall_dx) / denom;
                float wall_t = (offset_x * move_dy - offset_y * move_dx) / denom;
                if (move_t >= 0.0f && move_t <= 1.0f &&
                    wall_t >= 0.0f && wall_t <= 1.0f) {
                    return 1;
                }
            } else if (fabs(offset_x * move_dy - offset_y * move_dx) <= 0.00001f) {
                float move_length_sq = move_dx * move_dx + move_dy * move_dy;
                if (move_length_sq > 0.0f) {
                    float wall_t0 = (offset_x * move_dx + offset_y * move_dy) / move_length_sq;
                    float wall_t1 = wall_t0 +
                        (wall_dx * move_dx + wall_dy * move_dy) / move_length_sq;
                    if ((wall_t0 >= 0.0f && wall_t0 <= 1.0f) ||
                        (wall_t1 >= 0.0f && wall_t1 <= 1.0f) ||
                        (wall_t0 < 0.0f && wall_t1 > 1.0f) ||
                        (wall_t1 < 0.0f && wall_t0 > 1.0f)) {
                        return 1;
                    }
                }
            }
        }
    }

    return 0;
}

static int movement_blocked_by_map(int (*map)[MAP_HEIGHT],
                                   float start_x, float start_y,
                                   float end_x, float end_y) {
    int map_x = (int)end_x;
    int map_y = (int)end_y;
    if (map_x < 0 || map_x >= MAP_WIDTH || map_y < 0 || map_y >= MAP_HEIGHT) {
        return 1;
    }

    int tile = map[map_x][map_y];
    if (tile != 0 && tile != 5 && (tile < 6 || tile > 9)) return 1;

    return hit_diag(map, start_x, start_y, end_x, end_y);
}

static int ray_hit_diag(int tile, int map_x, int map_y,
                                  float origin_x, float origin_y,
                                  float ray_dx, float ray_dy,
                                  float* hit_dist, float* hit_coord) {
    if (tile < 6 || tile > 9) return 0;

    int flip = (tile == 7 || tile == 9);
    int mirrored = (tile == 8 || tile == 9);
    float p1x = (float)(map_x + flip);
    float p1y = (float)map_y;
    float seg_dx = flip ? -1.0f : 1.0f;
    float seg_dy = 1.0f;
    float denom = ray_dx * seg_dy - ray_dy * seg_dx;
    if (fabs(denom) <= 0.00001f) return 0;

    float ox = p1x - origin_x;
    float oy = p1y - origin_y;
    float t = (ox * seg_dy - oy * seg_dx) / denom;
    float s = (ox * ray_dy - oy * ray_dx) / denom;
    if (t <= 0.0f || s < 0.0f || s > 1.0f) return 0;

    *hit_dist = t;
    *hit_coord = mirrored ? (1.0f - s) : s;
    return 1;
}

void update_projectiles(DoomGameState* game, float dt) {
    int (*map)[MAP_HEIGHT] = get_map(game);
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        if (!game->projectiles[i].active) continue;
        
        Projectile* p = &game->projectiles[i];
        p->lifetime -= dt;
        
        if (p->lifetime <= 0) {
            p->active = 0;
            continue;
        }
        
        float previous_x = p->x;
        float previous_y = p->y;
        p->x += p->vx;
        p->y += p->vy;

        if (movement_blocked_by_map(map, previous_x, previous_y, p->x, p->y)) {
            p->active = 0;
            continue;
        }

        if (p->is_player_bullet) {
            for (int j = 0; j < MAX_ENEMIES; j++) {
                if (!game->enemies[j].active || game->enemies[j].is_dying) continue;
                
                float dx = game->enemies[j].x - p->x;
                float dy = game->enemies[j].y - p->y;
                if (dx * dx + dy * dy < 0.4f * 0.4f) {
                    game->enemies[j].is_dying = 1;
                    game->enemies[j].die_timer = 0.5f;
                    game->enemies_killed++;
                    
                    if (game->enemies_killed >= THISTHATUNLOCK && !game->black_hole_unlocked) {
                        game->black_hole_unlocked = 1;
                    }
                    
                    p->active = 0;
                    break;
                }
            }
        } else {
            float dx = game->player_x - p->x;
            float dy = game->player_y - p->y;
            if (dx * dx + dy * dy < 0.3f * 0.3f) {
                game->health -= 20;
                game->hurt_timer = 0.2f;
                p->active = 0;
            }
        }
    }
}

void setup_stage(DoomGameState* game, int level) {
    game->current_level = level;
    game->player_x = START_X;
    game->player_y = START_Y;
    game->player_a = 0.0f;
    game->health = 100;
    game->hurt_timer = 0;
    game->enemies_killed = 0;
    game->black_hole_unlocked = 0;
    game->black_hole_active = 0;

    init_enemies(game);

    game->dialog_active = 1;
    game->current_dialog_idx = 0;
    if (level == 0) {
        game->current_dialog_ptr = PRE_GAME_DIALOGS;
        game->current_dialog_count = COUNT(PRE_GAME_DIALOGS);
    } else {
        game->current_dialog_ptr = STAGE2_DIALOGS;
        game->current_dialog_count = COUNT(STAGE2_DIALOGS);
    }
    
    game->dialog_speaker = texcache_get(dialog_icon(&game->current_dialog_ptr[0]));
}

void start_flash(DoomGameState* game, int next_level) {
    game->flash_active = 1;
    game->flash_timer = 0.5f;
    game->flash_stage = next_level;
}

void start_melt(Window* win, DoomGameState* game) {
    DECL_CONTENT_RECT(win);

    int num_slices = (cw + MELT_SLICE_WIDTH - 1) / MELT_SLICE_WIDTH;
    if (game->melt_offsets) kfree(game->melt_offsets);
    if (game->melt_buffer) kfree(game->melt_buffer);

    game->melt_offsets = (int*)kmalloc(num_slices * sizeof(int));
    game->melt_buffer = (uint32*)kmalloc(cw * ch * sizeof(uint32));

    if (!game->melt_offsets || !game->melt_buffer) {
        if (game->melt_offsets) kfree(game->melt_offsets);
        if (game->melt_buffer) kfree(game->melt_buffer);
        game->melt_offsets = NULL;
        game->melt_buffer = NULL;
        game->melt_active = 0;
        return;
    }

    game->melt_active = 1;
    game->melt_cw = cw;
    game->melt_ch = ch;

    for (int y = 0; y < ch; y++) {
        for (int x = 0; x < cw; x++) {
            game->melt_buffer[y * cw + x] = g_back_buffer[(cy + y) * g_width + (cx + x)];
        }
    }
    for (int i = 0; i < num_slices; i++) {
        game->melt_offsets[i] = -(int)(randf() * 140);
    }
}

void update_black_hole(DoomGameState* game, float dt) {
    if (!game->black_hole_active) return;
    
    game->black_hole_timer -= dt;
    game->black_hole_radius += dt * 4.0f;
    
    if (game->black_hole_timer <= 0) {
        game->black_hole_active = 0;
        return;
    }
    
    float player_dx = game->black_hole_x - game->player_x;
    float player_dy = game->black_hole_y - game->player_y;
    float player_dist = sqrt(player_dx * player_dx + player_dy * player_dy);
    
    if (player_dist < game->black_hole_radius) {
        game->black_hole_active = 0;
        reset_to_title(game);
        return;
    } else if (player_dist < game->black_hole_radius + 18.0f) {
        float pull_strength = 0.12f; 
        game->player_x += (player_dx / player_dist) * pull_strength;
        game->player_y += (player_dy / player_dist) * pull_strength;
    }
    
    int enemies_remaining = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        if (!game->enemies[i].active || game->enemies[i].is_dying) continue;
        enemies_remaining++;
        
        float dx = game->black_hole_x - game->enemies[i].x;
        float dy = game->black_hole_y - game->enemies[i].y;
        float dist = sqrt(dx * dx + dy * dy);
        
        if (dist < game->black_hole_radius) {
            game->enemies[i].is_dying = 1;
            game->enemies[i].die_timer = 0.2f;
            game->enemies_killed++;
            enemies_remaining--;
        } else if (dist < game->black_hole_radius + 18.0f) {
            float pull_strength = 0.67f;
            game->enemies[i].x += (dx / dist) * pull_strength;
            game->enemies[i].y += (dy / dist) * pull_strength;
        }
    }

    if (enemies_remaining == 0) {
        game->black_hole_active = 0;
        if (game->current_level == 0) {
            start_flash(game, 1);
        } else {
            game->dialog_active = 1;
            game->current_dialog_idx = 0;
            game->current_dialog_ptr = ABSOLUTECINEMA;
            game->current_dialog_count = COUNT(ABSOLUTECINEMA);
            
            if (game->dialog_speaker) {
                texcache_rel(dialog_icon(&game->current_dialog_ptr[0]));
            }
            game->dialog_speaker = texcache_get(dialog_icon(&game->current_dialog_ptr[0]));
        }
    }
}

void input_handler(Window* win, DoomGameState* game) {
    if (!game || !win) return;
    game->player_moving = 0;
    
    char scancode = kb_get_scancode_nb();

    //cheats!!
    if (kb_is_key_pressed(SCAN_CODE_KEY_LEFT_CTRL)) {
        if (scancode == SCAN_CODE_KEY_1) {
            start_flash(game, 0);
            return;
        }
        if (scancode == SCAN_CODE_KEY_2) {
            start_flash(game, 1);
            return;
        }
    }
    
    if (game->dialog_active) {
        if (game->current_dialog_ptr == ABSOLUTECINEMA) stop_music(game);
        if (scancode == SCAN_CODE_KEY_Z) {
            game->current_dialog_idx++;

            if (game->dialog_speaker) {
                texcache_rel(dialog_icon(&game->current_dialog_ptr[game->current_dialog_idx - 1]));
                game->dialog_speaker = NULL;
            }
            
            if (game->current_dialog_idx >= game->current_dialog_count) {
                game->dialog_active = 0;

                if (game->current_dialog_ptr == ABSOLUTECINEMA) {
                    game->game_started = 0;
                } else if (game->music_handle == -1) {
                    game->music_handle = ac97_play("/SYSTEM/doom_r.mp3");
                }
            } else game->dialog_speaker = texcache_get(dialog_icon(&game->current_dialog_ptr[game->current_dialog_idx]));
        }
    }

    if (!game->game_started && scancode == SCAN_CODE_KEY_E) {
        DECL_CONTENT_RECT(win);
        doomsplash(cx, cy, cw, ch, game->textures[TEX_SPLASH]);

        start_melt(win, game);
        setup_stage(game, 0);
        game->game_started = 1;
        game->hand_shoot_timer = 0.0f;
        return;
    }
    if (!game->game_started) return;

    BOOL key_w = kb_is_key_pressed(SCAN_CODE_KEY_W);
    BOOL key_a = kb_is_key_pressed(SCAN_CODE_KEY_A);
    BOOL key_s = kb_is_key_pressed(SCAN_CODE_KEY_S);
    BOOL key_d = kb_is_key_pressed(SCAN_CODE_KEY_D);

    float dx = 0.0f, dy = 0.0f;
    if (key_w) {
        dx = cos_deg(game->player_a) * 0.06f;
        dy = sin_deg(game->player_a) * 0.06f;
    }
    if (key_s) {
        dx = -cos_deg(game->player_a) * 0.06f;
        dy = -sin_deg(game->player_a) * 0.06f;
    }

    if (key_a) {
        game->player_a -= 2.8f;
        if (game->player_a < 0) game->player_a += 360;
    }
    
    if (key_d) {
        game->player_a += 2.8f;
        if (game->player_a > 360) game->player_a -= 360;
    }

    int (*map)[MAP_HEIGHT] = get_map(game);
    if (dx != 0 &&
        !movement_blocked_by_map(map, game->player_x, game->player_y,
                                game->player_x + dx, game->player_y)) {
        game->player_x += dx;
        game->player_moving = 1;
    }
    if (dy != 0 &&
        !movement_blocked_by_map(map, game->player_x, game->player_y,
                                game->player_x, game->player_y + dy)) {
        game->player_y += dy;
        game->player_moving = 1;
    }
    
    if (scancode == SCAN_CODE_KEY_E) {
        if (game->black_hole_unlocked && !game->black_hole_active) {
            game->black_hole_active = 1;
            game->black_hole_x = game->player_x + cos_deg(game->player_a) * 5.0f;
            game->black_hole_y = game->player_y + sin_deg(game->player_a) * 5.0f;
            game->black_hole_timer = 4.0f;
            game->black_hole_radius = 0.5f;
            game->black_hole_unlocked = 0;
        } else {
            float forward_x = cos_deg(game->player_a);
            float forward_y = sin_deg(game->player_a);
            if (spawn_proj(game, game->player_x + forward_x * 0.88f, game->player_y + forward_y * 0.88f,
                           forward_x * 0.2f, forward_y * 0.2f, 8.0f, 1))
                game->hand_shoot_timer = 0.35f;
        }
    }
}

#define FOG_TABLE_SIZE 256
static uint32 fog_table[FOG_TABLE_SIZE];
static int fog_table_initialized = 0;

void init_fog_table() {
    if (fog_table_initialized) return;
    for (int i = 0; i < FOG_TABLE_SIZE; i++) {
        float dist = (float)i * 20.0f / FOG_TABLE_SIZE;
        const float fog_scale = (FOG_TABLE_SIZE - 1) / 20.0f;
        int idx = (int)(dist * fog_scale);
        float f = 1.0f / expf(dist * 0.18f);
        fog_table[idx] = (uint32)(f * 255.0f);
    }
    fog_table_initialized = 1;
}

typedef struct {
    uint32 fog;
    uint32 inv;
    uint32 fog_base; // 40 * inv
} FogInfo;

static inline void get_fog_info(float dist, FogInfo* out) {
    int idx = (int)((dist / 20.0f) * (FOG_TABLE_SIZE - 1));
    if (idx >= FOG_TABLE_SIZE) idx = FOG_TABLE_SIZE - 1;
    if (idx < 0) idx = 0;
    out->fog = fog_table[idx];
    out->inv = 255 - out->fog;
    out->fog_base = 40 * out->inv;
}

static inline uint32 apply_fog_fast(uint32 color, const FogInfo* fi) {
    uint32 r = (CR(color) * fi->fog + fi->fog_base) >> 8;
    uint32 g = (CG(color) * fi->fog + fi->fog_base) >> 8;
    uint32 b = (CB(color) * fi->fog + fi->fog_base) >> 8;
    return RGB(r, g, b);
}

static inline uint32 apply_fog(uint32 color, float dist) {
    FogInfo fi;
    get_fog_info(dist, &fi);
    if (fi.fog == 255) return color;
    if (fi.fog == 0) return RGB(24, 24, 24);
    return apply_fog_fast(color, &fi);
}

void draw_dialog(int cx, int cy, int cw, int ch, DoomGameState* game) {
    if (!game->dialog_active) return;
    
    const Dialog* d = &game->current_dialog_ptr[game->current_dialog_idx];
    
    int db_h = 100;
    int db_y = cy + ch - db_h - 10;
    int db_x = cx + 10;
    int db_w = cw - 20;
    
    rect(db_x + 4, db_y + 4, db_w, db_h, RGBA(0, 0, 0, 100));
    rect(db_x, db_y, db_w, db_h, RGB(20, 15, 35));
    
    for (int i = 0; i < 2; i++) {
        line(db_x + i, db_y + i, db_x + db_w - 1 - i, db_y + i, RGB(150, 100, 255));
        line(db_x + i, db_y + db_h - 1 - i, db_x + db_w - 1 - i, db_y + db_h - 1 - i, RGB(150, 100, 255));
        line(db_x + i, db_y + i, db_x + i, db_y + db_h - 1 - i, RGB(150, 100, 255));
        line(db_x + db_w - 1 - i, db_y + i, db_x + db_w - 1 - i, db_y + db_h - 1 - i, RGB(150, 100, 255));
    }
    
    if (game->dialog_speaker) {
        int icon_size = 80;
        int ix = db_x + 10;
        int iy = db_y + (db_h - icon_size) / 2;
        
        Bitmap* icon = game->dialog_speaker;
        for (int y = 0; y < icon_size; y++) {
            for (int x = 0; x < icon_size; x++) {
                int src_x = (x * icon->width) / icon_size;
                int src_y = (y * icon->height) / icon_size;
                uint32 c = icon->data[src_y * icon->width + src_x];
                
                if (c != RGB(255, 255, 255)) {
                    g_back_buffer[(iy + y) * g_width + (ix + x)] = c;
                }
            }
        }
    }
    
    text(d->name, db_x + 100, db_y + 10, RGB(255, 200, 100), FONT_KALNIA, true);
    
    int ty = db_y + 35;
    char line_buf[128];
    int line_ptr = 0;
    const char* text_ptr = d->text;
    
    while (*text_ptr) {
        if (*text_ptr == '\n' || line_ptr >= 127) {
            line_buf[line_ptr] = '\0';
            text(line_buf, db_x + 100, ty, RGB(230, 220, 255), FONT_KALNIA, false);
            ty += 15; // nextline
            line_ptr = 0;
        } else {
            line_buf[line_ptr++] = *text_ptr;
        }
        text_ptr++;
    }
    if (line_ptr > 0) {
        line_buf[line_ptr] = '\0';
        text(line_buf, db_x + 100, ty, RGB(230, 220, 255), FONT_KALNIA, false);
    }
    
    text("[Z] NEXT", db_x + db_w - 96, db_y + db_h - 20, RGB(150, 150, 255), FONT_KALNIA, true);
}

static void doomsplash(int cx, int cy, int cw, int ch, Bitmap* splash_texture) {
    rect(cx, cy, cw, ch, RGB(20, 20, 30));
    
    if (splash_texture) {
        float scale = (cw * 0.6f / splash_texture->width < ch * 0.6f / splash_texture->height) ?
                      cw * 0.6f / splash_texture->width : ch * 0.6f / splash_texture->height;
        
        int sw = (int)(splash_texture->width * scale);
        int sh = (int)(splash_texture->height * scale);
        int sx = cx + (cw - sw) / 2;
        int sy = cy + (ch - sh) / 2 - 50;
        
        for (int y = 0; y < sh; y++) {
            for (int x = 0; x < sw; x++) {
                int src_x = (x * splash_texture->width) / sw;
                int src_y = (y * splash_texture->height) / sh;
                if (src_x >= splash_texture->width) src_x = splash_texture->width - 1;
                if (src_y >= splash_texture->height) src_y = splash_texture->height - 1;
                
                uint32 c = splash_texture->data[src_y * splash_texture->width + src_x];
                if (c != RGB(255, 255, 255)) {
                    pixel(sx + x, sy + y, c);
                }
            }
        }
    }
    
    text("< PRESS [E] TO PLAY >", cx + (cw - 245) / 2, cy + 205, 
         RGB(200, 200, 255), FONT_KALNIA, true);
}

static void crosshair(int cx, int cy, int cw, int ch) {
    int center_x = cx + cw / 2;
    int center_y = cy + ch / 2;
    int r = 6, gap = 3, w = 5;
    uint32 c = RGB(240, 120, 180);

    circle(center_x, center_y, r, c);
    line(center_x - r - gap - w, center_y, center_x - r - gap, center_y, c);
    line(center_x + r + gap, center_y, center_x + r + gap + w, center_y, c);
    line(center_x, center_y - r - gap - w, center_x, center_y - r - gap, c);
    line(center_x, center_y + r + gap, center_x, center_y + r + gap + w, c);
    pixel(center_x, center_y, c);
}

static void UI(int cx, int cy, DoomGameState* game) {
    int bar_w = 200;
    int bar_h = 20;
    int bar_x = cx + 10;
    int bar_y = cy + 10;
    
    rect(bar_x, bar_y, bar_w, bar_h, RGB(60, 60, 60));
    
    int health_width = (game->health * bar_w) / 100;
    if (health_width > 0) {
        uint32 health_color = game->health > 60 ? RGB(100, 220, 100)
                            : game->health > 30 ? RGB(220, 220, 100)
                            : RGB(220, 100, 100);
        rect(bar_x, bar_y, health_width, bar_h, health_color);
    }
    
    for (int i = 0; i < 2; i++) {
        for (int x = 0; x < bar_w; x++) {
            pixel(bar_x + x, bar_y + i, RGB(200, 200, 200));
            pixel(bar_x + x, bar_y + bar_h - 1 - i, RGB(200, 200, 200));
        }
        for (int y = 0; y < bar_h; y++) {
            pixel(bar_x + i, bar_y + y, RGB(200, 200, 200));
            pixel(bar_x + bar_w - 1 - i, bar_y + y, RGB(200, 200, 200));
        }
    }
    
    char kills_text[32];
    sprintf(kills_text, "KILLS: %d", game->enemies_killed);
    text(kills_text, cx + 10, cy + 40, RGB(255, 255, 255), FONT_KALNIA, true);
    
    if (game->black_hole_unlocked) {
        text("PRESS [E] FOR DOOM", cx + 10, cy + 60, RGB(220, 105, 100), FONT_KALNIA, true);
    } else if (game->enemies_killed < THISTHATUNLOCK) {
        char unlock_text[32];
        sprintf(unlock_text, "DOOM => [%d/%d]", game->enemies_killed, THISTHATUNLOCK);
        text(unlock_text, cx + 10, cy + 60, RGB(100, 100, 150), FONT_KALNIA, true);
    }
}

void render_sprite(int cx, int cy, int ch, int cw, float sprite_x, float sprite_y,
                   float player_x, float player_y, float player_a,
                   Bitmap* sprite_tex, float sprite_scale, float* zbuf,
                   float* win_zbuf, float die_timer,
                   float horizontal_offset, float v_ofs) {
    float dist, angle_diff;
    if (!project_to_view(sprite_x - player_x, sprite_y - player_y, player_a, &dist, &angle_diff)) return;
    float fov = 72.0f;

    float camera_dist = dist * cos_deg((int)angle_diff);
    if (camera_dist < 0.1f) return;
    
    float screen_x = (angle_diff / fov + 0.5f) * cw + horizontal_offset;
    
    float sprite_height = (ch / camera_dist) * sprite_scale;
    int draw_start_y = ch / 2 - (int)(sprite_height / 2) + (int)v_ofs;
    int draw_end_y = ch / 2 + (int)(sprite_height / 2) + (int)v_ofs;
    
    int sprite_width = (int)sprite_height;
    if (sprite_width <= 0 || draw_end_y <= draw_start_y) return;
    int draw_start_x = (int)screen_x - sprite_width / 2;
    int draw_end_x = draw_start_x + sprite_width;
    
    if (!sprite_tex) return;
    
    FogInfo fi;
    get_fog_info(camera_dist, &fi);
    
    for (int x = draw_start_x; x < draw_end_x; x++) {
        if (x < 0 || x >= cw) continue;
        if (zbuf && zbuf[x] < camera_dist) continue;

        float window_dist = (win_zbuf && x < 1024)
            ? win_zbuf[x] : 1000.0f;
        int window_bottom_start = ch;
        int window_bottom_end = ch;
        if (window_dist < camera_dist) {
            float window_unit_height = ch / window_dist;
            int window_start = ch / 2 - (int)((2.5f - 0.55f) * window_unit_height);
            int window_end = ch / 2 + (int)(0.55f * window_unit_height);
            int window_band = (window_end - window_start) / 5;
            if (window_band < 1) window_band = 1;
            window_bottom_start = window_end - window_band;
            window_bottom_end = window_end;
        }

        int tex_x = ((x - draw_start_x) * sprite_tex->width) / sprite_width;
        if (tex_x >= sprite_tex->width) tex_x = sprite_tex->width - 1;
        
        uint32* buffer_col = &g_back_buffer[cy * g_width + (cx + x)];
        float v_step = (float)sprite_tex->height / (draw_end_y - draw_start_y);
        float v = (draw_start_y < 0 ? -draw_start_y : 0) * v_step;

        for (int y = (draw_start_y < 0 ? 0 : draw_start_y); y < (draw_end_y >= ch ? ch : draw_end_y); y++, v += v_step) {
            if (y >= window_bottom_start && y < window_bottom_end) continue;

            int tex_y = (int)v;
            if (tex_y < 0) tex_y = 0;
            if (tex_y >= sprite_tex->height) tex_y = sprite_tex->height - 1;
            
            if (die_timer >= 0 && die_timer < 1.0f) {
                float cutoff = (1.0f - die_timer) * sprite_tex->height;
                if (tex_y < cutoff) continue;
            }

            uint32 c = sprite_tex->data[tex_y * sprite_tex->width + tex_x];
            
            uint8 r = CR(c);
            uint8 g = CG(c);
            uint8 b = CB(c);
            if ((r < 5 && g < 5 && b < 5) || (r > 250 && g > 250 && b > 250)) continue;
            
            if (die_timer >= 0 && die_timer < 1.0f) {
                float tint = 1.0f - die_timer;
                r = (uint8)(r + (255 - r) * tint);
                g = (uint8)(g * die_timer);
                b = (uint8)(b * die_timer);
                c = RGB(r, g, b);
            }

            buffer_col[y * g_width] = apply_fog_fast(c, &fi);
        }
    }
}

void render_black_hole(int cx, int cy, int ch, int cw, float hole_x, float hole_y,
                       float player_x, float player_y, float player_a,
                       float radius, float* zbuf) {
    float dist, angle_diff;
    if (!project_to_view(hole_x - player_x, hole_y - player_y, player_a, &dist, &angle_diff)) return;
    float fov = 72.0f;
    
    float screen_x = (angle_diff / fov + 0.5f) * cw;
    
    float hole_h = (ch / dist) * radius * 0.8f;
    
    int v_ofs = (int)(ch * 0.45f);
    int center_y = ch / 2 - v_ofs;
    int center_x = (int)screen_x;
    
    int hole_r = (int)(hole_h / 2);
    
    int num_rings = 4;
    for (int ring = 0; ring < num_rings; ring++) {
        float ring_inner = hole_r * (1.5f + ring * 0.4f);
        float ring_outer = hole_r * (1.7f + ring * 0.4f);
        float ring_inner_sq = ring_inner * ring_inner;
        float ring_outer_sq = ring_outer * ring_outer;
        float ring_height_ratio = 0.18f;
        
        for (int y = -(int)ring_outer; y <= (int)ring_outer; y++) {
            int py = center_y + (int)(y * ring_height_ratio);
            if (py < 0 || py >= ch) continue;
            
            uint32* buffer_row = &g_back_buffer[(cy + py) * g_width + cx];
            int yy = y * y;
            
            for (int x = -(int)ring_outer; x <= (int)ring_outer; x++) {
                int px = center_x + x;
                if (px < 0 || px >= cw) continue;
                
                int dist_sq = x * x + yy;
                if (dist_sq < ring_inner_sq || dist_sq > ring_outer_sq) continue;
                
                if (zbuf && zbuf[px] < dist) continue;
                
                float d = sqrt((float)dist_sq);
                float ring_str = 1.0f - ((d - ring_inner) / (ring_outer - ring_inner));
                ring_str *= (1.0f - ring * 0.15f);
                
                int r = (int)(160 * ring_str);
                int g = (int)(40 * ring_str);
                int b = (int)(60 * ring_str);
                
                if (((int)(x * 0.5f) + (int)(y * 0.5f) + ring) % 3 == 0) {
                    r += 20;
                    b += 20;
                }
                
                if (r > 255) r = 255;
                if (b > 255) b = 255;
                
                buffer_row[px] = RGB(r, g, b);
            }
        }
    }
    
    float hole_radius_sq = (float)(hole_r * hole_r);
    for (int y = -hole_r; y <= hole_r; y++) {
        int py = center_y + y;
        if (py < 0 || py >= ch) continue;
        
        uint32* buffer_row = &g_back_buffer[(cy + py) * g_width + cx];
        int yy = y * y;
        
        for (int x = -hole_r; x <= hole_r; x++) {
            int px = center_x + x;
            if (px < 0 || px >= cw) continue;
            
            int dist_sq = x * x + yy;
            if (dist_sq > hole_radius_sq) continue;
            
            if (zbuf && zbuf[px] < dist) continue;
            
            float intensity = 2.0f - (sqrt((float)dist_sq) / hole_r);
            
            uint32 color;
            if (dist_sq < hole_radius_sq * 0.09f) {
                color = RGB(220, 0, 20);
            } else if (dist_sq < hole_radius_sq * 0.36f) {
                color = RGB(180, 30, 40);
            } else {
                int r = (int)(140 * intensity);
                int g = (int)(20 * intensity);
                int b = (int)(20 * intensity);
                color = RGB(r, g, b);
            }
            
            buffer_row[px] = color;
        }
    }
}

static float row_dist_table[1024];
static uint32 floor_fog_color_a[1024];
static uint32 floor_fog_color_b[1024];
static float win_zbuf[1024];
static int last_ch = -1;

static inline void render_col(int ch, int cy,
                              float ray_dx, float ray_dy, float dist,
                              int tile, int side, float wall_height,
                              float player_x, float player_y,
                              Bitmap* wall_texture, Bitmap* window_texture,
                              uint32* buffer_ptr, DoomGameState* game,
                              int is_diag, float diag_coord,
                              int window_hit, float window_dist, int window_side) {

    float camera_height = CAM_H;
    float unit_height = ch / dist;
    int draw_start = ch / 2 - (int)((wall_height - camera_height) * unit_height);
    int draw_end = ch / 2 + (int)(camera_height * unit_height);
    int wall_top = draw_start;

    uint32 wall_col_d = RGB(40, 30, 20);

    uint32 sky_top = (game->current_level == 1) ? RGB(30, 12, 48) : RGB(20, 10, 36);
    uint32 sky_horizon = (game->current_level == 1) ? RGB(120, 48, 140) : RGB(72, 40, 96);

    int sky_end = (draw_start < 0) ? 0 : draw_start;
    for (int py = 0; py < sky_end; py++) {
        if (cy + py >= 0 && cy + py < g_height) {
            float t = (sky_end > 1) ? ((float)py / (float)(sky_end - 1)) : 1.0f;
            uint32 tr = (uint8)(CR(sky_top) * (1.0f - t) + CR(sky_horizon) * t);
            uint32 tg = (uint8)(CG(sky_top) * (1.0f - t) + CG(sky_horizon) * t);
            uint32 tb = (uint8)(CB(sky_top) * (1.0f - t) + CB(sky_horizon) * t);
            buffer_ptr[py * g_width] = RGB(tr, tg, tb);
        }
    }

    if (draw_start < 0) draw_start = 0;
    if (draw_end >= ch) draw_end = ch - 1;

    float wall_coord;
    if (is_diag) {
        wall_coord = diag_coord;
    } else {
        float hit_x = player_x + ray_dx * dist;
        float hit_y = player_y + ray_dy * dist;
        wall_coord = (side == 0) ? (hit_y - floor(hit_y)) : (hit_x - floor(hit_x));
    }

    Bitmap* tex = (tile == 2 || (tile >= 6 && tile <= 9)) ? wall_texture : NULL;

    FogInfo fi;
    get_fog_info(dist, &fi);

    if (tex) {
        float tiled_coord = wall_coord * 2.0f;
        tiled_coord -= (int)tiled_coord;

        int tex_x = (int)(tiled_coord * tex->width);
        if (tex_x >= tex->width) tex_x = tex->width - 1;
        if (tex_x < 0) tex_x = 0;

        float v_step = wall_height / (unit_height * wall_height);
        float v = (draw_start - wall_top) * v_step;

        uint32* tex_data = tex->data;
        int tex_width = tex->width;
        int tex_height = tex->height;

        for (int py = draw_start; py < draw_end; py++, v += v_step) {
            float tiled_v = v * 2.0f;
            int tex_y = ((int)(tiled_v * tex_height)) % tex_height;
            if (tex_y < 0) tex_y += tex_height;

            uint32 c = tex_data[tex_y * tex_width + tex_x];

            if (cy + py >= 0 && cy + py < g_height) {
                buffer_ptr[py * g_width] = apply_fog_fast(c, &fi);
            }
        }
    } else {
        uint32 fogged_wall = apply_fog_fast(wall_col_d, &fi);
        for (int py = draw_start; py < draw_end; py++) {
            if (cy + py >= 0 && cy + py < g_height) {
                buffer_ptr[py * g_width] = fogged_wall;
            }
        }
    }

    if (draw_end < ch) {
        for (int py = draw_end; py < ch; py++) {
            float row_dist = row_dist_table[py];
            float fx = player_x + ray_dx * row_dist;
            float fy = player_y + ray_dy * row_dist;

            uint32 c = (((int)(fx * 4.0f) + (int)(fy * 4.0f)) & 1)
                ? floor_fog_color_a[py] : floor_fog_color_b[py];

            if (cy + py >= 0 && cy + py < g_height) {
                buffer_ptr[py * g_width] = c;
            }
        }
    }

    if (window_hit && window_texture) {
        float win_wall_h = 2.5f;
        float win_unit_h = ch / window_dist;

        int start_raw = ch / 2 - (int)((win_wall_h - camera_height) * win_unit_h);
        int end_raw   = ch / 2 + (int)(camera_height * win_unit_h);

        int win_span_raw = end_raw - start_raw;
        if (win_span_raw > 0) {
            int band = win_span_raw / 5;
            if (band < 1) band = 1;

            int win_start = (start_raw < 0) ? 0 : start_raw;
            int win_end = (end_raw >= ch) ? ch : end_raw;

            if (win_end > win_start) {
                FogInfo wfi;
                get_fog_info(window_dist, &wfi);

                float whit_x = player_x + ray_dx * window_dist;
                float whit_y = player_y + ray_dy * window_dist;
                float wcoord = (window_side == 0) ? (whit_y - floor(whit_y)) : (whit_x - floor(whit_x));
                float wtiled = wcoord * 2.0f;
                wtiled -= (int)wtiled;

                int wtex_x = (int)(wtiled * window_texture->width);
                if (wtex_x >= window_texture->width) wtex_x = window_texture->width - 1;
                if (wtex_x < 0) wtex_x = 0;

                int top_end = start_raw + band;
                int bottom_start = end_raw - band;

                for (int py = win_start; py < win_end; py++) {
                    if (!(cy + py >= 0 && cy + py < g_height)) continue;

                    if (py < top_end || py >= bottom_start) {
                        int band_start = (py < top_end) ? start_raw : bottom_start;
                        int tex_y = ((py - band_start) * window_texture->height) / band;
                        if (tex_y >= window_texture->height) tex_y = window_texture->height - 1;
                        if (tex_y < 0) tex_y = 0;
                        uint32 c = window_texture->data[tex_y * window_texture->width + wtex_x];
                        buffer_ptr[py * g_width] = apply_fog_fast(c, &wfi);
                    } else {
                        uint32 existing = buffer_ptr[py * g_width];
                        uint8 r = CR(existing);
                        uint8 g = CG(existing);
                        uint8 b = CB(existing);

                        r = (uint8)(r * 0.67f + 14);
                        g = (uint8)(g * 0.42f + 4);
                        b = (uint8)(b * 0.67f + 14);

                        buffer_ptr[py * g_width] = RGB(r, g, b);
                    }
                }
            }
        }
    }
}

static void render_hand(DoomGameState* game, int cx, int cy, int cw, int ch) {
    if (!game->game_started || game->health <= 0 || game->dialog_active) return;

    Bitmap* hand = game->textures[game->hand_shoot_timer > 0.0f ? TEX_HAND_SHOOT : TEX_HAND_IDLE];
    if (!hand || !hand->data || hand->width <= 0 || hand->height <= 0) return;

    int hand_height = ch * 3 / 5;
    if (hand_height <= 0) return;
    int hand_width = hand->width * hand_height / hand->height;
    if (hand_width <= 0) return;

    int bob_offset = (int)(sin_deg(game->hand_bob_phase) * 12.0f);
    int draw_x = cx + cw - hand_width + 24;
    int draw_y = cy + ch - hand_height + bob_offset + 12;

    for (int y = 0; y < hand_height; y++) {
        int screen_y = draw_y + y;
        if (screen_y < cy || screen_y >= cy + ch || screen_y < 0 || screen_y >= (int)g_height) continue;

        int tex_y = y * hand->height / hand_height;
        uint32* buffer_row = &g_back_buffer[screen_y * g_width];
        for (int x = 0; x < hand_width; x++) {
            int screen_x = draw_x + x;
            if (screen_x < cx || screen_x >= cx + cw ||
                screen_x < 0 || screen_x >= (int)g_width) continue;

            int tex_x = x * hand->width / hand_width;
            uint32 color = hand->data[tex_y * hand->width + tex_x];
            uint32 alpha = color >> 24;
            if (alpha == 0) continue;

            uint32 background = buffer_row[screen_x];
            if (alpha == 255) {
                buffer_row[screen_x] = color & 0x00FFFFFF;
            } else {
                uint32 inverse_alpha = 255 - alpha;
                uint32 red = (CR(color) * alpha + CR(background) * inverse_alpha) / 255;
                uint32 green = (CG(color) * alpha + CG(background) * inverse_alpha) / 255;
                uint32 blue = (CB(color) * alpha + CB(background) * inverse_alpha) / 255;
                buffer_row[screen_x] = RGB(red, green, blue);
            }
        }
    }
}

void doom(Window* win) {
    if (!win) return;
    
    Process* p = get_process(win->pid);
    if (!p || !p->data) return;
    
    DoomGameState* game = (DoomGameState*)p->data;
    
    input_handler(win, game);

    static uint32 last_ticks = 0;
    uint32 current_ticks = timer_ticks;
    uint32 elapsed = current_ticks - last_ticks;
    last_ticks = current_ticks;

    float dt = (elapsed > 0) ? (float)elapsed / 67.0f : (1.0f / 67.0f);
    if (dt > 0.1f) dt = 0.1f;
    if (game->game_started && !game->dialog_active) {
        if (game->player_moving) {
            game->hand_bob_phase += dt * 720.0f;
            if (game->hand_bob_phase >= 360.0f) game->hand_bob_phase -= 360.0f;
        } else if (game->hand_bob_phase > 0.0f) {
            float phase_step = dt * 720.0f;
            float phase_remaining = 360.0f - game->hand_bob_phase;
            if (phase_step >= phase_remaining) {
                game->hand_bob_phase = 0.0f;
            } else {
                game->hand_bob_phase += phase_step;
            }
        }
        if (game->hand_shoot_timer > 0.0f) {
            game->hand_shoot_timer -= dt;
            if (game->hand_shoot_timer < 0.0f) game->hand_shoot_timer = 0.0f;
        }
    }
    int trigger_transition = 0;
    if (game->flash_active) {
        game->flash_timer -= dt;
        if (game->flash_timer <= 0) {
            game->flash_active = 0;
            trigger_transition = 1;
        }
    }

    DECL_CONTENT_RECT(win);
    if (cw > 1024) cw = 1024;
    if (ch > 1024) ch = 1024;

    if (ch != last_ch) {
        for (int py = 0; py < ch; py++) {
            float dy = (float)py - (float)ch / 2.0f;
            row_dist_table[py] = (dy <= 0) ? 1000.0f : (float)ch / (2.0f * dy);
            floor_fog_color_a[py] = apply_fog(RGB(90, 60, 120), row_dist_table[py]);
            floor_fog_color_b[py] = apply_fog(RGB(230, 222, 240), row_dist_table[py]);
        }
        last_ch = ch;
    }

    if (!game->game_started) {
        doomsplash(cx, cy, cw, ch, game->textures[TEX_SPLASH]);
    } else if (game->health <= 0) {
        reset_to_title(game);
    } else {
        float fov = 75.0f;
        
        float zbuf[1024];
        for (int i = 0; i < cw && i < 1024; i++) {
            zbuf[i] = 1000.0f;
            win_zbuf[i] = 1000.0f;
        }

        uint32* screen_start = &g_back_buffer[cy * g_width + cx];
        int (*map)[MAP_HEIGHT] = get_map(game);

        for (int x = 0; x < cw; x++) {
            int screen_x = cx + x;
            if (screen_x < 0 || screen_x >= g_width) continue;

            float t = (float)x / (float)(cw - 1);
            float ray_angle = game->player_a - fov / 2.0f + t * fov;
            float ray_dx = cos_deg(ray_angle);
            float ray_dy = sin_deg(ray_angle);

            int mapX = (int)game->player_x;
            int mapY = (int)game->player_y;
            
            float deltaDistX = fabs(1.0f / ray_dx);
            float deltaDistY = fabs(1.0f / ray_dy);
            
            int stepX = (ray_dx < 0) ? -1 : 1;
            int stepY = (ray_dy < 0) ? -1 : 1;
            
            float sideDistX = (ray_dx < 0) ? (game->player_x - mapX) * deltaDistX : (mapX + 1.0f - game->player_x) * deltaDistX;
            float sideDistY = (ray_dy < 0) ? (game->player_y - mapY) * deltaDistY : (mapY + 1.0f - game->player_y) * deltaDistY;
            
            int hit = 0, side = 0, tile = 0;

            int is_diag = 0;
            float diag_dist = 0, diag_coord = 0;
            int window_hit = 0, window_side = 0;
            float window_dist = 0;

            tile = map[mapX][mapY];
            if (ray_hit_diag(tile, mapX, mapY,
                                       game->player_x, game->player_y,
                                       ray_dx, ray_dy,
                                       &diag_dist, &diag_coord)) {
                hit = 1;
                is_diag = 1;
            }
            
            while (!hit && (mapX >= 0 && mapX < MAP_WIDTH && mapY >= 0 && mapY < MAP_HEIGHT)) {
                if (sideDistX < sideDistY) {
                    sideDistX += deltaDistX;
                    mapX += stepX;
                    side = 0;
                } else {
                    sideDistY += deltaDistY;
                    mapY += stepY;
                    side = 1;
                }
                
                if (mapX < 0 || mapX >= MAP_WIDTH || mapY < 0 || mapY >= MAP_HEIGHT) break;
                
                tile = map[mapX][mapY];
                
                if (tile == 4 && !window_hit) {
                    window_hit = 1;
                    window_dist = (side == 0) ? (sideDistX - deltaDistX) : (sideDistY - deltaDistY);
                    window_side = side;
                } else if (tile == 6 || tile == 7 || tile == 8 || tile == 9) {
                    if (ray_hit_diag(tile, mapX, mapY,
                                               game->player_x, game->player_y,
                                               ray_dx, ray_dy,
                                               &diag_dist, &diag_coord)) {
                        hit = 1;
                        is_diag = 1;
                    }
                } else if (tile > 0 && tile != 5 && tile != 4) {
                    hit = 1;
                }
            }
            
            float dist;
            if (is_diag) dist = diag_dist;
            else dist = (side == 0) ? (sideDistX - deltaDistX) : (sideDistY - deltaDistY);

            dist *= cos_deg(ray_angle - game->player_a);
            if (dist < 0.0001f) dist = 0.0001f;

            if (window_hit) {
                window_dist *= cos_deg(ray_angle - game->player_a);
                if (window_dist < 0.0001f) window_dist = 0.0001f;
            }

            if (x < 1024) win_zbuf[x] = window_hit ? window_dist : 1000.0f;
            zbuf[x] = dist;

            float wall_height = (tile == 1 || tile == 2 || (tile >= 6 && tile <= 9)) ? 2.5f : 0.5f;

            render_col(ch, cy, ray_dx, ray_dy, dist, tile, side, wall_height,
                       game->player_x, game->player_y,
                       game->textures[TEX_WALL], game->textures[TEX_WINDOW],
                       &screen_start[x], game,
                       is_diag, diag_coord,
                       window_hit, window_dist, window_side);
        }

        if (!game->dialog_active) {
            if (game->hurt_timer > 0) {
                game->hurt_timer -= dt;
            }
            
            update_enemies(game, dt);
            update_projectiles(game, dt);
            update_black_hole(game, dt);
        }
        
        if (game->black_hole_active) {
            render_black_hole(cx, cy, ch, cw,
                             game->black_hole_x, game->black_hole_y,
                             game->player_x, game->player_y, game->player_a,
                             game->black_hole_radius, zbuf);
        }
        
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (game->enemies[i].active) {
                float die_val = game->enemies[i].is_dying ? game->enemies[i].die_timer : 1.0f;
                render_sprite(cx, cy, ch, cw, 
                             game->enemies[i].x, game->enemies[i].y,
                             game->player_x, game->player_y, game->player_a,
                             game->textures[TEX_ENEMY], 1.0f, zbuf,
                             win_zbuf, die_val, 0.0f, 0.0f);
            }
        }
        
        for (int i = 0; i < MAX_PROJECTILES; i++) {
            if (game->projectiles[i].active) {
                Bitmap* proj_tex = game->projectiles[i].is_player_bullet ? game->textures[TEX_PLAYER_PROJECTILE] : game->textures[TEX_ENEMY_PROJECTILE];
                
                float scale = game->projectiles[i].is_player_bullet ? 0.6f : 0.3f;
                float horizontal_offset = 0.0f;
                float v_ofs = 0.0f;
                if (game->projectiles[i].is_player_bullet) {
                    float dx = game->projectiles[i].x - game->player_x;
                    float dy = game->projectiles[i].y - game->player_y;
                    float forward = dx * cos_deg(game->player_a) +
                                    dy * sin_deg(game->player_a);
                    float lateral = 0.45f * (8.0f - forward) / (8.0f - 0.8f);
                    if (lateral < 0.0f) lateral = 0.0f;
                    float angle_diff = atan2(lateral, forward) * 180.0f / 3.14159f;
                    while (angle_diff > 180.0f) angle_diff -= 360.0f;
                    while (angle_diff < -180.0f) angle_diff += 360.0f;

                    float hand_angle = atan2(0.45f, 0.8f) * 180.0f / 3.14159f;
                    float screen_path = angle_diff / hand_angle;
                    if (screen_path < 0.0f) screen_path = 0.0f;
                    if (screen_path > 1.0f) screen_path = 1.0f;
                    horizontal_offset = cw * angle_diff / 72.0f;
                    v_ofs = ch * 0.35f * screen_path;
                }
                render_sprite(cx, cy, ch, cw, game->projectiles[i].x, game->projectiles[i].y, 
                    game->player_x, game->player_y, game->player_a, 
                    proj_tex, scale, zbuf, win_zbuf, 1.0f,
                    horizontal_offset, v_ofs);
            }
        }
        crosshair(cx, cy, cw, ch);
        UI(cx, cy, game);
    }
    
    if (game->dialog_active) {
        draw_dialog(cx, cy, cw, ch, game);
    }

    if (trigger_transition) {
        start_melt(win, game);
        setup_stage(game, game->flash_stage);
        game->game_started = 1;
    }
    
    if (game->hurt_timer > 0) {
        float intensity = game->hurt_timer / 0.3f;
        int border = 20;
        for (int y = 0; y < ch; y++) {
            uint32* buffer_row = &g_back_buffer[(cy + y) * g_width + cx];
            for (int x = 0; x < cw; x++) {
                int dist_from_edge = x;
                if (cw - x < dist_from_edge) dist_from_edge = cw - x;
                if (y < dist_from_edge) dist_from_edge = y;
                if (ch - y < dist_from_edge) dist_from_edge = ch - y;
                
                if (dist_from_edge < border) {
                    float edge_intensity = 1.0f - ((float)dist_from_edge / border);
                    uint32 existing = buffer_row[x];
                    
                    uint8 er = CR(existing);
                    uint8 eg = CG(existing);
                    uint8 eb = CB(existing);
                    
                    int r = er + (int)(100 * intensity * edge_intensity);
                    int g = eg - (int)(50 * intensity * edge_intensity);
                    int b = eb - (int)(50 * intensity * edge_intensity);
                    
                    if (r > 255) r = 255;
                    if (g < 0) g = 0;
                    if (b < 0) b = 0;
                    
                    buffer_row[x] = RGB(r, g, b);
                }
            }

        }
    }

    if (game->melt_active) {
        int all_done = 1;
        int num_slices = (cw + MELT_SLICE_WIDTH - 1) / MELT_SLICE_WIDTH;
        
        for (int i = 0; i < num_slices; i++) {
            if (game->melt_offsets[i] < ch) {
                all_done = 0;
                int start_y = (game->melt_offsets[i] < 0) ? 0 : game->melt_offsets[i];

                for (int y = start_y; y < ch; y++) {
                    int src_y = y - game->melt_offsets[i];
                    if (src_y >= 0 && src_y < ch) {
                        uint32* screen_row = &g_back_buffer[(cy + y) * g_width + cx];
                        uint32* melt_row = &game->melt_buffer[src_y * cw];
                        
                        for (int sx = 0; sx < MELT_SLICE_WIDTH; sx++) {
                            int x = i * MELT_SLICE_WIDTH + sx;
                            if (x < cw) {
                                screen_row[x] = melt_row[x];
                            }
                        }
                    }
                }

                game->melt_offsets[i] += (16 + (int)(randf() * 12));
            }
        }

        if (all_done) {
            game->melt_active = 0;
            if (game->melt_offsets) kfree(game->melt_offsets);
            if (game->melt_buffer) kfree(game->melt_buffer);
            game->melt_offsets = NULL;
            game->melt_buffer = NULL;
        }
    }

    if (game->flash_active) {
        float intensity = game->flash_timer;
        for (int y = 0; y < ch; y++) {
            uint32* buffer_row = &g_back_buffer[(cy + y) * g_width + cx];
            for (int x = 0; x < cw; x++) {
                uint32 existing = buffer_row[x];
                uint8 r = CR(existing);
                uint8 g = CG(existing);
                uint8 b = CB(existing);

                r = (uint8)(r + (255 - r) * intensity);
                g = (uint8)(g + (255 - g) * intensity);
                b = (uint8)(b + (255 - b) * intensity);

                buffer_row[x] = RGB(r, g, b);
            }
        }
    }
    render_hand(game, cx, cy, cw, ch);
}

static void free_textures(DoomGameState* game, int log) {
    for (size_t i = 0; i < NUM_DOOM_TEXTURES; i++) {
        if (!game->textures[i]) continue;
        const DoomTextureDef* def = &DOOM_TEXTURES_DEFS[i];
        if (def->type == TEX_TYPE_BMP) texcache_rel(def->identifier);
        else free_bmp(game->textures[i]);
        if (log) {
            if (def->type == TEX_TYPE_BMP) kprint("[DOOM] released BMP texture '%s' from cache\n", def->identifier);
            else if (def->type == TEX_TYPE_PNG) kprint("[DOOM] freed PNG texture '%s'\n", def->identifier);
            else kprint("[DOOM] freed procedural texture '%s'\n", def->identifier);
        }
        game->textures[i] = NULL;
    }
}

void doom_cleanup(Window* win) {
    if (!win) return;

    kvalid();
    
    Process* p = get_process(win->pid);
    if (!p) return;
    
    kprint("[DOOM] cleanup win PID %d...\n", p->pid);

    if (p->data) {
        DoomGameState* game = (DoomGameState*)p->data;
        
        stop_music(game);

        if (game->melt_offsets) kfree(game->melt_offsets);
        if (game->melt_buffer) kfree(game->melt_buffer);
        game->melt_offsets = NULL;
        game->melt_buffer = NULL;

        if (game->dialog_speaker) {
            texcache_rel(dialog_icon(&game->current_dialog_ptr[0]));
            game->dialog_speaker = NULL;
        }

        free_textures(game, 1);
    }

    if (p->data) {
        kfree(p->data);
        p->data = NULL;
    }
    
    kprint("[DOOM] cleanup is done\n");
}

void launch_DOOM() {
    init_fog_table();
    
    Process* p = create_process("Doom");
    if (!p) {
        kprint("ERROR: Failed to create process for DOOM\n");
        return;
    }

    DoomGameState* game = (DoomGameState*)kmalloc(sizeof(DoomGameState));
    kvalid();
    if (!game) {
        kprint("could not alloc game state\n");
        cleanup_process(p->pid);
        return;
    }
    
    memset(game, 0, sizeof(DoomGameState));
    game->player_x = START_X;
    game->player_y = START_Y;
    game->player_a = 0.0f;
    game->game_started = 0;
    game->music_handle = -1;
    
    kprint("[DOOM] loading textures...\n");
    
    BOOL all_textures_loaded = TRUE;

    for (size_t i = 0; i < NUM_DOOM_TEXTURES; i++) {
        const DoomTextureDef* def = &DOOM_TEXTURES_DEFS[i];

        if (def->type == TEX_TYPE_PROCEDURAL) {
            uint32 prim = COLOR_PRIMARY, sec = COLOR_SECONDARY, acc = COLOR_ACCENT;

            if (strcmp(def->identifier, "enemy") == 0) {
                prim = ENEMY_COLOR_PRIMARY;
                sec = ENEMY_COLOR_SECONDARY;
                acc = ENEMY_COLOR_ACCENT;
            } else if (strcmp(def->identifier, "player_bullet") == 0) {
                prim = PLAYER_PROJ_COLOR_PRIMARY;
                sec = PLAYER_PROJ_COLOR_SECONDARY;
                acc = PLAYER_PROJ_COLOR_ACCENT;
            } else if (strcmp(def->identifier, "inkblot") == 0) {
                prim = ENEMY_PROJ_COLOR_PRIMARY;
                sec = ENEMY_PROJ_COLOR_SECONDARY;
                acc = ENEMY_PROJ_COLOR_ACCENT;
            }

            game->textures[i] = draw_p_bmp(def->pattern, prim, sec, acc, 0);
        } else {
            const char* kind = (def->type == TEX_TYPE_BMP) ? "BMP" : "PNG";

            if (def->type == TEX_TYPE_BMP) {
                game->textures[i] = texcache_get(def->identifier);
                kvalid();
            } else {
                game->textures[i] = load_png((char*)def->identifier);
            }

            if (!game->textures[i]) {
                kprint("ERROR: Failed to load %s texture '%s'\n", kind, def->identifier);
                all_textures_loaded = FALSE;
            } else {
                kprint("[DOOM] loaded %s texture '%s'\n", kind, def->identifier);
            }
        }
    }

    if (!all_textures_loaded) {
        kprint("ERROR: couldn't load some textures\n");
        free_textures(game, 0);
        kfree(game);
        cleanup_process(p->pid);
        return;
    }

    kprint("[DOOM] All textures loaded successfully.\n");
    
    p->data = game;

    Window* w = window(p->pid, "DOOM", -1, -1, 420, 302);
    if (!w) {
        kprint("ERROR: Failed to create window for DOOM\n");
        
        free_textures(game, 0);
        
        kfree(game);
        p->data = NULL;
        cleanup_process(p->pid);
        return;
    }

    w->content_renderer = doom;
    w->animated_refresh = TRUE;
    w->on_close = doom_cleanup;
    
    register_for_process(p->pid, w);
}