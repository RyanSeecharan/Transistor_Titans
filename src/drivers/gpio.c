#include <sam.h>
#include "hal.h"
#include "board_config.h"

static void output_init(uint8_t port, uint8_t pin)
{
    PORT->Group[port].PINCFG[pin].reg = 0U;
    PORT->Group[port].OUTCLR.reg = 1UL << pin;
    PORT->Group[port].DIRSET.reg = 1UL << pin;
}
static void pullup(uint8_t port, uint8_t pin)
{
    PORT->Group[port].DIRCLR.reg = 1UL << pin;
    PORT->Group[port].OUTSET.reg = 1UL << pin;
    PORT->Group[port].PINCFG[pin].reg = PORT_PINCFG_INEN | PORT_PINCFG_PULLEN;
}
void gpio_output(uint8_t port, uint8_t pin, bool high)
{
    if (high)
    {
        PORT->Group[port].OUTSET.reg = 1UL << pin;
    }
    else
    {
        PORT->Group[port].OUTCLR.reg = 1UL << pin;
    }
}
void gpio_toggle(uint8_t port, uint8_t pin)
{
    PORT->Group[port].OUTTGL.reg = 1UL << pin;
}
bool gpio_input(uint8_t port, uint8_t pin)
{
    return (PORT->Group[port].IN.reg & (1UL << pin)) != 0U;
}
void gpio_mux(uint8_t port, uint8_t pin, uint8_t mux)
{
    uint8_t old = PORT->Group[port].PMUX[pin / 2U].reg;
    if ((pin & 1U) != 0U)
    {
        old = (uint8_t)((old & 0x0FU) | (mux << 4));
    }
    else
    {
        old = (uint8_t)((old & 0xF0U) | mux);
    }
    PORT->Group[port].PMUX[pin / 2U].reg = old;
    PORT->Group[port].PINCFG[pin].reg = PORT_PINCFG_PMUXEN;
}
void gpio_init(void)
{
    output_init(PIN_IR_PORT, PIN_IR_BIT);
    output_init(PIN_SENSOR_PORT, PIN_SENSOR_BIT);
    output_init(PIN_LED_RED_PORT, PIN_LED_RED_BIT);
    output_init(PIN_LED_YELLOW_PORT, PIN_LED_YELLOW_BIT);
    output_init(PIN_LED_GREEN_PORT, PIN_LED_GREEN_BIT);
    output_init(PIN_BUZZER_PORT, PIN_BUZZER_BIT);
    output_init(PIN_TOGGLE_PORT, PIN_TOGGLE_BIT);
    output_init(PIN_BUSY_PORT, PIN_BUSY_BIT);
    pullup(PIN_START_PORT, PIN_START_BIT);
    pullup(PIN_SILENCE_PORT, PIN_SILENCE_BIT);
    pullup(0U, PIN_DIP0_BIT);
    pullup(0U, PIN_DIP1_BIT);
    pullup(0U, PIN_DIP2_BIT);
    pullup(0U, PIN_DIP3_BIT);
    /* No accidental power from A0. A1/A3 are muxed only by the ADC driver. */
}
void gpio_sensor(bool enabled)
{
    if (enabled)
    {
        gpio_output(PIN_SENSOR_PORT, PIN_SENSOR_BIT, true);
        gpio_output(PIN_IR_PORT, PIN_IR_BIT, true);
    }
    else
    {
        gpio_output(PIN_IR_PORT, PIN_IR_BIT, false);
        gpio_output(PIN_SENSOR_PORT, PIN_SENSOR_BIT, false);
    }
}
void gpio_leds(bool red, bool yellow, bool green)
{
    gpio_output(PIN_LED_RED_PORT, PIN_LED_RED_BIT, red);
    gpio_output(PIN_LED_YELLOW_PORT, PIN_LED_YELLOW_BIT, yellow);
    gpio_output(PIN_LED_GREEN_PORT, PIN_LED_GREEN_BIT, green);
}
uint8_t gpio_identity(void)
{
    uint8_t id = 0U;
    if (!gpio_input(0U, PIN_DIP0_BIT))
    {
        id |= 1U;
    }
    if (!gpio_input(0U, PIN_DIP1_BIT))
    {
        id |= 2U;
    }
    if (!gpio_input(0U, PIN_DIP2_BIT))
    {
        id |= 4U;
    }
    if (!gpio_input(0U, PIN_DIP3_BIT))
    {
        id |= 8U;
    }
    return id;
}
