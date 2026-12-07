/*
 * ─────────────────────────────────────────────────────────────
 *  board.c —— JY-1 板级实现
 *
 *   时钟 96MHz (USB 48M) · SysTick 1ms · UART0(PB9/PB8) printf 重定向
 *   · LED PC2/3/4 · ★按键 PC5(低有效,20ms消抖在 jy1_link 里做)
 *   · 软件 I²C PD0/PD1 → AT24C02 · IWDG 3s
 *
 *  ⚠ 寄存器偏移/位域为 CH563 公开手册编程模型的占位,
 *    上板前拿保密 CHxxx datasheet 逐行核 (标 TODO 处)。
 *
 *  Copyright (c) 2026  [你的单位/姓名].  All rights reserved.
 *  SPDX-License-Identifier: Proprietary
 * ─────────────────────────────────────────────────────────────
 */
#include "board.h"
#include "ch563_pins.h"
#include "jy1_dbg.h"
#include <stdio.h>

/* ---------------- 极简寄存器访问（占位） ---------------- */
#define reg_r(a)        (*(volatile uint32_t *)(uintptr_t)(a))
#define reg_w(a, v)     do { *(volatile uint32_t *)(uintptr_t)(a) = (uint32_t)(v); } while (0)
#define reg_set(a, m)   reg_w((a), reg_r(a) | (uint32_t)(m))
#define reg_clr(a, m)   reg_w((a), reg_r(a) & ~(uint32_t)(m))

/* TODO(上板必填): 对着 datasheet 填真实偏移 */
#define RCC_CR          (JY1_RCC_BASE + 0x00u)
#define RCC_CFGR        (JY1_RCC_BASE + 0x04u)
#define RCC_PLLCFGR     (JY1_RCC_BASE + 0x08u)
#define RCC_AHBENR      (JY1_RCC_BASE + 0x14u)
#define RCC_APB1ENR     (JY1_RCC_BASE + 0x1Cu)
#define RCC_APB2ENR     (JY1_RCC_BASE + 0x20u)

#define GPIOA_MODER     (JY1_GPIO_BASE + 0x00u)
#define GPIOA_OTYPER    (JY1_GPIO_BASE + 0x04u)
#define GPIOA_OSPEEDR   (JY1_GPIO_BASE + 0x08u)
#define GPIOA_PUPDR     (JY1_GPIO_BASE + 0x0Cu)
#define GPIOA_IDR       (JY1_GPIO_BASE + 0x10u)
#define GPIOA_ODR       (JY1_GPIO_BASE + 0x14u)
#define GPIOA_BSRR      (JY1_GPIO_BASE + 0x18u)
#define GPIOA_AFRL      (JY1_GPIO_BASE + 0x20u)
#define GPIOA_AFRH      (JY1_GPIO_BASE + 0x24u)
#define GPIOB_BASE_OFF  0x0400u                 /* 每个端口 0x400 一份, 占位 */
#define GPIOC_BASE_OFF  0x0800u
#define GPIOD_BASE_OFF  0x0C00u
#define GPIOB(x)        ((x) + GPIOB_BASE_OFF)
#define GPIOC(x)        ((x) + GPIOC_BASE_OFF)
#define GPIOD(x)        ((x) + GPIOD_BASE_OFF)

/* UART0 占位（CH563: 除数 = UART_CLK / 16 / BAUD, 手册例 1.8432M/16/9600=12） */
#define UART0_BASE      0x40013800u
#define UART0_DR        (UART0_BASE + 0x00u)
#define UART0_SR        (UART0_BASE + 0x04u)
#define UART0_BRR       (UART0_BASE + 0x08u)
#define UART0_CR1       (UART0_BASE + 0x0Cu)
#define UART_SR_TXE     (1u << 7)
#define UART_SR_RXNE    (1u << 5)
#define UART_CR1_UE     (1u << 0)
#define UART_CR1_TE     (1u << 3)
#define UART_CR1_RE     (1u << 2)

/* IWDG 占位 */
#define IWDG_BASE       0x40003000u
#define IWDG_KR         (IWDG_BASE + 0x00u)
#define IWDG_PR         (IWDG_BASE + 0x04u)
#define IWDG_RLR        (IWDG_BASE + 0x08u)
#define IWDG_KEY_RELOAD 0xAAAAu
#define IWDG_KEY_ENABLE 0xCCCCu

/* ---------------- SysTick ---------------- */
static volatile uint32_t s_ms;

uint32_t jy1_millis(void) { return s_ms; }

void jy1_mdelay(uint32_t ms)
{
    uint32_t t0 = s_ms;
    while ((s_ms - t0) < ms) { __asm volatile ("nop"); }
}

void jy1_udelay(uint32_t us)
{
    /* 96MHz ≈ 96 拍/us; 占位用循环, 上板后换成 DWT 或定时器 */
    volatile uint32_t n = us * (JY1_SYS_HZ / 1000000ul) / 4u;
    while (n--) { __asm volatile ("nop"); }
}

/* =============================================================
 *  时钟
 * ============================================================= */
void jy1_clock_init(void)
{
    /* TODO(上板必填): HSE 起振 → PLL 倍频到 96M → USB 分频 48M → Flash 等待周期
     *   JY1_HSE_HZ=24M → ×4 = 96M ; =8M → ×12 = 96M                       */
    reg_set(RCC_CR, 1u << 16);                      /* HSEON 占位 */
    for (volatile uint32_t i = 0; i < 0x2000; i++) { }   /* 等 HSERDY, 占位 */

#if (JY1_HSE_HZ == 24000000ul)
    reg_w(RCC_PLLCFGR, (4u << 0) | (1u << 16));     /* PLLMUL=×4, USBDIV=/2 → 48M */
#elif (JY1_HSE_HZ == 8000000ul)
    reg_w(RCC_PLLCFGR, (12u << 0) | (1u << 16));    /* PLLMUL=×12 */
#else
#   error "JY1_HSE_HZ 只给了 8M/24M 两档, 别的晶振自己加一行"
#endif
    reg_set(RCC_CR, 1u << 24);                      /* PLLON */
    for (volatile uint32_t i = 0; i < 0x2000; i++) { }
    reg_set(RCC_CFGR, 2u << 0);                     /* SW=PLL */
    while ((reg_r(RCC_CFGR) & (3u << 2)) != (2u << 2)) { }

    reg_set(RCC_AHBENR,  (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3));  /* GPIOA~D */
    reg_set(RCC_APB2ENR, (1u << 4));                                      /* UART0 */
    reg_set(RCC_APB1ENR, (1u << 28));                                     /* IWDG */

    /* SysTick: 96M/1000 - 1 */
    /* TODO: 若 MounRiver 模板里名叫 SysTick_Config(), 换掉这三行 */
    *(volatile uint32_t *)0xE000E014u = (JY1_SYS_HZ / 1000ul) - 1u;   /* LOAD */
    *(volatile uint32_t *)0xE000E018u = 0;                             /* VAL  */
    *(volatile uint32_t *)0xE000E010u = 0x07u;                         /* CTRL: EN+TICKINT+CLKSRC */

    JY1_I("clock: HSE=%luHz → SYS=%luHz, USB=%luHz",
          (unsigned long)JY1_HSE_HZ, (unsigned long)JY1_SYS_HZ, (unsigned long)JY1_USB_HZ);
}

/* SysTick 中断 —— startup_chxxx.S 里向量名对不上的话改成 SysTick_Handler */
void SysTick_IRQHandler(void)
{
    s_ms++;
}

/* =============================================================
 *  GPIO / LED / KEY
 * ============================================================= */
static void gpio_out(uint32_t port, uint32_t pin, uint8_t af)
{
    reg_set(port + GPIOA_MODER,    1u << (__builtin_ctz(pin) * 2));      /* 输出 */
    reg_clr(port + GPIOA_OTYPER,   pin);                                 /* 推挽 */
    reg_set(port + GPIOA_OSPEEDR,  2u << (__builtin_ctz(pin) * 2));      /* 高速 */
    reg_clr(port + GPIOA_PUPDR,    3u << (__builtin_ctz(pin) * 2));
    if (af) {
        uint32_t p = __builtin_ctz(pin);
        if (p < 8u) reg_set(port + GPIOA_AFRL, (uint32_t)(af & 0xFu) << (p * 4));
        else        reg_set(port + GPIOA_AFRH, (uint32_t)(af & 0xFu) << ((p - 8u) * 4));
    }
}

static void gpio_in_pu(uint32_t port, uint32_t pin)
{
    uint32_t p = __builtin_ctz(pin);
    reg_clr(port + GPIOA_MODER,  3u << (p * 2));          /* 输入 */
    reg_clr(port + GPIOA_OTYPER, pin);
    reg_w  (port + GPIOA_PUPDR,
            (reg_r(port + GPIOA_PUPDR) & ~(3u << (p * 2))) | (1u << (p * 2)));   /* 上拉 */
}

void jy1_led_set(uint32_t which, uint8_t on)
{
    uint32_t pin;
    switch (which) {
    case JY1_LED_PWR: pin = JY1_LED_PWR_PIN; break;
    case JY1_LED_HS:  pin = JY1_LED_HS_PIN;  break;
    case JY1_LED_FS:  pin = JY1_LED_FS_PIN;  break;
    default: return;
    }
    /* 低电平点亮就看板子接法, 这里按高电平点亮; 反了把 ? 两个值对调 */
    if (on) reg_w(GPIOC(JY1_LED_FS_PIN * 0 + GPIOA_BSRR), pin);
    else    reg_w(GPIOC(GPIOA_BSRR), pin << 16);
}

uint8_t jy1_key_read(void)
{
    /* ★ PC5, 低有效。返回 1 = 按下 */
    uint8_t level = (reg_r(GPIOC(GPIOA_IDR)) & JY1_KEY_PIN) ? 1u : 0u;
    return (JY1_KEY_ACTIVE_LEVEL == 0u) ? (uint8_t)(level == 0u) : level;
}

/* =============================================================
 *  UART0  —— printf 重定向落点
 * ============================================================= */
void jy1_uart_gpio_init(void)
{
    /* PB9 = TXD0, PB8 = RXD0 ; TODO: CH563 端口复用位( PIN_FUNC 那类 )按手册填 */
    gpio_out(GPIOB(JY1_UART0_TX_PIN * 0 + 0), JY1_UART0_TX_PIN, 1u);
    gpio_in_pu(GPIOB(0), JY1_UART0_RX_PIN);
    /* ★ BSP v2.0: 位号只取低 16 位, 避免 32 位移位溢出(原 1u<<9 在 MODER 要 <<18) */
    const uint32_t tx = (uint32_t)__builtin_ctz(JY1_UART0_TX_PIN) & 15u;   /* PB9  */
    const uint32_t rx = (uint32_t)__builtin_ctz(JY1_UART0_RX_PIN) & 15u;   /* PB8  */
    reg_set(GPIOB(GPIOA_MODER), (1u << (rx * 2)) | (1u << (tx * 2)));      /* TODO: CH563 复用位 */
    reg_set(GPIOB(GPIOA_AFRL),  (1u << (rx * 4)) | (1u << (tx * 4)));      /* TODO: AF 编号按手册 */
}

void jy1_uart_init(uint32_t baud)
{
    uint32_t div = JY1_UART_CLK / 16u / baud;       /* 手册例: 1.8432M/16/9600 = 12 */
    if (div == 0u) div = 1u;

    reg_clr(UART0_CR1, UART_CR1_UE);
    reg_w(UART0_BRR, div);
    reg_w(UART0_CR1, UART_CR1_UE | UART_CR1_TE | UART_CR1_RE);

    JY1_I("UART0 up: PB9(TXD0)/PB8(RXD0) baud=%lu div=%lu clk=%lu",
          (unsigned long)baud, (unsigned long)div, (unsigned long)JY1_UART_CLK);
}

int jy1_uart_putc(int ch)
{
    uint32_t to = 0x100000u;
    while (!(reg_r(UART0_SR) & UART_SR_TXE) && --to) { }
    reg_w(UART0_DR, (uint32_t)(uint8_t)ch);
    if (ch == '\n') {                       /* \n 自动补 \r, 串口助手才不塌行 */
        to = 0x100000u;
        while (!(reg_r(UART0_SR) & UART_SR_TXE) && --to) { }
        reg_w(UART0_DR, '\r');
    }
    return ch;
}

int jy1_uart_getc(void)
{
    if (reg_r(UART0_SR) & UART_SR_RXNE) return (int)(reg_r(UART0_DR) & 0xFFu);
    return -1;
}

/* ---- newlib 重定向: include <stdio.h> 后直接 printf ---- */
#if defined(__GNUC__)
int _write(int fd, const char *buf, int len)
{
    (void)fd;
    for (int i = 0; i < len; i++) jy1_uart_putc((unsigned char)buf[i]);
    return len;
}
int _read(int fd, char *buf, int len)
{
    (void)fd;
    int i = 0;
    while (i < len) { int c = jy1_uart_getc(); if (c < 0) break; buf[i++] = (char)c; }
    return i;
}
/* 关掉 stdout 缓冲, 不然断点是看不到日志的 */
void jy1_stdout_unbuffered(void) { setvbuf(stdout, NULL, _IONBF, 0); }
#endif

/* =============================================================
 *  软件 I²C (PD0=SCL, PD1=SDA) → AT24C02
 *  CH563 没有硬件 I²C 控制器, 只能 GPIO 模拟
 * ============================================================= */
void jy1_i2c_gpio_init(void)
{
    /* 开漏 + 上拉; 总线先释放 */
    uint32_t scl = JY1_I2C_SCL_PIN, sda = JY1_I2C_SDA_PIN;
    reg_set(GPIOD(GPIOA_OTYPER),  scl | sda);
    reg_clr(GPIOD(GPIOA_MODER),  (3u << (__builtin_ctz(scl) * 2)) | (3u << (__builtin_ctz(sda) * 2)));
    reg_set(GPIOD(GPIOA_MODER),  (1u << (__builtin_ctz(scl) * 2)) | (1u << (__builtin_ctz(sda) * 2)));
    reg_set(GPIOD(GPIOA_PUPDR),  (1u << (__builtin_ctz(scl) * 2)) | (1u << (__builtin_ctz(sda) * 2)));
    reg_set(GPIOD(GPIOA_BSRR),   (scl | sda) << 16);      /* 拉高 = 释放 */
    jy1_udelay(5);
    JY1_I("I2C(sw) up: SCL=PD0(pin118) SDA=PD1(pin119) open-drain+PU -> AT24C02 0x%02X",
          (unsigned)JY1_AT24C02_ADDR);
}

/* =============================================================
 *  看门狗
 * ============================================================= */
void jy1_wdg_init(uint32_t ms)
{
    /* TODO: 按 CH563 IWDG 时钟算 RLR; 这里占位 32k/256 分频 */
    reg_w(IWDG_KR,  0x5555u);
    reg_w(IWDG_PR,  0x07u);
    reg_w(IWDG_RLR, (ms * 128u / 1000u));
    reg_w(IWDG_KR,  IWDG_KEY_ENABLE);
    JY1_I("IWDG up: timeout≈%lu ms", (unsigned long)ms);
}

void jy1_wdg_kick(void)
{
    reg_w(IWDG_KR, IWDG_KEY_RELOAD);
}

void jy1_enter_suspend(void)
{
    jy1_led_set(JY1_LED_FS, 0);
    jy1_led_set(JY1_LED_HS, 0);
    __asm volatile ("wfi");
}

/* =============================================================
 *  总入口
 * ============================================================= */
void jy1_board_init(void)
{
    jy1_clock_init();

    /* LED PC2/PC3/PC4 推挽输出, 上电先亮 PWR */
    gpio_out(GPIOC(0), JY1_LED_PWR_PIN, 0);
    gpio_out(GPIOC(0), JY1_LED_HS_PIN,  0);
    gpio_out(GPIOC(0), JY1_LED_FS_PIN,  0);
    jy1_led_set(JY1_LED_PWR, 1);

    /* ★按键 PC5: 输入 + 上拉 (低有效) */
    gpio_in_pu(GPIOC(0), JY1_KEY_PIN);

    /* USB Host 口 VBUS 使能 PC0 / 过流 PC1 (本轮不跑 Host, 先把电断了省流) */
    gpio_out(GPIOC(0), (1u << 0), 0);
    reg_w(GPIOC(GPIOA_BSRR), (1u << 0) << 16);      /* PC0=0, U 盘不上电 */
    gpio_in_pu(GPIOC(0), (1u << 1));

    jy1_uart_gpio_init();
    jy1_uart_init(JY1_UART_BAUDRATE);
#if defined(__GNUC__)
    jy1_stdout_unbuffered();
#endif
    jy1_i2c_gpio_init();

    if (at24c02_probe() == 0) JY1_I("AT24C02: ok (%u byte)", (unsigned)JY1_AT24C02_SIZE);
    else                      JY1_W("AT24C02: 未扫到(虚拟板正常), NV 用默认值");

    jy1_mdelay(2);
    jy1_led_set(JY1_LED_PWR, 1);
    jy1_led_set(JY1_LED_FS,  0);
    jy1_led_set(JY1_LED_HS,  0);

    JY1_I("board init done. KEY=PC5  LED: PWR=PC2 HS=PC3 FS=PC4");
    JY1_I("pinmap: UART0 TXD0=PB9(100p:111/64p:56) RXD0=PB8(110/55) | I2C SCL=PD0(118) SDA=PD1(119) | KEY=PC5(114/59)");
}
