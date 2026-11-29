/*
注:1.SICK DT35 的 ISDU 参数封装(分辨率、激光、响应时间、输出速率、滤波)
   2.过程数据读取不在这里,走 Master 的周期读
   3.写参数后必须回读确认,ISDU 写路径本身不可靠,详见 iolink_isdu.c
*/
#ifndef DT35_H
#define DT35_H

#include "iolink_master.h"

//分辨率:0=0.1mm 1=1mm 2=10mm
typedef enum{
    DT35_RES_0_1MM=0,
    DT35_RES_1MM=1,
    DT35_RES_10MM=2
}DT35_Resolution_TypeDef;

//激光开关
typedef enum{
    DT35_LASER_OFF=0,
    DT35_LASER_ON=1
}DT35_Laser_TypeDef;

//响应时间:0=Expert 1=Super-slow 2=Slow 3=Medium 4=Fast 5=Super-fast
typedef enum{
    DT35_RESP_EXPERT=0,
    DT35_RESP_SUPER_SLOW=1,
    DT35_RESP_SLOW=2,
    DT35_RESP_MEDIUM=3,
    DT35_RESP_FAST=4,
    DT35_RESP_SUPER_FAST=5
}DT35_Response_TypeDef;

//输出速率:2^n*2ms,0..8
typedef enum{
    DT35_RATE_2MS=0,
    DT35_RATE_4MS=1,
    DT35_RATE_8MS=2,
    DT35_RATE_16MS=3,
    DT35_RATE_32MS=4,
    DT35_RATE_64MS=5,
    DT35_RATE_128MS=6,
    DT35_RATE_256MS=7,
    DT35_RATE_512MS=8
}DT35_OutputRate_TypeDef;

//滤波深度:1=OFF 2/4/8/16
typedef enum{
    DT35_FILTER_OFF=1,
    DT35_FILTER_2=2,
    DT35_FILTER_4=4,
    DT35_FILTER_8=8,
    DT35_FILTER_16=16
}DT35_Filter_TypeDef;

//ISDU index:0x02 复位 0x69 分辨率 0x44 激光 0x67 响应时间 0x40 输出速率 0x43 滤波深度
IOLINK_Status_TypeDef DT35_ResetParameter(Master_TypeDef *m);
IOLINK_Status_TypeDef DT35_SetResolution(Master_TypeDef *m,DT35_Resolution_TypeDef mode);
IOLINK_Status_TypeDef DT35_SetLaser(Master_TypeDef *m,DT35_Laser_TypeDef mode);
IOLINK_Status_TypeDef DT35_SetResponseTime(Master_TypeDef *m,DT35_Response_TypeDef mode);
IOLINK_Status_TypeDef DT35_SetOutputRate(Master_TypeDef *m,DT35_OutputRate_TypeDef rate);
IOLINK_Status_TypeDef DT35_SetFilterDepth(Master_TypeDef *m,DT35_Filter_TypeDef depth);

#endif
