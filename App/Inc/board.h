#ifndef BOARD_H
#define BOARD_H

#include "sbus.h"

#ifndef JOYSTICK_DEMO
#define JOYSTICK_DEMO 0
#endif

// DRG ST-5 板的 USB-C VBUS 进入 5 V 电源网，PA9 是 J3 上的 USART1_TX。
#define USB_SELF_POWERED 0

bool Board_ClockInit(void);
#if !JOYSTICK_DEMO
void Board_ControlsInit(void);
bool Board_KeyPressed(void);
void Board_SetLed(bool lit);
bool Board_SbusInit(void);
void Board_SbusSnapshot(SbusSample *sample, SbusRawFrame *frame);
#endif

#endif
