#include "iolink_frame.h"
#include "iolink_cks.h"

/* PD 长度由 M-sequence 类型决定：
 *   Type 0 -> 0 字节    Type 1 -> 1 字节    Type 2 -> 2 字节
 * Type 3(4 字节)的 DT35 用不到，按非法处理。 */
static int Frame_MseqPdLen(IOLINK_Mseq_TypeDef mesq){
    switch(mesq){
        case IOLINK_MSEQ_0:
            return 0;
        case IOLINK_MSEQ_1:
            return 1;
        case IOLINK_MSEQ_2:
            return 2;
        default:
            return -1;
    }
}

static uint8_t Frame_McOctet(const IOLINK_Frame_TypeDef *f){
    return(uint8_t)(((uint8_t)f->rw<<7)|((uint8_t)f->channel<<5)|((uint8_t)f->address&IOLINK_ADDR_MAX));
}

/* 组主站请求帧。
 *
 * 格式照 D:\LIMITI\IO_Link_Master 的 iolink_master_dl.c（已验证）：
 *
 *   MC   = R/W(bit7) | 通道(bit6:5) | 地址(bit4:0)
 *   CKT  = M-sequence 类型(bit7:6) | 6bit 校验(bit5:0)
 *   读   -> MC + CKT              （2 字节）
 *   写   -> MC + CKT + OD         （3 字节）
 *
 * 关键：CKT 的 bit7:6 是 **M-sequence 类型**，不是校验的一部分但又参与校验计算：
 *   校验输入 = SEED ^ MC ^ CKT(只含类型位) ^ [OD]
 *
 * 之前我们把类型位和校验值 XOR 在一起、且只对 MC 求校验，帧头完全是错的，
 * 设备收到的是 Type 0 请求，自然只回 OD+CKS 两字节、没有 PD。 */
size_t IOLINK_Frame_BuildReq(const IOLINK_Frame_TypeDef *f,uint8_t *buf,size_t cap){
    size_t need;
    uint8_t mc;
    uint8_t ckt_type;
    uint8_t octets[3];
    uint8_t n=0u;
    uint8_t ck;

    if(f==NULL||buf==NULL){
        return 0u;
    }
    if(f->address>IOLINK_ADDR_MAX){
        return 0u;
    }
    if(f->rw>IOLINK_RW_READ){
        return 0u;
    }
    if(f->channel>IOLINK_CH_ISDU){
        return 0u;
    }
    if(Frame_MseqPdLen(f->mseq)<0){
        return 0u;
    }

    need=(f->rw==IOLINK_RW_WRITE)?3u:2u;
    if(cap<need){
        return 0u;
    }

    mc=Frame_McOctet(f);
    ckt_type=(uint8_t)((uint8_t)f->mseq<<6);

    octets[n++]=mc;
    octets[n++]=ckt_type;
    if(f->rw==IOLINK_RW_WRITE){
        octets[n++]=f->od;
    }
    ck=IOLINK_Cks6Octets(octets,n);

    buf[0]=mc;
    buf[1]=(uint8_t)(ckt_type|ck);
    if(f->rw==IOLINK_RW_WRITE){
        buf[2]=f->od;
    }
    return need;
}

/* 解析设备应答。
 *
 *   读 -> OD + PD(pd_len) + CKS
 *   写 ->      PD(pd_len) + CKS      （写应答没有 OD）
 *
 * CKS = Event(bit7) | PD 无效标志(bit6) | 6bit 校验(bit5:0)
 *   bit6=1 表示过程数据无效，所以 pd_valid 是它的**反**。
 *
 * 校验输入 = SEED ^ OD(读才有) ^ PD... ^ (CKS & 0xC0) */
IOLINK_Status_TypeDef IOLINK_Frame_ParseRsp(IOLINK_Frame_TypeDef *f,const uint8_t *buf,size_t len){
    int pd_len_i;
    uint8_t pd_len;
    size_t need;
    size_t idx=0u;
    uint8_t od=0u;
    uint8_t cks;
    uint8_t octets[IOLINK_PD_MAX+2u];
    uint8_t n=0u;
    uint8_t i;

    if(f==NULL||buf==NULL){
        return IOLINK_ERR_PARAM;
    }
    if(f->rw>IOLINK_RW_READ){
        return IOLINK_ERR_PARAM;
    }

    pd_len_i=Frame_MseqPdLen(f->mseq);
    if(pd_len_i<0){
        return IOLINK_ERR_PARAM;
    }
    pd_len=(uint8_t)pd_len_i;

    /* 读: OD + PD + CKS；写: PD + CKS */
    need=(size_t)pd_len+1u;
    if(f->rw==IOLINK_RW_READ){
        need+=1u;
    }
    if(len!=need){
        return IOLINK_ERR_FRAME;
    }

    if(f->rw==IOLINK_RW_READ){
        od=buf[idx++];
    }
    for(i=0u;i<pd_len;i++){
        f->pd[i]=buf[idx++];
    }
    cks=buf[idx];

    f->pd_len=pd_len;
    f->od=od;
    f->cks_raw=cks;
    f->event=(cks&0x80u)!=0u;
    f->pd_valid=((cks&0x40u)==0u);

    if(f->rw==IOLINK_RW_READ){
        octets[n++]=od;
    }
    for(i=0u;i<pd_len;i++){
        octets[n++]=f->pd[i];
    }
    octets[n++]=(uint8_t)(cks&0xC0u);

    if((cks&0x3Fu)!=IOLINK_Cks6Octets(octets,n)){
        return IOLINK_ERR_CHECKSUM;
    }
    return IOLINK_OK;
}
