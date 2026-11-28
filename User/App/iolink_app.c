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
 *
 * DT35 的过程数据单位由 ISDU Index 0x69 决定：0=0.1mm 1=1mm 2=10mm。
 * 出厂默认是 1，本项目要求 0.1mm。这个值存在传感器自己的参数里，掉电不丢，
 * 所以**不需要每次开机都写**——而且 ISDU 写路径目前不可靠（写完会在队列里
 * 留一个没被消费的应答字节，把下一个事务顶错位），能不写就不写。
 *
 * 这里的策略：进 OPERATE 后读一次 0x69。
 *   读到 0            -> 正常，直接用
 *   读到别的          -> 传感器被换过或恢复了出厂，才尝试写一次
 *   读/写都失败       -> 单位不可信，CAN 上的 valid 位置 0，让下游别用这个数
 */
static bool s_res_ok;
static bool s_res_checked;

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

    /* 单位不可信时强制报无效，避免下游拿着 10 倍误差的数值跑 */
    (void)CanLink_SendPd(s_pd_raw,valid&&s_res_ok);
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
    /* 唤醒失败不要紧，Tick 里的 Master_Recover 会把链接拉起来，
     * 分辨率检查等到真正进 OPERATE 再做 */
    (void)ok;
}

/* 进 OPERATE 后确认一次距离单位。最多试 3 次，失败不阻塞周期读，只是把 valid 关掉。 */
static uint8_t s_res_tries;

static void IolApp_CheckResolution(void){
    uint8_t buf[2]={0};
    uint8_t len=0u;

    if(s_res_checked||s_res_tries>=3u){
        return;
    }
    s_res_tries++;

    if(ISDU_Read(&s_master,0x69u,buf,(uint8_t)sizeof(buf),&len)!=IL_OK||len<1u){
        return;                     /* 读不出来，下一个 tick 再试 */
    }
    if(buf[0]==(uint8_t)DT35_RES_0_1MM){
        s_res_ok=true;              /* 已经是 0.1mm，不用写 */
        s_res_checked=true;
        return;
    }

    /* 不是 0.1mm 才写（写路径目前不可靠，尽量不碰） */
    if(DT35_SetResolution(&s_master,DT35_RES_0_1MM)==IL_OK){
        s_res_ok=true;
    }
    s_res_checked=true;
}

void IolApp_Tick(void){
    uint32_t now=HAL_GetTick();

    if(s_master.state!=MASTER_STATE_OPERATE){
        s_res_checked=false;        /* 掉线后重新确认 */
        s_res_tries=0u;
    }else{
        IolApp_CheckResolution();
    }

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
