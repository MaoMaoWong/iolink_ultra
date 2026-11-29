#include "iolink_phy.h"
#include "board.h"
#include "max14824.h"
#include "tim.h"
#include "usart.h"

#include <stddef.h>

/* C/Q 线收发：硬件 USART3（9bit + 偶校验 = 8E1，38.4k）。
 *
 * 极性（本板实测）：
 *   C/Q = TXC（同相）   空闲高，起始位低 —— 标准 UART
 *   RX  = C/Q（同相）   PB11 高 = C/Q 高，不需要取反
 *   TXEN 高 = 驱动器接管总线，低 = 释放
 *
 * TXEN(PB14) 由软件控制，不用 USART 自带的硬件 DE：
 * 硬件 DE 的 DEAT 只有几个采样周期（38400 下约 8us），
 * 驱动器可能来不及在起始位之前打开，会削掉起始位。 */
#define IOLINKPHY_TX_TIMEOUT_MS      5u
#define IOLINKPHY_RX_BYTE_TIMEOUT_MS 2u

static struct{
    uint8_t *rx_buf;
    uint16_t rx_len;
    bool rx_armed;
    bool tx_busy;
    uint32_t baud;
    IolinkPhy_EventCallback_TypeDef cb;
    void *user;
}s_phy;

static void IolinkPhy_Emit(IolinkPhy_Event_TypeDef event,uint16_t arg){
    if(s_phy.cb!=NULL){
        s_phy.cb(s_phy.user,event,arg);
    }
}

/* TIM3 已配成 1MHz 自由计数，CNT 就是微秒。只在 TXEN 预置那 100us 用 */
void IolinkPhy_DelayUs(uint32_t us){
    uint32_t t0=htim3.Instance->CNT;

    while((uint32_t)(htim3.Instance->CNT-t0)<us){
    }
}

/* TXEN(PB14) 从 USART3_DE 复用功能拿回普通输出，之后一直用软件控制 */
static void IolinkPhy_DePinToGpio(void){
    GPIO_InitTypeDef g={0};

    g.Pin=IOLINK_DE_PIN;
    g.Mode=GPIO_MODE_OUTPUT_PP;
    g.Pull=GPIO_NOPULL;
    g.Speed=GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(IOLINK_DE_PORT,&g);
    HAL_GPIO_WritePin(IOLINK_DE_PORT,IOLINK_DE_PIN,GPIO_PIN_RESET);
}

/* 逐字节收，收到多少算多少。
 * 逐字节而不是一次 HAL_UART_Receive(len)，是为了设备少发字节时也能拿到
 * 准确的颗数——一次性接收超时后内部计数会被复位，没法可靠推算。 */
static uint16_t IolinkPhy_RecvBytes(uint8_t *buf,uint16_t len){
    uint16_t n=0u;

    /* 先清掉自发自收的回显（MAX14824 的接收器常开，发的时候也收自己的） */
    __HAL_UART_CLEAR_OREFLAG(&huart3);
    __HAL_UART_FLUSH_DRREGISTER(&huart3);

    while(n<len){
        if(HAL_UART_Receive(&huart3,&buf[n],1u,IOLINKPHY_RX_BYTE_TIMEOUT_MS)!=HAL_OK){
            break;
        }
        n++;
    }
    return n;
}

/* 设置速率。同时把 MAX14824 的压摆率/滤波跟上（Max14824_SetSdci 内部写 CQConfig） */
IolinkPhy_Status_TypeDef IolinkPhy_SetBaud(uint32_t baud){
    if(baud==0u){
        return IOLINKPHY_ERR_PARAM;
    }

    if(baud==4800u||baud==38400u||baud==230400u){
        (void)Max14824_SetSdci(baud);
    }

    if(baud!=s_phy.baud){
        huart3.Init.BaudRate=baud;
        if(HAL_UART_Init(&huart3)!=HAL_OK){
            return IOLINKPHY_ERR_HAL;
        }
    }

    s_phy.baud=baud;
    return IOLINKPHY_OK;
}

void IolinkPhy_Init(void){
    s_phy.rx_buf=NULL;
    s_phy.rx_len=0u;
    s_phy.rx_armed=false;
    s_phy.tx_busy=false;
    s_phy.baud=0u;              /* 强制 SetBaud 下发一次配置 */
    s_phy.cb=NULL;
    s_phy.user=NULL;

    /* PB10(TXC) / PB11(RX) 保持 USART3 复用功能，不要再抢；
     * 只把 TXEN(PB14) 拿回普通输出，同时关掉 USART 自带的硬件 DE，
     * 免得外设和软件同时驱动这个脚。 */
    huart3.Instance->CR3 &= (uint16_t)~USART_CR3_DEM;
    IolinkPhy_DePinToGpio();

    (void)IolinkPhy_SetBaud(38400u);
}

IolinkPhy_Status_TypeDef IolinkPhy_RxArm(uint8_t *buf,uint16_t len){
    if(buf==NULL||len==0u){
        return IOLINKPHY_ERR_PARAM;
    }
    if(s_phy.tx_busy){
        return IOLINKPHY_ERR_BUSY;
    }
    s_phy.rx_buf=buf;
    s_phy.rx_len=len;
    s_phy.rx_armed=true;
    return IOLINKPHY_OK;
}

/* 发送 + 接收是一个整体事务，接收也在里面完成，
 * 调用顺序：先 IolinkPhy_RxArm 登记缓冲，再 IolinkPhy_TxStart。 */
IolinkPhy_Status_TypeDef IolinkPhy_TxStart(uint8_t *buf,uint16_t len){
    if(buf==NULL||len==0u){
        return IOLINKPHY_ERR_PARAM;
    }
    if(s_phy.tx_busy){
        return IOLINKPHY_ERR_BUSY;
    }

    s_phy.tx_busy=true;

    /* TXEN 拉高让驱动器接管总线。硬件 DE 的 DEAT 只有约 8us，
     * 驱动器可能来不及在起始位前打开，所以保留 100us 预置。 */
    HAL_GPIO_WritePin(IOLINK_DE_PORT,IOLINK_DE_PIN,GPIO_PIN_SET);
    IolinkPhy_DelayUs(100u);

    if(HAL_UART_Transmit(&huart3,buf,len,IOLINKPHY_TX_TIMEOUT_MS)!=HAL_OK){
        HAL_GPIO_WritePin(IOLINK_DE_PORT,IOLINK_DE_PIN,GPIO_PIN_RESET);
        s_phy.tx_busy=false;
        IolinkPhy_Emit(IOLINKPHY_EVENT_RX_ERROR,0u);
        return IOLINKPHY_ERR_HAL;
    }

    /* 释放总线，让设备应答 */
    HAL_GPIO_WritePin(IOLINK_DE_PORT,IOLINK_DE_PIN,GPIO_PIN_RESET);
    IolinkPhy_DelayUs(5u);

    if(s_phy.rx_armed&&s_phy.rx_buf!=NULL){
        uint16_t n=IolinkPhy_RecvBytes(s_phy.rx_buf,s_phy.rx_len);

        s_phy.rx_armed=false;
        if(n==0u){
            IolinkPhy_Emit(IOLINKPHY_EVENT_RX_ERROR,0u);
        }else{
            IolinkPhy_Emit(IOLINKPHY_EVENT_RX_DONE,n);
        }
    }

    s_phy.tx_busy=false;
    IolinkPhy_Emit(IOLINKPHY_EVENT_TX_DONE,0u);
    return IOLINKPHY_OK;
}

void IolinkPhy_Abort(void){
    s_phy.tx_busy=false;
    s_phy.rx_armed=false;
    HAL_GPIO_WritePin(IOLINK_DE_PORT,IOLINK_DE_PIN,GPIO_PIN_RESET);
}

bool IolinkPhy_LineLow(void){
    uint8_t low=0u;

    if(Max14824Bsp_GetLineLow(&low)!=MAX_OK){
        return false;
    }
    return low!=0u;
}

/* 直接读 PB11 引脚判断 C/Q 是否为低（不经 SPI，用于驱动期间测量）。
 * PB11 是 USART3_RX 的复用输入，IDR 仍然反映引脚电平。 */
bool IolinkPhy_LineLowFast(void){
    return ((IOLINK_RX_PORT->IDR&IOLINK_RX_PIN)==0u);
}

void IolinkPhy_SetEventCallback(IolinkPhy_EventCallback_TypeDef cb,void *user){
    s_phy.cb=cb;
    s_phy.user=user;
}

/* 同步接收：不发送，直接收一次再上报事件 */
IolinkPhy_Status_TypeDef IolinkPhy_RxStartNow(void){
    uint16_t n;

    if(s_phy.rx_buf==NULL||s_phy.rx_len==0u){
        return IOLINKPHY_ERR_PARAM;
    }

    s_phy.rx_armed=true;
    n=IolinkPhy_RecvBytes(s_phy.rx_buf,s_phy.rx_len);
    s_phy.rx_armed=false;

    if(n==0u){
        IolinkPhy_Emit(IOLINKPHY_EVENT_RX_ERROR,0u);
        return IOLINKPHY_ERR_HAL;
    }

    IolinkPhy_Emit(IOLINKPHY_EVENT_RX_DONE,n);
    return IOLINKPHY_OK;
}
