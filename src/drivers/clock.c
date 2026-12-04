#include <sam.h>
#include "hal.h"
#include "app_config.h"

void clocks_enable(uint16_t id, uint16_t gen)
{
    GCLK->CLKCTRL.reg = (uint16_t)(GCLK_CLKCTRL_CLKEN | GCLK_CLKCTRL_GEN(gen) |
                                   GCLK_CLKCTRL_ID(id));
    while (GCLK->STATUS.bit.SYNCBUSY)
    {
    }
}
/* Keep the installed Arduino/FreeRTOS exception handlers intact.
 * Redirect only the peripheral slots used by our C drivers.
 * SAMD21 has 16 core entries and <=32 external slots; VTOR needs alignment.
 */
static uint32_t vectors[48] __attribute__((aligned(256)));
static bool relocated;
void interrupt_redirect(int irq, void (*handler)(void))
{
    if (irq < 0 || irq >= 32)
    {
        return;
    }
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (!relocated)
    {
        uint32_t const * old = (uint32_t const *)(uintptr_t)SCB->VTOR;
        for (unsigned i = 0; i < 48U; ++i)
        {
            vectors[i] = old[i];
        }
        SCB->VTOR = (uint32_t)(uintptr_t)vectors;
        __DSB();
        __ISB();
        relocated = true;
    }
    vectors[16U + (unsigned)irq] = (uint32_t)(uintptr_t)handler;
    __DSB();
    __ISB();
    if (primask == 0U)
    {
        __enable_irq();
    }
}
void rtc_init(void)
{
    PM->APBAMASK.reg |= PM_APBAMASK_RTC;
    /* Arduino MKR Zero startup establishes GCLK1 from the external XOSC32K. */
    clocks_enable(GCLK_CLKCTRL_ID_RTC_Val, 1U);
    RTC->MODE0.CTRL.reg = 0U;
    while (RTC->MODE0.STATUS.bit.SYNCBUSY)
    {
    }
    RTC->MODE0.CTRL.reg = RTC_MODE0_CTRL_SWRST;
    while (RTC->MODE0.STATUS.bit.SYNCBUSY || RTC->MODE0.CTRL.bit.SWRST)
    {
    }
    RTC->MODE0.CTRL.reg =
        RTC_MODE0_CTRL_MODE_COUNT32 | RTC_MODE0_CTRL_PRESCALER_DIV32;
    while (RTC->MODE0.STATUS.bit.SYNCBUSY)
    {
    }
    RTC->MODE0.COUNT.reg = 0U;
    while (RTC->MODE0.STATUS.bit.SYNCBUSY)
    {
    }
    RTC->MODE0.CTRL.reg |= RTC_MODE0_CTRL_ENABLE;
    while (RTC->MODE0.STATUS.bit.SYNCBUSY)
    {
    }
    /* Continuous synchronization of COUNT (address 0x10). */
    RTC->MODE0.READREQ.reg =
        RTC_READREQ_RCONT | RTC_READREQ_RREQ | RTC_READREQ_ADDR(0x10U);
    while (RTC->MODE0.STATUS.bit.SYNCBUSY)
    {
    }
}
uint32_t rtc_ticks(void)
{
    return RTC->MODE0.COUNT.reg;
}
uint32_t ticks_to_ms(uint32_t ticks)
{
    return (uint32_t)(((uint64_t)ticks * 1000U) / RTC_HZ);
}
uint32_t rtc_ms(void)
{
    return ticks_to_ms(rtc_ticks());
}
