#include "il_frame.h"
#include "il_cks.h"

static int Frame_MseqPdLen(IL_Mseq_TypeDef mesq){
    switch(mesq){
        case IL_MSEQ_0:
            return 0;
        case IL_MSEQ_2:
            return 2;
        default:
            return -1;
    }
}

static uint8_t Frame_McOctet(const IL_Frame_TypeDef *f){
    return(uint8_t)(((uint8_t)f->rw<<7)|((uint8_t)f->channel<<5)|((uint8_t)f->address&IL_ADDR_MAX));
}

size_t IL_Frame_BuildReq(const IL_Frame_TypeDef *f,uint8_t *buf,size_t cap){
    size_t need;
    uint8_t mc;
    uint8_t ckt;
    uint8_t octets[3];
    uint8_t n=0u;

    if(f==NULL||buf==NULL){
        return 0u;
    }
    if(f->address>IL_ADDR_MAX){
        return 0u;
    }
    if(f->rw>IL_RW_READ){
        return 0u;
    }
    if(f->channel>IL_CH_ISDU){
        return 0u;
    }
    if(Frame_MseqPdLen(f->mseq)<0){
        return 0u;
    }

    need=(f->rw==IL_RW_WRITE)?3u:2u;
    if(cap<need){
        return 0u;
    }

    mc=Frame_McOctet(f);
    ckt=(uint8_t)((uint8_t)f->mseq<<6);

    octets[n++]=mc;
    octets[n++]=ckt;
    if(f->rw==IL_RW_WRITE){
        octets[n++]=f->od;
    }
    ckt|=IL_Cks6Octets(octets,n);

    buf[0]=mc;
    buf[1]=ckt;
    if(f->rw==IL_RW_WRITE){
        buf[2]=f->od;
    }
    return need;
}

IL_Status_TypeDef IL_Frame_ParseRsp(IL_Frame_TypeDef *f,const uint8_t *buf,size_t len){
    int pd_len_i;
    uint8_t pd_len;
    size_t need;
    size_t idx=0u;
    uint8_t od=0u;
    uint8_t cks;
    uint8_t octets[IL_PD_MAX+2u];
    uint8_t n=0u;
    uint8_t i;

    if(f==NULL||buf==NULL){
        return IL_ERR_PARAM;
    }
    if(f->rw>IL_RW_READ){
        return IL_ERR_PARAM;
    }

    pd_len_i=Frame_MseqPdLen(f->mseq);
    if(pd_len_i < 0){
        return IL_ERR_PARAM;
    }
    pd_len=(uint8_t)pd_len_i;

    need=(f->rw==IL_RW_READ)?(size_t)(1u+pd_len+1u):(size_t)(pd_len+1u);
    if(len!=need){
        return IL_ERR_FRAME;
    }

    if(f->rw==IL_RW_READ){
        od=buf[idx++];
    }
    for (i=0u;i<pd_len;i++){
        f->pd[i]=buf[idx++];
    }
    cks=buf[idx];

    f->pd_len=pd_len;
    f->od=od;
    f->cks_raw=cks;
    f->event=(cks&0x80u)!=0u;
    f->pd_valid=(cks&0x40u)!=0u;

    //回帧校验(覆盖OD或PD以及CKS的bit7:6)
    if(f->rw==IL_RW_READ){
        octets[n++]=od;
    }
    for(i=0u;i<pd_len;i++){
        octets[n++]=f->pd[i];
    }
    octets[n++]=(uint8_t)(cks&0xC0u);

    if((cks & 0x3Fu)!=IL_Cks6Octets(octets,n)){
        return IL_ERR_CHECKSUM;
    }
    return IL_OK;
}
