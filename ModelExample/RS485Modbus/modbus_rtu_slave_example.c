/**
 * ============================================================================
 *  Modbus RTU 从站完整示例 (STM32F103 + HAL 库 + RS485)
 * ----------------------------------------------------------------------------
 *  功能:
 *    - 物理层: USART1(PA9/PA10) + RS485 收发器(MAX485), PA8 控制 DE/RE
 *    - 帧检测: 3.5 字符静默 (TIM6), 不依赖 Modbus 库
 *    - 支持功能码: 0x03 读保持寄存器, 0x06 写单寄存器, 0x10 写多寄存器
 *    - CRC16 校验, 异常响应 0x83/0x86/0x90
 *    - 从站地址 1, 波特率 9600-8-N-1, 保持寄存器 64 个
 *
 *  硬件连接:
 *    PA9  -> 收发器 DI
 *    PA10 <- 收发器 RO
 *    PA8  -> 收发器 DE 与 /RE (并接: 高=发送, 低=接收)
 *    A/B  -> 总线两端各并 120R 终端电阻
 *
 *  若使用其他 STM32 系列, 只需替换 SystemClock_Config / MX_* 初始化,
 *  Modbus 收发逻辑无需改动。
 * ============================================================================
 */

#include "stm32f1xx_hal.h"
#include <string.h>

/* ------------------------- 用户可修改配置 ------------------------------- */
#define MODBUS_SLAVE_ADDR   1u
#define MODBUS_BAUD         9600u
#define REG_COUNT           64u
#define RX_MAX              256u
#define DE_GPIO_Port        GPIOA
#define DE_Pin              GPIO_PIN_8

/* 3.5 字符时间: 3.5 * 11bit * 1us(tick) / baud */
#define MODBUS_T35_US       ((uint32_t)(38500000UL / MODBUS_BAUD))   /* 4010us @9600 */

/* ------------------------- 全局变量 ----------------------------------- */
UART_HandleTypeDef huart1;
TIM_HandleTypeDef  htim6;

static volatile uint8_t  g_rx_byte;
static volatile uint16_t g_rx_len;
static volatile uint8_t  g_frame_ready;
static volatile uint8_t  g_timer_running;
static uint8_t  g_rx_buf[RX_MAX];
static uint16_t g_holding[REG_COUNT];

/* ------------------------- 时钟与外设初始化 ---------------------------- */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    /* HSI 8MHz -> /2 -> PLL x16 = 64MHz */
    osc.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState            = RCC_HSI_ON;
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    osc.PLL.PLLState        = RCC_PLL_ON;
    osc.PLL.PLLSource       = RCC_PLLSOURCE_HSI_DIV2;
    osc.PLL.PLLMUL          = RCC_PLL_MUL16;
    HAL_RCC_OscConfig(&osc);

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                         RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;              /* HCLK  = 64MHz */
    clk.APB1CLKDivider = RCC_HCLK_DIV2;                /* PCLK1 = 32MHz -> TIM6 时钟 64MHz */
    clk.APB2CLKDivider = RCC_HCLK_DIV1;                /* PCLK2 = 64MHz -> USART1 64MHz */
    HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2);
}

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_TIM6_CLK_ENABLE();

    /* PA9: USART1_TX 复用推挽 */
    gpio.Pin       = GPIO_PIN_9;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* PA10: USART1_RX 浮空输入 */
    gpio.Pin       = GPIO_PIN_10;
    gpio.Mode      = GPIO_MODE_INPUT;
    gpio.Pull      = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    /* PA8: DE/RE 方向控制, 默认接收 */
    gpio.Pin       = DE_Pin;
    gpio.Mode      = GPIO_MODE_OUTPUT_PP;
    gpio.Speed     = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DE_GPIO_Port, &gpio);
    HAL_GPIO_WritePin(DE_GPIO_Port, DE_Pin, GPIO_PIN_RESET);
}

static void MX_USART1_UART_Init(void)
{
    huart1.Instance                   = USART1;
    huart1.Init.BaudRate              = MODBUS_BAUD;
    huart1.Init.WordLength            = UART_WORDLENGTH_8B;
    huart1.Init.StopBits              = UART_STOPBITS_1;
    huart1.Init.Parity                = UART_PARITY_NONE;
    huart1.Init.Mode                  = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl             = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling          = UART_OVERSAMPLING_16;
    HAL_UART_Init(&huart1);

    HAL_NVIC_SetPriority(USART1_IRQn, 0, 0);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

static void MX_TIM6_Init(void)
{
    /* 64MHz / 64000 = 1MHz -> 1us 计数 */
    htim6.Instance               = TIM6;
    htim6.Init.Prescaler         = 64000 - 1;
    htim6.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim6.Init.Period            = MODBUS_T35_US - 1;
    htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    HAL_TIM_Base_Init(&htim6);

    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
}

/* ------------------------- RS485 方向控制 ------------------------------ */
static void RS485_TxEnable(void)
{
    HAL_GPIO_WritePin(DE_GPIO_Port, DE_Pin, GPIO_PIN_SET);
    /* 满足收发器 DE 建立时间 tDE (典型 <1us, 留余量) */
    for (volatile uint16_t i = 0; i < 20; i++) { __NOP(); }
}

static void RS485_TxDisable(void)
{
    /* 必须等 TC 置位, 否则最后一个字节会被截断 */
    while (__HAL_UART_GET_FLAG(&huart1, UART_FLAG_TC) == RESET) { }
    HAL_GPIO_WritePin(DE_GPIO_Port, DE_Pin, GPIO_PIN_RESET);
}

/* ------------------------- Modbus CRC16 -------------------------------- */
static uint16_t Modbus_CRC16(uint8_t *buf, uint16_t len)
{
    uint16_t crc = 0xFFFF;
    while (len--)
    {
        crc ^= (uint16_t)*buf++;
        for (uint8_t j = 0; j < 8; j++)
        {
            if (crc & 0x0001) crc = (uint16_t)((crc >> 1) ^ 0xA001);
            else              crc = (uint16_t)(crc >> 1);
        }
    }
    return crc;   /* 线上低字节在前 */
}

/* ------------------------- 帧发送 -------------------------------------- */
static void Modbus_Send(uint8_t *buf, uint16_t len)
{
    uint16_t crc = Modbus_CRC16(buf, len);
    buf[len]     = (uint8_t)(crc & 0xFF);
    buf[len + 1] = (uint8_t)(crc >> 8);

    RS485_TxEnable();
    HAL_UART_Transmit(&huart1, buf, (uint16_t)(len + 2), 100);
    RS485_TxDisable();
}

/* ------------------------- 异常响应 ------------------------------------ */
static void Modbus_Exception(uint8_t fc, uint8_t excode)
{
    uint8_t r[3];
    r[0] = MODBUS_SLAVE_ADDR;
    r[1] = (uint8_t)(fc | 0x80);
    r[2] = excode;
    Modbus_Send(r, 3);
}

/* ------------------------- 帧解析 -------------------------------------- */
void Modbus_Process(uint8_t *rx, uint16_t len)
{
    uint16_t crc_calc, crc_recv;
    uint8_t fc;

    if (len < 8) return;                       /* 最短: 地址+功能码+4数据+CRC */
    if (rx[0] != MODBUS_SLAVE_ADDR) return;    /* 非本机地址(广播写可扩展)   */

    crc_calc = Modbus_CRC16(rx, (uint16_t)(len - 2));
    crc_recv = (uint16_t)rx[len - 2] | ((uint16_t)rx[len - 1] << 8);
    if (crc_calc != crc_recv) return;          /* CRC 错, 静默丢弃 */

    fc = rx[1];

    switch (fc)
    {
        /* -------- 0x03 读保持寄存器 -------- */
        case 0x03:
        {
            uint16_t start, qty;
            uint8_t resp[256];

            if (len != 8) { Modbus_Exception(fc, 0x03); break; }
            start = (uint16_t)((rx[2] << 8) | rx[3]);
            qty   = (uint16_t)((rx[4] << 8) | rx[5]);
            if (qty == 0 || qty > 125 || ((uint32_t)start + qty) > REG_COUNT)
            {
                Modbus_Exception(fc, 0x02);    /* 非法数据地址 */
                break;
            }
            resp[0] = MODBUS_SLAVE_ADDR;
            resp[1] = 0x03;
            resp[2] = (uint8_t)(qty * 2);
            for (uint16_t i = 0; i < qty; i++)
            {
                resp[3 + 2 * i]     = (uint8_t)(g_holding[start + i] >> 8);
                resp[4 + 2 * i]     = (uint8_t)(g_holding[start + i] & 0xFF);
            }
            Modbus_Send(resp, (uint16_t)(3 + qty * 2));
            break;
        }

        /* -------- 0x06 写单个保持寄存器 -------- */
        case 0x06:
        {
            uint16_t start, value;
            if (len != 8) { Modbus_Exception(fc, 0x03); break; }
            start = (uint16_t)((rx[2] << 8) | rx[3]);
            value = (uint16_t)((rx[4] << 8) | rx[5]);
            if (start >= REG_COUNT) { Modbus_Exception(fc, 0x02); break; }
            g_holding[start] = value;
            Modbus_Send(rx, 6);                /* 正常响应 = 原请求回显 */
            break;
        }

        /* -------- 0x10 写多个保持寄存器 -------- */
        case 0x10:
        {
            uint16_t start, qty;
            uint8_t bc;

            if (len < 9) { Modbus_Exception(fc, 0x03); break; }
            start = (uint16_t)((rx[2] << 8) | rx[3]);
            qty   = (uint16_t)((rx[4] << 8) | rx[5]);
            bc    = rx[6];
            if (qty == 0 || qty > 123 || bc != qty * 2 ||
                ((uint32_t)start + qty) > REG_COUNT || len != (uint16_t)(9 + bc))
            {
                Modbus_Exception(fc, 0x02);
                break;
            }
            for (uint16_t i = 0; i < qty; i++)
            {
                g_holding[start + i] =
                    (uint16_t)((rx[7 + 2 * i] << 8) | rx[8 + 2 * i]);
            }
            /* 响应: 地址 功能码 起始地址2 数量2 CRC2 */
            uint8_t resp[6];
            resp[0] = MODBUS_SLAVE_ADDR;
            resp[1] = 0x10;
            resp[2] = rx[2]; resp[3] = rx[3];
            resp[4] = rx[4]; resp[5] = rx[5];
            Modbus_Send(resp, 6);
            break;
        }

        default:
            Modbus_Exception(fc, 0x01);        /* 非法功能码 */
            break;
    }
}

/* ------------------------- 初始化寄存器 -------------------------------- */
static void Modbus_Init(void)
{
    for (uint16_t i = 0; i < REG_COUNT; i++)
    {
        g_holding[i] = (uint16_t)(i * 10);     /* 示例初值: 0,10,20,... */
    }
}

/* ------------------------- 主程序 -------------------------------------- */
int main(void)
{
    HAL_Init();
    SystemClock_Config();
    MX_GPIO_Init();
    MX_USART1_UART_Init();
    MX_TIM6_Init();
    Modbus_Init();

    HAL_UART_Receive_IT(&huart1, (uint8_t *)&g_rx_byte, 1);

    while (1)
    {
        if (g_frame_ready)
        {
            uint8_t  frame[RX_MAX];
            uint16_t n;

            /* 临界区: 拷贝并清空接收缓冲, 避免 ISR 与主线程竞争 */
            __disable_irq();
            n = g_rx_len;
            if (n > RX_MAX) n = RX_MAX;
            memcpy(frame, (const void *)g_rx_buf, n);
            g_rx_len = 0;
            g_frame_ready = 0;
            __enable_irq();

            Modbus_Process(frame, n);
        }
        /* 其余用户任务 */
    }
}

/* ------------------------- 中断服务程序 -------------------------------- */
void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart1);
}

void TIM6_DAC_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim6);
}

/* 每收到 1 字节: 存入缓冲并重启 3.5 字符定时器 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance != USART1) return;

    if (g_rx_len < RX_MAX)
    {
        g_rx_buf[g_rx_len++] = g_rx_byte;
    }
    else
    {
        g_rx_len = 0;                  /* 溢出, 丢弃整帧 */
    }

    __HAL_TIM_SET_COUNTER(&htim6, 0);
    if (!g_timer_running)
    {
        HAL_TIM_Base_Start_IT(&htim6);
        g_timer_running = 1;
    }

    HAL_UART_Receive_IT(&huart1, (uint8_t *)&g_rx_byte, 1);
}

/* 3.5 字符超时: 一帧结束 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6)
    {
        HAL_TIM_Base_Stop_IT(&htim6);
        g_timer_running = 0;
        if (g_rx_len > 0) g_frame_ready = 1;
    }
}
