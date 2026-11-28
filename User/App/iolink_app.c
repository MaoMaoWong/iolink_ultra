#include "iolink_app.h"
#include "iolink_master.h"
#include "iolink_phy.h"
#include "iolink_config.h"
#include "max14824.h"
#include "board.h"
#include "dt35.h"
#include "can_link.h"
#include "main.h"
#include "usart.h"

Master_TypeDef s_master;
static uint16_t s_pd_raw;
static bool s_pd_valid;
static uint32_t s_lost_ms;

static void IolApp_OnPd(void *user,const uint8_t *pd,uint16_t len,bool valid){
    (void)user;

    if(len<2u){
        return;
    }
    s_pd_raw=(uint16_t)(((uint16_t)pd[0]<<8)|pd[1]);
    s_pd_valid=valid;

    (void)CanLink_SendPd(s_pd_raw,valid);
}

static void IolApp_OnState(void *user,Master_State_TypeDef state){
    (void)user;

    if(state==MASTER_STATE_LINK_LOST){
        s_lost_ms=HAL_GetTick();
    }
}

void IolApp_Init(void){
    Master_Callbacks_TypeDef cb={0};
    bool ok;

    CanLink_Init();

    (void)Max14824_Init();
    IolPhy_Init();

    cb.OnPd=IolApp_OnPd;
    cb.OnState=IolApp_OnState;

    ok=Master_Init(&s_master,IOL_CYCLE_MS,&cb,NULL);

    /* 进 OPERATE 后写一次分辨率,失败不影响周期读 */
    if(ok){
        (void)DT35_SetResolution(&s_master,DT35_RES_0_1MM);
    }
}

void IolApp_Tick(void){
    uint32_t now=HAL_GetTick();

    if(s_master.state==MASTER_STATE_LINK_LOST){
        if((uint32_t)(now-s_lost_ms)>=IOL_RECOVER_DELAY_MS){
            (void)Master_Recover(&s_master);
            s_lost_ms=HAL_GetTick();
        }
        return;
    }

    Master_Process(&s_master,now);
}

bool IolApp_IsOperate(void){
    return s_master.state==MASTER_STATE_OPERATE;
}

bool IolApp_GetPd(uint16_t *pd){
    if(pd==NULL){
        return false;
    }
    *pd=s_pd_raw;
    return true;
}

bool IolApp_GetPdValid(void){
    return s_pd_valid;
}

/* ---------------- HAL 回调转发 ---------------- */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin){
    if(GPIO_Pin==MAX_IRQ_PIN){
        Max14824_OnIrq();
    }
}
