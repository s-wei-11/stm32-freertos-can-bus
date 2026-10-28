#include "can_app.h"

#include "FreeRTOS.h"
#include "can_middle.h"
#include "function.h"
#include "queue.h"
#include "task.h"
#include "cmsis_os2.h"

#include "stdio.h"




extern osMessageQueueId_t Can_dataHandle;  //can数据消息队列        fifo 0 /fifo 1 共用一个；后续也可以看情况改为两个
//要加消息队列

extern osThreadId_t APP_TASKHandle; //处理消息通知的任务句柄

Can_data_buff data_buff[2]; //0用于邮箱0   1用于邮箱1       

//邮箱0中断回调函数
void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)     //接收参数阈值  0x121
{
    BaseType_t wake = pdFALSE;
    if(hcan->Instance == CAN1)
    {
        if(HAL_CAN_GetRxMessage(hcan,CAN_RX_FIFO0,&data_buff[0].C_id_t,data_buff[0].Data)==HAL_OK)//接收成功
        {
            xQueueSendFromISR(Can_dataHandle,&data_buff[0],&wake);
          // xTaskNotifyFromISR(APP_TASKHandle,fifo0_receive_notify, eSetBits,&wake);        //将接收消息发出
        }
    }
    portYIELD_FROM_ISR(wake);
}

//邮箱1中断回调函数
void HAL_CAN_RxFifo1MsgPendingCallback(CAN_HandleTypeDef *hcan)     //接收设备控制 0x120
{
    BaseType_t wake = pdFALSE;
    if(hcan->Instance == CAN1)
    {
        if(HAL_CAN_GetRxMessage(hcan,CAN_RX_FIFO1,&data_buff[1].C_id_t,data_buff[1].Data)==HAL_OK)//接收成功
        {
            //可以填入消息通知

                xQueueSendFromISR(Can_dataHandle,&data_buff[1],&wake);
           //     xTaskNotifyFromISR(APP_TASKHandle,fifo1_receive_notify, eSetBits,&wake);        //将接收消息发出
        }
    }
    portYIELD_FROM_ISR(wake);
}