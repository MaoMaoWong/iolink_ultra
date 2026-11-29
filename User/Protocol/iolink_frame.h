/*
注:1.负责 IO-Link M-sequence 的组帧与解析(MC/CKT/OD/PD/CKS)
   2.只做纯字节处理,不碰硬件;收发时机由 App 层的 Master 负责
   3.帧格式以 D:\LIMITI\IO_Link_Master 的 iolink_master_dl.c 为准
*/
#ifndef IOLINK_FRAME_H
#define IOLINK_FRAME_H

#include "iolink_types.h"

typedef struct{
    IOLINK_RW_TypeDef rw;
    IOLINK_Channel_TypeDef channel;
    IOLINK_Mseq_TypeDef mseq;
    uint8_t address;
    uint8_t od;
    uint8_t pd[IOLINK_PD_MAX];
    uint8_t pd_len;
    uint8_t cks_raw;
    bool pd_valid;
    bool event;
}IOLINK_Frame_TypeDef;

size_t IOLINK_Frame_BuildReq(const IOLINK_Frame_TypeDef *f,uint8_t *buf,size_t cap);

IOLINK_Status_TypeDef IOLINK_Frame_ParseRsp(IOLINK_Frame_TypeDef *f,const uint8_t *buf,size_t len);

#endif
