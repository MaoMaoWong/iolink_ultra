#ifndef IL_FRAME_H
#define IL_FRAME_H

#include "il_types.h"

typedef struct{
    IL_RW_TypeDef rw;
    IL_Channel_TypeDef channel;
    IL_Mseq_TypeDef mseq;
    uint8_t address;
    uint8_t od;
    uint8_t pd[IL_PD_MAX];
    uint8_t pd_len;
    uint8_t cks_raw;
    bool pd_valid;
    bool event;
}IL_Frame_TypeDef;

size_t IL_Frame_BuildReq(const IL_Frame_TypeDef *f,uint8_t *buf,size_t cap);

IL_Status_TypeDef IL_Frame_ParseRsp(IL_Frame_TypeDef *f,const uint8_t *buf,size_t len);

#endif
