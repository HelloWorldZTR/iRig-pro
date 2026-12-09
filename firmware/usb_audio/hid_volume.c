/* HID interface dispatch and endpoint lifecycle follow Artery's BSD-3-Clause
 * middlewares/usbd_class/audio_hid example. The USB transport remains the
 * official library; this input-only Consumer Control function is board code. */
#include "hid_volume.h"
#include "board.h"
#include "volume_keys.h"

static uint8_t report_descriptor[] = {
    0x05,0x0c,             /* Usage Page (Consumer) */
    0x09,0x01,0xa1,0x01,   /* Usage Consumer Control; Application collection */
    0x15,0x00,0x25,0x01,   /* Logical 0..1 */
    0x09,0xe9,0x09,0xea,   /* Volume Increment / Decrement */
    0x75,0x01,0x95,0x02,0x81,0x02, /* Two variable input bits */
    0x75,0x06,0x95,0x01,0x81,0x03, /* Six padding bits */
    0xc0
};
_Static_assert(sizeof(report_descriptor) == HID_VOLUME_REPORT_SIZE, "HID report length");
static uint8_t hid_descriptor[] = { HID_VOLUME_DESCRIPTOR_BYTES };
static volume_keys keys;
static bool active, busy, initial_report;
static uint8_t idle_rate, tx_report, last_sent, control_reply;
static uint32_t last_cycle, now_ms, last_send_ms;

void hid_volume_reset(void)
{
    active = busy = false;
    initial_report = true;
    idle_rate = tx_report = last_sent = 0;
    now_ms = last_send_ms = 0;
    last_cycle = DWT->CYCCNT;
    volume_keys_reset(&keys);
}
void hid_volume_open(usbd_core_type *dev)
{
    hid_volume_reset();
    usbd_ept_open(dev, HID_VOLUME_ENDPOINT, EPT_INT_TYPE, 1);
    active = true;
}
void hid_volume_close(usbd_core_type *dev)
{
    if (active) {
        usbd_ept_close(dev, HID_VOLUME_ENDPOINT);
        usbd_flush_tx_fifo(dev, HID_VOLUME_ENDPOINT);
    }
    hid_volume_reset();
}
void hid_volume_sent(void) { busy = false; }
void hid_volume_sof(usbd_core_type *dev)
{
    if (!active || dev->conn_state != USB_CONN_STATE_CONFIGURED) return;
    uint32_t cycles = DWT->CYCCNT;
    uint32_t elapsed = (uint32_t)(cycles - last_cycle) / (system_core_clock / 1000);
    if (!elapsed) return;
    last_cycle += elapsed * (system_core_clock / 1000);
    now_ms += elapsed;
    uint8_t raw = (!(GPIOA->idt & GPIO_PINS_3) ? 1 : 0) |
                  (!(GPIOA->idt & GPIO_PINS_2) ? 2 : 0);
    uint8_t report = volume_keys_update(&keys, raw, now_ms);
    bool periodic = idle_rate && (uint32_t)(now_ms - last_send_ms) >= idle_rate * 4u;
    if (busy || (!initial_report && report == last_sent && !periodic)) return;
    /* Never alter a buffer while the official USB driver is transmitting it.
     * A release observed while busy is sent on the next SOF after completion. */
    tx_report = report;
    if (report != last_sent) {
        if (report & 2) playback_debug[9]++;
        if (report & 1) playback_debug[10]++;
    }
    last_sent = report;
    last_send_ms = now_ms;
    initial_report = false;
    busy = true;
    usbd_ept_send(dev, HID_VOLUME_ENDPOINT, &tx_report, 1);
}
void hid_volume_setup(usbd_core_type *dev, usb_setup_type *s)
{
    if (s->bmRequestType == 0x81 && s->bRequest == USB_STD_REQ_GET_DESCRIPTOR && s->wLength) {
        if (s->wValue == 0x2200) {
            usbd_ctrl_send(dev, report_descriptor, MIN(s->wLength, sizeof(report_descriptor)));
            return;
        }
        if (s->wValue == 0x2100) {
            usbd_ctrl_send(dev, hid_descriptor, MIN(s->wLength, sizeof(hid_descriptor)));
            return;
        }
    }
    if (s->bmRequestType == 0xa1 && s->bRequest == 1 && s->wValue == 0x0100 && s->wLength == 1) {
        control_reply = keys.report; /* GET_REPORT: Input, report ID 0. */
        usbd_ctrl_send(dev, &control_reply, 1);
        return;
    }
    if (s->bmRequestType == 0xa1 && s->bRequest == 2 && !s->wValue && s->wLength == 1) {
        control_reply = idle_rate;
        usbd_ctrl_send(dev, &control_reply, 1);
        return;
    }
    if (s->bmRequestType == 0x21 && s->bRequest == 0x0a && !(s->wValue & 0xff) && !s->wLength) {
        idle_rate = s->wValue >> 8;
        last_send_ms = now_ms;
        usbd_ctrl_send_status(dev);
        return;
    }
    if (s->bmRequestType == 0x81 && s->bRequest == USB_STD_REQ_GET_INTERFACE && !s->wValue && s->wLength == 1) {
        control_reply = 0;
        usbd_ctrl_send(dev, &control_reply, 1);
        return;
    }
    if (s->bmRequestType == 0x01 && s->bRequest == USB_STD_REQ_SET_INTERFACE && !s->wValue && !s->wLength) {
        usbd_ctrl_send_status(dev);
        return;
    }
    /* No Boot protocol, output reports or feature reports are advertised. */
    usbd_ctrl_unsupport(dev);
}
