/*
注:1.过程数据的 CAN 上报
   2.标准帧 0x061,DLC 3:PD 低字节、PD 高字节、有效位
   3.总线没有其它节点应答时发送会挂起并最终 bus-off,发送前有检查
*/
#ifndef CAN_LINK_H
#define CAN_LINK_H

#include <stdint.h>
#include <stdbool.h>

void CanLink_Init(void);

//三字节:PD 低、PD 高、有效位
bool CanLink_SendPd(uint16_t pd,bool valid);

#endif
