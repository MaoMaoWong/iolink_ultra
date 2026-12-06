#include "iolink_app.h"
#include "iolink_master.h"
#include "iolink_phy.h"
#include "iolink_config.h"
#include "iolink_isdu.h"
#include "max14824.h"
#include "board.h"
#include "dt35.h"
#include "can_link.h"
#include "main.h"
#include "usart.h"

Master_TypeDef s_master;

/* 距离单位是否可信。
 * 这里的策略：进 OPERATE 后读一次 0x69。
 *   读到0->正常，直接用
 *   读到别的->传感器被换过或恢复了出厂，才尝试写一次
 *   读/写都失败->单位不可信，CAN 上的 valid 位置 0，让下游别用这个数*/
 
static bool s_res_ok;
static bool s_res_checked;

static uint16_t s_pd_raw;
static bool s_pd_valid;
static uint32_t s_lost_ms;

static void IolinkApp_OnPd(void *user,const uint8_t *pd,uint16_t len,bool valid){
    (void)user;

    if(len<2u){
        return;
    }
    s_pd_raw=(uint16_t)(((uint16_t)pd[0]<<8)|pd[1]);
    s_pd_valid=valid;

    //单位不可信时强制报无效
    (void)CanLink_SendPd(s_pd_raw,valid&&s_res_ok);
}

static void IolinkApp_OnState(void *user,Master_State_TypeDef state){
    (void)user;

    if(state==MASTER_STATE_LINK_LOST){
        s_lost_ms=HAL_GetTick();
    }
}

void IolinkApp_Init(void){
    Master_Callbacks_TypeDef cb={0};
    bool ok;

    CanLink_Init();

    (void)Max14824_Init();
    IolinkPhy_Init();

    cb.OnPd=IolinkApp_OnPd;
    cb.OnState=IolinkApp_OnState;

    ok=Master_Init(&s_master,IOLINK_CYCLE_MS,&cb,NULL);

    (void)ok;
}

static uint8_t s_res_tries;

static void IolinkApp_CheckResolution(void){
    uint8_t buf[2];
    uint8_t len;
    uint8_t i;

    if(s_res_checked||s_res_tries>=3u){
        return;
    }
    s_res_tries++;

    buf[0]=0xFFu;
    len=0u;
    if(ISDU_Read(&s_master,0x69u,buf,2u,&len)!=IOLINK_OK||len<1u){
        return;               
    }
    if(buf[0]==(uint8_t)DT35_RES_0_1MM){
        s_res_ok=true;       
        s_res_checked=true;
        return;
    }

    //单位不对：写 0.1mm + 回读确认，最多 4 轮
    for(i=0u;i<4u;i++){
        (void)DT35_SetResolution(&s_master,DT35_RES_0_1MM);
        buf[0]=0xFFu;
        len=0u;
        if(ISDU_Read(&s_master,0x69u,buf,2u,&len)==IOLINK_OK&&
           len>=1u&&buf[0]==(uint8_t)DT35_RES_0_1MM){
            s_res_ok=true;
            break;
        }
    }
    s_res_checked=true;
}

void IolinkApp_Tick(void){
    uint32_t now=HAL_GetTick();

    if(s_master.state!=MASTER_STATE_OPERATE){
        s_res_checked=false;        //掉线后重新确认
        s_res_tries=0u;
    }else{
        IolinkApp_CheckResolution();
    }

    if(s_master.state==MASTER_STATE_LINK_LOST){
        if((uint32_t)(now-s_lost_ms)>=IOLINK_RECOVER_DELAY_MS){
            (void)Master_Recover(&s_master);
            s_lost_ms=HAL_GetTick();
        }
        return;
    }

    Master_Process(&s_master,now);
}

bool IolinkApp_IsOperate(void){
    return s_master.state==MASTER_STATE_OPERATE;
}

bool IolinkApp_GetPd(uint16_t *pd){
    if(pd==NULL){
        return false;
    }
    *pd=s_pd_raw;
    return true;
}

bool IolinkApp_GetPdValid(void){
    return s_pd_valid;
}

//HAL 回调转发
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin){
    if(GPIO_Pin==MAX_IRQ_PIN){
        Max14824_OnIrq();
    }
}
