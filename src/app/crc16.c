#include "crc16.h"
/* CRC-16/CCITT-FALSE: poly=0x1021, init=0xffff, no reflection, xorout=0. */
uint16_t crc16(void const * data, size_t len)
{
    uint8_t const * p = data;
    uint16_t crc = 0xFFFFU;
    while (len-- != 0U)
    {
        crc ^= (uint16_t)*p++ << 8;
        for (uint8_t i = 0U; i < 8U; ++i)
        {
            crc = (uint16_t)((crc & 0x8000U) != 0U
                                 ? ((uint32_t)crc << 1) ^ 0x1021U
                                 : (uint32_t)crc << 1);
        }
    }
    return crc;
}
