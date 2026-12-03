#include "usb_cdc.h"
#include "usb_device.h"
#include "usbd_ctlreq.h"
#include "usbd_ioreq.h"

enum {
    CDC_IN = 0x81, CDC_OUT = 0x01, CDC_NOTIFY = 0x82,
    CDC_BULK_SIZE = 64, CDC_NOTIFY_SIZE = 16, CDC_CONFIGURATION_SIZE = 67,
    SET_LINE_CODING = 0x20, GET_LINE_CODING = 0x21, SET_CONTROL_LINE_STATE = 0x22,
};

_Alignas(4) static uint8_t cdc_config_descriptor[68] = {
    9, 0x02, CDC_CONFIGURATION_SIZE, 0, 2, 1, 0, 0x80, USBD_MAX_POWER,
    9, 0x04, 0, 0, 1, 0x02, 0x02, 0x01, 0,     // ACM 控制接口
    5, 0x24, 0x00, 0x10, 0x01,                  // CDC 1.10 Header
    5, 0x24, 0x01, 0x00, 0x01,                  // Call Management
    4, 0x24, 0x02, 0x02,                        // ACM 控制线与线路编码
    5, 0x24, 0x06, 0x00, 0x01,                  // Union：控制接口 0，数据接口 1
    7, 0x05, CDC_NOTIFY, USBD_EP_TYPE_INTR, CDC_NOTIFY_SIZE, 0, 16,
    9, 0x04, 1, 0, 2, 0x0A, 0, 0, 0,            // CDC 数据接口
    7, 0x05, CDC_OUT, USBD_EP_TYPE_BULK, CDC_BULK_SIZE, 0, 0,
    7, 0x05, CDC_IN, USBD_EP_TYPE_BULK, CDC_BULK_SIZE, 0, 0,
};

_Alignas(4) static uint8_t tx_packet[VRC_PACKET_SIZE];
_Alignas(4) static uint8_t rx_discard[CDC_BULK_SIZE];
_Alignas(4) static uint8_t control[8];
_Alignas(4) static uint8_t line_coding[8];
static bool line_coding_pending;
static volatile bool port_open;
static volatile bool tx_busy;

static uint8_t *get_configuration(uint16_t *length)
{
    *length = CDC_CONFIGURATION_SIZE;
    return cdc_config_descriptor;
}

static uint8_t cdc_close(USBD_HandleTypeDef *device, uint8_t configuration)
{
    (void)configuration;
    port_open = false;
    tx_busy = false;
    line_coding_pending = false;
    if (device->ep_in[CDC_IN & 0x0Fu].is_used) {
        (void)USBD_LL_CloseEP(device, CDC_IN);
        device->ep_in[CDC_IN & 0x0Fu].is_used = 0u;
    }
    if (device->ep_in[CDC_NOTIFY & 0x0Fu].is_used) {
        (void)USBD_LL_CloseEP(device, CDC_NOTIFY);
        device->ep_in[CDC_NOTIFY & 0x0Fu].is_used = 0u;
    }
    if (device->ep_out[CDC_OUT].is_used) {
        (void)USBD_LL_CloseEP(device, CDC_OUT);
        device->ep_out[CDC_OUT].is_used = 0u;
    }
    memset(tx_packet, 0, sizeof(tx_packet));
    return USBD_OK;
}

static uint8_t cdc_open(USBD_HandleTypeDef *device, uint8_t configuration)
{
    static const uint8_t default_coding[] = {0x00, 0xC2, 0x01, 0, 0, 0, 8}; // 115200 8N1
    memcpy(line_coding, default_coding, sizeof(default_coding));
    port_open = false;
    tx_busy = false;
    line_coding_pending = false;

    if (USBD_LL_OpenEP(device, CDC_IN, USBD_EP_TYPE_BULK, CDC_BULK_SIZE) == USBD_OK) {
        device->ep_in[CDC_IN & 0x0Fu].is_used = 1u;
    }
    if (USBD_LL_OpenEP(device, CDC_NOTIFY, USBD_EP_TYPE_INTR, CDC_NOTIFY_SIZE) == USBD_OK) {
        device->ep_in[CDC_NOTIFY & 0x0Fu].is_used = 1u;
    }
    if (USBD_LL_OpenEP(device, CDC_OUT, USBD_EP_TYPE_BULK, CDC_BULK_SIZE) == USBD_OK) {
        device->ep_out[CDC_OUT].is_used = 1u;
    }
    if (!device->ep_in[CDC_IN & 0x0Fu].is_used || !device->ep_in[CDC_NOTIFY & 0x0Fu].is_used ||
        !device->ep_out[CDC_OUT].is_used ||
        USBD_LL_PrepareReceive(device, CDC_OUT, rx_discard, sizeof(rx_discard)) != USBD_OK) {
        (void)cdc_close(device, configuration);
        return USBD_FAIL;
    }
    return USBD_OK;
}

static uint8_t cdc_setup(USBD_HandleTypeDef *device, USBD_SetupReqTypedef *req)
{
    line_coding_pending = false;
    if (device->dev_state == USBD_STATE_CONFIGURED && req->wIndex == 0u) {
        if (req->bmRequest == 0x21u && req->bRequest == SET_LINE_CODING &&
            req->wValue == 0u && req->wLength == 7u) {
            line_coding_pending = USBD_CtlPrepareRx(device, control, 7u) == USBD_OK;
            return line_coding_pending ? USBD_OK : USBD_FAIL;
        }
        if (req->bmRequest == 0xA1u && req->bRequest == GET_LINE_CODING &&
            req->wValue == 0u && req->wLength == 7u) {
            return (uint8_t)USBD_CtlSendData(device, line_coding, 7u);
        }
        if (req->bmRequest == 0x21u && req->bRequest == SET_CONTROL_LINE_STATE && req->wLength == 0u) {
            // Windows 打开虚拟串口后 DTR 为 1。USB 线路编码与物理 SBUS 无关。
            port_open = (req->wValue & 1u) != 0u;
            return USBD_OK;
        }
    }
    if (device->dev_state == USBD_STATE_CONFIGURED && req->wValue == 0u && req->wIndex < 2u) {
        if (req->bmRequest == 0x81u && req->bRequest == USB_REQ_GET_INTERFACE && req->wLength == 1u) {
            control[0] = 0u;
            return (uint8_t)USBD_CtlSendData(device, control, 1u);
        }
        if (req->bmRequest == 0x81u && req->bRequest == USB_REQ_GET_STATUS && req->wLength == 2u) {
            control[0] = 0u;
            control[1] = 0u;
            return (uint8_t)USBD_CtlSendData(device, control, 2u);
        }
        if (req->bmRequest == 0x01u && req->bRequest == USB_REQ_SET_INTERFACE && req->wLength == 0u) {
            return USBD_OK;
        }
    }
    if (req->bmRequest == 0x02u && req->bRequest == USB_REQ_CLEAR_FEATURE &&
        req->wValue == USB_FEATURE_EP_HALT) {
        if (req->wIndex == CDC_IN) {
            (void)USBD_LL_FlushEP(device, CDC_IN);
            tx_busy = false;
        }
        return USBD_OK; // USB Core 已完成标准端点清除请求。
    }
    USBD_CtlError(device, req);
    return USBD_FAIL;
}

static uint8_t cdc_control_received(USBD_HandleTypeDef *device)
{
    (void)device;
    if (line_coding_pending) {
        memcpy(line_coding, control, 7u);
        line_coding_pending = false;
    }
    return USBD_OK;
}

static uint8_t cdc_data_in(USBD_HandleTypeDef *device, uint8_t endpoint)
{
    (void)device;
    if (endpoint == (CDC_IN & 0x0Fu)) {
        tx_busy = false;
    }
    return USBD_OK;
}

static uint8_t cdc_data_out(USBD_HandleTypeDef *device, uint8_t endpoint)
{
    if (endpoint == CDC_OUT) {
        // 本机只输出遥控数据。接收端点丢弃主机内容并重新准备。
        return (uint8_t)USBD_LL_PrepareReceive(device, CDC_OUT, rx_discard, sizeof(rx_discard));
    }
    return USBD_OK;
}

USBD_ClassTypeDef usb_cdc_class = {
    .Init = cdc_open,
    .DeInit = cdc_close,
    .Setup = cdc_setup,
    .EP0_RxReady = cdc_control_received,
    .DataIn = cdc_data_in,
    .DataOut = cdc_data_out,
    .GetFSConfigDescriptor = get_configuration,
};

void UsbCdc_Send(const uint8_t packet[VRC_PACKET_SIZE])
{
    const uint32_t mask = __get_PRIMASK();
    __disable_irq();
    if (usb_device.dev_state == USBD_STATE_CONFIGURED && port_open && !tx_busy) {
        memcpy(tx_packet, packet, VRC_PACKET_SIZE);
        tx_busy = USBD_LL_Transmit(&usb_device, CDC_IN, tx_packet, sizeof(tx_packet)) == USBD_OK;
    }
    __set_PRIMASK(mask);
}
