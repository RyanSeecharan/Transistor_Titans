#ifndef AUTH_H
#define AUTH_H
#include "app_types.h"
typedef struct
{
    bool authorized;
    uint8_t failures;
    uint32_t lock_until, last_input;
} auth_t;
void auth_reset(auth_t * a);
bool auth_login(auth_t * a, char const * pass, uint32_t now);
void auth_logout(auth_t * a);
bool auth_locked(auth_t const * a, uint32_t now);
void auth_check_timeout(auth_t * a, uint32_t now, bool active);
bool auth_verify(char const * pass);
#endif
