#include "board.h"
#include "es9821q.h"
#include "nau88l25.h"

volatile bool adc_ready;
volatile bool dac_ready;
volatile bool reset_requested;

static volatile int16_t playback_volume_q8 = -12 * 256;
static volatile bool playback_mute;

int16_t board_playback_volume(void) { return playback_volume_q8; }
bool board_playback_muted(void) { return playback_mute; }

void board_set_playback_volume(int16_t volume)
{
    if (volume < PLAYBACK_VOLUME_MIN_Q8) volume = PLAYBACK_VOLUME_MIN_Q8;
    if (volume > PLAYBACK_VOLUME_MAX_Q8) volume = PLAYBACK_VOLUME_MAX_Q8;
    playback_volume_q8 = (volume / 256) * 256;
}

void board_set_playback_mute(bool mute)
{
    playback_mute = mute;
}

void delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t cycles = us * (system_core_clock / 1000000);
    while ((uint32_t)(DWT->CYCCNT - start) < cycles) {}
}

void delay_ms(uint32_t ms)
{
    while (ms--) delay_us(1000);
}

void board_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    crm_periph_clock_enable(CRM_GPIOA_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_GPIOB_PERIPH_CLOCK, TRUE);

    gpio_init_type pins;
    gpio_default_para_init(&pins);
    pins.gpio_mode = GPIO_MODE_OUTPUT;
    pins.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    /* Drive unused PA11/PA12 low to avoid AT32F405 errata parasitic pull-up. */
    pins.gpio_pins = GPIO_PINS_5 | GPIO_PINS_7 | GPIO_PINS_11 | GPIO_PINS_12;
    gpio_bits_reset(GPIOA, pins.gpio_pins);
    gpio_init(GPIOA, &pins);

    pins.gpio_pins = GPIO_PINS_0 | GPIO_PINS_2;
    gpio_bits_reset(GPIOB, pins.gpio_pins);
    gpio_init(GPIOB, &pins);

    /* D2 indicates MCU startup, independently of codec or USB readiness. */
    gpio_bits_set(GPIOA, GPIO_PINS_5);

    pins.gpio_mode = GPIO_MODE_INPUT;
    pins.gpio_pull = GPIO_PULL_UP;
    pins.gpio_pins = GPIO_PINS_2 | GPIO_PINS_3;
    gpio_init(GPIOA, &pins);
}

/* Open-drain software I2C on PA0 (SCL) / PB3 (SDA), ~100 kHz.
 * All clock stretching waits are bounded. USB/DMA run independently. */
static void sda(bool high)
{
    gpio_bits_write(GPIOB, GPIO_PINS_3, high ? TRUE : FALSE);
    delay_us(4);
}

static bool scl(bool high)
{
    gpio_bits_write(GPIOA, GPIO_PINS_0, high ? TRUE : FALSE);
    uint32_t deadline = DWT->CYCCNT;
    while (high && !gpio_input_data_bit_read(GPIOA, GPIO_PINS_0)) {
        if ((uint32_t)(DWT->CYCCNT - deadline) > system_core_clock / 100) return false;
    }
    delay_us(4);
    return true;
}

static bool start(void)
{
    sda(true);
    if (!scl(true)) return false;
    sda(false);
    return scl(false);
}

static void stop(void)
{
    sda(false);
    scl(true);
    sda(true);
}

static bool send_byte(uint8_t value)
{
    for (unsigned bit = 0; bit < 8; bit++) {
        sda((value & 0x80) != 0);
        if (!scl(true)) return false;
        scl(false);
        value <<= 1;
    }
    sda(true);
    if (!scl(true)) return false;
    bool ack = !gpio_input_data_bit_read(GPIOB, GPIO_PINS_3);
    scl(false);
    return ack;
}

static bool write_reg(uint8_t addr, uint16_t reg, uint16_t value, bool wide)
{
    bool ok = start() && send_byte(addr << 1);
    if (wide) ok = ok && send_byte(reg >> 8);
    ok = ok && send_byte(reg);
    if (wide) ok = ok && send_byte(value >> 8);
    ok = ok && send_byte(value);
    stop();
    return ok;
}

static bool es_write(uint8_t reg, uint8_t value)
{
    return write_reg(0x20, reg, value, false);
}

static bool nau_write(uint16_t reg, uint16_t value)
{
    return write_reg(0x1a, reg, value, true);
}

static bool nau_read(uint16_t reg, uint16_t *value)
{
    bool ok = start() && send_byte(0x34) && send_byte(reg >> 8) &&
              send_byte(reg) && start() && send_byte(0x35);
    uint16_t result = 0;
    if (ok) {
        for (unsigned byte = 0; byte < 2 && ok; byte++) {
            sda(true);
            for (unsigned bit = 0; bit < 8; bit++) {
                if (!scl(true)) { ok = false; break; }
                result = (result << 1) | gpio_input_data_bit_read(GPIOB, GPIO_PINS_3);
                scl(false);
            }
            sda(byte != 0); /* ACK first byte, NACK final byte. */
            ok = scl(true) && ok;
            scl(false);
        }
    }
    stop();
    *value = result;
    return ok;
}

/* All codec I2C writes run in the main loop, never inside USB/DMA IRQs. */
static void playback_controls(void)
{
    uint32_t now = DWT->CYCCNT;
    static uint32_t last_apply;
    static int16_t applied_volume = 32767;
    static bool applied_mute;

    int16_t volume = playback_volume_q8;
    bool mute = playback_mute;
    if (!dac_ready ||
        (volume == applied_volume && mute == applied_mute) ||
        (uint32_t)(now - last_apply) < system_core_clock / 50) return;
    last_apply = now;

    unsigned attenuation = (unsigned)(-volume / 256);
    unsigned analog = attenuation > 54 ? 54 : attenuation;
    uint16_t hp = analog * 65u | (mute ? 0x3000u : 0);
    uint16_t digital = 0xcf - 2u * (attenuation - analog);
    bool ok = true;
    /* Mute before changing gains; unmute after both channels are programmed. */
    if (mute) ok = nau_write(0x31, NAU88L25_MUTE_BASE | 0x0200);
    ok = ok && nau_write(0x32, hp);
    ok = ok && nau_write(0x33, digital);
    ok = ok && nau_write(0x34, digital | 0x0200);
    if (!mute) ok = ok && nau_write(0x31, NAU88L25_MUTE_BASE);
    if (!ok) return;

    applied_volume = volume;
    applied_mute = mute;
}

bool codec_init(void)
{
    gpio_bits_set(GPIOB, GPIO_PINS_0);
    delay_ms(10);
    gpio_bits_set(GPIOB, GPIO_PINS_2);
    delay_ms(10);

    gpio_init_type pins;
    gpio_default_para_init(&pins);
    pins.gpio_mode = GPIO_MODE_OUTPUT;
    pins.gpio_out_type = GPIO_OUTPUT_OPEN_DRAIN;
    pins.gpio_pins = GPIO_PINS_0;
    gpio_bits_set(GPIOA, GPIO_PINS_0);
    gpio_init(GPIOA, &pins);
    pins.gpio_pins = GPIO_PINS_3;
    gpio_bits_set(GPIOB, GPIO_PINS_3);
    gpio_init(GPIOB, &pins);

    gpio_bits_set(GPIOA, GPIO_PINS_7);
    delay_ms(20);

    if (!es9821q_init(es_write, delay_ms)) return false;
    adc_ready = true;
    if (!nau88l25_init(nau_write, delay_ms)) return false;
    dac_ready = true;
    return true;
}

/* A codec brownout/reset can restore clock defaults while the MCU keeps running.
 * Latch off the headphone 1.8 V rail; never automatically restart a faulty output.
 * USB recording and the separate ES9821Q supply remain available. */
static void headphone_health_check(void)
{
    static uint32_t last_check;
    uint32_t now = DWT->CYCCNT;
    if (!dac_ready || (uint32_t)(now - last_check) < system_core_clock / 20) return;
    last_check = now;

    static const uint16_t regs[] = {0x03, 0x2c, 0x81};
    uint16_t values[3];
    enum nau88l25_fault fault = NAU88L25_OK;
    for (unsigned i = 0; i < 3; i++) {
        if (!nau_read(regs[i], &values[i])) {
            fault = NAU88L25_I2C_FAULT;
            break;
        }
    }
    if (fault == NAU88L25_OK)
        fault = nau88l25_check_state(values[0], values[1], values[2]);
    if (fault == NAU88L25_OK) return;

    dac_ready = false; /* DMA sends zero after this point. */
    gpio_bits_reset(GPIOB, GPIO_PINS_2);
}

void board_service(void)
{
    headphone_health_check();
    playback_controls();
}
