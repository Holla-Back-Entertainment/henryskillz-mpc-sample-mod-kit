#ifndef HS_CLOCK_H
#define HS_CLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HS_CLOCK_FREE_HZ, HS_CLOCK_MANUAL_BPM, HS_CLOCK_HOST_RATE, HS_CLOCK_HOST_PHASE
} hs_clock_mode;

typedef enum {
    HS_CLOCK_CONTINUOUS,
    HS_CLOCK_RESET_ON_START, /* Host rate only, with consecutive verified stop/start. */
    HS_CLOCK_FOLLOW_BEAT    /* Absolute position in host phase mode only. */
} hs_clock_reset_policy;

enum {
    HS_TIME_BPM = 1u << 0, HS_TIME_BEAT = 1u << 1, HS_TIME_PLAYING = 1u << 2,
    HS_TIME_SAMPLEPOS = 1u << 3, HS_TIME_METER = 1u << 4,
    HS_TIME_LOOP = 1u << 5, HS_TIME_JUMP = 1u << 6,
    HS_TIME_GENERATION = 1u << 7
};

enum {
    HS_CLOCK_BAD_CONFIG = 1u << 0, HS_CLOCK_BAD_SAMPLE_RATE = 1u << 1,
    HS_CLOCK_NO_HOST_BPM = 1u << 2, HS_CLOCK_NO_HOST_PHASE = 1u << 3
};

typedef struct {
    uint32_t valid, playing;
    double bpm, beat;
    int64_t sample_pos;
    uint32_t numerator, denominator;
    double loop_start_beat, loop_end_beat;
    uint64_t generation;
} hs_time_snapshot;

typedef struct {
    uint32_t mode;
    double manual_bpm, free_hz;
    uint32_t division_num, division_den, reset_policy;
} hs_clock_config;

typedef enum {
    HS_DIV_WHOLE, HS_DIV_HALF, HS_DIV_QUARTER, HS_DIV_EIGHTH,
    HS_DIV_SIXTEENTH, HS_DIV_THIRTY_SECOND, HS_DIV_EIGHTH_DOTTED,
    HS_DIV_EIGHTH_TRIPLET, HS_DIV_COUNT
} hs_clock_division;

typedef struct {
    uint32_t requested_mode, effective_mode, fallback;
    uint32_t bpm_valid, period_valid, phase_valid, transport_valid, playing, discontinuity;
    double bpm, hz, period_samples;
} hs_clock_status;

typedef struct {
    double phase;
    uint32_t cycle; /* Modulo 2^32, shared by consumers at the same offset. */
} hs_clock_position;

/* Caller-owned. Zero-initialize before first prepare. Prepare/reset occur between blocks. */
typedef struct {
    hs_clock_status status;
    hs_clock_config config;
    hs_clock_position position;
    double sample_rate, step, expected_beat, previous_bpm;
    uint64_t generation;
    uint32_t frames, invalid_sample_rate, previous_flags, previous_playing;
    uint32_t previous_phase_lock, prepared;
} hs_clock_state;

hs_clock_config hs_clock_default_config(void);
int hs_clock_set_division(hs_clock_config *cfg, hs_clock_division division);
void hs_clock_prepare(hs_clock_state *s, double sample_rate);
void hs_clock_reset(hs_clock_state *s);
/* Supply a fresh snapshot for each block, or NULL. Beat is in quarter notes.
 * Host phase follows absolute beat while playing and holds phase while stopped.
 * Continuous/reset-on-start affect local advancement only. */
void hs_clock_begin_block(hs_clock_state *s, const hs_clock_config *cfg,
                          const hs_time_snapshot *host, uint32_t frames);
/* Out-of-range offsets return the current anchor. Queries never advance state. */
hs_clock_position hs_clock_position_at(const hs_clock_state *s, uint32_t frame_offset);
double hs_clock_phase_at(const hs_clock_state *s, uint32_t frame_offset);
hs_clock_status hs_clock_get_status(const hs_clock_state *s);
void hs_clock_end_block(hs_clock_state *s);

#ifdef __cplusplus
}
#endif
#endif
