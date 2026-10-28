#pragma once
#include "FreeRTOS.h"
#include "semphr.h"
#include "queue.h"

#include "ecode.h"
#include "lcdxx_driver.h"   //显示
#include "spi.h"
#include "ds1302.h"

extern ecode_dev ecode_one;
extern lcdxx_dev st7735_one;    //tft屏幕对象
extern ds1302_t ds1302_one;  //定义ds1302对象

void frtos_app_init();//初始化设备

void s_printf(const char * format,...);

//ui界面刷新显示
void U_display(lcdxx_dev *dev);




//vProcess_task的任务通知项
#define ec11_event_notify (1ul<<1)  //旋转编码器事件通知


//vData_task的通知项
#define param_save_notify (1ul<<0)  //[代表从节点接收成功]-本地参数存储通知

#define node2_data_notify (1ul<<2)  //从节点2数据接收通知