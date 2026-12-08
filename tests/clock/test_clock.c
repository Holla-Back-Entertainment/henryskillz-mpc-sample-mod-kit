#include "hs_texture_017_orbit.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); } } while (0)

static double distance(double a, double b)
{
    double d = fabs(a - b);
    return fmin(d, 1.0 - d);
}

static void durations(void)
{
    const double expected[] = {2.0, 1.0, .5, .25, .125, .0625, .375, 1.0 / 6.0};
    hs_clock_state s = {0};
    hs_clock_config cfg = hs_clock_default_config();
    cfg.mode = HS_CLOCK_MANUAL_BPM;
    for (unsigned rate = 44100; rate <= 48000; rate += 3900) {
        hs_clock_prepare(&s, rate);
        for (unsigned d = 0; d < HS_DIV_COUNT; ++d) {
            CHECK(hs_clock_set_division(&cfg, (hs_clock_division)d));
            hs_clock_begin_block(&s, &cfg, NULL, 32);
            const hs_clock_status st = hs_clock_get_status(&s);
            CHECK(st.bpm_valid && st.bpm == 120 && st.period_valid && !st.transport_valid);
            CHECK(fabs(st.period_samples / (rate * expected[d]) - 1.0) < 1e-9);
            if (d == HS_DIV_QUARTER) CHECK(st.period_samples == rate / 2.0);
            hs_clock_end_block(&s);
        }
    }
    CHECK(!hs_clock_set_division(&cfg, HS_DIV_COUNT));
}

static double run_partitions(uint64_t total, uint32_t block)
{
    const uint32_t mixed[] = {1, 16, 64, 127, 256, 1024, 31};
    hs_clock_state s = {0};
    hs_clock_config cfg = hs_clock_default_config();
    cfg.free_hz = 3.141592653589793;
    hs_clock_prepare(&s, 48000);
    double max_error = 0.0;
    unsigned index = 0;
    for (uint64_t offset = 0; offset < total;) {
        uint32_t frames = block ? block : mixed[index++ % 7];
        if (frames > total - offset) frames = (uint32_t)(total - offset);
        hs_clock_begin_block(&s, &cfg, NULL, frames);
        const double expected = fmod((offset + frames - 1) * cfg.free_hz / 48000.0, 1.0);
        max_error = fmax(max_error, distance(hs_clock_phase_at(&s, frames - 1), expected));
        hs_clock_end_block(&s);
        offset += frames;
    }
    CHECK(s.position.cycle == (uint32_t)(total * cfg.free_hz / 48000.0));
    return max_error;
}

static void partitions(void)
{
    const uint32_t blocks[] = {1, 16, 64, 127, 256, 1024, 0};
    double short_error = 0.0, hour_error = 0.0;
    for (unsigned i = 0; i < sizeof blocks / sizeof blocks[0]; ++i) {
        short_error = fmax(short_error, run_partitions(48000, blocks[i]));
        if (blocks[i] != 1)
            hour_error = fmax(hour_error, run_partitions(UINT64_C(172800000), blocks[i]));
    }
    CHECK(short_error < 1e-8 && hour_error < 1e-6);
    printf("T03/T04 maximum phase errors: short %.3g, hour %.3g cycles\n", short_error, hour_error);
}

static void host_and_lifecycle(void)
{
    hs_clock_state s = {0}, other = {0};
    hs_clock_prepare(&s, 48000);
    hs_clock_prepare(&other, 44100);
    hs_clock_config cfg = hs_clock_default_config();
    cfg.mode = HS_CLOCK_MANUAL_BPM;
    hs_clock_begin_block(&s, &cfg, NULL, 480);
    CHECK(hs_clock_phase_at(&s, 479) == hs_clock_phase_at(&s, 479));
    CHECK(hs_clock_phase_at(&s, 480) == 0);
    hs_clock_end_block(&s);
    const double manual_end = s.position.phase;
    cfg.manual_bpm = 180;
    hs_clock_begin_block(&s, &cfg, NULL, 480);
    CHECK(hs_clock_phase_at(&s, 0) == manual_end);
    CHECK(hs_clock_get_status(&s).hz == 3);
    hs_clock_end_block(&s);
    CHECK(other.position.phase == 0);
    const double end = s.position.phase;

    cfg.mode = HS_CLOCK_HOST_PHASE;
    cfg.reset_policy = HS_CLOCK_FOLLOW_BEAT;
    hs_time_snapshot t = {.valid = HS_TIME_BPM, .bpm = 90, .beat = -2.25, .playing = 1};
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.effective_mode == HS_CLOCK_HOST_RATE && s.status.fallback == HS_CLOCK_NO_HOST_PHASE);
    CHECK(!s.status.transport_valid && s.status.hz == 1.5 && hs_clock_phase_at(&s, 0) == end);
    hs_clock_end_block(&s);
    t.valid |= HS_TIME_BEAT | HS_TIME_PLAYING | HS_TIME_GENERATION;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.effective_mode == HS_CLOCK_HOST_PHASE && s.status.discontinuity);
    CHECK(hs_clock_phase_at(&s, 0) == .75 && hs_clock_position_at(&s, 0).cycle == UINT32_MAX - 2);
    CHECK(fabs(hs_clock_phase_at(&s, 479) - (.75 + 479 * 1.5 / 48000)) < 1e-12);
    hs_clock_end_block(&s);

    t.beat = -2.235;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(!s.status.discontinuity);
    hs_clock_end_block(&s);
    t.bpm = 120;
    t.beat = -2.220;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(!s.status.discontinuity && s.status.hz == 2);
    hs_clock_end_block(&s);

    t.playing = 0;
    t.valid |= HS_TIME_JUMP;
    const double hold = s.position.phase;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.transport_valid && !s.status.playing && hs_clock_phase_at(&s, 479) == hold);
    CHECK(s.status.discontinuity);
    t.valid &= ~HS_TIME_JUMP;
    hs_clock_end_block(&s);
    CHECK(s.position.phase == hold);
    t.playing = 1;
    t.beat = 8.25;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.discontinuity && hs_clock_phase_at(&s, 0) == .25);
    hs_clock_end_block(&s);

    t.beat = 3.5;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.discontinuity && hs_clock_phase_at(&s, 0) == .5);
    hs_clock_end_block(&s);
    t.beat = 3.52;
    ++t.generation;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.discontinuity);
    hs_clock_end_block(&s);

    const double pre_loss = s.position.phase;
    hs_clock_begin_block(&s, &cfg, NULL, 480);
    CHECK(s.status.effective_mode == HS_CLOCK_MANUAL_BPM && s.status.fallback == HS_CLOCK_NO_HOST_BPM);
    CHECK(!s.status.transport_valid && s.status.bpm == 180 && hs_clock_phase_at(&s, 0) == pre_loss);
    hs_clock_end_block(&s);
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.discontinuity && s.status.bpm == 120);
    hs_clock_end_block(&s);

    cfg.mode = HS_CLOCK_HOST_RATE;
    cfg.reset_policy = HS_CLOCK_RESET_ON_START;
    t.playing = 0;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    hs_clock_end_block(&s);
    t.playing = 1;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.discontinuity && hs_clock_phase_at(&s, 0) == 0);
    hs_clock_end_block(&s);

    const double before_rate = s.position.phase;
    hs_clock_prepare(&s, 96000);
    cfg.mode = HS_CLOCK_MANUAL_BPM;
    hs_clock_begin_block(&s, &cfg, NULL, 480);
    CHECK(hs_clock_phase_at(&s, 0) == before_rate && s.status.period_samples == 32000);
    hs_clock_end_block(&s);
    hs_clock_reset(&s);
    CHECK(s.position.phase == 0 && !s.status.phase_valid);
    hs_clock_begin_block(&s, &cfg, NULL, 480);
    CHECK(s.status.bpm == cfg.manual_bpm && hs_clock_phase_at(&s, 0) == 0);
    hs_clock_end_block(&s);
}

static void invalid(void)
{
    const double bad[] = {NAN, INFINITY, -INFINITY, 0, -10, 1001};
    hs_clock_state s = {0};
    hs_clock_prepare(&s, NAN);
    hs_clock_config cfg = hs_clock_default_config();
    cfg.mode = HS_CLOCK_HOST_PHASE;
    cfg.division_den = 0;
    cfg.manual_bpm = NAN;
    cfg.free_hz = INFINITY;
    hs_time_snapshot t = {.valid = HS_TIME_BPM | HS_TIME_BEAT | HS_TIME_PLAYING, .beat = NAN, .playing = 2};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        t.bpm = bad[i];
        hs_clock_begin_block(&s, &cfg, &t, 480);
        CHECK(s.status.fallback == (HS_CLOCK_BAD_CONFIG | HS_CLOCK_BAD_SAMPLE_RATE | HS_CLOCK_NO_HOST_BPM));
        CHECK(s.status.bpm == 120 && !s.status.transport_valid && s.status.period_samples == 24000);
        CHECK(isfinite(hs_clock_phase_at(&s, 479)));
        hs_clock_end_block(&s);
    }
    t.bpm = 120;
    hs_clock_begin_block(&s, &cfg, &t, 480);
    CHECK(s.status.effective_mode == HS_CLOCK_HOST_RATE);
    hs_clock_end_block(&s);
    cfg = hs_clock_default_config();
    cfg.free_hz = 0;
    hs_clock_begin_block(&s, &cfg, NULL, 480);
    CHECK(!s.status.period_valid && !s.status.bpm_valid && s.status.hz == 0);
    CHECK(hs_clock_phase_at(&s, 479) == hs_clock_phase_at(&s, 0));
    hs_clock_end_block(&s);
    cfg.free_hz = 1e-310;
    hs_clock_begin_block(&s, &cfg, NULL, 480);
    CHECK(!s.status.period_valid && (s.status.fallback & HS_CLOCK_BAD_CONFIG));
    hs_clock_end_block(&s);
    const double pos = s.position.phase;
    hs_clock_begin_block(&s, NULL, NULL, 0);
    hs_clock_end_block(&s);
    CHECK(hs_clock_phase_at(&s, UINT32_MAX) == pos);
}

enum { AUDIO_FRAMES = 48000 };
static float input[AUDIO_FRAMES], whole[AUDIO_FRAMES], split[AUDIO_FRAMES], stereo[AUDIO_FRAMES];

static void orbit(void)
{
    hs_orbit_state a = {0}, b = {0};
    hs_orbit_config cfg = {hs_clock_default_config(), HS_ORBIT_SMOOTH_RANDOM, 1.0};
    cfg.clock.free_hz = 17.123;
    hs_orbit_prepare(&a, 48000, 19);
    hs_orbit_prepare(&b, 48000, 19);
    for (unsigned i = 0; i < AUDIO_FRAMES; ++i) input[i] = (float)(.4 + .2 * sin(i * .72));
    hs_orbit_process(&a, &cfg, input, input, whole, stereo, AUDIO_FRAMES);
    CHECK(memcmp(whole, stereo, sizeof whole) == 0);
    for (unsigned offset = 0; offset < AUDIO_FRAMES;) {
        const unsigned remaining = AUDIO_FRAMES - offset;
        const unsigned n = remaining < 127 ? remaining : 127;
        hs_orbit_process(&b, &cfg, input + offset, NULL, split + offset, NULL, n);
        offset += n;
    }
    CHECK(memcmp(whole, split, sizeof whole) == 0);
    hs_orbit_reset(&b);
    memcpy(split, input, sizeof input);
    hs_orbit_process(&b, &cfg, split, NULL, split, NULL, AUDIO_FRAMES);
    CHECK(memcmp(whole, split, sizeof whole) == 0);
    hs_orbit_state c = {0};
    hs_orbit_prepare(&c, 48000, 20);
    hs_orbit_process(&c, &cfg, input, NULL, split, NULL, AUDIO_FRAMES);
    CHECK(memcmp(whole, split, sizeof whole) != 0);
    cfg.depth = 0;
    hs_orbit_process(&a, &cfg, input, NULL, whole, NULL, AUDIO_FRAMES);
    CHECK(memcmp(input + 240, whole + 240, sizeof(float) * (AUDIO_FRAMES - 240)) == 0);
    hs_orbit_reset(&a);
    hs_orbit_process(&a, &cfg, input, NULL, whole, NULL, AUDIO_FRAMES);
    CHECK(memcmp(input, whole, sizeof input) == 0);
    cfg.depth = 1;
    cfg.shape = HS_ORBIT_TRIANGLE;
    cfg.clock.mode = HS_CLOCK_MANUAL_BPM;
    cfg.clock.manual_bpm = 120;
    CHECK(hs_clock_set_division(&cfg.clock, HS_DIV_EIGHTH_DOTTED));
    for (unsigned i = 0; i < AUDIO_FRAMES; ++i) input[i] = .5f;
    hs_orbit_reset(&a);
    hs_orbit_process(&a, &cfg, input, NULL, whole, NULL, AUDIO_FRAMES / 2);
    CHECK(a.clock.status.effective_mode == HS_CLOCK_MANUAL_BPM && a.clock.status.period_samples == 18000);
    cfg.clock.mode = HS_CLOCK_FREE_HZ;
    cfg.clock.free_hz = 20;
    const unsigned midpoint = AUDIO_FRAMES / 2;
    const unsigned shape_change = midpoint + 1000;
    hs_orbit_process(&a, &cfg, input, NULL, whole + midpoint, NULL, shape_change - midpoint);
    cfg.shape = HS_ORBIT_SINE;
    hs_orbit_process(&a, &cfg, input, NULL, whole + shape_change, NULL, AUDIO_FRAMES - shape_change);
    double max_delta = 0;
    for (unsigned i = 1; i < AUDIO_FRAMES; ++i) {
        CHECK(whole[i] >= .375f && whole[i] <= .625f);
        max_delta = fmax(max_delta, fabs(whole[i] - whole[i - 1]));
    }
    CHECK(max_delta < .001);
    printf("M2 gain discontinuity test: max adjacent delta %.6g FS (bound 0.001)\n", max_delta);
}

int main(void)
{
    durations();
    partitions();
    host_and_lifecycle();
    invalid();
    orbit();
    puts("PASS clock and Effect 017 ORBIT");
    return 0;
}
