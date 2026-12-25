#ifndef KMATH_H
#define KMATH_H

#include "types.h"

static const sint16 sine_lut[256] = {
   0, 804, 1608, 2410, 3212, 4011, 4808, 5602,
   6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
   12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530,
   18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
   23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790,
   27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
   30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971,
   32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
   32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285,
   32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571,
   30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683,
   27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
   23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868,
   18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279,
   12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179,
   6393, 5602, 4808, 4011, 3212, 2410, 1608, 804,
   0, -804, -1608, -2410, -3212, -4011, -4808, -5602,
   -6393, -7179, -7962, -8739, -9512,-10278,-11039,-11793,
   -12539,-13279,-14010,-14732,-15446,-16151,-16846,-17530,
   -18204,-18868,-19519,-20159,-20787,-21403,-22005,-22594,
   -23170,-23731,-24279,-24811,-25329,-25832,-26319,-26790,
   -27245,-27683,-28105,-28510,-28898,-29268,-29621,-29956,
   -30273,-30571,-30852,-31113,-31356,-31580,-31785,-31971,
   -32137,-32285,-32412,-32521,-32609,-32678,-32728,-32757,
   -32767,-32757,-32728,-32678,-32609,-32521,-32412,-32285,
   -32137,-31971,-31785,-31580,-31356,-31113,-30852,-30571,
   -30273,-29956,-29621,-29268,-28898,-28510,-28105,-27683,
   -27245,-26790,-26319,-25832,-25329,-24811,-24279,-23731,
   -23170,-22594,-22005,-21403,-20787,-20159,-19519,-18868,
   -18204,-17530,-16846,-16151,-15446,-14732,-14010,-13279,
   -12539,-11793,-11039,-10278, -9512, -8739, -7962, -7179,
   -6393, -5602, -4808, -4011, -3212, -2410, -1608, -804,
};

#define PI 3.14159265358979323846f
#define E 2.71828182845904523536f

float sin_deg(int angle);
sint16 lut_sine(uint32 phase);
float cos_deg(int angle);
float sinf(float x);
float cosf(float x);

float floor(float x);
float fabs(float x);
long long power(long long base, unsigned int exp);
float sqrt(float x);
float invsqrt(float x);
float expf(float x);
float logf(float x);
float log10f(float x);
float atan2(float y, float x);

typedef struct { float x, y, z; } Vec3f;

#define V3(x, y, z) ((Vec3f){ x, y, z })
static inline Vec3f V3_ADD(Vec3f a, Vec3f b) { return V3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline Vec3f V3_SUB(Vec3f a, Vec3f b) { return V3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline Vec3f V3_SCALE(Vec3f a, float t) { return V3(a.x * t, a.y * t, a.z * t); }
static inline Vec3f V3_MUL(Vec3f a, Vec3f b) { return V3(a.x * b.x, a.y * b.y, a.z * b.z); }
static inline float V3_DOT(Vec3f a, Vec3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec3f V3_CROSS(Vec3f a, Vec3f b) { return V3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline Vec3f V3_NORM(Vec3f a) { float l = sqrt(V3_DOT(a, a)); if (l < 1e-5f) l = 1e-5f; return V3_SCALE(a, 1.0f / l); }
static inline Vec3f V3_REFL(Vec3f d, Vec3f n) { return V3_SUB(d, V3_SCALE(n, 2.0f * V3_DOT(d, n))); }
static inline Vec3f V3_AT(Vec3f o, Vec3f d, float t) { return V3_ADD(o, V3_SCALE(d, t)); }

float fminf(float a, float b);
float clampf(float x, float a, float b);
float smoothstepf(float a, float b, float x);
uint32 col_to_u32(Vec3f c);
#endif