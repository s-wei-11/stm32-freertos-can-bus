#include "app_display.h"
#include "FreeRTOS.h"

#include "PID.h"
#include "bh1750.h"
#include "can.h"
#include "can_middle.h"

#include "portmacro.h"
#include "projdefs.h"
#include "queue.h"


#include "task.h"
#include "cmsis_os2.h"

#include "main.h"
#include "stdio.h"
#include "key.h"
#include "function.h"

#include <stdint.h>
#include <string.h>


const uint16_t led_manual_t[4] = {0,350,700,1000};

//高优先级
void vKey_Task(void *argument)
{
  /* USER CODE BEGIN vKey_Task */
  
sys_mutex_init(); //初始化互斥锁
    app_init();

  
    

    uint8_t single_click_count=0;

   
    /* Infinite loop */
    for(;;)
    {
        uint8_t key_event;
        if(xQueueReceive(key_queue,&key_event, portMAX_DELAY) == pdTRUE)
        {
            switch (key_event) 
            {
                case single_click:
                    if(node1_state.mode == node1_manual)
                    {
                        
                        single_click_count = (single_click_count+1)%4;
                        node1_state.led_pwm = led_manual_t[single_click_count];
                        TIM3->CCR2=node1_state.led_pwm;
                    }
                break;
                case long_press:
                        // 直接取反当前模式
                        if (node1_state.mode == node1_auto) {
                            node1_state.mode = node1_manual;
                            // 切换手动前，可能你需要做点啥（比如让PWM保持当前值）
                            // 假设你有变量保存当前PWM
                        } 
                        else {
                            node1_state.mode = node1_auto;
                        }
                        
                        // 不管切到哪个模式，都清除一下PID历史，避免积分饱和
                        PID_Reset( &lux_ctrl); 
                break;
            }
        }

    }
  /* USER CODE END vKey_Task */
}
  

//以下全部 低优先级-且平级

/* ---- 有人在检测：LD2410D 的 OUT 是电平（有人=高，无人=低） ----
 * 每 200ms 读一次就够，不再用外部中断：
 *   1) 电平本身就是答案，中断只会多一条可能和真实电平不一致的路径；
 *   2) LD2410 的数据刷新周期 165ms，200ms 轮询正好匹配；
 *   3) 以后换传感器只改 presence_is_here() 这一处。 */
#define PRESENCE_GPIO_Port      GPIOB
#define PRESENCE_Pin            GPIO_PIN_1

static uint8_t presence_is_here(void)
{
    //ld2410 的无人超时间通过上位机软件设置为 5m内 超时为30s （没人后30s 没人来 输出低电平）
    return (HAL_GPIO_ReadPin(PRESENCE_GPIO_Port, PRESENCE_Pin) == GPIO_PIN_SET) ? 1U : 0U;
}

static volatile uint8_t flag_t = 0; // 是否有人标志：1=有人，0=无人
static volatile TickType_t s_empty_tick = 0;   // 判定"无人"的那一刻

void vLight_Task(void *argument)
{
    /* USER CODE BEGIN vLight_Task */

    //ARR 0~1000
   /* USER CODE BEGIN vLight_Task */
    s_empty_tick = xTaskGetTickCount();  //开机即"无人"：从这里开始算，避免手动模式一开灯就报警

    for (;;)
    {
        uint8_t present;

        osDelay(pdMS_TO_TICKS(200));     //200ms 一个控制周期
        ctrl_led(&node1_state);

        /* 有人在？只在"有人<->无人"跳变时更新状态和计时起点 */
        present = presence_is_here();
        if (present != flag_t)
        {
            flag_t = present;
            node1_state.active_check = present;
            if (present == 0U)
            {
                s_empty_tick = xTaskGetTickCount();   // ★ 从这一刻开始算"无人多久了"
            }
        }
         /* 无人判定直接跟随 LD2410 的 OUT，保持时间由传感器内部的"无人延时 T"负责，
         * MCU 不再重复做 5 秒保持，避免两段延时叠加 */

        // 周期性控制逻辑 (每 200ms 唯一执行一次的地方)
        if (node1_state.mode == node1_auto) 
        {
            if (flag_t == 1)
            {
                // 自动模式 + 有人：正常计算 PID 闭环调光
                PID_Calculate(&lux_ctrl, node1_param_threshold.target_lux, node1_state.current_lux);
                node1_state.led_pwm = (uint16_t)lux_ctrl.output;
            }
            else    //自动模式关灯延时
            {
                uint8_t m = node1_param_threshold.auto_time_delay;  //分钟单位
                if (m == 0U) m = 1U;                                  /* 参数没下发时按 1 分钟 */
                if ((xTaskGetTickCount() - s_empty_tick) >= (TickType_t)((uint32_t)m * 60000U))     //没人多少分钟后才关灯  //原本为m
                {
                    node1_state.led_pwm = 0;                          /* 到点了才关 */
                    PID_Reset(&lux_ctrl);
                }
                /* 没到点：什么都不做，保持当前亮度 */
            }
        }
        /* 手动无人超时告警统一放在 vSensor_Task 里判断：
         * alarm_level 只能有一个写者，否则这里刚置 lev1，传感器任务下一秒就把它改回 normal */
        /* =========================================================
         * 第 4 步：统一输出到硬件并打印调试信息
         * ========================================================= */
        TIM3->CCR2 = node1_state.led_pwm; // 全场唯一修改硬件占空比的地方

        safe_printf("flag:%d pwm:%d current:%d\r\n", flag_t, node1_state.led_pwm, node1_state.current_lux);
        safe_printf("e=%d P=%d I=%d D=%d out=%d\r\n",
                    (int)(lux_ctrl.target_value - lux_ctrl.current_value),
                    (int)(lux_ctrl.kp * lux_ctrl.error),
                    (int)lux_ctrl.i_term,
                    (int)((lux_ctrl.last_value - lux_ctrl.current_value) * lux_ctrl.kd),
                    (int)lux_ctrl.output);
    }
    /* USER CODE END vLight_Task */
}


//温湿度 滞回阈值
#define TEM_HYS    (1)   // 温度滞回回差 1℃
#define HUM_HYS    (2)   // 湿度滞回回差 2%


#define ALARM_NONE       (0x00U)      // 0: 正常无异常
#define ALARM_TEM_HIGH   (1U << 0)    // bit0: 温度过高 (一级)
#define ALARM_TEM_LOW    (1U << 1)    // bit1: 温度过低 (一级)
#define ALARM_HUM_HIGH   (1U << 2)    // bit2: 湿度过高 (一级)
#define ALARM_HUM_LOW    (1U << 3)    // bit3: 湿度过低 (一级)
#define ALARM_TIMEOUT    (1U << 4)    // bit4: 手动开灯无人超时 (一级)
#define ALARM_TEM_CRIT   (1U << 5)    // bit5: 温度严重超标 (二级)
#define ALARM_HUM_CRIT   (1U << 6)    // bit6: 湿度严重超标 (二级)


void vSensor_Task(void *argument)
{
    /* USER CODE BEGIN vSensor_Task */
    /* Infinite loop */
    //异常临时数据值
   // uint8_t alarm_value_t = 0 ; //初始为正常 
    for(;;)
    {
        dht_getvalue(&dht11_one);
        if (dht11_one.is_valid)
        {

            // 每次循环清零临时变量，重新统计本周期的等级和原因
            uint8_t        alarm_value_t = ALARM_NONE;
            abnormal_state level_t       = normal;


            int8_t humidity    = dht11_one.humidity / 100;
            int8_t temperature = dht11_one.temperature / 100; // 保留整数

            // 更新温度/湿度到全局状态
            node1_state.current_hem = humidity;
            node1_state.current_tem = temperature;

            safe_printf("tem:%d      hem:%d\r\n", temperature, humidity);

       
            //根据当前 alarm_level，动态产生滞回回差 
            int8_t t_hys_lev2 = (node1_state.alarm_level == abnormal_lev2) ? TEM_HYS : 0;
            int8_t h_hys_lev2 = (node1_state.alarm_level == abnormal_lev2) ? HUM_HYS : 0;

            int8_t t_hys_lev1 = (node1_state.alarm_level >= abnormal_lev1) ? TEM_HYS : 0;
            int8_t h_hys_lev1 = (node1_state.alarm_level >= abnormal_lev1) ? HUM_HYS : 0;

            /* ==============================================================
             * 1. 独立判断【温度】（温度自身只可能命中其中一种状态）
             * ============================================================== */
            if (temperature > (node1_param_threshold.tem_max + 10 - t_hys_lev2))
            {
                alarm_value_t |= ALARM_TEM_CRIT;
                level_t        = abnormal_lev2;
            }
            else if (temperature > (node1_param_threshold.tem_max - t_hys_lev1))
            {
                alarm_value_t |= ALARM_TEM_HIGH;
                if (level_t == normal) level_t = abnormal_lev1;
            }
            else if (temperature < (node1_param_threshold.tem_min + t_hys_lev1))
            {
                alarm_value_t |= ALARM_TEM_LOW;
                if (level_t == normal) level_t = abnormal_lev1;
            }

            /* ==============================================================
             * 2. 独立判断【湿度】（用新的 if，不与温度互斥，可同时累加原因）
             * ============================================================== */
            if (humidity > (node1_param_threshold.hem_max + 10 - h_hys_lev2))
            {
                alarm_value_t |= ALARM_HUM_CRIT;
                level_t        = abnormal_lev2; // 二级优先级最高，直接覆盖等级
            }
            else if (humidity > (node1_param_threshold.hem_max - h_hys_lev1))
            {
                alarm_value_t |= ALARM_HUM_HIGH;
                if (level_t == normal) level_t = abnormal_lev1;
            }
            else if (humidity < (node1_param_threshold.hem_min + h_hys_lev1))
            {
                alarm_value_t |= ALARM_HUM_LOW;
                if (level_t == normal) level_t = abnormal_lev1;
            }

            /* ==============================================================
             * 3. 独立判断【手动开灯无人超时】
             * ============================================================== */
            if (flag_t == 0 && node1_state.mode == node1_manual && node1_state.led_pwm != 0 &&
                (xTaskGetTickCount() - s_empty_tick) >= (TickType_t)((uint32_t)node1_param_threshold.time_out_min * 60000U))
            {
                alarm_value_t |= ALARM_TIMEOUT;
                if (level_t == normal) level_t = abnormal_lev1;
            }

            /* ==============================================================
             * 4. 统一赋值给结构体（若全都没触发，两者自然保持 normal 和 0）
             * ============================================================== */
            node1_state.alarm_level  = level_t;
            node1_state.alarm_factor = alarm_value_t;
        }

        osDelay(pdMS_TO_TICKS(1000));
    }
    /* USER CODE END vSensor_Task */
}
/*
    // 1. 二级紧急异常判定 (加法移项 + 滞回)
    if (humidity > (node1_param_threshold.hem_max + 10 - h_hys_lev2) || 
        temperature > (node1_param_threshold.tem_max + 10 - t_hys_lev2))
    {
        node1_state.alarm_level = abnormal_lev2;
    }
    // 2. 一级普通异常判定 (上下限均带滞回防抖)
    else if (humidity < (node1_param_threshold.hem_min + h_hys_lev1) || 
                temperature < (node1_param_threshold.tem_min + t_hys_lev1) || 
                temperature > (node1_param_threshold.tem_max - t_hys_lev1) || 
                humidity > (node1_param_threshold.hem_max - h_hys_lev1))
    {
        node1_state.alarm_level = abnormal_lev1;
    }
    // 3. 手动开灯、人走太久超时判定
    else if (flag_t == 0 && node1_state.mode == node1_manual && node1_state.led_pwm != 0 &&
                (xTaskGetTickCount() - s_empty_tick) >= (TickType_t)((uint32_t)node1_param_threshold.time_out_min * 60000U))
    {
        node1_state.alarm_level = abnormal_lev1;
    }
    // 4. 全部指标健康，恢复正常
    else 
    {
        node1_state.alarm_level = normal;
        node1_state.alarm_factor = ;
    }
*/


extern osMessageQueueId_t Can_queueHandle;  //Can消息队列句柄
 void vCan_Task(void *argument)
{
    /* USER CODE BEGIN vCan_Task */
    /* Infinite loop */
    uint8_t received_state ;
    for(;;)
    {
        Can_data_buff temporary_data;
        if(xQueueReceive(Can_queueHandle, &temporary_data, pdMS_TO_TICKS(500))==pdTRUE)
        {
            //处理业务
            switch (temporary_data.C_id_t.StdId) 
            {
                case 0x110:     //控制帧
                    node1_state.mode = temporary_data.Data[0];
                    if(node1_state.mode == node1_manual)
                    {
                        node1_state.led_pwm = (temporary_data.Data[1]*10);  //占空比为1000 主设控制范围为0-100；扩大10倍
                    }
                    received_state = 0x01;  //成功
                    Can_TxStdData(&hcan,0x203,(uint8_t*)&received_state,1);
                break;
                case 0x111:
                    // 判断 DLC 长度，防止越界
                    node1_threshold temp_data_2;
                    if (temporary_data.C_id_t.DLC < 8)   //长度不够：不解析，否则写进 EEPROM 的是栈上的垃圾
                    {
                        received_state = 0xe1;
                        Can_TxStdData(&hcan,0x203,(uint8_t*)&received_state,1);
                        break;
                    }
                    if (temporary_data.C_id_t.DLC >= 8) 
                    {
                        // 1. 前四个直接强转
                        temp_data_2.tem_max = (int8_t)temporary_data.Data[0];
                        temp_data_2.tem_min = (int8_t)temporary_data.Data[1];
                        temp_data_2.hem_max = (int8_t)temporary_data.Data[2];
                        temp_data_2.hem_min = (int8_t)temporary_data.Data[3];
                        
                        // 2. 必须手动拼接高低位，解决大小端问题！
                        temp_data_2.target_lux = (uint16_t)((temporary_data.Data[4] << 8) | temporary_data.Data[5]);
                        
                        // 3. 后面两个顺延
                        temp_data_2.time_out_min   = temporary_data.Data[6];
                        temp_data_2.auto_time_delay = temporary_data.Data[7];
                        temp_data_2.magic = threshold_magic;
                    }
                    if(!safe_eeprom_write(&eeprom_one, 0, (uint8_t *)&temp_data_2, sizeof(node1_threshold)))
                    {
                        received_state = 0xe2;  //存储失败
                        I2C2_Recovery();    //总线重置
                    }
                    else
                    {
                        memcpy(&node1_param_threshold,&temp_data_2, sizeof(node1_threshold));   //整体赋值
                        received_state = 0x01;  //成功
                    }
                    Can_TxStdData(&hcan,0x203,(uint8_t*)&received_state,1);
                break;
            }

        }
        uint8_t temp_buff[8]; // 扩充为满载 8 字节 (DLC = 8)

        temp_buff[0] = (node1_state.mode << 7) | (node1_state.active_check << 2) | (node1_state.alarm_level & 0x03U);
        temp_buff[1] = (uint8_t)((node1_state.led_pwm & 0xFF00U) >> 8);     // PWM 高八位
        temp_buff[2] = (uint8_t)(node1_state.led_pwm & 0x00FFU);            // PWM 低八位
        temp_buff[3] = (uint8_t)((node1_state.current_lux & 0xFF00U) >> 8); // 光照高八位
        temp_buff[4] = (uint8_t)(node1_state.current_lux & 0x00FFU);        // 光照低八位
        temp_buff[5] = (uint8_t)node1_state.current_tem;                    // 温度
        temp_buff[6] = (uint8_t)node1_state.current_hem;                    // 湿度

        //不用改 前面数据位置 接收到的时候记得判断就行
        temp_buff[7] = node1_state.alarm_factor;                            // ★ 新增：故障原因位掩码 (占用第8字节)

        Can_TxStdData(&hcan, 0x210, temp_buff, sizeof(temp_buff));
    }
    /* USER CODE END vCan_Task */
}
