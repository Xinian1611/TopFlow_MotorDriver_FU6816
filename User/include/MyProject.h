/**
 * @copyright (C) COPYRIGHT 2022 Fortiortech Shenzhen
 * @file      MyProject.h
 * @author    Fortiortech Appliction Team
 * @note      Last modify author is Kris.huang
 * @since     2017-12-27
 * @date      2022-07-14
 * @brief     This file contains all the common data types used for Motor Control.  
 *                      
 */


/* Define to prevent recursive inclusion --------------------------------------------------------*/
#ifndef __MYPROJECT_H_
#define __MYPROJECT_H_

/* Includes -------------------------------------------------------------------------------------*/
#include <FU68xx_6.h>

#include <definition.h>
#include <Customer.h>
#include <Parameter.h>
#include <Protect.h>
#include <Customer_Debug.h>

#include <AMP.h>
#include <GPIO.h>
#include <SPI.h>
#include <ADC.h>
#include <TSD.h>
#include <CMP.h>
#include <AMP.h>
#include <Driver.h>
#include <UART.h>
#include <CRC.h>
#include <GPIO.h>
#include <PIInit.h>
#include <TIMER.h>
#include <DMA.h>
#include <Lin.h>
#include <I2C.H>
#include <Can.h>
#include <FU68xx_6_Flash.h>
#include "WDT_INIT.h"

#include <AddFunction.h>
#include <RSDDetect.h>
#include <MotorControlFunction.h>
#include <MotorControl.h>
#include <PosCheck.h>
#include <SMDU.h>
#include <BEMFDetect.h>
#include <SquStart.h>
#include <CanMin.h>
#include <IapApp.h>     /* IAP：IAPData_Init / IAPRequestCheck / IAPTick1ms */

#include <I2C.H>          /* 软件 I2C：P0.6=SCL / P0.5=SDA（EEPROM 用）*/
#include <EEPROM.h>       /* BL24C256A EEPROM 驱动 */
#include <DevConfig.h>    /* 设备配置：g_motor_cfg / DevConfig_LoadParam */
#include <AlarmMonitor.h> /* 告警监控：AlarmMonitor_Init / AlarmMonitor_Process */
#endif