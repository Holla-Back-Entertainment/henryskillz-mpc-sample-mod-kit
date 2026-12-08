#define _POSIX_C_SOURCE 200809L
#include "hs_clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

enum { BATCHES = 201, BLOCKS = 4096, FRAMES = 128 };
static volatile double sink;

static uint64_t now_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) exit(1);
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

static int compare(const void *a, const void *b)
{
    const double x = *(const double *)a;
    const double y = *(const double *)b;
    return (x > y) - (x < y);
}

static double batch(unsigned variant, hs_clock_state *s, const hs_clock_config *cfg)
{
    const uint64_t before = now_ns();
    for (unsigned block = 0; block < BLOCKS; ++block) {
        if (variant) hs_clock_begin_block(s, cfg, NULL, FRAMES);
        double checksum = block;
        if (variant == 2) {
            for (unsigned i = 0; i < FRAMES; ++i)
                checksum += hs_clock_phase_at(s, i);
        }
        if (variant) hs_clock_end_block(s);
        sink = checksum;
    }
    return (double)(now_ns() - before) / BLOCKS;
}

int main(void)
{
    const char *names[] = {"baseline", "clock_begin_end", "clock_128_phase_reads"};
    double times[3][BATCHES];
    hs_clock_state s = {0};
    hs_clock_config cfg = hs_clock_default_config();
    cfg.mode = HS_CLOCK_MANUAL_BPM;
    hs_clock_prepare(&s, 48000);
    for (unsigned v = 0; v < 3; ++v) (void)batch(v, &s, &cfg);
    for (unsigned i = 0; i < BATCHES; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            unsigned v = (i + j) % 3;
            times[v][i] = batch(v, &s, &cfg);
        }
    }
    puts("variant,sample_rate,frames,blocks_per_batch,batches,p50_ns_per_block,p95_ns_per_block,p99_ns_per_block,max_batch_mean_ns_per_block");
    for (unsigned v = 0; v < 3; ++v) {
        qsort(times[v], BATCHES, sizeof times[v][0], compare);
        printf("%s,48000,%u,%u,%u,%.3f,%.3f,%.3f,%.3f\n",
               names[v], FRAMES, BLOCKS, BATCHES, times[v][100], times[v][190],
               times[v][198], times[v][200]);
    }
    return 0;
}
