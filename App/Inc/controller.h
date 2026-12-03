#ifndef CONTROLLER_H
#define CONTROLLER_H

#include "sbus.h"

#define AXIS_COUNT 6u
#define BUTTON_COUNT 32u
#define JOYSTICK_REPORT_SIZE (2u * AXIS_COUNT + BUTTON_COUNT / 8u)
#define JOYSTICK_PERIOD_MS 10u

typedef struct {
    int16_t axes[AXIS_COUNT];
    uint32_t buttons;
} JoystickState;

void Controller_Safe(JoystickState *state);
void Controller_Reset(void);
void Controller_Map(JoystickState *state, const SbusSample *sample);
void Controller_Demo(JoystickState *state, uint32_t now_ms);
void Controller_Encode(uint8_t report[JOYSTICK_REPORT_SIZE], const JoystickState *state);

#endif
