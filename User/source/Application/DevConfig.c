/************************************************************************************
 * @Author       : FengYu
 * @Date         : 2026-07-07 14:18:18
 * @LastEditors  : zhangbao zhb@wujiang.com
 * @LastEditTime : 2026-07-08 13:31:17
 * @Description  : 设备配置模块
 * @
 * @Copyright (c) 2026 by ${git_name_email}, All Rights Reserved.
*************************************************************************************/

/******************************************************************************
 * 头文件
 ******************************************************************************/
#include "Myproject.h"
#include "DevConfig.h"
#include "CanProtocol.h"


/******************************************************************************
 * 宏定义
 ******************************************************************************/

#define AT24CXX_CFG_ADDR              0x0000
#define WARNING_INFO(enable, time)    (((enable & 0x01) << 6) | (time & 0x3F))
/* VALUE2TRAN / TRAN2VALUE 已移到 DevConfig.h 统一提供 */

/* 转速控制精度 (rpm)，三档通用 */
#define CFG_SPEED_PRECISION         (1)

/* ==========================================================================
 *  按电机型号的出厂默认参数表
 * --------------------------------------------------------------------------
 *  为什么放在这里而不是 Protect.h：
 *    UD 的设计里，电压/电流/温度的告警与停机阈值是"可配置"的，存在 EEPROM
 *    的 MotorDrvCfg_t 里，运行期由 AlarmMonitor 读取。所以本节只是"出厂默认值"，
 *    现场可以通过 CAN 改写。而 Protect.h 里的是"不可配"的 L1 硬保护。
 *
 *  单位约定（与 DevConfig.h 的 MotorDrvCfg_t 字段注释一致）：
 *    电压  0.01V   → 1200 = 12.00V
 *    电流  0.01A   → 5000 = 50.00A
 *    温度  0.1℃    → 800  = 80.0℃
 *    转速  rpm     → 1800 = 1800rpm
 *
 *  ⚠ 两类字段的存储方式不同，绝对不能混：
 *    uint16_t 字段（rated_* / max_* / min_* / *_speed / overspeed_* / stall_*）
 *        → 直接存原值，不要用 VALUE2TRAN
 *    int16_t  字段（volt_* / curr_* / drv_temp_* / mot_temp_*）
 *        → 必须用 VALUE2TRAN() 偏移，即 存储值 = 真实值 - 32767
 *          因为 int16 装不下 36.00V 这种 3600 的正数（其实装得下，但协议约定
 *          用 32767 当零点，这样 ±655V 范围都能表示）
 * ========================================================================== */

#if   (MOTOR_SELECT == MOTOR_12V_600W)
/* ---- 12V 600W：SOUTMAX=70A，最高转速 1100rpm，额定电流约 50A ---- */
#define CFG_RATED_VOLTAGE       (1200)      /* (0.01V) 额定电压 12.00V */
#define CFG_MAX_VOLTAGE         (1500)      /* (0.01V) 允许最高电压 15.00V，超过视为异常 */
#define CFG_MIN_VOLTAGE         (1000)      /* (0.01V) 允许最低电压 10.00V，低于视为异常 */
#define CFG_VOLT_HIGH_ALARM     (1450)      /* (0.01V) 过压报警 14.50V，二级告警不停机 */
#define CFG_VOLT_LOW_ALARM      (1050)      /* (0.01V) 欠压报警 10.50V，一级告警不停机 */
#define CFG_VOLT_HIGH_STOP      (1550)      /* (0.01V) 过压停机 15.50V，三级故障强制停机 */
#define CFG_RATED_CURRENT       (5000)      /* (0.01A) 额定电流 50A */
#define CFG_MAX_CURRENT         (8000)      /* (0.01A) 允许最大电流 80A */
#define CFG_CURR_HIGH_ALARM     (7500)      /* (0.01A) 过流报警 75A（略高于 SOUTMAX 70A） */
#define CFG_CURR_HIGH_STOP      (8500)      /* (0.01A) 过流停机 85A，必须 < HWOCValue 90A */
#define CFG_MAX_SPEED           (1100)      /* (rpm)   最高转速，与 Customer.h 的 MOTOR_SPEED_MAX_RPM 一致 */
#define CFG_IDLE_SPEED          (150)       /* (rpm)   怠速转速（给定 0% 时保持的最低转速） */
#define CFG_OVERSPEED_ALARM     (1200)      /* (rpm)   超速报警，比最高转速高约 9% */
#define CFG_STALL_ALARM         (100)       /* (rpm)   失速报警门槛，比怠速 150 低，低于此判定堵转 */
#define CFG_OVERSPEED_STOP      (1300)      /* (rpm)   超速停机 */

#elif (MOTOR_SELECT == MOTOR_24V_1200W)
/* ---- 24V 1200W：SOUTMAX=70A，最高转速 1385rpm，额定电流约 50A ---- */
#define CFG_RATED_VOLTAGE       (2400)      /* (0.01V) 24.00V */
#define CFG_MAX_VOLTAGE         (2900)      /* (0.01V) 29.00V */
#define CFG_MIN_VOLTAGE         (2000)      /* (0.01V) 20.00V */
#define CFG_VOLT_HIGH_ALARM     (2850)      /* (0.01V) 28.50V */
#define CFG_VOLT_LOW_ALARM      (2050)      /* (0.01V) 20.50V */
#define CFG_VOLT_HIGH_STOP      (2950)      /* (0.01V) 29.50V */
#define CFG_RATED_CURRENT       (5000)      /* (0.01A) 50A */
#define CFG_MAX_CURRENT         (8000)      /* (0.01A) 80A */
#define CFG_CURR_HIGH_ALARM     (7500)      /* (0.01A) 75A */
#define CFG_CURR_HIGH_STOP      (8500)      /* (0.01A) 85A，< HWOCValue 90A */
#define CFG_MAX_SPEED           (1385)      /* (rpm)   与 MOTOR_SPEED_MAX_RPM 一致 */
#define CFG_IDLE_SPEED          (150)       /* (rpm) */
#define CFG_OVERSPEED_ALARM     (1500)      /* (rpm)   1385 × 1.08 */
#define CFG_STALL_ALARM         (100)       /* (rpm) */
#define CFG_OVERSPEED_STOP      (1600)      /* (rpm) */

#elif (MOTOR_SELECT == MOTOR_36V_2160W)
/* ---- 36V 2400W：SOUTMAX=90A，最高转速 1800rpm，额定电流约 66A ----
 * ⚠ 量程限制：本板 VREF=5.0V + 分压 1150/150 → 母线满量程只有 38.33V。
 *   36V 标称已经贴住量程上限，所以过压点只能设在 38.3V 以内，形同虚设。
 *   硬件把 RV2 由 150k 改为 82k（满量程 59.4V）后，再改成：
 *     MAX_VOLTAGE 4400 / VOLT_HIGH_ALARM 4300 / VOLT_HIGH_STOP 4400 */
#define CFG_RATED_VOLTAGE       (3600)      /* (0.01V) 36.00V */
#define CFG_MAX_VOLTAGE         (3830)      /* (0.01V) 38.30V = 当前量程上限 */
#define CFG_MIN_VOLTAGE         (3000)      /* (0.01V) 30.00V */
#define CFG_VOLT_HIGH_ALARM     (3750)      /* (0.01V) 36.50V（只剩 1.8V 余量，勉强可用） */
#define CFG_VOLT_LOW_ALARM      (3050)      /* (0.01V) 30.50V */
#define CFG_VOLT_HIGH_STOP      (3800)      /* (0.01V) 38.30V，贴量程上限，容易误判 → 建议先禁用 */
#define CFG_RATED_CURRENT       (6700)      /* (0.01A) 66A */
#define CFG_MAX_CURRENT         (10000)     /* (0.01A) 100A */
#define CFG_CURR_HIGH_ALARM     (9500)      /* (0.01A) 95A */
#define CFG_CURR_HIGH_STOP      (11000)     /* (0.01A) 110A，< HWOCValue 120A */
#define CFG_MAX_SPEED           (1800)      /* (rpm)   与 MOTOR_SPEED_MAX_RPM 一致 */
#define CFG_IDLE_SPEED          (150)       /* (rpm) */
#define CFG_OVERSPEED_ALARM     (1900)      /* (rpm)   1800 × 1.06 */
#define CFG_STALL_ALARM         (100)       /* (rpm) */
#define CFG_OVERSPEED_STOP      (2000)      /* (rpm) */

#elif (MOTOR_SELECT == MOTOR_36V_2880W)
#define CFG_RATED_VOLTAGE       (3600)      /* (0.01V) 36.00V */
#define CFG_MAX_VOLTAGE         (3830)      /* (0.01V) 38.30V = 当前量程上限 */
#define CFG_MIN_VOLTAGE         (3000)      /* (0.01V) 30.00V */
#define CFG_VOLT_HIGH_ALARM     (3750)      /* (0.01V) 36.50V（只剩 1.8V 余量，勉强可用） */
#define CFG_VOLT_LOW_ALARM      (3050)      /* (0.01V) 30.50V */
#define CFG_VOLT_HIGH_STOP      (3800)      /* (0.01V) 38.30V，贴量程上限，容易误判 → 建议先禁用 */
#define CFG_RATED_CURRENT       (6700)      /* (0.01A) 66A */
#define CFG_MAX_CURRENT         (10000)     /* (0.01A) 100A */
#define CFG_CURR_HIGH_ALARM     (9500)      /* (0.01A) 95A */
#define CFG_CURR_HIGH_STOP      (11000)     /* (0.01A) 110A，< HWOCValue 120A */
#define CFG_MAX_SPEED           (1800)      /* (rpm)   与 MOTOR_SPEED_MAX_RPM 一致 */
#define CFG_IDLE_SPEED          (150)       /* (rpm) */
#define CFG_OVERSPEED_ALARM     (1900)      /* (rpm)   1800 × 1.06 */
#define CFG_STALL_ALARM         (100)       /* (rpm) */
#define CFG_OVERSPEED_STOP      (2000)      /* (rpm) */

#elif (MOTOR_SELECT == MOTOR_36V_5000W)
#define CFG_RATED_VOLTAGE       (3600)      /* (0.01V) 36.00V */
#define CFG_MAX_VOLTAGE         (3830)      /* (0.01V) 38.30V = 当前量程上限 */
#define CFG_MIN_VOLTAGE         (2000)      /* (0.01V) 30.00V */
#define CFG_VOLT_HIGH_ALARM     (3750)      /* (0.01V) 36.50V（只剩 1.8V 余量，勉强可用） */
#define CFG_VOLT_LOW_ALARM      (3050)      /* (0.01V) 30.50V */
#define CFG_VOLT_HIGH_STOP      (3800)      /* (0.01V) 38.30V，贴量程上限，容易误判 → 建议先禁用 */
#define CFG_RATED_CURRENT       (20000)      /* (0.01A) 66A */
#define CFG_MAX_CURRENT         (25000)     /* (0.01A) 100A */
#define CFG_CURR_HIGH_ALARM     (23000)      /* (0.01A) 95A */
#define CFG_CURR_HIGH_STOP      (18500)     /* (0.01A) 110A，< HWOCValue 120A */
#define CFG_MAX_SPEED           (2100)      /* (rpm)   与 MOTOR_SPEED_MAX_RPM 一致 */
#define CFG_IDLE_SPEED          (150)       /* (rpm) */
#define CFG_OVERSPEED_ALARM     (2200)      /* (rpm)   1800 × 1.06 */
#define CFG_STALL_ALARM         (100)       /* (rpm) */
#define CFG_OVERSPEED_STOP      (2250)      /* (rpm) */

#endif


/* ==========================================================================
 *  出厂默认配置
 * --------------------------------------------------------------------------
 *  第 0 列为字段            第 1 列为取值            第 2 列为说明
 *  约定：
 *    · WARNING_INFO(enable, time)
 *        enable = 0 表示该路告警【禁用】，1 表示启用
 *        time   = 持续时间/延迟时间，单位秒，范围 1~63
 *      例：WARNING_INFO(1, 30) = 启用，持续 30s 才确认
 *          WARNING_INFO(0, 30) = 禁用（time 值无意义，只是为了留下现场可改的初值）
 * ========================================================================== */
#define MOTOR_DRV_CFG_DEFAULT() do { \
        /* ---- 版本与身份 ---- */ \
        s_dev_cfg.motor_cfg.hw_ver[0]           = 1;                          /* 硬件版本 aaa.bbb.ccc.ddd 的 aaa；[1..3] 由 memset 清零 */ \
        s_dev_cfg.motor_cfg.sw_ver[0]           = 1;                          /* 软件版本主版本号 */ \
        s_dev_cfg.motor_cfg.proto_ver[0]        = 1;                          /* 规约版本主版本号 */ \
        s_dev_cfg.motor_cfg.ctrl_type           = DEV_CTRL_TYPE;              /* 操控端类型 1=船端（见 DevConfig.h:19） */ \
        /* ---- 速度环 PI 系数（从 Customer.h 的 SKP/SKI/SKD 带过来） ---- */ \
        s_dev_cfg.motor_cfg.speed_kp            = SKP;                        /* Q12 格式 */ \
        s_dev_cfg.motor_cfg.speed_ki            = SKI;                        /* Q15 格式 */ \
        s_dev_cfg.motor_cfg.speed_kd            = SKD;                        /* Q12 格式 */ \
        /* ---- 电机身份：必须等于 MOTOR_SELECT，否则上位机识别错板 ---- */ \
        s_dev_cfg.motor_cfg.motor_type          = MOTOR_SELECT;               /* 1=12V-600W, 2=24V-1200W, 3=36V-2400W */ \
        s_dev_cfg.motor_cfg.speed_precision     = CFG_SPEED_PRECISION; /* (rpm) 转速控制精度 */ \
        s_dev_cfg.motor_cfg.max_speed           = CFG_MAX_SPEED;              /* (rpm) 最高转速 */ \
        s_dev_cfg.motor_cfg.idle_speed          = CFG_IDLE_SPEED;             /* (rpm) 怠速转速 */ \
        /* ---- 浸水检测：本板无浸水传感器，全部禁用 ---- */ \
        s_dev_cfg.motor_cfg.drv_water_alarm.value   = WARNING_INFO(0, 5);    /* 驱动浸水：禁用 */ \
        s_dev_cfg.motor_cfg.drv_water_stop.value    = WARNING_INFO(0, 5);    /* 驱动浸水停机：禁用 */ \
        s_dev_cfg.motor_cfg.mot_water_alarm.value   = WARNING_INFO(0, 5);    /* 电机浸水：禁用 */ \
        s_dev_cfg.motor_cfg.mot_water_stop.value    = WARNING_INFO(0, 5);    /* 电机浸水停机：禁用 */ \
        /* ---- 转速控制增量（单位 10rpm，即 100 = 1000rpm） ---- */ \
        s_dev_cfg.motor_cfg.max_speed_inc       = 100;                        /* 最大增量 1000rpm */ \
        s_dev_cfg.motor_cfg.min_speed_inc       = 10;                         /* 最小增量 100rpm */ \
        /* ---- 额定值（uint16 原值，不要 VALUE2TRAN） ---- */ \
        s_dev_cfg.motor_cfg.rated_voltage       = CFG_RATED_VOLTAGE;          /* (0.01V) */ \
        s_dev_cfg.motor_cfg.rated_current       = CFG_RATED_CURRENT;          /* (0.01A) */ \
        s_dev_cfg.motor_cfg.fwd_power_pct       = 100;                        /* 正向允许输入功率 100% */ \
        s_dev_cfg.motor_cfg.rev_power_pct       = 100;                        /* 反向允许输入功率 100% */ \
        s_dev_cfg.motor_cfg.max_voltage         = CFG_MAX_VOLTAGE;            /* (0.01V) 上限 */ \
        s_dev_cfg.motor_cfg.min_voltage         = CFG_MIN_VOLTAGE;            /* (0.01V) 下限 */ \
        s_dev_cfg.motor_cfg.max_current         = CFG_MAX_CURRENT;            /* (0.01A) 上限 */ \
        /* ---- 电压告警/停机（int16 字段，必须 VALUE2TRAN） ---- */ \
        s_dev_cfg.motor_cfg.volt_high_alarm     = VALUE2TRAN(CFG_VOLT_HIGH_ALARM);  /* 过压报警 */ \
        s_dev_cfg.motor_cfg.volt_low_alarm      = VALUE2TRAN(CFG_VOLT_LOW_ALARM);   /* 欠压报警 */ \
        s_dev_cfg.motor_cfg.volt_high_stop      = VALUE2TRAN(CFG_VOLT_HIGH_STOP);   /* 过压停机 */ \
        s_dev_cfg.motor_cfg.volt_alarm.value    = WARNING_INFO(1, 5);         /* 电压告警：启用，持续 30s 确认 */ \
        s_dev_cfg.motor_cfg.volt_stop.value     = WARNING_INFO(1, 5);         /* 电压停机：启用；36V 档量程贴边建议先改 0 */ \
        /* ---- 电流告警/停机 ---- */ \
        s_dev_cfg.motor_cfg.curr_high_alarm     = VALUE2TRAN(CFG_CURR_HIGH_ALARM);  /* 过流报警 */ \
        s_dev_cfg.motor_cfg.curr_low_alarm      = VALUE2TRAN(0);               /* 欠流报警 0A = 关闭该路 */ \
        s_dev_cfg.motor_cfg.curr_high_stop      = VALUE2TRAN(CFG_CURR_HIGH_STOP);   /* 过流停机 */ \
        s_dev_cfg.motor_cfg.curr_alarm.value    = WARNING_INFO(1, 5);         /* 过流告警：启用 */ \
        s_dev_cfg.motor_cfg.curr_stop.value     = WARNING_INFO(0, 5);         /* 过流停机：禁用，避免与 L1 软过流重复触发 */ \
        /* ---- 驱动温度（NTC，走 mcFocCtrl.NTCTempNum，0.1℃） ---- */ \
        s_dev_cfg.motor_cfg.drv_temp_high_alarm = VALUE2TRAN(850);             /* 80.0℃ 报警 */ \
        s_dev_cfg.motor_cfg.drv_temp_low_alarm  = VALUE2TRAN(0);               /* 0.0℃ 低温报警（编码下限，见下方说明） */ \
        s_dev_cfg.motor_cfg.drv_temp_high_stop  = VALUE2TRAN(900);             /* 85.0℃ 停机 */ \
        s_dev_cfg.motor_cfg.drv_temp_alarm.value= WARNING_INFO(1, 5);         /* 温度告警：启用 */ \
        s_dev_cfg.motor_cfg.drv_temp_stop.value = WARNING_INFO(1, 5);         /* 温度停机：先禁用，NTC 实测稳定后再开 */ \
        /* ---- 电机温度（本板未接第二路 NTC，先禁用） ---- */ \
        s_dev_cfg.motor_cfg.mot_temp_high_alarm = VALUE2TRAN(1000);            /* 100.0℃ */ \
        s_dev_cfg.motor_cfg.mot_temp_low_alarm  = VALUE2TRAN(0);               /* 0.0℃ */ \
        s_dev_cfg.motor_cfg.mot_temp_high_stop  = VALUE2TRAN(1100);            /* 110.0℃ */ \
        s_dev_cfg.motor_cfg.mot_temp_alarm.value= WARNING_INFO(0, 30);         /* 电机温度告警：禁用 */ \
        s_dev_cfg.motor_cfg.mot_temp_stop.value = WARNING_INFO(0, 30);         /* 电机温度停机：禁用 */ \
        /* ---- 转速告警/停机（uint16 字段，直接存 rpm，不要 VALUE2TRAN） ---- */ \
        s_dev_cfg.motor_cfg.overspeed_alarm     = CFG_OVERSPEED_ALARM;         /* 超速报警 (rpm) */ \
        s_dev_cfg.motor_cfg.stall_alarm         = CFG_STALL_ALARM;             /* 失速门槛 (rpm) */ \
        s_dev_cfg.motor_cfg.overspeed_stop      = CFG_OVERSPEED_STOP;          /* 超速停机 (rpm) */ \
        s_dev_cfg.motor_cfg.speed_alarm.value   = WARNING_INFO(1, 30);         /* 转速告警：启用 */ \
        s_dev_cfg.motor_cfg.speed_stop.value    = WARNING_INFO(0, 30);         /* 转速停机：先禁用，避免与 L1 堵转重复 */ \
    } while(0)

/******************************************************************************
 * 函数声明
 ******************************************************************************/

static uint32_t DevConfig_CalcCRC(const uint8_t *dat, uint16_t len);


/******************************************************************************
 * 内部变量
 ******************************************************************************/
static DevConfig_t xdata s_dev_cfg; ///< 设备配置参数结构体
MotorDrvCfg_t xdata *g_motor_cfg; ///< 电机驱动配置参数指针
volatile uint8_t xdata g_cfg_load_state = CFG_LOAD_DEFAULT;  ///< 本次上电配置来源


/******************************************************************************
 * 参数读写接口
 ******************************************************************************/

/// @brief 载入本地参数
/// @param cfg 配置参数结构体指针
/// @retval None
void DevConfig_LoadParam(void)
{
    uint8 use_default = 1;        /* 1 = 本次使用默认值；0 = 使用 EEPROM 里的有效配置 */

    (void)EEPROM_Init();

#if (CFG_USE_EEPROM)
    /* 96 字节：读可以跨页，一次读完 */
    if (EEPROM_OK == EEPROM_ReadBuffer(AT24CXX_CFG_ADDR, (uint16)sizeof(DevConfig_t), (uint8 *)&s_dev_cfg))
    {
        if ((s_dev_cfg.magic == DEV_CONFIG_MAGIC_NUMBER) &&
            (s_dev_cfg.crc == DevConfig_CalcCRC((const uint8_t *)&s_dev_cfg.motor_cfg,
                                                sizeof(MotorDrvCfg_t))))
        {
            use_default = 0;        /* EEPROM 配置有效，直接用 */
        }
    }
#else
    /* CFG_USE_EEPROM == 0：不读 EEPROM，强制走默认值 */
#endif

    if (use_default)
    {
        memset(&s_dev_cfg, 0, sizeof(DevConfig_t));
        s_dev_cfg.magic = DEV_CONFIG_MAGIC_NUMBER;
        MOTOR_DRV_CFG_DEFAULT();
        s_dev_cfg.crc = 0;
        g_cfg_load_state = CFG_LOAD_DEFAULT;

#if (CFG_SAVE_DEFAULT_ON_BOOT)
        /* 把默认值写进 EEPROM（96B，阻塞约 50ms）。
         * 此时在 SoftwareInit() 里、HardwareInit() 之前，看门狗已配成 500ms，安全。 */
        DevConfig_ForceSave();
        g_cfg_load_state = CFG_LOAD_DEFAULT_SAVED;
#endif
    }
    else
    {
        g_cfg_load_state = CFG_LOAD_EEPROM;
    }

    g_motor_cfg = &s_dev_cfg.motor_cfg;
}

/// @brief 写入设备配置参数（有变化才写）
/// @param cfg 配置参数结构体指针
/// @retval None
void DevConfig_WriteParam(const void *cfg)
{
    if (cfg == NULL)
        return;

    if (memcmp(&s_dev_cfg.motor_cfg, cfg, sizeof(MotorDrvCfg_t)) == 0)
        return;      /* 和当前配置一样 → 直接返回，不写盘 */

    s_dev_cfg.crc = DevConfig_CalcCRC((const uint8_t *)cfg, sizeof(MotorDrvCfg_t));
    memcpy(&s_dev_cfg.motor_cfg, cfg, sizeof(MotorDrvCfg_t));

    /* 必须写 &s_dev_cfg（含 magic + motor_cfg + crc 共 96 字节）。
       原代码写的是 cfg 指针（只有 88 字节的 motor_cfg），
       一是越界读 8 字节，二是 magic/crc 没进 EEPROM，下次上电校验必失败。 */
    (void)EEPROM_WriteBuffer(AT24CXX_CFG_ADDR, (uint16)sizeof(DevConfig_t),
                             (const uint8 *)&s_dev_cfg);
}

/// @brief 强制把当前 s_dev_cfg 落盘（不做"是否变化"比较）
/// @note  内部写 96 字节 EEPROM，约 50ms 阻塞；只能在主循环 / 初始化阶段调用
void DevConfig_ForceSave(void)
{
    s_dev_cfg.crc = DevConfig_CalcCRC((const uint8_t *)&s_dev_cfg.motor_cfg,
                                      sizeof(MotorDrvCfg_t));

    (void)EEPROM_WriteBuffer(AT24CXX_CFG_ADDR, (uint16)sizeof(DevConfig_t),
                             (const uint8 *)&s_dev_cfg);
}

/// @brief 获取设备配置参数指针
/// @param None
/// @return 配置参数结构体指针
void *DevConfig_GetParam(void)
{
    return g_motor_cfg;
}

/// @brief 将配置中的速度环PI参数写入硬件寄存器
/// @param None
/// @retval None
void DevConfig_ApplySpeedPI(void)
{
    PI1_KP = g_motor_cfg->speed_kp;
    PI1_KI = g_motor_cfg->speed_ki;
}


/******************************************************************************
 * 内存读写接口(已注释)
 ******************************************************************************/

/*
/// @brief 从内存读取配置数据
/// @param addr 内存地址
/// @param buf 数据缓冲区指针
/// @param len 数据长度
/// @retval 实际读取的字节数
uint16 DevConfig_MemRead(uint32_t addr, uint8_t *buf, uint16_t len)
{
    uint16_t i;
    if (buf == NULL || len == 0) {
        return 0;
    }

    for (i = 0; i < len; i++) {
        buf[i] = *((uint8_t *)(addr + i));
    }

    return len;
}

/// @brief 向内存写入配置数据
/// @param addr 内存地址
/// @param buf 数据缓冲区指针
/// @param len 数据长度
/// @retval 实际写入的字节数
uint16 DevConfig_MemWrite(uint32_t addr, const uint8_t *buf, uint16_t len)
{
    uint16_t i;
    if (buf == NULL || len == 0) {
        return 0;
    }

    for (i = 0; i < len; i++) {
        *((uint8_t *)(addr + i)) = buf[i];
    }

    return len;
}
*/

/******************************************************************************
 * CRC计算函数
 ******************************************************************************/

/// @brief 计算配置参数CRC32校验码
/// @param cfg 配置参数结构体指针
/// @retval CRC32校验码
static uint32_t DevConfig_CalcCRC(const uint8_t *dat, uint16_t len)
{
    uint32_t crc = 0xFFFFFFFF;
    uint16_t i, j;

    for (i = 0; i < len; i++)
    {
        crc ^= (uint32_t)dat[i];
        for (j = 0; j < 8; j++)
        {
            if (crc & 0x01)
            {
                crc = (crc >> 1) ^ 0xEDB88320;
            }
            else
            {
                crc >>= 1;
            }
        }
    }

    return crc ^ 0xFFFFFFFF;
}

