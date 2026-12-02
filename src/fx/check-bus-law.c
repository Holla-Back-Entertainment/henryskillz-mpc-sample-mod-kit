/* check-bus-law: the HS Bus Compressor's gain-reduction table (hs_bus_law.h, from gen-bus-law.py).
 *  1. GR never falls as the input rises, as the ratio steps up or as the threshold comes down.
 *  2. GR is exactly 0 below the knee (x <= T - W/2), and every row is 0 at the load default (+20 dB).
 *  3. The effect itself: at the load default a 0 dBFS signal passes untouched; at 4:1 a steady 0 dBFS
 *     signal settles to the law's GR plus hs_bus.c's fixed-release offset (+0.048 dB per dB over 8 dB
 *     at the default attack and release step -2).
 *   cc -O2 -Wall -Wextra -Werror -I. check-bus-law.c hs_env.c -lm -pthread -o /tmp/check-bus-law && /tmp/check-bus-law */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "hs_bus.c"

static float run_level(float threshold, float ratio, float level, float *control)
{
    enum { N = 256 };
    LADSPA_Handle h = hs_bus_descriptor.instantiate(&hs_bus_descriptor, 48000);
    float in[N];
    for (int k = 0; k < BUS_COUNT; ++k) control[k] = defaults[k];
    control[BUS_THRESHOLD] = threshold;
    control[BUS_RATIO] = ratio;
    control[BUS_RELEASE] = -2;
    for (int k = 0; k < BUS_COUNT; ++k) hs_bus_descriptor.connect_port(h, FIRST + k, control + k);
    hs_bus_descriptor.activate(h);
    float l[N], r[N];
    for (int i = 0; i < N; ++i) in[i] = level;
    hs_bus_descriptor.connect_port(h, IL, in);
    hs_bus_descriptor.connect_port(h, IR, in);
    hs_bus_descriptor.connect_port(h, OL, l);
    hs_bus_descriptor.connect_port(h, OR, r);
    for (int b = 0; b < 400; ++b) hs_bus_descriptor.run(h, N);
    float gain = l[N - 1] / level;
    hs_bus_descriptor.cleanup(h);
    return gain;
}

int main(void)
{
    for (int row = 0; row < 9; ++row)
        for (int q = 0; q < 7; ++q)
            for (int i = 0; i < 25; ++i) {
                int v = bus_gr[row][q][i];
                if (i) assert(v >= bus_gr[row][q][i - 1]);
                if (q) assert(v >= bus_gr[row][q - 1][i]);
                if (row) assert(v <= bus_gr[row - 1][q][i]);
                float x = 3.0f * (i - 24), t = 6.0f * row - 42;
                if (x <= t - 3) assert(v == 0);
                if (row == 8) assert(v == 0);
            }
    puts("table: monotonic in level, ratio and threshold; 0 below the knee and at +20 dB");

    float control[BUS_COUNT];
    float gain = run_level(20, 1.5f, 1.0f, control);
    assert(gain == 1.0f);
    static const struct { float knob, law; } cases[] = {{-20, 31.5f}, {0, 13.5f}, {10, 4.5f}};
    for (int c = 0; c < 3; ++c) { /* ratio step 3 = 4:1; T = 1.2*knob - 18 dBFS */
        float want = cases[c].law + .048f * fmaxf(0, cases[c].law - 8);
        float db = -20 * log10f(run_level(cases[c].knob, 3, 1.0f, control));
        printf("4:1, threshold %+.0f: 0 dBFS in, %.2f dB GR (law %.2f, with offset %.2f)\n",
               cases[c].knob, db, cases[c].law, want);
        assert(fabsf(db - want) < 0.05f);
    }
    puts("bus law check passed");
    return 0;
}
