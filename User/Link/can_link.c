#include "can_link.h"
#include "iolink_config.h"
#include "can.h"
#include "main.h"

#define CAN_LINK_DLC 3u

void CanLink_Init(void){
    CAN_FilterTypeDef filter={0};

    filter.FilterBank=0;
    filter.FilterMode=CAN_FILTERMODE_IDMASK;
    filter.FilterScale=CAN_FILTERSCALE_32BIT;
    filter.FilterIdHigh=0x0000u;
    filter.FilterIdLow=0x0000u;
    filter.FilterMaskIdHigh=0x0000u;
    filter.FilterMaskIdLow=0x0000u;
    filter.FilterFIFOAssignment=CAN_RX_FIFO0;
    filter.FilterActivation=ENABLE;
    filter.SlaveStartFilterBank=14u;

    (void)HAL_CAN_ConfigFilter(&hcan,&filter);
    (void)HAL_CAN_Start(&hcan);
}

bool CanLink_SendPd(uint16_t pd,bool valid){
    CAN_TxHeaderTypeDef header={0};
    uint8_t data[CAN_LINK_DLC];
    uint32_t mailbox;

    /* 总线上没有其他节点应答时,发送会一直挂起并最终 bus-off */
    if((hcan.Instance->ESR&CAN_ESR_BOFF)!=0u){
        return false;
    }
    if(HAL_CAN_GetTxMailboxesFreeLevel(&hcan)==0u){
        return false;
    }

    header.StdId=IOLINK_CAN_PD_ID;
    header.IDE=CAN_ID_STD;
    header.RTR=CAN_RTR_DATA;
    header.DLC=CAN_LINK_DLC;
    header.TransmitGlobalTime=DISABLE;

    data[0]=(uint8_t)(pd&0xFFu);
    data[1]=(uint8_t)(pd>>8);
    data[2]=valid?1u:0u;

    return HAL_CAN_AddTxMessage(&hcan,&header,data,&mailbox)==HAL_OK;
}
