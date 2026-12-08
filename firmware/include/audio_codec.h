#pragma once
#include "board.h"
void audio_stream_init(void);
void audio_codec_spk_fifo_write(uint8_t *data, uint32_t len);
uint32_t audio_codec_mic_get_data(uint8_t *buffer);
uint8_t audio_codec_spk_feedback(uint8_t *feedback);
void audio_codec_spk_alt_setting(uint32_t alt);
void audio_codec_mic_alt_setting(uint32_t alt);
void audio_codec_set_mic_mute(uint8_t value);
void audio_codec_set_spk_mute(uint8_t value);
void audio_codec_set_mic_volume(uint16_t value);
void audio_codec_set_spk_volume(uint16_t value);
void audio_codec_set_mic_freq(uint32_t value);
void audio_codec_set_spk_freq(uint32_t value);
