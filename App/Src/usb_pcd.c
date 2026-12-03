#include "usbd_core.h"

static PCD_HandleTypeDef pcd;

static USBD_StatusTypeDef usb_status(HAL_StatusTypeDef status)
{
    switch (status) {
    case HAL_OK: return USBD_OK;
    case HAL_BUSY: return USBD_BUSY;
    default: return USBD_FAIL;
    }
}

USBD_StatusTypeDef USBD_LL_Init(USBD_HandleTypeDef *device)
{
    // STM32H750VB 的 LQFP100 未单独引出 USB 电源脚。使能 3.3 V USB 检测器。
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    HAL_PWREx_EnableUSBVoltageDetector();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    GPIO_InitTypeDef pins = {
        .Pin = GPIO_PIN_11 | GPIO_PIN_12,
        .Mode = GPIO_MODE_AF_PP,
        .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH,
        .Alternate = GPIO_AF10_OTG2_FS,
    };
    HAL_GPIO_Init(GPIOA, &pins);
    __HAL_RCC_USB2_OTG_FS_CLK_ENABLE();
    __HAL_RCC_USB2_OTG_FS_ULPI_CLK_SLEEP_DISABLE();
    __HAL_RCC_USB2_OTG_FS_FORCE_RESET();
    __HAL_RCC_USB2_OTG_FS_RELEASE_RESET();

    memset(&pcd, 0, sizeof(pcd));
    pcd.Instance = USB2_OTG_FS;
    pcd.Init.dev_endpoints = 8u;
    pcd.Init.speed = PCD_SPEED_FULL;
    pcd.Init.ep0_mps = EP_MPS_64;
    pcd.Init.phy_itface = PCD_PHY_EMBEDDED;
    pcd.Init.vbus_sensing_enable = 0u;
    // DMA、SOF 中断、LPM、远程唤醒及 USB 电池充电检测均保持关闭。
    pcd.pData = device;
    device->pData = &pcd;
    if (HAL_PCD_Init(&pcd) != HAL_OK ||
        HAL_PCDEx_SetRxFiFo(&pcd, 0x80u) != HAL_OK ||
        HAL_PCDEx_SetTxFiFo(&pcd, 0, 0x40u) != HAL_OK ||
        HAL_PCDEx_SetTxFiFo(&pcd, 1, 0x20u) != HAL_OK ||
        HAL_PCDEx_SetTxFiFo(&pcd, 2, 0x10u) != HAL_OK) {
        return USBD_FAIL;
    }
    HAL_NVIC_SetPriority(OTG_FS_IRQn, 2, 0);
    return USBD_OK;
}

USBD_StatusTypeDef USBD_LL_DeInit(USBD_HandleTypeDef *device)
{
    HAL_NVIC_DisableIRQ(OTG_FS_IRQn);
    const HAL_StatusTypeDef status = HAL_PCD_DeInit(device->pData);
    __HAL_RCC_USB2_OTG_FS_CLK_DISABLE();
    return usb_status(status);
}

USBD_StatusTypeDef USBD_LL_Start(USBD_HandleTypeDef *device)
{
    HAL_NVIC_ClearPendingIRQ(OTG_FS_IRQn);
    HAL_NVIC_EnableIRQ(OTG_FS_IRQn);
    return usb_status(HAL_PCD_Start(device->pData));
}

USBD_StatusTypeDef USBD_LL_Stop(USBD_HandleTypeDef *device)
{
    return usb_status(HAL_PCD_Stop(device->pData));
}

USBD_StatusTypeDef USBD_LL_OpenEP(USBD_HandleTypeDef *device, uint8_t address, uint8_t type, uint16_t size)
{
    return usb_status(HAL_PCD_EP_Open(device->pData, address, size, type));
}

USBD_StatusTypeDef USBD_LL_CloseEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return usb_status(HAL_PCD_EP_Close(device->pData, address));
}

USBD_StatusTypeDef USBD_LL_FlushEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return usb_status(HAL_PCD_EP_Flush(device->pData, address));
}

USBD_StatusTypeDef USBD_LL_StallEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return usb_status(HAL_PCD_EP_SetStall(device->pData, address));
}

USBD_StatusTypeDef USBD_LL_ClearStallEP(USBD_HandleTypeDef *device, uint8_t address)
{
    return usb_status(HAL_PCD_EP_ClrStall(device->pData, address));
}

uint8_t USBD_LL_IsStallEP(USBD_HandleTypeDef *device, uint8_t address)
{
    const PCD_HandleTypeDef *handle = device->pData;
    const uint8_t endpoint = address & 0x7Fu;
    return (address & 0x80u) != 0u ? handle->IN_ep[endpoint].is_stall : handle->OUT_ep[endpoint].is_stall;
}

USBD_StatusTypeDef USBD_LL_SetUSBAddress(USBD_HandleTypeDef *device, uint8_t address)
{
    return usb_status(HAL_PCD_SetAddress(device->pData, address));
}

USBD_StatusTypeDef USBD_LL_Transmit(USBD_HandleTypeDef *device, uint8_t address, uint8_t *data, uint32_t size)
{
    return usb_status(HAL_PCD_EP_Transmit(device->pData, address, data, size));
}

USBD_StatusTypeDef USBD_LL_PrepareReceive(USBD_HandleTypeDef *device, uint8_t address, uint8_t *data, uint32_t size)
{
    return usb_status(HAL_PCD_EP_Receive(device->pData, address, data, size));
}

uint32_t USBD_LL_GetRxDataSize(USBD_HandleTypeDef *device, uint8_t address)
{
    return HAL_PCD_EP_GetRxCount(device->pData, address);
}

void HAL_PCD_SetupStageCallback(PCD_HandleTypeDef *handle)
{
    (void)USBD_LL_SetupStage(handle->pData, (uint8_t *)handle->Setup);
}

void HAL_PCD_DataOutStageCallback(PCD_HandleTypeDef *handle, uint8_t endpoint)
{
    (void)USBD_LL_DataOutStage(handle->pData, endpoint, handle->OUT_ep[endpoint].xfer_buff);
}

void HAL_PCD_DataInStageCallback(PCD_HandleTypeDef *handle, uint8_t endpoint)
{
    (void)USBD_LL_DataInStage(handle->pData, endpoint, handle->IN_ep[endpoint].xfer_buff);
}

void HAL_PCD_ResetCallback(PCD_HandleTypeDef *handle)
{
    (void)USBD_LL_SetSpeed(handle->pData, USBD_SPEED_FULL);
    (void)USBD_LL_Reset(handle->pData);
}

void HAL_PCD_SuspendCallback(PCD_HandleTypeDef *handle)
{
    (void)USBD_LL_Suspend(handle->pData);
}

void HAL_PCD_ResumeCallback(PCD_HandleTypeDef *handle)
{
    (void)USBD_LL_Resume(handle->pData);
}

void HAL_PCD_ConnectCallback(PCD_HandleTypeDef *handle)
{
    (void)USBD_LL_DevConnected(handle->pData);
}

void HAL_PCD_DisconnectCallback(PCD_HandleTypeDef *handle)
{
    (void)USBD_LL_DevDisconnected(handle->pData);
}

void OTG_FS_IRQHandler(void)
{
    HAL_PCD_IRQHandler(&pcd);
}
