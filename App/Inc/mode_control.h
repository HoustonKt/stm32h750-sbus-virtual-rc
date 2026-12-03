#ifndef MODE_CONTROL_H
#define MODE_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t changed_at;
    bool raw;
    bool stable;
} ModeKey;

typedef enum { LED_JOYSTICK, LED_VIRTUAL_RC, LED_SIGNAL_LOST } LedPattern;

typedef struct {
    uint32_t started_at;
    LedPattern pattern;
} ModeLed;

void ModeKey_Init(ModeKey *key, bool pressed, uint32_t now);
bool ModeKey_Update(ModeKey *key, bool pressed, uint32_t now);
bool ModeLed_Update(ModeLed *led, LedPattern pattern, uint32_t now);

#endif
