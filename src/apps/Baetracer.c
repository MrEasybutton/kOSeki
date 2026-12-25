#include "gui.h"
#include "graphics.h"
#include "isr.h"
#include "kmath.h"
#include "kheap.h"
#include "serial.h"
#include "procsys.h"
#include "timer.h"
#include "string.h"
#include "bae.h"
#include "vesa.h"
#include "keyboard.h"
#include "fat32.h"
#include "bmp.h"
#include "utils.h"

#define VOX_STEP 1
#define FLOOR_Y -0.4f
#define CHECKER_SCALE 1.0f
#define REFL_THRESHOLD 0.2f
#define RENDER_W 214
#define RENDER_H 160
#define SHADOW_BIAS 0.004f
#define KUW_R 1
#define ROWS_PER_TICK 67
#define MAX_SPHERES 8

#define ROOM_X 6.0f
#define ROOM_Z_BACK -8.0f
#define ROOM_Z_FRONT 6.0f
#define ROOM_TOP 7.2f
#define ROOM_CEILING 1
#define LIGHT_ATTEN 0.02f
#define MAX_LIGHTS 2
#define MAX_BOUNCES 2
#define SKY_N 1024
static Vec3f sky_lut[SKY_N + 1];
static float ray_inv_len[RENDER_W * RENDER_H];
static Vec3f voxel_inv_dirs[RENDER_W * RENDER_H];

typedef struct {
    Vec3f center;
    float radius;
    Vec3f color;
    float specular;
    float refl;
    float emissive;
} Sphere;

typedef struct { Vec3f pos, color; } Light;

#define DICE_HALF 0.67f
#define DICE_SPAWN_Y 4.2f
#define DICE_SPAWN_XR 0.1f
#define DICE_SPAWN_Z -3.0f
#define DICE_SPAWN_ZR 0.1f
#define DICE_VX_MAX 0.06f
#define DICE_VZ_MAX 0.06f
#define DICE_GRAVITY -0.929f
#define DICE_BOUNCE 0.67f
#define DICE_FRICTION 0.29f
#define DICE_ROT_SPEED 5.29f
#define DICE_SPECULAR 14.0f
#define DICE_REFL 0.08f
#define DICE_REST_VEL 0.029f
#define DICE_BR 1.1606f
#define DICE_HIT_BASE 1200

typedef struct { float m[3][3]; } Mat3;

typedef struct {
    Vec3f pos, vel;
    Mat3 rot;
    Vec3f rot_axis;
    float rot_angle, rot_speed;
    int at_rest;
    Vec3f color;
    float specular, refl;
} Dice;

typedef struct {
    Sphere spheres[MAX_SPHERES];
    int sphere_count;
    Light lights[MAX_LIGHTS];
    int light_count;
    Dice *dice;
    Vec3f cam_pos, ambient;
    float angle, yaw, pitch;
    BOOL mouse_locked, m_pressed, b_pressed;
    BOOL voxel_mode, frame_yabai, break_pending, place_pending;
    BOOL p_pressed, e_pressed, left_mouse_pressed, right_mouse_pressed;
    int blocktype;
    uint32 *front;
    float vy;
    BOOL grounded;
    Vec3f saved_cam;
    float saved_yaw, saved_pitch;
    int last_mouse_x, last_mouse_y;
    Window *win;
    uint32 *framebuf;
    Vec3f *ray_dirs;
    int rays_valid, next_row, checker_par;
    uint32 last_render_tick;
    float last_aspect;
} BaeState;

void SCENE(BaeState *s);
extern int sneaky_bae;

static Vec3f trace(Vec3f ro, Vec3f rd, BaeState *s, int depth);

static float ray_sphere(Vec3f ro, Vec3f rd, Sphere *s) {
    Vec3f oc = V3_SUB(ro, s->center);
    float b = V3_DOT(oc, rd), disc = b * b - (V3_DOT(oc, oc) - s->radius * s->radius);
    if (disc < 0.0f) return -1.0f;
    float sq = sqrt(disc), t0 = -b - sq, t1 = -b + sq;
    return t0 > SHADOW_BIAS ? t0 : t1 > SHADOW_BIAS ? t1 : -1.0f;
}

static Mat3 dice_make_rot(Vec3f a, float ang) {
    float c = cosf(ang), s = sinf(ang), t = 1.0f - c;
    return (Mat3){{
        { t*a.x*a.x + c, t*a.x*a.y + s*a.z, t*a.x*a.z - s*a.y },
        { t*a.x*a.y - s*a.z, t*a.y*a.y + c, t*a.y*a.z + s*a.x },
        { t*a.x*a.z + s*a.y, t*a.y*a.z - s*a.x, t*a.z*a.z + c }
    }};
}

static Vec3f rotv(Mat3 r, Vec3f v, int inv) {
    float a[3] = { v.x, v.y, v.z }, o[3];
    for (int i = 0; i < 3; i++) {
        o[i] = inv ? r.m[0][i]*a[0] + r.m[1][i]*a[1] + r.m[2][i]*a[2]
                   : r.m[i][0]*a[0] + r.m[i][1]*a[1] + r.m[i][2]*a[2];
    }
    return V3(o[0], o[1], o[2]);
}

static const Vec3f dice_fn[6] = {{0,0,-1},{0,0,1},{-1,0,0},{1,0,0},{0,-1,0},{0,1,0}};
static const Vec3f dice_fr[6] = {{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{1,0,0},{1,0,0}};
static const Vec3f dice_fu[6] = {{0,1,0},{0,1,0},{0,1,0},{0,1,0},{0,0,1},{0,0,1}};

static float ray_dice(const Dice *d, Vec3f ro, Vec3f rd, int *face_out) {
    Vec3f oc = V3_SUB(d->pos, ro);
    float b = V3_DOT(oc, rd);
    if (b < -DICE_BR || V3_DOT(oc, oc) - b * b > DICE_BR * DICE_BR) return -1.0f;

    Vec3f lo = rotv(d->rot, V3_SUB(ro, d->pos), 1), ld = rotv(d->rot, rd, 1);
    float o[3] = { lo.x, lo.y, lo.z }, dv[3] = { ld.x, ld.y, ld.z };
    static const int face_of[3][2] = {{2,3},{4,5},{0,1}};

    float tn = -1e30f, tf = 1e30f; int f_in = -1, f_out = -1;
    for (int a = 0; a < 3; a++) {
        if (dv[a] > -1e-8f && dv[a] < 1e-8f) { // to slab
            if (o[a] < -DICE_HALF || o[a] > DICE_HALF) return -1.0f;
            continue;
        }
        float inv = 1.0f / dv[a];
        float t1 = (-DICE_HALF - o[a]) * inv, t2 = (DICE_HALF - o[a]) * inv;
        int f1 = face_of[a][0], f2 = face_of[a][1];
        if (t1 > t2) { float t = t1; t1 = t2; t2 = t; f1 = face_of[a][1]; f2 = face_of[a][0]; }
        if (t1 > tn) { tn = t1; f_in = f1; }
        if (t2 < tf) { tf = t2; f_out = f2; }
        if (tn > tf) return -1.0f;
    }
    if (tn > SHADOW_BIAS) { *face_out = f_in;  return tn; }
    if (tf > SHADOW_BIAS) { *face_out = f_out; return tf; }
    return -1.0f;
}

static unsigned int dice_rng = 12345u;
static float dice_randf(void) {
    dice_rng = dice_rng * 1664525u + 1013904223u;
    return (float)((dice_rng >> 8) & 0xFFFFFF) / 16777216.0f;
}
static float dice_randf_sym(void) { return dice_randf() * 2.0f - 1.0f; }

static void snap_dice(Dice *d) {
    int best = 4; float bd = 1e30f;
    for (int i = 0; i < 6; i++) { float y = rotv(d->rot, dice_fn[i], 0).y; if (y < bd) { bd = y; best = i; } }
    Vec3f n = dice_fn[best], r = dice_fr[best], f = V3_CROSS(n, r);
    d->rot = (Mat3){{ { r.x, r.y, r.z }, { -n.x, -n.y, -n.z }, { f.x, f.y, f.z } }};
}

static void cage_of_dice(Dice *d) {
    const Mat3 *r = &d->rot;
    float *p[2] = { &d->pos.x, &d->pos.z }, *v[2] = { &d->vel.x, &d->vel.z };
    float lo[2] = { -ROOM_X, ROOM_Z_BACK }, hi[2] = { ROOM_X, ROOM_Z_FRONT };
    for (int i = 0; i < 2; i++) {
        int row = i * 2;
        float e = DICE_HALF * (fabs(r->m[row][0]) + fabs(r->m[row][1]) + fabs(r->m[row][2]));
        if (*p[i] < lo[i] + e) { *p[i] = lo[i] + e; *v[i] = -*v[i] * DICE_BOUNCE; }
        else if (*p[i] > hi[i] - e) { *p[i] = hi[i] - e; *v[i] = -*v[i] * DICE_BOUNCE; }
    }
}

static void tick_dice(Dice *d, float dt) {
    if (d->at_rest) return;
    d->vel.y += DICE_GRAVITY * dt;
    d->pos = V3_ADD(d->pos, d->vel);
    d->rot_angle += d->rot_speed * dt;
    d->rot = dice_make_rot(d->rot_axis, d->rot_angle);

    const float h = DICE_HALF;
    float low = 1e30f;
    for (int i = 0; i < 8; i++) {
        float y = d->pos.y + rotv(d->rot, V3(i & 1 ? h : -h, i & 2 ? h : -h, i & 4 ? h : -h), 0).y;
        if (y < low) low = y;
    }

    if (low <= FLOOR_Y) {
        d->pos.y += FLOOR_Y - low;
        if (fabs(d->vel.y) < DICE_REST_VEL) {
            d->vel = V3(0, 0, 0);
            d->rot_speed = 0.0f;
            snap_dice(d);
            d->pos.y = FLOOR_Y + DICE_HALF;
            d->at_rest = 1;
        } else {
            float ff = clampf(1.0f - DICE_FRICTION * dt * 10.0f, 0, 1);
            d->vel = V3(d->vel.x * ff, -d->vel.y * DICE_BOUNCE, d->vel.z * ff);
            d->rot_speed *= DICE_BOUNCE;
        }
    }
    cage_of_dice(d);
}

static Dice* spawn_dice(unsigned int seed) {
    dice_rng ^= seed;
    dice_randf(); dice_randf(); dice_randf();
    Dice *d = (Dice*)kmalloc(sizeof(Dice));
    memset(d, 0, sizeof(Dice));
    d->pos = V3(dice_randf_sym() * DICE_SPAWN_XR, DICE_SPAWN_Y, DICE_SPAWN_Z + dice_randf_sym() * DICE_SPAWN_ZR);
    d->vel = V3(dice_randf_sym() * DICE_VX_MAX, 0.0f, dice_randf_sym() * DICE_VZ_MAX);
    Vec3f ax = V3(dice_randf_sym(), dice_randf_sym(), dice_randf_sym());
    if (V3_DOT(ax, ax) < 0.01f) ax = V3(1, 0, 0);
    d->rot_axis = V3_NORM(ax);
    d->rot_angle = dice_randf() * 6.2832f;
    d->rot_speed = DICE_ROT_SPEED * (0.7f + dice_randf() * 0.6f);
    d->color = V3(0.80f, 0.08f, 0.08f);
    d->specular = DICE_SPECULAR;
    d->refl = DICE_REFL;
    d->rot = dice_make_rot(d->rot_axis, d->rot_angle);
    return d;
}

#define PIP_R 0.072f

// pip pos
static const float pip_xy[6][6][2] = {
    {{0.50f, 0.50f}},
    {{0.30f, 0.30f}, {0.70f, 0.70f}},
    {{0.25f, 0.25f}, {0.50f, 0.50f}, {0.75f, 0.75f}},
    {{0.30f, 0.30f}, {0.70f, 0.30f}, {0.30f, 0.70f}, {0.70f, 0.70f}},
    {{0.30f, 0.25f}, {0.70f, 0.25f}, {0.50f, 0.50f}, {0.30f, 0.75f}, {0.70f, 0.75f}},
    {{0.30f, 0.20f}, {0.70f, 0.20f}, {0.30f, 0.50f}, {0.70f, 0.50f}, {0.30f, 0.80f}, {0.70f, 0.80f}},
};

static int in_pip(int face, float pu, float pv) {
    for (int i = 0; i <= face; i++) {
        float dx = pu - pip_xy[face][i][0], dy = pv - pip_xy[face][i][1];
        if (dx*dx + dy*dy < PIP_R*PIP_R) return 1;
    }
    return 0;
}

static int shadow_hit(Vec3f ro, Vec3f rd, float ld, BaeState *s) {
    for (int i = 0; i < s->sphere_count; i++) {
        if (s->spheres[i].emissive > 0.0f) continue; //lamp
        float t = ray_sphere(ro, rd, &s->spheres[i]);
        if (t > 0.0f && t < ld) return 1;
    }
    int face; float t = s->dice ? ray_dice(s->dice, ro, rd, &face) : -1.0f;
    return t > 0.0f && t < ld;
}

static int nearest_hit(Vec3f ro, Vec3f rd, BaeState *s, float *tm) {
    int hit = -1, face;
    for (int i = 0; i < s->sphere_count; i++) {
        float t = ray_sphere(ro, rd, &s->spheres[i]);
        if (t > 0.0f && t < *tm) { *tm = t; hit = i; }
    }
    float t = s->dice ? ray_dice(s->dice, ro, rd, &face) : -1.0f;
    if (t > 0.0f && t < *tm) { *tm = t; hit = DICE_HIT_BASE + face; }
    return hit;
}

static Vec3f sky_eval(float h) { //*gpt
    Vec3f top = {0.16f, 0.24f, 0.42f};
    Vec3f mid = {0.34f, 0.30f, 0.52f};
    Vec3f horizon = {0.82f, 0.52f, 0.76f}, glow = {0.48f, 0.84f, 1.0f};
    float t2 = smoothstepf(0.12f, 0.45f, h), t3 = smoothstepf(0.35f, 1.0f, h);

    Vec3f col = V3_ADD(V3_SCALE(horizon, 1.0f - t2), V3_SCALE(mid, t2));
    float band = clampf(1.0f - fabs(h - 0.22f) * 4.0f, 0.0f, 1.0f);
    col = V3_ADD(col, V3_SCALE(glow, band * 0.10f));
    col = V3_ADD(V3_SCALE(col, 1.0f - t3), V3_SCALE(top, t3));
    return V3_ADD(col, V3_SCALE(V3(0.55f, 0.35f, 0.65f), expf(-power((h - 0.12f) * 8.0f, 2.0f)) * 0.12f));
}

static void sky_init(void) { for (int i = 0; i <= SKY_N; i++) sky_lut[i] = sky_eval(i / (float)SKY_N); }
static inline Vec3f sky(float h) {
    float f = h * SKY_N; int i = (int)f;
    if (i >= SKY_N) return sky_lut[SKY_N];
    return V3_ADD(sky_lut[i], V3_SCALE(V3_SUB(sky_lut[i+1], sky_lut[i]), f - i));
}

#define FOG_NEAR 15.0f
#define FOG_FAR 60.0f
static Vec3f fog_sky(Vec3f c, float t) {
    float f = smoothstepf(FOG_NEAR, FOG_FAR, t); //hit 1.0
    return V3_ADD(V3_SCALE(c, 1.0f - f), V3_SCALE(sky(0.0f), f));
}

static float to_light(Light *l, Vec3f hit, Vec3f *dir) {
    Vec3f d = V3_SUB(l->pos, hit);
    float ld = sqrt(V3_DOT(d, d));
    *dir = V3_SCALE(d, 1.0f / ld);
    return ld;
}

static float spec_dot(Vec3f n, Vec3f ldir, Vec3f rd) { return V3_DOT(n, V3_NORM(V3_SUB(ldir, rd))); }

static float rim_k(Vec3f n, Vec3f rd) {
    float r = 1.0f - clampf(-V3_DOT(n, rd), 0.0f, 1.0f);
    return r * r * r;
}

static Vec3f add_refl(Vec3f c, Vec3f hit, Vec3f rd, Vec3f n, float k, BaeState *s, int depth) {
    return depth < MAX_BOUNCES ? V3_ADD(c, V3_SCALE(trace(hit, V3_NORM(V3_REFL(rd, n)), s, depth + 1), k)) : c;
}

static Vec3f shade_ani(Vec3f hit, Vec3f n, Vec3f rd, Vec3f base, float mid, float sth, float sk, BaeState *s) {
    Vec3f c = V3_MUL(base, s->ambient);
    for (int i = 0; i < s->light_count; i++) {
        Light *l = &s->lights[i];
        Vec3f ldir; float ld = to_light(l, hit, &ldir);
        if (shadow_hit(hit, ldir, ld, s)) continue;
        float diff = V3_DOT(n, ldir);
        diff = diff > 0.6f ? 1.0f : diff > 0.2f ? mid : 0.0f;
        c = V3_ADD(c, V3_MUL(V3_SCALE(base, diff), l->color));
        if (sk > 0.0f && spec_dot(n, ldir, rd) > sth) c = V3_ADD(c, V3_SCALE(l->color, sk));
    }
    return c;
}

enum { WALL_LEFT, WALL_RIGHT, WALL_FLOOR, WALL_CEIL, WALL_BACK, WALL_FRONT };

static const Vec3f room_cols[6] = {
    {0.98f, 0.12f, 0.22f}, {0.98f, 0.12f, 0.22f}, {0, 0, 0},
    {0.88f, 0.84f, 0.76f}, {0.98f, 0.12f, 0.22f}, {0.98f, 0.12f, 0.22f},
};
static const Vec3f room_normal[6] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };
static const int wall_axis[6] = { 0, 0, 1, 1, 2, 2 };
static const float wall_pos[6]  = { -ROOM_X, ROOM_X, FLOOR_Y, ROOM_TOP, ROOM_Z_BACK, ROOM_Z_FRONT };

#define WIN_CZ -2.0f
#define WIN_CY 2.6f
#define WIN_HW 1.8f
#define WIN_HH 1.2f
#define WIN_DIV 0.10f
#define FRAME_W 0.16f
#define DOOR_CX 0.0f
#define DOOR_HW 0.95f
#define DOOR_TOP 2.5f
#define PAINT_FRAME 0.10f
#define MAX_PICS 4
#define MAX_IMG_DIM 2048

static const Vec3f wood_color = {0.42f, 0.27f, 0.14f};

typedef struct { const char *path; float cx, cy, box_w, box_h; } PaintingDef;
static const PaintingDef painting_defs[] = {
    { "/SYSTEM/pebble.wah", -2.4f, 2.0f, 3.2f, 2.4f },
    { "/SYSTEM/bae-ic.bmp", 2.4f, 2.0f, 2.4f, 2.4f },
};
#define PAINTING_COUNT ((int)(sizeof(painting_defs)/sizeof(painting_defs[0])))

typedef struct { uint32 *pix; int w, h; float hw, hh; } PaintingRT;
static PaintingRT paintings[MAX_PICS];
static BOOL paint_loaded = FALSE;

static uint32* load_image(const char *path, int *ow, int *oh) { //wah,bmp
    int pl = (int)strlen(path);
    if (pl >= 4 && !strcmp(path + pl - 4, ".wah")) {
        Bitmap *wb = load_wah((char*)path);
        if (!wb) return NULL;
        if (!wb->data || wb->width <= 0 || wb->height <= 0) { free_bmp(wb); return NULL; }
        uint32 *pix = wb->data; *ow = (int)wb->width; *oh = (int)wb->height;
        kfree(wb);
        return pix;
    }
    preloaded_t *bmp = preload_bmp(path);
    if (!bmp) return NULL;
    int w = bmp->width, h = bmp->height;
    uint32 *pix = NULL;
    if (w > 0 && h > 0 && w <= MAX_IMG_DIM && h <= MAX_IMG_DIM && bmp->pixel_data) {
        int stride = (int)bmp->row_padded;
        if (stride < w * 3) stride = (w * 3 + 3) & ~3;
        int bpp = (stride >= w * 4) ? 4 : 3;
        pix = (uint32*)kmalloc(sizeof(uint32) * w * h);
        for (int y = 0; pix && y < h; y++) {
            const uint8 *row = (const uint8*)bmp->pixel_data + (h - 1 - y) * stride; //flip
            for (int x = 0; x < w; x++) {
                const uint8 *px = row + x * bpp;
                pix[y * w + x] = ((uint32)px[2] << 16) | ((uint32)px[1] << 8) | px[0];
            }
        }
        *ow = w; *oh = h;
    }
    free_preloaded_bmp(bmp);
    return pix;
}

static void load_paintings(void) {
    if (paint_loaded) return;
    paint_loaded = TRUE;
    for (int i = 0; i < PAINTING_COUNT && i < MAX_PICS; i++) {
        const PaintingDef *d = &painting_defs[i];
        PaintingRT *p = &paintings[i];
        float bw = d->box_w, bh = d->box_h;
        p->pix = load_image(d->path, &p->w, &p->h);
        if (p->pix) {
            float sc = fminf(d->box_w / p->w, d->box_h / p->h);
            bw = p->w * sc; bh = p->h * sc;
        }
        p->hw = bw * 0.5f; p->hh = bh * 0.5f;
    }
}

static void free_paintings(void) {
    for (int i = 0; i < MAX_PICS; i++) {
        if (paintings[i].pix) {
            kfree(paintings[i].pix);
            paintings[i].pix = NULL;
        }
        paintings[i].w = paintings[i].h = 0;
        paintings[i].hw = paintings[i].hh = 0.0f;
    }
    paint_loaded = FALSE;
}

static int wall_surface(int wall, Vec3f p, Vec3f *base, int outside) {
    *base = room_cols[wall];
    if (wall == WALL_LEFT || wall == WALL_RIGHT) {
        float az = fabs(p.z - WIN_CZ), ay = fabs(p.y - WIN_CY);
        if (az < WIN_HW + FRAME_W && ay < WIN_HH + FRAME_W) {
            if (az < WIN_HW && ay < WIN_HH && az > WIN_DIV * 0.5f && ay > WIN_DIV * 0.5f) return 1;
            *base = wood_color;
        }
    } else if (wall == WALL_FRONT) {
        float ax = fabs(p.x - DOOR_CX);
        if (ax < DOOR_HW + FRAME_W && p.y < DOOR_TOP + FRAME_W) {
            if (ax < DOOR_HW && p.y < DOOR_TOP) return 1;
            *base = wood_color;
        }
    } else if (wall == WALL_BACK && !outside) {
        for (int i = 0; i < PAINTING_COUNT && i < MAX_PICS; i++) {
            PaintingRT *pt = &paintings[i];
            float dx = p.x - painting_defs[i].cx, dy = p.y - painting_defs[i].cy;
            if (fabs(dx) >= pt->hw + PAINT_FRAME || fabs(dy) >= pt->hh + PAINT_FRAME) continue;
            if (fabs(dx) >= pt->hw || fabs(dy) >= pt->hh) { *base = wood_color; break; }
            if (!pt->pix) { *base = V3(0.55f, 0.52f, 0.48f); break; }
            int tx = (int)clampf((dx + pt->hw) / (2.0f * pt->hw) * pt->w, 0, pt->w - 1);
            int ty = (int)clampf((pt->hh - dy) / (2.0f * pt->hh) * pt->h, 0, pt->h - 1);
            uint32 c = pt->pix[ty * pt->w + tx];
            *base = V3(((c >> 16) & 0xFF) / 255.0f, ((c >> 8) & 0xFF) / 255.0f, (c & 0xFF) / 255.0f);
            break;
        }
    }
    return 0;
}

static BOOL in_wall_rect(int w, Vec3f p) {
    const float e = 1e-3f;
    BOOL ok_x = fabs(p.x) <= ROOM_X + e;
    BOOL ok_y = p.y >= FLOOR_Y - e && p.y <= ROOM_TOP + e;
    BOOL ok_z = p.z >= ROOM_Z_BACK - e && p.z <= ROOM_Z_FRONT + e;
    if (w == WALL_FLOOR) return TRUE;
    return w < WALL_FLOOR ? ok_y && ok_z : w == WALL_CEIL ? ok_x && ok_z : ok_x && ok_y;
}

static float ray_room(Vec3f ro, Vec3f rd, int *wall) {
    float o[3] = { ro.x, ro.y, ro.z }, d[3] = { rd.x, rd.y, rd.z };
    float inv[3] = { 1.0f / rd.x, 1.0f / rd.y, 1.0f / rd.z }, tcur = SHADOW_BIAS;
    for (int iter = 0; iter < 6; iter++) {
        float t = 1e30f; int w = -1;
        for (int k = 0; k < 6; k++) {
            int a = wall_axis[k];
            if (!ROOM_CEILING && k == WALL_CEIL) continue;
            if (d[a] > -1e-6f && d[a] < 1e-6f) continue;
            float tt = (wall_pos[k] - o[a]) * inv[a];
            if (tt <= tcur || tt >= t || !in_wall_rect(k, V3_AT(ro, rd, tt))) continue;
            t = tt; w = k;
        }
        if (w < 0) break;
        Vec3f base;
        if (w != WALL_FLOOR && wall_surface(w, V3_AT(ro, rd, t), &base, 1)) { tcur = t + 0.001f; continue; }
        *wall = w;
        return t;
    }
    *wall = -1;
    return -1.0f;
}

static Vec3f shade_floor(Vec3f hit, Vec3f rd, float t, BaeState *s, int depth) {
    int cx = (int)floor(hit.x / CHECKER_SCALE), cz = (int)floor(hit.z / CHECKER_SCALE);
    Vec3f base = ((cx + cz) & 1) ? V3(0.88f, 0.84f, 0.78f) : V3(0.18f, 0.17f, 0.16f);
    if (fabs(hit.x) > ROOM_X || hit.z > ROOM_Z_FRONT || hit.z < ROOM_Z_BACK) {//outside
        float k = smoothstepf(6.0f, 25.0f, t);
        base = V3_ADD(V3_SCALE(base, 1.0f - k), V3_SCALE(V3(0.53f, 0.505f, 0.47f), k));
        return fog_sky(V3_SCALE(base, 0.85f), t);
    }
    Vec3f color = V3_MUL(base, s->ambient);
    for (int i = 0; i < s->light_count; i++) {
        Light *l = &s->lights[i];
        Vec3f ldir; float ld = to_light(l, hit, &ldir);
        if (ldir.y <= 0.0f || shadow_hit(hit, ldir, ld, s)) continue;
        float diff = ldir.y / (1.0f + LIGHT_ATTEN * ld * ld); // normal is 0,1,0
        color = V3_ADD(color, V3_MUL(V3_SCALE(base, diff), l->color));
    }
    if (depth < MAX_BOUNCES) {
        color = V3_ADD(color, V3_SCALE(trace(hit, V3(rd.x, -rd.y, rd.z), s, depth + 1), 0.12f));
    }
    return color;
}

#define WALL_REFL 0.04f
#define WALL_SPEC 0.12f
#define SPEC_TIGHT 0.72f

static Vec3f shade_wall(Vec3f hit, Vec3f rd, int wall, Vec3f base, int outside, float t, BaeState *s, int depth) {
    if (outside) return fog_sky(V3_SCALE(base, 0.8f), t);
    Vec3f n = room_normal[wall], color = V3_MUL(base, s->ambient);
    for (int i = 0; i < s->light_count; i++) {
        Light *l = &s->lights[i];
        Vec3f ldir; float ld = to_light(l, hit, &ldir);
        float diff = V3_DOT(n, ldir);
        if (diff <= 0.0f || (depth == 0 && shadow_hit(hit, ldir, ld, s))) continue;
        float atten = 1.0f / (1.0f + LIGHT_ATTEN * ld * ld);
        color = V3_ADD(color, V3_MUL(V3_SCALE(base, diff * atten), l->color));

        float sp = spec_dot(n, ldir, rd);
        if (sp > SPEC_TIGHT)
            color = V3_ADD(color, V3_SCALE(l->color, WALL_SPEC * smoothstepf(SPEC_TIGHT, 1.0f, sp) * atten * 2.0f));
    }

    if (depth < MAX_BOUNCES) { //reflectionsss
        Vec3f r = trace(hit, V3_REFL(rd, n), s, depth + 1);
        color = V3_ADD(V3_SCALE(color, 1.0f - WALL_REFL), V3_SCALE(r, WALL_REFL));
    }
    return color;
}

static Vec3f shade_sphere(Vec3f hit, Vec3f n, Vec3f rd, int si, BaeState *s, int depth) {
    Sphere *sp = &s->spheres[si];
    if (sp->emissive > 0.0f) return V3_SCALE(sp->color, sp->emissive);
    Vec3f c = shade_ani(hit, n, rd, sp->color, 0.5f, 0.96f, 0.72f, s);
    c = V3_ADD(c, V3_SCALE(V3(0.8f, 0.2f, 0.6f), rim_k(n, rd)));
    return sp->refl > REFL_THRESHOLD ? add_refl(c, hit, rd, n, sp->refl, s, depth) : c;
}

static Vec3f shade_dice(Vec3f hit, Vec3f rd, int face, BaeState *s, int depth) {
    Dice *d = s->dice;
    Vec3f n = rotv(d->rot, dice_fn[face], 0);
    if (V3_DOT(n, rd) > 0.0f) n = V3_SCALE(n, -1.0f);

    // pippa UVs
    Vec3f delta = V3_SUB(rotv(d->rot, V3_SUB(hit, d->pos), 1), V3_SCALE(dice_fn[face], DICE_HALF));
    float pu = V3_DOT(delta, dice_fr[face]) * (0.5f / DICE_HALF) + 0.5f;
    float pv = V3_DOT(delta, dice_fu[face]) * (0.5f / DICE_HALF) + 0.5f;
    int pip = in_pip(face, pu, pv);

    Vec3f base = pip ? V3(1.0f, 1.0f, 1.0f) : d->color;
    Vec3f c = shade_ani(hit, n, rd, base, 0.55f, 0.94f, pip ? 0.0f : 0.6f, s);
    c = V3_ADD(c, V3_SCALE(base, rim_k(n, rd) * 0.15f));
    return (!pip && d->refl > REFL_THRESHOLD) ? add_refl(c, hit, rd, n, d->refl, s, depth) : c;
}

static Vec3f trace(Vec3f ro, Vec3f rd, BaeState *s, int depth) {
    int wall;
    float tw = ray_room(ro, rd, &wall), t = wall >= 0 ? tw : 1e30f;
    int hit = nearest_hit(ro, rd, s, &t);
    if (hit < 0) {
        if (wall < 0) return sky(clampf(rd.y, 0.0f, 1.0f));
        Vec3f wp = V3_AT(ro, rd, tw), base;
        if (wall == WALL_FLOOR) return shade_floor(wp, rd, tw, s, depth);
        int outs = V3_DOT(room_normal[wall], rd) > 0.0f;
        wall_surface(wall, wp, &base, outs);
        return shade_wall(wp, rd, wall, base, outs, tw, s, depth);
    }
    Vec3f pos = V3_AT(ro, rd, t);
    if (hit >= DICE_HIT_BASE) return shade_dice(pos, rd, hit - DICE_HIT_BASE, s, depth);
    return shade_sphere(pos, V3_NORM(V3_SUB(pos, s->spheres[hit].center)), rd, hit, s, depth);
}

static void comp_ray_lens(float win_aspect) {
    static float cached_aspect = -1.0f;
    if (win_aspect == cached_aspect) return;

    const float fov = 0.7f;
    for (int py = 0; py < RENDER_H; py++) {
        float fv = (1.0f - 2.0f * (py + 0.5f) / RENDER_H) * fov;
        for (int px = 0; px < RENDER_W; px++) {
            float fu = (2.0f * (px + 0.5f) / RENDER_W - 1.0f) * win_aspect * fov;
            ray_inv_len[py * RENDER_W + px] = 1.0f / sqrt(1.0f + fv * fv + fu * fu);
        }
    }
    cached_aspect = win_aspect;
}

static void comp_rays(BaeState *s, float win_aspect) {
    float fov = 0.7f;
    comp_ray_lens(win_aspect);
    float cy = cosf(s->yaw), sy = sinf(s->yaw), cp = cosf(s->pitch), sp = sinf(s->pitch);
    Vec3f fwd = V3(-sy * cp, sp, -cy * cp), right = V3(cy, 0, -sy), up = V3(sy * sp, cp, cy * sp);

    for (int py = 0; py < RENDER_H; py++) {
        float fv = (1.0f - 2.0f * (py + 0.5f) / RENDER_H) * fov;
        Vec3f v_comp = V3_ADD(fwd, V3_SCALE(up, fv)); //row is same
        for (int px = 0; px < RENDER_W; px++) {
            int i = py * RENDER_W + px;
            float fu = (2.0f * (px + 0.5f) / RENDER_W - 1.0f) * win_aspect * fov;
            Vec3f raw = V3_ADD(v_comp, V3_SCALE(right, fu));
            Vec3f rd = V3_SCALE(raw, ray_inv_len[i]);
            s->ray_dirs[i] = rd;
            if (s->voxel_mode) {
                float ax = fabs(rd.x), ay = fabs(rd.y), az = fabs(rd.z);
                voxel_inv_dirs[i] = V3(ax < 1e-8f ? 1e30f : 1.0f / ax,
                                       ay < 1e-8f ? 1e30f : 1.0f / ay,
                                       az < 1e-8f ? 1e30f : 1.0f / az);
            }
        }
    }
    s->rays_valid = 1;
    s->last_aspect = win_aspect;
}

// the supa sauce
static int kuw_quad(const uint32 *fb, int x0, int y0, int x1, int y1, uint32 *col) {
    int sum[3] = {0, 0, 0}, sq = 0, n = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++, n++) {
            uint32 c = fb[y * RENDER_W + x];
            int ch[3] = { (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF };
            for (int k = 0; k < 3; k++) { sum[k] += ch[k]; sq += ch[k] * ch[k]; }
        }
    *col = 0xFF000000 | ((sum[0] / n) << 16) | ((sum[1] / n) << 8) | (sum[2] / n);
    return sq - (sum[0]*sum[0] + sum[1]*sum[1] + sum[2]*sum[2]) / n;
}

static void PP_ani(BaeState *s) {
    uint32 *fb = s->framebuf;
    static uint32 tmp[RENDER_W * RENDER_H];
    const int R = KUW_R;

    for (int py = 0; py < RENDER_H; py++) {
        for (int px = 0; px < RENDER_W; px++) {
            int x0 = px - R < 0 ? 0 : px - R, y0 = py - R < 0 ? 0 : py - R;
            int x1 = px + R >= RENDER_W ? RENDER_W - 1 : px + R, y1 = py + R >= RENDER_H ? RENDER_H - 1 : py + R;
            uint32 best = 0; int bv = 0x7FFFFFFF;
            for (int q = 0; q < 4; q++) { // pick quads
                uint32 c;
                int v = kuw_quad(fb, q & 1 ? px : x0, q & 2 ? py : y0, q & 1 ? x1 : px, q & 2 ? y1 : py, &c);
                if (v < bv) { bv = v; best = c; }
            }
            tmp[py * RENDER_W + px] = best;
        }
    }
    for (int i = 0; i < RENDER_W * RENDER_H; i++) fb[i] = tmp[i];
}

/*

⢸⣿⣿⣿⣿⣿⣿⣿⣿⠿⠟⠿⠃⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⡀⠄⡀⠆⡐⢐⢂⡒⠤
⠸⣿⣿⣿⣿⣿⡿⠋⠁⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⡀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⠀⢀⠀⠀⠀⠀⠀⢀⠀⡀⠄⠀⠄⡐⠠⡑⢌⡰⠌⡜
⠰⠱⢊⠖⠉⠀⠀⠀⢀⠀⡀⠄⠂⠀⠂⠀⡀⠀⠀⠄⠀⠠⠀⠅⠂⠐⠀⠀⠀⢀⣀⣤⣤⣤⣀⣀⢀⠀⠀⠐⠀⠀⠀⠀⠀⠠⠀⠐⠀⠁⠠⠐⠠⠐⡰⢈⠒⡌⠴⣡⠜⣦⠸⡜⣜
⠀⠐⠀⢠⠀⠐⠀⡌⠀⠐⠀⠂⠀⠁⠀⠀⠀⠐⠀⢠⠀⠁⠀⠈⠀⠀⢠⣴⡞⠋⠁⠀⠀⠙⣿⡟⢻⣿⣶⡄⢠⠀⠀⠀⠀⠀⢠⠀⠁⠀⡄⠈⡄⢣⡄⢣⠘⣤⠓⡜⢸⡆⢻⡜⣮
⠀⢂⠁⡀⠀⠀⠀⠠⢀⠁⡐⠀⠄⡀⠀⠀⢀⠀⠄⢀⠂⠄⠂⠀⣠⡶⠛⠁⠀⠀⣠⣴⣦⣤⣴⣤⣄⡠⠻⣿⣦⣄⠀⠀⠀⠡⠀⠀⠌⡀⠄⠱⣈⢂⠰⣈⠧⣜⢢⡕⣣⢞⣣⢓⡮
⠀⠂⡔⠠⢈⠐⡀⠂⢌⠰⠀⠌⠠⠀⠀⠐⠀⠀⠠⠀⠄⠂⣴⠟⠋⠀⠀⠀⢀⣼⣿⣿⣿⣿⣿⣿⣿⣯⠳⠘⣿⣿⣷⣤⠀⠐⠈⠄⢂⠰⣈⠰⢀⠃⠖⡡⢞⡰⢣⢞⡱⡞⣬⢛⡼
⢈⠰⢠⠁⢆⠂⡑⡈⠌⢠⢁⠎⡐⠀⡁⢀⠂⠐⠠⡉⠂⡼⠁⠀⠀⠀⠀⡠⠾⠿⠿⢿⣟⣿⢿⣿⣿⠿⠧⡧⠨⡻⣿⣿⡇⠈⠔⡈⢆⠳⡄⢋⠤⢉⠦⡑⢎⡱⣋⡜⢧⡝⡶⢫⣜
⠰⣈⠆⡑⢂⠢⠑⡌⡜⢆⢮⢯⡵⢢⠐⠠⠂⠡⠁⡐⡼⡽⠀⠀⠀⠀⠴⡰⠒⠒⠤⠀⢈⣼⠁⠁⠠⠴⢤⡘⡄⠈⠻⣿⣧⠀⠌⠀⡌⠒⠈⠀⢧⡈⢒⠭⣎⠵⣣⢞⡳⣚⡽⣓⢾
⢰⣶⣔⢠⡂⠄⡑⢌⡝⣊⠷⣫⢖⡡⢂⡅⠁⠀⣠⢯⣃⡴⠃⠀⠀⢠⢳⣷⣾⣷⠶⢚⡽⣿⣖⠢⣐⣂⠤⣥⡇⠀⢸⣾⣿⣷⡄⠁⠒⠂⣌⠱⣀⠱⢨⢞⣬⢳⢣⡞⣵⢏⣾⣙⢾
⠸⣩⠙⠿⣇⢚⡃⣶⢤⡙⢳⣌⢣⣶⡙⠜⣎⣠⣿⣝⣡⠀⠀⠀⠀⣴⠩⢰⠇⠂⠐⠀⠀⠁⠀⡄⠛⣿⠻⣿⡇⠀⠘⣿⣿⣿⣭⠀⠀⠡⠹⢠⡌⠰⣏⠾⣬⠳⣋⢾⣽⣞⡷⣿⣾
⢰⣁⢛⠒⡒⠲⡑⠄⡆⠻⣧⢩⢣⢮⣍⠷⣍⣚⣋⢊⡋⠀⢠⣶⡿⢓⠀⠁⠀⠀⠀⠀⡀⡀⠀⠃⠀⠙⠂⠦⡱⣄⡀⠈⢻⣿⣿⣆⠀⠀⢠⢀⢻⡄⡚⢧⣏⣷⣭⠶⣹⢎⣳⢧⣿
⢘⣿⡾⢆⡑⠢⢡⢐⠡⠂⣿⡎⠸⡈⡝⠶⠭⣝⢻⡜⢁⡀⠺⣻⣕⡚⡀⠐⢀⢤⡤⠤⠥⢁⣀⠀⠐⢦⡀⣴⣳⡿⣷⡀⢺⣿⣿⣟⠀⠀⠈⠌⣈⣧⢳⣌⣟⣻⣿⣶⣟⣾⣻⣾⣿
⢸⣍⡙⢢⠑⡡⢊⠞⡂⣶⢹⡷⢆⡱⠛⠛⠛⠛⢃⢜⠐⠀⠸⣿⣏⡴⠆⠀⢺⠗⡰⣚⠄⣧⠀⣷⠀⠘⣶⢠⣷⣽⣧⠓⣹⣿⣷⠽⠄⠠⠁⠜⠤⢺⠻⣎⠷⣹⢏⣿⣿⣿⣿⣿⣿
⠸⠿⣀⣣⢌⠰⣀⢆⡀⢛⠠⢚⠉⡛⣉⠋⡉⠉⣌⢰⠀⢠⠀⢼⡋⠀⠀⡀⠀⢰⡕⡱⠃⠆⠈⠀⠀⠀⠐⣿⣿⢿⡷⠀⣾⣿⣿⡑⠀⡄⡉⢎⠒⣡⢚⡽⠾⢧⠫⣜⣻⣿⣿⣧⣿
⠈⢴⠁⣛⣛⣛⣛⣋⣃⣉⣂⣁⠎⠱⠀⠆⡑⢃⠐⠓⣦⠀⠀⠀⠀⠀⠀⢁⣠⣾⣤⢱⢪⢁⠁⠀⠀⠀⠀⢈⣛⢿⠃⢠⣿⣿⣿⣿⣶⣦⣭⣤⣍⣂⢣⢆⡹⢦⠁⢆⠀⠄⠉⠉⠉
⢸⣾⣿⣟⢿⣿⡿⣿⣻⣿⣿⣼⢯⣶⢅⡂⢍⠂⢆⣐⠺⠀⠀⠀⠀⠀⠀⠡⡶⣿⠏⡜⠶⢈⠑⠀⠀⠀⠀⢀⠀⠌⢀⢼⣿⣤⠈⠉⠉⠠⠀⡖⠰⠀⣮⣙⣯⣳⠀⠠⠂⠌⡐⠀⡄
⢈⣙⡭⣩⠭⣍⠥⣩⢍⡭⢥⡴⣳⠶⠒⣘⣒⣮⣝⠲⣎⢥⢲⠐⠤⠈⠠⠀⠈⠀⠐⠀⠀⠀⠀⠀⠀⠀⠀⠀⡈⢂⠌⢢⢈⡛⠷⣶⣬⣄⡡⢈⠁⠀⢏⡽⢣⢟⡈⠤⠁⠀⠄⠈⠀
⢨⠷⣹⢥⡻⣬⣓⠷⣎⠽⣣⠚⢅⣴⣾⢻⣙⠶⣎⠯⣜⢪⡌⣇⠘⣀⠁⠠⠀⠀⠀⠀⠀⠀⠀⠀⠀⢀⠀⡐⠀⢎⠘⢤⢋⡝⡎⣄⠻⣳⡹⢳⣤⡈⢂⠌⠣⢌⠀⠀⠂⠄⠀⠀⠀
⢘⡿⢣⢟⡸⢣⢟⡼⣘⢧⠃⣼⣿⢿⡸⢧⣛⠿⣘⢤⣃⢇⡤⢃⡜⠠⡀⠃⠄⠃⢀⠀⠀⠀⢀⠀⠘⠀⢀⠀⠛⡀⠼⡘⢤⡘⢧⡘⢧⠤⢧⡼⣃⢿⣄⠘⠠⠄⠀⠀⡀⠀⠀⡀⠀
⠸⣜⡹⢊⠵⡩⢞⡼⣙⡎⢰⢫⡞⢧⢏⡧⢏⡳⡜⡲⡜⡬⢒⡍⢆⠱⡀⢑⠨⡐⢀⠂⠌⡐⠠⢈⠀⠂⢄⡈⠆⡑⢢⡙⢦⡙⢦⡙⡎⡝⣎⢲⠩⡖⣜⠻⣦⢈⠂⠀⠀⠐⠀⠀⠁
⠐⢦⠱⣉⠦⣑⢋⠴⡡⢰⣋⢧⢻⡜⣮⢵⢫⡵⣩⠕⣎⡱⡍⢦⢉⡆⣑⠂⡑⢌⠢⡑⠌⠤⡑⠠⠌⡌⠰⡐⢌⠰⢃⡜⢢⠝⣢⠣⡕⣩⠲⣡⢓⠸⢄⠣⠜⣆⠀⠈⠀⠀⠂⠁⠀
⠈⢆⠱⣀⠒⠤⢊⡒⢡⣗⠺⣌⠷⡞⡽⢎⡷⣱⢣⡛⡴⡱⢚⡔⠢⠜⡤⠓⡌⢂⠇⣍⠚⡰⢈⡱⢌⠒⡱⡘⡌⢎⡱⢌⢣⠚⡔⢣⡑⢆⠳⠰⣈⠱⡈⢆⠓⣹⡄⠁⢂⠀⠁⠀⠀

i took this from emojicombos
*/

#define VX 48
#define VY 32
#define VZ 48
#define V_WATER 9
#define V_REACH 7.0f
#define V_EYE 1.6f
#define V_GRAV -22.0f
#define V_JUMP 8.2f

#define INV_SQRT2 0.70710678118f

enum { AIR, GRASS, DIRT, MOAI, SAND, WATER, WOOD };
static unsigned char vox[VX][VY][VZ];
static const char *vox_label[6] = { "> grass", "> dirt", "> moai", "> sand", "> water", "> wood" };
static const Vec3f vox_col[7] = { {0,0,0}, {0.80f,0.60f,0.96f}, {0.46f,0.32f,0.18f}, {0.88f,0.72f,0.96f}, {0.86f,0.79f,0.50f}, {0.20f,0.42f,0.88f}, {0.92f,0.42f,0.67f} };
static const float vox_face[6] = { 0.75f, 0.85f, 1.0f, 0.5f, 0.65f, 0.7f }; // +-x/tb/+-z
static unsigned vseed = 1;
static int vmax = V_WATER;
static int vtgt[3] = { -1, -1, -1 };

static BOOL edge(BOOL now, BOOL *prev) { BOOL r = now && !*prev; *prev = now; return r; }

static unsigned vhash(int x, int y) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + vseed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float vgrad(int ix, int iy, float dx, float dy) {
    static const float g[8][2] = {
        {1,0},{-1,0},{0,1},{0,-1},
        {INV_SQRT2, INV_SQRT2}, {-INV_SQRT2, INV_SQRT2}, {INV_SQRT2, -INV_SQRT2}, {-INV_SQRT2, -INV_SQRT2}
    };
    unsigned h = vhash(ix, iy) & 7;
    return g[h][0] * dx + g[h][1] * dy;
}

static float PERLIN(float x, float y) {
    int xi = (int)floor(x), yi = (int)floor(y);
    float xf = x - xi, yf = y - yi;
    float u = xf * xf * xf * (xf * (xf * 6.0f - 15.0f) + 10.0f), v = yf * yf * yf * (yf * (yf * 6.0f - 15.0f) + 10.0f);
    float a = vgrad(xi, yi, xf, yf), b = vgrad(xi + 1, yi, xf - 1, yf);
    float c = vgrad(xi, yi + 1, xf, yf - 1), d = vgrad(xi + 1, yi + 1, xf - 1, yf - 1);
    float top = a + (b - a) * u, bot = c + (d - c) * u;
    return top + (bot - top) * v;
}

static BOOL vox_opq(int x, int y, int z) {
    if ((unsigned)x >= VX || (unsigned)y >= VY || (unsigned)z >= VZ) return FALSE;
    return vox[x][y][z] != AIR && vox[x][y][z] != WATER;
}
static signed char skyh[VX][VZ];
static void skycol(int x, int z) { int y = VY - 1; while (y >= 0 && !vox_opq(x, y, z)) y--; skyh[x][z] = y; }

//kinda scuffed but beep it
#define WSPREAD 4
#define WQN 1024
static struct { unsigned char x, y, z, l; } wq[WQN];
static int wq_h, wq_t;
static void wpush(int x, int y, int z, int l) {
    if (((wq_t + 1) & (WQN - 1)) == wq_h) return;
    wq[wq_t].x = x; wq[wq_t].y = y; wq[wq_t].z = z; wq[wq_t].l = l;
    wq_t = (wq_t + 1) & (WQN - 1);
}
static BOOL water_step(void) {
    static const int dx[4] = { 1, -1, 0, 0 }, dz[4] = { 0, 0, 1, -1 };
    int n = (wq_t - wq_h) & (WQN - 1); BOOL changed = FALSE;
    while (n--) {
        int x = wq[wq_h].x, y = wq[wq_h].y, z = wq[wq_h].z, l = wq[wq_h].l;
        wq_h = (wq_h + 1) & (WQN - 1);
        if (vox[x][y][z] != WATER) continue; // replacements
        if (y > 0 && vox[x][y - 1][z] == AIR) { vox[x][y - 1][z] = WATER; wpush(x, y - 1, z, WSPREAD); changed = TRUE; continue; }
        for (int i = 0; l > 1 && i < 4; i++) {
            int nx = x + dx[i], nz = z + dz[i];
            if ((unsigned)nx < VX && (unsigned)nz < VZ && vox[nx][y][nz] == AIR) {
                vox[nx][y][nz] = WATER; wpush(nx, y, nz, l - 1); changed = TRUE;
            }
        }
    }
    return changed;
}

static void vox_gen(unsigned seed) {
    vseed = seed | 1; memset(vox, 0, sizeof(vox)); vmax = V_WATER;
    for (int x = 0; x < VX; x++)
        for (int z = 0; z < VZ; z++) {
            float n = 0, amp = 1.0f, f = 0.045f;
            for (int o = 0; o < 4; o++, amp *= 0.5f, f *= 2.0f) n += amp * PERLIN(x * f + 100.0f, z * f + 100.0f);
            int h = (int)clampf(10.5f + n * 10.0f, 2.0f, VY - 4.0f);
            if (h > vmax) vmax = h;
            for (int y = 0; y <= h || y <= V_WATER; y++) { // lil oceans
                vox[x][y][z] = y == 0 ? MOAI :
                               y > h ? WATER :
                               y == h ? (h <= V_WATER + 1 ? SAND : GRASS) :
                               y > h - 3 ? DIRT : MOAI;
            }
        }
    wq_h = wq_t = 0;
    for (int x = 0; x < VX; x++) for (int z = 0; z < VZ; z++) skycol(x, z);
}

static BOOL vox_solid(float x, float y, float z) {
    float fx = x + VX * 0.5f, fz = z + VZ * 0.5f;
    if (fx < 0.0f || y < 0.0f || fz < 0.0f) return TRUE;
    int ix = (int)fx, iy = (int)y, iz = (int)fz;
    if (ix >= VX || iy >= VY || iz >= VZ) return TRUE;
    return vox[ix][iy][iz] != AIR && vox[ix][iy][iz] != WATER;
}

static BOOL vox_body(float x, float y, float z) {
    return vox_solid(x, y - V_EYE + 0.1f, z) || vox_solid(x, y - V_EYE * 0.5f, z) || vox_solid(x, y + 0.2f, z);
}

static BOOL in_water(float x, float y, float z) {
    float fx = x + VX * 0.5f, fz = z + VZ * 0.5f;
    if (fx < 0.0f || y < 0.0f || fz < 0.0f) return FALSE;
    int ix = (int)fx, iy = (int)y, iz = (int)fz;
    return ix < VX && iy < VY && iz < VZ && vox[ix][iy][iz] == WATER;
}


#define PEB_N 7
#define PEB_R 0.5f
#define PEB_SQ 0.85f
#define PEB_BOX 0.85f
#define PEB_RY (PEB_R * PEB_SQ * PEB_BOX) //halfheight
#define PEB_G -22.0f
#define PEB_BOUNCE 0.45f
#define PEB_HOP 9.0f
#define PEB_HSPD 3.0f
#define PEB_THROW 13.0f
#define INVD(a) (fabs(a) < 1e-8f ? 1e30f : 1.0f / fabs(a))
typedef struct { Vec3f pos, vel; float heading, sin_head, cos_head, timer, pupil_lx, pupil_ly, pupil_rx, pupil_ry; } Pebble;
static Pebble peb[PEB_N];
static int peb_held = -1;

static void peb_reset(void) {
    peb_held = -1;
    for (int i = 0; i < PEB_N; i++) {
        int x = VX / 2 + 2, z = VZ / 2, y;
        for (int k = 0; ; k++) {
            if (i || k) { x = 2 + (int)(dice_randf() * (VX - 4)); z = 2 + (int)(dice_randf() * (VZ - 4)); }
            y = VY - 1; while (y > 0 && !vox[x][y][z]) y--;
            if (vox[x][y][z] != WATER || k > 8) break;
        }
        float h = dice_randf() * 6.2832f;
        peb[i] = (Pebble){ .pos = V3(x - VX / 2 + 0.5f, y + 2.0f, z - VZ / 2 + 0.5f), .heading = h,
                           .sin_head = sinf(h), .cos_head = cosf(h), .timer = 0.5f + dice_randf() * 2.0f,
                           .pupil_lx = -0.40f + (dice_randf() - 0.5f) * 0.16f,
                           .pupil_ly = 0.25f + (dice_randf() - 0.5f) * 0.16f,
                           .pupil_rx = 0.40f + (dice_randf() - 0.5f) * 0.16f,
                           .pupil_ry = 0.25f + (dice_randf() - 0.5f) * 0.16f };
    }
}

static void vox_spawn(BaeState *s) {
    s->vy = 0.0f;
    int y = VY - 1;
    while (y > 0 && !vox[VX / 2][y][VZ / 2]) y--;
    s->cam_pos = V3(0.5f, y + 3.0f, 0.5f);
    peb_reset();
}

static int vox_cast(Vec3f ro, Vec3f rd, Vec3f inv_rd, int *hit, int *pre, int *face, float *dist, float maxd, BOOL skipw) {
    const int dim[3] = { VX, VY, VZ }, stride[3] = { VY * VZ, VZ, 1 };
    const unsigned char *vp = &vox[0][0][0];
    float o[3] = { ro.x + VX * 0.5f, ro.y, ro.z + VZ * 0.5f }, d[3] = { rd.x, rd.y, rd.z }, tm[3], td[3], t0 = 0.0f;
    float inv[3] = { inv_rd.x, inv_rd.y, inv_rd.z };
    int p[3], st[3], step[3];
    if (o[1] > vmax + 1) {
        if (d[1] >= 0.0f) return 0;
        t0 = (o[1] - (vmax + 1)) / -d[1];
        if (t0 > maxd) return 0;
        for (int i = 0; i < 3; i++) o[i] += d[i] * t0;
        maxd -= t0;
    }
    if (o[0] < 0.0f || o[0] >= VX || o[1] < 0.0f || o[2] < 0.0f || o[2] >= VZ) return 0;
    for (int i = 0; i < 3; i++) {
        p[i] = (int)o[i]; st[i] = d[i] > 0 ? 1 : -1; step[i] = st[i] * stride[i];
        td[i] = inv[i];
        tm[i] = inv[i] > 1e29f ? 1e30f : (d[i] > 0 ? p[i] + 1 - o[i] : o[i] - p[i]) * td[i]; // next bound
    }
    int idx = p[0] * stride[0] + p[1] * stride[1] + p[2];
    for (int n = 0; n < VX + VY + VZ; n++) {
        int a = tm[0] < tm[1] ? (tm[0] < tm[2] ? 0 : 2) : (tm[1] < tm[2] ? 1 : 2);
        if (tm[a] > maxd) return 0;
        float tc = tm[a];
        p[a] += st[a]; tm[a] += td[a]; idx += step[a];
        if ((unsigned)p[a] >= (unsigned)dim[a]) return 0;
        int b = vp[idx];
        if (b && !(skipw && b == WATER)) {
            *dist = tc + t0; *face = a * 2 + (st[a] > 0);
            for (int i = 0; i < 3; i++) hit[i] = pre[i] = p[i];
            pre[a] -= st[a];
            return b;
        }
        if (a == 1 && st[1] > 0 && p[1] > vmax) return 0;
    }
    return 0;
}

static float vox_ao(const int *p, int a, float fu, float fv) {
    static const int au[3] = {1, 0, 0}, av[3] = {2, 2, 1};
    int u = au[a], v = av[a]; float c[2][2];
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++) {
            int su = i ? 1 : -1, sv = j ? 1 : -1, q[3] = { p[0], p[1], p[2] };
            q[u] += su; int s1 = vox_opq(q[0], q[1], q[2]);
            q[u] = p[u]; q[v] += sv; int s2 = vox_opq(q[0], q[1], q[2]);
            q[u] += su; int s3 = vox_opq(q[0], q[1], q[2]);
            c[i][j] = (s1 && s2) ? 0.0f : (3 - s1 - s2 - s3) / 3.0f;
        }
    fu = clampf(fu, 0.0f, 1.0f); fv = clampf(fv, 0.0f, 1.0f);
    float lo = c[0][0] + (c[1][0] - c[0][0]) * fu, hi = c[0][1] + (c[1][1] - c[0][1]) * fu;
    return lo + (hi - lo) * fv;
}

static float vox_sky(const int *p) {
    static const int dx[5] = {0, 1, -1, 0, 0}, dz[5] = {0, 0, 0, 1, -1};
    int n = 0;
    for (int i = 0; i < 5; i++) {
        int x = p[0] + dx[i], z = p[2] + dz[i];
        n += ((unsigned)x >= VX || (unsigned)z >= VZ) ? 1 : p[1] > skyh[x][z];
    }
    return n * 0.2f;
}

static float vox_tex(int b, int axis, const int *h, float tu, float tv) { //*gpt
    unsigned r;
    if (b == DIRT) {
        r = vhash((int)(tu * 8) + h[0] * 8 + h[2] * 400, (int)(tv * 8) + h[1] * 8 + axis * 997);
        return (r & 15) == 0 ? 0.55f : 0.78f + 0.3f * ((r >> 8) & 255) / 255.0f;
    }
    if (b == WOOD) {
        int row = (int)(tv * 4); float v4 = tv * 4 - row, u = tu + (row & 1) * 0.5f;
        u -= (int)u;
        if (v4 < 0.1f || u < 0.04f) return 0.6f;
        r = vhash(row + h[1] * 4, h[0] + h[2] * 64 + axis * 5000);
        return (0.85f + 0.2f * (r & 255) / 255.0f) * (0.95f + 0.05f * sinf(tu * 40.0f + row * 5.0f + (r >> 8 & 7)));
    }
    if (b == MOAI && axis != 1) {
        float x = fabs(tu - 0.5f), v = tv;
        float width = 0.22f + (1.0f - v) * 0.13f; if (x > width || v < 0.06f || v > 0.94f) return 0.8f;
        if (v > 0.60f && v < 0.64f && x > 0.09f && x < 0.2f) return 0.45f;
        if (x < 0.06f && v > 0.3f && v < 0.66f) return 1.15f;
        if (x < 0.09f && v > 0.3f && v < 0.58f) return 0.65f;
        if (v > 0.17f && v < 0.23f && x < 0.15f) return 0.5f;
    }
    return 1.0f;
}

static Vec3f vox_shade(Vec3f ro, Vec3f rd, int b, int *h, int f, float t, float fogd) {
    if (b == GRASS && f != 2) b = DIRT;
    float br = vox_face[f] * (0.9f + 0.1f * (vhash(h[0] + h[2] * 64, h[1]) & 255) / 255.0f);
    float q[3] = { ro.x + rd.x * t + VX * 0.5f, ro.y + rd.y * t, ro.z + rd.z * t + VZ * 0.5f };//vary stuff
    static const int ax_u[3] = {1, 0, 0}, ax_v[3] = {2, 2, 1};
    int axis = f >> 1;
    float fu = q[ax_u[axis]] - h[ax_u[axis]];
    float fv = q[ax_v[axis]] - h[ax_v[axis]];
    if (fu < 0.04f || fu > 0.98f || fv < 0.04f || fv > 0.98f) br *= 0.96f;
    if (b != WATER) {
        int pre[3] = { h[0], h[1], h[2] };
        pre[axis] += (f & 1) ? -1 : 1;
        float tu = q[axis == 0 ? 2 : 0] - h[axis == 0 ? 2 : 0], tv = q[axis == 1 ? 2 : 1] - h[axis == 1 ? 2 : 1];
        br *= vox_tex(b, axis, h, clampf(tu, 0.0f, 0.999f), clampf(tv, 0.0f, 0.999f))
            * (0.55f + 0.45f * vox_ao(pre, axis, fu, fv)) * (0.6f + 0.4f * vox_sky(pre));
    }
    if (h[0] == vtgt[0] && h[1] == vtgt[1] && h[2] == vtgt[2]) br *= 1.35f;
    Vec3f c = V3_SCALE(vox_col[b], br);
    return fogd < FOG_NEAR ? c : fog_sky(c, fogd);
}

static float peb_hit(const Pebble *p, Vec3f ro, Vec3f rd, Vec3f *q, Vec3f *n) { //*gpt
    Vec3f oc = V3_SUB(p->pos, ro), w = V3_SUB(ro, p->pos);
    float bb = V3_DOT(oc, rd);
    if (bb < -PEB_R || V3_DOT(oc, oc) - bb * bb > PEB_R * PEB_R) return -1.0f; // bounding sphere
    float O[3] = { w.z * p->sin_head - w.x * p->cos_head, w.y / PEB_SQ, w.x * p->sin_head + w.z * p->cos_head };
    float D[3] = { rd.z * p->sin_head - rd.x * p->cos_head, rd.y / PEB_SQ, rd.x * p->sin_head + rd.z * p->cos_head };
    float a = D[0]*D[0] + D[1]*D[1] + D[2]*D[2], b = O[0]*D[0] + O[1]*D[1] + O[2]*D[2];
    float disc = b * b - a * (O[0]*O[0] + O[1]*O[1] + O[2]*O[2] - PEB_R * PEB_R);
    if (disc < 0.0f) return -1.0f;
    float sq = sqrt(disc), te = (-b - sq) / a, tx = (-b + sq) / a, B = PEB_R * PEB_BOX;
    int ax = -1;
    for (int i = 0; i < 3; i++) {
        if (fabs(D[i]) < 1e-8f) { if (fabs(O[i]) > B) return -1.0f; continue; }
        float t1 = (-B - O[i]) / D[i], t2 = (B - O[i]) / D[i];
        if (t1 > t2) { float t = t1; t1 = t2; t2 = t; }
        if (t1 > te) { te = t1; ax = i; }
        if (t2 < tx) tx = t2;
    }
    if (te > tx || te < SHADOW_BIAS) return -1.0f;
    float L[3] = { O[0] + D[0] * te, O[1] + D[1] * te, O[2] + D[2] * te };
    if (q) *q = V3(L[0] / PEB_R, L[1] / PEB_R, L[2] / PEB_R);
    if (n) {
        Vec3f l = V3(L[0] / PEB_R, L[1] / PEB_R, L[2] / PEB_R);
        if (ax >= 0) { l = V3(0, 0, 0); (&l.x)[ax] = D[ax] > 0.0f ? -1.0f : 1.0f; } // flat face
        *n = V3(p->sin_head * l.z - p->cos_head * l.x, l.y, p->sin_head * l.x + p->cos_head * l.z);
    }
    return te;
}


static Vec3f peb_shade(Vec3f q, Vec3f n, const Pebble *p) {
    float g = 0.5f + 0.1f * sinf(q.x * 7.0f + q.y * 3.0f) * sinf(q.z * 6.0f - q.x * 2.0f);
    Vec3f c = V3(g, g, g);

    if (q.z > 0.3f) {
        float el = (q.x + 0.40f) * (q.x + 0.40f) + (q.y - 0.25f) * (q.y - 0.25f);
        float er = (q.x - 0.40f) * (q.x - 0.40f) + (q.y - 0.25f) * (q.y - 0.25f);

        float pl = (q.x - p->pupil_lx) * (q.x - p->pupil_lx) + (q.y - p->pupil_ly) * (q.y - p->pupil_ly);
        float pr = (q.x - p->pupil_rx) * (q.x - p->pupil_rx) + (q.y - p->pupil_ry) * (q.y - p->pupil_ry);

        if (el < 0.06f || er < 0.06f) c = pl < 0.015f || pr < 0.015f ? V3(0.02f, 0.02f, 0.02f) : V3(1, 1, 1);
        else if (fabs(q.x) + fabs(q.y - 0.65f) < 0.13f) c = V3(0.65f, 0.25f, 0.95f); //jem
        else if (q.y < 0.0f && q.y > -0.4f && fabs(q.x) < 0.12f) { //v
            float smile_y = -0.24f + fabs(q.x) * 0.65f;
            if (fabs(q.y - smile_y) < 0.02f) c = V3(0.08f, 0.03f, 0.08f);
        }
    }
    return V3_SCALE(c, 0.55f + 0.45f * clampf(V3_DOT(n, V3(0.45f, 0.8f, 0.4f)), 0.0f, 1.0f));
}

static void comp_cam_basis(BaeState *s, Vec3f *f, Vec3f *r, Vec3f *u) {
    float cy = cosf(s->yaw), sy = sinf(s->yaw), cp = cosf(s->pitch), sp = sinf(s->pitch);
    *f = V3(-sy * cp, sp, -cy * cp); *r = V3(cy, 0, -sy); *u = V3(sy * sp, cp, cy * sp);
}

static int nearest_peb(BaeState *s) {
    Vec3f f, r, u; comp_cam_basis(s, &f, &r, &u);
    int best = -1, h[3], pr[3], fc; float t, bt = V_REACH;
    for (int i = 0; i < PEB_N; i++) {
        float tp = peb_hit(&peb[i], s->cam_pos, f, NULL, NULL);
        if (tp > 0.0f && tp < bt) { bt = tp; best = i; }
    }
    return best >= 0 && !vox_cast(s->cam_pos, f, V3(INVD(f.x), INVD(f.y), INVD(f.z)), h, pr, &fc, &t, bt, TRUE) ? best : -1;
}

static void peb_yeet(BaeState *s) {
    Vec3f f, r, u; comp_cam_basis(s, &f, &r, &u);
    Pebble *p = &peb[peb_held];
    p->vel = V3_ADD(V3_SCALE(f, PEB_THROW), V3(0, 2.0f, 0)); p->timer = 2.0f;
    peb_held = -1; s->frame_yabai = TRUE;
}

static void peb_update(BaeState *s, float dt) {
    Vec3f f, r, u; comp_cam_basis(s, &f, &r, &u);
    for (int k = 0; k < PEB_N; k++) {
        Pebble *p = &peb[k]; Vec3f old = p->pos;
        if (k == peb_held) {
            p->pos = V3_SUB(V3_ADD(s->cam_pos, V3_ADD(V3_SCALE(f, 1.1f), V3_SCALE(r, 0.6f))), V3_SCALE(u, 0.45f));
            p->vel = V3(0, 0, 0); p->heading = s->yaw;
        } else {
            float *P = &p->pos.x, *V = &p->vel.x;
            if (vox_solid(P[0], P[1], P[2])) P[1] += 0.5f;
            if (vox_solid(P[0], P[1] - PEB_RY - 0.05f, P[2])) {
                float fr = clampf(1.0f - 8.0f * dt, 0.0f, 1.0f);
                V[0] *= fr; V[2] *= fr;
                if (fabs(V[0]) + fabs(V[2]) < 0.5f && (p->timer -= dt) < 0.0f) {
                    p->heading = dice_randf() * 6.2832f;
                    V[0] = sinf(p->heading) * PEB_HSPD; V[2] = cosf(p->heading) * PEB_HSPD; V[1] = PEB_HOP;
                    p->timer = 1.0f + dice_randf() * 2.0f;
                }
            }

            V[1] = clampf(V[1] + PEB_G * dt, -15.0f, 20.0f);
            for (int a = 0; a < 3; a++) {
                float n[3] = { P[0], P[1], P[2] }, q[3];
                n[a] += V[a] * dt;
                memcpy(q, n, sizeof(q));
                q[a] += (V[a] > 0 ? 1.0f : -1.0f) * (a == 1 ? PEB_RY : PEB_R);
                if (vox_solid(q[0], q[1], q[2])) V[a] = (a == 1 && fabs(V[a]) < 2.0f) ? 0.0f : -V[a] * PEB_BOUNCE;
                else P[a] = n[a];
            }
        }
        p->sin_head = sinf(p->heading); p->cos_head = cosf(p->heading);
        if (p->pos.x != old.x || p->pos.y != old.y || p->pos.z != old.z) s->frame_yabai = TRUE;
    }
    for (int i = 0; i < PEB_N; i++) //social distancing
        for (int j = i + 1; j < PEB_N; j++) {
            if (i == peb_held || j == peb_held) continue;
            Vec3f d = V3_SUB(peb[j].pos, peb[i].pos); float l2 = V3_DOT(d, d);
            if (l2 > 0.64f || l2 < 1e-6f) continue;
            d.y = 0.0f;
            Vec3f push = V3_SCALE(d, 0.5f * (0.8f / sqrt(l2) - 1.0f));
            peb[j].pos = V3_ADD(peb[j].pos, push); peb[i].pos = V3_SUB(peb[i].pos, push);
            s->frame_yabai = TRUE;
        }
}

static Vec3f vox_trace(Vec3f ro, Vec3f rd, Vec3f inv_rd) {
    int h[3], pr[3], f; float t, tp = -1.0f;
    Vec3f pq = V3(0, 0, 0), pn = V3(0, 0, 0);
    const Pebble *pp = NULL;
    for (int i = 0; i < PEB_N; i++) {
        Vec3f q, n; float u = peb_hit(&peb[i], ro, rd, &q, &n);
        if (u > 0.0f && (tp < 0.0f || u < tp)) { tp = u; pq = q; pn = n; pp = &peb[i]; }
    }
    int b = vox_cast(ro, rd, inv_rd, h, pr, &f, &t, tp > 0.0f ? tp : FOG_FAR, FALSE);
    if (!b) return tp > 0.0f ? peb_shade(pq, pn, pp) : sky(clampf(rd.y, 0.0f, 1.0f));
    Vec3f c = vox_shade(ro, rd, b, h, f, t, t);
    if (b != WATER) return c;
    
    //water
    Vec3f o2 = V3_AT(ro, rd, t + 0.001f); float t2 = 0.0f, lim = FOG_FAR - t;
    BOOL pb = tp > t && tp - t < lim;
    int b2 = vox_cast(o2, rd, inv_rd, h, pr, &f, &t2, pb ? tp - t : lim, TRUE);
    if (!b2 && pb) t2 = tp - t;
    Vec3f back = b2 ? vox_shade(o2, rd, b2, h, f, t2, t + t2) : pb ? peb_shade(pq, pn, pp) : sky(clampf(rd.y, 0.0f, 1.0f));
    float a = clampf(0.45f + 0.1f * t2, 0.45f, 0.9f);
    return V3_ADD(V3_SCALE(c, a), V3_SCALE(back, 1.0f - a));
}

static void vox_mod(BaeState *s, BOOL brk, BOOL put) {
    int h[3], pr[3], f; float t;
    vtgt[0] = -1;
    int center = (RENDER_H / 2) * RENDER_W + RENDER_W / 2;
    if (!s->rays_valid || !vox_cast(s->cam_pos, s->ray_dirs[center], voxel_inv_dirs[center], h, pr, &f, &t, V_REACH, TRUE)) return;
    for (int i = 0; i < 3; i++) vtgt[i] = h[i];
    Vec3f c = s->cam_pos;
    int cc[3] = { (int)floor(c.x + VX * 0.5f), (int)floor(c.y), (int)floor(c.z + VZ * 0.5f) };
    if (brk && h[1] > 0) { vox[h[0]][h[1]][h[2]] = AIR; skycol(h[0], h[2]); } //bedrock
    else if (put && (pr[1] > vmax ? vmax = pr[1] : 0, 1) && !(cc[0] == pr[0] && cc[2] == pr[2] && pr[1] <= cc[1] && pr[1] >= (int)floor(c.y - V_EYE + 0.1f))) {
        vox[pr[0]][pr[1]][pr[2]] = s->blocktype + 1; skycol(pr[0], pr[2]);
        if (s->blocktype + 1 == WATER) wpush(pr[0], pr[1], pr[2], WSPREAD);
    }
    else return;
    s->frame_yabai = TRUE;
    s->next_row = 0; is_dirty(TRUE);
}

static BOOL moving(BaeState *s) {
    return kb_is_key_pressed(SCAN_CODE_KEY_W) || kb_is_key_pressed(SCAN_CODE_KEY_S) ||
           kb_is_key_pressed(SCAN_CODE_KEY_A) || kb_is_key_pressed(SCAN_CODE_KEY_D) ||
           kb_is_key_pressed(SCAN_CODE_KEY_SPACE) || kb_is_key_pressed(SCAN_CODE_KEY_LEFT_SHIFT) ||
           s->mouse_locked || (s->voxel_mode && !s->grounded);
}

static void render_rows(BaeState *s) {
    SCENE(s);

    if (s->voxel_mode && !s->frame_yabai && s->next_row == 0 &&
        !s->break_pending && !s->place_pending)
        return;

    if (!s->rays_valid)
        comp_rays(s, (float)(s->win->width - 4) / (float)(s->win->height - 24));

    if (s->voxel_mode) {
        BOOL brk = s->break_pending, put = s->place_pending;
        s->break_pending = s->place_pending = FALSE;
        vox_mod(s, brk, put);
    }

    if (s->next_row == 0) s->checker_par ^= 1;
    int end = s->next_row + (s->voxel_mode ? RENDER_H : moving(s) ? 100 : ROWS_PER_TICK);
    if (end > RENDER_H) end = RENDER_H;

    if (s->voxel_mode) {
        for (int py = s->next_row; py < end; py++) {
            uint32 *row = &s->framebuf[py * RENDER_W];
            if (py % VOX_STEP) {
                memcpy(row, row - (py % VOX_STEP) * RENDER_W, sizeof(uint32) * RENDER_W);
                continue;
            }
            for (int px = 0; px < RENDER_W; px += VOX_STEP) {
                uint32 c = col_to_u32(vox_trace(s->cam_pos, s->ray_dirs[py * RENDER_W + px], voxel_inv_dirs[py * RENDER_W + px]));
                for (int k = 0; k < VOX_STEP && px + k < RENDER_W; k++) row[px + k] = c;
            }
        }
    } else
    
    for (int py = s->next_row; py < end; py++) {
        int rp = (py & 1) ^ s->checker_par;
        for (int px = 0; px < RENDER_W; px++) {
            uint32 *o = &s->framebuf[py * RENDER_W + px];
            if ((px & 1) == rp) {
                *o = col_to_u32(trace(s->cam_pos, s->ray_dirs[py * RENDER_W + px], s, 0));
            }
            else *o = *(o + (px > 0 ? -1 : 1));
        }
    }

    s->next_row = end;
    if (s->next_row >= RENDER_H) {
        s->next_row = 0;
        if (!s->voxel_mode) PP_ani(s);
        uint32 *tmp = s->front; s->front = s->framebuf; s->framebuf = tmp;
        if (s->voxel_mode) s->frame_yabai = FALSE;
    }
}

static void render_baetracer(Window *win) {
    BaeState *s = (BaeState*)get_process(win->pid)->data;
    if (!s) return;

    int cx = win->x + 2, cy = win->y + 22, cw = win->width - 4, ch = win->height - 24;
    if (cw <= 0 || ch <= 0) return;

    if ((float)cw / (float)ch != s->last_aspect) {
        s->rays_valid = 0;
        if (s->voxel_mode) {
            s->frame_yabai = TRUE;
            s->next_row = 0;
        }
    }
    render_rows(s);

    if ((!s->voxel_mode && s->dice && !s->dice->at_rest) || s->voxel_mode || s->next_row != 0 || moving(s)) is_dirty(TRUE);

    static int x_map[1024], x_map_cw = 0;
    int draw_w = cw < 1024 ? cw : 1024;
    if (x_map_cw != cw) {
        for (int sx = 0; sx < draw_w; sx++) x_map[sx] = sx * RENDER_W / cw;
        x_map_cw = cw;
    }
    uint32 sw = vbe_get_width();
    for (int sy = 0; sy < ch; sy++) {
        uint32 *src = &s->front[(sy * RENDER_H / ch) * RENDER_W], *dst = &g_back_buffer[(cy + sy) * sw + cx];
        for (int sx = 0; sx < draw_w; sx++) dst[sx] = src[x_map[sx]];
    }
    char label[32];
    snprintf(label, sizeof(label), "[B] to reroll!", vox_label[s->blocktype]);
    if (s->voxel_mode) {
        uint32 crosshair = vtgt[0] >= 0 ? 0xFF80FF80 : 0xFFFF8080;
        for (int i = -4; i <= 4; i++) {
            g_back_buffer[(cy + ch / 2) * sw + cx + cw / 2 + i] = crosshair;
            g_back_buffer[(cy + ch / 2 + i) * sw + cx + cw / 2] = crosshair;
        }
        snprintf(label, sizeof(label), "[E] %s", vox_label[s->blocktype]);
    }
    text("[P] switch mode", win->x + 4, win->y + 26, RGB(250, 245, 20), FONT_KALNIA, true);
    text("[WASD] to move", win->x + 4, win->y + win->height - 60, RGB(250, 245, 20), FONT_KALNIA, true);
    text("[M] to look around", win->x + 4, win->y + win->height - 40, RGB(250, 245, 20), FONT_KALNIA, true);
    text(label, win->x + 4, win->y + win->height - 20, RGB(250, 245, 20), FONT_KALNIA, true);
}

void exit_baetracer(Window *win) {
    sneaky_bae = FALSE;

    BaeState *s = (BaeState*)get_process(win->pid)->data;
    if (s) {
        if (s->framebuf) kfree(s->framebuf);
        if (s->front) kfree(s->front);
        if (s->ray_dirs) kfree(s->ray_dirs);
        if (s->dice) kfree(s->dice);
        kfree(s);
        get_process(win->pid)->data = NULL;
    }
    free_paintings();
}

void launch_Baetracer_d() {
    Process *p = create_process("Baetracer");
    BaeState *s = (BaeState*)kmalloc(sizeof(BaeState));
    memset(s, 0, sizeof(BaeState));

    sky_init();
    load_paintings();
    s->framebuf = (uint32*)kmalloc(sizeof(uint32) * RENDER_W * RENDER_H);
    s->front = (uint32*)kmalloc(sizeof(uint32) * RENDER_W * RENDER_H);
    memset(s->front, 0, sizeof(uint32) * RENDER_W * RENDER_H);
    s->ray_dirs = (Vec3f*) kmalloc(sizeof(Vec3f) * RENDER_W * RENDER_H);
    s->cam_pos = V3(0.0f, 1.5f, 1.6f);
    s->ambient = V3(0.25f, 0.25f, 0.25f);

    // COUNCILRYS
    s->sphere_count = 7;
    s->spheres[0] = (Sphere){{0,2.8f,-3}, {0.75f}, {1.00f,0.85f,0.10f}, 48, 0.15f};
    s->spheres[1] = (Sphere){{0,2.8f,-3}, {0.50f}, {0.15f,0.35f,1.00f}, 40, 0.12f};
    s->spheres[2] = (Sphere){{0,2.8f,-3}, {0.46f}, {0.25f,0.90f,0.35f}, 36, 0.10f};
    s->spheres[3] = (Sphere){{0,2.8f,-3}, {0.44f}, {0.95f,0.10f,0.10f}, 36, 0.10f};
    s->spheres[4] = (Sphere){{0,2.8f,-3}, {0.40f}, {0.65f,0.40f,0.15f}, 24, 0.08f};
    s->spheres[5] = (Sphere){{0,2.8f,-3}, {0.38f}, {1.00f,0.07f,0.57f}, 52, 0.18f};

    s->light_count = 1;
    s->lights[0] = (Light){{0.0f, 6.0f, -1.6f}, {1.0f, 0.88f, 0.96f}};
    s->spheres[6] = (Sphere){{0.0f, 7.0f, -1.6f}, {0.42f}, {1.0f, 0.95f, 0.80f}, 0, 0, 1.6f};

    p->data = s;
    Window *win = window(p->pid, "Baetracer", -1,-1, 428, 320);
    s->win = win;

    win->min_width = 428;
    win->min_height = 320;
    win->content_renderer = render_baetracer;
    win->animated_refresh = TRUE;
    win->on_close = exit_baetracer;

    s->dice = spawn_dice(0xBAE5EEDu);
    vox_gen(0xC0FFEEu);
}

static float normalize_angle(float a) {
    while (a > 3.14159f) a -= 6.28318f;
    while (a < -3.14159f) a += 6.28318f;
    return a;
}

#define CAM_R 0.3f
static BOOL cam_blocked(float x, float y, float z) {
    if (!(fabs(x) < ROOM_X + CAM_R && z > ROOM_Z_BACK - CAM_R && z < ROOM_Z_FRONT + CAM_R && y < ROOM_TOP + CAM_R))
        return FALSE;
    if (fabs(x) < ROOM_X - CAM_R && z > ROOM_Z_BACK + CAM_R && z < ROOM_Z_FRONT - CAM_R && y < ROOM_TOP - CAM_R)
        return FALSE;
    if (fabs(x - DOOR_CX) < DOOR_HW - CAM_R && z >= ROOM_Z_FRONT - CAM_R - 0.001f && y < DOOR_TOP - 0.1f)
        return FALSE;
    return TRUE;
}

static BOOL blocked(BaeState *s, float x, float y, float z) { return s->voxel_mode ? vox_body(x, y, z) : cam_blocked(x, y, z); }

void SCENE(BaeState *s) {
    extern uint32 timer_ticks, g_timer_hz;
    extern int g_mouse_x_pos, g_mouse_y_pos;
    uint32 now = timer_ticks;
    BOOL mk = kb_is_key_pressed(SCAN_CODE_KEY_M), bk = kb_is_key_pressed(SCAN_CODE_KEY_B);
    BOOL m_edge = mk && !s->m_pressed;
    BOOL b_edge = bk && !s->b_pressed;
    BOOL p_edge = edge(kb_is_key_pressed(SCAN_CODE_KEY_P), &s->p_pressed);
    BOOL swap_edge = edge(kb_is_key_pressed(SCAN_CODE_KEY_E), &s->e_pressed);
    BOOL left_down = g_status.left_button;
    BOOL right_down = g_status.right_button || g_r_clicked;
    BOOL left_edge = left_down && !s->left_mouse_pressed;
    BOOL right_edge = right_down && !s->right_mouse_pressed;
    s->m_pressed = mk;
    s->b_pressed = bk;
    s->left_mouse_pressed = left_down;
    s->right_mouse_pressed = right_down;

    if (m_edge) s->mouse_locked = !s->mouse_locked;
    if (b_edge) {
        unsigned seed = (unsigned int)(mouse_getx()*7919 + mouse_gety()*6271);
        if (s->voxel_mode) {
            vox_gen(seed + now);
            vox_spawn(s);
            s->frame_yabai = TRUE;
            s->rays_valid = 0;
            s->next_row = 0;
        }
        else { if (s->dice) kfree(s->dice); s->dice = spawn_dice(seed); }
    }
    if (p_edge) {
        if (!s->voxel_mode) {
            s->saved_cam = s->cam_pos;
            s->saved_yaw = s->yaw;
            s->saved_pitch = s->pitch;
            vox_spawn(s);
            s->pitch = -0.7f;
            s->voxel_mode = TRUE;
            s->frame_yabai = TRUE;
        } else {
            s->cam_pos = s->saved_cam;
            s->yaw = s->saved_yaw;
            s->pitch = s->saved_pitch;
            s->voxel_mode = FALSE;
        }
        s->rays_valid = 0;
        s->next_row = 0; is_dirty(TRUE);
    }
    if (s->voxel_mode) {
        if (swap_edge) s->blocktype = (s->blocktype + 1) % 6;
        int mouse_x = mouse_getx(), mouse_y = mouse_gety();
        int controls_h = 124;
        BOOL in_view = s->win->active &&
            mouse_x >= s->win->x + 2 && mouse_x < s->win->x + s->win->width - 2 &&
            mouse_y >= s->win->y + 22 &&
            mouse_y < s->win->y + s->win->height - controls_h - 2;
        if (in_view && left_edge) { if (peb_held >= 0) peb_yeet(s); else s->break_pending = TRUE; }
        if (in_view && right_edge) {
            int g = peb_held < 0 ? nearest_peb(s) : -1;
            if (g >= 0) { peb_held = g; s->frame_yabai = TRUE; } else s->place_pending = TRUE;
        }
    }

    if (now == s->last_render_tick) return;
    float dt = fminf((float)(now - s->last_render_tick) / (float)g_timer_hz, 0.05f);
    s->last_render_tick = now;

    if (s->mouse_locked && s->win->active) {
        int cx = s->win->x + (s->win->width / 2), cy = s->win->y + (s->win->height / 2);
        int dx = mouse_getx() - cx, dy = mouse_gety() - cy;

        if (dx != 0 || dy != 0) {
            s->yaw = normalize_angle(s->yaw - dx * 0.005f);
            s->pitch = clampf(normalize_angle(s->pitch - dy * 0.005f), -1.5f, 1.5f);
            s->rays_valid = 0;
            if (s->voxel_mode) s->frame_yabai = TRUE;
        }
        g_mouse_x_pos = cx; g_mouse_y_pos = cy;
        sneaky_bae = TRUE;
    } else { s->mouse_locked = FALSE; sneaky_bae = FALSE; }

    float speed = 0.12f, cz = cosf(s->yaw), sz = sinf(s->yaw);

    #define KEY(k) (kb_is_key_pressed(k) ? 1.0f : 0.0f)
    float fw = KEY(SCAN_CODE_KEY_W) - KEY(SCAN_CODE_KEY_S), st = KEY(SCAN_CODE_KEY_D) - KEY(SCAN_CODE_KEY_A);
    float mx = (cz * st - sz * fw) * speed, mz = (-cz * fw - sz * st) * speed;
    float my = (KEY(SCAN_CODE_KEY_SPACE) - KEY(SCAN_CODE_KEY_LEFT_SHIFT)) * 3.5f * dt;
    if (s->voxel_mode) { //manip gravity for water
        BOOL sw = in_water(s->cam_pos.x, s->cam_pos.y - V_EYE * 0.5f, s->cam_pos.z);
        if (sw) { mx *= 0.5f; mz *= 0.5f; }
        if (KEY(SCAN_CODE_KEY_SPACE) > 0.0f && s->grounded) s->vy = V_JUMP;
        s->vy = clampf(s->vy + (sw ? V_GRAV * 0.25f : V_GRAV) * dt, -15.0f, 20.0f);
        if (sw) { //*gpt
            s->vy -= s->vy * 3.0f * dt;
            if (KEY(SCAN_CODE_KEY_SPACE) > 0.0f) {
                Vec3f p = s->cam_pos;
                BOOL lip = (mx != 0.0f || mz != 0.0f) && !in_water(p.x, p.y, p.z) &&
                           (vox_body(p.x + mx, p.y, p.z) || vox_body(p.x, p.y, p.z + mz));
                s->vy = lip ? V_JUMP : 4.0f;
            }
        }
        my = s->vy * dt; s->grounded = FALSE;
    }
    #undef KEY

    Vec3f old_cam = s->cam_pos;
    Vec3f c = old_cam;
    if (!blocked(s, c.x + mx, c.y, c.z)) c.x += mx;
    if (!blocked(s, c.x, c.y, c.z + mz)) c.z += mz;
    if (!blocked(s, c.x, c.y + my, c.z)) c.y += my;
    else if (s->voxel_mode) { s->grounded = my < 0.0f; s->vy = 0.0f; }
    c.y = clampf(c.y, FLOOR_Y + 0.15f, 25.0f);
    s->cam_pos = c;
    
    if (s->voxel_mode &&
        (c.x != old_cam.x || c.y != old_cam.y || c.z != old_cam.z))
        s->frame_yabai = TRUE;

    if (s->voxel_mode) {
        static float wacc;
        if ((wacc += dt) > 0.15f) { wacc = 0.0f; if (water_step()) s->frame_yabai = TRUE; }
        peb_update(s, dt); return;
    }

    // COUNCILRYS
    s->angle += 1.2f * dt;
    static const float orbit_x[6] = { 3.20f, 2.20f, 2.45f, 1.20f, 2.80f, 2.00f };
    static const float orbit_z[6] = { 2.35f, 1.65f, 1.85f, 0.90f, 2.10f, 1.50f };
    static const float bob_amp[6] = { 0.20f, 0.14f, 0.18f, 0.10f, 0.16f, 0.13f };
    static const float bob_speed[6] = { 0.75f, 0.90f, 0.65f, 1.05f, 0.80f, 0.95f };

    for (int i = 0; i < 6; i++) {
        float phase = i * 1.0472f, a = s->angle + phase;
        s->spheres[i].center = V3(cosf(a) * orbit_x[i], 2.8f + sinf(s->angle * bob_speed[i] + phase) * bob_amp[i], -3.0f + sinf(a) * orbit_z[i]);
    }

    if (s->dice) tick_dice(s->dice, dt);
}