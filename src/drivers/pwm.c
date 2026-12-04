#include <sam.h>
#include "hal.h"
#include "app_config.h"
#include "board_config.h"

static uint16_t current_hz;
static bool running;
static void sync_tc4(void)
{
    while (TC4->COUNT16.STATUS.bit.SYNCBUSY)
    {
    }
}
void buzzer_init(void)
{
    PM->APBCMASK.reg |= PM_APBCMASK_TC4;
    clocks_enable(GCLK_CLKCTRL_ID_TC4_TC5_Val, 0U);
    TC4->COUNT16.CTRLA.reg = TC_CTRLA_SWRST;
    while (TC4->COUNT16.STATUS.bit.SYNCBUSY || TC4->COUNT16.CTRLA.bit.SWRST)
    {
    }
    TC4->COUNT16.CTRLA.reg = TC_CTRLA_MODE_COUNT16 | TC_CTRLA_WAVEGEN_MPWM |
                             TC_CTRLA_PRESCALER_DIV16;
    sync_tc4();
    current_hz = 0U;
    running = false;
}
void buzzer_set(bool on, uint16_t frequency)
{
    if (!on)
    {
        if (running)
        {
            TC4->COUNT16.CTRLA.reg &= (uint16_t)~TC_CTRLA_ENABLE;
            sync_tc4();
            PORT->Group[PIN_BUZZER_PORT].PINCFG[PIN_BUZZER_BIT].reg = 0U;
            gpio_output(PIN_BUZZER_PORT, PIN_BUZZER_BIT, false);
            running = false;
        }
        return;
    }
    if (frequency < 500U || frequency > 8000U)
    {
        return;
    }
    if (running && frequency == current_hz)
    {
        return;
    }
    TC4->COUNT16.CTRLA.reg &= (uint16_t)~TC_CTRLA_ENABLE;
    sync_tc4();
    uint16_t counts = (uint16_t)(CPU_HZ / 16U / frequency);
    TC4->COUNT16.CC[0].reg = (uint16_t)(counts - 1U);
    sync_tc4();
    TC4->COUNT16.CC[1].reg = (uint16_t)(counts / 2U);
    sync_tc4();
    TC4->COUNT16.COUNT.reg = 0U;
    sync_tc4();
    gpio_mux(PIN_BUZZER_PORT, PIN_BUZZER_BIT, 4U); /* E: TC4 WO[1] */
    TC4->COUNT16.CTRLA.reg |= TC_CTRLA_ENABLE;
    sync_tc4();
    current_hz = frequency;
    running = true;
}
void dac_init(void)
{
    PM->APBCMASK.reg |= PM_APBCMASK_DAC;
    clocks_enable(GCLK_CLKCTRL_ID_DAC_Val, 0U);
    DAC->CTRLA.reg = 0U;
    while (DAC->STATUS.bit.SYNCBUSY)
    {
    }
    DAC->CTRLB.reg = DAC_CTRLB_REFSEL_AVCC | DAC_CTRLB_EOEN;
    gpio_mux(PIN_DAC_PORT, PIN_DAC_BIT, 1U);
    DAC->CTRLA.reg = DAC_CTRLA_ENABLE;
    while (DAC->STATUS.bit.SYNCBUSY)
    {
    }
}
void dac_output(uint16_t code)
{
    while (DAC->STATUS.bit.SYNCBUSY)
    {
    }
    DAC->DATA.reg = (uint16_t)(code & 1023U);
}

void dac_stop(void)
{
    DAC->CTRLA.reg = 0U;
    while (DAC->STATUS.bit.SYNCBUSY)
    {
    }
    PORT->Group[PIN_DAC_PORT].PINCFG[PIN_DAC_BIT].reg = 0U;
    PORT->Group[PIN_DAC_PORT].DIRCLR.reg = 1UL << PIN_DAC_BIT;
}
