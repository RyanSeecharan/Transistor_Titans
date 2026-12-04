#include "session_policy.h"

bool session_idle_ready(state_t state, bool busy)
{
    return state == STATE_IDLE && !busy;
}
bool session_config_allowed(state_t state, bool busy)
{
    return (state == STATE_IDLE || state == STATE_CONFIG) && !busy;
}
bool session_log_due(uint32_t report, uint16_t interval, uint16_t submitted,
                     uint16_t count, bool failed, bool complete)
{
    return report != 0U && interval != 0U && report % interval == 0U &&
           !failed && !complete && (count == 0U || submitted < count);
}
