#include "alarm.h"
#include "app_config.h"
#include <string.h>

void alarm_reset(alarm_t * a)
{
    memset(a, 0, sizeof(*a));
}

uint8_t alarm_update(alarm_t * a, settings_t const * cfg,
                     measurement_t const * m, bool fault)
{
    int32_t values[4] = {m->bpm_x10, m->bpm_x10, m->pnn_x10, m->pnn_x10};
    int32_t limits[4] = {cfg->hr_low, cfg->hr_high, cfg->pnn_low,
                         cfg->pnn_high};
    uint16_t errors[4] = {cfg->hr_err, cfg->hr_err, cfg->pnn_err, cfg->pnn_err};
    uint8_t old = a->mask & 15U;
    a->mask &= 15U;
    for (uint8_t i = 0U; i < 4U; ++i)
    {
        uint8_t bit = (uint8_t)(1U << i);
        int32_t e = errors[i], h = i < 2U ? HR_HYST_X10 : PNN_HYST_X10;
        int32_t excess =
            (i & 1U) ? values[i] - limits[i] : limits[i] - values[i];
        if (!cfg->alarms_enabled || values[i] < 0 || fault)
        {
            a->mask &= (uint8_t)~bit;
            a->on_count[i] = 0U;
            a->off_count[i] = 0U;
            continue;
        }
        if (excess >= -e && excess <= e)
        {
            a->mask |= AF_NEAR;
        }
        if ((a->mask & bit) == 0U)
        {
            a->off_count[i] = 0U;
            if (excess > e)
            {
                if (++a->on_count[i] >= ALARM_PERSIST)
                {
                    a->mask |= bit;
                    a->on_count[i] = 0U;
                }
            }
            else
            {
                a->on_count[i] = 0U;
            }
        }
        else
        {
            a->on_count[i] = 0U;
            if (excess <= -h)
            {
                if (++a->off_count[i] >= ALARM_PERSIST)
                {
                    a->mask &= (uint8_t)~bit;
                    a->off_count[i] = 0U;
                }
            }
            else
            {
                a->off_count[i] = 0U;
            }
        }
    }
    if (fault)
    {
        a->mask |= AF_FAULT;
    }
    if ((a->mask & 15U & (uint8_t)~old) != 0U)
    {
        a->muted = false;
    }
    return a->mask;
}
void alarm_silence(alarm_t * a, uint32_t now)
{
    a->muted = true;
    a->mute_until = now + SILENCE_MS;
}
bool alarm_beep(alarm_t * a, uint32_t now)
{
    if (a->muted && (int32_t)(now - a->mute_until) >= 0)
    {
        a->muted = false;
    }
    if (a->muted)
    {
        return false;
    }
    uint32_t phase = now % 1000U;
    if ((a->mask & AF_FAULT) != 0U)
    {
        return (now % 3000U) < 500U;
    }
    if ((a->mask & (AF_HR_LOW | AF_HR_HIGH)) != 0U)
    {
        return phase < 200U || (phase >= 400U && phase < 600U);
    }
    if ((a->mask & (AF_PNN_LOW | AF_PNN_HIGH)) != 0U)
    {
        return phase < 100U || (phase >= 200U && phase < 300U) ||
               (phase >= 400U && phase < 500U);
    }
    return false;
}
