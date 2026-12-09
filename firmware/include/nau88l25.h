#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Retain the board's 2.02 digital mute baseline. */
#define NAU88L25_MUTE_BASE 0x0000u
bool nau88l25_init(bool (*write)(uint16_t, uint16_t), void (*wait_ms)(uint32_t));

enum nau88l25_fault {
    NAU88L25_OK = 0,
    NAU88L25_I2C_FAULT = 1,
    NAU88L25_CLOCK_FAULT = 2,
    NAU88L25_RATE_FAULT = 3,
    NAU88L25_PUMP_OFF = 4,
    NAU88L25_PUMP_SHUTDOWN = 5,
};
enum nau88l25_fault nau88l25_check_state(uint16_t clock, uint16_t rate, uint16_t pump);
