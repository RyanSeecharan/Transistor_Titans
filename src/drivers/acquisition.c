#include <sam.h>
#include <FreeRTOS.h>
#include <queue.h>
#include "acquisition.h"
#include "app_config.h"
#include "board_config.h"
#include "hal.h"

/* TC3 match starts a pair of A1/A3 conversions. Each channel gets a
 * discard conversion before its retained reading to reduce mux carryover.
 */
static QueueHandle_t samples;
static volatile uint32_t dropped, sequence, generation;
static volatile uint8_t phase;
static volatile bool active;
static sample_t pair;
#if DIAGNOSTIC_MODE == 6
static volatile uint16_t test_bpm = 60U;
static uint16_t test_period = 200U, test_remainder;
static volatile bool test_alternating;
static uint16_t test_phase;
static bool test_alt;
void acquisition_test_pattern(uint16_t bpm, bool alternating)
{
    test_bpm = bpm;
    test_alternating = alternating;
}
static void waveform_step(void)
{
    /* 10-bit DAC baseline ~1.45 V. 0.39 V depending on loading.
       One triangular negative excursion, 160 ms wide. */
    uint16_t width = 32U;
    uint16_t depth = 0U;
    if (test_phase < width)
    {
        depth = test_phase < width / 2U ? (uint16_t)(test_phase * 6U)
                                        : (uint16_t)((width - test_phase) * 6U);
    }
    dac_output((uint16_t)(450U - depth));
    uint16_t period =
        (uint16_t)(test_period + (test_alternating && test_alt ? 12U : 0U));
    if (++test_phase >= period)
    {
        test_phase = 0U;
        test_alt = !test_alt;
        test_period = (uint16_t)((60U * SAMPLE_HZ) / test_bpm);
        test_remainder =
            (uint16_t)(test_remainder + (60U * SAMPLE_HZ) % test_bpm);
        if (test_remainder >= test_bpm)
        {
            ++test_period;
            test_remainder = (uint16_t)(test_remainder - test_bpm);
        }
    }
}
#endif

static void adc_sync(void)
{
    while (ADC->STATUS.bit.SYNCBUSY)
    {
    }
}
static void tc_sync(void)
{
    while (TC3->COUNT16.STATUS.bit.SYNCBUSY)
    {
    }
}
static void adc_trigger(void)
{
    adc_sync();
    ADC->SWTRIG.reg = ADC_SWTRIG_START;
}
static void adc_channel(uint8_t channel)
{
    adc_sync();
    ADC->INPUTCTRL.reg = ADC_INPUTCTRL_GAIN_DIV2 | ADC_INPUTCTRL_MUXNEG_GND |
                         ADC_INPUTCTRL_MUXPOS(channel);
    adc_sync();
}
static void tc3_irq(void)
{
    TC3->COUNT16.INTFLAG.reg = TC_INTFLAG_MC0;
    if (!active)
    {
        return;
    }
    gpio_toggle(PIN_TOGGLE_PORT, PIN_TOGGLE_BIT);
#if DIAGNOSTIC_MODE == 6
    waveform_step();
#endif
    uint32_t seq = ++sequence;
    if (phase != 0U)
    {
        ++dropped;
        return;
    }
    pair.sequence = seq;
    pair.generation = generation;
    pair.rtc_tick = rtc_ticks();
    gpio_output(PIN_BUSY_PORT, PIN_BUSY_BIT, true);
    phase = 1U;
    adc_channel(PIN_PULSE_AIN);
    adc_trigger();
}
static void adc_irq(void)
{
    uint8_t f = ADC->INTFLAG.reg;
    if ((f & ADC_INTFLAG_RESRDY) == 0U)
    {
        return;
    }
    uint16_t code = ADC->RESULT.reg;
    ADC->INTFLAG.reg = ADC_INTFLAG_RESRDY;
    if (!active || phase == 0U)
    {
        return;
    }
    if (phase == 1U)
    {
        phase = 2U;
        adc_trigger();
    }
    else if (phase == 2U)
    {
        pair.ac = code;
        phase = 3U;
        adc_channel(PIN_DC_AIN);
        adc_trigger();
    }
    else if (phase == 3U)
    {
        phase = 4U;
        adc_trigger();
    }
    else
    {
        pair.dc = code;
        phase = 0U;
        gpio_output(PIN_BUSY_PORT, PIN_BUSY_BIT, false);
        BaseType_t wake = pdFALSE;
        if (xQueueSendFromISR(samples, &pair, &wake) != pdPASS)
        {
            ++dropped;
        }
        portYIELD_FROM_ISR(wake);
    }
}
void acquisition_init(QueueHandle_t q)
{
    samples = q;
    PM->APBCMASK.reg |= PM_APBCMASK_ADC | PM_APBCMASK_TC3;
    clocks_enable(GCLK_CLKCTRL_ID_ADC_Val, 0U);
    clocks_enable(GCLK_CLKCTRL_ID_TCC2_TC3_Val, 0U);
    gpio_mux(PIN_PULSE_PORT, PIN_PULSE_BIT, 1U);
    gpio_mux(PIN_DC_PORT, PIN_DC_BIT, 1U);
    ADC->CTRLA.reg = 0U;
    adc_sync();
    ADC->CTRLA.reg = ADC_CTRLA_SWRST;
    while (ADC->STATUS.bit.SYNCBUSY || ADC->CTRLA.bit.SWRST)
    {
    }
    uint32_t bias =
        (*(uint32_t const *)ADC_FUSES_BIASCAL_ADDR & ADC_FUSES_BIASCAL_Msk) >>
        ADC_FUSES_BIASCAL_Pos;
    uint32_t lin = (*(uint32_t const *)ADC_FUSES_LINEARITY_0_ADDR &
                    ADC_FUSES_LINEARITY_0_Msk) >>
                   ADC_FUSES_LINEARITY_0_Pos;
    lin |= ((*(uint32_t const *)ADC_FUSES_LINEARITY_1_ADDR &
             ADC_FUSES_LINEARITY_1_Msk) >>
            ADC_FUSES_LINEARITY_1_Pos)
           << 5U;
    ADC->CALIB.reg = ADC_CALIB_BIAS_CAL(bias) | ADC_CALIB_LINEARITY_CAL(lin);
    ADC->REFCTRL.reg = ADC_REFCTRL_REFSEL_INTVCC1;
    ADC->AVGCTRL.reg = 0U;
    ADC->SAMPCTRL.reg = ADC_SAMPCTRL_SAMPLEN(ADC_SAMPLE_LENGTH);
    ADC->CTRLB.reg = ADC_CTRLB_PRESCALER_DIV32 | ADC_CTRLB_RESSEL_12BIT;
    adc_sync();
    adc_channel(PIN_PULSE_AIN);
    TC3->COUNT16.CTRLA.reg = TC_CTRLA_SWRST;
    while (TC3->COUNT16.STATUS.bit.SYNCBUSY || TC3->COUNT16.CTRLA.bit.SWRST)
    {
    }
    TC3->COUNT16.CTRLA.reg = TC_CTRLA_MODE_COUNT16 | TC_CTRLA_WAVEGEN_MFRQ |
                             TC_CTRLA_PRESCALER_DIV64;
    tc_sync();
    TC3->COUNT16.CC[0].reg = (uint16_t)(CPU_HZ / 64U / SAMPLE_HZ - 1U);
    tc_sync();
    NVIC_DisableIRQ(TC3_IRQn);
    NVIC_DisableIRQ(ADC_IRQn);
    interrupt_redirect(TC3_IRQn, tc3_irq);
    interrupt_redirect(ADC_IRQn, adc_irq);
    NVIC_SetPriority(TC3_IRQn, 2U);
    NVIC_SetPriority(ADC_IRQn, 2U);
    active = false;
    phase = 0U;
    dropped = 0U;
}
void acquisition_start(uint32_t gen)
{
    acquisition_stop();
    xQueueReset(samples);
    generation = gen;
    sequence = 0U;
    phase = 0U;
    dropped = 0U;
#if DIAGNOSTIC_MODE == 6
    test_phase = 0U;
    test_alt = false;
    test_remainder = 0U;
    test_period = (uint16_t)((60U * SAMPLE_HZ) / test_bpm);
#endif
    ADC->CTRLA.reg |= ADC_CTRLA_ENABLE;
    adc_sync();
    ADC->INTFLAG.reg = ADC_INTFLAG_RESRDY | ADC_INTFLAG_OVERRUN;
    ADC->INTENSET.reg = ADC_INTENSET_RESRDY;
    TC3->COUNT16.COUNT.reg = 0U;
    tc_sync();
    TC3->COUNT16.INTFLAG.reg = TC_INTFLAG_MC0;
    TC3->COUNT16.INTENSET.reg = TC_INTENSET_MC0;
    NVIC_ClearPendingIRQ(TC3_IRQn);
    NVIC_ClearPendingIRQ(ADC_IRQn);
    active = true;
    NVIC_EnableIRQ(ADC_IRQn);
    NVIC_EnableIRQ(TC3_IRQn);
    TC3->COUNT16.CTRLA.reg |= TC_CTRLA_ENABLE;
    tc_sync();
}
void acquisition_stop(void)
{
    NVIC_DisableIRQ(TC3_IRQn);
    NVIC_DisableIRQ(ADC_IRQn);
    active = false;
    TC3->COUNT16.CTRLA.reg &= (uint16_t)~TC_CTRLA_ENABLE;
    tc_sync();
    ADC->CTRLA.reg &= (uint8_t)~ADC_CTRLA_ENABLE;
    adc_sync();
    ADC->INTENCLR.reg = ADC_INTENCLR_RESRDY;
    TC3->COUNT16.INTENCLR.reg = TC_INTENCLR_MC0;
    phase = 0U;
    gpio_output(PIN_BUSY_PORT, PIN_BUSY_BIT, false);
}
uint32_t acquisition_drops(void)
{
    return dropped;
}
