#include "max14824.h"
#include "board.h"
#include "main.h"
#include "spi.h"
#include "tim.h"

#include <stddef.h>

//板上A0~A3接地,设备地址0x00
#define MAX14824_DEV_DEFAULT (0x00u)
#define MAX14824_SPI_TIMEOUT (2u)

/* SPI1 配置见 Core/Src/spi.c：
 * Master / 2LINES / 16BIT / CPOL=0 / CPHA=1Edge / NSS 软件 /
 * 预分频 128（48MHz/128 = 375kHz）。
 * PA5/6/7 必须保持 SPI1 复用功能，抢成 GPIO 会让外设失效。 */

#define MAX14824_CS_LOW()   HAL_GPIO_WritePin(MAX_CS_PORT, MAX_CS_PIN, GPIO_PIN_RESET)
#define MAX14824_CS_HIGH()  HAL_GPIO_WritePin(MAX_CS_PORT, MAX_CS_PIN, GPIO_PIN_SET)

extern SPI_HandleTypeDef hspi1;
extern TIM_HandleTypeDef htim3;

static volatile uint8_t s_irq_flag;

/* ==================== 内部工具 ==================== */
static Max14824_Status_TypeDef Max14824_DelayUs(uint16_t us);
static Max14824_Status_TypeDef Max14824_Xfer(uint8_t dev,uint8_t reg,uint8_t write,uint8_t data,uint8_t *out);
static Max14824_Status_TypeDef Max14824_ModifyMode(uint8_t dev,uint8_t set,uint8_t clr);

/* TIM3 已经配成 1MHz 自由计数，CNT 就是微秒 */
static Max14824_Status_TypeDef Max14824_DelayUs(uint16_t us)
{
    uint32_t t0 = htim3.Instance->CNT;

    while ((uint32_t)(htim3.Instance->CNT - t0) < (uint32_t)us) {
    }
    return MAX_OK;
}


static Max14824_Status_TypeDef Max14824_Xfer(uint8_t dev, uint8_t reg, uint8_t write,
                                       uint8_t data, uint8_t *out)
{
    uint8_t cmd;
    uint8_t rx;

    /* 命令字节：bit7 = 0 写 / 1 读，bit3..0 = A3..A0，bit1..0 = R1 R0 */
    cmd = (uint8_t)(((write != 0u) ? 0x00u : 0x80u) |
                    ((uint8_t)(dev & 0x0Fu) << 2) |
                    (uint8_t)(reg & 0x03u));

    MAX14824_CS_LOW();
    (void)Max14824_DelayUs(3u);

    /* 16 bit 一次发完：命令字节 + 数据字节，中间不松 CS */
    {
        uint16_t txw = (uint16_t)(((uint16_t)cmd << 8) |
                                  (uint16_t)(write ? data : 0x00u));
        uint16_t rxw = 0xFFFFu;

        if (HAL_SPI_TransmitReceive(&hspi1, (uint8_t *)&txw, (uint8_t *)&rxw,
                                    1u, MAX14824_SPI_TIMEOUT) != HAL_OK) {
            MAX14824_CS_HIGH();
            return MAX_ERR_SPI;
        }
        rx = (uint8_t)(rxw & 0xFFu);
    }

    (void)Max14824_DelayUs(3u);
    MAX14824_CS_HIGH();
    (void)Max14824_DelayUs(5u);

    if (out != NULL) {
        *out = rx;
    }
    return MAX_OK;
}

/* Mode 是读改写：D4..D2 是只读故障位，写回去也不会变 */
static Max14824_Status_TypeDef Max14824_ModifyMode(uint8_t dev, uint8_t set, uint8_t clr)
{
    uint8_t mode = 0u;
    Max14824_Status_TypeDef ret;

    ret = Max14824_Xfer(dev, MAX_REG_MODE, 0u, 0u, &mode);
    if (ret != MAX_OK) {
        return ret;
    }
    mode = (uint8_t)((mode | set) & (uint8_t)~clr);
    return Max14824_Xfer(dev, MAX_REG_MODE, 1u, mode, NULL);
}

/* ==================== 寄存器读写 ==================== */
Max14824_Status_TypeDef Max14824_WriteReg(uint8_t reg, uint8_t val)
{
    return Max14824_Xfer(MAX14824_DEV_DEFAULT, reg, 1u, val, NULL);
}

Max14824_Status_TypeDef Max14824_ReadReg(uint8_t reg, uint8_t *val)
{
    if (val == NULL) {
        return MAX_ERR_PARAM;
    }
    return Max14824_Xfer(MAX14824_DEV_DEFAULT, reg, 0u, 0u, val);
}

/* 读 Status 会清掉 D3..D0 的中断位 */
Max14824_Status_TypeDef Max14824_ReadStatus(Max14824_Regs_TypeDef *st)
{
    uint8_t raw = 0u;
    Max14824_Status_TypeDef ret;

    if (st == NULL) {
        return MAX_ERR_PARAM;
    }

    ret = Max14824_Xfer(MAX14824_DEV_DEFAULT, MAX_REG_STATUS, 0u, 0u, &raw);
    if (ret != MAX_OK) {
        return ret;
    }

    st->otemp    = ((raw & MAX_ST_OTEMP) != 0u)       ? 1u : 0u;
    st->uv24     = ((raw & MAX_ST_UV24) != 0u)        ? 1u : 0u;
    st->uv33     = ((raw & MAX_ST_UV33) != 0u)        ? 1u : 0u;
    st->cq_fault = ((raw & MAX_ST_CQFAULT_INT) != 0u) ? 1u : 0u;
    st->q_lvl    = ((raw & MAX_ST_QLVL) != 0u)        ? 1u : 0u;
    st->di_lvl   = ((raw & MAX_ST_DILVL) != 0u)       ? 1u : 0u;
    return MAX_OK;
}

/* 读 C/Q 线当前是不是低：q_lvl 本身就是"C/Q 低 = 1"
 * 注意：内部走 ReadStatus，会把中断位清掉 */
Max14824_Status_TypeDef Max14824Bsp_GetLineLow(uint8_t *low)
{
    Max14824_Regs_TypeDef st;
    Max14824_Status_TypeDef ret;

    if (low == NULL) {
        return MAX_ERR_PARAM;
    }
    ret = Max14824_ReadStatus(&st);
    if (ret != MAX_OK) {
        return ret;
    }
    *low = st.q_lvl;
    return MAX_OK;
}

/* ==================== 初始化 / 复位 ==================== */
Max14824_Status_TypeDef Max14824_Reset(uint8_t dev)
{
    Max14824_Status_TypeDef ret;

    /* 软复位：所有寄存器回默认，状态寄存器清空，IRQ 释放 */
    ret = Max14824_Xfer(dev, MAX_REG_MODE, 1u, MAX_MODE_RST, NULL);
    if (ret != MAX_OK) {
        return ret;
    }

    (void)Max14824_DelayUs(1000u);      /* 复位保持 1ms */

    return Max14824_Xfer(dev, MAX_REG_MODE, 1u, 0u, NULL);
}

/* 照参考固件 iolink_bb.c：芯片配置只有一步——
 *     m14_write(1, 0x50u);   delay_us(200);
 * 不写 DIOConfig、不写 Mode、不置 C/QDEn/Q、也不做软复位。
 * 驱动器完全由 TXEN(PB14) 手动控制，C/Q 直接跟随 TXC。 */
Max14824_Status_TypeDef Max14824_Init(void)
{
    Max14824_Status_TypeDef ret;

    /* PA5/6/7 保持 SPI1 复用功能，MX_SPI1_Init() 已经在 main 里调过，
     * 这里只把 CS 拉高 */
    MAX14824_CS_HIGH();

    ret = Max14824_WriteReg(MAX_REG_CQCONFIG,
                            (uint8_t)(MAX_CQ_PUSHPULL | MAX_CQ_HISLEW));
    if (ret != MAX_OK) {
        return ret;
    }

    /* 回读自检：读不回刚写进去的值就说明 SPI 链路是死的（引脚没配成复用、
     * 片选没接、MISO 断线……），早报出来比后面位宽标定跑偏好查得多。 */
    {
        uint8_t rb = 0u;
        const uint8_t want = (uint8_t)(MAX_CQ_PUSHPULL | MAX_CQ_HISLEW);

        ret = Max14824_ReadReg(MAX_REG_CQCONFIG, &rb);
        if (ret != MAX_OK) {
            return ret;
        }
        if (rb != want) {
            return MAX_ERR_SPI;
        }
    }

    (void)Max14824_DelayUs(200u);
    return MAX_OK;
}

/* ==================== SIO ==================== */
Max14824_Status_TypeDef Max14824_SetSioOutput(uint8_t level)
{
    uint8_t cfg = (uint8_t)(MAX_CQ_PUSHPULL | MAX_CQ_DRVEN);

    if (level != 0u) {
        cfg |= MAX_CQ_Q;
    }
    /* Q=1 -> C/Q 高；Q=0 -> C/Q 低（TXC/TXQ 空闲为高时才成立） */
    return Max14824_WriteReg(MAX_REG_CQCONFIG, cfg);
}

/* ==================== SDCI ====================
 * 本板实测（用 pyocd 逐项验证）：
 *   0x50 = C/Q_PP|HiSlew，C/QDEn=0  -> 驱动器由 TXEN 控制。
 *          TXEN=1 能正常驱动总线（TXC 1:1 传到 C/Q），
 *          但 TXEN=0 释放后驱动器关断、总线浮空、被设备拉低。
 *   0x18 = C/Q_PP|C/QDEn，C/QDEn=1 -> 驱动器常开（忽略 TXEN），
 *          推挽输出由 Q/TXC 决定，释放后仍保持高电平（正确空闲态）。
 *
 * 所以空闲/接收阶段用 0x18 保持总线为高，
 * 发送阶段用 0x50 + TXEN 控制方向。 */
Max14824_Status_TypeDef Max14824_SetSdci(uint32_t baud)
{
    uint8_t cfg = (uint8_t)(MAX_CQ_PUSHPULL | MAX_CQ_HISLEW);

    if ((baud != 4800u) && (baud != 38400u) && (baud != 230400u)) {
        return MAX_ERR_PARAM;
    }

    return Max14824_WriteReg(MAX_REG_CQCONFIG, cfg);
}

/* 空闲态配置：驱动器常开、推挽、TXC 高 -> C/Q 高。
 * 用于唤醒之后和设备应答期间，避免总线浮空被拉低。 */
Max14824_Status_TypeDef Max14824_SetIdle(void)
{
    return Max14824_WriteReg(MAX_REG_CQCONFIG,
                             (uint8_t)(MAX_CQ_PUSHPULL | MAX_CQ_DRVEN | MAX_CQ_HISLEW));
}

/* 只改 C/QDEn 位：唤醒期间保持驱动器常开，对应 2024 版 L6360 的 EN_C/Q 一直拉高 */
Max14824_Status_TypeDef Max14824_SetDriverEnable(uint8_t enable)
{
    uint8_t cfg = 0u;
    Max14824_Status_TypeDef ret;

    ret = Max14824_Xfer(MAX14824_DEV_DEFAULT, MAX_REG_CQCONFIG, 0u, 0u, &cfg);
    if (ret != MAX_OK) {
        return ret;
    }

    if (enable != 0u) {
        cfg |= MAX_CQ_DRVEN;
    } else {
        cfg &= (uint8_t)~MAX_CQ_DRVEN;
    }

    return Max14824_Xfer(MAX14824_DEV_DEFAULT, MAX_REG_CQCONFIG, 1u, cfg, NULL);
}

Max14824_Status_TypeDef Max14824_DriverOff(uint8_t dev)
{
    return Max14824_Xfer(dev, MAX_REG_CQCONFIG, 1u, MAX_CQ_PUSHPULL, NULL);
}

/* ==================== 唤醒 ====================
 * 手册 p17：唤醒极性生成的前置条件是 WUEN 低、TXEN 低且 C/QDEn=0、Q=0、TXC/TXQ 高。
 * 之后把 WUEN 拉高（或软件置 Mode.WuEnBit），再在 TXC 上打一个 高->低 80us 脉冲，
 * 芯片就会自动判断设备当前的 C/Q 极性并产生正确的唤醒脉冲。
 *
 * 本板 WUEN 引脚虚焊，所以用软件位 Mode.WuEnBit=1 走同一条内部通路。 */
Max14824_Status_TypeDef Max14824_EnableWakeupGen(uint8_t dev)
{
    return Max14824_ModifyMode(dev, MAX_MODE_WUEN, 0u);
}

Max14824_Status_TypeDef Max14824_DisableWakeupGen(uint8_t dev)
{
    return Max14824_ModifyMode(dev, 0u, MAX_MODE_WUEN);
}

/* ==================== 中断 ==================== */
void Max14824_OnIrq(void)
{
    s_irq_flag = 1u;
}

uint8_t Max14824_TakeIrq(void)
{
    uint8_t f = s_irq_flag;

    s_irq_flag = 0u;
    return f;
}
