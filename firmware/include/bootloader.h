#pragma once
#include <stdbool.h>

extern volatile bool bootloader_requested;
void bootloader_reboot(void) __attribute__((noreturn));
