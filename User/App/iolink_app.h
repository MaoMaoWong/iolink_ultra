/*
注:1.应用层入口,把 Bsp/Protocol/Master/Link 串起来
   2.初始化顺序:MAX14824 -> PHY -> Master(内部完成唤醒和进 OPERATE)
   3.主循环每轮调一次 IolinkApp_Tick,内部负责掉线恢复和距离单位检查
*/
#ifndef IOLINK_APP_H
#define IOLINK_APP_H

#include <stdint.h>
#include <stdbool.h>

//外设初始化完成后调用:MAX14824 -> PHY -> Master(含唤醒)
void IolinkApp_Init(void);

//主循环调用
void IolinkApp_Tick(void);

bool IolinkApp_IsOperate(void);
bool IolinkApp_GetPd(uint16_t *pd);
bool IolinkApp_GetPdValid(void);

#endif
