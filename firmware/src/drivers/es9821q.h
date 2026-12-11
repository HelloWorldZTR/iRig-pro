#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Initialize ES9821Q for 48 kHz I2S master mode (24.576 MHz MCLK, 32-bit slots). */
bool es9821q_init(bool (*write)(uint8_t reg, uint8_t value), void (*wait_ms)(uint32_t ms));
