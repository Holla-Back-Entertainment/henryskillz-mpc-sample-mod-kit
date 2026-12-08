#ifndef HS_TEXTURE_017_ORBIT_H
#define HS_TEXTURE_017_ORBIT_H

#include "hs_clock.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HS_ORBIT_SINE, HS_ORBIT_TRIANGLE, HS_ORBIT_SMOOTH_RANDOM
} hs_orbit_shape;

typedef struct {
    hs_clock_config clock;
    uint32_t shape;
    double depth; /* Normalized 0..1. */
} hs_orbit_config;

typedef struct {
    hs_clock_state clock;
    uint32_t seed;
    uint32_t shape;
    double depth;
} hs_orbit_state;

/* Zero-initialize before first prepare. Seed and phase persist across prepare. */
void hs_orbit_prepare(hs_orbit_state *s, double sample_rate, uint32_t seed);
void hs_orbit_reset(hs_orbit_state *s);
/* One bounded gain target for the standalone Effect 017 reference.
 * Left is required, right is optional as a pair. Exact in-place is supported.
 * The audio caller owns the configuration snapshot and buffers. */
void hs_orbit_process(hs_orbit_state *s, const hs_orbit_config *cfg,
                      const float *left, const float *right,
                      float *out_left, float *out_right, uint32_t frames);

#ifdef __cplusplus
}
#endif
#endif
