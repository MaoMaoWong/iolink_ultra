#ifndef IOLINK_ISDU_H
#define IOLINK_ISDU_H

#include "iolink_master.h"

IL_Status_TypeDef ISDU_Write8(Master_TypeDef *m,uint8_t index,uint8_t data);

IL_Status_TypeDef ISDU_Read(Master_TypeDef *m,uint8_t index,uint8_t *buf,uint8_t cap,uint8_t *out_len);

#endif
