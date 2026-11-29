/*
注:1.ISDU(I-Service)读写,跑在 IO-Link 的 ISDU 通道上
   2.阻塞接口,只能在主循环调用,不要放进 OnPd 回调
   3.写路径不可靠:写成功后的下一次事务必失败,必须回读确认、不符重写
*/
#ifndef IOLINK_ISDU_H
#define IOLINK_ISDU_H

#include "iolink_master.h"

IOLINK_Status_TypeDef ISDU_Write8(Master_TypeDef *m,uint8_t index,uint8_t data);

IOLINK_Status_TypeDef ISDU_Read(Master_TypeDef *m,uint8_t index,uint8_t *buf,uint8_t cap,uint8_t *out_len);

#endif
