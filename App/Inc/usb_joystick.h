#ifndef USB_JOYSTICK_H
#define USB_JOYSTICK_H

#include "controller.h"
#include "usbd_core.h"

extern USBD_ClassTypeDef usb_joystick_class;

void UsbJoystick_ResetReports(void);
void UsbJoystick_Send(const uint8_t report[JOYSTICK_REPORT_SIZE]);

#endif
