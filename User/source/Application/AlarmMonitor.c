/************************************************************************************
 * @Author       : FengYu
 * @Date         : 2026-07-09
 * @Description  : 基于MotorDrvCfg_t的可配置告警监控模块实现
 * @Copyright (c) 2026 by FengYu, All Rights Reserved.
*************************************************************************************/
#include <MyProject.h>          /* 必须先：FU68xx_6.h 在这里定义 uint8 */
#include "AlarmMonitor.h"

/************************ 模块变量 ************************/
AlarmMonitor_t xdata g_alarm_monitor;

volatile uint8_t  xdata g_alarm_evt       = ALARM_EVT_NONE;      /* 事件码  0 = 没有事件（ALARM_EVT_NONE）*/
volatile uint16_t xdata g_alarm_evt_value = 0;                   /* 事件发生时的"实测值"（不是阈值），单位随事件类型变化 */
volatile uint16_t xdata g_alarm_evt_limit = 0;                   /* 事件发生时的"阈值"，单位同 value */

/************************ OVP/NTC 保护状态 ************************/
static int16_t xdata s_ovp_filtered = 0;   /* OVP ADC 滤波值(0~32767) */
static uint16_t xdata s_ovp_volt_cv  = 0;   /* OVP 换算后的输入电压(0.01V) */
static uint8_t xdata s_ovp_inited   = 0;   /* 首次采样直接装载，避免上电从0爬升 */

/// @brief 判断WorningInfo_t是否使能
/// @param info 报警信息
/// @retval 1=使能 0=未使能
static uint8_t alarm_is_enabled(WorningInfo_t info)
{
    /* 0=无操作，1=使能，2=禁止，3=无效 */
    return (info.reg.enable == 1) ? 1 : 0;
}

/// @brief 获取WorningInfo_t超时时间(ms)
/// @param info 报警信息
/// @retval 超时时间(ms), 最小1000ms
static uint16_t alarm_get_timeout_ms(WorningInfo_t info)
{
    uint16_t t = info.reg.time;
    return (t > 0) ? (t * 1000u) : 1000u;
}

/// @brief 更新单项告警计时器并判断是否触发
/// @param cnt 计时器指针(ms)
/// @param active 激活标志指针
/// @param condition 1=条件满足 0=条件不满足
/// @param timeout_ms 超时时间(ms)
/// @retval 1=刚触发或已激活 0=未激活
static uint8_t alarm_update_timer(uint16_t *cnt,        /* 计数器地址        */
                                  uint8_t  *active,     /* 确认标志地址      */
                                  uint8_t   condition,  /* 本拍条件 1/0      */
                                  uint16_t  timeout_ms) /* 确认时间 ms       */
{
    if (condition)                 /* ===== 条件满足：累计计时 ===== */
    {
        if (*active)               /* 之前已经确认过了          */
        {
            return 1;              /* 不再累加，直接告诉调用方"已确认" */
        }

        if (*cnt < timeout_ms)     /* 还没到时间：本拍 +1ms    */
        {
            (*cnt)++;
        }

        if (*cnt >= timeout_ms)    /* 累计够了 → 置确认标志    */
        {
            *active = 1;           /* 写回调用方那块内存       */
            return 1;              /* 返回 1 表示"本拍刚确认"  */
        }
    }
    else                           /* ===== 条件不满足 ===== */
    {
        /* 已确认的项：正常撤销（带回差，不会抖）
           未确认的项：计数递减而不是清零，容忍阈值附近的噪声毛刺，
                       避免"永远数不满" */
        if (*active)
        {
            *cnt    = 0;
            *active = 0;
        }
        else if (*cnt > 0)
        {
            (*cnt)--;              /* 每次失败只扣 1ms，抗单点毛刺 */
        }
    }

    return 0;                      /* 未确认                   */
}

/************************ 各类别告警检测 ************************/
uint16 ADC6_NUM = 0;
/// @brief 读取 OVP 输入电源电压
/// @retval 0.01V；换算：Vraw = raw × VREF × 1150/150 / 32768
static uint16_t alarm_read_ovp_cv(void)
{
    int16_t raw;

    ADC6_NUM = ((OVP_ADC_DR & 0x7FFF));
    raw = (int16_t)(OVP_ADC_DR & 0x7FFF);

    if (s_ovp_inited == 0)
    {
        s_ovp_filtered = raw;          /* 首次直接装载，防止上电从0爬升误报低压 */
        s_ovp_inited   = 1;
    }
    else
    {
        s_ovp_filtered = MDU_LPF0(raw, s_ovp_filtered, OVP_LPF_K);
    }

    /* raw(0~32767) × 满量程(0.01V) / 32768
     * 1150/150、VREF=4.5V 时满量程 = 3450（34.50V） */
    s_ovp_volt_cv = (uint16_t)(((uint32_t)(uint16_t)s_ovp_filtered
                                * (uint32_t)OVP_FULL_SCALE_CV) >> 15);
    return s_ovp_volt_cv;
}

/* ===================== 第一步：准备 4 个"取当前值"的小函数 ===================== */
/* 原来这些计算混在 5 个检测函数里，现在单独拿出来，表和引擎都能用。 */

/// @brief 读当前输入电源电压（单位 0.01V，比如 2450 表示 24.50V）
static int16_t alarm_val_volt(void)
{
    return (int16_t)alarm_read_ovp_cv();
}

/// @brief 读当前母线电流（单位 0.01A）
static int16_t alarm_val_curr(void)
{
    return (int16_t)(((int32)mcFocCtrl.mcADCCurrentbus * 100) / I_Value(1.0));
}

/// @brief 读当前驱动模块温度（单位 0.1℃，比如 785 表示 78.5℃）
/// @return 1 = 读数有效，0 = 读数无效（NTC 坏了/没接）
static uint8_t alarm_val_temp(int16_t *out)
{
    int16_t t = mcFocCtrl.NTCTempNum;

    /* 这三个范围外说明 NTC 读数不可信，直接按"无效"处理，
       和原来一样：这一拍什么都不做，保持上次的状态 */
    if ((t == NTC_TEMP_ERR) || (t < -400) || (t > 1500))
    {
        return 0;
    }
    *out = t;
    return 1;
}

/// @brief 读当前转速（单位 rpm）
static int16_t alarm_val_speed(void)
{
    return (int16_t)(mcFocCtrl.SpeedFlt / S_Value(1));
}

/* ===================== 第二步：通用的一步判断 ===================== */
/* 原来每条告警都是同样 8~12 行："使能？→ 取阈值 → 比较 → 计时 → 首次触发上报"。
   现在把这套动作收成一个函数，每条告警只写一行调用。 */

/// @param item     盯哪个告警项（ALARM_xxx）
/// @param evt      第一次触发上报的事件码；0 = 不上报
/// @param cfg      这一条的"使能 + 持续时间"（从配置里取）
/// @param thr      阈值，已经换算成真实值（2650 = 26.50V）
/// @param val      当前值，单位和 thr 一致
/// @param is_high  1 = 高了才报；0 = 低了才报
/// @param strict   1 = 必须严格大于/小于；0 = 等于也算
/// @param is_stop  1 = 停机项；0 = 只报警
/// @param hyst     回差值，防止在触发警报的数值附近反复震荡
static void alarm_step(uint8_t item, uint8_t evt, WorningInfo_t cfg, uint16_t thr,
                       int16_t val, uint8_t is_high, uint8_t strict, uint8_t is_stop,
                       uint16_t hyst)
{
    uint8_t cond;
    uint8_t was;
    uint16_t rel;
    AlarmItemState_t xdata *it = &g_alarm_monitor.items[item];

    /* ---------- 1) 使能检查：配置里 enable != 1 就整条不生效 ---------- */
    if (alarm_is_enabled(cfg) == 0)
    {
        /* 没使能要把状态清干净，否则上次残留的 active 会一直报 */
        if (is_stop) { it->stop_cnt = 0;  it->stop_active = 0; }   /* 停机项清零 */
        else         { it->alarm_cnt = 0; it->alarm_active = 0; }  /* 报警项清零 */
        return;
    }

    /* 这一拍之前的状态：回差只对"已激活"生效 */
    was = (is_stop != 0) ? it->stop_active : it->alarm_active;

    /* 回差：高侧回落 hyst、低侧回升 hyst 才允许清除 */
    rel = (thr > hyst) ? (uint16_t)(thr - hyst) : 0;

    /* 2) 这拍有没有超限 */
    if (is_high)
    {
        if (was)         { cond = (val >= (int16_t)rel) ? 1 : 0; }   /* 已激活：用回差门限 */
        else if (strict) { cond = (val >  (int16_t)thr) ? 1 : 0; }
        else             { cond = (val >= (int16_t)thr) ? 1 : 0; }
    }
    else
    {
        if (was)         { cond = (val <= (int16_t)(thr + hyst)) ? 1 : 0; }     /* 已确认：回升到 thr+hyst 才解除 */
        else if (strict) { cond = (val <  (int16_t)thr) ? 1 : 0; }
        else             { cond = (val <= (int16_t)thr) ? 1 : 0; }
    }

    /* 3) 超限要持续够久才算真报警 */
    if (is_stop)
    {
        /* 停机项：写 stop_cnt / stop_active */
        alarm_update_timer(&it->stop_cnt, &it->stop_active, cond, alarm_get_timeout_ms(cfg));
    }
    else
    {
        /* 报警项：写 alarm_cnt / alarm_active */
        alarm_update_timer(&it->alarm_cnt, &it->alarm_active, cond, alarm_get_timeout_ms(cfg));
        /* 只在"从没确认 → 刚确认"的那一拍上报一次事件 */
        if ((was == 0) && (it->alarm_active != 0) && (evt != 0))
        {
            g_alarm_evt_value = (uint16_t)val;
            g_alarm_evt_limit = thr;
            g_alarm_evt       = evt;
        }
         /* 停机项不发事件：它的动作是"停机"，由 MotorCtrl_Update 直接看 stop_active */
    }
}

/* ===================== 第三步：4 个检测函数（每条告警一行） ===================== */

/// @brief 电压告警检测
static void alarm_check_voltage(void)
{
#if (BAT_ALARM_EN)
    int16_t v = alarm_val_volt();       /* 当前输入电压，0.01V */

    /* 电压高报警：>= 高压报警值 */
    alarm_step(ALARM_VOLT_HIGH, ALARM_EVT_VOLT_HIGH, g_motor_cfg->volt_alarm,
               (uint16_t)TRAN2VALUE(g_motor_cfg->volt_high_alarm), v, 1, 0, 0, VP_HYST_CV);
    /* 电压高停机：>= 高压停机值 */
    alarm_step(ALARM_VOLT_HIGH, 0, g_motor_cfg->volt_stop,
               (uint16_t)TRAN2VALUE(g_motor_cfg->volt_high_stop), v, 1, 0, 1, VP_HYST_CV);
    /* 电压低报警：<= 低压报警值 */
    alarm_step(ALARM_VOLT_LOW, ALARM_EVT_VOLT_LOW, g_motor_cfg->volt_alarm,
               (uint16_t)TRAN2VALUE(g_motor_cfg->volt_low_alarm), v, 0, 0, 0, VP_HYST_CV);
#endif
}

/// @brief 电流告警检测
static void alarm_check_current(void)
{
    int16_t a = alarm_val_curr();       /* 当前母线电流，0.01A */

    /* 电流高报警：> 过流报警值 */
    alarm_step(ALARM_CURR_HIGH, 0, g_motor_cfg->curr_alarm,
               (uint16_t)TRAN2VALUE(g_motor_cfg->curr_high_alarm), a, 1, 1, 0, 0);
    /* 电流高停机：> 过流停机值 */
    alarm_step(ALARM_CURR_HIGH, 0, g_motor_cfg->curr_stop,
               (uint16_t)TRAN2VALUE(g_motor_cfg->curr_high_stop), a, 1, 1, 1, 0);
    /* 电流低报警：< 低电流报警值 */
    alarm_step(ALARM_CURR_LOW, 0, g_motor_cfg->curr_alarm,
               (uint16_t)TRAN2VALUE(g_motor_cfg->curr_low_alarm), a, 0, 1, 0, 0);
}

/// @brief 驱动模块温度告警检测（温度保护的唯一实现，峰岹那套已停用）
/// @note  停机项带动态回差：回差 = 停机值 - 报警值
///        → “≥停机值 停、≤报警值 恢复”，恢复后不限次数，温度不降就一直停着。
static void alarm_check_drv_temp(void)
{
#if (BAT_ALARM_EN)
    int16_t  t;
    int16_t  thr_stop;
    int16_t  thr_alarm;
    uint16_t hyst;

    /* NTC 读数无效：这一拍什么都不做，保持上次状态 */
    if (alarm_val_temp(&t) == 0)
    {
        return;
    }

    thr_alarm = (int16_t)TRAN2VALUE(g_motor_cfg->drv_temp_high_alarm);
    thr_stop  = (int16_t)TRAN2VALUE(g_motor_cfg->drv_temp_high_stop);

    /* 配置防呆：停机值必须 > 报警值，且在 50~140℃ 内，否则回退 85.0 / 80.0℃
     * （配置写反了会出现“一跳就永远恢复不了”或“根本没回差”） */
    if ((thr_stop <= thr_alarm) || (thr_stop < 500) || (thr_stop > 1400))
    {
        thr_alarm = 800;                    /* 80.0℃ */
        thr_stop  = 850;                    /* 85.0℃ */
    }

    /* 温度高报警：>= 高温报警值（只上报，不动作） */
    alarm_step(ALARM_DRV_TEMP_HIGH, ALARM_EVT_TEMP_HIGH, g_motor_cfg->drv_temp_alarm,
               (uint16_t)thr_alarm, t, 1, 0, 0, 0);

    /* 温度高停机：>= 高温停机值；回差 = 停机 - 报警 → 回落到报警值以下才解除 */
    hyst = (uint16_t)(thr_stop - thr_alarm);
    alarm_step(ALARM_DRV_TEMP_HIGH, 0, g_motor_cfg->drv_temp_stop,
               (uint16_t)thr_stop, t, 1, 0, 1, hyst);
#endif
}

/// @brief 转速告警检测
static void alarm_check_speed(void)
{
    int16_t s = alarm_val_speed();      /* 当前转速，rpm */

    /* 超速报警：> 超速报警值（rpm，不换算） */
    alarm_step(ALARM_OVERSPEED, 0, g_motor_cfg->speed_alarm,
               g_motor_cfg->overspeed_alarm, s, 1, 1, 0, 0);
    /* 超速停机：> 超速停机值 */
    alarm_step(ALARM_OVERSPEED, 0, g_motor_cfg->speed_stop,
               g_motor_cfg->overspeed_stop, s, 1, 1, 1, 0);
    /* 失速报警：< 失速值 */
    alarm_step(ALARM_STALL, 0, g_motor_cfg->speed_alarm,
               g_motor_cfg->stall_alarm, s, 0, 1, 0, 0);
}

/* ===================== 第二步：一个通用函数，按表格逐条判断 ===================== */

/************************ 故障码映射与更新 ************************/

/// @brief 停机故障码映射
/// @param id 告警项ID
/// @retval 故障码, 无映射返回FAULT_NONE
static uint8_t alarm_map_stop_fault(AlarmId_e id)
{
    switch (id)
    {
    case ALARM_DRV_WATER:
    case ALARM_MOT_WATER:
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_WATER_STOP);
    case ALARM_VOLT_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_OVERVOLT_STOP);
    case ALARM_CURR_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_OVERCURR_STOP);
    case ALARM_DRV_TEMP_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_DRVTEMP_STOP);
    case ALARM_MOT_TEMP_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_MOTTEMP_STOP);
    case ALARM_OVERSPEED:
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_OVERSPEED_STOP);
    default:
        return FAULT_NONE;
    }
}

/// @brief 报警故障码映射
/// @param id 告警项ID
/// @retval 故障码, 无映射返回FAULT_NONE
static uint8_t alarm_map_alarm_fault(AlarmId_e id)
{
    switch (id)
    {
    case ALARM_DRV_WATER:
    case ALARM_MOT_WATER:
        return FAULT_BUILD(FAULT_LEVEL_2, FAULT2_WATER_ALARM);
    case ALARM_VOLT_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_2, FAULT2_OVERVOLT_ALARM);
    case ALARM_VOLT_LOW:
        return FAULT_BUILD(FAULT_LEVEL_1, FAULT1_UNDERVOLT_ALARM);
    case ALARM_CURR_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_2, FAULT2_OVERCURR_ALARM);
    case ALARM_DRV_TEMP_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_2, FAULT2_DRVTEMP_ALARM);
    case ALARM_MOT_TEMP_HIGH:
        return FAULT_BUILD(FAULT_LEVEL_2, FAULT2_MOTTEMP_ALARM);
    case ALARM_OVERSPEED:
        return FAULT_BUILD(FAULT_LEVEL_2, FAULT2_OVERSPEED_ALARM);
    case ALARM_STALL:
        return FAULT_BUILD(FAULT_LEVEL_1, FAULT1_STALL_ALARM);
    default:
        return FAULT_NONE;
    }
}

/// @brief 构建活跃故障码队列(停机在前, 报警在后)
static void alarm_build_queue(void)
{
    uint8_t i, fault;
    g_alarm_monitor.fault_count = 0;

    // 先收集停机故障(高优先级)
    for (i = 0; i < ALARM_COUNT; i++)
    {
        if (g_alarm_monitor.items[i].stop_active)
        {
            fault = alarm_map_stop_fault((AlarmId_e)i);
            if (fault != FAULT_NONE && g_alarm_monitor.fault_count < ALARM_QUEUE_SIZE)
            {
                g_alarm_monitor.fault_queue[g_alarm_monitor.fault_count++] = fault;
            }
        }
    }

    // 再收集报警故障
    for (i = 0; i < ALARM_COUNT; i++)
    {
        if (g_alarm_monitor.items[i].alarm_active)
        {
            fault = alarm_map_alarm_fault((AlarmId_e)i);
            if (fault != FAULT_NONE && g_alarm_monitor.fault_count < ALARM_QUEUE_SIZE)
            {
                g_alarm_monitor.fault_queue[g_alarm_monitor.fault_count++] = fault;
            }
        }
    }
}

/// @brief 峰岹故障源 → 协议故障码
/// @note  电流/缺相/堵转/偏置/TSD 这些只写 mcFaultSource，不经过告警队列，
///        在这里统一翻译成协议码，才能进状态帧 Byte7。
/// @param src mcFaultSource
/// @retval 协议故障码；FAULT_NONE = 该故障源不上报
static uint8_t alarm_map_mcufault(FaultStateType src)
{
    switch (src)
    {
    case FaultHardOVCurrent:        /* 1 硬件过流（CMP3） */
    case FaultSoftOVCurrent:        /* 2 软件过流（相峰值 20ms） */
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_OVERCURR_STOP);   /* 0x83 */

    case FaultPhaseLost:            /* 5 缺相 */
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_PHASELOSS_STOP);  /* 0x88 */

    case FaultStall:                /* 6 堵转 */
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_STALL_STOP);      /* 0x89 */

    case FaultOffset:               /* 9 偏置电压 */
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_OFFSET_STOP);     /* 0x8A */

    case FaultTSD:                  /* 8 芯片结温（当前在用） */
    case FaultNtcOTErr:             /* 7 NTC 过温（当前停用） */
        return FAULT_BUILD(FAULT_LEVEL_3, FAULT3_DRVTEMP_STOP);    /* 0x84 */

    case FaultBrake:                /* 10 抱闸超时：协议暂无码，暂不报 */
    default:
        return FAULT_NONE;
    }
}

/// @brief 根据告警队列更新故障码
static void alarm_update_fault(void)
{
    uint8_t mcuf = alarm_map_mcufault(mcFaultSource);

    /* 0) 峰岹故障优先：只要它还在，协议码就固定报它，
     *    不允许被告警队列覆盖，也不允许被清成 0xFF。 */
    if (mcuf != FAULT_NONE)
    {
        g_run_state.fault_code       = mcuf;
        g_alarm_monitor.rotate_index = 0;
        return;
    }

    // 构建活跃故障码队列
    alarm_build_queue();

    // 无活跃故障
    if (g_alarm_monitor.fault_count == 0)
    {
        // 清除故障码(通信超时故障不由告警模块管理, 不清除)
        if (g_run_state.fault_code != FAULT_NONE &&
            !(FAULT_GET_LEVEL(g_run_state.fault_code) == FAULT_LEVEL_3 &&
              FAULT_GET_CODE(g_run_state.fault_code) == FAULT3_COMM_STOP))
        {
            ext_clear_fault();
        }
        g_alarm_monitor.rotate_index = 0;
        return;
    }

    // 修正轮转索引越界
    if (g_alarm_monitor.rotate_index >= g_alarm_monitor.fault_count)
    {
        g_alarm_monitor.rotate_index = 0;
    }

    // 设置当前轮转位置的故障码到运行状态
    g_run_state.fault_code = g_alarm_monitor.fault_queue[g_alarm_monitor.rotate_index];
}

/************************ 公开接口 ************************/

/// @brief 初始化告警模块
void AlarmMonitor_Init(void)
{
    memset(&g_alarm_monitor, 0, sizeof(AlarmMonitor_t));

    s_ovp_filtered = 0;
    s_ovp_volt_cv  = 0;
    s_ovp_inited   = 0;

    g_alarm_evt       = ALARM_EVT_NONE;
    g_alarm_evt_value = 0;
    g_alarm_evt_limit = 0;
}

/// @brief 告警检测处理(1ms周期调用)
/* 每 1ms 调一次：读一次当前值，然后让 11 条规则各自判断一下 */
void AlarmMonitor_Process(void)
{
    if (g_motor_cfg == NULL)
    {
        return;
    }

    alarm_check_voltage();
    alarm_check_current();
    alarm_check_drv_temp();
    alarm_check_speed();

    /* 最后统一把状态转成故障码、排进故障队列（这部分没动） */
    alarm_update_fault();
}

// void AlarmMonitor_Process(void)
// {
//     if (g_motor_cfg == NULL)
//     {
//         return;
//     }

//     alarm_check_voltage();
//     alarm_check_current();
//     alarm_check_drv_temp();
//     alarm_check_speed();
//     alarm_check_water();

//     alarm_update_fault();
// }

// /// @brief 设置浸水检测状态
// void AlarmMonitor_SetWaterState(uint8_t drv_water, uint8_t mot_water)
// {
//     g_alarm_monitor.water_drv_state = drv_water ? 1 : 0;
//     g_alarm_monitor.water_mot_state = mot_water ? 1 : 0;
// }

/// @brief 读取当前故障码并切换到下一个(轮流上报)
uint8_t AlarmMonitor_GetActiveFault(void)
{
    uint8_t fault = g_run_state.fault_code;
    AlarmMonitor_RotateNext();
    return fault;
}

/// @brief 获取告警队列中活跃故障码数量
uint8_t AlarmMonitor_GetFaultCount(void)
{
    return g_alarm_monitor.fault_count;
}

/// @brief 获取告警队列中指定索引的故障码
uint8_t AlarmMonitor_GetFaultAt(uint8_t index)
{
    if (index < g_alarm_monitor.fault_count)
    {
        return g_alarm_monitor.fault_queue[index];
    }
    return FAULT_NONE;
}

/// @brief 切换到下一个故障码(每次读取时调用)
void AlarmMonitor_RotateNext(void)
{
    if (g_alarm_monitor.fault_count == 0)
    {
        return;
    }
    g_alarm_monitor.rotate_index++;
    if (g_alarm_monitor.rotate_index >= g_alarm_monitor.fault_count)
    {
        g_alarm_monitor.rotate_index = 0;
    }
    g_run_state.fault_code = g_alarm_monitor.fault_queue[g_alarm_monitor.rotate_index];
}

/// @brief 清除指定告警项
void AlarmMonitor_ClearAlarm(AlarmId_e id)
{
    if (id < ALARM_COUNT)
    {
        g_alarm_monitor.items[id].alarm_cnt = 0;
        g_alarm_monitor.items[id].stop_cnt = 0;
        g_alarm_monitor.items[id].alarm_active = 0;
        g_alarm_monitor.items[id].stop_active = 0;
    }
}

/// @brief 清除所有告警
void AlarmMonitor_ClearAll(void)
{
    uint8_t i;
    for (i = 0; i < ALARM_COUNT; i++)
    {
        g_alarm_monitor.items[i].alarm_cnt = 0;
        g_alarm_monitor.items[i].stop_cnt = 0;
        g_alarm_monitor.items[i].alarm_active = 0;
        g_alarm_monitor.items[i].stop_active = 0;
    }
}

/// @brief 获取 OVP 输入电源电压(0.01V)，未采样时返回0
uint16_t AlarmMonitor_GetInputVoltageCv(void)
{
    return s_ovp_volt_cv;
}

/// @brief 获取 NTC 驱动模块温度(0.1℃)，NTC_TEMP_ERR=9999 表示无效
int16_t AlarmMonitor_GetNtcTempX10(void)
{
    return mcFocCtrl.NTCTempNum;
}
