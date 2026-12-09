#include "nau88l25.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static unsigned calls, fail_at;
static bool rejected;
static bool fake_write(uint16_t reg, uint16_t value)
{
    /* Fixed TRS: releasing headphone pulldowns must not also open the
     * unused JKR2/JKSLV grounding switches (reset value bits 3:2 = 11). */
    if (reg == 0x0c) assert((value & 0x000c) == 0x000c);
    /* Experiments must not silently raise charge-pump current limits. */
    if (reg == 0x80) assert((value & 0x0003) == 0);
    /* Once a bus operation fails, initialization must not keep powering up. */
    assert(!rejected);
    rejected = calls++ == fail_at;
    return !rejected;
}
static void fake_wait(uint32_t ms)
{
    assert(!rejected);
    assert(ms > 0 && ms <= 1000);
}
int main(void)
{
    /* Quiet low-voltage mode is valid; reset defaults and loss of converter
     * clocks must not be mistaken for a still-ready codec. */
    assert(nau88l25_check_state(0x0012, 2, 0x18) == NAU88L25_OK);
    assert(nau88l25_check_state(0x0012, 2, 0x3c) == NAU88L25_OK);
    assert(nau88l25_check_state(0x0050, 1, 0x13) == NAU88L25_CLOCK_FAULT);
    assert(nau88l25_check_state(0x0012, 1, 0x18) == NAU88L25_RATE_FAULT);
    assert(nau88l25_check_state(0x0012, 2, 0x13) == NAU88L25_PUMP_OFF);
    assert(nau88l25_check_state(0x0012, 2, 0x58) == NAU88L25_PUMP_SHUTDOWN);
    fail_at = UINT_MAX;
    assert(nau88l25_init(fake_write, fake_wait));
    unsigned total = calls;
    assert(total > 0);
    for (unsigned i = 0; i < total; i++) {
        calls = 0;
        rejected = false;
        fail_at = i;
        assert(!nau88l25_init(fake_write, fake_wait));
        assert(calls == i + 1);
    }
    printf("Pass: successful startup and NACK at each of %u writes\n", total);
}
