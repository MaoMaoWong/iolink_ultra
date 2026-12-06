#ifndef IOLINK_CONFIG_H
#define IOLINK_CONFIG_H

//周期读：一帧处理完到下一帧之间的间隔
#define IOLINK_CYCLE_MS            3u

//事务超时
#define IOLINK_TX_TIMEOUT_MS       5u
#define IOLINK_RX_TIMEOUT_MS       10u
#define IOLINK_TXN_DEADLINE_MS     10u

//重试策略
#define IOLINK_MAX_RETRIES         2u
#define IOLINK_ERROR_THRESHOLD     10u

//掉线后重新唤醒前的等待
#define IOLINK_RECOVER_DELAY_MS    100u

//唤醒：122000 波特下 0x00 的 10 个低电平位 ≈ 82us
#define IOLINK_BAUD_WAKE           122000u
#define IOLINK_BAUD_COM1           4800u
#define IOLINK_BAUD_COM2           38400u
#define IOLINK_BAUD_COM3           230400u

//多条 IO-Link 通道挂在同一条 CAN 总线上，报文靠 ID 区分来源
//  ID = 板号 << 8 | 功能码    板1=0x161 板2=0x261 板3=0x361 板4=0x461
//  ⚠ 标准帧只有 11 位（上限 0x7FF），所以板号只能 1..7；8 以上会超限
//  ⚠ 烧录前按板子改这个值，四块板用同一个板号会让主板分不清数据来源
#define IOLINK_BOARD_ID            1u

//功能码：过程数据
#define IOLINK_CAN_FUNC_PD         0x061u

//拼出实际发送用的标准帧 ID
#define IOLINK_CAN_PD_ID           ((uint16_t)((IOLINK_BOARD_ID << 8) | IOLINK_CAN_FUNC_PD))

//板号范围检查：上限是 7 不是 15，11 位 ID 装不下 8<<8
#if (IOLINK_BOARD_ID < 1u) || (IOLINK_BOARD_ID > 7u)
#error "IOLINK_BOARD_ID 必须在 1..7 之间（标准帧 ID 只有 11 位）"
#endif

#endif
