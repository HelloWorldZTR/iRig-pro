#include "audio_codec.h"
#include "usb_core.h"
#include "usbd_core.h"
#include <string.h>

extern otg_core_type otg_core_struct;
#define RING_WORDS 2048u
#define DMA_WORDS 384u /* Two milliseconds, stereo, two halfwords per slot. */
static uint16_t tx_dma[DMA_WORDS], rx_dma[DMA_WORDS];
static int16_t playback[RING_WORDS], capture[RING_WORDS];
static volatile uint32_t play_write, play_read, cap_write, cap_read;
static volatile bool play_active, cap_active;
static bool play_primed, cap_primed;

void audio_codec_spk_alt_setting(uint32_t alt)
{
    play_active = false;
    play_write = play_read = 0;
    play_primed = false;
    play_active = alt == 1;
}
void audio_codec_mic_alt_setting(uint32_t alt)
{
    cap_active = false;
    cap_write = cap_read = 0;
    cap_primed = false;
    cap_active = alt == 1;
}
void audio_codec_spk_fifo_write(uint8_t *data, uint32_t len)
{
    diagnostics[3]++;
    if (!play_active || len % 4) return;
    uint32_t count = len / 2;
    if (count > RING_WORDS - (play_write - play_read)) {
        diagnostics[7]++;
        return;
    }
    for (uint32_t i = 0; i < count; i++)
        playback[(play_write + i) % RING_WORDS] = (int16_t)(data[i*2] | data[i*2+1] << 8);
    __DMB();
    play_write += count;
}
uint32_t audio_codec_mic_get_data(uint8_t *buffer)
{
    diagnostics[4]++;
    uint32_t available = cap_write - cap_read;
    /* UAC1 services every 1 ms (48 stereo frames) at either bus speed.
     * Buffer two DMA blocks before starting, then track ADC clock drift. */
    uint32_t nominal = 96u;
    if (available >= 192) cap_primed = true;
    uint32_t count = available > 288 ? nominal + 2 :
                     (available < 96 ? nominal - 2 : nominal);
    if (!cap_active || !cap_primed || available < count) {
        memset(buffer, 0, nominal * 2);
        if (cap_active && cap_primed) {
            diagnostics[8]++;
            cap_primed = false;
        }
        return nominal * 2;
    }
    for (uint32_t i = 0; i < count; i++) {
        uint16_t sample = capture[(cap_read + i) % RING_WORDS];
        if (sample) audio_debug[12]++;
        buffer[i*2] = sample;
        buffer[i*2+1] = sample >> 8;
    }
    __DMB();
    cap_read += count;
    audio_debug[13] += count * 2;
    return count * 2;
}
uint8_t audio_codec_spk_feedback(uint8_t *feedback)
{
    int32_t occupancy = (int32_t)(play_write - play_read);
    /* Slow proportional correction around 2 ms of queued audio. HS 16.16
     * feedback counts samples per microframe. FS uses 10.14 per frame. */
    int32_t correction = (192 - occupancy) * 8;
    uint32_t rate = (6u << 16) + correction;
    uint8_t length = 4;
    if (otg_core_struct.dev.speed != USB_HIGH_SPEED) {
        rate *= 2;
        length = 3;
    }
    memcpy(feedback, &rate, length);
    return length;
}
void DMA1_Channel3_IRQHandler(void)
{
    uint32_t flags = dma_flag_get(DMA1_HDT3_FLAG) ? DMA1_HDT3_FLAG : DMA1_FDT3_FLAG;
    unsigned offset = flags == DMA1_HDT3_FLAG ? 0 : DMA_WORDS / 2;
    dma_flag_clear(flags);
    diagnostics[5]++;
    uint32_t available = play_write - play_read;
    if (available >= 192) play_primed = true;
    for (unsigned i = 0; i < DMA_WORDS / 2; i += 4) {
        bool consume = play_active && play_primed && play_write - play_read >= 2;
        bool valid = dac_ready && consume;
        tx_dma[offset+i] = valid ? playback[play_read % RING_WORDS] : 0;
        tx_dma[offset+i+1] = 0;
        tx_dma[offset+i+2] = valid ? playback[(play_read+1) % RING_WORDS] : 0;
        tx_dma[offset+i+3] = 0;
        if (tx_dma[offset+i] || tx_dma[offset+i+2]) playback_debug[18]++;
        if (consume) play_read += 2;
        else if (play_active && play_primed) { diagnostics[9]++; play_primed = false; }
    }
}
void DMA1_Channel4_IRQHandler(void)
{
    uint32_t flags = dma_flag_get(DMA1_HDT4_FLAG) ? DMA1_HDT4_FLAG : DMA1_FDT4_FLAG;
    unsigned offset = flags == DMA1_HDT4_FLAG ? 0 : DMA_WORDS / 2;
    dma_flag_clear(flags);
    diagnostics[6]++;
    audio_debug[11] = I2SF5->sts;
    for (unsigned i = 0; i < DMA_WORDS / 2; i++) {
        uint16_t word = rx_dma[offset+i];
        if (word) audio_debug[3]++;
        audio_debug[4] |= word;
    }
    for (unsigned i = 0; i < 4; i++) audio_debug[5+i] = rx_dma[offset+i];
    for (unsigned i = 0; i < DMA_WORDS / 2; i += 2) {
        int32_t value = (int32_t)(((uint32_t)rx_dma[offset+i] << 16) | rx_dma[offset+i+1]) >> 8;
        uint32_t magnitude = value < 0 ? (uint32_t)-value : (uint32_t)value;
        unsigned channel = (i / 2) & 1;
        if (magnitude > audio_debug[60 + channel]) audio_debug[60 + channel] = magnitude;
    }
    audio_debug[9] = cap_write - cap_read;
    audio_debug[10] = play_write - play_read;
    if (!cap_active) return;
    if (cap_write - cap_read > RING_WORDS - 96) { diagnostics[10]++; return; }
    for (unsigned i = 0; i < DMA_WORDS / 2; i += 2)
        capture[(cap_write + i / 2) % RING_WORDS] = rx_dma[offset+i];
    __DMB();
    cap_write += 96;
}
void audio_stream_init(void)
{
    gpio_init_type pins;
    gpio_default_para_init(&pins);
    pins.gpio_mode = GPIO_MODE_MUX;
    pins.gpio_pins = GPIO_PINS_1;
    gpio_init(GPIOA, &pins);
    gpio_pin_mux_config(GPIOA, GPIO_PINS_SOURCE1, GPIO_MUX_6);
    pins.gpio_pins = GPIO_PINS_6 | GPIO_PINS_7 | GPIO_PINS_8;
    gpio_init(GPIOB, &pins);
    gpio_pin_mux_config(GPIOB, GPIO_PINS_SOURCE6, GPIO_MUX_6);
    gpio_pin_mux_config(GPIOB, GPIO_PINS_SOURCE7, GPIO_MUX_6);
    gpio_pin_mux_config(GPIOB, GPIO_PINS_SOURCE8, GPIO_MUX_6);
    crm_periph_clock_enable(CRM_I2SF5_PERIPH_CLOCK, TRUE);
    crm_periph_clock_enable(CRM_DMA1_PERIPH_CLOCK, TRUE);
    dmamux_enable(DMA1, TRUE);
    dma_init_type dma;
    dma_default_para_init(&dma);
    dma.buffer_size = DMA_WORDS;
    dma.memory_data_width = DMA_MEMORY_DATA_WIDTH_HALFWORD;
    dma.peripheral_data_width = DMA_PERIPHERAL_DATA_WIDTH_HALFWORD;
    dma.memory_inc_enable = TRUE;
    dma.loop_mode_enable = TRUE;
    dma.priority = DMA_PRIORITY_HIGH;
    dma.peripheral_base_addr = (uint32_t)&I2SF5->dt;
    dma.memory_base_addr = (uint32_t)tx_dma;
    dma.direction = DMA_DIR_MEMORY_TO_PERIPHERAL;
    dma_init(DMA1_CHANNEL3, &dma);
    dmamux_init(DMA1MUX_CHANNEL3, DMAMUX_DMAREQ_ID_I2SF5_TX);
    dma.memory_base_addr = (uint32_t)rx_dma;
    dma.direction = DMA_DIR_PERIPHERAL_TO_MEMORY;
    dma_init(DMA1_CHANNEL4, &dma);
    dmamux_init(DMA1MUX_CHANNEL4, DMAMUX_DMAREQ_ID_I2SF5_RX);
    dma_interrupt_enable(DMA1_CHANNEL3, DMA_HDT_INT | DMA_FDT_INT, TRUE);
    dma_interrupt_enable(DMA1_CHANNEL4, DMA_HDT_INT | DMA_FDT_INT, TRUE);
    /* Same preemption priority as USB keeps queue reset/producer updates atomic. */
    nvic_irq_enable(DMA1_Channel3_IRQn, 1, 0);
    nvic_irq_enable(DMA1_Channel4_IRQn, 1, 0);
    i2s_init_type i2s;
    i2s_default_para_init(&i2s);
    i2s.audio_protocol = I2S_AUDIO_PROTOCOL_PHILLIPS;
    i2s.data_channel_format = I2S_DATA_24BIT_CHANNEL_32BIT;
    i2s.operation_mode = I2S_MODE_SLAVE_TX;
    i2s.clock_polarity = I2S_CLOCK_POLARITY_LOW;
    i2s.mclk_output_enable = FALSE;
    i2s_init(I2SF5, &i2s);
    i2sf_full_duplex_mode_enable(I2SF5, TRUE);
    dma_channel_enable(DMA1_CHANNEL3, TRUE);
    dma_channel_enable(DMA1_CHANNEL4, TRUE);
    spi_i2s_dma_transmitter_enable(I2SF5, TRUE);
    spi_i2s_dma_receiver_enable(I2SF5, TRUE);
    i2s_enable(I2SF5, TRUE);
}
void audio_codec_set_mic_mute(uint8_t value) { (void)value; }
void audio_codec_set_spk_mute(uint8_t value) { board_set_playback_mute(value != 0); }
void audio_codec_set_mic_volume(uint16_t value) { (void)value; }
void audio_codec_set_spk_volume(uint16_t value) { board_set_playback_volume((int16_t)value); }
void audio_codec_set_mic_freq(uint32_t value) { (void)value; }
void audio_codec_set_spk_freq(uint32_t value) { (void)value; }
