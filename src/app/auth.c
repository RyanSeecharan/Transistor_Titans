#include "auth.h"
#include "app_config.h"
#include <string.h>
#if defined(APP_TEST_DEMO_CREDENTIALS)
#include "demo_credentials.h"
#elif defined(__has_include)
#if __has_include("private_credentials.h")
#include "private_credentials.h"
#else
#include "demo_credentials.h"
#endif
#else
#include "demo_credentials.h"
#endif

/* SHA-256 for a single padded block. Salt=16 bytes, password <=39 bytes.
 * FIPS 180-4 algorithm; this is a local access gate, not encrypted transport.
 */
static uint32_t const k[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
    0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
    0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
    0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
    0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
    0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
    0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
    0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
    0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
    0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};
static uint32_t rotr(uint32_t v, unsigned n)
{
    return (v >> n) | (v << (32U - n));
}
bool auth_verify(char const * pass)
{
    if (pass == NULL)
    {
        return false;
    }
    size_t len = strlen(pass);
    if (len == 0U || len > PASSWORD_MAX)
    {
        return false;
    }
    uint8_t block[64] = {0};
    memcpy(block, auth_salt, 16U);
    memcpy(block + 16U, pass, len);
    size_t total = 16U + len;
    block[total] = 0x80U;
    unsigned bits = (unsigned)total * 8U;
    block[62] = (uint8_t)(bits >> 8);
    block[63] = (uint8_t)bits;
    uint32_t w[64];
    for (unsigned i = 0; i < 16U; ++i)
    {
        unsigned j = i * 4U;
        w[i] = ((uint32_t)block[j] << 24) | ((uint32_t)block[j + 1U] << 16) |
               ((uint32_t)block[j + 2U] << 8) | block[j + 3U];
    }
    for (unsigned i = 16U; i < 64U; ++i)
    {
        uint32_t x = w[i - 15U], y = w[i - 2U];
        w[i] = w[i - 16U] + (rotr(x, 7) ^ rotr(x, 18) ^ (x >> 3)) + w[i - 7U] +
               (rotr(y, 17) ^ rotr(y, 19) ^ (y >> 10));
    }
    uint32_t init[8] = {0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
                        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U};
    uint32_t a = init[0], b = init[1], c = init[2], d = init[3], e = init[4],
             f = init[5], g = init[6], h = init[7];
    for (unsigned i = 0; i < 64U; ++i)
    {
        uint32_t t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) +
                      ((e & f) ^ (~e & g)) + k[i] + w[i];
        uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) +
                      ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    uint32_t result[8] = {a, b, c, d, e, f, g, h};
    uint8_t difference = 0U;
    for (unsigned i = 0; i < 8U; ++i)
    {
        uint32_t v = result[i] + init[i];
        for (unsigned j = 0; j < 4U; ++j)
        {
            difference |=
                (uint8_t)((v >> (24U - 8U * j)) ^ auth_hash[i * 4U + j]);
        }
    }
    return difference == 0U;
}
void auth_reset(auth_t * a)
{
    memset(a, 0, sizeof(*a));
}
bool auth_locked(auth_t const * a, uint32_t now)
{
    return a->failures >= LOGIN_MAX_FAILURES &&
           (int32_t)(now - a->lock_until) < 0;
}
bool auth_login(auth_t * a, char const * pass, uint32_t now)
{
    if (auth_locked(a, now))
    {
        return false;
    }
    if (a->failures >= LOGIN_MAX_FAILURES)
    {
        a->failures = 0U;
    }
    a->last_input = now;
    if (auth_verify(pass))
    {
        a->authorized = true;
        a->failures = 0U;
        return true;
    }
    a->authorized = false;
    if (++a->failures >= LOGIN_MAX_FAILURES)
    {
        a->lock_until = now + LOGIN_LOCK_MS;
    }
    return false;
}
void auth_logout(auth_t * a)
{
    a->authorized = false;
}
void auth_check_timeout(auth_t * a, uint32_t now, bool active)
{
    if (a->authorized && !active && now - a->last_input >= LOGIN_TIMEOUT_MS)
    {
        auth_logout(a);
    }
}
