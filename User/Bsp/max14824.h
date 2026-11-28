/*
注:1.MAX14824 IO-Link 主站收发器的寄存器访问和工作模式控制
   2.SPI 走硬件 SPI1(一帧 16bit),GPIO 位模拟保留作兜底
   3.Init 会回读 CQConfig 自检,读不回 0x50 返回 MAX_ERR_SPI
*/
#ifndef MAX14824_H
#define MAX14824_H

#include <stdint.h>

//wow,依旧和寄存器打交道
//定义寄存器地址
#define MAX_REG_STATUS 0u
#define MAX_REG_CQCONFIG 1u
#define MAX_REG_DIOCONFIG 2u
#define MAX_REG_MODE 3u
//定义状态寄存器的位域
#define MAX_ST_OTEMP        (1u<<0)
#define MAX_ST_UV24         (1u<<1)
#define MAX_ST_UV33         (1u<<2)
#define MAX_ST_CQFAULT_INT  (1u<<3)
#define MAX_ST_QLVL         (1u<<4)
#define MAX_ST_DILVL        (1u<<5)
//定义CQCONFIG寄存器的位域
#define MAX_CQ_RXFILTER     (1u<<7)
#define MAX_CQ_HISLEW       (1u<<6)
#define MAX_CQ_NPN          (1u<<5)//NPN=1,PNP=0
#define MAX_CQ_PUSHPULL     (1u<<4)
#define MAX_CQ_DRVEN        (1u<<3)
#define MAX_CQ_Q            (1u<<2)
#define MAX_CQ_RXDIS        (1u<<1)
#define MAX_CQ_LOAD         (1u<<0)
//定义DIOCONFIG寄存器的位域
#define MAX_DIO_LIDIS       (1u<<1)
#define MAX_DIO_DILOAD      (1u<<0)
//定义MODE寄存器的位域
#define MAX_MODE_RST        (1u<<7)
#define MAX_MODE_WUEN       (1u<<6)
#define MAX_MODE_CQFAULT    (1u<<4)
#define MAX_MODE_UV24       (1u<<3)
#define MAX_MODE_OTEMP      (1u<<2)
#define MAX_MODE_UV33EN     (1u<<1)
#define MAX_MODE_LDO33DIS   (1u<<0)

//函数返回码
typedef enum{
    MAX_OK = 0,
    MAX_ERR_SPI,//SPI没回OK
    MAX_ERR_PARAM,//空指针/非法参数
    MAX_ERR_STATE,//状态不允许(比如uart还在发就复位)
}Max14824_Status_TypeDef;

//一次读回来的状态
typedef struct{
    uint8_t otemp;
    uint8_t uv24;
    uint8_t uv33;
    uint8_t cq_fault;
    uint8_t q_lvl;//反相:C/Q低=1,高=0
    uint8_t di_lvl;
}Max14824_Regs_TypeDef;

Max14824_Status_TypeDef Max14824_Init(void);
Max14824_Status_TypeDef Max14824_WriteReg(uint8_t reg,uint8_t val);
Max14824_Status_TypeDef Max14824_ReadReg(uint8_t reg,uint8_t *val);
Max14824_Status_TypeDef Max14824_ReadStatus(Max14824_Regs_TypeDef *st);
Max14824_Status_TypeDef Max14824Bsp_GetLineLow(uint8_t *low);

Max14824_Status_TypeDef Max14824_SetSioOutput(uint8_t level);//SIO,保证输出电平

Max14824_Status_TypeDef Max14824_SetSdci(uint32_t baud);//SDCI,写cqcconfig
//空闲态：C/QDEn=1 驱动器常开推挽，TXC 高 -> C/Q 高（避免总线浮空）
Max14824_Status_TypeDef Max14824_SetIdle(void);

//只改 C/QDEn 位，保留其它配置。唤醒期间需要驱动器常开来模拟 L6360 的 EN 保持
Max14824_Status_TypeDef Max14824_SetDriverEnable(uint8_t enable);

Max14824_Status_TypeDef Max14824_DriverOff(uint8_t dev);
Max14824_Status_TypeDef Max14824_Reset(uint8_t dev);//清C/QDEn/Q,要确认uart不在发送

Max14824_Status_TypeDef Max14824_EnableWakeupGen(uint8_t dev);//置 Mode.WuEnBit，进入唤醒极性自动判断
Max14824_Status_TypeDef Max14824_DisableWakeupGen(uint8_t dev);//清 Mode.WuEnBit，退出唤醒生成

void Max14824_OnIrq(void);
uint8_t Max14824_TakeIrq(void);

#endif
