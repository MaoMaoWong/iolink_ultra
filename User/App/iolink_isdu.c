#include "iolink_isdu.h"
#include "iolink_phy.h"
#include "main.h"

//ISDU 流控:Start=0x10,Idle_1=0x11,Abort=0x1F
#define ISDU_FC_START 0x10u

//ISDU I-Service:高半字节服务,低半字节 PDU 总字节数
#define ISDU_SVC_WRITE8 0x14u
#define ISDU_SVC_READ8 0x93u
#define ISDU_SVC_WR_POS 0x52u
#define ISDU_SVC_RD_POS 0xD0u
#define ISDU_SVC_BUSY 0x01u

#define ISDU_WRITE_POLL_MS 200u
#define ISDU_READ_POLL_MS 100u
#define ISDU_SEG_GAP_US 1000u

//ISDU 是阻塞服务,只在主循环调用,不要放进 OnPd 回调
static IOLINK_Status_TypeDef ISDU_Begin(Master_TypeDef *m){
    if(m==NULL){
        return IOLINK_ERR_PARAM;
    }
    if(m->state!=MASTER_STATE_OPERATE){
        return IOLINK_ERR_LINE;
    }

    //暂停周期读,清掉可能正在进行的那个事务
    m->isdu_busy=true;
    if(m->txn_active){
        IolinkPhy_Abort();
        m->txn_active=false;
    }
    m->ev_tx=false;
    m->ev_rx=false;
    m->ev_err=false;
    return IOLINK_OK;
}

static void ISDU_End(Master_TypeDef *m){
    m->isdu_busy=false;
    m->next_cycle_ms=HAL_GetTick()+m->cycle_ms;
}

//ISDU 段计数 0x01..0x0F,到 0x0F 后回 0x00
static uint8_t ISDU_Count(uint8_t n){
    return(uint8_t)(n&0x0Fu);
}

//每个 M-sequence 只传 1 个 PDU 字节,事务结束后保留旧工程的帧间等待
static bool ISDU_WriteSeg(Master_TypeDef *m,uint8_t fc,uint8_t od){
    bool ok=Master_Transact(m,IOLINK_RW_WRITE,IOLINK_CH_ISDU,fc,IOLINK_MSEQ_2,od,3u);

    IolinkPhy_DelayUs(ISDU_SEG_GAP_US);
    return ok;
}

static bool ISDU_ReadSeg(Master_TypeDef *m,uint8_t fc,uint8_t *od){
    bool ok=Master_Transact(m,IOLINK_RW_READ,IOLINK_CH_ISDU,fc,IOLINK_MSEQ_2,0u,4u);

    IolinkPhy_DelayUs(ISDU_SEG_GAP_US);
    if(!ok){
        return false;
    }
    if(od!=NULL){
        *od=m->frame.od;
    }
    return true;
}

//轮询 Start,直到设备不再回 0x01
static IOLINK_Status_TypeDef ISDU_Poll(Master_TypeDef *m,uint8_t *service,uint32_t timeout_ms){
    uint32_t start=HAL_GetTick();
    uint8_t od;

    while((uint32_t)(HAL_GetTick()-start)<timeout_ms){
        if(ISDU_ReadSeg(m,ISDU_FC_START,&od)){
            if(od!=ISDU_SVC_BUSY){
                *service=od;
                return IOLINK_OK;
            }
        }
    }
    return IOLINK_ERR_TIMEOUT;
}

static IOLINK_Status_TypeDef ISDU_Write8Body(Master_TypeDef *m,uint8_t index,uint8_t data){
    uint8_t rsp;
    uint8_t chkpdu;

    //CHKPDU=Service^Index^Data,不带 0x52 种子
    chkpdu=(uint8_t)(ISDU_SVC_WRITE8^index^data);

    //Start -> 0x01 Index -> 0x02 Data -> 0x03 CHKPDU
    if(!ISDU_WriteSeg(m,ISDU_FC_START,ISDU_SVC_WRITE8)||
       !ISDU_WriteSeg(m,ISDU_Count(1u),index)||
       !ISDU_WriteSeg(m,ISDU_Count(2u),data)||
       !ISDU_WriteSeg(m,ISDU_Count(3u),chkpdu)){
        return IOLINK_ERR_TIMEOUT;
    }

    if(ISDU_Poll(m,&rsp,ISDU_WRITE_POLL_MS)!=IOLINK_OK){
        return IOLINK_ERR_TIMEOUT;
    }
    if(rsp!=ISDU_SVC_WR_POS){
        return IOLINK_ERR_DEVICE;
    }

    //正应答 PDU=0x52+CHKPDU,CHKPDU 也是 0x52
    if(!ISDU_ReadSeg(m,ISDU_Count(1u),&rsp)||rsp!=ISDU_SVC_WR_POS){
        return IOLINK_ERR_DEVICE;
    }
    return IOLINK_OK;
}

static IOLINK_Status_TypeDef ISDU_ReadBody(Master_TypeDef *m,uint8_t index,uint8_t *buf,uint8_t cap,uint8_t *out_len){
    uint8_t rsp;
    uint8_t len;
    uint8_t chkpdu;
    uint8_t sum;
    uint8_t i;

    //读请求 PDU=Service^Index^CHKPDU
    chkpdu=(uint8_t)(ISDU_SVC_READ8^index);

    //Start -> 0x01 Index -> 0x02 CHKPDU
    if(!ISDU_WriteSeg(m,ISDU_FC_START,ISDU_SVC_READ8)||
       !ISDU_WriteSeg(m,ISDU_Count(1u),index)||
       !ISDU_WriteSeg(m,ISDU_Count(2u),chkpdu)){
        return IOLINK_ERR_TIMEOUT;
    }

    if(ISDU_Poll(m,&rsp,ISDU_READ_POLL_MS)!=IOLINK_OK){
        return IOLINK_ERR_TIMEOUT;
    }
    if((rsp&0xF0u)!=ISDU_SVC_RD_POS){
        return IOLINK_ERR_DEVICE;
    }

    //低半字节=Service+Data+CHKPDU 的总字节数
    if((rsp&0x0Fu)==0x0Fu){
        return IOLINK_ERR_FRAME; //扩展长度,暂不支持
    }
    if((rsp&0x0Fu)<3u){
        return IOLINK_ERR_FRAME;
    }

    len=(uint8_t)((rsp&0x0Fu)-2u);
    if(len>cap){
        return IOLINK_ERR_PARAM;
    }

    sum=rsp;
    for(i=0u;i<len;i++){
        if(!ISDU_ReadSeg(m,ISDU_Count((uint8_t)(i+1u)),&buf[i])){
            return IOLINK_ERR_TIMEOUT;
        }
        sum^=buf[i];
    }

    if(!ISDU_ReadSeg(m,ISDU_Count((uint8_t)(len+1u)),&chkpdu)){
        return IOLINK_ERR_TIMEOUT;
    }
    if((uint8_t)(sum^chkpdu)!=0u){
        return IOLINK_ERR_CHECKSUM;
    }

    *out_len=len;
    return IOLINK_OK;
}

/* ISDU 流控 Abort(0x1F)：把设备当前 ISDU 服务整个扔掉、状态机回 Idle。
 *
 * 写序列任何一步失败，设备手里可能攥着半个请求或者没被取走的应答字节，
 * 下一个事务就会读到上一次的残留（实测读请求拿回了写的 0x52）。
 * Abort 是唯一能不管错在哪一步都回到干净状态的手段。
 *
 * 应答长度按写正应答(3 字节)登记，错了也无所谓——事务本身已经到达设备。 */
static void ISDU_Abort(Master_TypeDef *m){
    (void)Master_Transact(m,IOLINK_RW_WRITE,IOLINK_CH_ISDU,0x1Fu,IOLINK_MSEQ_2,0x00u,3u);
    IolinkPhy_DelayUs(ISDU_SEG_GAP_US);
}

IOLINK_Status_TypeDef ISDU_Write8(Master_TypeDef *m,uint8_t index,uint8_t data){
    IOLINK_Status_TypeDef st;

    st=ISDU_Begin(m);
    if(st!=IOLINK_OK){
        return st;
    }
    st=ISDU_Write8Body(m,index,data);
    if(st!=IOLINK_OK){
        ISDU_Abort(m);      /* 失败就复位，别把脏状态留给下一个事务 */
    }
    ISDU_End(m);
    return st;
}

IOLINK_Status_TypeDef ISDU_Read(Master_TypeDef *m,uint8_t index,uint8_t *buf,uint8_t cap,uint8_t *out_len){
    IOLINK_Status_TypeDef st;

    if(buf==NULL||out_len==NULL||cap==0u){
        return IOLINK_ERR_PARAM;
    }

    st=ISDU_Begin(m);
    if(st!=IOLINK_OK){
        return st;
    }
    st=ISDU_ReadBody(m,index,buf,cap,out_len);
    ISDU_End(m);
    return st;
}
