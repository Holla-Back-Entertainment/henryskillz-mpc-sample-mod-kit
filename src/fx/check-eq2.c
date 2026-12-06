/* HS Para EQ shapes: bells hit their gain, shelves reach theirs, every pass filter is 3 dB down
 * at its frequency, flat in its passband and stable.
 * cc -O2 -I. check-eq2.c hs_eq2.c -lm -o check-eq2 && ./check-eq2 */
#undef NDEBUG   /* the checks are asserts: keep them in optimised builds */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ladspa.h"
#include "hs_eq2.h"
extern const LADSPA_Descriptor hs_eq2_descriptor;
int hs_eq2_response_of(const float *v, unsigned long rate, int which, int points, float *db);
enum { RATE = 48000, P = 1201, N = 1 << 16 };   /* P points: 1/120 decade apart, 20 Hz .. 20 kHz */

static float ctl[EQ_COUNT], db[P];

static void band(float freq, float gain, float q, int type, int bell, int family, int slope)
{
    memset(ctl, 0, sizeof ctl);
    for (int b = 0; b < EQ_BANDS; ++b) {
        float *x = ctl + EQ_FIRST + b * EB_COUNT;
        x[EB_FREQ] = 632; x[EB_Q] = 1; x[EB_TYPE] = EQ_BELL; x[EB_STEREO] = 2;
    }
    float *x = ctl + EQ_FIRST;
    x[EB_FREQ] = freq; x[EB_GAIN] = gain; x[EB_Q] = q; x[EB_TYPE] = type; x[EB_ON] = 1;
    x[EB_BELL] = bell; x[EB_FAMILY] = family; x[EB_SLOPE] = slope;
    assert(hs_eq2_response_of(ctl, RATE, 2, P, db));
}

/* Grid frequency k: centres sit on a point, so a narrow notch is read at its bottom. */
static float grid(int k) { return (float)(20 * pow(1000, (double)k / (P - 1))); }
static const int K1K = 680;   /* 1009 Hz */

static float at(double hz)   /* response at hz, linear in log frequency between points */
{
    double k = log(hz / 20) / log(1000) * (P - 1);
    int i = (int)k;
    if (i >= P - 1) return db[P - 1];
    return (float)(db[i] + (k - i) * (db[i + 1] - db[i]));
}

static void near(float got, float want, float tol, const char *what)
{
    if (fabsf(got - want) > tol) {
        printf("FAIL %s: %.3f dB, want %.3f +- %.3f\n", what, got, want, tol);
        assert(0);
    }
}

/* The audio path: an impulse through run() must stay finite and die away. */
static void stable(const char *what)
{
    static float in[2][N], out[2][N];
    const LADSPA_Descriptor *d = &hs_eq2_descriptor;
    void *h = d->instantiate(d, RATE);
    for (int c = 0; c < 2; ++c) { d->connect_port(h, c, in[c]); d->connect_port(h, c + 2, out[c]); }
    for (int i = 0; i < EQ_COUNT; ++i) d->connect_port(h, 4 + i, &ctl[i]);
    d->activate(h);
    memset(in, 0, sizeof in);
    in[0][0] = in[1][0] = 1;
    d->run(h, N);
    double tail = 0;
    for (int n = 0; n < N; ++n) {
        if (!isfinite(out[0][n])) { printf("FAIL %s: not finite\n", what); assert(0); }
        if (n > N - 4096) tail = fmax(tail, fabs(out[0][n]));
    }
    if (tail > 1e-6) { printf("FAIL %s: tail %.2g\n", what, tail); assert(0); }
    d->cleanup(h);
}

int main(void)
{
    char what[96];
    /* Bells: every shape and gain lands its gain at the centre and is flat far away. */
    for (int shape = 0; shape <= 8; ++shape)
        for (float g = -20; g <= 20; g += 2) {
            if (g == 0) continue;
            band(grid(K1K), g, 1, EQ_BELL, shape, 0, 0);
            snprintf(what, sizeof what, "bell shape %d %+g dB at 1 kHz", shape, g);
            near(db[K1K], g, .01f, what);
            for (int k = 0; k < P; ++k) assert(g > 0 ? db[k] <= g + .01f && db[k] >= -.01f
                                                      : db[k] >= g - .01f && db[k] <= .01f);
            /* a wide constant-Q cut still reaches a few octaves: allow 2% of the gain */
            float far = fabsf(g) <= 6 ? .1f : .02f * fabsf(g);
            near(at(20), 0, far, what);
            near(at(20000), 0, far, what);
            stable(what);
        }
    band(1000, 6, 1, EQ_BELL, 8, 0, 0);
    printf("+6 dB bell, 1 kHz, Q 1, CONST Q NEW: %.3f dB at 1 kHz, %.3f at 20 Hz, %.3f at 20 kHz\n",
           at(1000), at(20), at(20000));
    /* Equal boost and cut exponents: the cut is the exact inverse of the boost. */
    static const int mirrored[] = {0, 2, 3, 4, 8};
    for (unsigned i = 0; i < sizeof mirrored / sizeof *mirrored; ++i) {
        float boost[P];
        band(700, 9, 2, EQ_BELL, mirrored[i], 0, 0);
        memcpy(boost, db, sizeof boost);
        band(700, -9, 2, EQ_BELL, mirrored[i], 0, 0);
        for (int k = 0; k < P; ++k) assert(fabsf(boost[k] + db[k]) < 1e-3f);
    }
    /* Higher Q is narrower: the response one octave off the centre shrinks. */
    band(1000, 6, 1, EQ_BELL, 0, 0, 0); float wide = at(2000);
    band(1000, 6, 4, EQ_BELL, 0, 0, 0); assert(at(2000) < wide - 1);

    /* Shelves reach their gain and are flat on the other side; half the gain at the corner. */
    for (float g = -18; g <= 18; g += 6) {
        if (g == 0) continue;
        band(1000, g, .7f, EQ_LOW_SHELF, 0, 0, 0);
        snprintf(what, sizeof what, "low shelf %+g dB", g);
        near(at(20), g, .1f, what); near(at(1000), g / 2, .01f, what); near(at(20000), 0, .1f, what);
        stable(what);
        band(1000, g, .7f, EQ_HIGH_SHELF, 0, 0, 0);
        snprintf(what, sizeof what, "high shelf %+g dB", g);
        near(at(20000), g, .1f, what); near(at(1000), g / 2, .01f, what); near(at(20), 0, .1f, what);
        stable(what);
    }

    /* Pass filters: every family and slope, at a low, a middle and a high frequency. */
    static const char *const family[] = {"CUSTOM Q", "CRITICAL", "BESSEL", "GAUSSIAN", "BUTTERWORTH", "CHEBYSHEV"};
    static const int corners[] = {280, K1K, 1041};   /* 101, 1009 and 7990 Hz */
    for (int f = 0; f < 6; ++f)
        for (int n = 1; n <= 8; ++n)
            for (int c = 0; c < 3; ++c)
                for (int type = EQ_HPF; type <= EQ_LPF; ++type) {
                    float hz = grid(corners[c]);
                    band(hz, 0, 1, type, 0, f, n);
                    snprintf(what, sizeof what, "%s %s %d dB/oct at %g Hz", family[f],
                             type == EQ_HPF ? "HPF" : "LPF", 6 * n, hz);
                    near(db[corners[c]], -3.0103f, .01f, what);
                    double pass = type == EQ_HPF ? hz * 16 : hz / 16, stop = type == EQ_HPF ? hz / 8 : hz * 8;
                    if (pass >= 20 && pass <= 20000) near(at(pass), 0, .12f, what);   /* four octaves in; ripple <= .1 dB */
                    if (stop >= 20 && stop <= 20000) {
                        float most = -7.0f * n;   /* three octaves out; CRITICAL is the gentlest family */
                        if (at(stop) > most) { printf("FAIL %s: %.1f dB three octaves out\n", what, at(stop)); assert(0); }
                    }
                    for (int k = 0; k < P; ++k) assert(db[k] < .12f);
                    stable(what);
                }
    /* Custom Q: the knob's Q lifts a resonance on the last stage. */
    band(1000, 0, 4, EQ_LPF, 0, 0, 2);
    float peak = -1e9f;
    for (int k = 0; k < P; ++k) peak = fmaxf(peak, db[k]);
    assert(peak > 9);   /* stage Q 2.83: a 9.3 dB peak */
    near(at(1000), 20 * log10f(4 * .70710678f), .02f, "custom Q 4, 12 dB/oct: stage Q at the corner");
    puts("eq2 shape check passed");
}
