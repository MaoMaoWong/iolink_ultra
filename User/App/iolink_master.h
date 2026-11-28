/*
注:1.数据链路层:唤醒建链、周期读过程数据、ISDU 事务的调度
   2.每个 Master_TypeDef 对应一个 IO-Link 端口
   3.收发走 IolPhy,帧编解码走 IL_Frame_*,本层只负责时序和状态机
*/
#ifndef IOLINK_MASTER_H
#define IOLINK_MASTER_H

#include <stdint.h>
#include <stdbool.h>

#include "il_frame.h"

typedef enum{
    MASTER_STATE_OFF=0,
    MASTER_STATE_OPERATE,
    MASTER_STATE_LINK_LOST
}Master_State_TypeDef;

typedef struct{
    void(*OnPd)(void *user,const uint8_t *pd,uint16_t len,bool valid);
    void(*OnState)(void *user,Master_State_TypeDef state);
}Master_Callbacks_TypeDef;

typedef struct{
    uint16_t cycle_ms;          //响应处理后到下一次请求的等待时间
    uint8_t max_retries;
    uint8_t error_threshold;

    Master_State_TypeDef state;
    uint32_t next_cycle_ms;
    uint32_t deadline_ms;
    uint8_t retries;
    uint16_t err_count;

    IL_Frame_TypeDef frame;
    uint8_t tx_buf[8];
    uint8_t rx_buf[8];
    bool txn_active;
    bool isdu_busy;

    volatile bool ev_tx;
    volatile bool ev_rx;
    volatile bool ev_err;
    volatile uint16_t ev_rx_len;
    volatile uint16_t ev_err_bits;

    uint8_t pd[2];
    bool pd_valid;

    Master_Callbacks_TypeDef cb;
    void *user;
}Master_TypeDef;

//初始化后立即执行一次唤醒；失败返回 false 并进入 LINK_LOST
bool Master_Init(Master_TypeDef *m,uint16_t cycle_ms,const Master_Callbacks_TypeDef *cb,void *user);

//主循环调用：推到下一帧、处理事件、超时
void Master_Process(Master_TypeDef *m,uint32_t now_ms);

void Master_Stop(Master_TypeDef *m);

//LINK_LOST 恢复：fallback 0x5A -> 重新唤醒 -> 0x99
bool Master_Recover(Master_TypeDef *m);

//底层 M-sequence 事务,供 ISDU 等上层服务使用
bool Master_Transact(Master_TypeDef *m,IL_RW_TypeDef rw,IL_Channel_TypeDef channel,uint8_t address,IL_Mseq_TypeDef mseq,uint8_t od,uint16_t expect);

#endif
