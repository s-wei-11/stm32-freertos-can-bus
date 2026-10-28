#include "app_display.h"
#include "Delay.h"
#include "can.h"
#include "can_middle.h"
#include "cmsis_os2.h"
#include "ds18b20.h"
#include "i2c.h"
#include "projdefs.h"
#include "stm32f103xb.h"
// 补齐下面两行 FreeRTOS 原生支持：
#include "FreeRTOS.h"
#include "stm32f1xx_hal_gpio.h"
#include "stm32f1xx_hal_tim.h"
#include "task.h"

#include <stdint.h>
#include <stdio.h>

#include "key.h"
#include "step_28byj48.h"
 #include "tim.h"
#include "uart_app.h"
#include "usart.h"
#include "function.h"
#include "at24cxx.h"
#include <string.h>
#include "can_app.h"

uint8_t i[2]={0,0};

void key_trigger_handle(key_t * dev,key_events event)
{
    switch (dev->key_id)
    {
        case 0:
            if(event==single_click)
            {
                HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_14);
                i[0]++;i[1]++;
            }
            else if (event==double_click) {
                 HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_15);

                 //发送包
                 packet_send(&huart1,i,sizeof(i));
            }
            else if (event == triple_click) {
            
            }
            else if (event == long_press) {
                HAL_GPIO_WritePin(GPIOC, GPIO_PIN_14, GPIO_PIN_SET);
                HAL_GPIO_WritePin(GPIOC, GPIO_PIN_15, GPIO_PIN_SET);
            }
        ;break;
        case 1:;break;
        case 2:;break;
    }
}


static uint8_t test[128];   //uart数据池
ubuf_t buf_one;             //uart数据缓冲区对象
uint8_t ok;                 

eeprom_t eeprom_one;    
void app_init(void)
{
    //微秒延时初始化
    DWT_init();

    //按键初始化
    for (uint8_t k=0; k<key_count; k++) {
        key_attach_callback(&key_device[k], key_trigger_handle);
    }

    //关闭printf 行缓冲机制54
    setvbuf(stdout, NULL, _IONBF, 0);


    //uart_dma初始化
    ringbuf_init(&buf_one,test,128);


      eeprom_init(&eeprom_one, &hi2c2, 0xa0, 8, 256);



   GPIO_TypeDef *ports[4] = {GPIOA,GPIOA,GPIOA,GPIOA}; //定义四个端口
    uint16_t pins[4] = {GPIO_PIN_0,GPIO_PIN_1,GPIO_PIN_2,GPIO_PIN_3};   //定义四个引脚
    extern Stepper_28BYJ48_t g_motor;
    Stepper_Init(&g_motor, ports, pins);    //进行初始化绑定
    
    // 节点 2 设备初始化
    node2_device_init();

    //步进电机初始化
  // Stepper_Zero_Calibrate();


}


//高优先级任务
extern osMessageQueueId_t Can_dataHandle;  //can数据消息队列        fifo 0 /fifo 1 共用一个；后续也可以看情况改为两个

void App_Show_Task(void *argument)
{
  /* USER CODE BEGIN App_Show_Task */

  sys_log_init(); //创建互斥锁

  if(!Can_Init(&hcan))
  {
    HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_15);
  }
  /* Infinite loop */
  uint8_t receive_state ;
  for(;;)
  {
    Can_data_buff temporary_data;
    if(xQueueReceive(Can_dataHandle, &temporary_data, 600)==pdTRUE)
    {
        switch (temporary_data.C_id_t.StdId)  //取出数据帧头
        {
            case 0x121:   //参数帧
            {
                /* ★ 修改 2026-10：落盘前先做两道校验。
                 *   1) 长度必须是 sizeof(node2_threshold)=8（主节点就发 8 字节）。
                 *      原来直接按 DLC 拷贝：如果只来 5 字节（旧版主节点、或别的设备），
                 *      就只有前 5 个字段被覆盖，后面几个还留着 EEPROM 里的旧值，
                 *      等于"半新半旧"地存进去，重启后参数对不上。
                 *   2) magic 必须是 NODE2_MAGIC_NUM。原来无条件写 EEPROM：
                 *      任何 ID=0x121 的帧（干扰、误发、别的节点）都会把阈值区冲掉，
                 *      写坏了只能拆机重新烧片才能恢复。
                 * 先收到局部变量 tmp、校验通过再整体赋给 threshold_one，
                 * 顺带把"写到一半被 node2_state_update 读到"的窗口缩到最短。 */
                node2_threshold tmp;
                memcpy(&tmp, temporary_data.Data, sizeof(tmp));

                if ((temporary_data.C_id_t.DLC != sizeof(tmp)) ||
                    (tmp.magic_num != NODE2_MAGIC_NUM)) {
                    receive_state = 0xe2;                       /* 帧不合法：拒绝，不落盘 */
                    Can_TxStdData(&hcan, 0x202, &receive_state, 1);
                    break;
                }

                threshold_one = tmp;                /* 整体替换，温度判断立刻用新值 */

                if(eeprom_write(&eeprom_one, 0, (const uint8_t *)&threshold_one, sizeof(threshold_one))) //将参数阈值写入
                {
                  //存储成功才发送成功帧
                  receive_state = 0x01;
                  Can_TxStdData(&hcan, 0x202,&receive_state,1);   //0x01 为成功
                }
                else {
                  I2C2_Hardware_Recovery();
                  receive_state = 0xe2;
                  Can_TxStdData(&hcan, 0x202,&receive_state,1);   //0xe2 为存储失败
                }
            }
            break;

            case 0x120:   //控制帧      //0~2 模式-风扇-百叶窗
             
                //先做控制帧检查
                if (node2_state.rain_state == 1 && temporary_data.Data[2] > 0) // 等于1为有雨
                {
                    // 强制锁死目标开度为 0，拒绝执行开窗
                    node2_state.louver_target_percent = 0;  
                    //有雨 发送无法控制 百叶窗
                    receive_state = 0xe1;
                    Can_TxStdData(&hcan, 0x202,&receive_state,1);   //0xe1 为"有雨，拒绝开窗"
                }
                else {
                  /* 2. 无雨（或下雨但下发的目标开度也是 0），全部正常应用 */
                  /* ★ 修改 2026-10：三个字节都来自总线，先夹到合法范围再写进状态。
                   *   模式只认 0/1：写进 7 之类的值，node2_apply_outputs() 里
                   *   "== node2_auto" 不成立，既不自动也不手动，设备像卡死一样。
                   *   风扇/百叶窗夹到 0~100：超过 100 会让 __HAL_TIM_SET_COMPARE
                   *   拿到比 ARR 还大的值，开度换算也会跑过头。 */
                  node2_state.work_mode             = (temporary_data.Data[0] != 0) ? node2_manual : node2_auto;
                  node2_state.fan_pwm_precent       = (temporary_data.Data[1] > 100) ? 100 : temporary_data.Data[1];
                  node2_state.louver_target_percent = (temporary_data.Data[2] > 100) ? 100 : temporary_data.Data[2];
                  receive_state = 0x01;
                  Can_TxStdData(&hcan, 0x202,&receive_state,1);   //1为成功
                }
            break;
        }
    }
    else    //600ms接收不到 就更新node2状态 发给主设
    {
       /* ★ 修改 2026-10：注释原来写"1000ms"，实际 xQueueReceive 的超时是 600ms，以代码为准。
        * ★ 已知限制（没改，属于协议问题）：node2_total_state 是 16 字节
        *   （current_temp 2 + rain 1 + 填充 1 + work_mode 4 + temp_level 4 + 三个 uint8 3 + 尾部填充 1），
        *   而 CAN 单帧最多 8 字节，这里只发得出前 8 字节 —— 也就是
        *   current_temp / rain_state / work_mode 三项。主节点那边的
        *   memcpy(&node2_state, Data, 8) 只能收到同样这 8 字节，
        *   所以看板上的"风扇%"、"百叶窗%"永远是 0。
        *   要显示它们，得把两边都改成"手工打包成 8 字节紧凑帧"，属于改协议，没在这里动。 */
       uint8_t *p_data = ((uint8_t *)(&node2_state));
       Can_TxStdData(&hcan, 0x220,p_data , 8);   //发送节点状态的前 8 字节
    }

  }
  /* USER CODE END App_Show_Task */
}



extern uint8_t notify_idle_flag; 

// 引入外部任务句柄 
extern osThreadId_t DeviceHandle;
void Data_Acquire_Task(void *argument)
{
  /* USER CODE BEGIN Data_Acquire_Task */


    static bool last_rain_state = false;  //上一次默认为无雨
    static uint8_t last_motor_percent = 255;  //上一次目标开度 ；初始随便定义一个

  /* Infinite loop */
  for(;;)
  {
    node2_state_update(&node2_state);//温度更新
    node2_apply_outputs();    // 根据当前天气和温度等级，计算并应用执行器输出
    
    if(node2_state.rain_state != last_rain_state  ) //检测下雨状态变化
    {
        //通过任务通知打断电机
        xTaskNotify((TaskHandle_t)DeviceHandle, MOTOR_SIG_ABORT_TO_ZERO, eSetBits);
    }
    last_rain_state = node2_state.rain_state;
  if(node2_state.louver_target_percent != last_motor_percent)
  {
    last_motor_percent = node2_state.louver_target_percent;  //更新目标开度
    xTaskNotify((TaskHandle_t)DeviceHandle,MOTOR_SIG_START_MOVE , eSetBits);  //打入通知
  }
    osDelay(200);
  }
  /* USER CODE END Data_Acquire_Task */
}


//温度获取任务
Ds18bxx_t ds18b20_one;
void Deal_data(void *argument)
{
  /* USER CODE BEGIN Deal_data */


    if(DS18B20_Init(&ds18b20_one, GPIOB, GPIO_PIN_0))
    {
       safe_printf("初始化成功!!");
    }
    else {
        safe_printf("failure ");
        
    }
  /* Infinite loop */
  for(;;)
  {

   // 向传感器下发温度转换指令 (耗时约 1ms)
    get_temp(&node2_state ,&ds18b20_one);

        // 步骤 E：控制采样刷新周期（例如：每隔 1 秒总体采样一次）
        // 前面已经等待了 750ms，此处仅需再延时 250ms
            //         uint8_t success[8] = {0x01};
            //  Can_TxStdData(&hcan, 0x202,success,8);   //1为成功

                   uint32_t can_error = HAL_CAN_GetError(&hcan);

      if (can_error & HAL_CAN_ERROR_BOF) 
      {
          // 确实进入了 Bus-Off 状态
          safe_printf("CAN is in Bus-Off!\n");
          // 此时硬件已经瘫痪，通常需要通过清除复位位来重启 CAN 节点
      }
      else if (can_error & HAL_CAN_ERROR_ACK)
      {
          // 没到 Bus-Off，但是发出去的帧没人回 ACK（通常 TEC 正在飙升）
          safe_printf("ACK Error!\n");
      }
    //  safe_printf("TEC->%d   REC->%d",CAN1)

         vTaskDelay(pdMS_TO_TICKS(250));


    
  }
  /* USER CODE END Deal_data */
} 




//定义步进电机对象
Stepper_28BYJ48_t g_motor;



void device_control(void *argument)
{
  /* USER CODE BEGIN device_control */

  /* Infinite loop */
uint32_t notify_value = 0;  //默认等于 0，表示没有通知
  for(;;)
  {
    //每次等待前 清除历史遗留 一直等待 等到后再次清除之前等待的值
      if(xTaskNotifyWait(0xffffffff, MOTOR_SIG_START_MOVE|MOTOR_SIG_ABORT_TO_ZERO, &notify_value, portMAX_DELAY)==pdTRUE) 
      {
          if(notify_value & MOTOR_SIG_START_MOVE || notify_value & MOTOR_SIG_ABORT_TO_ZERO)
          {
              // 处理启动电机通知
                Stepper_Louver_Control(&node2_state);
          }
      }//有了这个事件来驱动 就不用再使用 osDelay 
  }
  /* USER CODE END device_control */
}



