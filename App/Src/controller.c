#include "controller.h"

typedef struct {
    uint8_t channel;                  // 1～10；填 0 停用
    uint16_t min, center, max;        // SBUS 原始值
    bool reverse;
} AxisConfig;

typedef struct {
    uint8_t channel;
    uint8_t positions;
    uint16_t threshold[5];            // 只使用 positions - 1 个值，按升序填写
    uint16_t hysteresis;
    bool reverse;
} SwitchConfig;

typedef struct {
    uint8_t primary, secondary;       // 拨杆表索引；secondary 为 NO_SWITCH 时用单拨杆
    uint8_t first_button;             // 1～32；连续按钮中始终只置位当前档
    uint8_t enabled_positions;        // 置位对应档；填 0 表示该档不输出按钮
} ButtonConfig;

enum { NO_SWITCH = 255u };

// 按报告顺序填写：X 横滚、Y 俯仰、Z 油门、Rz 偏航、Rx、Ry。
static const AxisConfig axes[AXIS_COUNT] = {
    {1, 172, 992, 1811, false},
    {2, 172, 992, 1811, false},
    {3, 172, 992, 1811, false},
    {4, 172, 992, 1811, false},
    {9, 172, 992, 1811, false},
    {10, 172, 992, 1811, false},
};

static const SwitchConfig switches[] = {
    {5, 2, {992},       25, false},
    {6, 3, {600, 1400}, 25, false},
    {7, 2, {992},       25, false},
    {8, 3, {600, 1400}, 25, false},
};

static const ButtonConfig buttons[] = {
    {0, NO_SWITCH, 1, 0x03u},          // CH5 → 按钮 1～2
    {1, NO_SWITCH, 3, 0x07u},          // CH6 → 按钮 3～5
    {2, 3,         6, 0x3Fu},          // CH7 档 × 3 + CH8 档 → 按钮 6～11
};

#define SWITCH_COUNT (sizeof(switches) / sizeof(switches[0]))
static int8_t switch_position[SWITCH_COUNT];
static bool has_switch_history;

void Controller_Reset(void)
{
    has_switch_history = false;
}

void Controller_Safe(JoystickState *state)
{
    *state = (JoystickState){0};
    state->axes[2] = INT16_MIN;        // HID 逻辑最小值始终作为失联油门
}

static int16_t scale_axis(const AxisConfig *axis, uint16_t raw)
{
    if (raw < axis->min) {
        raw = axis->min;
    } else if (raw > axis->max) {
        raw = axis->max;
    }
    int32_t value;
    if (raw < axis->center) {
        const int32_t limit = axis->reverse ? INT16_MAX : INT16_MIN;
        value = (int32_t)(axis->center - raw) * limit / (axis->center - axis->min);
    } else {
        const int32_t limit = axis->reverse ? INT16_MIN : INT16_MAX;
        value = (int32_t)(raw - axis->center) * limit / (axis->max - axis->center);
    }
    return (int16_t)value;
}

static uint8_t read_switch(const SwitchConfig *config, uint16_t raw, int8_t previous)
{
    uint8_t position = previous < 0 ? 0u : (uint8_t)previous;
    const int32_t hysteresis = previous < 0 ? 0 : config->hysteresis;
    while (position + 1u < config->positions &&
           raw >= (int32_t)config->threshold[position] + hysteresis) {
        ++position;
    }
    while (position > 0u &&
           raw < (int32_t)config->threshold[position - 1u] - hysteresis) {
        --position;
    }
    return position;
}

static uint8_t mapped_position(uint8_t index)
{
    const uint8_t position = (uint8_t)switch_position[index];
    return switches[index].reverse ? switches[index].positions - 1u - position : position;
}

void Controller_Map(JoystickState *state, const SbusSample *sample)
{
    Controller_Safe(state);
    if (sample->status != SBUS_OK) {
        Controller_Reset();
        return;
    }

    for (unsigned i = 0u; i < AXIS_COUNT; ++i) {
        const AxisConfig *axis = &axes[i];
        if (axis->channel >= 1u && axis->channel <= SBUS_CHANNELS &&
            axis->min < axis->center && axis->center < axis->max && axis->max < 2048u) {
            state->axes[i] = scale_axis(axis, sample->channels[axis->channel - 1u]);
        }
    }
    for (unsigned i = 0u; i < SWITCH_COUNT; ++i) {
        const SwitchConfig *config = &switches[i];
        if (config->channel < 1u || config->channel > SBUS_CHANNELS ||
            config->positions < 2u || config->positions > 6u) {
            switch_position[i] = -1;
            continue;
        }
        const uint16_t raw = sample->channels[config->channel - 1u];
        switch_position[i] = (int8_t)read_switch(config, raw, has_switch_history ? switch_position[i] : -1);
    }
    has_switch_history = true;

    for (unsigned i = 0u; i < sizeof(buttons) / sizeof(buttons[0]); ++i) {
        const ButtonConfig *config = &buttons[i];
        if (config->primary >= SWITCH_COUNT || switch_position[config->primary] < 0 ||
            config->first_button < 1u || config->first_button > BUTTON_COUNT) {
            continue;
        }
        unsigned position = mapped_position(config->primary);
        if (config->secondary != NO_SWITCH) {
            if (config->secondary >= SWITCH_COUNT || switch_position[config->secondary] < 0) {
                continue;
            }
            position = position * switches[config->secondary].positions + mapped_position(config->secondary);
        }
        const unsigned button = (unsigned)config->first_button - 1u + position;
        if (button < BUTTON_COUNT && position < 8u && (config->enabled_positions & (1u << position)) != 0u) {
            state->buttons |= UINT32_C(1) << button;
        }
    }
}

void Controller_Demo(JoystickState *state, uint32_t now_ms)
{
    // 先等待 3 秒，再循环逐轴扫动，之后顺序按放 32 个按钮。
    Controller_Safe(state);
    if (now_ms < 3000u) {
        return;
    }
    const uint32_t axes_ms = AXIS_COUNT * 3000u;
    const uint32_t phase = (now_ms - 3000u) % (axes_ms + BUTTON_COUNT * 500u);
    if (phase < axes_ms) {
        const unsigned axis = phase / 3000u;
        const uint32_t part = phase % 3000u;
        if (part < 500u) {
            state->axes[axis] = INT16_MIN;
        } else if (part < 2500u) {
            state->axes[axis] = (int16_t)(-32768 + (int32_t)((part - 500u) * 65535u / 2000u));
        } else {
            state->axes[axis] = INT16_MAX;
        }
    } else if ((phase - axes_ms) % 500u < 250u) {
        const unsigned button = (phase - axes_ms) / 500u;
        state->buttons = UINT32_C(1) << button;
    }
}

void Controller_Encode(uint8_t report[JOYSTICK_REPORT_SIZE], const JoystickState *state)
{
    for (unsigned i = 0u; i < AXIS_COUNT; ++i) {
        const uint16_t bits = (uint16_t)state->axes[i];
        report[2u * i] = (uint8_t)bits;
        report[2u * i + 1u] = (uint8_t)(bits >> 8u);
    }
    for (unsigned i = 0u; i < BUTTON_COUNT / 8u; ++i) {
        report[2u * AXIS_COUNT + i] = (uint8_t)(state->buttons >> (8u * i));
    }
}
