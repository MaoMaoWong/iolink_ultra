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

/* CAN 上报 */
#define IOLINK_CAN_PD_ID           0x061u

#endif
