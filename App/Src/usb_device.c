#include "usb_device.h"
#include "usb_joystick.h"
#include "usbd_ctlreq.h"
#if !JOYSTICK_DEMO
#include "usb_cdc.h"
#endif

// pid.codes 共享测试 VID/PID。不同 PID 使 Windows 分别绑定 HID 与 usbser。
_Alignas(4) static uint8_t device_descriptor[20] = {
    18, USB_DESC_TYPE_DEVICE, 0x00, 0x02, 0, 0, 0, USB_MAX_EP0_SIZE,
    0x09, 0x12, 0x01, 0x00, 0x00, 0x01, 1, 2, 3, 1
};
#if !JOYSTICK_DEMO
_Alignas(4) static uint8_t cdc_device_descriptor[20] = {
    18, USB_DESC_TYPE_DEVICE, 0x00, 0x02, 0x02, 0x02, 0, USB_MAX_EP0_SIZE,
    0x09, 0x12, 0x02, 0x00, 0x00, 0x01, 1, 2, 3, 1
};
#endif
_Alignas(4) static uint8_t lang_descriptor[4] = {4, USB_DESC_TYPE_STRING, 0x09, 0x04};
_Alignas(4) static uint8_t string_descriptor[USBD_MAX_STR_DESC_SIZ];
USBD_HandleTypeDef usb_device;
static uint8_t *active_device_descriptor;
static const char *product_name;

static uint8_t *get_device(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    *length = active_device_descriptor[0];
    return active_device_descriptor;
}

static uint8_t *get_language(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    *length = sizeof(lang_descriptor);
    return lang_descriptor;
}

static uint8_t *get_manufacturer(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)"SITL Lab", string_descriptor, length);
    return string_descriptor;
}

static uint8_t *get_product(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    USBD_GetString((uint8_t *)product_name, string_descriptor, length);
    return string_descriptor;
}

static uint8_t *get_serial(USBD_SpeedTypeDef speed, uint16_t *length)
{
    (void)speed;
    static const uint8_t digits[] = "0123456789ABCDEF";
    const volatile uint32_t *uid = (const volatile uint32_t *)UID_BASE;
    uint8_t serial[25] = {0};
    for (unsigned word = 0u; word < 3u; ++word) {
        const uint32_t value = uid[word];
        for (unsigned nibble = 0u; nibble < 8u; ++nibble) {
            serial[word * 8u + nibble] = digits[(value >> (28u - nibble * 4u)) & 0x0Fu];
        }
    }
    USBD_GetString(serial, string_descriptor, length);
    return string_descriptor;
}

static USBD_DescriptorsTypeDef descriptors = {
    .GetDeviceDescriptor = get_device,
    .GetLangIDStrDescriptor = get_language,
    .GetManufacturerStrDescriptor = get_manufacturer,
    .GetProductStrDescriptor = get_product,
    .GetSerialStrDescriptor = get_serial,
};

bool UsbDevice_Start(UsbMode mode)
{
    USBD_ClassTypeDef *usb_class = &usb_joystick_class;
    active_device_descriptor = device_descriptor;
    product_name = "H750 SBUS Joystick";
    if (mode == USB_MODE_VIRTUAL_RC) {
#if JOYSTICK_DEMO
        return false;
#else
        usb_class = &usb_cdc_class;
        active_device_descriptor = cdc_device_descriptor;
        product_name = "H750 Virtual RC";
#endif
    } else {
        UsbJoystick_ResetReports();
    }
    memset(&usb_device, 0, sizeof(usb_device));
    return USBD_Init(&usb_device, &descriptors, 0u) == USBD_OK &&
           USBD_RegisterClass(&usb_device, usb_class) == USBD_OK &&
           USBD_Start(&usb_device) == USBD_OK;
}

void UsbDevice_Detach(void)
{
    // SysTick/USART 仍运行。停 USB IRQ 后关闭 D+ 上拉并释放当前 class/FIFO。
    HAL_NVIC_DisableIRQ(OTG_FS_IRQn);
    (void)USBD_DeInit(&usb_device);
    HAL_NVIC_ClearPendingIRQ(OTG_FS_IRQn);
    UsbJoystick_ResetReports();
}
