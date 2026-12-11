#pragma once
#include "at32f402_405.h"
#include <stdbool.h>

#define PLAYBACK_VOLUME_MIN_Q8  (-60 * 256)
#define PLAYBACK_VOLUME_MAX_Q8  0
#define PLAYBACK_VOLUME_STEP_Q8 256

extern volatile bool adc_ready;
extern volatile bool dac_ready;
extern volatile bool reset_requested;

void board_init(void);
void delay_us(uint32_t us);
void delay_ms(uint32_t ms);
bool codec_init(void);
void board_service(void);

int16_t board_playback_volume(void);
bool board_playback_muted(void);
void board_set_playback_volume(int16_t volume);
void board_set_playback_mute(bool mute);
