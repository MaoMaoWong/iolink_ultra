/*
注:1.IO-Link 的 6bit 校验折叠,种子 0x52
   2.纯函数,无状态,可以单独测试
*/
#ifndef IOLINK_CKS_H
#define IOLINK_CKS_H

#include <stdint.h>

//8bit -> 6bit 折叠
uint8_t IOLINK_Cks6(uint8_t x);

//对一段字节做异或后折叠,种子 0x52
uint8_t IOLINK_Cks6Octets(const uint8_t *octets,uint8_t count);

#endif
