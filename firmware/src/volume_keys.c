#include "volume_keys.h"

void volume_keys_reset(volume_keys *keys)
{
    *keys = (volume_keys){0};
}
uint8_t volume_keys_update(volume_keys *keys, uint8_t raw, uint32_t now_ms)
{
    raw &= 3;
    if (raw != keys->raw) {
        keys->raw = raw;
        keys->changed = now_ms;
    }
    if ((uint32_t)(now_ms - keys->changed) < 20) return keys->report;
    keys->stable = raw;
    if (!raw) keys->armed = true;
    if (raw == 3) keys->armed = false;
    /* Require a released state after enumeration/resume or both keys held.
     * A held key is one HID press; repeat is owned by the host OS. */
    keys->report = keys->armed && raw != 3 ? raw : 0;
    return keys->report;
}
