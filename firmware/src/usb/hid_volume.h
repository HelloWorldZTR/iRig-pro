#pragma once
#include "usbd_core.h"
#define HID_VOLUME_INTERFACE 3u
#define HID_VOLUME_ENDPOINT 0x84u
#define HID_VOLUME_REPORT_SIZE 27u
#define HID_VOLUME_CONFIG_SIZE 25u
#define HID_VOLUME_DESCRIPTOR_BYTES \
    9, 0x21, 0x11, 0x01, 0, 1, 0x22, HID_VOLUME_REPORT_SIZE, 0
#define HID_VOLUME_CONFIGURATION(interval) \
    9, 4, HID_VOLUME_INTERFACE, 0, 1, 3, 0, 0, 0, \
    HID_VOLUME_DESCRIPTOR_BYTES, \
    7, 5, HID_VOLUME_ENDPOINT, 3, 1, 0, interval

void hid_volume_open(usbd_core_type *dev);
void hid_volume_close(usbd_core_type *dev);
void hid_volume_reset(void);
void hid_volume_sof(usbd_core_type *dev);
void hid_volume_sent(void);
void hid_volume_setup(usbd_core_type *dev, usb_setup_type *setup);
