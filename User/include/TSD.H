#ifndef __TSD_H__
#define __TSD_H__


#include <FU68xx_6.h>

/*************************************************************************************///External Function
extern void TSD_Init(void);                
extern uint8 TSD_Gain(void);               

/* ===== NTC 驱动模块温度：本板 P2.5 = AD3，+5V—[10K]—AD3—[NTC]—GND ===== */
#define NTC_TEMP_ERR        ((int16)9999)
#define MOTOR_MD_ERR        ((int16)-32768)   /* NTC 开路/饱和时的返回值 */

extern int16 Motor_MD(uint16 adc_filt_counts);
extern void  Motor_MD_Sample(void);
extern void   NTC_TrimPush(uint8 v);
extern uint16 NTC_TrimValue(void);

#endif