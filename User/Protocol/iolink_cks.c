#include "iolink_cks.h"
#include "iolink_types.h"

/*IO-Link 的 6 bit 校验折叠实现
  bit5=b7^b5^b3^b1
  bit4=b6^b4^b2^b0
  bit3=b7^b6
  bit2=b5^b4
  bit1=b3^b2
  bit0=b1^b0*/
static uint8_t bit(uint8_t x,uint8_t n){
    return(uint8_t)((x>>n)&1u);
}

uint8_t IOLINK_Cks6(uint8_t x){
    uint8_t c=0u;

    c|=(uint8_t)((bit(x,7u)^bit(x,5u)^bit(x,3u)^bit(x,1u))<<5);
    c|=(uint8_t)((bit(x,6u)^bit(x,4u)^bit(x,2u)^bit(x,0u))<<4);
    c|=(uint8_t)((bit(x,7u)^bit(x,6u))<<3);
    c|=(uint8_t)((bit(x,5u)^bit(x,4u))<<2);
    c|=(uint8_t)((bit(x,3u)^bit(x,2u))<<1);
    c|=(uint8_t)((bit(x,1u)^bit(x,0u))<<0);

    return c;
}

uint8_t IOLINK_Cks6Octets(const uint8_t *octets,uint8_t count){
    uint8_t x=IOLINK_CKS_SEED;

    for(uint8_t i=0u;i<count;i++){
        x^=octets[i];
    }
    return IOLINK_Cks6(x);
}
