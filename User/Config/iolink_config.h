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

/* ==================== CAN 上报 ====================
 * 多条 IO-Link 通道挂在同一条 CAN 总线上，报文靠 ID 区分来源。
 *
 *   ID = 板号 << 8 | 功能码
 *
 *   板 1 -> 0x1061    板 2 -> 0x2061
 *   板 3 -> 0x3061    板 4 -> 0x4061
 *
 * 高位段留给板号，0x0xx 段空着给以后可能加的广播/公共报文。
 *
 * ⚠ 烧录前必须按板子改 IOLINK_BOARD_ID：1、2、3、4。
 *   四块板用同一个板号会导致主板分不清数据来自哪一路（而且不会报错，
 *   只会看到数值在几个值之间乱跳）。
 */
#define IOLINK_BOARD_ID            1u

/* 功能码：过程数据 */
#define IOLINK_CAN_FUNC_PD         0x061u

/* 拼出实际发送用的标准帧 ID */
#define IOLINK_CAN_PD_ID           ((uint16_t)((IOLINK_BOARD_ID << 8) | IOLINK_CAN_FUNC_PD))

/* 板号范围检查，编错直接编译失败，别等到总线上才发现 */
#if (IOLINK_BOARD_ID < 1u) || (IOLINK_BOARD_ID > 15u)
#error "IOLINK_BOARD_ID 必须在 1..15 之间"
#endif

#endif
