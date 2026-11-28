/*
注:1.应用层入口,把 Bsp/Protocol/Master/Link 串起来
   2.初始化顺序:MAX14824 -> PHY -> Master(内部完成唤醒和进 OPERATE)
   3.主循环每轮调一次 IolApp_Tick,内部负责掉线恢复和距离单位检查
*/
#ifndef IOLINK_APP_H
#define IOLINK_APP_H

#include <stdint.h>
#include <stdbool.h>

//外设初始化完成后调用:MAX14824 -> PHY -> Master(含唤醒)
void IolApp_Init(void);

//主循环调用
void IolApp_Tick(void);

bool IolApp_IsOperate(void);
bool IolApp_GetPd(uint16_t *pd);
bool IolApp_GetPdValid(void);

#endif
