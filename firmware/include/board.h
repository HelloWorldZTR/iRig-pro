#pragma once
#include "at32f402_405.h"
#include <stdbool.h>
void board_init(void);
void delay_us(uint32_t us);
void delay_ms(uint32_t ms);
bool codec_init(void);
extern volatile uint32_t diagnostics[16];
extern volatile uint32_t audio_debug[64];
extern volatile bool adc_ready, dac_ready;

extern volatile bool reset_requested;
void board_diagnostics(void);

extern uint16_t audio_logic_trace[4096];

#define PLAYBACK_VOLUME_MIN_Q8 (-60 * 256)
#define PLAYBACK_VOLUME_MAX_Q8 0
#define PLAYBACK_VOLUME_STEP_Q8 256
int16_t board_playback_volume(void);
bool board_playback_muted(void);
void board_set_playback_volume(int16_t volume);
void board_set_playback_mute(bool mute);
void board_request_diagnostics(bool continuous);
extern volatile uint32_t playback_debug[24];
extern volatile uint32_t headphone_debug[32];
void board_request_headphone_diagnostics(void);
