#include "signal_processing.h"
#include <string.h>

void signal_reset(signal_t * s, settings_t const * cfg, uint32_t now)
{
    memset(s, 0, sizeof(*s));
    s->cfg = *cfg;
    s->first_ms = now;
    s->flags = QF_ACQUIRING;
    metrics_reset(&s->metrics, now + SETTLE_MS);
}
void signal_sample(signal_t * s, uint32_t now, uint32_t sequence, uint16_t ac,
                   uint16_t dc)
{
    bool gap = s->started &&
               ((sequence - s->last_seq) != 1U || now - s->last_sample_ms > 8U);
    s->ac = ac;
    s->dc = dc;
    s->flags = gap ? QF_GAP : 0U;
    if (dc < s->cfg.dc_min || dc > s->cfg.dc_max)
    {
        s->flags |= QF_DC_BAD;
    }
    if (ac <= s->cfg.ac_min || ac >= s->cfg.ac_max)
    {
        s->flags |= QF_CLIP;
    }
    if (gap)
    {
        s->ma_count = 0U;
        s->ma_idx = 0U;
        s->ma_sum = 0U;
        memset(s->ma, 0, sizeof(s->ma));
    }
    s->last_seq = sequence;
    s->last_sample_ms = now;
    s->ma_sum -= s->ma[s->ma_idx];
    s->ma[s->ma_idx] = ac;
    s->ma_sum += ac;
    s->ma_idx = (uint16_t)((s->ma_idx + 1U) % MA_LENGTH);
    if (s->ma_count < MA_LENGTH)
    {
        ++s->ma_count;
    }
    int32_t value = (int32_t)((s->ma_sum * 256U) / s->ma_count);
    if (!s->started || gap)
    {
        s->baseline_q8 = value;
        s->envelope_q8 = 0;
    }
    s->started = true;
    s->baseline_q8 += (value - s->baseline_q8) / (int32_t)BASELINE_SAMPLES;
    int32_t y = s->cfg.invert ? s->baseline_q8 - value : value - s->baseline_q8;
    if (y > s->envelope_q8)
    {
        s->envelope_q8 = y;
    }
    else if (s->envelope_q8 > 0)
    {
        /* exp(-ln(2)/400) approximated by 1-1/577; fixed point. */
        int32_t d = s->envelope_q8 / 577;
        s->envelope_q8 -= d > 0 ? d : 1;
    }
    s->amplitude = (uint16_t)(s->envelope_q8 / 256);
    if (now - s->first_ms < SETTLE_MS)
    {
        s->flags |= QF_ACQUIRING;
    }
    if (s->amplitude < s->cfg.min_amp)
    {
        s->flags |= QF_WEAK;
    }
    if ((s->flags & (QF_DC_BAD | QF_CLIP | QF_GAP | QF_ACQUIRING | QF_WEAK)) !=
        0U)
    {
        metrics_break(&s->metrics, now);
        s->in_peak = false;
        s->previous_q8 = y;
        return;
    }
    int32_t threshold = s->envelope_q8 / 2;
    int32_t min_q8 = (int32_t)s->cfg.min_amp * 256;
    if (threshold < min_q8)
    {
        threshold = min_q8;
    }
    if (!s->in_peak)
    {
        if (y >= threshold && y > s->previous_q8 &&
            (!s->have_peak || now - s->last_peak_ms >= REFRACTORY_MS))
        {
            s->in_peak = true;
            s->peak_q8 = y;
            s->peak_ms = now;
        }
    }
    else if (y > s->peak_q8)
    {
        s->peak_q8 = y;
        s->peak_ms = now;
    }
    else if (y < threshold || now - s->peak_ms > 500U)
    {
        s->in_peak = false;
        s->have_peak = true;
        s->last_peak_ms = s->peak_ms;
        if (!metrics_add_pulse(&s->metrics, s->peak_ms))
        {
            s->flags |= QF_ARTIFACT;
        }
    }
    s->previous_q8 = y;
}
void signal_result(signal_t const * s, uint32_t now, measurement_t * out)
{
    out->flags = s->flags;
    out->ac = s->ac;
    out->dc = s->dc;
    out->amplitude = s->amplitude;
    out->sample_sequence = s->last_seq;
    metrics_result(&s->metrics, now, out);
    if ((out->flags & (QF_DC_BAD | QF_WEAK | QF_CLIP | QF_GAP | QF_STALE |
                       QF_ACQUIRING)) != 0U)
    {
        out->bpm_x10 = VALUE_INVALID;
        out->pnn_x10 = VALUE_INVALID;
    }
}
