#include "board.h"
#include "bootloader.h"
#include "at32f402_405_clock.h"
#include "usb_conf.h"
#include "usb_core.h"
#include "usbd_int.h"
#include "audio_class.h"
#include "audio_desc.h"
#include "audio_codec.h"

otg_core_type otg_core_struct;
void OTGHS_IRQHandler(void) { usbd_irq_handler(&otg_core_struct); }
void usb_delay_ms(uint32_t ms) { delay_ms(ms); }
void usb_delay_us(uint32_t us) { delay_us(us); }
int main(void)
{
    nvic_priority_group_config(NVIC_PRIORITY_GROUP_4);
    system_clock_config();
    board_init();
    audio_stream_init();
    bool ready = codec_init();
    diagnostics[2] = ready;
    /* Read-only startup snapshot of WS/BCLK/DATA, before USB streaming. */
    __disable_irq();
    uint32_t trace_start = DWT->CYCCNT;
    for (unsigned i = 0; i < 4096; i++) audio_logic_trace[i] = GPIOB->idt;
    audio_debug[62] = DWT->CYCCNT - trace_start;
    audio_debug[63] = 4096;
    __enable_irq();
    if (!adc_ready) {
        /* Bring-up mode: keep PB0/PB2 high so codec supplies can be measured
         * after an I2C failure. Stop audio data while initialization is incomplete. */
        i2s_enable(I2SF5, FALSE);
        dma_channel_enable(DMA1_CHANNEL3, FALSE);
        dma_channel_enable(DMA1_CHANNEL4, FALSE);
        gpio_init_type pins;
        gpio_default_para_init(&pins);
        pins.gpio_mode = GPIO_MODE_INPUT;
        pins.gpio_pull = GPIO_PULL_NONE;
        pins.gpio_pins = GPIO_PINS_1;
        gpio_init(GPIOA, &pins);
    }
    crm_periph_clock_enable(CRM_OTGHS_PERIPH_CLOCK, TRUE);
    crm_pllu_output_set(TRUE);
    while (crm_flag_get(CRM_PLLU_STABLE_FLAG) != SET) {}
    crm_usb_clock_source_select(CRM_USB_CLOCK_SOURCE_PLLU);
    nvic_irq_enable(OTGHS_IRQn, 1, 0);
    usbd_init(&otg_core_struct, USB_HIGH_SPEED_CORE_ID, USB_OTG2_ID,
              &audio_class_handler, &audio_desc_handler);
    while (1) {
        board_diagnostics();
        if (bootloader_requested) {
            /* Complete EP0's status stage, then give the host a disconnect. */
            delay_ms(20);
            usbd_disconnect(&otg_core_struct.dev);
            nvic_irq_disable(OTGHS_IRQn);
            i2s_enable(I2SF5, FALSE);
            dma_channel_enable(DMA1_CHANNEL3, FALSE);
            dma_channel_enable(DMA1_CHANNEL4, FALSE);
            gpio_init_type pins;
            gpio_default_para_init(&pins);
            pins.gpio_mode = GPIO_MODE_INPUT;
            pins.gpio_pull = GPIO_PULL_NONE;
            pins.gpio_pins = GPIO_PINS_0 | GPIO_PINS_1;
            gpio_init(GPIOA, &pins);
            pins.gpio_pins = GPIO_PINS_3;
            gpio_init(GPIOB, &pins);
            gpio_bits_reset(GPIOA, GPIO_PINS_5 | GPIO_PINS_7);
            gpio_bits_reset(GPIOB, GPIO_PINS_2);
            delay_ms(10);
            gpio_bits_reset(GPIOB, GPIO_PINS_0);
            delay_ms(100);
            bootloader_reboot();
        }
        if (reset_requested) {
            delay_ms(20);
            NVIC_SystemReset();
        }
        __WFI();
    }
}
