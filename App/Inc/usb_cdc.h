#ifndef USB_CDC_H
#define USB_CDC_H

#include "usbd_core.h"
#include "vrc.h"

extern USBD_ClassTypeDef usb_cdc_class;

void UsbCdc_Send(const uint8_t packet[VRC_PACKET_SIZE]);

#endif
