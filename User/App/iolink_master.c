#include "iolink_master.h"
#include "iolink_phy.h"
#include "iolink_config.h"
#include "max14824.h"
#include "board.h"
#include "main.h"
#include "tim.h"

#include <string.h>

/* ==================== 运行统计 ====================
 * 记录相邻两次成功出帧的间隔，用于判断帧节奏是否稳定。
 * 不依赖任何外部工具，读内存就能拿到分布。
 *
 * 时间是 TIM3 的 1MHz 计数（16 位，65.5ms 回绕），正常周期约 4ms。 */
volatile Master_Stats_TypeDef g_master_stats;
static uint16_t s_stat_last;
static uint8_t s_stat_have;

static void Master_StatsMark(void){
    uint16_t now=(uint16_t)htim3.Instance->CNT;

    if(s_stat_have!=0u){
        uint16_t dt=(uint16_t)(now-s_stat_last);
        uint16_t b;

        g_master_stats.cycle_cnt++;
        g_master_stats.cycle_sum_us+=dt;
        if(dt<g_master_stats.cycle_min_us){
            g_master_stats.cycle_min_us=dt;
        }
        if(dt>g_master_stats.cycle_max_us){
            g_master_stats.cycle_max_us=dt;
        }
        b=(uint16_t)(dt/MASTER_STAT_BUCKET_US);
        if(b>=MASTER_STAT_BUCKETS){
            b=(uint16_t)(MASTER_STAT_BUCKETS-1u);   /* 超上限并入最后一档 */
        }
        g_master_stats.hist[b]++;
    }
    s_stat_last=now;
    s_stat_have=1u;
}

void Master_StatsReset(void){
    uint16_t i;

    g_master_stats.cycle_cnt=0u;
    g_master_stats.cycle_sum_us=0u;
    g_master_stats.cycle_min_us=0xFFFFu;
    g_master_stats.cycle_max_us=0u;
    g_master_stats.fail_cnt=0u;
    g_master_stats.retry_cnt=0u;
    for(i=0u;i<MASTER_STAT_BUCKETS;i++){
        g_master_stats.hist[i]=0u;
    }
    s_stat_have=0u;
}

/* ==================== 事件 ==================== */
static void Master_EventCallback(void *user,IolinkPhy_Event_TypeDef event,uint16_t arg){
    Master_TypeDef *m=(Master_TypeDef*)user;

    switch(event){
        case IOLINKPHY_EVENT_TX_DONE:
            m->ev_tx=true;
        break;
        case IOLINKPHY_EVENT_RX_DONE:
            m->ev_rx=true;
            m->ev_rx_len=arg;
        break;
        case IOLINKPHY_EVENT_RX_ERROR:
            m->ev_err=true;
            m->ev_err_bits=arg;
        break;
        default:
        break;
    }
}

static bool Master_WaitTx(Master_TypeDef *m,uint32_t timeout_ms){
    uint32_t start=HAL_GetTick();

    while(!m->ev_tx){
        if((uint32_t)(HAL_GetTick()-start)>timeout_ms){
            return false;
        }
    }
    m->ev_tx=false;
    return true;
}

static bool Master_WaitRx(Master_TypeDef *m,uint32_t timeout_ms){
    uint32_t start=HAL_GetTick();

    while(!m->ev_rx&&!m->ev_err){
        if((uint32_t)(HAL_GetTick()-start)>timeout_ms){
            return false;
        }
    }
    if(m->ev_err){
        m->ev_rx=false;
        return false;
    }
    m->ev_rx=false;
    return true;
}

static void Master_ClearEvents(Master_TypeDef *m){
    m->ev_tx=false;
    m->ev_rx=false;
    m->ev_err=false;
}

/* ==================== 同步事务 ==================== */
bool Master_Transact(Master_TypeDef *m,IOLINK_RW_TypeDef rw,IOLINK_Channel_TypeDef channel,uint8_t address,IOLINK_Mseq_TypeDef mseq,uint8_t od,uint16_t expect){
    IOLINK_Frame_TypeDef *f=&m->frame;
    size_t n;

    if(m==NULL){
        return false;
    }

    f->rw=rw;
    f->channel=channel;
    f->mseq=mseq;
    f->address=address;
    f->od=od;

    n=IOLINK_Frame_BuildReq(f,m->tx_buf,sizeof(m->tx_buf));
    if(n==0u){
        return false;
    }

    Master_ClearEvents(m);

    if(IolinkPhy_RxArm(m->rx_buf,expect)!=IOLINKPHY_OK){
        return false;
    }
    if(IolinkPhy_TxStart(m->tx_buf,(uint16_t)n)!=IOLINKPHY_OK){
        IolinkPhy_Abort();
        return false;
    }
    if(!Master_WaitTx(m,IOLINK_TX_TIMEOUT_MS)){
        IolinkPhy_Abort();
        return false;
    }
    if(!Master_WaitRx(m,IOLINK_RX_TIMEOUT_MS)){
        IolinkPhy_Abort();
        return false;
    }
    if(IOLINK_Frame_ParseRsp(f,m->rx_buf,m->ev_rx_len)!=IOLINK_OK){
        return false;
    }
    return true;
}

/* 只发不收：唤醒时用，发送本身已改成位模拟 */
static bool Master_SendOnly(Master_TypeDef *m,uint8_t *buf,uint8_t len){
    m->ev_tx=false;
    if(IolinkPhy_TxStart(buf,len)!=IOLINKPHY_OK){
        return false;
    }
    if(!Master_WaitTx(m,IOLINK_TX_TIMEOUT_MS)){
        IolinkPhy_Abort();
        return false;
    }
    return true;
}

/* ==================== 唤醒 / 建链 ====================
 * 严格照搬参考固件 iolink_bb.c 的 main() 循环体（已在本板验证读到 0x17 0x1B）：
 *
 *   m14_write(1, 0x50);               <- CQConfig = C/Q_PP|HiSlew
 *   txen(1); txc(1); delay_us(100);   <- TXEN=1, TXC 空闲高
 *   WUEN 高 2ms; WUEN 低 400us;        <- 唤醒脉冲
 *   tx_byte(0xA2); tx_byte(0x00);     <- MC + CKT(0x00)
 *   txen(0);                          <- 释放总线
 *   capture(20000);                   <- 收应答
 */
static bool Master_Wakeup(Master_TypeDef *m){
    uint8_t wake[2]={0xA2u,0x00u};

    /* 1. 速率 */
    if(IolinkPhy_SetBaud(IOLINK_BAUD_COM2)!=IOLINKPHY_OK){
        return false;
    }

    /* 2. CQConfig = 0x50，TXEN=1，TXC=1（= C/Q 低），照参考固件唤醒时的电平 */
    (void)Max14824_WriteReg(MAX_REG_CQCONFIG,
                            (uint8_t)(MAX_CQ_PUSHPULL|MAX_CQ_HISLEW));
    HAL_GPIO_WritePin(IOLINK_TX_PORT,IOLINK_TX_PIN,GPIO_PIN_SET);
    HAL_GPIO_WritePin(IOLINK_DE_PORT,IOLINK_DE_PIN,GPIO_PIN_SET);
    IolinkPhy_DelayUs(100u);

    /* 3. WUEN 高 2ms -> 低，参考固件就这么做 */
    HAL_GPIO_WritePin(MAX_WUEN_PORT,MAX_WUEN_PIN,GPIO_PIN_SET);
    IolinkPhy_DelayUs(2000u);
    HAL_GPIO_WritePin(MAX_WUEN_PORT,MAX_WUEN_PIN,GPIO_PIN_RESET);
    IolinkPhy_DelayUs(400u);

    /* 参考固件在这里读了一次 Status（约 100us SPI 事务），
     * 给设备时间从唤醒脉冲切换到接收模式。不加这个延迟设备来不及响应。 */
    {
        uint8_t st=0u;
        (void)Max14824_ReadReg(MAX_REG_STATUS,&st);
    }

    /* 4. 发 MC + CKT，TxStart 内部同步收 OD + CKS */
    m->frame.rw=IOLINK_RW_READ;
    m->frame.channel=IOLINK_CH_PAGE;
    m->frame.mseq=IOLINK_MSEQ_0;
    m->frame.address=0x02u;
    m->frame.od=0u;

    Master_ClearEvents(m);
    if(IolinkPhy_RxArm(m->rx_buf,2u)!=IOLINKPHY_OK){
        return false;
    }
    if(!Master_SendOnly(m,wake,2u)){
        return false;
    }
    if(!Master_WaitRx(m,IOLINK_RX_TIMEOUT_MS)){
        IolinkPhy_Abort();
        return false;
    }

    if(IOLINK_Frame_ParseRsp(&m->frame,m->rx_buf,m->ev_rx_len)!=IOLINK_OK){
        return false;
    }

    /* 5. 让设备进 OPERATE。
     * 照参考实现的 dl_write_type_0(&m_sequence0, 0x99, 0x00)：
     * 写 Page 通道地址 0，OD=0x99（IO-Link 1.1 的 MasterCommand「启动完成」）。
     * 不做这一步设备会停在 STARTUP，过程数据不刷新。 */
    (void)Master_Transact(m,IOLINK_RW_WRITE,IOLINK_CH_PAGE,0x00u,IOLINK_MSEQ_0,0x99u,1u);

    return true;
}

/* ==================== 状态 ==================== */
static void Master_SetState(Master_TypeDef *m,Master_State_TypeDef state){
    if(m->state==state){
        return;
    }
    m->state=state;
    if(m->cb.OnState!=NULL){
        m->cb.OnState(m->user,state);
    }
}

/* 失败则重试,到阈值就断链 */
static void Master_TxnFailed(Master_TypeDef *m,uint32_t now_ms){
    m->txn_active=false;
    IolinkPhy_Abort();
    Master_ClearEvents(m);

    if(m->retries<m->max_retries){
        m->retries++;
        g_master_stats.retry_cnt++;
        m->next_cycle_ms=now_ms+2u;
        return;
    }

    g_master_stats.fail_cnt++;

    m->retries=0u;
    if(m->err_count<0xFFFFu){
        m->err_count++;
    }
    if(m->err_count>=m->error_threshold){
        Master_SetState(m,MASTER_STATE_LINK_LOST);
    }
    m->next_cycle_ms=now_ms+m->cycle_ms;
}

/* ==================== 周期读过程数据 ====================
 * DT35 的过程数据是 2 字节（距离值，单位取决于分辨率设置）。
 *
 * 请求帧照参考实现的 dl_read_type_2_2（已验证能读出距离）：
 *   MC   = 0x80|0x60|0x11 = 0xF1   （Read / ISDU 通道 / 地址 0x11=Idle_1）
 *   CKT  = 0x80|cks6(0x52^0xF1^0x80) = 0x94   （类型位 10 = M-sequence Type 2）
 * 设备回 4 字节：OD + PD0 + PD1 + CKS，PD = (PD0<<8)|PD1（大端）。
 */
#define IOLINK_PD_READ_ADDR 0x11u   /* Idle_1 流控字节，参考实现就这么传 */
static bool Master_StartRead(Master_TypeDef *m){
    IOLINK_Frame_TypeDef *f=&m->frame;
    size_t n;

    f->rw=IOLINK_RW_READ;
    f->channel=IOLINK_CH_ISDU;
    f->mseq=IOLINK_MSEQ_2;
    f->address=IOLINK_PD_READ_ADDR;
    f->od=0u;

    n=IOLINK_Frame_BuildReq(f,m->tx_buf,sizeof(m->tx_buf));
    if(n==0u){
        return false;
    }

    Master_ClearEvents(m);

    if(IolinkPhy_RxArm(m->rx_buf,4u)!=IOLINKPHY_OK){
        return false;
    }
    if(IolinkPhy_TxStart(m->tx_buf,(uint16_t)n)!=IOLINKPHY_OK){
        IolinkPhy_Abort();
        return false;
    }
    return true;
}

/* ==================== 公开接口 ==================== */
bool Master_Init(Master_TypeDef *m,uint16_t cycle_ms,const Master_Callbacks_TypeDef *cb,void *user){
    if(m==NULL){
        return false;
    }

    memset(m,0,sizeof(*m));
    Master_StatsReset();      /* cycle_min_us 初值是 0xFFFF，必须显式初始化 */
    m->cycle_ms=(cycle_ms==0u)?IOLINK_CYCLE_MS:cycle_ms;
    m->max_retries=IOLINK_MAX_RETRIES;
    m->error_threshold=IOLINK_ERROR_THRESHOLD;
    m->state=MASTER_STATE_OFF;
    m->user=user;
    if(cb!=NULL){
        m->cb=*cb;
    }

    IolinkPhy_SetEventCallback(Master_EventCallback,m);

    if(!Master_Wakeup(m)){
        IolinkPhy_Abort();
        Master_SetState(m,MASTER_STATE_LINK_LOST);
        return false;
    }

    m->next_cycle_ms=HAL_GetTick()+m->cycle_ms;
    Master_SetState(m,MASTER_STATE_OPERATE);
    return true;
}

void Master_Process(Master_TypeDef *m,uint32_t now_ms){
    if(m==NULL||m->state!=MASTER_STATE_OPERATE||m->isdu_busy){
        return;
    }

    if(m->txn_active){
        if(m->ev_err){
            m->ev_err=false;
            Master_TxnFailed(m,now_ms);
        }else if(m->ev_rx){
            m->ev_rx=false;
            m->txn_active=false;

            if(IOLINK_Frame_ParseRsp(&m->frame,m->rx_buf,m->ev_rx_len)==IOLINK_OK){
                uint8_t len=m->frame.pd_len;
                uint8_t k;

                if(len>sizeof(m->pd)){
                    len=(uint8_t)sizeof(m->pd);
                }
                for(k=0u;k<len;k++){
                    m->pd[k]=m->frame.pd[k];
                }
                m->pd_valid=m->frame.pd_valid;
                m->retries=0u;
                m->err_count=0u;
                Master_StatsMark();
                if(m->cb.OnPd!=NULL){
                    m->cb.OnPd(m->user,m->pd,len,m->pd_valid);
                }
            }else{
                Master_TxnFailed(m,now_ms);
            }
            m->next_cycle_ms=now_ms+m->cycle_ms;
        }else if((int32_t)(now_ms-m->deadline_ms)>=0){
            Master_TxnFailed(m,now_ms);
        }
        return;
    }

    if((int32_t)(now_ms-m->next_cycle_ms)>=0){
        if(Master_StartRead(m)){
            m->txn_active=true;
            m->deadline_ms=now_ms+IOLINK_TXN_DEADLINE_MS;
        }else{
            Master_TxnFailed(m,now_ms);
        }
    }
}

bool Master_Recover(Master_TypeDef *m){
    if(m==NULL){
        return false;
    }

    /* 先发 fallback,设备可能已经在监听 */
    (void)Master_Transact(m,IOLINK_RW_WRITE,IOLINK_CH_PAGE,0x00u,IOLINK_MSEQ_0,0x5Au,1u);
    HAL_Delay(10u);

    if(!Master_Wakeup(m)){
        IolinkPhy_Abort();
        return false;
    }

    m->retries=0u;
    m->err_count=0u;
    m->txn_active=false;
    m->next_cycle_ms=HAL_GetTick()+m->cycle_ms;
    Master_SetState(m,MASTER_STATE_OPERATE);
    return true;
}

void Master_Stop(Master_TypeDef *m){
    if(m==NULL){
        return;
    }
    IolinkPhy_Abort();
    m->txn_active=false;
    m->isdu_busy=false;
    Master_SetState(m,MASTER_STATE_OFF);
}
