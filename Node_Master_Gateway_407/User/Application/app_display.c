#include "app_display.h"
#include "FreeRTOS.h"
#include "can.h"
#include "can_middle.h"
#include "node_param.h"
#include "queue.h"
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

char tfread_buffer[128] __attribute__((aligned(4)))= {0}; //tf卡读取 接收缓冲区（确保清零） 注意内存对齐
void vData_task(void *argument)
{
    /* USER CODE BEGIN data_acquire */
    
    extern FATFS SD;
    extern FIL file_one;
    FRESULT res;    //存储函数失败/成功结果
    vTaskDelay(500);

    res=f_mount(&SD, "0:", 1);  //立即挂载
    if(res!=FR_OK)s_printf("f_mount:err");
    UINT bw;

    res=f_open(&file_one, "0:/sha_dan.txt",FA_CREATE_ALWAYS | FA_WRITE );
    if(res!=FR_OK)s_printf("f_open:err");
    char data[]="周子弱大傻蛋！！！！";

    res=f_write(&file_one, data, strlen(data), &bw);
    if(res!=FR_OK)s_printf("f_write:err"),s_printf("write res=%d bw=%d\r\n", res, bw);
    res=f_close(&file_one);
    if(res!=FR_OK)s_printf("f_close:err");


    /* Infinite loop */
  for(;;)
  {


      osDelay(1000);
  }
    /* USER CODE END data_acquire */
}


  /* if (res==FR_OK) {
    UINT br;  //用来记录实际读了多少字节
  //  s_printf("写入成功,写了%d字节\r\n",bw);
    f_open(&file_one, "0:/sha_dan.txt", FA_READ);
    f_read(&file_one, tfread_buffer, sizeof(tfread_buffer)-1 , &br);
    tfread_buffer[br] = '\0';
   // s_printf("\r\n读取成功-内容为:\r\n \t%s | 字节数为%d",tfread_buffer,br);
    f_close(&file_one);
  } */

/*
  业务处理task       
*/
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
                    // 分支 A：有旋钮操作，处理光标移动或页面切换
                    UI_HandleEc11Event(&st7735_one, ec11_event);  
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

                case 0x220:     //从节点二-周期性状态汇报
                memcpy(&node2_state,temporary_data.Data,8); 
                UI_Notify_CAN_Fault(node2_state.temp_level); //通知顶部绘画
                /*  待完善 需要加消息通知或消息队列-通知异常记录  */
                break;
            }
        }
  }
  /* USER CODE END vCan_task */
}