#ifndef SYNTH_H
#define SYNTH_H

#include "utils.h"

typedef enum {
    WAVE_SINE = 0,
    WAVE_SQUARE = 1,
    WAVE_SAW = 2,
    WAVE_TRIANGLE = 3,
    WAVE_NOISE = 4,
} wave_type_t;

typedef struct {
    sint16* samples;
    uint32 num_samples;
    uint32 sample_rate;
} synth_buf_t;

typedef enum {
    BR_PARAM_VOICE = 0, BR_PARAM_VOLUME, BR_PARAM_TRACT, BR_PARAM_WARMTH,
    BR_PARAM_VIB_RATE, BR_PARAM_VIB_DEPTH, BR_PARAM_VIB_ONSET,
    BR_PARAM_BREATH, BR_PARAM_SHIMMER,
} br_param_id_t;

//we gotta kfree ->samples after
synth_buf_t* ac97_synth_generate(wave_type_t wave, uint32 freq_hz, uint32 duration_ms, uint8 volume, uint32 sample_rate);

void ac97_play_synth(synth_buf_t* buf);

void ac97_synth_free(synth_buf_t* buf);

void ac97_synth_beep(void);
void ac97_synth_dangit(void);
void ac97_synth_tink(void);
void ac97_synth_laser(void);

typedef enum {
    VOWEL_A = 0,
    VOWEL_E = 1,
    VOWEL_I = 2,
    VOWEL_O = 3,
    VOWEL_U = 4,
    VOWEL_V = 5,
    VOWEL_COUNT
} vowel_t;

typedef enum { SRC_GLOTTAL = 0, SRC_SAW = 1 } yuri_src_t;

typedef struct {
    vowel_t voice;
    uint8 volume;

    // timbre
    float tract;
    float edge;
    float breath;
    float shimmer;

    //range factors
    float warmth;
    float belt_hz; // 1.3x full

    float vib_rate_hz;
    float vib_depth_pct;
    uint32 vib_onset_ms;
    float scoop_cents;

    // postprocessing!
    float ensemble;
    float room;
    float nasal;
} yuri_params_t;

void yuri_params_df(yuri_params_t* p);

synth_buf_t* yuri_note_ex(float f0_hz, uint32 duration_ms, uint32 sample_rate, const yuri_params_t* p);
synth_buf_t* yuri_note(float f0_hz, vowel_t vowel, uint32 duration_ms, uint8 volume, uint32 sample_rate);

void yuri(void);

#endif