#ifndef USBD_CONF_H
#define USBD_CONF_H

#include <string.h>
#include "board.h"
#include "stm32h7xx_hal.h"

#define USBD_MAX_NUM_INTERFACES 2U
#define USBD_MAX_NUM_CONFIGURATION 1U
#define USBD_MAX_STR_DESC_SIZ 64U
#define USBD_SELF_POWERED USB_SELF_POWERED
#define USBD_MAX_POWER (USB_SELF_POWERED ? 1U : 50U)
#define USBD_LPM_ENABLED 0U
#define USBD_CLASS_BOS_ENABLED 0U
#define USBD_USER_REGISTER_CALLBACK 0U
#define USBD_DEBUG_LEVEL 0U
#define USBD_memset memset
#define USBD_memcpy memcpy

#endif
