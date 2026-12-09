/*
 * Copyright (c) 2017 Nuvoton
 * SPDX-License-Identifier: Apache-2.0
 *
 * Adapted from OpenNuvoton/NuMaker-mbed-Audio NAU88L25::power(), commit
 * adf36866b78e94704a1a215fedd8f71420b78821. Original and license are in
 * reference/nuvoton/. Changes: AT32 I2C/delay callbacks, external 24.576 MHz
 * MCLK, 48 kHz / 24-bit I2S slave, fixed TRS jack,
 * checked writes, output mute, normal AB bias, unused analog inputs off,
 * preserved jack grounds and staged startup during initialization.
 * 2.07: hardware validation and audio acceptance are recorded in validation/.
 */
#include "nau88l25.h"

enum nau88l25_fault nau88l25_check_state(uint16_t clock, uint16_t rate, uint16_t pump)
{
    if (clock != 0x0012) return NAU88L25_CLOCK_FAULT;
    if ((rate & 7) != 2) return NAU88L25_RATE_FAULT;
    if (pump & 0x40) return NAU88L25_PUMP_SHUTDOWN;
    if (!(pump & 0x08)) return NAU88L25_PUMP_OFF;
    /* VPOSOK may be low in quiet Class-G low-voltage mode. */
    return NAU88L25_OK;
}

bool nau88l25_init(bool (*write)(uint16_t, uint16_t), void (*wait_ms)(uint32_t))
{
#define W(reg, value) do { if (!write((reg), (value))) return false; } while (0)
    W(0x00, 0x0000);
    wait_ms(10); /* Same reset settling interval as Nuvoton power(). */
    W(0x02, 0x0001); /* Board GPIO1 is used only to latch the I2C address. */
    W(0x66, 0x0060);
    wait_ms(10); /* Datasheet 14.1 requires at least 2 ms before global bias. */
    W(0x76, 0x3140);
    /* Board has an external audio oscillator; omit reference FLL registers. */
    W(0x03, 0x0012); /* 24.576 MHz / 2, DAC / 2: 6.144 MHz. */
    W(0x0c, 0x000f); /* Retain default JKR2/JKSLV grounds; hold L/R down. */
    W(0x12, 0xffff); /* No jack-detection IRQ or microphone switching. */
    W(0x1a, 0x0000);
    W(0x1c, 0x000a); /* Standard I2S, 24-bit. */
    W(0x1d, 0x0000); /* Retain 2.02 digital playback profile, I2S slave. */
    W(0x1e, 0x0000);
    W(0x2b, 0x0012);
    W(0x2c, 0x0002); /* 2.02 OSR 128 and default CIC clipping. */
    W(0x30, 0x00cf);
    W(0x31, NAU88L25_MUTE_BASE | 0x0200);
    W(0x32, 0x3000 | 12u * 65u); /* Muted, initial -12 dB. */
    W(0x33, 0x00cf);
    W(0x34, 0x02cf);
    /* Reference Class-G timer/comparators, with documented board adaptations. */
    W(0x50, 0x2007);
    W(0x66, 0x0060);
    W(0x68, 0xc300);
    W(0x6a, 0x0003); /* Default AB bias, retain both DAC decoupling capacitors. */
    /* Recording comes from ES9821Q: keep unused NAU analog inputs off. */
    W(0x72, 0x0020);
    W(0x73, 0x3328); /* 2 ns clock delay, default 1.6 V DAC reference. */
    W(0x74, 0x0000);
    /* Staged startup: do not enable the headphone drivers while
     * the charge pump is starting.
     * Waits below are board settling margins, not vendor-specified minima. */
    W(0x7f, 0x0000); /* Headphone stages and unused frontend PGA off. */
    W(0x80, 0x0800); /* DACs on, pump still off. */
    W(0x01, 0x0650); /* 2.02 DAC/I2S clocks; NAU ADC remains unused. */
    wait_ms(300); /* Reference, bias and clocks settle before pump enable. */
    W(0x80, 0x0820); /* Default pump current limits and no forced fast clock. */
    wait_ms(100);
    W(0x7f, 0x003c); /* Integrators and intermediate drivers first. */
    wait_ms(100);
    W(0x7f, 0x003f); /* Main output drivers last. */
    wait_ms(100);
    W(0x0c, 0x000c); /* Release only L/R pulldowns; keep unused jack grounds. */
    /* Main-loop gain control releases mute, preserving MUTE_BASE. */
    return true;
#undef W
}
