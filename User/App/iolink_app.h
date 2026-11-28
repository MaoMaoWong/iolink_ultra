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
