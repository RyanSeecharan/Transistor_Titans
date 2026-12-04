#include "metrics.h"
#include <string.h>

static uint16_t previous_median(metrics_t const * m, uint8_t * n)
{
    uint16_t a[MEDIAN_LENGTH];
    *n = 0U;
    for (uint16_t i = 0U; i < m->count && *n < MEDIAN_LENGTH; ++i)
    {
        ibi_entry_t const * e =
            &m->entries[(m->head + IBI_HISTORY_DEPTH - 1U - i) %
                        IBI_HISTORY_DEPTH];
        if (!e->valid || e->chain != m->chain)
        {
            break;
        }
        uint16_t v = e->ibi_ms;
        uint8_t j = *n;
        while (j > 0U && a[j - 1U] > v)
        {
            a[j] = a[j - 1U];
            --j;
        }
        a[j] = v;
        ++*n;
    }
    return *n == 0U ? 0U : a[*n / 2U];
}
void metrics_reset(metrics_t * m, uint32_t now_ms)
{
    memset(m, 0, sizeof(*m));
    m->first_ms = now_ms;
    m->chain = 1U;
}
void metrics_break(metrics_t * m, uint32_t now_ms)
{
    (void)now_ms;
    if (m->have_pulse)
    {
        ++m->chain;
    }
    m->have_pulse = 0U;
    m->have_valid = 0U;
    m->reject_run = 0U;
}
bool metrics_add_pulse(metrics_t * m, uint32_t pulse_ms)
{
    if (m->have_pulse == 0U)
    {
        m->last_pulse_ms = pulse_ms;
        m->have_pulse = 1U;
        return false;
    }
    uint32_t dt = pulse_ms - m->last_pulse_ms;
    if (dt < REFRACTORY_MS)
    {
        return false;
    }
    m->last_pulse_ms = pulse_ms;
    uint8_t n;
    uint16_t med = previous_median(m, &n);
    uint32_t diff = dt > med ? dt - med : med - dt;
    bool good = dt >= MIN_IBI_MS && dt <= MAX_IBI_MS;
    if (n >= 3U && diff * 100U > (uint32_t)med * ARTIFACT_PCT)
    {
        good = false;
    }
    ibi_entry_t * e = &m->entries[m->head];
    e->end_ms = pulse_ms;
    e->ibi_ms = dt <= UINT16_MAX ? (uint16_t)dt : UINT16_MAX;
    e->chain = m->chain;
    e->valid = (uint8_t)good;
    m->head = (uint16_t)((m->head + 1U) % IBI_HISTORY_DEPTH);
    if (m->count < IBI_HISTORY_DEPTH)
    {
        ++m->count;
    }
    if (good)
    {
        ++m->accepted;
        m->have_valid = 1U;
        m->last_valid_ms = pulse_ms;
        m->reject_run = 0U;
    }
    else
    {
        ++m->rejected;
        ++m->chain;
        m->have_valid = 0U;
        if (++m->reject_run >= REACQUIRE_REJECTS)
        {
            m->have_pulse = 0U;
            m->reject_run = 0U;
        }
    }
    return good;
}
void metrics_result(metrics_t const * m, uint32_t now_ms, measurement_t * out)
{
    uint32_t total_ms = 0U, valid_ms = 0U;
    uint16_t n_bpm = 0U, n = 0U, bad = 0U, nn50 = 0U, prev = 0U;
    uint32_t prev_chain = 0U;
    bool adjacent = false;
    out->bpm_x10 = VALUE_INVALID;
    out->pnn_x10 = VALUE_INVALID;
    out->accepted = m->accepted;
    out->rejected = m->rejected;
    if (!m->have_valid || now_ms - m->last_valid_ms > STALE_MS)
    {
        out->flags |= QF_STALE;
    }
    else
    {
        for (uint16_t k = 0U; k < m->count && n_bpm < BPM_AVG_COUNT; ++k)
        {
            ibi_entry_t const * e =
                &m->entries[(m->head + IBI_HISTORY_DEPTH - 1U - k) %
                            IBI_HISTORY_DEPTH];
            if (!e->valid || e->chain != m->chain)
            {
                break;
            }
            total_ms += e->ibi_ms;
            ++n_bpm;
        }
        if (n_bpm >= BPM_MIN_COUNT && total_ms != 0U)
        {
            out->bpm_x10 =
                (int16_t)((600000UL * n_bpm + total_ms / 2U) / total_ms);
        }
        else
        {
            out->flags |= QF_ACQUIRING;
        }
    }
    for (uint16_t k = 0U; k < m->count; ++k)
    {
        ibi_entry_t const * e =
            &m->entries[(m->head + IBI_HISTORY_DEPTH - m->count + k) %
                        IBI_HISTORY_DEPTH];
        /* Both endpoints have to be inside the rolling window. */
        if (now_ms - e->end_ms > PNN_WINDOW_MS ||
            now_ms - (e->end_ms - e->ibi_ms) > PNN_WINDOW_MS)
        {
            adjacent = false;
            continue;
        }
        if (!e->valid)
        {
            ++bad;
            adjacent = false;
            continue;
        }
        ++n;
        valid_ms += e->ibi_ms;
        uint16_t delta = e->ibi_ms > prev ? e->ibi_ms - prev : prev - e->ibi_ms;
        if (adjacent && e->chain == prev_chain && delta > PNN_DIFF_MS)
        {
            ++nn50;
        }
        prev = e->ibi_ms;
        prev_chain = e->chain;
        adjacent = true;
    }
    out->intervals = n;
    if (out->bpm_x10 != VALUE_INVALID &&
        now_ms - m->first_ms >= PNN_WINDOW_MS && n >= PNN_MIN_INTERVALS &&
        valid_ms * 100U >= PNN_WINDOW_MS * PNN_MIN_VALID_PCT &&
        (uint32_t)n * 100U >= (uint32_t)(n + bad) * PNN_MIN_VALID_PCT)
    {
        out->pnn_x10 = (int16_t)(((uint32_t)nn50 * 1000U + n / 2U) / n);
    }
    else
    {
        out->flags |= QF_PNN_WARM;
    }
}
int16_t metrics_pnn50(uint16_t const * ibi, uint8_t const * valid, size_t n)
{
    size_t count = 0U, nn = 0U;
    for (size_t i = 0U; i < n; ++i)
    {
        if (!valid[i])
        {
            continue;
        }
        ++count;
        if (i > 0U && valid[i - 1U])
        {
            uint16_t delta = ibi[i] > ibi[i - 1U] ? ibi[i] - ibi[i - 1U]
                                                  : ibi[i - 1U] - ibi[i];
            if (delta > PNN_DIFF_MS)
            {
                ++nn;
            }
        }
    }
    return count ? (int16_t)((nn * 1000U + count / 2U) / count) : VALUE_INVALID;
}
