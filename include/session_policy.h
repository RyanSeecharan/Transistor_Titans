#ifndef SESSION_POLICY_H
#define SESSION_POLICY_H
#include "app_types.h"
/* Pure C guards used by the FSM; the session task owns all transitions. */
bool session_idle_ready(state_t state, bool busy);
bool session_config_allowed(state_t state, bool busy);
bool session_log_due(uint32_t report, uint16_t interval, uint16_t submitted,
                     uint16_t count, bool failed, bool complete);
#endif
