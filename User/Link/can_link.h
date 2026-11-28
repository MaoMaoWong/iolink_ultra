#ifndef CAN_LINK_H
#define CAN_LINK_H

#include <stdint.h>
#include <stdbool.h>

void CanLink_Init(void);

//三字节:PD 低、PD 高、有效位
bool CanLink_SendPd(uint16_t pd,bool valid);

#endif
