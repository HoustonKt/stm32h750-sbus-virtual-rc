#include "usb_joystick.h"
#include "usb_device.h"
#include "usbd_core.h"
#include "usbd_ctlreq.h"
#include "usbd_ioreq.h"

enum {
    HID_DESCRIPTOR = 0x21, REPORT_DESCRIPTOR = 0x22,
    HID_GET_REPORT = 0x01, HID_GET_IDLE = 0x02, HID_SET_IDLE = 0x0A,
    HID_IN_EP = 0x81, HID_INTERVAL_MS = 1, HID_CONFIG_SIZE = 34,
};

// Full Speed PIO 按字访问 FIFO，描述符尾部按需保留填充。
_Alignas(4) static const uint8_t report_descriptor[] = {
    0x05, 0x01,              // Generic Desktop
    0x09, 0x04,              // Joystick
    0xA1, 0x01,              // Application collection
    0x09, 0x30,              // X
    0x09, 0x31,              // Y
    0x09, 0x32,              // Z
    0x09, 0x35,              // Rz
    0x09, 0x33,              // Rx
    0x09, 0x34,              // Ry
    0x16, 0x00, 0x80,        // Logical minimum -32768
    0x26, 0xFF, 0x7F,        // Logical maximum 32767
    0x75, 0x10, 0x95, AXIS_COUNT,
    0x81, 0x02,              // Input(Data, Variable, Absolute)
    0x05, 0x09,              // Button
    0x19, 0x01, 0x29, BUTTON_COUNT,
    0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, BUTTON_COUNT,
    0x81, 0x02,
    0xC0,
    0x00, 0x00, 0x00,
};

enum { REPORT_DESCRIPTOR_SIZE = sizeof(report_descriptor) - 3u };
_Static_assert(AXIS_COUNT == 6u && BUTTON_COUNT == 32u && JOYSTICK_REPORT_SIZE == 16u,
               "Update HID usages and size when changing the report schema");

#define HID_DESCRIPTOR_BYTES \
    9, HID_DESCRIPTOR, 0x11, 0x01, 0, 1, REPORT_DESCRIPTOR, REPORT_DESCRIPTOR_SIZE, 0

_Alignas(4) static const uint8_t hid_descriptor[12] = { HID_DESCRIPTOR_BYTES };
_Alignas(4) static uint8_t config_descriptor[36] = {
    9, USB_DESC_TYPE_CONFIGURATION, HID_CONFIG_SIZE, 0, 1, 1, 0,
    0x80u | (USBD_SELF_POWERED ? 0x40u : 0u), USBD_MAX_POWER,
    9, USB_DESC_TYPE_INTERFACE, 0, 0, 1, 0x03, 0, 0, 0,
    HID_DESCRIPTOR_BYTES,
    7, USB_DESC_TYPE_ENDPOINT, HID_IN_EP, USBD_EP_TYPE_INTR,
    JOYSTICK_REPORT_SIZE, 0, HID_INTERVAL_MS
};

_Alignas(4) static uint8_t latest_report[JOYSTICK_REPORT_SIZE];
_Alignas(4) static uint8_t tx_report[JOYSTICK_REPORT_SIZE];
_Alignas(4) static uint8_t control_report[JOYSTICK_REPORT_SIZE];
_Alignas(4) static uint8_t control_value[4];

static volatile bool sending;
static uint8_t idle_rate;

static uint8_t *get_config(uint16_t *length)
{
    *length = HID_CONFIG_SIZE;
    return config_descriptor;
}

static uint8_t open_joystick(USBD_HandleTypeDef *device, uint8_t configuration)
{
    (void)configuration;
    idle_rate = 0u;
    sending = false;
    const USBD_StatusTypeDef result = USBD_LL_OpenEP(device, HID_IN_EP, USBD_EP_TYPE_INTR, JOYSTICK_REPORT_SIZE);
    device->ep_in[HID_IN_EP & 0x0Fu].is_used = result == USBD_OK;
    return (uint8_t)result;
}

static uint8_t close_joystick(USBD_HandleTypeDef *device, uint8_t configuration)
{
    (void)configuration;
    sending = false;
    if (device->ep_in[HID_IN_EP & 0x0Fu].is_used == 0u) {
        return USBD_OK;
    }
    device->ep_in[HID_IN_EP & 0x0Fu].is_used = 0u;
    return (uint8_t)USBD_LL_CloseEP(device, HID_IN_EP);
}

static uint8_t control_send(USBD_HandleTypeDef *device, const USBD_SetupReqTypedef *request,
                            const uint8_t *data, uint16_t length)
{
    return (uint8_t)USBD_CtlSendData(device, (uint8_t *)data, MIN(length, request->wLength));
}

static uint8_t setup_joystick(USBD_HandleTypeDef *device, USBD_SetupReqTypedef *request)
{
    if (request->bmRequest == 0x81u && request->wIndex == 0u) {
        if (request->bRequest == USB_REQ_GET_DESCRIPTOR && request->wValue == (REPORT_DESCRIPTOR << 8)) {
            return control_send(device, request, report_descriptor, REPORT_DESCRIPTOR_SIZE);
        }
        if (request->bRequest == USB_REQ_GET_DESCRIPTOR && request->wValue == (HID_DESCRIPTOR << 8)) {
            return control_send(device, request, hid_descriptor, 9u);
        }
    }

    if (device->dev_state == USBD_STATE_CONFIGURED && request->wIndex == 0u) {
        if (request->bmRequest == 0xA1u && request->bRequest == HID_GET_REPORT && request->wValue == 0x0100u) {
            memcpy(control_report, latest_report, sizeof(control_report));
            return control_send(device, request, control_report, sizeof(control_report));
        }
        if (request->bmRequest == 0xA1u && request->bRequest == HID_GET_IDLE && request->wValue == 0u) {
            control_value[0] = idle_rate;
            return control_send(device, request, control_value, 1u);
        }
        if (request->bmRequest == 0x21u && request->bRequest == HID_SET_IDLE &&
            LOBYTE(request->wValue) == 0u && request->wLength == 0u) {
            idle_rate = HIBYTE(request->wValue); // 正常输入仍按 10 ms 刷新
            return USBD_OK;
        }
        if (request->bmRequest == 0x81u && request->wValue == 0u) {
            control_value[0] = 0u;
            control_value[1] = 0u;
            if (request->bRequest == USB_REQ_GET_INTERFACE) {
                return control_send(device, request, control_value, 1u);
            }
            if (request->bRequest == USB_REQ_GET_STATUS) {
                return control_send(device, request, control_value, 2u);
            }
        }
        if (request->bmRequest == 0x01u && request->bRequest == USB_REQ_SET_INTERFACE &&
            request->wValue == 0u && request->wLength == 0u) {
            return USBD_OK;
        }
    }
    if (request->bmRequest == 0x02u && request->bRequest == USB_REQ_CLEAR_FEATURE &&
        request->wIndex == HID_IN_EP && request->wValue == USB_FEATURE_EP_HALT) {
        // 标准请求已由 USB 核清除 STALL 并发送 ACK。准备接收下次报告。
        (void)USBD_LL_FlushEP(device, HID_IN_EP);
        sending = false;
        return USBD_OK;
    }

    USBD_CtlError(device, request);
    return USBD_FAIL;
}

static uint8_t joystick_data_in(USBD_HandleTypeDef *device, uint8_t endpoint)
{
    (void)device;
    if (endpoint == (HID_IN_EP & 0x0Fu)) {
        sending = false;
    }
    return USBD_OK;
}

USBD_ClassTypeDef usb_joystick_class = {
    .Init = open_joystick,
    .DeInit = close_joystick,
    .Setup = setup_joystick,
    .DataIn = joystick_data_in,
    .GetFSConfigDescriptor = get_config,
};

void UsbJoystick_ResetReports(void)
{
    sending = false;
    memset(tx_report, 0, sizeof(tx_report));
    memset(control_report, 0, sizeof(control_report));
    JoystickState safe;
    Controller_Safe(&safe);
    Controller_Encode(latest_report, &safe);
}

void UsbJoystick_Send(const uint8_t report[JOYSTICK_REPORT_SIZE])
{
    // USB IRQ 会改变端点状态。若端点忙，只更新最新输入，不排队。
    const uint32_t previous_mask = __get_PRIMASK();
    __disable_irq();
    memcpy(latest_report, report, JOYSTICK_REPORT_SIZE);
    if (usb_device.dev_state == USBD_STATE_CONFIGURED && !sending) {
        memcpy(tx_report, report, JOYSTICK_REPORT_SIZE);
        sending = USBD_LL_Transmit(&usb_device, HID_IN_EP, tx_report, sizeof(tx_report)) == USBD_OK;
    }
    __set_PRIMASK(previous_mask);
}
