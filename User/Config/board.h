#ifndef BOARD_H
#define BOARD_H

/*
 * 板级引脚映射：左侧是驱动里用的名字，右侧是 CubeMX 生成的宏。
 * 只在这里做一次映射，上层代码全部用 MAX_xxx / IOLINK_xxx，方便审查。
 *
 *  网络名        MCU 引脚   MAX14824 引脚   用途
 *  SPI1_NSS      PA4        CS#(6)          SPI 片选，软件控制
 *  WUEN          PB5        WUEN(15)        唤醒极性生成使能
 *  LI            PB4        LI(17)          24V DI 电平输出（反相）
 *  UV            PB3        UV(18)          欠压指示（开漏，高有效）
 *  EXTI6         PB6        IRQ#(4)         低有效中断，下降沿
 *  USART3_TX     PB10       TXC(12)         UART 发送
 *  USART3_RX     PB11       RX(14)          UART 接收
 *  USART3_RTS    PB14       TXEN(13)        驱动器使能（软件控制，非硬件 DE）
 */

#include "main.h"

/* MAX14824 侧 */
#define MAX_CS_PORT         SPI1_NSS_GPIO_Port
#define MAX_CS_PIN          SPI1_NSS_Pin

#define MAX_WUEN_PORT       WUEN_GPIO_Port
#define MAX_WUEN_PIN        WUEN_Pin

#define MAX_LI_PORT         LI_GPIO_Port
#define MAX_LI_PIN          LI_Pin

#define MAX_UV_PORT         UV_GPIO_Port
#define MAX_UV_PIN          UV_Pin

#define MAX_IRQ_PORT        EXTI6_GPIO_Port
#define MAX_IRQ_PIN         EXTI6_Pin

/* IO-Link 现场侧（USART3） */
#define IOLINK_TX_PORT         GPIOB
#define IOLINK_TX_PIN          GPIO_PIN_10

#define IOLINK_RX_PORT         GPIOB
#define IOLINK_RX_PIN          GPIO_PIN_11

#define IOLINK_DE_PORT         USART3_RTS_GPIO_Port
#define IOLINK_DE_PIN          USART3_RTS_Pin

#endif
