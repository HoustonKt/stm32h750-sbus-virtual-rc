#include "mode_control.h"

void ModeKey_Init(ModeKey *key, bool pressed, uint32_t now)
{
    *key = (ModeKey){.changed_at = now, .raw = pressed, .stable = pressed};
}

bool ModeKey_Update(ModeKey *key, bool pressed, uint32_t now)
{
    // 只处理稳定的按下沿；一直按住只切换一次，释放也须消抖。
    if (pressed != key->raw) {
        key->raw = pressed;
        key->changed_at = now;
    }
    if (key->raw != key->stable && now - key->changed_at >= 25u) {
        key->stable = key->raw;
        return key->stable;
    }
    return false;
}

bool ModeLed_Update(ModeLed *led, LedPattern pattern, uint32_t now)
{
    if (pattern != led->pattern) {
        led->pattern = pattern;
        led->started_at = now;
    }
    if (pattern == LED_JOYSTICK) {
        return true;
    }
    const uint32_t half_period = pattern == LED_SIGNAL_LOST ? 100u : 500u;
    return ((now - led->started_at) / half_period & 1u) == 0u;
}
