/**
 * @copyright (C) COPYRIGHT 2022 Fortiortech Shenzhen
 * @file      TSD.c
 * @author    Fortiortech  Appliction Team
 * @date      2022-07-13
 * @brief     This file contains TSD function used for Motor Control.
 */

#include <MyProject.h>      /* 需要 mcFocCtrl（FOCCTRL）*/

uint8 Micro_TJ[] = { 70, 71, 72, 74, 75, 76, 77, 79, 80, 81,
	                 82, 83, 84, 86, 87, 88, 89, 91, 92, 93,
	                 95, 96, 97, 99, 100,101,102,104,105,107,
	                 108,110,111,112,114,115,117,118,120,121,
	                 123,124,126,128,129,131,132,134,136,137,
	                 139,141,142,144,146,148,149,151,152,154,
	                 156,158,160
                   };

/**
 * @brief        TSD初始化函数
 * @param        None
 * @return       none
 * @date         2022-09-13
 * @version      1.0
 * @property     Public
*/
void TSD_Init(void)
{
    SetBit(TSD_CR, TSDEN);        //温度保护使能
    SetBit(TSD_CR, TSEN_EN);        //温度传感器使能
}

/**
 * @brief        TSD芯片内部温度
 * @param        None
 * @return       none
 * @date         2023-
}3-24
 * @version      1.0
 * @property     Public
*/
uint8 TSD_Gain(void)
{
    uint8 SetTJ_Value = 0;
	uint8 TJ_Value = TSEN_DR;
	
    SetTJ_Value = Micro_TJ[TJ_Value];
	
    return SetTJ_Value;
}

/* ==================== NTC 原值的 50 点截尾平均 ====================
 * ADC3_DR 是"左次高位对齐"（ADCALIGN=1 → 结果在 [14:3]），取高 8 位（>>7）
 * 存进 50 字节缓冲；30 点平均后分辨率约 1/256 满量程
 * （5.0V 下 ≈17.6mV ≈ NTC 0.3℃），同时省 XDATA。
 */
#define NTC_TRIM_POINTS     (50)
#define NTC_TRIM_DROP       (10)

static uint8  xdata s_ntcBuf[NTC_TRIM_POINTS];
static uint8  xdata s_ntcCnt  = 0;
static uint16 xdata s_ntcTrim = 0;

void NTC_TrimPush(uint8 v)
{
    uint8  i, j, t;
    uint16 sum;

    s_ntcBuf[s_ntcCnt++] = v;
    if (s_ntcCnt < NTC_TRIM_POINTS)
    {
        return;                                 /* 还没满 50 点 */
    }
    s_ntcCnt = 0;

    /* 升序插入排序（50 点最坏约 1225 次比较；每 50ms 才跑一次）*/
    for (i = 1; i < NTC_TRIM_POINTS; i++)
    {
        t = s_ntcBuf[i];
        j = i;
        while ((j > 0) && (s_ntcBuf[j - 1] > t))
        {
            s_ntcBuf[j] = s_ntcBuf[j - 1];
            j--;
        }
        s_ntcBuf[j] = t;
    }

    /* 去掉最小的 10 个和最大的 10 个，取中间 30 个的平均 */
    sum = 0;
    for (i = NTC_TRIM_DROP; i < (NTC_TRIM_POINTS - NTC_TRIM_DROP); i++)
    {
        sum += s_ntcBuf[i];
    }
    s_ntcTrim = (uint16)(sum / (NTC_TRIM_POINTS - 2 * NTC_TRIM_DROP));   /* /30 */
}

uint16 NTC_TrimValue(void)
{
    return s_ntcTrim;
}

/* ==================== NTC：ADC counts → 温度 ====================
 * 表：-20~125℃，每 5℃ 一点，30 点
 * counts = 32768 × [5R/(10k+R)] / 4.5，R 取规格书 R-T Chart 的 R_Typ
 * 本板 P2.5 = AD3，分压结构与 UD 板相同，故表可直接沿用
 * ------------------------------------------------------------------ */
static const uint16 code NTC_CNT[30] = {
	28616,27662,26573,25354,24017,22580,21069,19512,17941,16384,
	14871,13424,12060,10792, 9626, 8565, 7609, 6747, 5981, 5299,
	 4696, 4163, 3693, 3280, 2914, 2595, 2311, 2066, 1849, 1655
};  //基准电压5.0V的温度表
// static const uint16 code NTC_CNT[30] = {
// 	31795,30735,29525,28171,26686,25089,23410,21680,19934,18204,
// 	16523,14915,13400,11991,10696, 9517, 8454, 7497, 6646, 5888,
// 	 5218, 4625, 4103, 3644, 3238, 2883, 2568, 2296, 2054, 1839
// };  //基准电压4.5V的温度表

#define NTC_T_LO      (-200)     /* 表首温度 ×10 = -20.0℃ */
#define NTC_T_STEP    50         /* 步长 ×10 = 5.0℃ */

/* 返回 0.1℃；读数不可信返回 MOTOR_MD_ERR */
int16 Motor_MD(uint16 adc_filt_counts)
{
	uint16 cnt, span, frac, q, rem;
	uint8  i;

	cnt = (uint16)(adc_filt_counts & 0x7FFF);

	if(cnt < 400)   return MOTOR_MD_ERR;     /* ≈0.055V：开路/短路 */
	if(cnt > 31300) return MOTOR_MD_ERR;     /* ≈4.30V：接近参考，反解失真 */

	if(cnt >= NTC_CNT[0])  return (int16)NTC_T_LO;                    /* 比 -20℃ 更冷 */
	if(cnt <= NTC_CNT[29]) return (int16)(NTC_T_LO + 29*NTC_T_STEP);  /* ≥125℃ */

	for(i = 0;i < 29;i++)
		if(cnt >= NTC_CNT[i+1]) break;

	span = (uint16)(NTC_CNT[i] - NTC_CNT[i+1]);
	frac = (uint16)(NTC_CNT[i] - cnt);

	q   = (uint16)(frac * 5 / span);            /* 段内整度 0..5 */
	rem = (uint16)(frac * 5 - q * span);
	q   = (uint16)(q * 10 + rem * 10 / span);   /* 段内 0.1℃ 偏移 0..50 */

	return (int16)(NTC_T_LO + (int16)i * NTC_T_STEP + (int16)q);
}

/**
 * @brief  20ms 节拍调用：读 NTC → Motor_MD() → 存进 mcFocCtrl.NTCTempNum（0.1℃）
 * @note   注意这里吃的就是 mcFocCtrl.NTCTempFlt，而 MD 的 NTCTempFlt
 *         本来就来自 ADC3_DR（AD3 = P2.5 = 本板 NTC），所以函数体无需改通道
 */
void Motor_MD_Sample(void)
{
    int16 temp;

    temp = Motor_MD((uint16)mcFocCtrl.NTCTempFlt);

	if (temp != MOTOR_MD_ERR)
		mcFocCtrl.NTCTempNum = temp;             /* 已经是 0.1℃，不用再乘 10 */
    /* 读数不可信时保持上一次的值不动 */
}
