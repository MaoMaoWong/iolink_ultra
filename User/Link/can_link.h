/*
注:1.过程数据的 CAN 上报
   2.标准帧，ID = 板号<<8 | 0x61（板1=0x1061，板2=0x2061，以此类推），
     DLC 3:PD 低字节、PD 高字节、有效位
   3.板号在 iolink_config.h 的 IOLINK_BOARD_ID 改，烧录前务必按板子设置
   4.总线没有其它节点应答时发送会挂起并最终 bus-off,发送前有检查
*/
#ifndef CAN_LINK_H
#define CAN_LINK_H

#include <stdint.h>
#include <stdbool.h>

void CanLink_Init(void);

//三字节:PD 低、PD 高、有效位
bool CanLink_SendPd(uint16_t pd,bool valid);

#endif
