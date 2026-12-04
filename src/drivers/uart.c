#include <sam.h>
#include <FreeRTOS.h>
#include <task.h>
#include "hal.h"
#include "app_config.h"
#include "board_config.h"

static uint8_t rx[UART_RX_CAPACITY], tx[UART_TX_CAPACITY];
static volatile uint16_t rx_head, rx_tail, tx_head, tx_tail;
static volatile uint32_t faults;

static void uart_irq(void)
{
    uint8_t flags = SERCOM5->USART.INTFLAG.reg;
    if ((flags & SERCOM_USART_INTFLAG_ERROR) != 0U)
    {
        SERCOM5->USART.STATUS.reg = SERCOM_USART_STATUS_BUFOVF |
                                    SERCOM_USART_STATUS_FERR |
                                    SERCOM_USART_STATUS_PERR;
        SERCOM5->USART.INTFLAG.reg = SERCOM_USART_INTFLAG_ERROR;
        ++faults;
    }
    if ((flags & SERCOM_USART_INTFLAG_RXC) != 0U)
    {
        uint8_t c = (uint8_t)SERCOM5->USART.DATA.reg;
        uint16_t next = (uint16_t)((rx_head + 1U) % UART_RX_CAPACITY);
        if (next == rx_tail)
        {
            ++faults;
        }
        else
        {
            rx[rx_head] = c;
            __DMB();
            rx_head = next;
        }
    }
    if ((flags & SERCOM_USART_INTFLAG_DRE) != 0U)
    {
        if (tx_tail != tx_head)
        {
            SERCOM5->USART.DATA.reg = tx[tx_tail];
            tx_tail = (uint16_t)((tx_tail + 1U) % UART_TX_CAPACITY);
        }
        else
        {
            SERCOM5->USART.INTENCLR.reg = SERCOM_USART_INTENCLR_DRE;
        }
    }
}
void uart_init(void)
{
    PM->APBCMASK.reg |= PM_APBCMASK_SERCOM5;
    clocks_enable(GCLK_CLKCTRL_ID_SERCOM5_CORE_Val, 0U);
    gpio_mux(PIN_UART_TX_PORT, PIN_UART_TX_BIT, 3U);
    gpio_mux(PIN_UART_RX_PORT, PIN_UART_RX_BIT, 3U);
    /* Input buffer for RX. */
    PORT->Group[PIN_UART_RX_PORT].PINCFG[PIN_UART_RX_BIT].reg |=
        PORT_PINCFG_INEN;
    SERCOM5->USART.CTRLA.reg = SERCOM_USART_CTRLA_SWRST;
    while (SERCOM5->USART.SYNCBUSY.bit.SWRST || SERCOM5->USART.CTRLA.bit.SWRST)
    {
    }
    SERCOM5->USART.CTRLA.reg =
        SERCOM_USART_CTRLA_MODE_USART_INT_CLK | SERCOM_USART_CTRLA_DORD |
        SERCOM_USART_CTRLA_RXPO(3U) | SERCOM_USART_CTRLA_TXPO(1U);
    SERCOM5->USART.BAUD.reg =
        (uint16_t)(65536ULL -
                   (65536ULL * 16ULL * UART_BAUD + CPU_HZ / 2ULL) / CPU_HZ);
    SERCOM5->USART.CTRLB.reg = SERCOM_USART_CTRLB_RXEN |
                               SERCOM_USART_CTRLB_TXEN |
                               SERCOM_USART_CTRLB_CHSIZE(0U);
    while (SERCOM5->USART.SYNCBUSY.bit.CTRLB)
    {
    }
    SERCOM5->USART.CTRLA.reg |= SERCOM_USART_CTRLA_ENABLE;
    while (SERCOM5->USART.SYNCBUSY.bit.ENABLE)
    {
    }
    rx_head = rx_tail = tx_head = tx_tail = 0U;
    faults = 0U;
    NVIC_DisableIRQ(SERCOM5_IRQn);
    interrupt_redirect(SERCOM5_IRQn, uart_irq);
    NVIC_ClearPendingIRQ(SERCOM5_IRQn);
    NVIC_SetPriority(SERCOM5_IRQn, 1U);
    SERCOM5->USART.INTENSET.reg =
        SERCOM_USART_INTENSET_RXC | SERCOM_USART_INTENSET_ERROR;
    NVIC_EnableIRQ(SERCOM5_IRQn);
}
bool uart_read(uint8_t * c)
{
    if (rx_head == rx_tail)
    {
        return false;
    }
    *c = rx[rx_tail];
    __DMB();
    rx_tail = (uint16_t)((rx_tail + 1U) % UART_RX_CAPACITY);
    return true;
}
bool uart_write(char const * text, size_t length)
{
    TickType_t started = xTaskGetTickCount();
    for (size_t i = 0U; i < length; ++i)
    {
        uint16_t next = (uint16_t)((tx_head + 1U) % UART_TX_CAPACITY);
        while (next == tx_tail)
        {
            if ((xTaskGetTickCount() - started) > pdMS_TO_TICKS(1000U))
            {
                return false;
            }
            vTaskDelay(1U);
        }
        tx[tx_head] = (uint8_t)text[i];
        __DMB();
        tx_head = next;
        SERCOM5->USART.INTENSET.reg = SERCOM_USART_INTENSET_DRE;
    }
    return true;
}
uint32_t uart_overruns(void)
{
    return faults;
}
