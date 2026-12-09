/**
  **************************************************************************
  * @file     audio_class.c
  * @brief    usb audio class type
  **************************************************************************
  *
  * Copyright (c) 2025, Artery Technology, All rights reserved.
  * SPDX-License-Identifier: BSD-3-Clause
  *
  **************************************************************************
  */
#include "usbd_core.h"
#include "audio_class.h"
#include "audio_desc.h"
#include "audio_codec.h"
#include "bootloader.h"
#include "hid_volume.h"

/** @addtogroup AT32F402_405_middlewares_usbd_class
  * @{
  */

/** @defgroup USB_audio_class
  * @brief usb device class audio demo
  * @{
  */

/** @defgroup USB_audio_class_private_functions
  * @{
  */

static usb_sts_type class_init_handler(void *udev);
static usb_sts_type class_clear_handler(void *udev);
static usb_sts_type class_setup_handler(void *udev, usb_setup_type *setup);
static usb_sts_type class_ept0_tx_handler(void *udev);
static usb_sts_type class_ept0_rx_handler(void *udev);
static usb_sts_type class_in_handler(void *udev, uint8_t ept_num);
static usb_sts_type class_out_handler(void *udev, uint8_t ept_num);
static usb_sts_type class_sof_handler(void *udev);
static usb_sts_type class_event_handler(void *udev, usbd_event_type event);

static void audio_inisoincom_event(void *udev);
static void audio_req_get_cur(void *udev, usb_setup_type *setup);
static void audio_req_set_cur(void *udev, usb_setup_type *setup);
static void audio_req_get_min(void *udev, usb_setup_type *setup);
static void audio_req_get_max(void *udev, usb_setup_type *setup);
static void audio_req_get_res(void *udev, usb_setup_type *setup);
static void audio_get_interface(void *udev, usb_setup_type *setup);
static void audio_set_interface(void *udev, usb_setup_type *setup);

/* Complete OUT teardown after the RX FIFO status has been serviced by the
 * official ISR; waiting here would prevent that ISR from making progress. */
static bool speaker_stopping;
static uint16_t speaker_stop_frame;
static void stop_speaker_endpoint(usbd_core_type *dev)
{
  otg_eptout_type *ep = USB_OUTEPT(dev->usb_reg, USBD_AUDIO_SPK_OUT_EPT);
  if (ep->doepctl_bit.eptena) {
    OTG_DEVICE(dev->usb_reg)->dctl_bit.sgoutnak = TRUE;
    uint32_t timeout = 10000;
    while (!dev->usb_reg->gintsts_bit.goutnakeff && --timeout) {}
    ep->doepctl_bit.eptdis = TRUE;
    ep->doepctl_bit.snak = TRUE;
    speaker_stopping = true;
    speaker_stop_frame = OTG_DEVICE(dev->usb_reg)->dsts_bit.soffn;
  }
  usbd_ept_close(dev, USBD_AUDIO_SPK_OUT_EPT);
}

usb_audio_type audio_struct = {0};

/* usb device class handler */
usbd_class_handler audio_class_handler =
{
  class_init_handler,
  class_clear_handler,
  class_setup_handler,
  class_ept0_tx_handler,
  class_ept0_rx_handler,
  class_in_handler,
  class_out_handler,
  class_sof_handler,
  class_event_handler,
  &audio_struct
};

/**
  * @brief  initialize usb custom hid endpoint
  * @param  udev: usb device core handler type
  * @retval status of usb_sts_type
  */
static usb_sts_type class_init_handler(void *udev)
{
  usb_sts_type status = USB_OK;
  usbd_core_type *pudev = (usbd_core_type *)udev;
  usb_audio_type *paudio = (usb_audio_type *)pudev->class_handler->pdata;

  hid_volume_open(pudev);
  paudio->spk_freq = paudio->mic_freq = 48000;
  audio_codec_spk_alt_setting(0);
  audio_codec_mic_alt_setting(0);
  paudio->mic_alt_setting = paudio->spk_alt_setting = 0;
  speaker_stopping = false;
  paudio->audio_feedback_state = paudio->audio_spk_out_stage = 0;
  /* Alternate setting zero owns no streaming endpoints. Open on SET_INTERFACE. */

  return status;
}

/**
  * @brief  clear endpoint or other state
  * @param  udev: usb device core handler type
  * @retval status of usb_sts_type
  */
static usb_sts_type class_clear_handler(void *udev)
{
  usb_sts_type status = USB_OK;
  usbd_core_type *pudev = (usbd_core_type *)udev;

  hid_volume_close(pudev);
  audio_struct.mic_alt_setting = audio_struct.spk_alt_setting = 0;
  audio_codec_mic_alt_setting(0);
  audio_codec_spk_alt_setting(0);
  /* close in endpoint */
  usbd_ept_close(pudev, USBD_AUDIO_MIC_IN_EPT);

#if AUDIO_SUPPORT_FEEDBACK
  /* close in endpoint */
  usbd_ept_close(pudev, USBD_AUDIO_FEEDBACK_EPT);
#endif

  /* close out endpoint */
  stop_speaker_endpoint(pudev);

  return status;
}

/**
  * @brief  usb device class setup request handler
  * @param  udev: usb device core handler type
  * @param  setup: setup packet
  * @retval status of usb_sts_type
  */
static usb_sts_type class_setup_handler(void *udev, usb_setup_type *setup)
{
  usb_sts_type status = USB_OK;
  usbd_core_type *pudev = (usbd_core_type *)udev;
  uint16_t len;

  /* A new SETUP cancels any incomplete previous class OUT transaction. */
  audio_struct.audio_cmd = 0;
  if ((setup->bmRequestType & USB_REQ_RECIPIENT_MASK) == USB_REQ_RECIPIENT_INTERFACE &&
      setup->wIndex == HID_VOLUME_INTERFACE) {
    hid_volume_setup(pudev, setup);
    return USB_OK;
  }
  if (setup->bmRequestType == 0xc1 && setup->bRequest == 0x49 &&
      setup->wIndex == 0 && setup->wLength > 0) {
    if (setup->wValue == 0) {
      static uint32_t snapshot[BOARD_DEBUG_WORDS];
      board_debug_snapshot(snapshot);
      usbd_ctrl_send(pudev, (uint8_t *)snapshot, MIN(setup->wLength, sizeof(snapshot)));
      return USB_OK;
    }
    /* Immutable startup GPIO trace shares the same read-only command.
     * wValue >= 608 is its byte offset in the diagnostic address space. */
    unsigned offset = setup->wValue - BOARD_DEBUG_WORDS * 4u;
    if (setup->wValue >= BOARD_DEBUG_WORDS * 4u &&
        !(offset & 3) && offset < sizeof(audio_logic_trace)) {
      usbd_ctrl_send(pudev, (uint8_t *)audio_logic_trace + offset,
                    MIN(setup->wLength, sizeof(audio_logic_trace) - offset));
      return USB_OK;
    }
  }
  if (setup->bmRequestType == 0x41 && setup->bRequest == 0x4a &&
      setup->wIndex == 0 && setup->wLength == 0 && setup->wValue <= 1) {
    if (board_request_dac(setup->wValue != 0)) usbd_ctrl_send_status(pudev);
    else usbd_ctrl_unsupport(pudev);
    return USB_OK;
  }
  if (setup->bmRequestType == 0xc1 && setup->bRequest == 0x47 &&
      setup->wValue == 0 && setup->wIndex == 0) {
    static uint32_t snapshot[32];
    for (unsigned i = 0; i < 32; i++) snapshot[i] = headphone_debug[i];
    usbd_ctrl_send(pudev, (uint8_t *)snapshot, MIN(setup->wLength, sizeof(snapshot)));
    return USB_OK;
  }
  if (setup->bmRequestType == 0x41 && setup->bRequest == 0x48 &&
      setup->wValue == 0 && setup->wIndex == 0 && setup->wLength == 0) {
    board_request_headphone_diagnostics();
    usbd_ctrl_send_status(pudev);
    return USB_OK;
  }
  if (setup->bmRequestType == 0xc1 && setup->bRequest == 0x45 &&
      setup->wValue == 0 && setup->wIndex == 0) {
    usbd_ctrl_send(pudev, (uint8_t *)playback_debug, MIN(setup->wLength, sizeof(playback_debug)));
    return USB_OK;
  }
  if (setup->bmRequestType == 0x41 && setup->bRequest == 0x46 &&
      setup->wValue <= 1 && setup->wIndex == 0 && setup->wLength == 0) {
    board_request_diagnostics(setup->wValue != 0);
    usbd_ctrl_send_status(pudev);
    return USB_OK;
  }
  if (setup->bmRequestType == 0xc1 && setup->bRequest == 0x44 &&
      setup->wIndex == 0 && (setup->wValue % 4) == 0 && setup->wValue < sizeof(audio_logic_trace)) {
    usbd_ctrl_send(pudev, (uint8_t *)audio_logic_trace + setup->wValue,
                  MIN(setup->wLength, sizeof(audio_logic_trace) - setup->wValue));
    return USB_OK;
  }
  if (setup->bmRequestType == 0xc1 && setup->bRequest == 0x43 &&
      setup->wValue == 0 && setup->wIndex == 0) {
    usbd_ctrl_send(pudev, (uint8_t *)audio_debug, MIN(setup->wLength, sizeof(audio_debug)));
    return USB_OK;
  }
  if (setup->bmRequestType == 0x41 && setup->bRequest == 0x42 &&
      setup->wValue == 0 && setup->wLength == 0 && setup->wIndex == 0) {
    bootloader_requested = true;
    usbd_ctrl_send_status(pudev);
    return USB_OK;
  }
  if (setup->bmRequestType == 0x41 && setup->bRequest == 0x41 && setup->wLength == 0 && setup->wIndex == 0) {
    reset_requested = true;
    usbd_ctrl_send_status(pudev);
    return USB_OK;
  }
  if (setup->bmRequestType == 0xc1 && setup->bRequest == 0x40 && setup->wIndex == 0) {
    usbd_ctrl_send(pudev, (uint8_t *)diagnostics, MIN(setup->wLength, sizeof(uint32_t) * 16));
    return USB_OK;
  }
  if ((setup->bmRequestType & USB_REQ_TYPE_RESERVED) == USB_REQ_TYPE_CLASS) {
    bool get = setup->bRequest == AUDIO_REQ_GET_CUR || setup->bRequest == AUDIO_REQ_GET_MIN ||
               setup->bRequest == AUDIO_REQ_GET_MAX || setup->bRequest == AUDIO_REQ_GET_RES;
    bool set = setup->bRequest == AUDIO_REQ_SET_CUR;
    bool feature = setup->wIndex == (AUDIO_SPK_FEATURE_UNIT_ID << 8) &&
                   LBYTE(setup->wValue) == 0 &&
                   ((get && setup->bmRequestType == 0xa1) || (set && setup->bmRequestType == 0x21)) &&
                   ((HBYTE(setup->wValue) == AUDIO_VOLUME_CONTROL && setup->wLength == 2) ||
                    (HBYTE(setup->wValue) == AUDIO_MUTE_CONTROL && setup->wLength == 1 &&
                     (set || setup->bRequest == AUDIO_REQ_GET_CUR)));
    bool frequency = (setup->wIndex == USBD_AUDIO_MIC_IN_EPT || setup->wIndex == USBD_AUDIO_SPK_OUT_EPT) &&
                     setup->wValue == (AUDIO_SAMPLING_FREQ_CONTROL << 8) && setup->wLength == 3 &&
                     ((setup->bRequest == AUDIO_REQ_GET_CUR && setup->bmRequestType == 0xa2) ||
                      (set && setup->bmRequestType == 0x22));
    if (!feature && !frequency) { usbd_ctrl_unsupport(pudev); return USB_OK; }
  }
  if (setup->bRequest == USB_STD_REQ_SET_INTERFACE &&
      ((setup->bmRequestType & USB_REQ_TYPE_RESERVED) == USB_REQ_TYPE_STANDARD) &&
      (setup->wValue > 1 || (setup->wIndex != AUDIO_SPK_INTERFACE_NUMBER &&
                            setup->wIndex != AUDIO_MIC_INTERFACE_NUMBER))) {
    usbd_ctrl_unsupport(pudev);
    return USB_OK;
  }
  switch(setup->bmRequestType & USB_REQ_TYPE_RESERVED)
  {
    /* class request */
    case USB_REQ_TYPE_CLASS:
      switch(setup->bRequest)
      {
        case AUDIO_REQ_GET_CUR:
          audio_req_get_cur(pudev, setup);
          break;

        case AUDIO_REQ_SET_CUR:
          audio_req_set_cur(pudev, setup);
          break;

        case AUDIO_REQ_GET_MIN:
          audio_req_get_min(pudev, setup);
          break;

        case AUDIO_REQ_GET_MAX:
          audio_req_get_max(pudev, setup);
          break;

        case AUDIO_REQ_GET_RES:
          audio_req_get_res(pudev, setup);
          break;

        default:
          usbd_ctrl_unsupport(pudev);
          break;
      }
      break;
    /* standard request */
    case USB_REQ_TYPE_STANDARD:
      switch(setup->bRequest)
      {
        case USB_STD_REQ_GET_DESCRIPTOR:
          if((setup->wValue >> 8) == AUDIO_DESCRIPTOR_TYPE)
          {
            usbd_desc_t *config = pudev->desc_handler->get_device_configuration();
            len = MIN(AUDIO_DESCRIPTOR_SIZE, setup->wLength);
            usbd_ctrl_send(pudev, config->descriptor + 18, len);
          }
          else
          {
            usbd_ctrl_unsupport(pudev);
          }
          break;
        case USB_STD_REQ_GET_INTERFACE:
          audio_get_interface(udev, setup);
          break;

        case USB_STD_REQ_SET_INTERFACE:
          audio_set_interface(udev, setup);
          usbd_ctrl_send_status(pudev);
          break;
        case USB_STD_REQ_CLEAR_FEATURE:
          break;
        case USB_STD_REQ_SET_FEATURE:
          break;
        default:
          usbd_ctrl_unsupport(pudev);
          break;
      }
      break;

    default:
      usbd_ctrl_unsupport(pudev);
      break;
  }
  return status;
}

/**
  * @brief  usb device endpoint 0 in status stage complete
  * @param  udev: usb device core handler type
  * @retval status of usb_sts_type
  */
static usb_sts_type class_ept0_tx_handler(void *udev)
{
  usb_sts_type status = USB_OK;

  /* ...user code... */

  return status;
}

/**
  * @brief  usb device endpoint 0 out status stage complete
  * @param  udev: usb device core handler type
  * @retval status of usb_sts_type
  */
static usb_sts_type class_ept0_rx_handler(void *udev)
{
  usbd_core_type *dev = udev;
  usb_audio_type *audio = dev->class_handler->pdata;
  if (audio->audio_cmd != AUDIO_REQ_SET_CUR) return USB_OK;
  audio->audio_cmd = 0;
  if (dev->ept_out[0].trans_len != audio->audio_cmd_len) {
    usbd_ctrl_unsupport(dev);
    return USB_OK;
  }
  if (audio->request_no == AUDIO_VOLUME_CONTROL) {
    int16_t value = (int16_t)(audio->g_audio_cur[0] | audio->g_audio_cur[1] << 8);
    audio_codec_set_spk_volume((uint16_t)value);
  } else if (audio->request_no == AUDIO_MUTE_CONTROL) {
    if (audio->g_audio_cur[0] > 1) usbd_ctrl_unsupport(dev);
    else audio_codec_set_spk_mute(audio->g_audio_cur[0]);
  } else if (audio->request_no == AUDIO_FREQ_SET_CONTROL) {
    uint32_t rate = audio->g_audio_cur[0] | audio->g_audio_cur[1] << 8 | audio->g_audio_cur[2] << 16;
    if (rate != 48000) usbd_ctrl_unsupport(dev);
  }
  return USB_OK;
}

/**
  * @brief  usb device transmision complete handler
  * @param  udev: usb device core handler type
  * @param  ept_num: endpoint number
  * @retval status of usb_sts_type
  */
static usb_sts_type class_in_handler(void *udev, uint8_t ept_num)
{
  usb_sts_type status = USB_OK;
  usbd_core_type *pudev = (usbd_core_type *)udev;
  usb_audio_type *paudio = (usb_audio_type *)pudev->class_handler->pdata;
  uint32_t len = 0;
  if ((ept_num & 0x7f) == (HID_VOLUME_ENDPOINT & 0x7f)) {
    hid_volume_sent();
    return USB_OK;
  }

  /* ...user code...
    trans next packet data
  */
  if((ept_num & 0x7F) == (USBD_AUDIO_MIC_IN_EPT & 0x7F))
  {
    if (!paudio->mic_alt_setting) return USB_OK;
    len = audio_codec_mic_get_data(paudio->audio_mic_data);
    usbd_ept_send(pudev, USBD_AUDIO_MIC_IN_EPT, paudio->audio_mic_data, len);
  }

  else if((ept_num & 0x7F) == (USBD_AUDIO_FEEDBACK_EPT & 0x7F))
  {
    audio_debug[17]++;
    if (paudio->spk_alt_setting) {
      len = audio_codec_spk_feedback(paudio->audio_feed_back);
      usbd_ept_send(pudev, USBD_AUDIO_FEEDBACK_EPT, paudio->audio_feed_back, len);
    }
  }

  return status;
}

/**
  * @brief  usb device endpoint receive data
  * @param  udev: usb device core handler type
  * @param  ept_num: endpoint number
  * @retval status of usb_sts_type
  */
static usb_sts_type class_out_handler(void *udev, uint8_t ept_num)
{
  usb_sts_type status = USB_OK;
  usbd_core_type *pudev = (usbd_core_type *)udev;
  usb_audio_type *paudio = (usb_audio_type *)pudev->class_handler->pdata;
  uint16_t g_rxlen;

  /* get endpoint receive data length  */
  g_rxlen = usbd_get_recv_len(pudev, ept_num);

  if((ept_num & 0x7F) == (USBD_AUDIO_SPK_OUT_EPT & 0x7F))
  {
    if (!paudio->spk_alt_setting) return USB_OK;
    /* speaker data*/
    audio_codec_spk_fifo_write(paudio->audio_spk_data, g_rxlen);
    paudio->audio_spk_out_stage = 1;
    /* get next data */
    usbd_ept_recv(pudev, USBD_AUDIO_SPK_OUT_EPT, paudio->audio_spk_data, AUDIO_SPK_OUT_MAXPACKET_SIZE);
  }

  return status;
}

/**
  * @brief  usb device sof handler
  * @param  udev: usb device core handler type
  * @retval status of usb_sts_type
  */
static usb_sts_type class_sof_handler(void *udev)
{
  usbd_core_type *dev = udev;
  usb_audio_type *audio = dev->class_handler->pdata;
  hid_volume_sof(dev);
  if (speaker_stopping) {
    uint16_t elapsed = (OTG_DEVICE(dev->usb_reg)->dsts_bit.soffn - speaker_stop_frame) & 0x3fff;
    if (!USB_OUTEPT(dev->usb_reg, USBD_AUDIO_SPK_OUT_EPT)->doepctl_bit.eptena || elapsed > 16) {
      if (elapsed > 16) audio_debug[19]++;
      OTG_DEVICE(dev->usb_reg)->dctl_bit.cgoutnak = TRUE;
      speaker_stopping = false;
    }
  }
  audio_debug[52] = audio->mic_alt_setting;
  audio_debug[53] = audio->spk_alt_setting;
  audio_debug[54] = USB_OUTEPT(dev->usb_reg, 2)->doepctl;
  audio_debug[55] = USB_INEPT(dev->usb_reg, 1)->diepctl;
  audio_debug[56] = USB_INEPT(dev->usb_reg, 3)->diepctl;
  audio_debug[57] = OTG_DEVICE(dev->usb_reg)->dsts_bit.soffn;
  audio_debug[58] = dev->speed;
  audio_debug[59]++;
  return USB_OK;
}

/**
  * @brief  usb device event handler
  * @param  udev: usb device core handler type
  * @param  event: usb device event
  * @retval status of usb_sts_type
  */
static usb_sts_type class_event_handler(void *udev, usbd_event_type event)
{
  usb_sts_type status = USB_OK;
  usbd_core_type *pudev = (usbd_core_type *)udev;
  usb_audio_type *paudio = (usb_audio_type *)pudev->class_handler->pdata;
  switch(event)
  {
    case USBD_RESET_EVENT:
      hid_volume_reset();
      paudio->mic_alt_setting = paudio->spk_alt_setting = 0;
      audio_codec_spk_alt_setting(0);
      audio_codec_mic_alt_setting(0);

      /* ...user code... */

      break;
    case USBD_SUSPEND_EVENT:
      hid_volume_close(pudev);
      paudio->spk_alt_setting = 0;
      audio_codec_spk_alt_setting(paudio->spk_alt_setting);
      paudio->mic_alt_setting = 0;
      audio_codec_mic_alt_setting(paudio->mic_alt_setting);
      stop_speaker_endpoint(pudev);
      usbd_ept_close(pudev, USBD_AUDIO_MIC_IN_EPT);
      usbd_ept_close(pudev, USBD_AUDIO_FEEDBACK_EPT);
      /* ...user code... */

      break;
    case USBD_WAKEUP_EVENT:
      if (pudev->conn_state == USB_CONN_STATE_CONFIGURED) hid_volume_open(pudev);
      /* ...user code... */

      break;
    case USBD_INISOINCOM_EVENT:
      audio_debug[14]++;
      audio_inisoincom_event(udev);
      break;

    case USBD_OUTISOINCOM_EVENT:
      audio_debug[15]++;
      break;
    default:
      break;
  }
  return status;
}

/**
  * @brief  usb audio in iso incom event
  * @param  udev: usb device core handler type
  * @retval none
  */
static void audio_inisoincom_event(void *udev)
{
  (void)udev;
}

/**
  * @brief  usb audio request get cur
  * @param  udev: usb device core handler type
  * @param  setup: setup class
  * @retval none
  */
static void audio_req_get_cur(void *udev, usb_setup_type *setup)
{
  usbd_core_type *dev = udev;
  usb_audio_type *audio = dev->class_handler->pdata;
  if (setup->bmRequestType == 0xa2) {
    audio->g_audio_cur[0] = 0x80; audio->g_audio_cur[1] = 0xbb; audio->g_audio_cur[2] = 0;
  } else if (HBYTE(setup->wValue) == AUDIO_MUTE_CONTROL) {
    audio->g_audio_cur[0] = board_playback_muted();
  } else {
    uint16_t value = (uint16_t)board_playback_volume();
    audio->g_audio_cur[0] = value; audio->g_audio_cur[1] = value >> 8;
  }
  usbd_ctrl_send(dev, audio->g_audio_cur, setup->wLength);
}

/**
  * @brief  usb audio request set cur
  * @param  udev: usb device core handler type
  * @param  setup: setup class
  * @retval none
  */
static void audio_req_set_cur(void *udev, usb_setup_type *setup)
{
  usbd_core_type *dev = udev;
  usb_audio_type *audio = dev->class_handler->pdata;
  audio->audio_cmd = AUDIO_REQ_SET_CUR;
  audio->audio_cmd_len = setup->wLength;
  audio->request_no = setup->bmRequestType == 0x22 ? AUDIO_FREQ_SET_CONTROL : HBYTE(setup->wValue);
  usbd_ctrl_recv(dev, audio->g_audio_cur, setup->wLength);
}

/**
  * @brief  usb audio request get min
  * @param  udev: usb device core handler type
  * @param  setup: setup class
  * @retval none
  */
static void audio_req_get_min(void *udev, usb_setup_type *setup)
{
  usbd_core_type *dev = udev;
  usb_audio_type *audio = dev->class_handler->pdata;
  uint16_t value = (uint16_t)(PLAYBACK_VOLUME_MIN_Q8);
  audio->g_audio_cur[0] = value; audio->g_audio_cur[1] = value >> 8;
  usbd_ctrl_send(dev, audio->g_audio_cur, setup->wLength);
}

/**
  * @brief  usb audio request get max
  * @param  udev: usb device core handler type
  * @param  setup: setup class
  * @retval none
  */
static void audio_req_get_max(void *udev, usb_setup_type *setup)
{
  usbd_core_type *dev = udev;
  usb_audio_type *audio = dev->class_handler->pdata;
  uint16_t value = (uint16_t)(PLAYBACK_VOLUME_MAX_Q8);
  audio->g_audio_cur[0] = value; audio->g_audio_cur[1] = value >> 8;
  usbd_ctrl_send(dev, audio->g_audio_cur, setup->wLength);
}

/**
  * @brief  usb audio request get res
  * @param  udev: usb device core handler type
  * @param  setup: setup class
  * @retval none
  */
static void audio_req_get_res(void *udev, usb_setup_type *setup)
{
  usbd_core_type *dev = udev;
  usb_audio_type *audio = dev->class_handler->pdata;
  uint16_t value = (uint16_t)(PLAYBACK_VOLUME_STEP_Q8);
  audio->g_audio_cur[0] = value; audio->g_audio_cur[1] = value >> 8;
  usbd_ctrl_send(dev, audio->g_audio_cur, setup->wLength);
}

/**
  * @brief  usb audio set interface
  * @param  udev: usb device core handler type
  * @param  setup: setup class
  * @retval none
  */
static void audio_set_interface(void *udev, usb_setup_type *setup)
{
  usbd_core_type *pudev = (usbd_core_type *)udev;
  usb_audio_type *paudio = (usb_audio_type *)pudev->class_handler->pdata;
  uint16_t packet = pudev->speed == USB_HIGH_SPEED ? AUDIO_HS_MAXPACKET_SIZE : AUDIO_MIC_IN_MAXPACKET_SIZE;
  if (setup->wIndex == AUDIO_SPK_INTERFACE_NUMBER) {
    if (paudio->spk_alt_setting) {
      stop_speaker_endpoint(pudev);
      usbd_ept_close(pudev, USBD_AUDIO_FEEDBACK_EPT);
      usbd_flush_tx_fifo(pudev, USBD_AUDIO_FEEDBACK_EPT);
    }
    paudio->spk_alt_setting = setup->wValue;
    audio_codec_spk_alt_setting(setup->wValue);
    if (setup->wValue) {
      usbd_ept_open(pudev, USBD_AUDIO_SPK_OUT_EPT, EPT_ISO_TYPE, packet);
      usbd_ept_open(pudev, USBD_AUDIO_FEEDBACK_EPT, EPT_ISO_TYPE, AUDIO_FEEDBACK_MAXPACKET_SIZE);
      usbd_ept_recv(pudev, USBD_AUDIO_SPK_OUT_EPT, paudio->audio_spk_data, packet);
      uint32_t len = audio_codec_spk_feedback(paudio->audio_feed_back);
      usbd_ept_send(pudev, USBD_AUDIO_FEEDBACK_EPT, paudio->audio_feed_back, len);
    }
  } else if (setup->wIndex == AUDIO_MIC_INTERFACE_NUMBER) {
    if (paudio->mic_alt_setting) {
      usbd_ept_close(pudev, USBD_AUDIO_MIC_IN_EPT);
      usbd_flush_tx_fifo(pudev, USBD_AUDIO_MIC_IN_EPT);
    }
    paudio->mic_alt_setting = setup->wValue;
    audio_codec_mic_alt_setting(setup->wValue);
    if (setup->wValue) {
      usbd_ept_open(pudev, USBD_AUDIO_MIC_IN_EPT, EPT_ISO_TYPE, packet);
      uint32_t len = audio_codec_mic_get_data(paudio->audio_mic_data);
      usbd_ept_send(pudev, USBD_AUDIO_MIC_IN_EPT, paudio->audio_mic_data, len);
    }
  }
}


/**
  * @brief  usb audio get interface
  * @param  udev: usb device core handler type
  * @param  setup: setup class
  * @retval none
  */
static void audio_get_interface(void *udev, usb_setup_type *setup)
{
  usbd_core_type *pudev = (usbd_core_type *)udev;
  usb_audio_type *paudio = (usb_audio_type *)pudev->class_handler->pdata;
  if(LBYTE(setup->wIndex) == AUDIO_SPK_INTERFACE_NUMBER)
  {
    usbd_ctrl_send(pudev, (uint8_t *)&paudio->spk_alt_setting, 1);
  }
  else if(LBYTE(setup->wIndex) == AUDIO_MIC_INTERFACE_NUMBER)
  {
    usbd_ctrl_send(pudev, (uint8_t *)&paudio->mic_alt_setting, 1);
  }
  else
  {
    usbd_ctrl_unsupport(pudev);
  }
}


/**
  * @}
  */

/**
  * @}
  */

/**
  * @}
  */
