/* HS Drive Sat check: the transfer curves (hs_xsat_curves.h) and the effect's gain.
 *  1. Every curve passes through 0, is bounded, and its odd part rises monotonically to the
 *     ceiling (1.0, or 2.0 with +6dB Headroom) with slope 1 at the origin.
 *  2. A -20 dBFS sine comes out at unity gain (within 0.5 dB) at 0 dB Drive, whatever Shape,
 *     Depth, Harmonics and Headroom are set to.
 *  3. Driven hard (+24 dB Drive, 0 dB Input), the output stays finite and below +8 dBFS.
 * cc -O2 -Wall -Wextra -Werror -I. check-xsat.c hs_xsat.c hs_env.c -lm -o /tmp/check-xsat && /tmp/check-xsat */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "ladspa.h"
#include "hs_xsat.h"
#include "hs_xsat_curves.h"
extern const LADSPA_Descriptor hs_xsat_descriptor;
/* not CHECK(): stays on under -DNDEBUG */
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "check-xsat: %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

enum { RATE = 48000, N = RATE };
static float in[2][N], out[2][N], ctl[XS_COUNT];

static void check_curves(void)
{
    for (int i = 0; i < 7; ++i) for (int j = 0; j < 3; ++j) for (int k = 0; k < 3; ++k)
        for (int h = 0; h < 2; ++h) {
            const int16_t *odd = xs_curves[i][j][k][h][0], *even = xs_curves[i][j][k][h][1];
            int ceiling = h ? 24000 : 12000;
            CHECK(odd[0] == 0 && even[0] == 0);
            float slope = odd[1] * 64.0f / 12000;
            CHECK(fabsf(slope - 1) < .02f);
            for (int n = 1; n <= XS_STEPS; ++n) {
                CHECK(odd[n] >= odd[n-1]);
                CHECK(odd[n] <= ceiling + 1);
                CHECK(abs(even[n]) <= ceiling);
            }
            if (k == 0) for (int n = 0; n <= XS_STEPS; ++n) CHECK(even[n] == 0);
        }
}

static double run(float drive, float shape, float depth, float harm, float head, float amp, double *peak)
{
    const LADSPA_Descriptor *d = &hs_xsat_descriptor;
    LADSPA_Handle h = d->instantiate(d, RATE);
    for (int c = 0; c < 2; ++c) { d->connect_port(h, c, in[c]); d->connect_port(h, 2 + c, out[c]); }
    for (int i = 0; i < XS_COUNT; ++i) {
        const LADSPA_PortRangeHint *r = &d->PortRangeHints[4 + i];
        ctl[i] = i >= XS_MOD ? r->LowerBound : 0;
        d->connect_port(h, 4 + i, &ctl[i]);
    }
    ctl[XS_DRIVE] = drive; ctl[XS_SHAPE] = shape; ctl[XS_DEPTH] = depth;
    ctl[XS_HARMONICS] = harm; ctl[XS_MIX] = 100; ctl[XS_HEADROOM] = head;
    for (int n = 0; n < N; ++n) in[0][n] = in[1][n] = amp * sinf(2 * (float)M_PI * 1000 * n / RATE);
    d->activate(h);
    d->run(h, N);
    double si = 0, so = 0;
    *peak = 0;
    for (int n = N / 2; n < N; ++n) {
        CHECK(isfinite(out[0][n]) && isfinite(out[1][n]));
        si += in[0][n] * in[0][n];
        so += out[0][n] * out[0][n];
        if (fabs(out[0][n]) > *peak) *peak = fabs(out[0][n]);
    }
    d->cleanup(h);
    return 10 * log10(so / si);
}

int main(void)
{
    check_curves();
    static const float shapes[] = {-50, -25, 0, 25, 50}, depths[] = {0, 25, 50, 75, 100}, harms[] = {0, 50, 100};
    double worst = 0, peak;
    for (int a = 0; a < 5; ++a) for (int b = 0; b < 5; ++b) for (int c = 0; c < 3; ++c)
        for (int head = 0; head < 2; ++head) {
            double g = run(0, shapes[a], depths[b], harms[c], head, .1f, &peak);
            if (fabs(g) > fabs(worst)) worst = g;
            CHECK(fabs(g) < .5);
            run(24, shapes[a], depths[b], harms[c], head, 1, &peak);
            CHECK(peak < 2.5);
        }
    printf("check-xsat: curves ok; -20 dBFS gain worst %+.2f dB; +24 dB drive bounded\n", worst);
    return 0;
}
