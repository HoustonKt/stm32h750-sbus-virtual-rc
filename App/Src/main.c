#include "board.h"
#include "controller.h"
#include "mode_control.h"
#include "stm32h7xx_hal.h"
#include "usb_device.h"
#include "usb_joystick.h"
#if !JOYSTICK_DEMO
#include "usb_cdc.h"
#endif

// Keil Watch 窗口中可查看初始化失败步骤和 SBUS 原始通道、计数器。
volatile uint32_t g_init_error;
#if !JOYSTICK_DEMO
volatile SbusSample g_sbus_diagnostic;
#endif

static void fatal(uint32_t step)
{
    g_init_error = step;
    for (;;) {
        __WFI();
    }
}

int main(void)
{
    if (HAL_Init() != HAL_OK) {
        fatal(1u);
    }
    if (!Board_ClockInit()) {
        fatal(2u);
    }
    if (!UsbDevice_Start(USB_MODE_JOYSTICK)) {
        fatal(4u);
    }

    const uint32_t started = HAL_GetTick();
    uint32_t last_report = started - JOYSTICK_PERIOD_MS;
#if JOYSTICK_DEMO
    for (;;) {
        const uint32_t now = HAL_GetTick();
        if (now - last_report >= JOYSTICK_PERIOD_MS) {
            last_report = now;
            JoystickState state;
            Controller_Demo(&state, now - started);
            uint8_t report[JOYSTICK_REPORT_SIZE];
            Controller_Encode(report, &state);
            UsbJoystick_Send(report);
        }
        __WFI();
    }
#else
    Board_ControlsInit();
    if (!Board_SbusInit()) {
        fatal(3u);
    }
    ModeKey key;
    ModeKey_Init(&key, Board_KeyPressed(), started);
    ModeLed led = {.started_at = started, .pattern = LED_JOYSTICK};
    UsbMode mode = USB_MODE_JOYSTICK;
    bool attached = true;
    uint32_t detached_at = 0u;
    uint32_t last_service = started - 1u;
    uint32_t last_sequence = 0u;
    for (;;) {
        const uint32_t now = HAL_GetTick();
        if (now == last_service) {
            __WFI();
            continue;
        }
        last_service = now;

        SbusSample sample;
        SbusRawFrame raw;
        Board_SbusSnapshot(&sample, &raw);
        g_sbus_diagnostic = sample;
        const bool new_frame = raw.available && raw.sequence != last_sequence;
        last_sequence = raw.sequence; // 即使当前无 CDC 主机，也不保留待发旧帧。

        if (ModeKey_Update(&key, Board_KeyPressed(), now)) {
            mode = mode == USB_MODE_JOYSTICK ? USB_MODE_VIRTUAL_RC : USB_MODE_JOYSTICK;
            Controller_Reset();
            if (attached) {
                UsbDevice_Detach();
                detached_at = HAL_GetTick();
                attached = false;
            }
        } else if (!attached && now - detached_at >= USB_MODE_DETACH_MS) {
            if (!UsbDevice_Start(mode)) {
                fatal(4u);
            }
            attached = true;
        }

        LedPattern pattern = mode == USB_MODE_JOYSTICK ? LED_JOYSTICK : LED_VIRTUAL_RC;
        if (sample.status != SBUS_OK) {
            pattern = LED_SIGNAL_LOST;
        }
        Board_SetLed(ModeLed_Update(&led, pattern, now));
        if (attached && mode == USB_MODE_JOYSTICK && now - last_report >= JOYSTICK_PERIOD_MS) {
            last_report = now;
            JoystickState state;
            Controller_Map(&state, &sample);
            uint8_t report[JOYSTICK_REPORT_SIZE];
            Controller_Encode(report, &state);
            UsbJoystick_Send(report);
        } else if (attached && mode == USB_MODE_VIRTUAL_RC && new_frame) {
            uint8_t packet[VRC_PACKET_SIZE];
            Vrc_Encode(packet, &raw);
            UsbCdc_Send(packet);
        }
    }
#endif
}
