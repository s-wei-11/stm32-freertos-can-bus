#include "app_display.h"
#include "FreeRTOS.h"
#include "can.h"
#include "can_middle.h"
#include "log.h"
#include "node_param.h"
#include "queue.h"
#include "timers.h"
#include "cmsis_os2.h"
#include "ff.h"
#include "integer.h"
#include "lcdxx_driver.h"
#include "portmacro.h"
#include "projdefs.h"
#include "spi.h"
#include "stm32f407xx.h"
#include "stm32f4xx_hal.h"
#include "stm32f4xx_hal_gpio.h"
#include <stdint.h>
#include "string.h"
#include "function.h"
#include "FreeRTOSConfig.h"
#include <stdio.h>
#include <string.h>
#include "ecode.h"
#include "key.h"
#include "ds1302.h"
#include "menu.h"
#include "can_app.h"
#include "tim.h"

//任务中优先级最高
void vCont_task(void *argument)
{
  /* USER CODE BEGIN vCont_task */
  frtos_app_init();
  TickType_t now_tick = xTaskGetTickCount();  //获取当前tick

  if(!Can_Init(&hcan1))
  {
    HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_8);
  }
  //HAL_TIM_Base_Start_IT(&htim14); //10ms
  /* Infinite loop */
  for(;;) 
  {


    extern key_t key[4];
    key_scan(key,4);
//    HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
    vTaskDelayUntil(&now_tick, pdMS_TO_TICKS(20)); //绝对延时阻塞
  }
  /* USER CODE END vCont_task */

}

void vUI_task(void *argument)
{
  /* USER CODE BEGIN UI_display_task */
  /* 屏幕已在 app_init() 初始化，这里只负责绘制 */
  /* Infinite loop */

  TickType_t now_tick = xTaskGetTickCount();  //获取当前tick
  for(;;)
  {
  
      Ds1302_Update_Time(&ds1302_one);  //更新ds1302对象数据
    //  uint8_t io[8]={0x11};
   //   Can_TxStdData(&hcan1, 0x121,io , 1);
      vTaskDelayUntil(&now_tick, pdMS_TO_TICKS(900)); //绝对延时阻塞
  }
  /* USER CODE END UI_display_task */
}



//要注意栈溢出
FATFS SD;       //
FIL file_one;   //定义文件句柄 字节过大不可放入task中 容易撑爆栈内存 有几百字节 

void vData_task(void *argument)
{
    /* USER CODE BEGIN data_acquire */

    FRESULT res;
    UINT    bw;
    uint8_t pending_sync = 0U;
    bool    file_open = false;
    static const char csv_header[] =
        "datetime,node,event,level,reason,op,old_val,value,detail\r\n";

    vTaskDelay(500);

    for (;;)
    {
        /* SD 卡没插/挂载失败时每秒重试一次；LCD 的日志缓冲不受影响 */
        if (!file_open)
        {
            res = f_mount(&SD, "0:", 1);
            if (res == FR_OK)
            {
                res = f_open(&file_one, "0:/LOG.CSV", FA_OPEN_APPEND | FA_WRITE);
                if (res == FR_OK)
                {
                    file_open = true;
                    if (f_size(&file_one) == 0U)
                    {
                        res = f_write(&file_one, csv_header,
                                      (UINT)(sizeof(csv_header) - 1U), &bw);
                        if (res != FR_OK)
                        {
                            (void)f_close(&file_one);
                            file_open = false;
                        }
                        else
                        {
                            (void)f_sync(&file_one);
                        }
                    }
                }
                else
                {
                    s_printf("LOG open err=%d\r\n", (int)res);
                }
            }
            else
            {
                s_printf("SD mount err=%d\r\n", (int)res);
            }

            if (!file_open)
            {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }

        {
            log_rec_t rec;
            if (log_sd_read(&rec, 500U))
            {
                static char csv_line[384];
                log_format_csv(&rec, csv_line, sizeof(csv_line));
                res = f_write(&file_one, csv_line, (UINT)strlen(csv_line), &bw);
                if (res != FR_OK || bw != (UINT)strlen(csv_line))
                {
                    s_printf("LOG write err=%d bw=%u\r\n", (int)res, (unsigned)bw);
                    (void)f_close(&file_one);
                    file_open = false;
                    pending_sync = 0U;
                    continue;
                }
                pending_sync++;
                if (pending_sync >= 4U)
                {
                    if (f_sync(&file_one) != FR_OK)
                    {
                        s_printf("LOG sync err\r\n");
                    }
                    pending_sync = 0U;
                }
            }
            else if (pending_sync > 0U)
            {
                if (f_sync(&file_one) != FR_OK)
                {
                    s_printf("LOG sync err\r\n");
                }
                pending_sync = 0U;
            }
        }
    }
    /* USER CODE END data_acquire */
}

/*
  业务处理task       
*/

uint8_t volatile manual_process = 0;  //默认状态下 人工未确认

void vProcess_task(void *argument)
{
  /* USER CODE BEGIN vprocess_task */

  uint8_t ec11_event;
  extern osMessageQueueId_t Ec11_QueueHandle;
     UI_Init(&st7735_one);
     uint8_t edge_brush=0;
  /* Infinite loop */
  for(;;)
  {
        uint32_t notify_value=0;
        if(xTaskNotifyWait(0,UINT32_MAX,&notify_value,500)==pdTRUE) //判断是否接收成功
        {
            if ((notify_value & ec11_event_notify)) 
            {
               
               while(xQueueReceive(Ec11_QueueHandle, &ec11_event, 0)==pdTRUE)   //如果存在之间等他跑完-用if一次只能拿一次事件
               {
                // 等级判断必须在外层if；不然会吞事件
                  if (ec11_event == long_press && manual_process == 0 && (node1_state.alarm_level >= 2 || node2_state.temp_level >= 4) )   //且未确认   
                  {

                          manual_process = 1; // 标记为人工已确认
                          {
                              log_rec_t temporary_log = {0}; // 清零，避免未用字段带脏数据
                              temporary_log.year = ds1302_one.time_data.year; //年月日-时分秒
                              temporary_log.mon = ds1302_one.time_data.mon;
                              temporary_log.day = ds1302_one.time_data.day;
                              temporary_log.hour = ds1302_one.time_data.hour;
                              temporary_log.min = ds1302_one.time_data.min;
                              temporary_log.sec = ds1302_one.time_data.sec;
                              temporary_log.node = 0;      // 0=主机
                              temporary_log.ev = LOG_EV_ACK;  //人工已确认
                              log_buff_save(&log_buff_one, &temporary_log);   //存入缓冲区
                          }
                          HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); // 立即闭嘴，不用等下一次定时器回调
                    
                  }
                  else {
                     UI_HandleEc11Event(&st7735_one, ec11_event);  
                  }
                  
               }
            }

        }
        else
        {
            // 分支 B：超时无操作，周期刷新动态数据（时钟 + 设备温度）
            UI_Periodic_Update(&st7735_one);
            edge_brush +=1;
            if(edge_brush >20)
            {
              edge_brush=0;
              border_refresh(&st7735_one);
            }
        }

  }
  /* USER CODE END vprocess_task */
}

extern osMessageQueueId_t Can_queueHandle;  //can消息队列

static uint8_t s_last_n1_level  = 0;  //上次n1等级
static uint8_t s_last_n1_factor = 0;  //上次n1原因
static uint8_t s_last_n2_level  = 0;  //n2故障等级
void vCan_task(void *argument)
{
  /* USER CODE BEGIN vCan_task */
  /* Infinite loop */
  for(;;)
  {

        Can_data temporary_data;  
        if(xQueueReceive(Can_queueHandle,&temporary_data , portMAX_DELAY)==pdTRUE)
        {
            uint8_t buf_data[8];
            memcpy(buf_data, temporary_data.Data, (uint8_t)temporary_data.C_id_t.DLC); //搬运对应字节数

            switch (temporary_data.C_id_t.StdId)  // 收到从节点二数据-状态
            {
                case 0x202:   //从节点数据接收状态 - 回应帧 （数据位只有一个）
         
                //g_param为ram中变量 中间会变；当下发成功后 接收到回应帧 将本次修改写入eeprom 防止丢失数据 
                    if(temporary_data.Data[0]==1)   //接收成功  
                    {
                      if(param_save(&g_param))  UI_Commit_Send_State(SEND_ST_OK) ;  // 存储成功后 - 回应接收成功
                    }
                    else if(temporary_data.Data[0]==0xe1)  //有雨 无法开窗 下发失败
                    {
                      //打入失败标志-且 还需 将设定的参数 修改一下
                      g_param.node2_cont_p[2]=0;  //将百叶窗显示值 修改为0 【 有雨无法开窗 】
                      UI_Commit_Send_State( SEND_ST_ERR_RAIN) ; 
                    }
                    else if(temporary_data.Data[0]==0xe2)  // 从节点2参数存储失败
                    {
                      UI_Commit_Send_State( SEND_ST_ERR_EEPROM) ; 
                    }
                    break;

                case 0x203:   //从节点一状态回应
                    if(temporary_data.Data[0]==0x01)
                    {
                        if(param_save(&g_param))  UI_Commit_Send_State(SEND_ST_OK) ;  // 存储成功后 - 回应接收成功
                    }
                    else if (temporary_data.Data[0] == 0xe2) 
                    {
                        UI_Commit_Send_State( SEND_ST_ERR_EEPROM) ;   //存储失败
                    }

                break;

                
                case 0x210: // 节点一周期状态汇报
                node1_state.mode         = (uint8_t)((temporary_data.Data[0] >> 7) & 0x01U);
                node1_state.active_check = (uint8_t)((temporary_data.Data[0] >> 2) & 0x01U);
                node1_state.alarm_level  = (uint8_t)( temporary_data.Data[0]       & 0x03U);

                node1_state.led_pwm      = (uint16_t)(((uint16_t)temporary_data.Data[1] << 8) | temporary_data.Data[2]);
                node1_state.current_lux  = (uint16_t)(((uint16_t)temporary_data.Data[3] << 8) | temporary_data.Data[4]);
                node1_state.current_tem  = (int8_t)temporary_data.Data[5];
                node1_state.current_hem  = (int8_t)temporary_data.Data[6];
                node1_state.alarm_factor = temporary_data.Data[7]; // 对称解析第8字节的故障原因

                // 1. 顶部横幅：只在有异常时持续触发（0 不调用，让横幅自己 4 秒后消失）
                if (node1_state.alarm_level != 0U) {
                    UI_Notify_CAN_Fault((uint8_t)(node1_state.alarm_level + 2U));
                }

                // 2. 日志记录：放在 if 外面，确保从异常恢复到 0 时也能触发并更新状态
                if ((node1_state.alarm_level != s_last_n1_level) ||
                    (node1_state.alarm_factor != s_last_n1_factor))
                {
                    log_rec_t temporary_log = {0}; // 清零，避免未用字段残留脏数据
                    temporary_log.year   = ds1302_one.time_data.year;
                    temporary_log.mon    = ds1302_one.time_data.mon;
                    temporary_log.day    = ds1302_one.time_data.day;
                    temporary_log.hour   = ds1302_one.time_data.hour;
                    temporary_log.min    = ds1302_one.time_data.min;
                    temporary_log.sec    = ds1302_one.time_data.sec;

                    temporary_log.node   = 1;
                    temporary_log.reason = node1_state.alarm_factor;

                    if (node1_state.alarm_level == 0U) {
                        temporary_log.ev    = LOG_EV_RECOVER; // 异常 -> 正常
                        temporary_log.level = 0;
                    } else {
                        temporary_log.ev    = LOG_EV_ALARM;   // 正常 -> 异常，或等级/原因变化
                        temporary_log.level = (node1_state.alarm_level >= 2U) ? 4U : 3U; // 2->4紧急，1->3异常
                    }

                    log_buff_save(&log_buff_one, &temporary_log); // 存入缓冲区（后续可统一换成 log_add_event）

                    // 更新上一次状态，防止同一故障反复记录
                    s_last_n1_level  = node1_state.alarm_level;
                    s_last_n1_factor = node1_state.alarm_factor;
                }

                break;

                case 0x220:   // 从节点二-周期性状态汇报
                memcpy(&node2_state, temporary_data.Data, 8);

                // 1. 顶部横幅：只在 3/4 级时持续触发
                if (node2_state.temp_level >= temp_high_lev3) {
                    UI_Notify_CAN_Fault(node2_state.temp_level);
                }

                // 2. 日志记录：放在 if 外面，确保恢复(0/1/2)时也能触发
                uint8_t cur_n2_alarm = (node2_state.temp_level >= temp_high_lev3) ? node2_state.temp_level : 0U;
                if (s_last_n2_level != cur_n2_alarm)
                {
                    log_rec_t temporary_log = {0}; // 清零，防止未赋值字段带脏数据
                    temporary_log.year   = ds1302_one.time_data.year;
                    temporary_log.mon    = ds1302_one.time_data.mon;
                    temporary_log.day    = ds1302_one.time_data.day;
                    temporary_log.hour   = ds1302_one.time_data.hour;
                    temporary_log.min    = ds1302_one.time_data.min;
                    temporary_log.sec    = ds1302_one.time_data.sec;

                    temporary_log.node   = 2;
                    temporary_log.ev     = (cur_n2_alarm == 0U) ? LOG_EV_RECOVER : LOG_EV_ALARM;
                    temporary_log.reason = node2_state.temp_level;
                    temporary_log.level  = cur_n2_alarm; // 直接用过滤后的 0 / 3 / 4，不再误用 node1_state

                    log_buff_save(&log_buff_one, &temporary_log);

                    s_last_n2_level = cur_n2_alarm; // ★ 必须更新上一次状态，彻底去重
                }
                break;
            }
        }
  }
  /* USER CODE END vCan_task */
}


// 软件定时器调度任务
extern osTimerId_t AlarmTimerHandle; //软件定时器句柄

void vMonitorTask(void *argument)
{
  /* USER CODE BEGIN vMonitorTask */
  uint8_t last_alarm_state = 0; // 记录上一次报警总状态，做边沿触发
  
  /* Infinite loop */
  for(;;)
  {
    uint8_t current_condition_1 = (node1_state.alarm_level == 0) ? 0 : (node1_state.alarm_level + 2); // 3:一级, 4:二级
    uint8_t current_condition_2 = node2_state.temp_level;                                            // 3:一级, 4:二级
    

    // 【新增核心逻辑】只要两个节点都不在二级异常(<4)了，立刻自动复位人工确认标志！
    // 这样下次再进入 >=4 的状态时，manual_process 又是 0，蜂鸣器会再次响起
    if (current_condition_1 < 4 && current_condition_2 < 4)
    {
        manual_process = 0; 
    }
    // 判断当前是否需要开启定时器
    uint8_t current_alarm_state = (current_condition_1 >= 3 || current_condition_2 >= 3) ? 1 : 0;

    // 【关键修复】只有从“不报警->报警”或“报警->不报警”的瞬间才操作定时器！
    if(current_alarm_state != last_alarm_state)
    {
        if(current_alarm_state == 1)
        {
            osTimerStart(AlarmTimerHandle, pdMS_TO_TICKS(1)); // 启动周期定时器(1ms闪一次)
        }
        else 
        {
            osTimerStop(AlarmTimerHandle); // 停止定时器
            // 全部恢复低电平关闭状态
            HAL_GPIO_WritePin(GPIOE, GPIO_PIN_8, GPIO_PIN_RESET);
            HAL_GPIO_WritePin(GPIOE, GPIO_PIN_10, GPIO_PIN_RESET);
            HAL_GPIO_WritePin(GPIOE, GPIO_PIN_12, GPIO_PIN_RESET);
            HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);
        }
        last_alarm_state = current_alarm_state; // 更新状态
    }
    
    osDelay(20); // 20ms 检查一次足够灵敏，且完全不占 CPU
  }
  /* USER CODE END vMonitorTask */
}


// frtos软件定时器 回调函数
void AlarmTimer_Callback(void *argument)
{
    /* USER CODE BEGIN AlarmTimer_Callback */
    // 同样在回调里对齐等级：0~2为正常，3为一级异常，4为二级最高异常
    static uint32_t ms_conut_1 = 0; //初始为0
    static uint32_t ms_conut_2 = 0; //初始为0
    ms_conut_1++; //记录
    ms_conut_2++; //记录

    uint8_t current_condition_1 = (node1_state.alarm_level == 0) ? 0 : (node1_state.alarm_level + 2);
    uint8_t current_condition_2 = node2_state.temp_level;

    if(ms_conut_1 >= 200)
    {
        ms_conut_1 = 0;
        // 1. 独立处理 节点1 指示灯 (PE8)
        if(current_condition_1 >= 3) {
            HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_8);
        } else {
            HAL_GPIO_WritePin(GPIOE, GPIO_PIN_8, GPIO_PIN_RESET); // 节点1恢复正常时立刻灭灯
        }

        // 2. 独立处理 节点2 指示灯 (PE12)
        if(current_condition_2 >= 3) {
            HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_12);
        } else {
            HAL_GPIO_WritePin(GPIOE, GPIO_PIN_12, GPIO_PIN_RESET); // 节点2恢复正常时立刻灭灯
        }

    }


    // 3. 统一处理 蜂鸣器 (PC13)：只要任意一个节点达到二级异常(>=4)就响，只翻转一次！ 且人工尚未确认的情况下
    if((current_condition_1 >= 4 || current_condition_2 >= 4 ) && (manual_process == 0) && ms_conut_2>=2) {
        ms_conut_2 = 0;
        HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
    } else {
        HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET);
    }

    // 4. 统一处理 最高级联合报警灯 (PE10)：两个节点同时达到二级异常(>=4)才闪
    if(current_condition_1 >= 4 && current_condition_2 >= 4) {
        HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_10);
        HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);  //长响
    } else {
        HAL_GPIO_WritePin(GPIOE, GPIO_PIN_10, GPIO_PIN_RESET);
    }
  /* USER CODE END AlarmTimer_Callback */
}
