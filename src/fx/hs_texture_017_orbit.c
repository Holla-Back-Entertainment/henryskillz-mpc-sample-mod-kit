#include "hs_texture_017_orbit.h"

#include <math.h>

void hs_orbit_prepare(hs_orbit_state *s, double sample_rate, uint32_t seed)
{
    if (!s->clock.prepared) s->seed = seed;
    hs_clock_prepare(&s->clock, sample_rate);
}

void hs_orbit_reset(hs_orbit_state *s)
{
    hs_clock_reset(&s->clock);
    s->depth = 0.0;
    s->shape = HS_ORBIT_SINE;
}

static double random_endpoint(uint32_t seed, uint32_t cycle)
{
    uint32_t hash = cycle + seed * UINT32_C(0x9e3779b9);
    hash ^= hash >> 16;
    hash *= UINT32_C(0x7feb352d);
    hash ^= hash >> 15;
    hash *= UINT32_C(0x846ca68b);
    hash ^= hash >> 16;
    return hash * (2.0 / UINT32_MAX) - 1.0;
}

static double wave(uint32_t shape, uint32_t seed, hs_clock_position p)
{
    switch (shape) {
    case HS_ORBIT_TRIANGLE:
        return 1.0 - 4.0 * fabs(p.phase - 0.5);
    case HS_ORBIT_SMOOTH_RANDOM: {
        const double a = random_endpoint(seed, p.cycle);
        const double b = random_endpoint(seed, p.cycle + UINT32_C(1));
        const double t = p.phase * p.phase * (3.0 - 2.0 * p.phase);
        return a + (b - a) * t;
    }
    default:
        return sin(6.2831853071795864769 * p.phase);
    }
}

void hs_orbit_process(hs_orbit_state *s, const hs_orbit_config *cfg,
                      const float *left, const float *right,
                      float *out_left, float *out_right, uint32_t frames)
{
    if (!frames) return;
    hs_clock_config clock = cfg->clock;
    if (clock.mode > HS_CLOCK_MANUAL_BPM) clock.mode = HS_CLOCK_MANUAL_BPM;
    if (isfinite(clock.free_hz) && clock.free_hz > 0.0 && clock.free_hz < 0.01) clock.free_hz = 0.01;
    if (isfinite(clock.free_hz) && clock.free_hz > 20.0) clock.free_hz = 20.0;
    /* Keep the reference consumer within the supported musical rate span. */
    if ((uint64_t)clock.division_num * 8 < clock.division_den ||
        clock.division_num > (uint64_t)clock.division_den * 4)
        clock.division_num = 0; /* Retain last valid ratio and surface BAD_CONFIG. */
    clock.reset_policy = HS_CLOCK_CONTINUOUS;
    hs_clock_begin_block(&s->clock, &clock, 0, frames);

    const uint32_t shape = cfg->shape <= HS_ORBIT_SMOOTH_RANDOM ? cfg->shape : HS_ORBIT_SINE;
    const double target = isfinite(cfg->depth) ? fmin(1.0, fmax(0.0, cfg->depth)) : 0.0;
    const double slew = 1.0 / (s->clock.sample_rate * 0.005);
    for (uint32_t i = 0; i < frames; ++i) {
        /* Fade to zero before applying a waveform change at the current clock position. */
        const double depth = s->shape == shape ? target : 0.0;
        if (fabs(depth - s->depth) <= slew * (1.0 + 1e-9)) s->depth = depth;
        else s->depth += depth > s->depth ? slew : -slew;
        if (s->depth == 0.0) s->shape = shape;

        const float l = left[i];
        const float r = right ? right[i] : 0.0f;
        if (s->depth == 0.0) {
            out_left[i] = l;
            if (right) out_right[i] = r;
        } else {
            const double lfo = wave(s->shape, s->seed, hs_clock_position_at(&s->clock, i));
            const float gain = (float)(1.0 + 0.25 * s->depth * lfo);
            out_left[i] = l * gain;
            if (right) out_right[i] = r * gain;
        }
    }
    hs_clock_end_block(&s->clock);
}
