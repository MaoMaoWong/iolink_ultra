/*
注:1.IO-Link 协议层共用的基础类型、常量和返回码
   2.只放与具体硬件无关的东西,Bsp/App 都依赖它
   3.校验种子和 PD 上限也在这里,改动前先确认 IO-Link 规范
*/
#ifndef IOLINK_TYPES_H
#define IOLINK_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//6bit校验的种子(IO-Link规定值)
#define IOLINK_CKS_SEED 0x52u

//单个方向的PD上限,这里给IO-Link上限留余量
#ifndef IOLINK_PD_MAX
#define IOLINK_PD_MAX 32u
#endif

//M-sequence地址字段
#define IOLINK_ADDR_MAX 0x1Fu

typedef enum{
    IOLINK_OK=0,
    IOLINK_ERR_PARAM,
    IOLINK_ERR_CHECKSUM,
    IOLINK_ERR_FRAME,
    IOLINK_ERR_TIMEOUT,
    IOLINK_ERR_BUSY,
    IOLINK_ERR_LINE,
    IOLINK_ERR_DEVICE,
    IOLINK_ERR_HW
}IOLINK_Status_TypeDef;

typedef enum{
    IOLINK_CH_PROCESS=0,
    IOLINK_CH_PAGE=1,
    IOLINK_CH_DIAG=2,
    IOLINK_CH_ISDU=3
}IOLINK_Channel_TypeDef;

typedef enum{
    IOLINK_RW_WRITE=0,
    IOLINK_RW_READ=1
}IOLINK_RW_TypeDef;

typedef enum{
    IOLINK_MSEQ_0=0,
    IOLINK_MSEQ_1=1,
    IOLINK_MSEQ_2=2,
    IOLINK_MSEQ_3=3
}IOLINK_Mseq_TypeDef;

#endif
