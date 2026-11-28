#include "iolink_phy.h"
#include "board.h"
#include "max14824.h"
#include "tim.h"

#include <stddef.h>

/* 位模拟收发。
 * 本板实测（与参考固件一致）：
 *   C/Q = TXC   （同相）      空闲高，起始位低 —— 标准 UART
 *   RX  = C/Q   （同相）      PB11 高 = C/Q 高，不需要取反
 *   TXEN 高 = 驱动器接管总线，低 = 释放
 * 所以收发都用 GPIO 位模拟，PB10/PB14 上电后一直是普通输出，
 * 中间不再切换复用功能，避免 TXC 上出现毛刺。 */

static struct{
    uint8_t *rx_buf;
    uint16_t rx_len;
    bool rx_armed;
    bool tx_busy;
    uint32_t baud;
    uint16_t bit_us;          /* 标称位宽，解码用 */
    uint16_t bit_delay_us;    /* 实际延时值，发送用（标定后收敛） */
    IolPhy_EventCallback_TypeDef cb;
    void *user;
}s_phy;

static void IolPhy_Emit(IolPhy_Event_TypeDef event,uint16_t arg){
    if(s_phy.cb!=NULL){
        s_phy.cb(s_phy.user,event,arg);
    }
}

static void IolPhy_TxBit(uint8_t level);

void IolPhy_DelayUs(uint32_t us){
    uint32_t t0=htim3.Instance->CNT;

    while((uint32_t)(htim3.Instance->CNT-t0)<us){
    }
}

static void IolPhy_PinToGpio(GPIO_TypeDef *port,uint16_t pin){
    GPIO_InitTypeDef g={0};

    g.Pin=pin;
    g.Mode=GPIO_MODE_OUTPUT_PP;
    g.Pull=GPIO_NOPULL;
    g.Speed=GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(port,&g);
}

void IolPhy_TxPinToGpio(void){
    IolPhy_PinToGpio(IOL_TX_PORT,IOL_TX_PIN);
}

/* RX(PB11) 从 USART3_RX 复用功能抢回来做普通输入，无上拉。
 * 参考固件 GPIOB_PUPDR 清掉 PB11 的上下拉、MODER 设成输入。 */
void IolPhy_RxPinToInput(void){
    GPIO_InitTypeDef g={0};

    g.Pin=IOL_RX_PIN;
    g.Mode=GPIO_MODE_INPUT;
    g.Pull=GPIO_NOPULL;
    HAL_GPIO_Init(IOL_RX_PORT,&g);
}

void IolPhy_DePinToGpio(void){
    IolPhy_PinToGpio(IOL_DE_PORT,IOL_DE_PIN);
    HAL_GPIO_WritePin(IOL_DE_PORT,IOL_DE_PIN,GPIO_PIN_RESET);
}

/* 位宽标定：反复量一个字节（11 位）的实际耗时，
 * 调整 bit_delay_us 直到每位周期逼近标称位宽（1e6/baud）。
 * GPIO 写入 + 循环开销都被自动补偿掉。
 * 注意只调 bit_delay_us，bit_us 保持标称值给解码用。 */
static void IolPhy_CalibrateBit(void){
    uint32_t target=(uint32_t)s_phy.bit_us;
    uint8_t iter;

    s_phy.bit_delay_us=s_phy.bit_us;

    for(iter=0u;iter<5u;iter++){
        uint32_t c0=htim3.Instance->CNT;
        uint16_t k;
        uint32_t actual;
        uint32_t per_bit;
        int32_t err;

        for(k=0u;k<11u;k++){
            IolPhy_TxBit(1u);
        }
        actual=(uint32_t)(htim3.Instance->CNT-c0);
        per_bit=(actual+5u)/11u;

        err=(int32_t)per_bit-(int32_t)target;
        if(err==0){
            break;
        }
        if(err>0){
            uint32_t d=(uint32_t)s_phy.bit_delay_us;
            uint32_t cut=(uint32_t)err;
            s_phy.bit_delay_us=(uint16_t)((d>cut+1u)?(d-cut):2u);
        }else{
            s_phy.bit_delay_us=(uint16_t)(s_phy.bit_delay_us+1u);
        }
    }
}

/* 只记波特率，不再动 USART3。
 * 收发全走 GPIO，USART3 只是占着 PB10/PB11/PB14 的复用功能，
 * 把引脚抢回来之后硬件外设不参与任何时序。 */
IolPhy_Status_TypeDef IolPhy_SetBaud(uint32_t baud){
    if(baud==0u){
        return IOLPHY_ERR_PARAM;
    }

    if(baud==4800u||baud==38400u||baud==230400u){
        (void)Max14824_SetSdci(baud);
    }

    /* 11 位（8E1）-> 1e6/baud 微秒，四舍五入 */
    s_phy.bit_us=(uint16_t)((1000000u+(baud/2u))/baud);
    s_phy.baud=baud;

    /* 换速率后重新标定发送延时 */
    IolPhy_CalibrateBit();
    return IOLPHY_OK;
}

void IolPhy_Init(void){
    s_phy.rx_buf=NULL;
    s_phy.rx_len=0u;
    s_phy.rx_armed=false;
    s_phy.tx_busy=false;
    s_phy.bit_us=26u;           /* 标称位宽（解码用） */
    s_phy.bit_delay_us=24u;     /* 发送延时初值，下面标定收敛 */
    s_phy.cb=NULL;
    s_phy.user=NULL;

    /* 把 TXC / TXEN 从 USART3 的复用功能抢回来，之后一直当普通输出用；
     * RX 也抢成普通输入（参考固件就是这么做的） */
    IolPhy_TxPinToGpio();
    IolPhy_RxPinToInput();
    IolPhy_DePinToGpio();
    HAL_GPIO_WritePin(IOL_TX_PORT,IOL_TX_PIN,GPIO_PIN_SET);   /* TXC 高 = C/Q 高 = 空闲 */

    (void)IolPhy_SetBaud(38400u);   /* 内部会做位宽标定 */
}

IolPhy_Status_TypeDef IolPhy_RxArm(uint8_t *buf,uint16_t len){
    if(buf==NULL||len==0u){
        return IOLPHY_ERR_PARAM;
    }
    if(s_phy.tx_busy){
        return IOLPHY_ERR_BUSY;
    }
    s_phy.rx_buf=buf;
    s_phy.rx_len=len;
    s_phy.rx_armed=true;
    return IOLPHY_OK;
}

/* 极性（以参考固件 iolink_bb 在本板实测通过为准）：
 *
 *   TXC=1 -> C/Q 高   RX=1（设备空闲/应答态）
 *   TXC=0 -> C/Q 低   RX=0
 *
 * 即 TXC 与 C/Q **同相**，标准 UART 波形直接输出。
 * 参考固件在本板稳定解出 0x17 0x1B，其空闲态 TXC=0/RX=1
 * 与"设备空闲 C/Q 高"一致。
 *
 * 注意：用 0x18(C/QDEn=1) 强制推挽时测到的极性是反的，那是芯片
 * 常开模式的内部行为，与 0x50+TXEN 正常工作模式不同，不能混用。 */

/* 位周期。38400 波特标称 26.04us。
 * 实测：GPIO 写入 + 循环开销会让位宽变成 28~29us（偏差 9%），
 * UART 只容得下 3%，所以发送延时用 24us 起步，
 * 再由 IolPhy_Init 里的标定写进 s_phy.bit_delay_us 收敛。
 *
 * 注意区分两个量：
 *   s_phy.bit_us       = 标称位宽（26），解码时按它算比特中心
 *   s_phy.bit_delay_us = 实际延时值（24 起，标定后收敛），发送时用 */
static void IolPhy_TxBit(uint8_t level){
    HAL_GPIO_WritePin(IOL_TX_PORT,IOL_TX_PIN,
                      level?GPIO_PIN_SET:GPIO_PIN_RESET);
    IolPhy_DelayUs(s_phy.bit_delay_us);
}

/* 发一个字节：标准 8E1，TXC 正相 */
static void IolPhy_TxByteBitBang(uint8_t d){
    uint8_t i;
    uint8_t p=0u;

    IolPhy_TxBit(0u);                       /* start: C/Q 低 */
    for(i=0u;i<8u;i++){
        uint8_t b=(uint8_t)((d>>i)&1u);
        p^=b;
        IolPhy_TxBit(b);                    /* LSB first */
    }
    IolPhy_TxBit(p);                        /* even parity */
    IolPhy_TxBit(1u);                       /* stop: C/Q 高 */
}

/* C/Q 电平：RX 与 C/Q 同相，RX=1 表示高 */
static uint8_t IolPhy_LineBit(void){
    return (uint8_t)((GPIOB->IDR>>11)&1u);
}

/* ==================== 边沿捕获 + 离线解码 ====================
 * 照参考固件的 capture() / decode_capture.py：
 *   1) 录下每个 C/Q 跳变，存 (电平<<16)|间隔us
 *   2) 事后建时间轴，找起始位，在比特中点采样
 * 这比"等起始位再同步采样"稳：不会因为第一位判断偏了就整帧崩掉。 */
#define IOLPHY_MAX_EDGES 64u
#define IOLPHY_MAX_SEGS  (IOLPHY_MAX_EDGES+1u)

static uint32_t s_edges[IOLPHY_MAX_EDGES];   /* (level<<16)|dt_us */
static uint16_t s_edge_n;

/* 段表：每一段的起始时刻 / 电平 / 时长 */
static uint32_t s_seg_t[IOLPHY_MAX_SEGS];
static uint8_t  s_seg_lv[IOLPHY_MAX_SEGS];
static uint32_t s_seg_dt[IOLPHY_MAX_SEGS];
static uint16_t s_seg_n;
static uint32_t s_seg_total;

/* 接收超时（us）。
 *
 * first_us  : 从开始抓到**第一个**边沿最多等多久 —— 设备正常会立刻应答，
 *             这个值只在设备不吭声时被整段等掉。
 * silence_us: 已经收到过边沿后，多久没有新边沿就认为帧结束。
 *             一帧内最长的同电平连续段是「起始位 + 8 个 0 数据位 + 偶校验 0」
 *             约 10 bit ≈ 260us，取 500us 留足余量。
 *
 * 之前这里是一个固定 20000us 的静默窗口，应答只有 1.2ms 却要干等 20ms，
 * 整个事务被拖到 22ms（实测 CAN 只有 45Hz）。 */
#define IOLPHY_RX_FIRST_US   2000u
#define IOLPHY_RX_SILENCE_US 500u

/* 录一段边沿 */
static uint16_t IolPhy_Capture(uint32_t first_us,uint32_t silence_us){
    uint16_t i=0u;
    uint8_t last=IolPhy_LineBit();
    uint32_t t0=htim3.Instance->CNT;
    uint32_t now,dt;

    for(;;){
        uint8_t v=IolPhy_LineBit();
        now=htim3.Instance->CNT;
        dt=(uint32_t)(now-t0);

        if(v!=last){
            if(i>=IOLPHY_MAX_EDGES){
                break;
            }
            s_edges[i]=((uint32_t)v<<16)|(dt&0xFFFFu);
            i++;
            t0=now;
            last=v;
        }

        /* 还没见到第一个边沿 -> 用 first_us；已见到 -> 用静默窗口 */
        if(dt>((i==0u)?first_us:silence_us)){
            break;
        }
    }
    s_edge_n=i;
    return i;
}

/* 把边沿表展开成段表。线在录之前是空闲高。 */
static void IolPhy_BuildSegs(void){
    uint16_t i;
    uint32_t acc=0u;
    uint8_t lv=1u;

    s_seg_n=0u;
    for(i=0u;i<s_edge_n;i++){
        uint32_t dt=s_edges[i]&0xFFFFu;
        uint8_t nlv=(uint8_t)((s_edges[i]>>16)&1u);

        if(dt!=0u&&s_seg_n<IOLPHY_MAX_SEGS){
            s_seg_t[s_seg_n]=acc;
            s_seg_lv[s_seg_n]=lv;
            s_seg_dt[s_seg_n]=dt;
            s_seg_n++;
            acc+=dt;
        }
        lv=nlv;
    }

    /* 补一个尾巴：最后一个边沿之后线保持当前电平。
     * 参考固件的 decode_capture.py 也这么补（segs.append((level,60))），
     * 否则最后一帧的停止位/下一个起始位没有时间轴可查，会少解字节。 */
    if(s_seg_n<IOLPHY_MAX_SEGS){
        s_seg_t[s_seg_n]=acc;
        s_seg_lv[s_seg_n]=lv;
        s_seg_dt[s_seg_n]=60u;
        s_seg_n++;
        acc+=60u;
    }
    s_seg_total=acc;
}

static uint8_t IolPhy_LevelAt(uint32_t ts){
    uint16_t i;

    for(i=0u;i<s_seg_n;i++){
        if(ts>=s_seg_t[i]&&ts<s_seg_t[i]+s_seg_dt[i]){
            return s_seg_lv[i];
        }
    }
    return (s_seg_n>0u)?s_seg_lv[s_seg_n-1u]:1u;
}

/* 从段表里解出最多 len 个字节（8E1）。
 * 只接受：前一段是高、本段是低、校验位对、停止位为高。
 *
 * 起始位**不设宽度上限**。起始位后面紧跟 0 数据位时会连成一片：
 * DT35 应答 0x60 的 D0..D4 全是 0，起始位实测被拉长到 6 bit(158us)。
 * 参考工程的 decode_capture.py 卡了 1.6bit 上限，只因为它的唤醒应答
 * 0x17 的 D0=1（起始位天然独立）才没暴露这个问题。 */
static uint16_t IolPhy_Decode(uint8_t *buf,uint16_t len){
    uint16_t got=0u;
    uint16_t i=1u;
    uint32_t bt=s_phy.bit_us;

    while(i<s_seg_n&&got<len){
        uint32_t s0=s_seg_t[i];
        uint32_t dt=s_seg_dt[i];
        uint32_t prev_dt=s_seg_dt[i-1u];
        uint32_t base;
        uint8_t d=0u;
        uint8_t p=0u;
        uint8_t k;

        if(s_seg_lv[i]!=0u||s_seg_lv[i-1u]!=1u||
           dt<(bt*7u)/10u||prev_dt<(bt*7u)/10u){
            i++;
            continue;
        }
        if(s0+11u*bt>s_seg_total+bt){
            break;                      /* 后面更短的帧也放不下，直接收工 */
        }

        base=s0+bt+bt/2u;               /* 起始位后 1.5 bit */
        for(k=0u;k<8u;k++){
            uint8_t b=IolPhy_LevelAt(base+bt*k);
            d|=(uint8_t)(b<<k);
            p^=b;
        }
        if(IolPhy_LevelAt(base+bt*8u)!=p||IolPhy_LevelAt(base+bt*9u)!=1u){
            i++;                        /* 校验位或停止位不对，不是真起始位 */
            continue;
        }

        buf[got++]=d;

        /* 跳到本帧停止位中间（起始位后 10.5 bit），
         * 停止位留着当下一帧的前导高电平，prev_dt 检查才过得去。 */
        while(i<s_seg_n&&s_seg_t[i]<s0+bt*10u+bt/2u){
            i++;
        }
    }
    return got;
}

/* 发送 + 接收是一个整体事务（照参考固件 tx_byte -> txen(0) -> capture）：
 * 位模拟接收是阻塞的，放进 TxStart 里才不会漏掉设备回的第一位。
 * 调用顺序：先 IolPhy_RxArm 登记缓冲，再 IolPhy_TxStart。 */
IolPhy_Status_TypeDef IolPhy_TxStart(uint8_t *buf,uint16_t len){
    uint16_t i;

    if(buf==NULL||len==0u){
        return IOLPHY_ERR_PARAM;
    }
    if(s_phy.tx_busy){
        return IOLPHY_ERR_BUSY;
    }

    s_phy.tx_busy=true;

    /* 照参考固件：发送时不碰 SPI。CQConfig 只在 Init/唤醒时写过一次 0x50。
     * 直接拉 TXEN 接管总线。TXC 正相，空闲(C/Q 高) = TXC 高。 */
    HAL_GPIO_WritePin(IOL_TX_PORT,IOL_TX_PIN,GPIO_PIN_SET);
    HAL_GPIO_WritePin(IOL_DE_PORT,IOL_DE_PIN,GPIO_PIN_SET);
    IolPhy_DelayUs(100u);

    for(i=0u;i<len;i++){
        IolPhy_TxByteBitBang(buf[i]);
    }

    /* 释放总线，让设备应答 */
    HAL_GPIO_WritePin(IOL_DE_PORT,IOL_DE_PIN,GPIO_PIN_RESET);

    /* 释放后照参考固件：保持 CQConfig=0x50、TXEN=0，
     * 让设备在总线上应答。设备应答 12 边沿已由参考固件验证。 */
    IolPhy_DelayUs(5u);

    /* 照参考固件：txen(0) 之后立刻 capture(20000)，边沿录完再离线解码 */
    if(s_phy.rx_armed&&s_phy.rx_buf!=NULL){
        uint16_t n;

        (void)IolPhy_Capture(IOLPHY_RX_FIRST_US,IOLPHY_RX_SILENCE_US);
        IolPhy_BuildSegs();
        n=IolPhy_Decode(s_phy.rx_buf,s_phy.rx_len);

        s_phy.rx_armed=false;
        if(n==0u){
            IolPhy_Emit(IOLPHY_EVENT_RX_ERROR,0u);
        }else{
            IolPhy_Emit(IOLPHY_EVENT_RX_DONE,n);
        }
    }

    s_phy.tx_busy=false;
    IolPhy_Emit(IOLPHY_EVENT_TX_DONE,0u);
    return IOLPHY_OK;
}

void IolPhy_Abort(void){
    s_phy.tx_busy=false;
    s_phy.rx_armed=false;
    HAL_GPIO_WritePin(IOL_DE_PORT,IOL_DE_PIN,GPIO_PIN_RESET);
}

bool IolPhy_LineLow(void){
    uint8_t low=0u;

    if(Max14824Bsp_GetLineLow(&low)!=MAX_OK){
        return false;
    }
    return low!=0u;
}

bool IolPhy_LineLowFast(void){
    return (IolPhy_LineBit()==0u);
}

void IolPhy_SetEventCallback(IolPhy_EventCallback_TypeDef cb,void *user){
    s_phy.cb=cb;
    s_phy.user=user;
}

/* 同步接收：录边沿 -> 建段表 -> 解码，然后上报事件 */
IolPhy_Status_TypeDef IolPhy_RxStartNow(void){
    uint16_t n;

    if(s_phy.rx_buf==NULL||s_phy.rx_len==0u){
        return IOLPHY_ERR_PARAM;
    }

    s_phy.rx_armed=true;
    (void)IolPhy_Capture(IOLPHY_RX_FIRST_US,IOLPHY_RX_SILENCE_US);
    IolPhy_BuildSegs();
    n=IolPhy_Decode(s_phy.rx_buf,s_phy.rx_len);
    s_phy.rx_armed=false;

    if(n==0u){
        IolPhy_Emit(IOLPHY_EVENT_RX_ERROR,0u);
        return IOLPHY_ERR_HAL;
    }

    IolPhy_Emit(IOLPHY_EVENT_RX_DONE,n);
    return IOLPHY_OK;
}
