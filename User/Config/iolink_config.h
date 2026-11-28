#ifndef IOLINK_CONFIG_H
#define IOLINK_CONFIG_H

/* 周期读：一帧处理完到下一帧之间的间隔（ms） */
#define IOL_CYCLE_MS            3u

/* 事务超时 */
#define IOL_TX_TIMEOUT_MS       5u
#define IOL_RX_TIMEOUT_MS       10u
#define IOL_TXN_DEADLINE_MS     10u

/* 重试策略 */
#define IOL_MAX_RETRIES         2u
#define IOL_ERROR_THRESHOLD     10u

/* 掉线后重新唤醒前的等待（ms） */
#define IOL_RECOVER_DELAY_MS    100u

/* 唤醒：122000 波特下 0x00 的 10 个低电平位 ≈ 82us */
#define IOL_BAUD_WAKE           122000u
#define IOL_BAUD_COM1           4800u
#define IOL_BAUD_COM2           38400u
#define IOL_BAUD_COM3           230400u

/* CAN 上报 */
#define IOL_CAN_PD_ID           0x061u

#endif
