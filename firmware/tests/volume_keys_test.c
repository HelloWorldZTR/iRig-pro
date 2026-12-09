#include "volume_keys.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    volume_keys k;
    volume_keys_reset(&k);
    assert(volume_keys_update(&k, 0, 20) == 0);
    assert(volume_keys_update(&k, 1, 30) == 0);
    assert(volume_keys_update(&k, 1, 49) == 0);
    assert(volume_keys_update(&k, 1, 50) == 1);
    assert(volume_keys_update(&k, 1, 1000) == 1); /* Hold, host owns repeat. */
    assert(volume_keys_update(&k, 0, 1001) == 1);
    assert(volume_keys_update(&k, 0, 1021) == 0);
    /* Contact bounce must not create a second press. */
    assert(volume_keys_update(&k, 2, 1030) == 0);
    assert(volume_keys_update(&k, 0, 1035) == 0);
    assert(volume_keys_update(&k, 2, 1040) == 0);
    assert(volume_keys_update(&k, 2, 1059) == 0);
    assert(volume_keys_update(&k, 2, 1060) == 2);
    /* Both keys neutralize output and lock out until both released. */
    volume_keys_update(&k, 3, 1100);
    assert(volume_keys_update(&k, 3, 1120) == 0);
    volume_keys_update(&k, 1, 1121);
    assert(volume_keys_update(&k, 1, 1141) == 0);
    volume_keys_update(&k, 0, 1142);
    assert(volume_keys_update(&k, 0, 1162) == 0);
    volume_keys_update(&k, 1, 1163);
    assert(volume_keys_update(&k, 1, 1183) == 1);
    /* Held during reset/resume cannot unexpectedly change system volume. */
    volume_keys_reset(&k);
    volume_keys_update(&k, 2, 1);
    assert(volume_keys_update(&k, 2, 21) == 0);
    assert(volume_keys_update(&k, 2, 5000) == 0);
    volume_keys_update(&k, 0, 5001);
    volume_keys_update(&k, 0, 5021);
    volume_keys_update(&k, 2, 5022);
    assert(volume_keys_update(&k, 2, 5042) == 2);
    /* Millisecond wrap does not bypass or permanently stall debounce. */
    volume_keys_reset(&k);
    volume_keys_update(&k, 0, 0xffffffe0u);
    volume_keys_update(&k, 1, 0xfffffff5u);
    assert(volume_keys_update(&k, 1, 8) == 0);
    assert(volume_keys_update(&k, 1, 9) == 1);
    puts("Pass: press/release, hold, bounce, both keys, reset and time wrap");
}
