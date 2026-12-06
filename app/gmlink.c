/* SPDX-License-Identifier: GPL-3.0-only */
#include "gmlink.h"

uint32_t gmlink_poll(gmlink_t *s, uint32_t usb_link, uint32_t usb_session, int usb_up, int ble_connected)
{
    uint32_t lost = 0;
    uint8_t up = (uint8_t)(usb_up != 0);
    uint8_t ble = (uint8_t)(ble_connected != 0);
    if (s->seen) {
        if (usb_link != s->link || usb_session != s->session || (s->up && !up))
            lost |= 1u << 0;                   /* PORT_USB */
        if (s->ble && !ble)
            lost |= 1u << 1;                   /* PORT_BLE */
    }
    s->link = usb_link;
    s->session = usb_session;
    s->up = up;
    s->ble = ble;
    s->seen = 1;
    return lost;
}
