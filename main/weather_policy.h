#pragma once
#include <stdbool.h>
/* Fresh installations opt in. Preserve known old persisted selections, but not
 * implicit automatic lookup when there is no stored location preference. */
static inline bool weather_policy_enabled(bool has_enabled, unsigned enabled, bool valid_stored_mode) {
    return valid_stored_mode && (!has_enabled || enabled == 1);
}
static inline bool weather_policy_locate(bool enabled, bool automatic) {
    return enabled && automatic;
}
static inline bool weather_policy_fetch(bool enabled, bool known) {
    return enabled && known;
}
