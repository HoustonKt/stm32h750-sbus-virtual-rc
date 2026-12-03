#ifndef USB_DEVICE_H
#define USB_DEVICE_H

#include "usbd_core.h"

typedef enum { USB_MODE_JOYSTICK, USB_MODE_VIRTUAL_RC } UsbMode;

#define USB_MODE_DETACH_MS 350u

extern USBD_HandleTypeDef usb_device;

bool UsbDevice_Start(UsbMode mode);
void UsbDevice_Detach(void);

#endif
