#include "board.h"
#include "stm32h7xx_hal.h"

bool Board_ClockInit(void)
{
    // Y1 的 25 MHz 晶振同时作为 CPU 采样时基和 USB 的基准。
    RCC_OscInitTypeDef osc = {0};
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState = RCC_HSE_ON;
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = 5u;
    osc.PLL.PLLN = 80u;
    osc.PLL.PLLP = 4u;
    osc.PLL.PLLQ = 4u;
    osc.PLL.PLLR = 4u;
    osc.PLL.PLLRGE = RCC_PLL1VCIRANGE_2;
    osc.PLL.PLLVCOSEL = RCC_PLL1VCOWIDE;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        return false;
    }

    RCC_ClkInitTypeDef clock = {0};
    clock.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                      RCC_CLOCKTYPE_D1PCLK1 | RCC_CLOCKTYPE_PCLK1 |
                      RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1;
    clock.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clock.SYSCLKDivider = RCC_SYSCLK_DIV1;
    clock.AHBCLKDivider = RCC_HCLK_DIV1;
    clock.APB3CLKDivider = RCC_APB3_DIV2;
    clock.APB1CLKDivider = RCC_APB1_DIV2;
    clock.APB2CLKDivider = RCC_APB2_DIV2;
    clock.APB4CLKDivider = RCC_APB4_DIV2;
    if (HAL_RCC_ClockConfig(&clock, FLASH_LATENCY_3) != HAL_OK) {
        return false;
    }

    RCC_PeriphCLKInitTypeDef periph = {0};
    periph.PeriphClockSelection = RCC_PERIPHCLK_USB | RCC_PERIPHCLK_USART2;
    periph.Usart234578ClockSelection = RCC_USART234578CLKSOURCE_D2PCLK1;
    // PLL3Q = 25 MHz / 5 × 48 / 5 = 48 MHz。
    periph.UsbClockSelection = RCC_USBCLKSOURCE_PLL3;
    periph.PLL3.PLL3M = 5u;
    periph.PLL3.PLL3N = 48u;
    periph.PLL3.PLL3P = 2u;
    periph.PLL3.PLL3Q = 5u;
    periph.PLL3.PLL3R = 2u;
    periph.PLL3.PLL3RGE = RCC_PLL3VCIRANGE_2;
    periph.PLL3.PLL3VCOSEL = RCC_PLL3VCOWIDE;
    return HAL_RCCEx_PeriphCLKConfig(&periph) == HAL_OK;
}

#if !JOYSTICK_DEMO
static volatile SbusDecoder sbus_decoder;
static volatile uint64_t uptime_ms;

static uint64_t read_uptime_ms(void)
{
    const uint32_t mask = __get_PRIMASK();
    __disable_irq();
    const uint64_t now = uptime_ms;
    __set_PRIMASK(mask);
    return now;
}

void Board_ControlsInit(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();
    GPIO_InitTypeDef gpio = {.Pin = GPIO_PIN_1, .Mode = GPIO_MODE_INPUT, .Pull = GPIO_PULLUP};
    HAL_GPIO_Init(GPIOC, &gpio);
    Board_SetLed(false);
    gpio.Pin = GPIO_PIN_13;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOC, &gpio);
}

bool Board_KeyPressed(void)
{
    return HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_1) == GPIO_PIN_RESET;
}

void Board_SetLed(bool lit)
{
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, lit ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

bool Board_SbusInit(void)
{
    GPIO_InitTypeDef gpio = {0};
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_PULLDOWN;        // 标准反相 SBUS 线空闲为低
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF7_USART2;
    __HAL_RCC_GPIOD_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_6;
    HAL_GPIO_Init(GPIOD, &gpio);
    __HAL_RCC_USART2_CLK_ENABLE();
    __HAL_RCC_USART2_FORCE_RESET();
    __HAL_RCC_USART2_RELEASE_RESET();

    UART_HandleTypeDef uart = {0};
    uart.Instance = USART2;
    uart.Init.BaudRate = 100000u;
    uart.Init.WordLength = UART_WORDLENGTH_9B; // STM32 的字长包含校验位，故为 8 数据位 + 偶校验
    uart.Init.StopBits = UART_STOPBITS_2;
    uart.Init.Parity = UART_PARITY_EVEN;
    uart.Init.Mode = UART_MODE_RX;
    uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    uart.Init.OverSampling = UART_OVERSAMPLING_16;
    uart.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    uart.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_RXINVERT_INIT;
    uart.AdvancedInit.RxPinLevelInvert = UART_ADVFEATURE_RXINV_ENABLE;
    if (HAL_UART_Init(&uart) != HAL_OK) {
        return false;
    }

    // 寄存器逐字节中断。FIFO 保持关闭，错误直接丢弃当前包。
    WRITE_REG(USART2->RQR, USART_RQR_RXFRQ);
    WRITE_REG(USART2->ICR, USART_ICR_IDLECF | USART_ICR_PECF | USART_ICR_FECF |
                         USART_ICR_NECF | USART_ICR_ORECF);
    HAL_NVIC_SetPriority(USART2_IRQn, 1, 0);
    SET_BIT(USART2->CR3, USART_CR3_EIE);
    SET_BIT(USART2->CR1, USART_CR1_RXNEIE_RXFNEIE | USART_CR1_IDLEIE | USART_CR1_PEIE);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    return true;
}

void USART2_IRQHandler(void)
{
    const uint32_t status = USART2->ISR;
    if ((status & (USART_ISR_PE | USART_ISR_FE | USART_ISR_NE | USART_ISR_ORE)) != 0u) {
        (void)USART2->RDR;
        WRITE_REG(USART2->ICR, USART_ICR_PECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_ORECF);
        Sbus_UartError(&sbus_decoder);
        if ((status & USART_ISR_IDLE) != 0u) {
            WRITE_REG(USART2->ICR, USART_ICR_IDLECF);
            Sbus_Idle(&sbus_decoder, read_uptime_ms());
        }
        return;
    }
    if ((status & USART_ISR_IDLE) != 0u) {
        WRITE_REG(USART2->ICR, USART_ICR_IDLECF);
        Sbus_Idle(&sbus_decoder, read_uptime_ms());
    }
    if ((status & USART_ISR_RXNE_RXFNE) != 0u) {
        Sbus_Push(&sbus_decoder, (uint8_t)USART2->RDR);
    }
}

void Board_SbusSnapshot(SbusSample *sample, SbusRawFrame *frame)
{
    const uint32_t previous_mask = __get_PRIMASK();
    __disable_irq();
    *sample = sbus_decoder.sample;
    *frame = sbus_decoder.raw;
    const uint64_t now = uptime_ms;
    __set_PRIMASK(previous_mask);
    Sbus_ApplyTimeout(sample, (uint32_t)now);
    if (now * 1000u - frame->sample_time_us >= SBUS_TIMEOUT_MS * 1000u) {
        frame->available = false;
    }
}
#endif

void SysTick_Handler(void)
{
    HAL_IncTick();
#if !JOYSTICK_DEMO
    ++uptime_ms;
#endif
}
