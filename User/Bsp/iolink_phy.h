#ifndef IOLINK_PHY_H
#define IOLINK_PHY_H

#include <stdint.h>
#include <stdbool.h>

/*
注:1.IO-Link 物理层:C/Q 线上的收发,走硬件 USART3(9bit+偶校验=8E1,38.4k)
   2.TXEN(PB14) 由软件控制,不用 USART 自带的硬件 DE
     (DEAT 只有约 8us,驱动器来不及打开会削掉起始位)
   3.接收在 TxStart 内完成:发完释放总线后逐字节收,收到多少算多少
   4.PB10(TXC)/PB11(RX) 必须保持 USART3 复用功能,抢成 GPIO 会让外设失效
*/

typedef enum{
    IOLINKPHY_OK=0,
    IOLINKPHY_ERR_PARAM,
    IOLINKPHY_ERR_BUSY,
    IOLINKPHY_ERR_HAL
}IolinkPhy_Status_TypeDef;

typedef enum{
    IOLINKPHY_EVENT_TX_DONE,
    IOLINKPHY_EVENT_RX_DONE,
    IOLINKPHY_EVENT_RX_ERROR
}IolinkPhy_Event_TypeDef;

typedef void (*IolinkPhy_EventCallback_TypeDef)(void *user,IolinkPhy_Event_TypeDef event,uint16_t arg);

void IolinkPhy_Init(void);

//TIM3 1MHz 计数,16 位,超过 65ms 会回绕
void IolinkPhy_DelayUs(uint32_t us);

IolinkPhy_Status_TypeDef IolinkPhy_SetBaud(uint32_t baud);

//只登记缓冲,真正挂接收在 TX 完成中断里
IolinkPhy_Status_TypeDef IolinkPhy_RxArm(uint8_t *buf,uint16_t len);

IolinkPhy_Status_TypeDef IolinkPhy_TxStart(uint8_t *buf,uint16_t len);

void IolinkPhy_Abort(void);

//C/Q 当前是否为低（MAX14824 Status.QLvl 反相语义）
bool IolinkPhy_LineLow(void);

//直接读 PB11 引脚判断 C/Q 是否为低（不经 SPI，用于驱动期间测量）
bool IolinkPhy_LineLowFast(void);

void IolinkPhy_SetEventCallback(IolinkPhy_EventCallback_TypeDef cb,void *user);

/* 不发送，直接用已登记的缓冲区收一次（同步阻塞） */
IolinkPhy_Status_TypeDef IolinkPhy_RxStartNow(void);

#endif
