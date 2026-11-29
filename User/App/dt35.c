#include "dt35.h"
#include "iolink_isdu.h"

//统一走 8 位索引 ISDU 短写
static IOLINK_Status_TypeDef DT35_Write(Master_TypeDef *m,uint8_t index,uint8_t value){
    if(m==NULL){
        return IOLINK_ERR_PARAM;
    }
    return ISDU_Write8(m,index,value);
}

//Index 0x02:写 130(0x82) 恢复出厂参数
IOLINK_Status_TypeDef DT35_ResetParameter(Master_TypeDef *m){
    return DT35_Write(m,0x02u,130u);
}

//Index 0x69:分辨率
IOLINK_Status_TypeDef DT35_SetResolution(Master_TypeDef *m,DT35_Resolution_TypeDef mode){
    if(mode>DT35_RES_10MM){
        return IOLINK_ERR_PARAM;
    }
    return DT35_Write(m,0x69u,(uint8_t)mode);
}

//Index 0x44:激光开关
IOLINK_Status_TypeDef DT35_SetLaser(Master_TypeDef *m,DT35_Laser_TypeDef mode){
    if(mode>DT35_LASER_ON){
        return IOLINK_ERR_PARAM;
    }
    return DT35_Write(m,0x44u,(uint8_t)mode);
}

//Index 0x67:响应时间
IOLINK_Status_TypeDef DT35_SetResponseTime(Master_TypeDef *m,DT35_Response_TypeDef mode){
    if(mode>DT35_RESP_SUPER_FAST){
        return IOLINK_ERR_PARAM;
    }
    return DT35_Write(m,0x67u,(uint8_t)mode);
}

//Index 0x40:输出速率,2^n*2ms
IOLINK_Status_TypeDef DT35_SetOutputRate(Master_TypeDef *m,DT35_OutputRate_TypeDef rate){
    if(rate>DT35_RATE_512MS){
        return IOLINK_ERR_PARAM;
    }
    return DT35_Write(m,0x40u,(uint8_t)rate);
}

//Index 0x43:滤波深度
IOLINK_Status_TypeDef DT35_SetFilterDepth(Master_TypeDef *m,DT35_Filter_TypeDef depth){
    switch(depth){
        case DT35_FILTER_OFF:
        case DT35_FILTER_2:
        case DT35_FILTER_4:
        case DT35_FILTER_8:
        case DT35_FILTER_16:
            return DT35_Write(m,0x43u,(uint8_t)depth);
        default:
            return IOLINK_ERR_PARAM;
    }
}
