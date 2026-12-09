#include "board.h"
#include "nau88l25.h"

volatile uint32_t diagnostics[16];
volatile uint32_t audio_debug[64] = {1};
volatile bool adc_ready, dac_ready;
uint16_t audio_logic_trace[4096];
volatile bool reset_requested;
volatile uint32_t playback_debug[24] = {2};
static volatile int16_t playback_volume_q8 = -12 * 256;
static volatile bool playback_mute;
static volatile bool diagnostic_refresh = true, diagnostic_continuous;
volatile uint32_t headphone_debug[32] = {2};
static volatile bool headphone_refresh = true;
static volatile bool dac_requested = true, dac_control_busy;
static volatile uint32_t dac_command, dac_completed, dac_result;
static bool force_gain_apply = true;
static uint32_t adc_sample_cycle, headphone_sample_cycle;

bool board_request_dac(bool enabled)
{
    if (dac_control_busy) return false;
    dac_requested = enabled;
    dac_command++;
    dac_result = 1; /* Pending; USB accepts the command, main loop executes it. */
    dac_control_busy = true;
    return true;
}

void board_debug_snapshot(uint32_t snapshot[BOARD_DEBUG_WORDS])
{
    /* Called in USB IRQ: main-loop publication and same-priority DMA cannot
     * interleave. A private EP0 buffer stays immutable through all packets. */
    snapshot[0] = 0x47445249; /* "IRDG" */
    snapshot[1] = 1;
    snapshot[2] = BOARD_DEBUG_WORDS * 4;
    snapshot[3] = 0x0209;
    snapshot[4] = DWT->CYCCNT;
    snapshot[5] = system_core_clock;
    snapshot[6] = dac_requested;
    snapshot[7] = adc_ready;
    snapshot[8] = dac_ready;
    snapshot[9] = dac_command;
    snapshot[10] = dac_completed;
    snapshot[11] = dac_control_busy ? 1 : dac_result;
    snapshot[12] = adc_sample_cycle;
    snapshot[13] = headphone_sample_cycle;
    snapshot[14] = 7; /* Host-owned gain, ADC always enabled, HID volume keys. */
    snapshot[15] = sizeof(audio_logic_trace);
    for (unsigned i = 0; i < 16; i++) snapshot[16+i] = diagnostics[i];
    for (unsigned i = 0; i < 64; i++) snapshot[32+i] = audio_debug[i];
    for (unsigned i = 0; i < 24; i++) snapshot[96+i] = playback_debug[i];
    for (unsigned i = 0; i < 32; i++) snapshot[120+i] = headphone_debug[i];
    /* Live targets are authoritative, even before main-loop gain application. */
    snapshot[97] = (uint32_t)(int32_t)playback_volume_q8;
    snapshot[98] = playback_mute;
    snapshot[30] = GPIOA->idt;
    snapshot[31] = GPIOB->idt;
}

void board_request_headphone_diagnostics(void) { headphone_refresh = true; }

int16_t board_playback_volume(void) { return playback_volume_q8; }
bool board_playback_muted(void) { return playback_mute; }
void board_set_playback_volume(int16_t volume)
{
    if (volume < PLAYBACK_VOLUME_MIN_Q8) volume = PLAYBACK_VOLUME_MIN_Q8;
    if (volume > PLAYBACK_VOLUME_MAX_Q8) volume = PLAYBACK_VOLUME_MAX_Q8;
    playback_volume_q8 = (volume / 256) * 256;
}
void board_set_playback_mute(bool mute) { playback_mute = mute; }
void board_request_diagnostics(bool continuous)
{
    diagnostic_continuous = continuous;
    diagnostic_refresh = true;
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

/* Open-drain software I2C on the board's PA0/PB3 bus, about 100 kHz.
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
    diagnostics[11] = 0;
    bool ok = start() && send_byte(addr << 1);
    if (ok) diagnostics[11] = 1;
    if (wide) ok = ok && send_byte(reg >> 8);
    ok = ok && send_byte(reg);
    if (wide) ok = ok && send_byte(value >> 8);
    ok = ok && send_byte(value);
    stop();
    if (!ok) diagnostics[1] = ((uint32_t)addr << 16) | reg;
    return ok;
}
/* Readback is performed in the main loop, never inside the USB IRQ. */
static bool es_read(uint8_t reg, uint8_t *value)
{
    bool ok = start() && send_byte(0x40) && send_byte(reg) &&
              start() && send_byte(0x41);
    uint8_t result = 0;
    if (ok) {
        sda(true);
        for (unsigned bit = 0; bit < 8; bit++) {
            if (!scl(true)) { ok = false; break; }
            result = (result << 1) | gpio_input_data_bit_read(GPIOB, GPIO_PINS_3);
            scl(false);
        }
        sda(true); /* NACK final byte. */
        ok = scl(true) && ok;
        scl(false);
    }
    stop();
    *value = result;
    return ok;
}
#define ES(reg, value) do { if (!write_reg(0x20, reg, value, false)) return false; } while (0)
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

/* All codec I2C writes/readback run here in the main loop, never in USB/DMA IRQs. */
static void playback_controls(void)
{
    uint32_t now = DWT->CYCCNT;
    static uint32_t last_apply;
    int16_t volume = playback_volume_q8;
    bool mute = playback_mute;
    playback_debug[1] = (uint32_t)(int32_t)volume;
    playback_debug[2] = mute;
    playback_debug[11] = diagnostic_continuous;
    playback_debug[19] = (GPIOA->idt >> 2) & 3;
    static int16_t applied_volume = 32767;
    static bool applied_mute;
    if (!dac_ready || (!force_gain_apply &&
        ((volume == applied_volume && mute == applied_mute) ||
         (uint32_t)(now - last_apply) < system_core_clock / 50))) return;
    last_apply = now;
    unsigned attenuation = (unsigned)(-volume / 256);
    unsigned analog = attenuation > 54 ? 54 : attenuation;
    uint16_t hp = analog * 65u | (mute ? 0x3000u : 0);
    uint16_t digital = 0xcf - 2u * (attenuation - analog);
    bool ok = true;
    /* Mute before changing gains; unmute after both channels are programmed. */
    if (mute) ok = write_reg(0x1a, 0x31, NAU88L25_MUTE_BASE | 0x0200, true);
    ok = ok && write_reg(0x1a, 0x32, hp, true);
    ok = ok && write_reg(0x1a, 0x33, digital, true);
    ok = ok && write_reg(0x1a, 0x34, digital | 0x0200, true);
    if (!mute) ok = ok && write_reg(0x1a, 0x31, NAU88L25_MUTE_BASE, true);
    if (!ok) { playback_debug[8]++; return; }
    force_gain_apply = false;
    applied_volume = volume; applied_mute = mute;
    playback_debug[3] = (uint32_t)(int32_t)volume;
    playback_debug[4] = mute;
    playback_debug[5] = hp; playback_debug[6] = digital;
    playback_debug[7] = digital | 0x0200;
    static const uint16_t regs[] = {0x32, 0x33, 0x34, 0x31, 0x03, 0x1c};
    for (unsigned i = 0; i < 6; i++) {
        uint16_t value;
        if (nau_read(regs[i], &value)) playback_debug[12+i] = value;
        else playback_debug[20]++;
    }
    uint16_t dac_rate;
    if (nau_read(0x2c, &dac_rate)) playback_debug[22] = dac_rate;
    else playback_debug[20]++;
    playback_debug[21]++;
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
    for (unsigned addr = 1; addr < 127; addr++) {
        bool ack = start() && send_byte(addr << 1);
        stop();
        if (ack && addr < 64) diagnostics[12 + addr / 32] |= 1u << (addr % 32);
    }
    /* ES9821Q, 24.576 MHz / 512 = 48 kHz, master, 32-bit slots. */
    ES(192, 0x01); /* Recommended digital/analog ADC clock phase. */
    ES(0, 0x64);
    ES(1, 3);
    ES(3, 3);
    ES(4, 7);
    ES(5, 4);
    ES(6, 1);
    ES(7, 0); ES(8, 1);
    ES(54, 0xff); /* Load unity gain through the coefficient ramp. */
    ES(50, 0xff); ES(51, 0x7f);
    ES(52, 0xff); ES(53, 0x7f);
    ES(43, 0x2b); /* Enable both ADC peak detectors for readback. */
    ES(0, 0x66); /* Enable ADC clock with automatic sample-rate detection. */
    delay_ms(20);

    diagnostics[0] = 1;
    adc_ready = true;
    audio_debug[1] = 1;
    if (!nau88l25_init(nau_write, delay_ms)) {
        /* Refresh the ACK map after a failed initialization. */
        diagnostics[12] = diagnostics[13] = 0;
        for (unsigned addr = 1; addr < 64; addr++) {
            bool ack = start() && send_byte(addr << 1);
            stop();
            if (ack) diagnostics[12 + addr / 32] |= 1u << (addr % 32);
        }
        return false;
    }
    diagnostics[0] = 2;
    dac_ready = true;
    audio_debug[2] = 1;
    return true;
}

/* A codec reset can restore clock defaults while the MCU keeps running.
 * Latch off the headphone rail; never automatically restart a faulty output.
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
            diagnostics[1] = 0x001a0000u | regs[i];
            fault = NAU88L25_I2C_FAULT;
            break;
        }
    }
    if (fault == NAU88L25_OK)
        fault = nau88l25_check_state(values[0], values[1], values[2]);
    if (fault == NAU88L25_OK) return;
    dac_ready = false; /* DMA sends zero after this point. */
    gpio_bits_reset(GPIOB, GPIO_PINS_2);
    playback_debug[23] = fault;
    diagnostics[0] = 3; /* Runtime headphone fault, ADC remains available. */
    diagnostics[2] = 0;
    audio_debug[2] = 0;
    headphone_refresh = true;
}

/* Explicit DAC control only. ADC must keep generating the shared I2S clocks.
 * Never perform this settling sequence in USB/DMA interrupts. */
static void dac_control(void)
{
    if (!dac_control_busy) return;
    bool enable = dac_requested;
    if (!enable) {
        dac_ready = false;
        if (GPIOB->odt & GPIO_PINS_2) {
            nau_write(0x31, NAU88L25_MUTE_BASE | 0x0200);
            nau_write(0x32, 0x3000 | 54u * 65u);
            delay_ms(10);
            gpio_bits_reset(GPIOB, GPIO_PINS_2);
        }
        diagnostics[0] = adc_ready ? 1 : 0;
        dac_result = 0;
    } else if (!dac_ready) {
        gpio_bits_reset(GPIOB, GPIO_PINS_2);
        delay_ms(10);
        gpio_bits_set(GPIOB, GPIO_PINS_2);
        delay_ms(10);
        enum nau88l25_fault fault = NAU88L25_I2C_FAULT;
        uint16_t clock, rate, pump;
        if (adc_ready && nau88l25_init(nau_write, delay_ms) &&
            nau_read(0x03, &clock) && nau_read(0x2c, &rate) && nau_read(0x81, &pump))
            fault = nau88l25_check_state(clock, rate, pump);
        if (fault == NAU88L25_OK) {
            force_gain_apply = true;
            dac_ready = true;
            playback_debug[23] = 0;
            diagnostics[0] = 2;
            dac_result = 0;
        } else {
            gpio_bits_reset(GPIOB, GPIO_PINS_2);
            playback_debug[23] = fault;
            diagnostics[0] = 3;
            dac_result = 2; /* Initialization/health readback failed. No retry. */
        }
    } else dac_result = 0;
    audio_debug[2] = dac_ready;
    diagnostics[2] = adc_ready && dac_ready;
    playback_controls(); /* Reapply the host gain after a successful restart. */
    headphone_refresh = true;
    dac_completed = dac_command;
    dac_control_busy = false;
}

void board_diagnostics(void)
{
    dac_control();
    headphone_health_check();
    playback_controls();
    /* Background sampling is independent of GET_DEBUG; reads cause no writes
     * or refresh requests. ADC samples one register per 10 ms, HP once/sec. */
    static uint32_t last_refresh;
    if ((uint32_t)(DWT->CYCCNT - last_refresh) >= system_core_clock) {
        last_refresh = DWT->CYCCNT;
        diagnostic_refresh = true;
        headphone_refresh = true;
    }
    if (headphone_refresh) {
        headphone_refresh = false;
        static const uint16_t hp_regs[] = {
            0x01, 0x02, 0x03, 0x0c, 0x1c, 0x1d, 0x1e, 0x2c,
            0x31, 0x32, 0x33, 0x34, 0x50, 0x58, 0x66, 0x68,
            0x6a, 0x72, 0x73, 0x74, 0x76, 0x7f, 0x80, 0x81
        };
        uint32_t snapshot[32] = {2};
        snapshot[1] = headphone_debug[1] + 1;
        snapshot[3] = headphone_debug[3];
        snapshot[4] = dac_ready;
        snapshot[5] = diagnostics[0];
        snapshot[6] = sizeof(hp_regs) / sizeof(hp_regs[0]);
        snapshot[7] = diagnostics[1];
        for (unsigned i = 0; i < snapshot[6]; i++) {
            uint16_t value;
            if ((GPIOB->odt & GPIO_PINS_2) && nau_read(hp_regs[i], &value)) {
                snapshot[2] |= 1u << i;
                snapshot[8+i] = value;
            } else if (GPIOB->odt & GPIO_PINS_2) snapshot[3]++;
        }
        /* Publish one complete snapshot. Never perform I2C in a USB IRQ. */
        uint32_t primask = __get_PRIMASK();
        __disable_irq();
        for (unsigned i = 0; i < 32; i++) headphone_debug[i] = snapshot[i];
        headphone_sample_cycle = DWT->CYCCNT;
        __set_PRIMASK(primask);
    }
    diagnostics[14] = GPIOA->idt;
    diagnostics[15] = GPIOB->idt;
    static const uint8_t regs[] = {0,1,2,3,4,5,6,7,8,18,20,26,27,29,30,31,
                                  41,42,43,50,51,52,53,64,224,225,231,232,237,238,239,240};
    static uint32_t last;
    static unsigned index;
    if (adc_ready && (diagnostic_refresh || diagnostic_continuous) &&
        (uint32_t)(DWT->CYCCNT - last) >= system_core_clock / 100) {
        last = DWT->CYCCNT;
        uint8_t value;
        if (es_read(regs[index], &value)) {
            audio_debug[20 + index] = value;
            audio_debug[16] |= 1u << index;
        } else {
            audio_debug[16] &= ~(1u << index);
            audio_debug[18]++;
        }
        index = (index + 1) % sizeof(regs);
        if (!index) { diagnostic_refresh = false; adc_sample_cycle = DWT->CYCCNT; }
    }
}
