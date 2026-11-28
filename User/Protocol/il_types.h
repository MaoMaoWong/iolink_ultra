/*
注:1.IO-Link 协议层共用的基础类型、常量和返回码
   2.只放与具体硬件无关的东西,Bsp/App 都依赖它
   3.校验种子和 PD 上限也在这里,改动前先确认 IO-Link 规范
*/
#ifndef IL_TYPES_H
#define IL_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

//6bit校验的种子(IO-Link规定值)
#define IL_CKS_SEED 0x52u

//单个方向的PD上限,这里给IO-Link上限留余量
#ifndef IL_PD_MAX
#define IL_PD_MAX 32u
#endif

//M-sequence地址字段
#define IL_ADDR_MAX 0x1Fu

typedef enum{
    IL_OK=0,
    IL_ERR_PARAM,
    IL_ERR_CHECKSUM,
    IL_ERR_FRAME,
    IL_ERR_TIMEOUT,
    IL_ERR_BUSY,
    IL_ERR_LINE,
    IL_ERR_DEVICE,
    IL_ERR_HW
}IL_Status_TypeDef;

typedef enum{
    IL_CH_PROCESS=0,
    IL_CH_PAGE=1,
    IL_CH_DIAG=2,
    IL_CH_ISDU=3
}IL_Channel_TypeDef;

typedef enum{
    IL_RW_WRITE=0,
    IL_RW_READ=1
}IL_RW_TypeDef;

typedef enum{
    IL_MSEQ_0=0,
    IL_MSEQ_1=1,
    IL_MSEQ_2=2,
    IL_MSEQ_3=3
}IL_Mseq_TypeDef;

#endif
