#include "records.h"
#include "crc16.h"
#include "app_config.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

static bool leap(unsigned y)
{
    return y % 4U == 0U && (y % 100U != 0U || y % 400U == 0U);
}
static unsigned days_month(unsigned y, unsigned m)
{
    static uint8_t const days[] = {31, 28, 31, 30, 31, 30,
                                   31, 31, 30, 31, 30, 31};
    return (unsigned)days[m - 1U] + (m == 2U && leap(y) ? 1U : 0U);
}
static unsigned digits(char const * p, size_t n)
{
    unsigned x = 0U;
    for (size_t i = 0; i < n; ++i)
    {
        if (p[i] < '0' || p[i] > '9')
        {
            return UINT32_MAX;
        }
        x = x * 10U + (unsigned)(p[i] - '0');
    }
    return x;
}
bool time_parse_utc(char const * s, uint32_t * epoch)
{
    if (s == NULL || strlen(s) != 20U || s[4] != '-' || s[7] != '-' ||
        s[10] != 'T' || s[13] != ':' || s[16] != ':' || s[19] != 'Z')
    {
        return false;
    }
    unsigned y = digits(s, 4), m = digits(s + 5, 2), d = digits(s + 8, 2);
    unsigned hh = digits(s + 11, 2), mm = digits(s + 14, 2),
             ss = digits(s + 17, 2);
    if (y < 2020U || y > 2099U || m < 1U || m > 12U || d < 1U ||
        d > days_month(y, m) || hh > 23U || mm > 59U || ss > 59U)
    {
        return false;
    }
    uint32_t day = 0U;
    for (unsigned i = 1970U; i < y; ++i)
    {
        day += leap(i) ? 366U : 365U;
    }
    for (unsigned i = 1U; i < m; ++i)
    {
        day += days_month(y, i);
    }
    day += d - 1U;
    *epoch = day * 86400U + hh * 3600U + mm * 60U + ss;
    return true;
}
void time_format_utc(uint32_t epoch, char out[21])
{
    if (epoch == 0U)
    {
        memcpy(out, "UNSET", 6U);
        return;
    }
    uint32_t day = epoch / 86400U, rem = epoch % 86400U;
    unsigned y = 1970U, m = 1U;
    while (day >= (leap(y) ? 366U : 365U))
    {
        day -= leap(y) ? 366U : 365U;
        ++y;
    }
    while (day >= days_month(y, m))
    {
        day -= days_month(y, m);
        ++m;
    }
    /* Bounded by uint32 epoch. Format with explicit unsigned fields. */
    unsigned v[6] = {y,
                     m,
                     (unsigned)day + 1U,
                     (unsigned)(rem / 3600U),
                     (unsigned)((rem / 60U) % 60U),
                     (unsigned)(rem % 60U)};
    out[0] = (char)('0' + v[0] / 1000U % 10U);
    out[1] = (char)('0' + v[0] / 100U % 10U);
    out[2] = (char)('0' + v[0] / 10U % 10U);
    out[3] = (char)('0' + v[0] % 10U);
    out[4] = '-';
    out[7] = '-';
    out[10] = 'T';
    out[13] = ':';
    out[16] = ':';
    out[19] = 'Z';
    out[20] = '\0';
    unsigned pos[] = {5U, 8U, 11U, 14U, 17U};
    for (unsigned i = 0; i < 5U; ++i)
    {
        out[pos[i]] = (char)('0' + v[i + 1U] / 10U % 10U);
        out[pos[i] + 1U] = (char)('0' + v[i + 1U] % 10U);
    }
}
void value_format(int16_t value, char out[12])
{
    if (value < 0)
    {
        memcpy(out, "NA", 3U);
    }
    else
    {
        (void)snprintf(out, 12U, "%u.%u", (unsigned)value / 10U,
                       (unsigned)value % 10U);
    }
}
static bool canonical(record_t const * r, char * out, size_t n)
{
    char utc[21], bpm[12], pnn[12];
    time_format_utc(r->utc_epoch, utc);
    value_format(r->bpm_x10, bpm);
    value_format(r->pnn_x10, pnn);
    int k =
        snprintf(out, n, "%u,%u,%lu,%s,%lu,%s,%s,%u,%u", (unsigned)r->device,
                 (unsigned)r->session, (unsigned long)r->sequence, utc,
                 (unsigned long)r->elapsed_ms, bpm, pnn, (unsigned)r->flags,
                 (unsigned)r->alarm);
    return k > 0 && (size_t)k < n;
}
bool records_csv(record_t const * r, char * out, size_t n)
{
    if (!canonical(r, out, n))
    {
        return false;
    }
    size_t len = strlen(out);
    uint16_t crc = crc16(out, len);
    int k = snprintf(out + len, n - len, ",%04X", (unsigned)crc);
    return k == 5 && (size_t)k < n - len;
}
bool records_json(record_t const * r, char * out, size_t n)
{
    char body[LINE_MAX], utc[21], bpm[12], pnn[12];
    if (!canonical(r, body, sizeof(body)))
    {
        return false;
    }
    uint16_t crc = crc16(body, strlen(body));
    time_format_utc(r->utc_epoch, utc);
    value_format(r->bpm_x10, bpm);
    value_format(r->pnn_x10, pnn);
    int k =
        snprintf(out, n,
                 "{\"device\":%u,\"session\":%u,\"sequence\":%lu,\"utc\":\"%"
                 "s\",\"elapsed_ms\":%lu,\"bpm\":%s,\"pnn50\":%s,\"flags\":%u,"
                 "\"alarm\":%u,\"crc\":\"%04X\"}",
                 (unsigned)r->device, (unsigned)r->session,
                 (unsigned long)r->sequence, utc, (unsigned long)r->elapsed_ms,
                 r->bpm_x10 < 0 ? "null" : bpm, r->pnn_x10 < 0 ? "null" : pnn,
                 (unsigned)r->flags, (unsigned)r->alarm, (unsigned)crc);
    return k > 0 && (size_t)k < n;
}
static bool hex_crc(char const * s, uint16_t * value)
{
    if (strlen(s) != 4U)
    {
        return false;
    }
    uint16_t n = 0U;
    for (size_t j = 0; j < 4U; ++j)
    {
        unsigned char c = (unsigned char)s[j];
        if (!isxdigit(c))
        {
            return false;
        }
        n = (uint16_t)((n << 4) | (c <= '9' ? c - '0' : toupper(c) - 'A' + 10));
    }
    *value = n;
    return true;
}
static bool extract(char const ** p, char const * prefix, char until,
                    char * out, size_t n)
{
    size_t len = strlen(prefix);
    if (strncmp(*p, prefix, len) != 0)
    {
        return false;
    }
    *p += len;
    char const * end = strchr(*p, until);
    if (end == NULL || (size_t)(end - *p) >= n)
    {
        return false;
    }
    memcpy(out, *p, (size_t)(end - *p));
    out[end - *p] = '\0';
    *p = end + 1;
    return true;
}
bool records_verify(char const * line, bool json)
{
    uint16_t expected;
    if (!json)
    {
        char const * p = strrchr(line, ',');
        return p != NULL && hex_crc(p + 1, &expected) &&
               crc16(line, (size_t)(p - line)) == expected;
    }
    /* Verify the exact canonical layout emitted by records_json, not a general
     * JSON parser. */
    char body[LINE_MAX], field[32], checksum[8];
    char const * p = line;
    char const * keys[] = {"{\"device\":", "\"session\":",     "\"sequence\":",
                           "\"utc\":\"",   ",\"elapsed_ms\":", "\"bpm\":",
                           "\"pnn50\":",   "\"flags\":",       "\"alarm\":"};
    size_t used = 0U;
    for (unsigned i = 0; i < 9U; ++i)
    {
        if (!extract(&p, keys[i], i == 3U ? '"' : ',', field, sizeof(field)))
        {
            return false;
        }
        char const * v =
            (i == 5U || i == 6U) && strcmp(field, "null") == 0 ? "NA" : field;
        int k =
            snprintf(body + used, sizeof(body) - used, "%s%s", i ? "," : "", v);
        if (k < 0 || (size_t)k >= sizeof(body) - used)
        {
            return false;
        }
        used += (size_t)k;
    }
    if (!extract(&p, "\"crc\":\"", '"', checksum, sizeof(checksum)) ||
        strcmp(p, "}") != 0 || !hex_crc(checksum, &expected))
    {
        return false;
    }
    return crc16(body, used) == expected;
}
