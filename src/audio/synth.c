#include "synth.h"
#include "ac97.h"
#include "kheap.h"
#include "kmath.h"
#include "string.h"
#include "serial.h"

static uint32 g_rng = 0xB1B00144;
static inline sint16 rsamp(void) {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (sint16)(g_rng & 0xFFFF);
}

synth_buf_t* ac97_synth_generate(wave_type_t wave, uint32 freq_hz, uint32 duration_ms, uint8 volume, uint32 sample_rate) {
    if (sample_rate == 0) sample_rate = 48000;
    if (freq_hz == 0) freq_hz = 440;
    if (volume > 100) volume = 100;

    uint32 num_frames = (sample_rate * duration_ms) / 1000;
    uint32 num_samples = num_frames * 2;

    synth_buf_t* buf = (synth_buf_t*)kmalloc(sizeof(synth_buf_t));
    if (!buf) return NULL;

    buf->samples = (sint16*)kmalloc(num_samples * sizeof(sint16));
    buf->num_samples = num_samples;
    buf->sample_rate = sample_rate;

    if (!buf->samples) { kfree(buf); return NULL; }

    uint32 phase_step = (uint32)(((uint64)freq_hz << 32) / sample_rate);
    uint32 phase = 0;

    uint32 scale = (uint32)volume * 327;

    for (uint32 f = 0; f < num_frames; f++) {
        sint16 sample;

        switch (wave) {

        case WAVE_SINE:
            sample = (sint16)((lut_sine(phase) * scale) >> 15);
            break;

        case WAVE_SQUARE:
            sample = (phase < 0x80000000U) ? (sint16)(scale) : (sint16)(-scale);
            break;

        case WAVE_SAW:
            sample = (sint16)(((sint32)(phase >> 16) * scale) >> 15) - (sint16)scale;
            break;

        case WAVE_TRIANGLE: {
            uint32 p = phase;
            uint32 v;
            if (p < 0x40000000U) v = (uint32)(p >> 15);
            else if (p < 0xC0000000U) v = (uint32)(0x8000U) - (uint32)((p - 0x40000000U) >> 14);
            else v = -(uint32)(0x8000U) + (uint32)((p - 0xC0000000U) >> 15);
            sample = (sint16)((v * scale) >> 15);
            break;
        }

        case WAVE_NOISE:
        default:
            sample = (sint16)((rsamp() * scale) >> 15);
            phase = 0;
            break;
        }

        buf->samples[f * 2 + 0] = sample;
        buf->samples[f * 2 + 1] = sample;

        phase += phase_step;
    }

    return buf;
}

void ac97_synth_free(synth_buf_t* buf) {
    if (!buf) return;
    if (buf->samples) kfree(buf->samples);
    kfree(buf);
}

void ac97_play_synth(synth_buf_t* buf) {
    if (!buf || !buf->samples) return;
    ac97_play_buffer(buf->samples, buf->num_samples, (uint16)buf->sample_rate, buf->samples);
}

void ac97_play_synth_delayed(synth_buf_t* buf, uint32 delay_ms) {
    if (!buf || !buf->samples) return;
    ac97_play_buffer_delayed(buf->samples, buf->num_samples, (uint16)buf->sample_rate, buf->samples, delay_ms);
}

void ac97_synth_beep(void) {
    synth_buf_t* b = ac97_synth_generate(WAVE_SINE, 880, 120, 70, 48000);
    if (!b) return;
    ac97_play_synth(b);
    kfree(b);
}

void ac97_synth_dangit(void) {
    synth_buf_t* b = ac97_synth_generate(WAVE_SQUARE, 160, 250, 80, 48000);
    if (!b) return;
    ac97_play_synth(b);
    kfree(b);
}

void ac97_synth_tink(void) {
    synth_buf_t* b = ac97_synth_generate(WAVE_TRIANGLE, 1200, 40, 55, 48000);
    if (!b) return;
    ac97_play_synth(b);
    kfree(b);
}

void ac97_synth_laser(void) {
    const int steps = 8;
    const uint32 start_hz = 1800, end_hz = 300;
    const uint32 step_ms = 50;
    for (int i = 0; i < steps; i++) {
        uint32 freq = start_hz - ((start_hz - end_hz) * (uint32)i) / (steps - 1);
        synth_buf_t* b = ac97_synth_generate(WAVE_SAW, freq, step_ms, 72, 48000);
        if (!b) break;
        ac97_play_synth_delayed(b, i * step_ms);
        kfree(b);
    }
}

typedef struct {
    float a1, a2, b0;
    float y1, y2;
} formant_t;

static void formant_init(formant_t* f, float freq, float bw, float sr) {
    float r = expf(-PI * bw / sr);
    float cosw = cosf(2.0f * PI * freq / sr);
    f->a1 = 2.0f * r * cosw;
    f->a2 = -(r * r);
    f->b0 = 1.0f - r;
    f->y1 = f->y2 = 0.0f;
}

static inline float formant_tick(formant_t* f, float x) {
    float y = f->b0 * x + f->a1 * f->y1 + f->a2 * f->y2;
    f->y2 = f->y1;
    f->y1 = y;
    return y;
}

// ok woah I did a huge ass rework here :o
// every vowel should be largely unique hopefully, might need more finetuning

// modded from Peterson & Barney (1952), raised a bit
// https://praat.org/manual/Create_formant_table__Peterson___Barney_1952_.html
typedef enum { ENG_GLOTTAL = 0, ENG_WHISTLE, ENG_BOWED } engine_t;

typedef struct {
    float f[4], bw[4];
    float gain[3];
    float tune;

    engine_t engine;
    int src; //only for the glottal
    float oq_start, oq_target;

    float ring;
    float bright;
    float air;

    float twang, drive;
    float breath, shimmer;

    float room;
    float level; //norm
    float vib;
    float human;
} Voice;

static const Voice VOICES[VOWEL_COUNT] = {
    [VOWEL_A] = { .f={850,1220,2810,3000}, .bw={ 80, 90,120,300}, .gain={1.0f,0.70f,0.35f}, .tune=1.00f,
                  .engine=ENG_GLOTTAL, .src=SRC_GLOTTAL, .oq_start=0.72f, .oq_target=0.56f,
                  .ring=1.3f, .bright=1.35f, .air=0.25f, .twang=0.15f, .drive=0.08f,
                  .breath=14, .shimmer=3, .room=0.0f, .level=1.25f, .vib=1.55f, .human=1.0f },
    [VOWEL_E] = { .f={620,1350,2810,3000}, .bw={100,120,150,300}, .gain={1.0f,0.80f,0.40f}, .tune=0.45f,
                  .engine=ENG_GLOTTAL, .src=SRC_GLOTTAL, .oq_start=0.60f, .oq_target=0.42f,
                  .ring=1.8f, .bright=1.1f, .air=0.0f, .twang=0.25f, .drive=0.20f,
                  .breath=6, .shimmer=6, .room=0.0f, .level=0.87f, .vib=1.65f, .human=1.0f },
    [VOWEL_I] = { .f={400,1950,2810,3000}, .bw={120,150,170,300}, .gain={1.0f,0.50f,0.42f}, .tune=0.30f,
                  .engine=ENG_GLOTTAL, .src=SRC_GLOTTAL, .oq_start=0.92f, .oq_target=0.80f,
                  .ring=1.0f, .bright=1.0f, .air=0.0f, .twang=0.0f, .drive=0.0f,
                  .breath=40, .shimmer=10, .room=0.0f, .level=1.0f, .vib=1.55f, .human=1.0f },
    [VOWEL_O] = { .f={500, 950,2800,3000}, .bw={ 80, 90,120,300}, .gain={1.0f,0.70f,0.35f}, .tune=0.85f,
                  .engine=ENG_WHISTLE, .src=SRC_GLOTTAL, .oq_start=0.92f, .oq_target=0.80f,
                  .ring=1.0f, .bright=1.0f, .air=0.0f, .twang=0.80f, .drive=0.0f,
                  .breath=8, .shimmer=1, .room=0.20f, .level=0.59f, .vib=1.30f, .human=0.5f },
    [VOWEL_U] = { .f={370, 950,2670,3000}, .bw={ 80, 90,120,300}, .gain={1.0f,0.70f,0.35f}, .tune=0.50f,
                  .engine=ENG_GLOTTAL, .src=SRC_GLOTTAL, .oq_start=0.92f, .oq_target=0.80f,
                  .ring=1.0f, .bright=1.0f, .air=0.0f, .twang=0.0f, .drive=0.0f,
                  .breath=40, .shimmer=10, .room=0.0f, .level=1.0f, .vib=1.55f, .human=1.0f },
    [VOWEL_V] = { .f={290, 460,2500,3400}, .bw={ 60, 80,700,900}, .gain={0.60f,0.80f,1.00f}, .tune=0.0f,
                  .engine=ENG_BOWED, .src=SRC_SAW, .oq_start=0.92f, .oq_target=0.80f,
                  .ring=1.0f, .bright=0.45f, .air=0.0f, .twang=0.0f, .drive=0.0f,
                  .breath=4, .shimmer=1, .room=0.60f, .level=1.75f, .vib=1.25f, .human=0.5f },
};

//sigmoid so the higher notes dont earbeep you
static inline float soft_clip(float x) {
    return x / (1.0f + (x < 0.0f ? -x : x));
}

static inline float lf_glottal_tick(float* phase, float f0, float sr, float Oq) {
    const float ta = (1.0f - Oq) * 0.5f;

    float p = *phase;
    float tp = Oq * 0.55f;
    float te = Oq;

    float out;

    if (p < tp) {
        out = sinf(PI * p / tp);
    } else if (p < te) {
        out = 1.0f - (p - tp) / (te - tp) * 0.9f;
    } else {
        float decay = (p - te) / ta;
        if (decay > 1.0f) decay = 1.0f;
        out = -0.2f * (1.0f - decay);
    }

    *phase += f0 / sr;
    if (*phase >= 1.0f) *phase -= 1.0f;

    return out * 0.5f;
}

static inline float polyblep(float t, float dt) {
    if (t < dt) {
        t /= dt;
        return t + t - t*t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t-1.0f)/dt;
        return t*t + t + t + 1.0f;
    }
    return 0.0f;
}

static inline float vibrato_tick(float* lfo_phase, float rate_hz, float sr) {
    float v = sinf(2.0f * PI * (*lfo_phase));
    *lfo_phase += rate_hz / sr;
    if (*lfo_phase >= 1.0f) *lfo_phase -= 1.0f;
    return v;
}

static inline float vibrato_depth(uint32 i, uint32 onset_frames) {
    if (onset_frames == 0 || i >= onset_frames) return 1.0f;
    float t = (float)i / (float)onset_frames;
    return t * t;
}

// adapted from MODELING AND MODIFICATION OF VIOLIN BODYMODES FOR SOUND SYNTHESIS
// adjusted gain by 1.4x, I tried to interp the rest of the modes but idk if thats stupid
// https://www.eurasip.org/Proceedings/Eusipco/Eusipco2000/SESSIONS/FRIPM/SS1/CR1706.PDF
#define VIOLIN_NMODES 18
static const float VIOLIN_MODES[VIOLIN_NMODES][3] = {
    { 265.0f, 15.0f, 0.88f }, //A0
    { 395.0f, 25.0f, 0.39f }, //C2
    { 430.0f, 20.0f, 0.56f }, //A1
    { 550.0f, 30.0f, 0.99f }, //C3
    { 608.0f, 30.0f, 1.18f }, //C4
    { 665.0f, 30.0f, 1.40f },
    { 784.0f, 40.0f, 1.26f },
    { 925.0f, 53.0f, 1.14f },
    { 1090.0f, 70.0f, 1.02f },
    { 1285.0f, 93.0f, 0.92f },
    { 1515.0f, 124.0f, 0.83f },
    { 1787.0f, 164.0f, 0.75f },
    { 2107.0f, 218.0f, 0.67f },
    { 2484.0f, 290.0f, 0.61f },
    { 2929.0f, 385.0f, 0.55f },
    { 3453.0f, 511.0f, 0.49f },
    { 4072.0f, 678.0f, 0.44f },
    { 4800.0f, 900.0f, 0.40f },
};

static float k_sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
    float y = x > 1.0f ? x : 1.0f;
    for (int i = 0; i < 12; i++) y = 0.5f * (y + x / y);
    return y;
}

void yuri_params_df(yuri_params_t* p) {
    p->voice = VOWEL_A; p->volume = 75;
    p->tract = 1.0f; p->edge = 1.0f; p->breath = 1.0f; p->shimmer = 1.0f;
    p->warmth = 0.0f; p->belt_hz = 0.0f;
    p->vib_rate_hz = 6.2f; p->vib_depth_pct = 1.733f; p->vib_onset_ms = 280;
    p->scoop_cents = 0.0f;
    p->ensemble = 0.0f; p->room = 0.0f; p->nasal = 0.0f;
}

static synth_buf_t* the_yuri_engine_6700(float f0_hz, uint32 duration_ms, uint32 sample_rate, const yuri_params_t* p) {
    if (sample_rate == 0) sample_rate = 48000;
    uint8 volume = p->volume > 100 ? 100 : p->volume;
    vowel_t vowel = ((uint32)p->voice >= VOWEL_COUNT) ? VOWEL_A : p->voice;
    const Voice* V = &VOICES[vowel];
    int is_violin = (V->engine == ENG_BOWED);
    float bowa = is_violin ? 1.0f : 0.0f;
    int bow = is_violin;
    int whistle = (V->engine == ENG_WHISTLE);

    //scaling
    float edge = p->edge < 0.0f ? 0.0f : p->edge;
    float air = V->air > 1.0f ? 1.0f : V->air;
    float drive = V->drive * edge; if (drive > 1.0f) drive = 1.0f;
    float twang_in = V->twang * edge;
    float ring = 1.0f + (V->ring - 1.0f) * edge;
    float bright = V->bright;
    float breath_amt = V->breath * p->breath;
    float shimmer_amt = V->shimmer * p->shimmer;
    float room = V->room + p->room; if (room > 1.0f) room = 1.0f;
    int tune = is_violin ? 0 : 1;
    int src = V->src;

    float F[4], bw[4], gain_f[4];
    for (int k = 0; k < 4; k++) {
        F[k] = V->f[k];
        bw[k] = V->bw[k];
    }

    float twang = twang_in > 1.0f ? 1.0f : twang_in;
    if (!is_violin) {
        float fs = p->tract < 0.7f ? 0.7f : (p->tract > 1.5f ? 1.5f : p->tract);
        for (int k = 0; k < 4; k++) { F[k] *= fs; bw[k] *= (0.5f + 0.5f * fs); }
        if (F[3] > 0.42f * (float)sample_rate) F[3] = 0.42f * (float)sample_rate;
        bw[2] *= 1.0f - 0.35f * twang;
        bw[1] *= 1.0f - 0.20f * twang;
    }
    
    float wfs = p->tract < 0.7f ? 0.7f : (p->tract > 1.5f ? 1.5f : p->tract);
    float w_h2 = 0.22f + 0.30f * twang + 0.8f * (wfs - 1.0f);
    float w_h3 = 0.35f * twang + 0.5f * (wfs - 1.0f);
    if (w_h2 < 0.0f) w_h2 = 0.0f; if (w_h2 > 0.7f) w_h2 = 0.7f;
    if (w_h3 < 0.0f) w_h3 = 0.0f; if (w_h3 > 0.5f) w_h3 = 0.5f;
    // full at 1.3x
    // warm shld make the low notes sound mommy
    float belt_b = 0.0f, warm = 0.0f;
    if (!bow && !whistle) {
        if (p->belt_hz > 0.0f) {
            belt_b = (f0_hz - p->belt_hz) / (0.3f * p->belt_hz);
            if (belt_b < 0.0f) belt_b = 0.0f; if (belt_b > 1.0f) belt_b = 1.0f;
            belt_b = belt_b * belt_b * (3.0f - 2.0f * belt_b);
        }
        if (p->warmth > 0.0f) {
            warm = (392.0f - f0_hz) / 130.0f;
            if (warm < 0.0f) warm = 0.0f; if (warm > 1.0f) warm = 1.0f;
            warm *= (p->warmth > 1.0f ? 1.0f : p->warmth);
        }
        drive += 0.18f * belt_b; if (drive > 1.0f) drive = 1.0f;
    }
    int f1_tuned = 0;
    float tune_w = 0.0f;
    if (whistle) { //nerissa type beat
        F[0] = f0_hz; bw[0] = 100.0f;
        F[1] = 2.7f * f0_hz; if (F[1] > 0.42f * (float)sample_rate) F[1] = 0.42f * (float)sample_rate;
        bw[1] = 220.0f;
    } else if (tune == 2 && !bow) {
        float tgt = 2.0f * f0_hz;
        if (tgt > F[0]) { F[0] += 0.85f * (tgt - F[0]); bw[0] += 0.15f * f0_hz; }
        if (F[1] < F[0] + 450.0f) F[1] = F[0] + 450.0f;
        if (F[2] < F[1] + 500.0f) F[2] = F[1] + 500.0f;
    } else if (tune && !bow) {
        tune_w = V->tune;
        if (f0_hz > F[0] * 0.9f) {
            F[0] += tune_w * (f0_hz * 1.05f - F[0]);
            bw[0] += 0.25f * f0_hz * tune_w;
            f1_tuned = 1;
            if (F[1] > 2.1f * f0_hz) F[1] -= 0.5f * tune_w * (F[1] - 2.0f * f0_hz);
            bw[1] += 0.1f * f0_hz * tune_w;
        }
        if (F[0] > F[1] - 250.0f && f0_hz > 700.0f) F[1] = F[0] + 250.0f;
    }
    if (belt_b > 0.0f && tune != 2) {
        float tgt = 2.0f * f0_hz;
        if (tgt > F[0]) { F[0] += 0.85f * belt_b * (tgt - F[0]); bw[0] += 0.15f * f0_hz * belt_b; }
        if (F[1] < F[0] + 450.0f * belt_b) F[1] = F[0] + 450.0f * belt_b;
        if (F[2] < F[1] + 500.0f * belt_b) F[2] = F[1] + 500.0f * belt_b;
    }

    uint32 num_frames = (sample_rate * duration_ms) / 1000;
    uint32 num_samples = num_frames * 2;

    synth_buf_t* buf = (synth_buf_t*)kmalloc(sizeof(synth_buf_t));
    if (!buf) return NULL;
    buf->samples = (sint16*)kmalloc(num_samples * sizeof(sint16));
    if (!buf->samples) { kfree(buf); return NULL; }
    buf->num_samples = num_samples;
    buf->sample_rate = sample_rate;

    float sr = (float)sample_rate;

    float pitch_ratio = f0_hz / 523.25f; // C5
    float hf_scale = 1.0f / (pitch_ratio * pitch_ratio);
    if (hf_scale > 1.0f) hf_scale = 1.0f;
    if (hf_scale < 0.65f) hf_scale = 0.65f;

    if (is_violin) { //*gpt
        gain_f[0]=V->gain[0]; gain_f[1]=V->gain[1];
        gain_f[2]=V->gain[2]; gain_f[3]=0.7f;
    } else {
        gain_f[0] = V->gain[0] * (f1_tuned ? (1.0f - tune_w * (0.45f - 0.3f * air)) : 1.0f);
        gain_f[1] = V->gain[1];
        gain_f[2] = V->gain[2] * (0.6f + 0.4f * hf_scale);
        gain_f[3] = 0.4f * hf_scale;
    }
    if (!is_violin) {
        gain_f[1] *= 1.0f + 0.6f * twang + 0.25f * air;
        gain_f[2] *= 1.0f + 1.4f * twang + 0.35f * air;
        gain_f[0] *= 1.0f - 0.22f * air - 0.20f * twang;
    }
    gain_f[3] *= ring * (1.0f - 0.5f * warm + 0.5f * belt_b);
    gain_f[0] *= 1.0f + 0.5f * warm;
    gain_f[2] *= 1.0f - 0.3f * warm;

    float vib_frac = p->vib_depth_pct * 0.01f;
    float breath_burst = breath_amt * (bow ? 0.0015f : 0.006f);
    float breath_steady = 0.02f + breath_amt * 0.0002f;
    float shim_steady_k = shimmer_amt * 0.00375f;
    float jitter_scale = shimmer_amt * 0.1f;

    float oq_s = V->oq_start, oq_t = V->oq_target;
    if (!is_violin) {
        float a2 = air * 2.0f; if (a2 > 1.0f) a2 = 1.0f;
        float cap_s = 0.65f + 0.25f * a2, cap_t = 0.48f + 0.25f * a2;
        if (oq_s > cap_s) oq_s = cap_s;
        if (oq_t > cap_t) oq_t = cap_t;
    }
    if (!bow && !whistle) {
        oq_s += 0.16f * warm - 0.06f * belt_b;
        oq_t += 0.18f * warm - 0.08f * belt_b;
        if (oq_s < 0.25f) oq_s = 0.25f; if (oq_s > 0.72f) oq_s = 0.72f;
        if (oq_t < 0.25f) oq_t = 0.25f; if (oq_t > 0.72f) oq_t = 0.72f;
    }
    uint32 breath_frames = (uint32)(sr * 0.180f);
    float tonal_s = 0.200f - 0.090f * drive + 0.060f * air;
    uint32 tonal_frames = (uint32)(sr * (bow ? 0.085f : (whistle ? 0.055f : tonal_s))); // onset len
    // for vocal slide
    float scoop = 0.0f;
    const float scoop_decay = expf(-1.0f / (sr * (bow ? 0.030f : 0.110f)));
    float wz = whistle ? twang * 0.040f : 0.0f;
    const float wz_decay = expf(-1.0f / (sr * 0.045f));
    uint32 bw_frames = (uint32)(sr * 0.080f);
    uint32 Oq_frames = (uint32)(sr * 0.100f);
    uint32 vib_onset = (uint32)(sr * 0.001f * (float)p->vib_onset_ms);

    float asp_lp = 0.0f;
    const float asp_coef = 0.4f;

    formant_t f1, f2, f3, f4;

    const float r_start_mul = bow ? 1.0f : 2.5f; //widen for the non-CC
    float r_start[3], r_target[3], cos_val[3];
    for (int k = 0; k < 3; k++) {
        r_start[k] = expf(-PI * bw[k] * r_start_mul / sr);
        r_target[k] = expf(-PI * bw[k] / sr);
        cos_val[k] = cosf(2.0f * PI * F[k] / sr);
    }

    float r = r_start[0];
    f1.a1 = 2.0f * r * cos_val[0]; f1.a2 = -(r * r); f1.b0 = 1.0f - r; f1.y1 = f1.y2 = 0.0f;
    r = r_start[1];
    f2.a1 = 2.0f * r * cos_val[1]; f2.a2 = -(r * r); f2.b0 = 1.0f - r; f2.y1 = f2.y2 = 0.0f;
    r = r_start[2];
    f3.a1 = 2.0f * r * cos_val[2]; f3.a2 = -(r * r); f3.b0 = 1.0f - r; f3.y1 = f3.y2 = 0.0f;

    formant_init(&f4, F[3], bw[3], sr);
    float kn[4];
    for (int k = 0; k < 4; k++) {
        float rr = expf(-PI * bw[k] / sr), th2 = 4.0f * PI * F[k] / sr;
        float cc = cosf(th2), ss = sinf(th2);
        kn[k] = k_sqrtf((1.0f - rr * cc) * (1.0f - rr * cc) + (rr * ss) * (rr * ss));
    }

    float phase = 0.0f;
    float lfo_phase = 0.0f;
    float glot_hp = 0.0f; float bow_gate_phase = 0.0f;
    float prev_glot = 0.0f;

    float gain = (float)volume * (32767.0f / 100.0f) * 0.82f * V->level;

    float shim_lp1 = 0.0f, shim_lp2 = 0.0f;
    const float shim_coef = 0.12f;

    float out_lp = 0.0f;
    float lp_cutoff = 9000.0f / pitch_ratio;
    if (lp_cutoff < 4000.0f) lp_cutoff = 4000.0f;
    if (lp_cutoff > 12000.0f) lp_cutoff = 12000.0f;
    lp_cutoff *= bow ? bright : (1.0f + (bright - 1.0f) * 0.5f);
    if (!bow) lp_cutoff *= 1.0f - 0.5f * warm;
    if (bow && lp_cutoff < 9000.0f * bright) lp_cutoff = 9000.0f * bright;
    if (lp_cutoff > 0.45f * sr) lp_cutoff = 0.45f * sr;
    float lp_coef = 1.0f - expf(-2.0f * PI * lp_cutoff / sr);

    float tilt = (bow || whistle) ? 0.0f : (f0_hz - 600.0f) / 400.0f;
    if (tilt < 0.0f) tilt = 0.0f; if (tilt > 1.0f) tilt = 1.0f;
    tilt *= 0.7f;

    float oqk = (0.95f - oq_t) / 0.45f;
    if (oqk < 0.0f) oqk = 0.0f; if (oqk > 1.0f) oqk = 1.0f;
    tilt *= oqk * (1.0f - 0.7f * air);
    
    float jitter_depth = 0.0025f * (0.8f + 0.4f * pitch_ratio) * jitter_scale;
    if (jitter_depth > 0.008f) jitter_depth = 0.008f;

    float nb_hi = 0.0f, nb_lo = 0.0f; //0.5k - 6k noise band
    float nasal = p->nasal < 0.0f ? 0.0f : (p->nasal > 1.0f ? 1.0f : p->nasal);
    float nz_c = 0.0f, nz_r = 0.0f, nz_x1 = 0.0f, nz_x2 = 0.0f, nz_y1 = 0.0f, nz_y2 = 0.0f;
    if (nasal > 0.0f) { nz_r = expf(-PI * 300.0f / sr); nz_c = cosf(2.0f * PI * 1050.0f / sr); }
    float air_lp = 0.0f; float nb_mid = 0.0f; float air_hf_env = 0.0f;
    float air_fc = 2.5f * f0_hz + 900.0f; if (air_fc > 6000.0f) air_fc = 6000.0f;
    float air_lp_coef = 1.0f - expf(-2.0f * PI * air_fc / sr);

    //CC
    formant_t vm[VIOLIN_NMODES]; float vm_g[VIOLIN_NMODES];
    float vdry = 0.0f;
    float dr_a = 0.0f, dr_p = 0.0f, dr_v = 0.0f, dr_d = 0.0f, dr_f1 = 0.0f, dr_f2 = 0.0f;
    const float dr_ca = 1.0f - expf(-2.0f * PI * 3.0f / sr);
    const float dr_cp = 1.0f - expf(-2.0f * PI * 1.5f / sr);
    const float dr_cv = 1.0f - expf(-2.0f * PI * 0.7f / sr);
    const float dr_cd = 1.0f - expf(-2.0f * PI * 0.5f / sr);
    const float dr_cf = 1.0f - expf(-2.0f * PI * 1.0f / sr);
    const float dr_ka = k_sqrtf(6.0f / dr_ca), dr_kp = k_sqrtf(6.0f / dr_cp), dr_kv = k_sqrtf(6.0f / dr_cv);
    const float dr_kd = k_sqrtf(6.0f / dr_cd), dr_kf = k_sqrtf(6.0f / dr_cf);
    
    const float hum = bow ? 0.0f : V->human;
    const float hum_v = (bow || whistle) ? 0.0f : V->human;
    const float vib_scale = V->vib;
    float scoop_c = p->scoop_cents > 24.0f * hum ? p->scoop_cents : 24.0f * hum;
    float vib_eff_base = vib_frac * vib_scale;
    const float drift_k = 0.000578f * 4.0f * hum; // intro driftin
    const float droop_k = 0.000578f * 14.0f * hum; //dropofff
    uint32 droop_len = (uint32)(sr * 0.150f); if (droop_len > num_frames / 4) droop_len = num_frames / 4;
    const uint32 droop_start = num_frames - droop_len;
    const float inv_droop = droop_len ? 1.0f / (float)droop_len : 0.0f;
    float glide = 1.0f;
    const float glide_decay = expf(-1.0f / (sr * 0.060f));
    const float inv_nf = num_frames ? 1.0f / (float)num_frames : 0.0f;
    scoop = bow ? 0.010f : scoop_c * 0.000578f;
    lfo_phase = (float)(rsamp() & 0x7FFF) * (1.0f / 32768.0f) * 0.25f;

    // fun! a bit of reverb
    float rv_wet = room * 0.35f;
    float* rv_mem = NULL; float* rv_c[4]; float* rv_a[2];
    int rv_cl[4], rv_al[2], rv_ci[4] = {0,0,0,0}, rv_ai[2] = {0,0}; float rv_lp[4] = {0,0,0,0};
    if (rv_wet > 0.0f) {
        static const int cd[4] = {1116, 1188, 1277, 1356}, ad[2] = {556, 441};
        int tot = 0;
        for (int k = 0; k < 4; k++) { rv_cl[k] = (int)(cd[k] * sr / 44100.0f); tot += rv_cl[k]; }
        for (int k = 0; k < 2; k++) { rv_al[k] = (int)(ad[k] * sr / 44100.0f); tot += rv_al[k]; }
        rv_mem = (float*)kmalloc((uint32)tot * sizeof(float));
        if (rv_mem) {
            for (int k = 0; k < tot; k++) rv_mem[k] = 0.0f;
            float* q = rv_mem;
            for (int k = 0; k < 4; k++) { rv_c[k] = q; q += rv_cl[k]; }
            for (int k = 0; k < 2; k++) { rv_a[k] = q; q += rv_al[k]; }
        }
    }
    float vb = bright > 1.0f ? 1.0f : (bright < 0.2f ? 0.2f : bright);
    float vdry_coef = 1.0f - expf(-2.0f * PI * (1500.0f + 4500.0f * vb) / sr);
    if (bow) {
        for (int k = 0; k < VIOLIN_NMODES; k++) {
            float rr = expf(-PI * VIOLIN_MODES[k][1] / sr);
            float th = 2.0f * PI * VIOLIN_MODES[k][0] / sr;
            float c2 = cosf(2.0f * th), s2 = sinf(2.0f * th);
            float kk = k_sqrtf((1.0f - rr * c2) * (1.0f - rr * c2) + (rr * s2) * (rr * s2));
            vm[k].a1 = 2.0f * rr * cosf(th); vm[k].a2 = -(rr * rr);
            vm[k].b0 = (1.0f - rr) * kk; // ITS PEAK!! PEAK!!!
            vm[k].y1 = vm[k].y2 = 0.0f;
            vm_g[k] = VIOLIN_MODES[k][2];
        }
    }

    uint32 fade_atk = (uint32)(sr * 0.015f);
    uint32 fade_rel = (uint32)(sr * ((bow || room > 0.0f) ? 0.060f : 0.020f));

    const float inv_Oq_frames = (Oq_frames > 0) ? 1.0f / (float)Oq_frames : 0.0f;
    const float inv_bw_frames = (bw_frames > 0) ? 1.0f / (float)bw_frames : 0.0f;
    const float inv_breath_frames = (breath_frames > 0) ? 1.0f / (float)breath_frames : 0.0f;
    const float inv_tonal_frames = (tonal_frames > 0) ? 1.0f / (float)tonal_frames : 0.0f;
    const float inv_fade_atk = (fade_atk > 0) ? 1.0f / (float)fade_atk : 0.0f;
    const float inv_fade_rel = (fade_rel > 0) ? 1.0f / (float)fade_rel : 0.0f;

    for (uint32 i = 0; i < num_frames; i++) { //*gpt for optimisations
        float onset_t = (i < Oq_frames) ? (float)i * inv_Oq_frames : 1.0f;
        float onset_t2 = onset_t * onset_t;

        if (i < bw_frames) {
            float bw_t = (float)i * inv_bw_frames;
            float bw_t2 = bw_t * bw_t;
            {
                float rk = r_start[2] + (r_target[2] - r_start[2]) * bw_t2;
                f3.a1 = 2.0f * rk * cos_val[2];
                f3.a2 = -(rk * rk);
                f3.b0 = 1.0f - rk;
            }
        }

        float adrift = 0.0f, pdrift = 0.0f, vrate = 1.0f;
        dr_a += dr_ca * ((float)rsamp() * (1.0f / 32768.0f) - dr_a);
        dr_p += dr_cp * ((float)rsamp() * (1.0f / 32768.0f) - dr_p);
        dr_v += dr_cv * ((float)rsamp() * (1.0f / 32768.0f) - dr_v);
        dr_d += dr_cd * ((float)rsamp() * (1.0f / 32768.0f) - dr_d);
        if (bow) {
            adrift = dr_a * dr_ka * 0.018f;
            pdrift = dr_p * dr_kp * 0.0012f;
            vrate = 1.0f + 0.08f * dr_v * dr_kv;
        } else {
            adrift = dr_a * dr_ka * 0.008f * hum;
            pdrift = dr_p * dr_kp * drift_k;
            float ramp = (float)i * (1.0f / (sr * 0.8f)); if (ramp > 1.0f) ramp = 1.0f;
            vrate = (1.0f + 0.07f * dr_v * dr_kv) * (1.0f + 0.08f * ramp);
        }
        float vib = vibrato_tick(&lfo_phase, p->vib_rate_hz * vrate, sr);
        float vdepth = vibrato_depth(i, vib_onset);
        float vdw = 1.0f + 0.18f * dr_d * dr_kd; if (vdw < 0.45f) vdw = 0.45f;
        float vib_eff = vib_eff_base * vdw;
        float trem = 1.0f + vib * vdepth * vib_frac * 2.0f;
        if (!bow) {
            float x = (float)i * inv_nf, s_;
            if (x < 0.4f) { s_ = x * 2.5f; } else { s_ = (1.0f - x) * (1.0f / 0.6f); }
            if (s_ < 0.0f) s_ = 0.0f; if (s_ > 1.0f) s_ = 1.0f;

            s_ = s_ * s_ * (3.0f - 2.0f * s_);
            trem *= (1.0f + adrift) * (1.0f - 0.12f * hum * (1.0f - s_));
        }

        dr_f1 += dr_cf * ((float)rsamp() * (1.0f / 32768.0f) - dr_f1);
        dr_f2 += dr_cf * ((float)rsamp() * (1.0f / 32768.0f) - dr_f2);
        glide *= glide_decay;
        if ((i & 15) == 0) {
            float bwk = (i < bw_frames) ? (float)i * inv_bw_frames : 1.0f; bwk *= bwk;
            float f1_mod = F[0] * (1.0f + vib * vdepth * vib_eff * 0.4f
                                        - 0.06f * glide * hum_v + 0.010f * dr_f1 * dr_kf * hum_v);
            float f2_mod = F[1] * (1.0f + shim_lp2 * 0.004f
                                        - 0.03f * glide * hum_v + 0.012f * dr_f2 * dr_kf * hum_v);
            float r1 = r_start[0] + (r_target[0] - r_start[0]) * bwk;
            float c1 = cosf(2.0f * PI * f1_mod / sr);
            f1.a1 = 2.0f * r1 * c1; f1.a2 = -(r1 * r1); f1.b0 = 1.0f - r1;
            float r2 = r_start[1] + (r_target[1] - r_start[1]) * bwk;
            float c2 = cosf(2.0f * PI * f2_mod / sr);
            f2.a1 = 2.0f * r2 * c2; f2.a2 = -(r2 * r2); f2.b0 = 1.0f - r2;
        }

        float Oq = oq_s + (oq_t - oq_s) * onset_t2;

        float jitter = bow ? 0.0f : (float)rsamp() * (1.0f / 32768.0f) * jitter_depth;
        float droop = 0.0f;
        if (i >= droop_start) { float d = (float)(i - droop_start) * inv_droop; droop = droop_k * d * d; }
        float f0 = f0_hz * (1.0f + vib * vdepth * vib_eff + jitter - scoop + pdrift + wz - droop);
        scoop *= scoop_decay;
        wz *= wz_decay;

        float raw_glot;
        if (src == SRC_SAW || bow) {
            float dt = f0 / sr;
            float s1 = 2.0f * phase - 1.0f - polyblep(phase, dt);
            raw_glot = s1 * 0.5f;
            if (bow) {
                //irr: sin(n * pi * beta) / n
                float p2 = phase - 0.13f; if (p2 < 0.0f) p2 += 1.0f;
                float s2 = 2.0f * p2 - 1.0f - polyblep(p2, dt);
                raw_glot = 0.65f * (s1 * 0.5f) + 0.35f * ((s1 - s2) * 0.35f);
                bow_gate_phase = phase;
            }
            phase += dt;
            if (phase >= 1.0f) phase -= 1.0f;
        } else if (whistle) {
            float s = sinf(2.0f * PI * phase);
            raw_glot = 0.5f * (s + w_h2 * (s * s - 0.5f) + w_h3 * (3.0f * s - 4.0f * s * s * s));
            phase += f0 / sr;
            if (phase >= 1.0f) phase -= 1.0f;
        } else {
            raw_glot = lf_glottal_tick(&phase, f0, sr, Oq);
        }
        float dg = raw_glot - prev_glot;
        glot_hp = 0.999f * glot_hp + dg;
        prev_glot = raw_glot;
        float tonal_src = glot_hp + tilt * dg * (sr / f0_hz) * 0.25f;

        float noise_raw = (float)rsamp() * (1.0f / 32768.0f);
        asp_lp = asp_lp + asp_coef * (noise_raw - asp_lp);
        float asp_hp = noise_raw - asp_lp;

        float shim_raw = (float)rsamp() * (1.0f / 32768.0f);
        shim_lp1 = shim_lp1 + shim_coef * (shim_raw - shim_lp1);
        shim_lp2 = shim_lp2 + shim_coef * (shim_lp1 - shim_lp2);

        float breath_t = (i < breath_frames) ? (float)i * inv_breath_frames : 1.0f;
        float breath_env = (i < breath_frames)
                         ? (1.0f - breath_t) * (breath_t < 0.15f ? breath_t / 0.15f : 1.0f)
                         : 0.0f;
        float tonal_env = (i < tonal_frames) ? (float)i * inv_tonal_frames : 1.0f;
        tonal_env = bow ? tonal_env * tonal_env * (3.0f - 2.0f * tonal_env) : tonal_env * tonal_env;

        float shim_env = (i < tonal_frames && !bow) ? (1.0f - tonal_env) * 0.12f : 0.0f;
        float shim_steady = shim_lp2 * shim_steady_k;

        nb_hi += 0.55f * (noise_raw - nb_hi);
        nb_lo += 0.06f * (noise_raw - nb_lo);
        float nbp = nb_hi - nb_lo;

        float out;
        if (bow) {
            float vs = tonal_src * tonal_env * (1.0f + shim_steady + adrift);
            vdry += vdry_coef * (vs - vdry); //muffle buzz above 4k
            float qg = 1.0f - bow_gate_phase; qg *= qg; qg *= qg;
            float scratch_t = 1.0f - (float)i * (1.0f / (sr * 0.090f)); if (scratch_t < 0.0f) scratch_t = 0.0f;
            float vin = vdry + nbp * (0.013f * (0.25f + 0.75f * qg) * (0.4f + 0.6f * tonal_env) + 0.020f * scratch_t * scratch_t);
            float body = vin * (is_violin ? 0.7f : 0.25f + 0.75f * bowa);
            for (int k = 0; k < VIOLIN_NMODES; k++) body += bowa * vm_g[k] * formant_tick(&vm[k], vin);
            if (!is_violin) {
                float fv = formant_tick(&f1, vin) * gain_f[0] * kn[0] + formant_tick(&f2, vin) * gain_f[1] * kn[1]
                         + formant_tick(&f3, vin) * gain_f[2] * kn[2] + formant_tick(&f4, vin) * gain_f[3] * kn[3];
                body += (1.0f - bowa) * 3.2f * fv;
            }
            out = body * 0.22f * (is_violin ? 1.0f : 1.0f + 1.3f * (1.0f - bowa)) * trem;
        } else if (whistle) {
            float wtone = tonal_src * tonal_env * (1.0f + shim_steady);
            float wbr = asp_hp * (breath_env * breath_burst + breath_steady) * 5.0f;
            out = (wtone + formant_tick(&f2, wtone) * kn[1] * 1.6f * twang
                         + formant_tick(&f1, wbr) * kn[0] * 4.0f) * trem;
        } else {
            air_lp += air_lp_coef * (tonal_src - air_lp);
            tonal_src += (air_lp - tonal_src) * (0.75f * air);

            float ag = raw_glot < 0.0f ? -raw_glot : raw_glot;
            float air_env = 0.35f + 0.65f * tonal_env;
            // fixed pulse gating!
            float air_noise = air * 0.10f * nbp * (0.70f + 0.8f * ag) * air_env;

            float src = tonal_src * tonal_env * (1.0f + shim_steady)
                      + asp_hp * (breath_env * breath_burst + breath_steady)
                      + shim_lp2 * shim_env
                      + air_noise;

            nb_mid += 0.22f * (noise_raw - nb_mid);
            float hf = nb_hi - nb_mid;
            air_hf_env += 0.02f * (ag * 2.0f - air_hf_env);
            float air_hf = air * 0.09f * hf * (0.70f + 0.6f * air_hf_env) * air_env;

            out = (formant_tick(&f1, src) * gain_f[0]
                 + formant_tick(&f2, src) * gain_f[1]
                 + formant_tick(&f3, src) * gain_f[2]
                 + formant_tick(&f4, src) * gain_f[3] + air_hf) * trem;
        }
        if (nasal > 0.0f) {
            float nx = out;
            float ny = nx - 2.0f * nz_c * nz_x1 + nz_x2 + 2.0f * nz_r * nz_c * nz_y1 - nz_r * nz_r * nz_y2;
            nz_x2 = nz_x1; nz_x1 = nx; nz_y2 = nz_y1; nz_y1 = ny;
            out = out * (1.0f - 0.75f * nasal) + ny * (0.75f * nasal) * 1.25f;
        }
        if (!bow) {
            out *= 1.0f + 1.5f * drive;
            out = soft_clip(out);
            out /= 1.0f + 1.0f * drive;
        }

        out_lp += lp_coef * (out - out_lp);
        out = out_lp;

        float env = 1.0f;
        if (i < fade_atk) env = (float)i * inv_fade_atk;
        else if (i + fade_rel > num_frames) env = (float)(num_frames - i) * inv_fade_rel;

        float fo = out * env;
        if (rv_mem) {
            float wet = 0.0f;
            for (int k = 0; k < 4; k++) {
                float y = rv_c[k][rv_ci[k]]; //damping
                rv_lp[k] += 0.35f * (y - rv_lp[k]);
                rv_c[k][rv_ci[k]] = fo * 0.35f + rv_lp[k] * 0.80f;
                if (++rv_ci[k] >= rv_cl[k]) rv_ci[k] = 0;
                wet += y;
            }
            for (int k = 0; k < 2; k++) { // allpass diff
                float bufo = rv_a[k][rv_ai[k]];
                float y = -wet + bufo;
                rv_a[k][rv_ai[k]] = wet + bufo * 0.5f;
                if (++rv_ai[k] >= rv_al[k]) rv_ai[k] = 0;
                wet = y;
            }
            fo += wet * rv_wet;
        }
        sint16 s = (sint16)(fo * gain);
        buf->samples[i * 2 + 0] = s;
        buf->samples[i * 2 + 1] = s;
    }

    if (rv_mem) kfree(rv_mem);
    return buf;
}

synth_buf_t* yuri_note_ex(float f0_hz, uint32 duration_ms, uint32 sample_rate, const yuri_params_t* p) {
    float e = p->ensemble < 0.0f ? 0.0f : (p->ensemble > 1.0f ? 1.0f : p->ensemble);
    if (e < 0.01f) return the_yuri_engine_6700(f0_hz, duration_ms, sample_rate, p);
    if (sample_rate == 0) sample_rate = 48000;
    static const float det[3] = { 0.0f, 0.0052f, -0.0041f }; // (0, +9, -7) cents
    static const float vrt[3] = { 1.0f, 1.09f, 0.92f };
    static const float pl[3] = { 0.70f, 1.00f, 0.40f }, pr[3] = { 0.70f, 0.40f, 1.00f };
    static const uint32 dly_ms[3] = { 0, 17, 31 };

    uint32 nf = (sample_rate * duration_ms) / 1000;
    float* acc = (float*)kmalloc(nf * 2 * sizeof(float));

    synth_buf_t* o = (synth_buf_t*)kmalloc(sizeof(synth_buf_t));
    if (!acc || !o) { if (acc) kfree(acc); if (o) kfree(o); return NULL; }
    for (uint32 i = 0; i < nf * 2; i++) acc[i] = 0.0f;
    for (int k = 0; k < 3; k++) {
        yuri_params_t q = *p;
        q.ensemble = 0.0f;
        q.vib_rate_hz *= 1.0f + (vrt[k] - 1.0f) * e;
        q.vib_onset_ms += (uint32)(60 * k);
        q.tract *= 1.0f + 0.014f * (float)(k - 1) * e;
        synth_buf_t* b = the_yuri_engine_6700(f0_hz * (1.0f + det[k] * e), duration_ms, sample_rate, &q);
        if (!b) continue;
        float w = (k == 0) ? 1.0f : 0.9f * e;
        uint32 d = (sample_rate * dly_ms[k] / 1000);
        for (uint32 i = 0; i + d < nf; i++) {
            float v = (float)b->samples[i * 2] * w;
            acc[(i + d) * 2] += v * pl[k];
            acc[(i + d) * 2 + 1] += v * pr[k];
        }
        ac97_synth_free(b);
    }
    float norm = 1.0f / (1.0f + 1.9f * e);
    o->samples = (sint16*)kmalloc(nf * 2 * sizeof(sint16));
    if (!o->samples) { kfree(acc); kfree(o); return NULL; }
    o->num_samples = nf * 2; o->sample_rate = sample_rate;
    for (uint32 i = 0; i < nf * 2; i++) {
        float v = acc[i] * norm;
        if (v > 32767.0f) v = 32767.0f; else if (v < -32768.0f) v = -32768.0f;
        o->samples[i] = (sint16)v;
    }
    kfree(acc);
    return o;
}

synth_buf_t* yuri_note(float f0_hz, vowel_t vowel, uint32 duration_ms, uint8 volume, uint32 sample_rate) {
    yuri_params_t p;
    yuri_params_df(&p);
    p.voice = vowel;
    p.volume = volume;
    return yuri_note_ex(f0_hz, duration_ms, sample_rate, &p);
}

void yuri(void) {
    static const struct { float hz; vowel_t v; uint32 ms; } phrase[] = {
        { 523.25f, VOWEL_A, 800 },
        { 659.25f, VOWEL_O, 800 },
        { 783.99f, VOWEL_I, 1200 },
        { 880.00f, VOWEL_E, 800 },
        { 987.77f, VOWEL_U, 800 },
        { 1046.50f, VOWEL_V, 1200 },
    };
    ac97_mixer_batch_begin();
    uint32 current_delay = 0;
    for (int i = 0; i < 6; i++) {
        synth_buf_t* b = yuri_note(phrase[i].hz, phrase[i].v, phrase[i].ms, 75, 48000);
        if (!b) continue;
        ac97_play_synth_delayed(b, current_delay);
        current_delay += phrase[i].ms;
        kfree(b);
    }
    ac97_mixer_batch_end();
}