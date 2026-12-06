#ifndef IOLINK_CONFIG_H
#define IOLINK_CONFIG_H

/* 周期读：一帧处理完到下一帧之间的间隔（ms） */
#define IOLINK_CYCLE_MS            3u

/* 事务超时 */
#define IOLINK_TX_TIMEOUT_MS       5u
#define IOLINK_RX_TIMEOUT_MS       10u
#define IOLINK_TXN_DEADLINE_MS     10u

/* 重试策略 */
#define IOLINK_MAX_RETRIES         2u
#define IOLINK_ERROR_THRESHOLD     10u

/* 掉线后重新唤醒前的等待（ms） */
#define IOLINK_RECOVER_DELAY_MS    100u

/* 唤醒：122000 波特下 0x00 的 10 个低电平位 ≈ 82us */
#define IOLINK_BAUD_WAKE           122000u
#define IOLINK_BAUD_COM1           4800u
#define IOLINK_BAUD_COM2           38400u
#define IOLINK_BAUD_COM3           230400u

/* CAN 上报：多条 IO-Link 通道挂在同一条总线上，报文靠 ID 区分来源
 *   ID = 功能码 << 4 | 板号
 *   板1=0x611  板2=0x612  板3=0x613  板4=0x614
 * 板号占最低 4 位，范围 1..15（标准帧 11 位，0x61F 是上限）。
 * 烧录前按板子改 IOLINK_BOARD_ID。 */
#define IOLINK_BOARD_ID            2u

/* 功能码：过程数据 */
#define IOLINK_CAN_FUNC_PD         0x061u

/* 拼出实际发送用的标准帧 ID：功能码放高位，板号占最低 4 位 */
#define IOLINK_CAN_PD_ID           ((uint16_t)((IOLINK_CAN_FUNC_PD << 4) | (IOLINK_BOARD_ID & 0x0Fu)))

#endif
