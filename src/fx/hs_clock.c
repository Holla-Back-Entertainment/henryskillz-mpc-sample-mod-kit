#include "hs_clock.h"

#include <math.h>

static int in_range(double value, double min, double max)
{
    return isfinite(value) && value >= min && value <= max;
}

hs_clock_config hs_clock_default_config(void)
{
    return (hs_clock_config){HS_CLOCK_FREE_HZ, 120.0, 1.0, 1, 1, HS_CLOCK_CONTINUOUS};
}

int hs_clock_set_division(hs_clock_config *cfg, hs_clock_division division)
{
    static const uint32_t ratio[HS_DIV_COUNT][2] = {
        {4, 1}, {2, 1}, {1, 1}, {1, 2}, {1, 4}, {1, 8}, {3, 4}, {1, 3}
    };
    if ((unsigned)division >= HS_DIV_COUNT) return 0;
    cfg->division_num = ratio[division][0];
    cfg->division_den = ratio[division][1];
    return 1;
}

void hs_clock_prepare(hs_clock_state *s, double sample_rate)
{
    if (!s->prepared) {
        *s = (hs_clock_state){0};
        s->config = hs_clock_default_config();
        s->sample_rate = 48000.0;
        s->prepared = 1;
    }
    s->invalid_sample_rate = !in_range(sample_rate, 1.0, 768000.0);
    if (!s->invalid_sample_rate) s->sample_rate = sample_rate;
    s->frames = 0;
    s->status = (hs_clock_status){0};
    s->previous_flags = 0;
    s->previous_phase_lock = 0;
}

void hs_clock_reset(hs_clock_state *s)
{
    s->position = (hs_clock_position){0};
    s->status = (hs_clock_status){0};
    s->frames = 0;
    s->previous_flags = 0;
    s->previous_phase_lock = 0;
}

static uint32_t update_config(hs_clock_config *current, const hs_clock_config *input)
{
    unsigned invalid = 0;
    if (!input) return HS_CLOCK_BAD_CONFIG;
    if (input->mode <= HS_CLOCK_HOST_PHASE) current->mode = input->mode;
    else invalid = 1;
    if (in_range(input->manual_bpm, 20.0, 300.0)) current->manual_bpm = input->manual_bpm;
    else invalid = 1;
    if (input->free_hz == 0.0 || in_range(input->free_hz, 1e-6, 1000.0))
        current->free_hz = input->free_hz;
    else invalid = 1;
    if (input->division_num && input->division_den) {
        current->division_num = input->division_num;
        current->division_den = input->division_den;
    } else invalid = 1;
    if (input->reset_policy <= HS_CLOCK_FOLLOW_BEAT) current->reset_policy = input->reset_policy;
    else invalid = 1;
    return invalid ? HS_CLOCK_BAD_CONFIG : 0;
}

static hs_clock_position advance(hs_clock_position anchor, double cycles)
{
    const double wrap_count = 4294967296.0;
    double total = anchor.phase + cycles;
    double whole = floor(total);
    anchor.phase = total - whole;
    if (anchor.phase >= 1.0) {
        anchor.phase = 0.0;
        whole += 1.0;
    }
    if (whole >= 0.0 && whole < wrap_count) {
        anchor.cycle += (uint32_t)whole;
    } else {
        whole = fmod(whole, wrap_count);
        if (whole < 0.0) whole += wrap_count;
        anchor.cycle += (uint32_t)whole;
    }
    return anchor;
}

void hs_clock_begin_block(hs_clock_state *s, const hs_clock_config *cfg,
                          const hs_time_snapshot *host, uint32_t frames)
{
    if (!frames || !s->prepared) return;

    const uint32_t old_num = s->config.division_num, old_den = s->config.division_den;
    hs_clock_status st = {0};
    st.fallback = update_config(&s->config, cfg);
    if (s->invalid_sample_rate) st.fallback |= HS_CLOCK_BAD_SAMPLE_RATE;
    st.requested_mode = cfg ? cfg->mode : s->config.mode;
    st.effective_mode = s->config.mode;

    const uint32_t flags = host ? host->valid : 0;
    const int wants_host = s->config.mode >= HS_CLOCK_HOST_RATE;
    const int has_bpm = (flags & HS_TIME_BPM) && in_range(host->bpm, 1.0, 1000.0);
    const int has_beat = (flags & HS_TIME_BEAT) && in_range(host->beat, -1e12, 1e12);
    st.transport_valid = wants_host && (flags & HS_TIME_PLAYING) && host->playing <= 1;
    st.playing = st.transport_valid && host->playing;
    const int start = st.playing && (s->previous_flags & HS_TIME_PLAYING) && !s->previous_playing;
    const int phase_lock = s->config.mode == HS_CLOCK_HOST_PHASE &&
                           has_bpm && has_beat && st.transport_valid;

    if (wants_host && !has_bpm) {
        st.effective_mode = HS_CLOCK_MANUAL_BPM;
        st.fallback |= HS_CLOCK_NO_HOST_BPM;
    } else if (st.effective_mode == HS_CLOCK_HOST_PHASE && !phase_lock) {
        st.effective_mode = HS_CLOCK_HOST_RATE;
        st.fallback |= HS_CLOCK_NO_HOST_PHASE;
    }

    const double beats_per_cycle = (double)s->config.division_num / s->config.division_den;
    st.bpm_valid = st.effective_mode != HS_CLOCK_FREE_HZ;
    if (st.bpm_valid) st.bpm = st.effective_mode >= HS_CLOCK_HOST_RATE ? host->bpm : s->config.manual_bpm;
    st.hz = st.bpm_valid ? st.bpm / (60.0 * beats_per_cycle) : s->config.free_hz;
    st.period_valid = st.hz > 0;
    if (st.period_valid) st.period_samples = s->sample_rate / st.hz;
    st.phase_valid = 1;
    s->step = st.hz / s->sample_rate;

    if (phase_lock) {
        const int changed_epoch = (flags & s->previous_flags & HS_TIME_GENERATION) &&
                                  s->generation != host->generation;
        st.discontinuity = changed_epoch || (flags & HS_TIME_JUMP);
        if (st.playing) {
            const double beat_step = st.bpm / (60.0 * s->sample_rate);
            const int division_changed = (uint64_t)old_num * s->config.division_den !=
                                         (uint64_t)old_den * s->config.division_num;
            const int unexpected_beat = s->previous_phase_lock && s->previous_playing &&
                st.bpm == s->previous_bpm && fabs(host->beat - s->expected_beat) > fmax(1e-9, beat_step);
            st.discontinuity |= !s->previous_phase_lock || start || division_changed || unexpected_beat;
            s->position = advance((hs_clock_position){0}, host->beat / beats_per_cycle);
            s->expected_beat = host->beat + frames * beat_step;
        } else {
            s->step = 0;
        }
    } else if (st.effective_mode == HS_CLOCK_HOST_RATE && start &&
               s->config.reset_policy == HS_CLOCK_RESET_ON_START) {
        st.discontinuity = 1;
        s->position = (hs_clock_position){0};
    }

    s->previous_flags = (st.transport_valid ? HS_TIME_PLAYING : 0) |
                        (phase_lock ? flags & HS_TIME_GENERATION : 0);
    s->previous_playing = st.playing;
    s->previous_bpm = st.bpm;
    s->previous_phase_lock = phase_lock;
    if (phase_lock && (flags & HS_TIME_GENERATION)) s->generation = host->generation;
    s->frames = frames;
    s->status = st;
}

hs_clock_position hs_clock_position_at(const hs_clock_state *s, uint32_t frame_offset)
{
    if (frame_offset >= s->frames) return s->position;
    return advance(s->position, frame_offset * s->step);
}

double hs_clock_phase_at(const hs_clock_state *s, uint32_t frame_offset)
{
    return hs_clock_position_at(s, frame_offset).phase;
}

hs_clock_status hs_clock_get_status(const hs_clock_state *s) { return s->status; }

void hs_clock_end_block(hs_clock_state *s)
{
    if (!s->frames) return;
    s->position = advance(s->position, s->frames * s->step);
    s->frames = 0;
}
