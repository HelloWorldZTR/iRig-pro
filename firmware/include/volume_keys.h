#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Input/report: bit 0 = +, bit 1 = -. No codec or USB dependencies. */
typedef struct {
    uint32_t changed;
    uint8_t raw, stable, report;
    bool armed;
} volume_keys;
void volume_keys_reset(volume_keys *keys);
uint8_t volume_keys_update(volume_keys *keys, uint8_t raw, uint32_t now_ms);
