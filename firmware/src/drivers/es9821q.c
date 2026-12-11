#include "es9821q.h"

bool es9821q_init(bool (*write)(uint8_t reg, uint8_t value), void (*wait_ms)(uint32_t ms))
{
#define W(reg, value) do { if (!write((reg), (value))) return false; } while (0)
    /* 24.576 MHz / 512 = 48 kHz, I2S master, 24-bit data in 32-bit slots. */
    W(192, 0x01); /* Recommended digital/analog ADC clock phase. */
    W(0, 0x64);
    W(1, 3);
    W(3, 3);
    W(4, 7);
    W(5, 4);
    W(6, 1);
    W(7, 0);
    W(8, 1);
    W(54, 0xff); /* Load unity gain through the coefficient ramp. */
    W(50, 0xff);
    W(51, 0x7f);
    W(52, 0xff);
    W(53, 0x7f);
    W(43, 0x2b);
    W(0, 0x66); /* Enable ADC clock with automatic sample-rate detection. */
    wait_ms(20);
    return true;
#undef W
}
